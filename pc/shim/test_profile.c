#include "test_profile.h"
#include "port_log.h"
#include "../core/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static TestProfile sActive;
static int sHaveActive;

void tpSetActive(const TestProfile *p) {
    if (p != NULL) {
        sActive = *p;
        sHaveActive = 1;
    } else {
        sHaveActive = 0;
    }
}

const TestProfile *tpActive(void) {
    return sHaveActive ? &sActive : NULL;
}

static int whole(const ExtJson *j, long lo, long hi, int *out) {
    if (j->t != 0 || !extWhole(j->num, lo, hi)) {
        return 0;
    }
    *out = (int)j->num;
    return 1;
}

static void parseParty(const ExtJson *list, const TpHost *host, TestProfile *out) {
    int i;

    if (list->t != 4) {
        plogLine("test-profile", "\"party\" skipped: expected a list of {\"partner\", \"form\", \"level\"}\n");
        return;
    }
    for (i = 0; i < list->n; i++) {
        const ExtJson *e = &list->v[i], *p, *f, *l;
        TpMember m;
        int k;

        if (i >= TP_PARTY_MAX) {
            plogLine("test-profile", "party[%d] skipped: a party holds at most %d partners\n", i, TP_PARTY_MAX);
            continue;
        }
        if (e->t != 2) {
            plogLine("test-profile", "party[%d] skipped: expected an object\n", i);
            continue;
        }
        for (k = 0; k < e->n; k++) {
            if (strcmp(e->keys[k], "partner") && strcmp(e->keys[k], "form") && strcmp(e->keys[k], "level") && strcmp(e->keys[k], "forms")) {
                plogLine("test-profile", "party[%d].%s ignored: unknown member\n", i, e->keys[k]);
            }
        }
        p = extJsonGet(e, "partner");
        f = extJsonGet(e, "form");
        l = extJsonGet(e, "level");
        m.form = -1;
        m.forms = TP_FORMS_LATEST;
        if (p == NULL || p->t != 1 || p->str == NULL) {
            plogLine("test-profile", "party[%d] skipped: \"partner\" must be a name (\"dw3:partner/<n>\" or \"<mod>:<key>\")\n", i);
            continue;
        }
        m.partner = host != NULL && host->partnerFind != NULL ? host->partnerFind(p->str) : -1;
        if (m.partner < 0) {
            plogLine("test-profile", "party[%d] skipped: unknown partner \"%s\"\n", i, p->str);
            continue;
        }
        if (l == NULL || !whole(l, 1, TP_LEVEL_MAX, &m.level)) {
            plogLine("test-profile", "party[%d] skipped: \"level\" must be a whole number from 1 to %d\n", i, TP_LEVEL_MAX);
            continue;
        }
        if (f != NULL) {
            m.form = f->t == 1 && f->str != NULL && host != NULL && host->formFind != NULL ? host->formFind(f->str) : -1;
            if (m.form < 0) {
                plogLine("test-profile", "party[%d].form ignored: unknown form \"%s\" (the partner keeps its form)\n", i,
                         f->t == 1 && f->str != NULL ? f->str : "?");
            }
        }
        if ((f = extJsonGet(e, "forms")) != NULL) {
            if (f->t == 1 && f->str != NULL && !strcmp(f->str, "first")) {
                m.forms = TP_FORMS_FIRST;
            } else if (f->t != 1 || f->str == NULL || strcmp(f->str, "latest") != 0) {
                plogLine("test-profile", "party[%d].forms ignored: expected \"latest\" or \"first\" (the default, \"latest\", applies)\n", i);
            }
        }
        out->party[out->nParty++] = m;
    }
}

static void parseItems(const ExtJson *o, const TpHost *host, TestProfile *out) {
    int i;

    if (o->t != 2) {
        plogLine("test-profile", "\"items\" skipped: expected an object {\"<item>\": <count>}\n");
        return;
    }
    for (i = 0; i < o->n; i++) {
        TpItem it;

        it.id = host != NULL && host->itemFind != NULL ? host->itemFind(o->keys[i]) : -1;
        if (it.id < 0) {
            plogLine("test-profile", "items.%s skipped: unknown item\n", o->keys[i]);
            continue;
        }
        if (!whole(&o->v[i], 1, TP_ITEM_COUNT_MAX, &it.count)) {
            plogLine("test-profile", "items.%s skipped: the count must be a whole number from 1 to %d\n", o->keys[i], TP_ITEM_COUNT_MAX);
            continue;
        }
        if (out->nItems >= TP_ITEMS_MAX) {
            plogLine("test-profile", "items.%s skipped: at most %d items\n", o->keys[i], TP_ITEMS_MAX);
            continue;
        }
        out->items[out->nItems++] = it;
    }
}

/* "0xGGII": group 00-40, id 00-FF */
static int parseFlag(const char *s) {
    int v = 0, i;

    if (s == NULL || strlen(s) != 6 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) {
        return -1;
    }
    for (i = 2; i < 6; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;

        if (d < 0) {
            return -1;
        }
        v = v * 16 + d;
    }
    return (v >> 8) <= 0x40 ? v : -1;
}

static void parseFlags(const ExtJson *list, TestProfile *out) {
    int i;

    if (list->t != 4) {
        plogLine("test-profile", "\"flags\" skipped: expected a list of \"0xGGII\"\n");
        return;
    }
    for (i = 0; i < list->n; i++) {
        int v = list->v[i].t == 1 ? parseFlag(list->v[i].str) : -1;

        if (v < 0) {
            plogLine("test-profile", "flags[%d] skipped: expected \"0xGGII\" (group 00-40, id 00-FF)\n", i);
        } else if (out->nFlags >= TP_FLAGS_MAX) {
            plogLine("test-profile", "flags[%d] skipped: at most %d flags\n", i, TP_FLAGS_MAX);
        } else {
            out->flags[out->nFlags++] = v;
        }
    }
}

static void parseVars(const ExtJson *o, TestProfile *out) {
    int i;

    if (o->t != 2) {
        plogLine("test-profile", "\"modVars\" skipped: expected an object {\"<mod>:<name>\": <int>}\n");
        return;
    }
    for (i = 0; i < o->n; i++) {
        const char *name = o->keys[i];
        int value;

        if (strchr(name, ':') == NULL || name[0] == ':' || name[strlen(name) - 1] == ':' || strlen(name) > TP_VAR_NAME_MAX) {
            plogLine("test-profile", "modVars.%s skipped: the name must be \"<mod>:<name>\"\n", name);
        } else if (!whole(&o->v[i], -2147483647L, 2147483647L, &value)) {
            plogLine("test-profile", "modVars.%s skipped: the value must be a whole number\n", name);
        } else if (out->nVars >= TP_VARS_MAX) {
            plogLine("test-profile", "modVars.%s skipped: at most %d variables\n", name, TP_VARS_MAX);
        } else {
            snprintf(out->vars[out->nVars].name, sizeof out->vars[out->nVars].name, "%s", name);
            out->vars[out->nVars++].value = value;
        }
    }
}

int tpParse(const uint8_t *data, size_t len, const TpHost *host, TestProfile *out, char *err, size_t errCap) {
    static const char *const known[] = {"format", "about", "party", "items", "money", "progress", "flags", "modVars"};
    ExtJson root;
    const ExtJson *j;
    int i, k, v;

    memset(out, 0, sizeof *out);
    out->money = -1;
    out->progress = -1;
    if (extJsonParse(data, len, &root) != 0) {
        snprintf(err, errCap, "not a JSON object");
        return -1;
    }
    j = extJsonGet(&root, "format");
    if (j == NULL || j->t != 1 || j->str == NULL || strcmp(j->str, "test-profile-v1") != 0) {
        snprintf(err, errCap, "\"format\" must be \"test-profile-v1\"");
        extJsonFree(&root);
        return -1;
    }
    for (i = 0; i < root.n; i++) {
        for (k = 0; k < (int)(sizeof known / sizeof known[0]) && strcmp(root.keys[i], known[k]); k++) {
        }
        if (k == (int)(sizeof known / sizeof known[0])) {
            plogLine("test-profile", "%s ignored: unknown member\n", root.keys[i]);
        }
    }
    if ((j = extJsonGet(&root, "about")) != NULL && j->t != 1) {
        plogLine("test-profile", "\"about\" ignored: expected text\n");
    }
    if ((j = extJsonGet(&root, "party")) != NULL) {
        parseParty(j, host, out);
    }
    if ((j = extJsonGet(&root, "items")) != NULL) {
        parseItems(j, host, out);
    }
    if ((j = extJsonGet(&root, "money")) != NULL) {
        if (whole(j, 0, TP_MONEY_MAX, &v)) {
            out->money = v;
        } else {
            plogLine("test-profile", "\"money\" skipped: a whole number from 0 to %d\n", TP_MONEY_MAX);
        }
    }
    if ((j = extJsonGet(&root, "progress")) != NULL) {
        if (whole(j, 0, TP_PROGRESS_MAX, &v)) {
            out->progress = v;
        } else {
            plogLine("test-profile", "\"progress\" skipped: a whole number from 0 to %d\n", TP_PROGRESS_MAX);
        }
    }
    if ((j = extJsonGet(&root, "flags")) != NULL) {
        parseFlags(j, out);
    }
    if ((j = extJsonGet(&root, "modVars")) != NULL) {
        parseVars(j, out);
    }
    extJsonFree(&root);
    return 0;
}

int tpLoad(const char *path, const TpHost *host, TestProfile *out, char *err, size_t errCap) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long size;
    int rc;

    if (f == NULL) {
        snprintf(err, errCap, "cannot read %s", path);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0 || size > (1L << 20) || (buf = (uint8_t *)malloc((size_t)size + 1)) == NULL) {
        fclose(f);
        snprintf(err, errCap, "cannot read %s (empty or too large)", path);
        return -1;
    }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(buf);
        snprintf(err, errCap, "cannot read %s", path);
        return -1;
    }
    fclose(f);
    rc = tpParse(buf, (size_t)size, host, out, err, errCap);
    free(buf);
    return rc;
}

static int heldAt(const TpUnlocked *out, int n, int id) {
    int i;

    for (i = 0; i < n; i++) {
        if (out[i].id == id) {
            return i;
        }
    }
    return -1;
}

int tpPlanForms(const TpEvolution *list, int n, int nHeld, int level, int (*statOf)(int stat, void *ctx), void *ctx, int target, TpUnlocked *out,
                int outCap) {
    int count = nHeld, i, k, found, start[256];

    if (nHeld < 0 || nHeld > outCap || nHeld > 256) {
        return 0;
    }
    for (i = 0; i < nHeld; i++) {
        out[i].needId[0] = out[i].needId[1] = out[i].needLevel[0] = out[i].needLevel[1] = 0;
        start[i] = out[i].level;
    }
    do {
        found = 0;
        for (i = 0; i < n && count < outCap && !found; i++) {
            int ok = list[i].digimon > 0 && heldAt(out, count, list[i].digimon) < 0;

            if (ok && list[i].stat != 0 && (statOf == NULL || statOf(list[i].stat, ctx) < list[i].value)) {
                ok = 0;
            }
            for (k = 0; ok && k < 2; k++) {
                int at;

                if (list[i].needDigimon[k] == 0) {
                    continue;
                }
                at = heldAt(out, count, list[i].needDigimon[k]);
                ok = at >= 0 && (out[at].level >= list[i].needLevel[k] || list[i].needLevel[k] <= level);
            }
            if (!ok) {
                continue;
            }
            memset(&out[count], 0, sizeof out[count]);
            out[count].id = list[i].digimon;
            out[count].level = 1;
            for (k = 0; k < 2; k++) {
                if (list[i].needDigimon[k] != 0) {
                    int at = heldAt(out, count, list[i].needDigimon[k]);

                    out[count].needId[k] = list[i].needDigimon[k];
                    out[count].needLevel[k] = list[i].needLevel[k];
                    if (out[at].level < list[i].needLevel[k]) {
                        out[at].level = list[i].needLevel[k];
                    }
                }
            }
            count++;
            found = 1;
        }
    } while (found);
    if (target >= 0 && heldAt(out, count, target) >= nHeld && count <= 256) {
        int keep[256] = {0}, w = 0;

        keep[heldAt(out, count, target)] = 1;
        for (i = count - 1; i >= nHeld; i--) {
            for (k = 0; keep[i] && k < 2; k++) {
                int at = out[i].needId[k] != 0 ? heldAt(out, count, out[i].needId[k]) : -1;

                if (at >= 0) {
                    keep[at] = 1;
                }
            }
        }
        for (i = 0; i < nHeld; i++) {
            keep[i] = 1;
        }
        for (i = 0; i < count; i++) {
            if (keep[i]) {
                out[w++] = out[i];
            }
        }
        count = w;
        for (i = 0; i < count; i++) { /* the levels only the dropped entries asked for go */
            out[i].level = i < nHeld ? start[i] : 1;
        }
        for (i = nHeld; i < count; i++) {
            for (k = 0; k < 2; k++) {
                int at = out[i].needId[k] != 0 ? heldAt(out, count, out[i].needId[k]) : -1;

                if (at >= 0 && out[at].level < out[i].needLevel[k]) {
                    out[at].level = out[i].needLevel[k];
                }
            }
        }
    }
    return count;
}
