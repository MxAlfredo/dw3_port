/*
 * A battle script as rows with named fields and back: see script_json.h. The words of each command come from src/battle/battle_mode/battle_script.c
 * (FIGHTSTG_runScript*); how long a command is comes from script_mirror.c's walk, the one reader of the byte format.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/json.h"
#include "script_json.h"
#include "script_mirror.h"

#define F(n, k, c, w) {n, k, c, w, 0}
#define FO(n, k, c, w) {n, k, c, w, 1}

/* the commands, in the order of the game's opcodes. A field's `word` is where it sits in the command (the opcode is word 0). */
static const ScriptCmdDef kDefs[] = {
    {"hits", 1, -1, 0, 1, {F("kind", SF_HITS, 1, 1)}},
    {"motion", 2, 0, 1, 2, {F("model", SF_MODEL, 1, 2), F("motion", SF_MOTION, 1, 3)}},
    {"show", 2, 1, 1, 1, {F("model", SF_MODEL, 1, 2)}},
    {"hide", 2, 2, 1, 1, {F("model", SF_MODEL, 1, 2)}},
    {"move", 2, 3, 1, 3, {F("model", SF_MODEL, 1, 2), F("at", SF_POS, 3, 3), F("time", SF_TIME, 1, 6)}},
    {"turn", 2, 4, 1, 3, {F("model", SF_MODEL, 1, 2), F("rot", SF_ROT, 3, 3), F("spare", SF_NUM, 1, 6)}},
    {"jump", 2, 5, 1, 3, {F("model", SF_MODEL, 1, 2), F("kind", SF_JUMP, 1, 3), FO("distance", SF_NUM, 1, 4)}},
    {"add", 2, 6, 1, 2, {F("model", SF_MODEL, 1, 2), F("fighter", SF_FIGHTER, 1, 3)}},
    {"home", 2, 7, 1, 2, {F("model", SF_MODEL, 1, 2), F("time", SF_TIME, 1, 3)}},
    {"away", 2, 8, 1, 2, {F("model", SF_MODEL, 1, 2), F("time", SF_TIME, 1, 3)}},
    {"remove", 2, 9, 1, 1, {F("model", SF_MODEL, 1, 2)}},
    {"effect", 3, 0, 1, 2, {F("effect", SF_EFFECT, 1, 2), F("at", SF_POS, 3, 3)}},
    {"load_effect", 3, 1, 1, 1, {F("effect", SF_EFFECT, 1, 2)}},
    {"stage", 4, 0, 1, 3, {F("stage", SF_STAGE, 1, 2), FO("fadeOut", SF_TIME, 1, 3), FO("fadeIn", SF_TIME, 1, 4)}},
    {"load_stage", 4, 1, 1, 1, {F("stage", SF_STAGE, 1, 2)}},
    {"camera", 5, 0, 2, 2, {F("time", SF_TIME, 1, 1), F("view", SF_VIEW, 1, 3)}},
    {"camera_own", 5, 1, 2, 6, {F("time", SF_TIME, 1, 1), F("eye", SF_POS, 3, 3), F("look", SF_ROT, 3, 6), F("target", SF_POS, 3, 9), F("rot", SF_ROT, 3, 12),
                                F("roll", SF_NUM, 1, 15)}},
    {"effect_model", 6, 0, 1, 3, {F("model", SF_EFFECT_MODEL, 1, 2), F("at", SF_POS, 3, 3), F("rot", SF_ROT, 3, 6)}},
    {"load_effect_model", 6, 1, 1, 1, {F("model", SF_EFFECT_MODEL, 1, 2)}},
    {"fade_out", 7, 0, 1, 1, {F("frames", SF_TIME, 1, 2)}},
    {"fade_in", 7, 1, 1, 1, {F("frames", SF_TIME, 1, 2)}},
    {"nop8", 8, -1, 0, 0, {{0}}},
    {"nop9", 9, -1, 0, 0, {{0}}},
    {"sound", 10, -1, 0, 2, {F("sound", SF_SOUND, 1, 1), F("time", SF_TIME, 1, 2)}},
    {"wait", 11, -1, 0, 1, {F("ticks", SF_TIME, 1, 1)}},
    {"end", 0, -1, 0, 0, {{0}}},
    {"end_ff", 255, -1, 0, 0, {{0}}},
};
#define NDEFS ((int)(sizeof kDefs / sizeof kDefs[0]))
/* "camera_own" has more than the 6 fields the table could hold: its projection distance follows in a seventh, below */
#define CAMERA_OWN_PROJ 16

int scriptDefCount(void) { return NDEFS; }
const ScriptCmdDef *scriptDef(int i) { return i >= 0 && i < NDEFS ? &kDefs[i] : NULL; }
int scriptDefByName(const char *name) {
    int i;

    for (i = 0; i < NDEFS; i++) if (!strcmp(kDefs[i].name, name)) return i;
    return -1;
}

static int isClose(const ScriptCmdDef *d) { return d->op == 0 || d->op == 255; }
static int isCameraOwn(const ScriptCmdDef *d) { return d->op == 5 && d->sub == 1; }

/* the number of values of the fields up to and including field `k` (-1: all of them) */
static int valuesTo(const ScriptCmdDef *d, int k) {
    int i, n = 0;

    for (i = 0; i < d->nf && (k < 0 || i <= k); i++) n += d->f[i].count;
    if (k < 0 && isCameraOwn(d)) n++; /* the projection */
    return n;
}
int scriptFieldValues(const ScriptCmdDef *d) { return valuesTo(d, -1); }
static int valueIndex(const ScriptCmdDef *d, int k) { return valuesTo(d, k) - d->f[k].count; }

int scriptFieldPresent(const ScriptRow *r, int k) {
    const ScriptCmdDef *d = &kDefs[r->def];

    if (!d->f[k].optional) return 1;
    if (d->op == 2 && d->sub == 5) return r->v[valueIndex(d, 1)] == 4;    /* a jump of kind 4 has a distance */
    if (d->op == 4 && d->sub == 0) return r->v[valueIndex(d, 0)] != -1;   /* a stage that is not none has its fade times */
    return 1;
}

int scriptRowWords(const ScriptRow *r) {
    const ScriptCmdDef *d = &kDefs[r->def];

    switch (d->op) {
    case 0: case 255: case 8: case 9: return 1;
    case 1: case 11: return 2;
    case 2:
        if (d->sub == 1 || d->sub == 2 || d->sub == 9) return 3;
        if (d->sub == 0 || d->sub == 6 || d->sub == 7 || d->sub == 8) return 4;
        if (d->sub == 3 || d->sub == 4) return 7;
        return r->v[1] == 4 ? 5 : 4;
    case 3: return d->sub == 1 ? 3 : 6;
    case 4: return d->sub == 1 ? 3 : r->v[0] != -1 ? 5 : 3;
    case 5: return d->sub == 1 ? 17 : 4;
    case 6: return d->sub == 1 ? 3 : 9;
    default: return 3; /* 7 and 10 */
    }
}

ScriptRow scriptRowNew(int def) {
    ScriptRow r;
    const ScriptCmdDef *d = &kDefs[def];

    memset(&r, 0, sizeof r);
    r.def = def;
    switch (d->op) {
    case 2: if (d->sub == 0) r.v[1] = 1; if (d->sub == 5) r.v[1] = 1; break;
    case 3: if (d->sub == 0) r.v[0] = 9999; break;
    case 4: r.v[0] = 0x38; break;
    case 11: r.v[0] = 1; break;
    case 10: r.v[0] = 0x62; break;
    default: break;
    }
    return r;
}

void scriptRowsFree(ScriptRows *s) {
    free(s->r);
    s->r = NULL;
    s->n = 0;
}

/* ---- bytes <-> rows ---- */

typedef struct Reader {
    const unsigned char *in;
    ScriptRows *out;
    int cap, failed;
    char *why;
    size_t whyCap;
} Reader;

static int wordAt(const unsigned char *b, size_t i) { return (short)(b[2 * i] | (b[2 * i + 1] << 8)); }

static void readerFail(Reader *rd, const char *fmt, int a, int b) {
    if (!rd->failed && rd->why != NULL && rd->whyCap > 0) snprintf(rd->why, rd->whyCap, fmt, a, b);
    rd->failed = 1;
}

static void readVisit(void *ud, size_t base, int op, size_t words) {
    Reader *rd = ud;
    int i, k, sub = -1, def = -1, at;
    ScriptRow r;

    if (rd->failed) return;
    for (i = 0; i < NDEFS && def < 0; i++) {
        const ScriptCmdDef *d = &kDefs[i];

        if (d->op != op) continue;
        if (d->sub < 0) {
            def = i;
        } else {
            if (sub < 0) sub = wordAt(rd->in, base + (size_t)d->subWord);
            if (d->sub == sub) def = i;
        }
    }
    if (def < 0) {
        readerFail(rd, "command %d (mode %d) has no row form", op, sub);
        return;
    }
    memset(&r, 0, sizeof r);
    r.def = def;
    at = 0;
    for (k = 0; k < kDefs[def].nf; k++) {
        const ScriptField *f = &kDefs[def].f[k];
        int j;

        if (f->optional && !scriptFieldPresent(&r, k)) {
            at += f->count;
            continue;
        }
        for (j = 0; j < f->count; j++) r.v[at++] = wordAt(rd->in, base + (size_t)f->word + (size_t)j);
    }
    if (isCameraOwn(&kDefs[def])) r.v[at++] = wordAt(rd->in, base + CAMERA_OWN_PROJ);
    if ((size_t)scriptRowWords(&r) != words) {
        readerFail(rd, "command %d is %d words long where its row form takes another length", op, (int)words);
        return;
    }
    if (rd->out->n == rd->cap) {
        int cap = rd->cap != 0 ? rd->cap * 2 : 64;
        ScriptRow *g = realloc(rd->out->r, (size_t)cap * sizeof *g);

        if (g == NULL) {
            readerFail(rd, "out of memory%d%d", 0, 0);
            return;
        }
        rd->out->r = g;
        rd->cap = cap;
    }
    rd->out->r[rd->out->n++] = r;
}

int scriptRowsFromBytes(const unsigned char *in, size_t avail, ScriptRows *out, char *why, size_t whyCap) {
    Reader rd;
    int len;

    memset(out, 0, sizeof *out);
    memset(&rd, 0, sizeof rd);
    rd.in = in;
    rd.out = out;
    rd.why = why;
    rd.whyCap = whyCap;
    len = scriptWalk(in, avail, readVisit, &rd, why, whyCap);
    if (len < 0 || rd.failed) {
        scriptRowsFree(out);
        return -1;
    }
    return 0;
}

static void put16(unsigned char *b, size_t word, int v) {
    b[2 * word] = (unsigned char)(v & 0xFF);
    b[2 * word + 1] = (unsigned char)((v >> 8) & 0xFF);
}

static void say(char *why, size_t cap, int row, const char *def, const char *msg) {
    if (why != NULL && cap > 0) snprintf(why, cap, "row %d (%s): %s", row + 1, def, msg);
}

int scriptRowsToBytes(const ScriptRows *s, unsigned char **out, size_t *len, char *why, size_t whyCap) {
    size_t words = 0, at = 0;
    unsigned char *b;
    int i, bad;

    if (scriptRowsCheck(s, NULL, &bad, why, whyCap) != 0) return -1;
    for (i = 0; i < s->n; i++) words += (size_t)scriptRowWords(&s->r[i]);
    b = calloc(words, 2);
    if (b == NULL) {
        say(why, whyCap, 0, "script", "out of memory");
        return -1;
    }
    for (i = 0; i < s->n; i++) {
        const ScriptRow *r = &s->r[i];
        const ScriptCmdDef *d = &kDefs[r->def];
        int k, v = 0;

        put16(b, at, d->op);
        if (d->sub >= 0) put16(b, at + (size_t)d->subWord, d->sub);
        for (k = 0; k < d->nf; k++) {
            int j, present = scriptFieldPresent(r, k);

            for (j = 0; j < d->f[k].count; j++, v++) if (present) put16(b, at + (size_t)d->f[k].word + (size_t)j, r->v[v]);
        }
        if (isCameraOwn(d)) put16(b, at + CAMERA_OWN_PROJ, r->v[v]);
        at += (size_t)scriptRowWords(r);
    }
    *out = b;
    *len = words * 2;
    return 0;
}

/* ---- checks ---- */

static int whole16(int v) { return v >= -32768 && v <= 32767; }

int scriptRowCheck(const ScriptRow *r, const ScriptCheck *chk, char *why, size_t whyCap) {
    const ScriptCmdDef *d;
    int k, v = 0;

    if (r->def < 0 || r->def >= NDEFS) {
        if (why != NULL && whyCap > 0) snprintf(why, whyCap, "not a command the game has");
        return -1;
    }
    d = &kDefs[r->def];
#define BAD(...) do { if (why != NULL && whyCap > 0) snprintf(why, whyCap, __VA_ARGS__); return -1; } while (0)
    for (k = 0; k < d->nf; k++) {
        const ScriptField *f = &d->f[k];
        int j, present = scriptFieldPresent(r, k);

        for (j = 0; j < f->count; j++, v++) {
            int x = r->v[v];

            if (!present) continue;
            if (!whole16(x)) BAD("\"%s\": %d does not fit 16 bits", f->name, x);
            switch (f->kind) {
            case SF_MODEL:
                if (x < 0 || x > 6) BAD("\"model\": %d is not a model (0 the script's own side, 1-3 the partner's, 4-6 the enemy's)", x);
                break;
            case SF_MOTION:
                if (x < 0 || x > 61) BAD("\"motion\": %d is not a motion slot (0 waits, 1 idle, 2 to 61 a slot)", x);
                else if (x >= 2 && chk != NULL && chk->motionOk != NULL && !chk->motionOk(chk->ud, r->v[0], x)) BAD("\"motion\": the model has no motion in slot %d", x);
                break;
            case SF_JUMP:
                if (x < 0 || x > 6) BAD("\"kind\": %d is not a jump (0 waits, 1 to 6)", x);
                break;
            case SF_FIGHTER:
                if (x < 1 || (chk != NULL && chk->fighterOk != NULL && !chk->fighterOk(chk->ud, x))) BAD("\"fighter\": %d is not a fighter", x);
                break;
            case SF_EFFECT:
                if (x != 9999 && (x < 0 || (chk != NULL && chk->effectOk != NULL && !chk->effectOk(chk->ud, x)))) BAD("\"effect\": %d is not a sprite effect (9999 is the technique's own)", x);
                break;
            case SF_EFFECT_MODEL:
                if (x < 0 || (chk != NULL && chk->effectModelOk != NULL && !chk->effectModelOk(chk->ud, x))) BAD("\"model\": %d is not an effect model", x);
                break;
            case SF_STAGE:
                if (x != -1 && x != 0x38 && (x < 0 || (chk != NULL && chk->stageOk != NULL && !chk->stageOk(chk->ud, x)))) BAD("\"stage\": %d is not a stage (-1 none, 0 the battle's, 56 the technique's own)", x);
                break;
            case SF_SOUND:
                if (x != 0x62 && x != 0x63 && (x < 0 || (chk != NULL && chk->soundOk != NULL && !chk->soundOk(chk->ud, x)))) BAD("\"sound\": %d is not a battle sound", x);
                break;
            case SF_VIEW:
                if (x < 0 || x > 7) BAD("\"view\": %d is not a camera view (0 the enemy's, 1-4 and 5-7 a fighter's)", x);
                break;
            case SF_TIME:
                if (x < 0) BAD("\"%s\": %d is negative", f->name, x);
                break;
            case SF_HITS:
                if (x < 0 || x > 5) BAD("\"kind\": %d is not a hits command (0 and 5 start the other side's script)", x);
                break;
            default:
                break;
            }
        }
    }
    if (isCameraOwn(d) && !whole16(r->v[v])) BAD("\"proj\": %d does not fit 16 bits", r->v[v]);
#undef BAD
    return 0;
}

int scriptRowsCheck(const ScriptRows *s, const ScriptCheck *chk, int *bad, char *why, size_t whyCap) {
    int i;
    char msg[200];

    *bad = -1;
    if (s->n == 0 || !isClose(&kDefs[s->r[s->n - 1].def])) {
        if (why != NULL && whyCap > 0) snprintf(why, whyCap, "the script must end with a closing command (\"end\")");
        return -1;
    }
    if (s->n > SCRIPT_MAX_ROWS) {
        if (why != NULL && whyCap > 0) snprintf(why, whyCap, "more than %d commands", SCRIPT_MAX_ROWS);
        return -1;
    }
    for (i = 0; i < s->n; i++) {
        if (i < s->n - 1 && isClose(&kDefs[s->r[i].def])) {
            *bad = i;
            say(why, whyCap, i, kDefs[s->r[i].def].name, "a closing command in the middle: the commands after it would never run");
            return -1;
        }
        if (scriptRowCheck(&s->r[i], chk, msg, sizeof msg) != 0) {
            *bad = i;
            say(why, whyCap, i, s->r[i].def >= 0 && s->r[i].def < NDEFS ? kDefs[s->r[i].def].name : "?", msg);
            return -1;
        }
    }
    return 0;
}

/* ---- JSON ---- */

#define MAX_NAME_SOURCES 4
static ScriptNames sSources[MAX_NAME_SOURCES];
static int sSourceCount;

void scriptJsonSetNames(const ScriptNames *n) {
    sSourceCount = 0;
    memset(sSources, 0, sizeof sSources);
    if (n != NULL) scriptJsonAddNames(n);
}

void scriptJsonAddNames(const ScriptNames *n) {
    int i;

    for (i = 0; i < sSourceCount; i++)
        if (sSources[i].idOf == n->idOf && sSources[i].nameOf == n->nameOf) {
            sSources[i] = *n; /* the same source again (the loaders ran again) */
            return;
        }
    if (sSourceCount < MAX_NAME_SOURCES) sSources[sSourceCount++] = *n;
}

/* the first source that knows a name / an id */
static int idOfName(int kind, const char *name) {
    int i, id;

    for (i = 0; i < sSourceCount; i++)
        if (sSources[i].idOf != NULL && (id = sSources[i].idOf(sSources[i].ud, kind, name)) >= 0) return id;
    return -1;
}

static const char *nameOfId(int kind, int id) {
    int i;
    const char *nm;

    for (i = 0; i < sSourceCount; i++)
        if (sSources[i].nameOf != NULL && (nm = sSources[i].nameOf(sSources[i].ud, kind, id)) != NULL) return nm;
    return NULL;
}

int scriptRowsToJson(const ScriptRows *s, char **json, size_t *len) {
    ExtJsonBuf b;
    int i;

    memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{\n  \"format\": \"digimon-script-v1\",\n  \"commands\": [");
    for (i = 0; i < s->n; i++) {
        const ScriptRow *r = &s->r[i];
        const ScriptCmdDef *d = &kDefs[r->def];
        int k, v = 0;

        extJsonBufPut(&b, i == 0 ? "\n    {" : ",\n    {");
        extJsonBufPut(&b, "\"do\": ");
        extJsonPutString(&b, d->name);
        for (k = 0; k < d->nf; k++) {
            int j, present = scriptFieldPresent(r, k);
            const char *nm;

            if (present) {
                extJsonBufPut(&b, ", ");
                extJsonPutString(&b, d->f[k].name);
                extJsonBufPut(&b, ": ");
                if (d->f[k].count > 1) extJsonBufPut(&b, "[");
                for (j = 0; j < d->f[k].count; j++) {
                    if (j > 0) extJsonBufPut(&b, ", ");
                    nm = d->f[k].count == 1 && (d->f[k].kind == SF_EFFECT || d->f[k].kind == SF_EFFECT_MODEL) && sSourceCount > 0 ? nameOfId(d->f[k].kind, r->v[v]) : NULL;
                    if (nm != NULL) extJsonPutString(&b, nm);
                    else extJsonPutNumber(&b, r->v[v + j]);
                }
                if (d->f[k].count > 1) extJsonBufPut(&b, "]");
            }
            v += d->f[k].count;
        }
        if (isCameraOwn(d)) {
            extJsonBufPut(&b, ", \"proj\": ");
            extJsonPutNumber(&b, r->v[v]);
        }
        extJsonBufPut(&b, "}");
    }
    extJsonBufPut(&b, s->n > 0 ? "\n  ]\n}\n" : "]\n}\n");
    if (b.failed) {
        extJsonBufFree(&b);
        return -1;
    }
    *json = b.data;
    *len = b.len;
    return 0;
}

static int takeNumber(const ExtJson *x, int *out) {
    if (x == NULL || x->t != 0 || !extWhole(x->num, -32768, 32767)) return 0;
    *out = (int)x->num;
    return 1;
}

/* a field of kind `kind`: a number, or for an effect and an effect model the "<mod>:<name>" of one a mod adds (the name sources are asked; the number of a name nobody has is refused) */
static int takeValue(const ExtJson *x, int kind, int *out) {
    if (x != NULL && x->t == 1 && (kind == SF_EFFECT || kind == SF_EFFECT_MODEL) && sSourceCount > 0) {
        int id = idOfName(kind, x->str);

        if (id < 0 || id > 32767) return 0;
        *out = id;
        return 1;
    }
    return takeNumber(x, out);
}

int scriptRowsFromJson(const unsigned char *json, size_t len, ScriptRows *out, char *why, size_t whyCap) {
    ExtJson root;
    const ExtJson *fmt, *cmds;
    int i;

    memset(out, 0, sizeof *out);
#define FAIL(...) do { if (why != NULL && whyCap > 0) snprintf(why, whyCap, __VA_ARGS__); extJsonFree(&root); scriptRowsFree(out); return -1; } while (0)
    memset(&root, 0, sizeof root);
    if (extJsonParse(json, len, &root) != 0) {
        if (why != NULL && whyCap > 0) snprintf(why, whyCap, "not valid JSON");
        return -1;
    }
    fmt = extJsonGet(&root, "format");
    if (fmt == NULL || fmt->t != 1 || strcmp(fmt->str, "digimon-script-v1") != 0) FAIL("\"format\" must be \"digimon-script-v1\"");
    cmds = extJsonGet(&root, "commands");
    if (cmds == NULL || cmds->t != 4) FAIL("\"commands\" must be a list of commands");
    if (cmds->n > SCRIPT_MAX_ROWS) FAIL("more than %d commands", SCRIPT_MAX_ROWS);
    out->r = calloc((size_t)cmds->n + 1, sizeof *out->r);
    if (out->r == NULL) FAIL("out of memory");
    for (i = 0; i < cmds->n; i++) {
        const ExtJson *c = &cmds->v[i], *dn = c->t == 2 ? extJsonGet(c, "do") : NULL;
        ScriptRow r;
        int def, k, v = 0, used = 1;

        if (dn == NULL || dn->t != 1) FAIL("command %d: it must be an object with a \"do\"", i + 1);
        def = scriptDefByName(dn->str);
        if (def < 0) FAIL("command %d: \"%s\" is not a command (see docs/modding)", i + 1, dn->str);
        r = scriptRowNew(def);
        memset(r.v, 0, sizeof r.v);
        for (k = 0; k < kDefs[def].nf; k++) {
            const ScriptField *f = &kDefs[def].f[k];
            const ExtJson *x = extJsonGet(c, f->name);
            int j;

            if (f->optional && !scriptFieldPresent(&r, k)) {
                if (x != NULL) FAIL("command %d (%s): \"%s\" does not belong here", i + 1, dn->str, f->name);
                v += f->count;
                continue;
            }
            if (x == NULL) FAIL("command %d (%s): \"%s\" is missing", i + 1, dn->str, f->name);
            used++;
            if (f->count == 1) {
                if (!takeValue(x, f->kind, &r.v[v])) FAIL("command %d (%s): \"%s\" must be a whole number of 16 bits%s", i + 1, dn->str, f->name, f->kind == SF_EFFECT || f->kind == SF_EFFECT_MODEL ? " or the name of an effect a mod adds (\"<mod>:<name>\")" : "");
            } else {
                if (x->t != 4 || x->n != f->count) FAIL("command %d (%s): \"%s\" must be a list of %d numbers", i + 1, dn->str, f->name, f->count);
                for (j = 0; j < f->count; j++) if (!takeNumber(&x->v[j], &r.v[v + j])) FAIL("command %d (%s): \"%s\" must hold whole numbers of 16 bits", i + 1, dn->str, f->name);
            }
            v += f->count;
        }
        if (isCameraOwn(&kDefs[def])) {
            used++;
            if (!takeNumber(extJsonGet(c, "proj"), &r.v[v])) FAIL("command %d (%s): \"proj\" must be a whole number of 16 bits", i + 1, dn->str);
        }
        if (c->n != used) FAIL("command %d (%s): it has a field the command does not take", i + 1, dn->str);
        out->r[out->n++] = r;
    }
    extJsonFree(&root);
#undef FAIL
    return 0;
}
