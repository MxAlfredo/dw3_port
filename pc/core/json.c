/*
 * The headless JSON reader (ADR-018 section 1): a small recursive-descent parser for the mod files.
 * Portable C99, libc only.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"


/* ---- a small JSON reader, shared with tech_ext.c (item_ext.h) ---- */

typedef struct Rd {
    const char *p, *end;
    int bad;
} Rd;

void extJsonFree(ExtJson *j) {
    int i;
    for (i = 0; i < j->n; i++) {
        if (j->keys != NULL) free(j->keys[i]);
        extJsonFree(&j->v[i]);
    }
    free(j->keys);
    free(j->v);
    free(j->str);
    memset(j, 0, sizeof *j);
}

static void ws(Rd *r) {
    while (r->p < r->end && (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r')) r->p++;
}

static char *rstr(Rd *r) {
    size_t cap = 16, n = 0;
    char *s;
    if (r->p >= r->end || *r->p != '"') { r->bad = 1; return NULL; }
    r->p++;
    s = malloc(cap);
    if (s == NULL) { r->bad = 1; return NULL; }
    while (r->p < r->end && *r->p != '"') {
        char c = *r->p++;
        if ((unsigned char)c < 0x20) { r->bad = 1; break; }
        if (c == '\\') {
            if (r->p >= r->end) { r->bad = 1; break; }
            c = *r->p++;
            if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'u') { /* \uXXXX: UTF-8 for the BMP */
                unsigned u = 0;
                int k;
                if (r->end - r->p < 4) { r->bad = 1; break; }
                for (k = 0; k < 4; k++) {
                    char h = r->p[k];
                    u = u * 16 + (unsigned)(h >= 'a' ? h - 'a' + 10 : h >= 'A' ? h - 'A' + 10 : h - '0');
                }
                r->p += 4;
                if (n + 4 >= cap) { cap *= 2; s = realloc(s, cap); if (s == NULL) { r->bad = 1; return NULL; } }
                if (u < 0x80) s[n++] = (char)u;
                else if (u < 0x800) { s[n++] = (char)(0xC0 | (u >> 6)); s[n++] = (char)(0x80 | (u & 0x3F)); }
                else { s[n++] = (char)(0xE0 | (u >> 12)); s[n++] = (char)(0x80 | ((u >> 6) & 0x3F)); s[n++] = (char)(0x80 | (u & 0x3F)); }
                continue;
            } else if (c != '"' && c != '\\' && c != '/') { r->bad = 1; break; }
        }
        if (n + 2 >= cap) { cap *= 2; s = realloc(s, cap); if (s == NULL) { r->bad = 1; return NULL; } }
        s[n++] = c;
    }
    if (r->p >= r->end || r->bad) { r->bad = 1; free(s); return NULL; }
    r->p++;
    s[n] = '\0';
    return s;
}

static void rval(Rd *r, ExtJson *out, int depth) {
    memset(out, 0, sizeof *out);
    ws(r);
    if (r->bad || depth > 24 || r->p >= r->end) { r->bad = 1; return; }
    if (*r->p == '"') {
        out->t = 1;
        out->str = rstr(r);
    } else if (*r->p == '{') {
        out->t = 2;
        r->p++;
        ws(r);
        if (r->p < r->end && *r->p == '}') { r->p++; return; }
        for (;;) {
            char *k;
            char **nk;
            ExtJson *nv;
            ws(r);
            k = rstr(r);
            if (k == NULL) return;
            ws(r);
            if (r->p >= r->end || *r->p != ':') { free(k); r->bad = 1; return; }
            r->p++;
            nk = realloc(out->keys, sizeof(char *) * (size_t)(out->n + 1));
            if (nk == NULL) { free(k); r->bad = 1; return; }
            out->keys = nk;
            nv = realloc(out->v, sizeof(ExtJson) * (size_t)(out->n + 1));
            if (nv == NULL) { free(k); r->bad = 1; return; }
            out->v = nv;
            out->keys[out->n] = k;
            rval(r, &out->v[out->n], depth + 1);
            out->n++;
            if (r->bad) return;
            ws(r);
            if (r->p < r->end && *r->p == ',') { r->p++; continue; }
            if (r->p < r->end && *r->p == '}') { r->p++; return; }
            r->bad = 1;
            return;
        }
    } else if (*r->p == '[') { /* a list: t 4, the elements in v (keys is NULL) */
        out->t = 4;
        r->p++;
        ws(r);
        if (r->p < r->end && *r->p == ']') { r->p++; return; }
        for (;;) {
            ExtJson *nv = realloc(out->v, sizeof(ExtJson) * (size_t)(out->n + 1));
            if (nv == NULL) { r->bad = 1; return; }
            out->v = nv;
            rval(r, &out->v[out->n], depth + 1);
            out->n++;
            if (r->bad) return;
            ws(r);
            if (r->p < r->end && *r->p == ',') { r->p++; continue; }
            if (r->p < r->end && *r->p == ']') { r->p++; return; }
            r->bad = 1;
            return;
        }
    } else if ((*r->p >= '0' && *r->p <= '9') || *r->p == '-') {
        char buf[48], *e;
        size_t n = 0;
        while (r->p < r->end && n < sizeof buf - 1 && strchr("0123456789+-.eE", *r->p)) buf[n++] = *r->p++;
        buf[n] = '\0';
        out->num = strtod(buf, &e);
        if (*e) r->bad = 1;
    } else {
        out->t = 3;
        if (r->end - r->p >= 4 && !strncmp(r->p, "true", 4)) { out->num = 1; r->p += 4; }
        else if (r->end - r->p >= 5 && !strncmp(r->p, "false", 5)) r->p += 5;
        else if (r->end - r->p >= 4 && !strncmp(r->p, "null", 4)) {
            r->p += 4;
            out->str = malloc(5); /* marks a null (num 0 alone would read as false): the writer prints it back */
            if (out->str == NULL) r->bad = 1;
            else memcpy(out->str, "null", 5);
        }
        else r->bad = 1;
    }
}

const ExtJson *extJsonGet(const ExtJson *o, const char *key) {
    int i;
    if (o->t != 2) return NULL;
    for (i = 0; i < o->n; i++) if (!strcmp(o->keys[i], key)) return &o->v[i];
    return NULL;
}

/* ---- loading ---- */

int extWhole(double d, long lo, long hi) {
    return d == (double)(long)d && d >= (double)lo && d <= (double)hi;
}

int extJsonParse(const uint8_t *data, size_t len, ExtJson *out) {
    Rd r;

    r.p = (const char *)data;
    r.end = r.p + len;
    r.bad = 0;
    rval(&r, out, 0);
    ws(&r);
    if (r.bad || r.p != r.end || out->t != 2) {
        extJsonFree(out);
        return -1;
    }
    return 0;
}


int extValidKey(const char *k) {
    size_t i, n = strlen(k);
    if (n == 0 || n > 48) return 0;
    for (i = 0; i < n; i++) {
        char c = k[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
    }
    return 1;
}



/* ---- writing ---- */

static void bufReserve(ExtJsonBuf *b, size_t more) {
    size_t need = b->len + more + 1;
    char *d;

    if (b->failed || need <= b->cap) return;
    need = need < 256 ? 256 : need * 2;
    d = realloc(b->data, need);
    if (d == NULL) { b->failed = 1; return; }
    b->data = d;
    b->cap = need;
}

void extJsonBufFree(ExtJsonBuf *b) {
    free(b->data);
    memset(b, 0, sizeof *b);
}

void extJsonBufPut(ExtJsonBuf *b, const char *s) {
    size_t n = strlen(s);

    bufReserve(b, n);
    if (b->failed) return;
    memcpy(b->data + b->len, s, n + 1);
    b->len += n;
}

void extJsonPutString(ExtJsonBuf *b, const char *s) {
    extJsonBufPut(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        char tmp[8];

        if (c == '"') extJsonBufPut(b, "\\\"");
        else if (c == '\\') extJsonBufPut(b, "\\\\");
        else if (c == '\n') extJsonBufPut(b, "\\n");
        else if (c == '\t') extJsonBufPut(b, "\\t");
        else if (c < 0x20) { /* the reader knows \n, \t and \u only */
            snprintf(tmp, sizeof tmp, "\\u%04x", c);
            extJsonBufPut(b, tmp);
        } else {
            tmp[0] = (char)c;
            tmp[1] = '\0';
            extJsonBufPut(b, tmp);
        }
    }
    extJsonBufPut(b, "\"");
}

void extJsonPutNumber(ExtJsonBuf *b, double d) {
    char tmp[40];

    if (d > -1e15 && d < 1e15 && d == (double)(long long)d) {
        snprintf(tmp, sizeof tmp, "%lld", (long long)d);
    } else {
        snprintf(tmp, sizeof tmp, "%.15g", d);
        if (strtod(tmp, NULL) != d) snprintf(tmp, sizeof tmp, "%.17g", d);
    }
    extJsonBufPut(b, tmp);
}

void extJsonPutSep(ExtJsonBuf *b, int depth, int first) {
    int i;

    extJsonBufPut(b, first ? "\n" : ",\n");
    for (i = 0; i < depth; i++) extJsonBufPut(b, "  ");
}

void extJsonPutKey(ExtJsonBuf *b, int depth, int first, const char *key) {
    extJsonPutSep(b, depth, first);
    extJsonPutString(b, key);
    extJsonBufPut(b, ": ");
}

void extJsonPutClose(ExtJsonBuf *b, int depth, int any, char ch) {
    char tmp[2];

    if (any) {
        int i;

        extJsonBufPut(b, "\n");
        for (i = 0; i < depth; i++) extJsonBufPut(b, "  ");
    }
    tmp[0] = ch;
    tmp[1] = '\0';
    extJsonBufPut(b, tmp);
}

/* a list of scalars stays on one line: [1, 2, "a"] */
static int onlyScalars(const ExtJson *j) {
    int i;

    for (i = 0; i < j->n; i++) if (j->v[i].t == 2 || j->v[i].t == 4) return 0;
    return 1;
}

void extJsonPutValue(ExtJsonBuf *b, const ExtJson *j, int depth) {
    int i;

    switch (j->t) {
    case 0: extJsonPutNumber(b, j->num); break;
    case 1: extJsonPutString(b, j->str != NULL ? j->str : ""); break;
    case 2:
        extJsonBufPut(b, "{");
        for (i = 0; i < j->n; i++) {
            extJsonPutKey(b, depth + 1, i == 0, j->keys[i]);
            extJsonPutValue(b, &j->v[i], depth + 1);
        }
        extJsonPutClose(b, depth, j->n > 0, '}');
        break;
    case 4:
        extJsonBufPut(b, "[");
        if (onlyScalars(j)) {
            for (i = 0; i < j->n; i++) {
                if (i > 0) extJsonBufPut(b, ", ");
                extJsonPutValue(b, &j->v[i], depth);
            }
        } else {
            for (i = 0; i < j->n; i++) {
                extJsonPutSep(b, depth + 1, i == 0);
                extJsonPutValue(b, &j->v[i], depth + 1);
            }
        }
        extJsonPutClose(b, depth, j->n > 0 && !onlyScalars(j), ']');
        break;
    default:
        extJsonBufPut(b, j->str != NULL ? "null" : j->num != 0 ? "true" : "false");
        break;
    }
}

int extJsonWrite(const ExtJson *j, char **out, size_t *len) {
    ExtJsonBuf b;

    memset(&b, 0, sizeof b);
    extJsonPutValue(&b, j, 0);
    extJsonBufPut(&b, "\n");
    if (b.failed) { extJsonBufFree(&b); return -1; }
    *out = b.data;
    *len = b.len;
    return 0;
}
