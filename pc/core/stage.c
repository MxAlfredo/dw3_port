/*
 * The headless stage model: load, validate and save a stage-v2 folder (see stage.h). Portable C99, libc only.
 */

#include "stage.h"

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "png_write.h"

/* maxTriggerSlots is 32: a cell of the triggers plane is direction << 5 | slot, the field reads the slot as `cell & 0x1F` (src/field/field_mode/trigger.c:33) and
 * indexes the stage's slot table with it (trigger.c:35), so slots 0..31 can all be named. Only the cell value 0 means "no trigger" (trigger.c:29), so slot 0 is
 * named by a cell with a direction (32..255), never by a cell of 0. */
const CoreEngineLimits coreEngineLimits = {255, 128, 255, 32, 8};

#define INT_LIM 2147483647L

#define NLISTS 6
static const char *const kListNames[NLISTS] = {"spawns", "slots", "actors", "events", "battles", "objects"};

static CoreItemList *listOf(CoreStage *s, int k) {
    CoreItemList *all[NLISTS];

    all[0] = &s->spawns;
    all[1] = &s->slots;
    all[2] = &s->actors;
    all[3] = &s->events;
    all[4] = &s->battles;
    all[5] = &s->objects;
    return all[k];
}

static const CoreItemList *listOfConst(const CoreStage *s, int k) {
    return listOf((CoreStage *)s, k);
}

static void say(char *err, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void say(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;

    if (!err || !cap) return;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

static char *dupString(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = (char *)malloc(n);

    if (d != NULL) memcpy(d, s, n);
    return d;
}

static int isWhole(const ExtJson *j, long lo, long hi) {
    return j != NULL && j->t == 0 && extWhole(j->num, lo, hi);
}

/* ---- the model ---- */

void coreStageInit(CoreStage *s) {
    memset(s, 0, sizeof *s);
    s->format = dupString(CORE_STAGE_FORMAT);
    s->other.t = 2;
    s->spotsRest.t = 2;
    s->spotsAddPos = -1;
}

static void itemFree(CoreItem *it) {
    free(it->id);
    extJsonFree(&it->rest);
}

static void listFree(CoreItemList *l) {
    int i;

    for (i = 0; i < l->n; i++) itemFree(&l->v[i]);
    free(l->v);
    memset(l, 0, sizeof *l);
}

void coreStageFree(CoreStage *s) {
    int k;

    free(s->schema);
    free(s->format);
    extJsonFree(&s->other);
    for (k = 0; k < NLISTS; k++) listFree(listOf(s, k));
    extJsonFree(&s->spotsRest);
    listFree(&s->hiddenSpots);
    pngImageFree(&s->floor);
    pngImageFree(&s->floor1);
    pngImageFree(&s->floorBase);
    pngImageFree(&s->floor1Base);
    free(s->floorCover);
    pngImageFree(&s->triggers);
    pngImageFree(&s->areas);
    pngImageFree(&s->background);
    for (k = 0; k < s->nFiles; k++) free(s->files[k].data);
    free(s->files);
    free(s->materials);
    memset(s, 0, sizeof *s);
}

const CoreStageFile *coreStageFileGet(const CoreStage *s, const char *name) {
    int i;

    for (i = 0; i < s->nFiles; i++)
        if (strcmp(s->files[i].name, name) == 0) return &s->files[i];
    return NULL;
}

int coreStageFileSet(CoreStage *s, const char *name, const uint8_t *data, size_t len) {
    int i;

    if (strlen(name) >= sizeof s->files[0].name) return -1;
    for (i = 0; i < s->nFiles; i++) {
        if (strcmp(s->files[i].name, name) == 0) break;
    }
    if (len == 0) {
        if (i < s->nFiles) {
            free(s->files[i].data);
            memmove(&s->files[i], &s->files[i + 1], sizeof(CoreStageFile) * (size_t)(s->nFiles - i - 1));
            s->nFiles--;
        }
        return 0;
    }
    if (i == s->nFiles) {
        CoreStageFile *nv = (CoreStageFile *)realloc(s->files, sizeof(CoreStageFile) * (size_t)(s->nFiles + 1));

        if (nv == NULL) return -1;
        s->files = nv;
        memset(&s->files[i], 0, sizeof s->files[i]);
        snprintf(s->files[i].name, sizeof s->files[i].name, "%s", name);
        s->nFiles++;
    }
    {
        uint8_t *copy = (uint8_t *)malloc(len);

        if (copy == NULL) return -1;
        memcpy(copy, data, len);
        free(s->files[i].data);
        s->files[i].data = copy;
        s->files[i].len = len;
    }
    return 0;
}

/* ---- loading: members move from the parsed tree into the model ---- */

/* moves member i of `o` to the end of the object `rest`; 0, or -1 out of memory (nothing moved) */
static int moveMember(ExtJson *o, int i, ExtJson *rest) {
    char **nk = (char **)realloc(rest->keys, sizeof(char *) * (size_t)(rest->n + 1));
    ExtJson *nv;

    if (nk == NULL) return -1;
    rest->keys = nk;
    nv = (ExtJson *)realloc(rest->v, sizeof(ExtJson) * (size_t)(rest->n + 1));
    if (nv == NULL) return -1;
    rest->v = nv;
    rest->keys[rest->n] = o->keys[i];
    rest->v[rest->n] = o->v[i];
    rest->n++;
    o->keys[i] = NULL;
    memset(&o->v[i], 0, sizeof o->v[i]);
    return 0;
}

/* drops member i of `o` (its key and value) */
static void dropMember(ExtJson *o, int i) {
    free(o->keys[i]);
    o->keys[i] = NULL;
    extJsonFree(&o->v[i]);
}

/* {x, y, w, h[, facing]} of whole numbers and nothing else; 0 when the object is anything different */
static int parseArea(const ExtJson *a, CoreArea *out) {
    const ExtJson *x, *y, *w, *h, *f;
    int i;

    if (a->t != 2) return 0;
    for (i = 0; i < a->n; i++) {
        const char *k = a->keys[i];

        if (strcmp(k, "x") && strcmp(k, "y") && strcmp(k, "w") && strcmp(k, "h") && strcmp(k, "facing")) return 0;
    }
    x = extJsonGet(a, "x");
    y = extJsonGet(a, "y");
    w = extJsonGet(a, "w");
    h = extJsonGet(a, "h");
    f = extJsonGet(a, "facing");
    if (!isWhole(x, -INT_LIM, INT_LIM) || !isWhole(y, -INT_LIM, INT_LIM) || !isWhole(w, -INT_LIM, INT_LIM) || !isWhole(h, -INT_LIM, INT_LIM)) return 0;
    if (f != NULL && !isWhole(f, -INT_LIM, INT_LIM)) return 0;
    out->x = (int)x->num;
    out->y = (int)y->num;
    out->w = (int)w->num;
    out->h = (int)h->num;
    out->hasFacing = f != NULL;
    out->facing = f != NULL ? (int)f->num : 0;
    return 1;
}

/* Fills `it` from the object `o`, emptying it. 0, or -1 out of memory. */
static int loadItem(ExtJson *o, CoreItem *it) {
    int i;

    memset(it, 0, sizeof *it);
    it->rest.t = 2;
    for (i = 0; i < o->n; i++) {
        const char *k = o->keys[i];
        ExtJson *v = &o->v[i];

        if (!strcmp(k, "id") && v->t == 1 && v->str != NULL && it->id == NULL) {
            it->id = v->str;
            v->str = NULL;
            dropMember(o, i);
        } else if (!strcmp(k, "x") && isWhole(v, -INT_LIM, INT_LIM) && !it->hasX) {
            it->hasX = 1;
            it->x = (int)v->num;
            dropMember(o, i);
        } else if (!strcmp(k, "y") && isWhole(v, -INT_LIM, INT_LIM) && !it->hasY) {
            it->hasY = 1;
            it->y = (int)v->num;
            dropMember(o, i);
        } else if (!strcmp(k, "dir") && isWhole(v, -INT_LIM, INT_LIM) && !it->hasDir) {
            it->hasDir = 1;
            it->dir = (int)v->num;
            dropMember(o, i);
        } else if (!strcmp(k, "area") && !it->hasArea && parseArea(v, &it->area)) {
            it->hasArea = 1;
            dropMember(o, i);
        } else if (moveMember(o, i, &it->rest)) {
            return -1;
        }
    }
    return 0;
}

static int listIsObjects(const ExtJson *a) {
    int i;

    if (a->t != 4) return 0;
    for (i = 0; i < a->n; i++) if (a->v[i].t != 2) return 0;
    return 1;
}

static int loadList(ExtJson *a, CoreItemList *l) {
    int i;

    l->v = (CoreItem *)calloc((size_t)(a->n > 0 ? a->n : 1), sizeof(CoreItem));
    if (l->v == NULL) return -1;
    for (i = 0; i < a->n; i++) {
        if (loadItem(&a->v[i], &l->v[i])) return -1;
        l->n = i + 1;
    }
    return 0;
}

static int listIndex(const char *key) {
    int k;

    for (k = 0; k < NLISTS; k++) if (!strcmp(key, kListNames[k])) return k;
    return -1;
}

/* Reads the parsed stage.json into the model. 0, or -1 out of memory. */
static int takeRoot(CoreStage *s, ExtJson *root) {
    int i, rc;

    for (i = 0; i < root->n; i++) {
        const char *k = root->keys[i];
        ExtJson *v = &root->v[i];
        int li = listIndex(k);

        if (!strcmp(k, "$schema") && v->t == 1 && v->str != NULL && s->schema == NULL) {
            s->schema = v->str;
            v->str = NULL;
            dropMember(root, i);
        } else if (!strcmp(k, "format") && v->t == 1 && v->str != NULL) {
            free(s->format);
            s->format = v->str;
            v->str = NULL;
            dropMember(root, i);
        } else if (!strcmp(k, "textFile") && isWhole(v, -INT_LIM, INT_LIM) && !s->hasTextFile) {
            s->hasTextFile = 1;
            s->textFile = (int)v->num;
            dropMember(root, i);
        } else if (!strcmp(k, "soundBank") && isWhole(v, -INT_LIM, INT_LIM) && !s->hasSoundBank) {
            s->hasSoundBank = 1;
            s->soundBank = (int)v->num;
            dropMember(root, i);
        } else if (li >= 0 && listOf(s, li)->v == NULL && listIsObjects(v)) {
            if (loadList(v, listOf(s, li))) return -1;
            dropMember(root, i);
        } else if (!strcmp(k, "hiddenSpots") && !s->hasSpots && v->t == 2 && (rc = coreStageSpotsRead(s, v, s->other.n)) <= 0) {
            if (rc < 0) return -1;
            dropMember(root, i);
        } else if (moveMember(root, i, &s->other)) {
            return -1;
        }
    }
    return 0;
}

static int readFile(const char *path, uint8_t **data, size_t *len) {
    FILE *f = fopen(path, "rb");
    size_t cap = 4096, n = 0;
    uint8_t *buf;

    if (f == NULL) return errno == ENOENT ? 1 : -1;
    buf = (uint8_t *)malloc(cap);
    while (buf != NULL) {
        size_t got;

        if (n == cap) {
            uint8_t *nb = (uint8_t *)realloc(buf, cap * 2);

            if (nb == NULL) { free(buf); buf = NULL; break; }
            buf = nb;
            cap *= 2;
        }
        got = fread(buf + n, 1, cap - n, f);
        if (got == 0) break;
        n += got;
    }
    fclose(f);
    if (buf == NULL) return -1;
    *data = buf;
    *len = n;
    return 0;
}

/* Reads one plane. An absent optional file leaves *im empty with 0; a file that is there and wrong is -1 with err. */
static int readPlane(const char *dir, const char *name, int required, int picture, PngImage *im, char *err, size_t cap) {
    char path[1500], why[200];
    uint8_t *data = NULL;
    size_t len = 0;
    int rc;

    snprintf(path, sizeof path, "%s/%s", dir, name);
    rc = readFile(path, &data, &len);
    if (rc == 1 && !required) return 0;
    if (rc != 0) {
        say(err, cap, "%s: the file could not be read", path);
        return -1;
    }
    why[0] = '\0';
    rc = picture ? pngReadPicture(data, len, im, why, sizeof why) : pngReadIndexed(data, len, im, why, sizeof why);
    free(data);
    if (rc) {
        say(err, cap, "%s: %s (an indexed PNG is needed: colour type 3, not interlaced)", path, why[0] ? why : "not a PNG the reader knows");
        return -1;
    }
    return 0;
}

/* the mask PNGs the parts name, read as they are (a missing or unreadable one stays out: the validator and the game say so) */
static void loadMasks(CoreStage *s, const char *dir) {
    CoreBackgroundPart *parts;
    int n = coreStageBackgroundPartList(s, &parts, NULL), i;

    for (i = 0; i < n; i++) {
        char path[1500];
        uint8_t *data = NULL;
        size_t len = 0;

        if (parts[i].mask[0] == '\0' || coreStageFileGet(s, parts[i].mask) != NULL) continue;
        snprintf(path, sizeof path, "%s/%s", dir, parts[i].mask);
        if (readFile(path, &data, &len) != 0) continue;
        if (len > 0) coreStageFileSet(s, parts[i].mask, data, len);
        free(data);
    }
    free(parts);
}

int coreStageLoad(CoreStage *s, const char *dir, char *err, size_t errSize) {
    char path[1500];
    uint8_t *data = NULL;
    size_t len = 0;
    ExtJson root;
    int rc;

    coreStageInit(s);
    snprintf(path, sizeof path, "%s/" CORE_STAGE_FILE, dir);
    if (readFile(path, &data, &len) != 0) {
        say(err, errSize, "%s: the file could not be read", path);
        goto fail;
    }
    rc = extJsonParse(data, len, &root);
    free(data);
    if (rc) {
        say(err, errSize, "%s: not a JSON object", path);
        goto fail;
    }
    rc = takeRoot(s, &root);
    extJsonFree(&root);
    if (rc) {
        say(err, errSize, "out of memory");
        goto fail;
    }
    if (readPlane(dir, "floor.png", 1, 0, &s->floor, err, errSize) || readPlane(dir, "floor1.png", 0, 0, &s->floor1, err, errSize) || readPlane(dir, "areas.png", 0, 0, &s->areas, err, errSize) ||
        readPlane(dir, "triggers.png", 0, 0, &s->triggers, err, errSize) || readPlane(dir, "background.png", 0, 0, &s->background, err, errSize))
        goto fail;
    loadMasks(s, dir);
    coreStageResolveMaterials(s, dir);
    return 0;
fail:
    coreStageFree(s);
    return -1;
}


/* ---- an exported original stage (stage-v1 version 5) as a CoreStage ---- */

/* appends `v` (taken, not copied) as member `key` of the object `o`; 0, or -1 out of memory */
static int putMember(ExtJson *o, const char *key, ExtJson *v) {
    char **nk = (char **)realloc(o->keys, sizeof(char *) * (size_t)(o->n + 1));
    ExtJson *nv;

    if (nk == NULL) return -1;
    o->keys = nk;
    nv = (ExtJson *)realloc(o->v, sizeof(ExtJson) * (size_t)(o->n + 1));
    if (nv == NULL) return -1;
    o->v = nv;
    o->keys[o->n] = dupString(key);
    if (o->keys[o->n] == NULL) return -1;
    o->v[o->n] = *v;
    o->n++;
    return 0;
}

/* appends the object `o` (emptied) to `l` as an item; an item without a valid string id gets `autoId` */
static int addOriginalItem(CoreItemList *l, ExtJson *o, const char *autoId) {
    CoreItem *nv = (CoreItem *)realloc(l->v, sizeof(CoreItem) * (size_t)(l->n + 1));
    CoreItem *it;
    const ExtJson *key;

    if (nv == NULL) return -1;
    l->v = nv;
    it = &l->v[l->n];
    if (loadItem(o, it)) return -1;
    l->n++;
    if (it->id == NULL) {
        key = extJsonGet(&it->rest, "key");
        it->id = dupString(key != NULL && key->t == 1 && key->str != NULL && extValidKey(key->str) ? key->str : autoId);
        if (it->id == NULL) return -1;
    }
    return 0;
}

/* every object of the list `name` of `root` becomes an item `<prefix>-<n>`, n being its "index" or "id" number when it has one, else its place */
static int originalList(ExtJson *root, const char *name, const char *prefix, CoreItemList *l) {
    ExtJson *a = (ExtJson *)extJsonGet(root, name);
    int i;

    if (a == NULL || a->t != 4) return 0;
    for (i = 0; i < a->n; i++) {
        char id[48];
        const ExtJson *num;
        int n = i;

        if (a->v[i].t != 2) continue;
        num = extJsonGet(&a->v[i], "index");
        if (num == NULL) num = extJsonGet(&a->v[i], "id");
        if (num != NULL && isWhole(num, 0, 999999)) n = (int)num->num;
        snprintf(id, sizeof id, "%s-%d", prefix, n);
        if (addOriginalItem(l, &a->v[i], id)) return -1;
    }
    return 0;
}

int coreStageFromOriginal(const char *dir, CoreStage *s, char *why, size_t whySize) {
    char path[1500];
    uint8_t *data = NULL;
    size_t len = 0;
    ExtJson root, orig;
    const ExtJson *j;
    int rc, i;

    coreStageInit(s);
    snprintf(path, sizeof path, "%s/" CORE_STAGE_FILE, dir);
    if (readFile(path, &data, &len) != 0) {
        say(why, whySize, "%s: the file could not be read", path);
        goto fail;
    }
    rc = extJsonParse(data, len, &root);
    free(data);
    if (rc) {
        say(why, whySize, "%s: not a JSON object", path);
        goto fail;
    }
    rc = 0;
    memset(&orig, 0, sizeof orig);
    orig.t = 2;
    if ((j = extJsonGet(&root, "stage")) != NULL && isWhole(j, 0, 65535)) {
        ExtJson v;

        memset(&v, 0, sizeof v);
        v.num = j->num;
        rc |= putMember(&orig, "stage", &v);
    }
    if ((j = extJsonGet(&root, "name")) != NULL && j->t == 1 && j->str != NULL) {
        ExtJson v;

        memset(&v, 0, sizeof v);
        v.t = 1;
        v.str = dupString(j->str);
        rc |= v.str == NULL || putMember(&orig, "name", &v);
    }
    if (rc || putMember(&s->other, "original", &orig)) {
        extJsonFree(&orig);
        extJsonFree(&root);
        say(why, whySize, "out of memory");
        goto fail;
    }
    if ((j = extJsonGet(&root, "textFile")) != NULL && isWhole(j, 1, 65535)) s->hasTextFile = 1, s->textFile = (int)j->num;
    if ((j = extJsonGet(&root, "soundBank")) != NULL && isWhole(j, 0, 255)) s->hasSoundBank = 1, s->soundBank = (int)j->num;
    /* music is the game's MUSIC(bank, track) word (include/engine/sound.h) and spriteColor four numbers: kept in the stage-v2 shapes, for a copy */
    if ((j = extJsonGet(&root, "music")) != NULL && isWhole(j, 0, 2147483647L) && ((long)j->num & 0x60000000L) == 0x60000000L && ((long)j->num & 0x3FFFF) <= 65535) {
        ExtJson m, v;

        memset(&m, 0, sizeof m);
        m.t = 2;
        memset(&v, 0, sizeof v);
        v.num = (double)(((long)j->num >> 18) & 0xFF);
        rc |= putMember(&m, "bank", &v);
        memset(&v, 0, sizeof v);
        v.num = (double)((long)j->num & 0x3FFFF);
        rc |= putMember(&m, "track", &v);
        rc |= putMember(&s->other, "music", &m);
    }
    if ((j = extJsonGet(&root, "spriteColor")) != NULL && j->t == 4 && j->n == 4) {
        int ok = 1, any = 0, k;

        for (k = 0; k < 4; k++) {
            ok = ok && isWhole(&j->v[k], 0, 255);
            any = any || (isWhole(&j->v[k], 1, 255));
        }
        if (ok && any) {
            ExtJson l;

            memset(&l, 0, sizeof l);
            l.t = 4;
            l.v = (ExtJson *)calloc(4, sizeof(ExtJson));
            if (l.v == NULL) rc = -1;
            else {
                l.n = 4;
                for (k = 0; k < 4; k++) l.v[k].num = j->v[k].num;
                rc |= putMember(&s->other, "spriteColor", &l);
            }
        }
    }
    /* the spawn: start is in pixels x 256 */
    {
        const ExtJson *st = extJsonGet(&root, "start");
        const ExtJson *sx = st != NULL ? extJsonGet(st, "x") : NULL, *sy = st != NULL ? extJsonGet(st, "y") : NULL, *sd = st != NULL ? extJsonGet(st, "dir") : NULL;

        if (isWhole(sx, 0, INT_LIM) && isWhole(sy, 0, INT_LIM)) {
            CoreItem *sp = (CoreItem *)calloc(1, sizeof(CoreItem));

            if (sp == NULL) rc = -1;
            else {
                sp->id = dupString("start");
                sp->rest.t = 2;
                sp->hasX = sp->hasY = 1;
                sp->x = (int)((long)sx->num / 256);
                sp->y = (int)((long)sy->num / 256);
                if (isWhole(sd, 0, 7)) sp->hasDir = 1, sp->dir = (int)sd->num;
                s->spawns.v = sp;
                s->spawns.n = 1;
                if (sp->id == NULL) rc = -1;
            }
        }
    }
    if (!rc) rc = originalList(&root, "slots", "slot", &s->slots) || originalList(&root, "actors", "actor", &s->actors) ||
                  originalList(&root, "events", "event", &s->events) || originalList(&root, "objects", "obj", &s->objects);
    if (!rc) {
        /* battles is {place, serial, areas: [{area, rate, slots}]}: one item an area */
        const ExtJson *b = extJsonGet(&root, "battles");
        ExtJson *ar = b != NULL && b->t == 2 ? (ExtJson *)extJsonGet(b, "areas") : NULL;

        for (i = 0; ar != NULL && ar->t == 4 && i < ar->n && !rc; i++) {
            char id[48];
            const ExtJson *num = ar->v[i].t == 2 ? extJsonGet(&ar->v[i], "area") : NULL;

            if (ar->v[i].t != 2) continue;
            snprintf(id, sizeof id, "battle-%d", num != NULL && isWhole(num, 0, 999999) ? (int)num->num : i + 1);
            rc = addOriginalItem(&s->battles, &ar->v[i], id);
        }
    }
    extJsonFree(&root);
    if (rc) {
        say(why, whySize, "out of memory");
        goto fail;
    }
    if (readPlane(dir, "floor.png", 1, 0, &s->floor, why, whySize) || readPlane(dir, "floor1.png", 0, 0, &s->floor1, why, whySize) ||
        readPlane(dir, "areas.png", 0, 0, &s->areas, why, whySize) || readPlane(dir, "triggers.png", 0, 0, &s->triggers, why, whySize) ||
        readPlane(dir, "background.png", 0, 1, &s->background, why, whySize)) {
        goto fail;
    }
    return 0;
fail:
    coreStageFree(s);
    return -1;
}


int coreStageOriginalNumber(const CoreStage *s) {
    const ExtJson *o = extJsonGet(&s->other, "original"), *n = o != NULL ? extJsonGet(o, "stage") : NULL;

    return isWhole(n, 1, 65535) ? (int)n->num : 0;
}

int coreStageBackgroundStage(const CoreStage *s) {
    const ExtJson *b = extJsonGet(&s->other, "background"), *n = b != NULL ? extJsonGet(b, "stage") : NULL;

    return isWhole(n, 1, 65535) ? (int)n->num : 0;
}

int coreStageObjectSheet(const CoreStage *s) {
    const ExtJson *n = extJsonGet(&s->other, "objectSheet");

    return isWhole(n, 1, 65535) ? (int)n->num : 0;
}

int coreObjectSheet(const CoreStage *s, const CoreItem *it) {
    const ExtJson *n = extJsonGet(&it->rest, "sheet");

    return isWhole(n, 1, 65535) ? (int)n->num : coreStageObjectSheet(s);
}

int coreStageSheets(const CoreStage *s, int *out, int cap) {
    int i, k, n = 0;

    for (i = 0; i < s->objects.n; i++) {
        int sh = coreObjectSheet(s, &s->objects.v[i]), seen = 0;

        for (k = 0; k < n && !seen; k++) seen = out[k] == sh;
        if (sh != 0 && !seen && n < cap) out[n++] = sh;
    }
    return n;
}

int coreStageObjectPictures(const CoreStage *s) {
    static unsigned char used[CORE_OBJECT_SHEETS_MAX + 1][256];
    int sheets[CORE_OBJECT_SHEETS_MAX + 1], n = coreStageSheets(s, sheets, CORE_OBJECT_SHEETS_MAX + 1), i, k, f, total = 0;

    memset(used, 0, sizeof used);
    for (i = 0; i < s->objects.n; i++) {
        const CoreItem *it = &s->objects.v[i];
        const ExtJson *fr = extJsonGet(&it->rest, "frame"), *cy = extJsonGet(&it->rest, "cycle"), *c0 = extJsonGet(&it->rest, "cycleFirst"), *c1 = extJsonGet(&it->rest, "cycleLast"), *an = extJsonGet(&it->rest, "anim");
        int sh = coreObjectSheet(s, it), a, b;

        if ((an != NULL && isWhole(an, 255, 255)) || !isWhole(fr, 0, 255)) continue;
        for (k = 0; k < n && sheets[k] != sh; k++) {
        }
        if (k == n) continue;
        a = b = (int)fr->num;
        if (cy != NULL && isWhole(cy, 1, 1) && isWhole(c0, 0, 255) && isWhole(c1, 0, 255)) {
            if ((int)c0->num < a) a = (int)c0->num;
            if ((int)c1->num > b) b = (int)c1->num;
        }
        for (f = a; f <= b; f++) used[k][f] = 1;
    }
    for (k = 0; k < n; k++)
        for (f = 0; f < 256; f++) total += used[k][f];
    return total;
}

/* ---- materials (W16c) ---- */

static int refCharOk(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; }

int coreMaterialRefOk(const char *ref) {
    const char *colon = ref != NULL ? strchr(ref, ':') : NULL, *c;

    if (colon == NULL || colon == ref || colon[1] == '\0' || strlen(ref) >= CORE_MATERIAL_MAX) return 0;
    for (c = ref; *c != '\0'; c++) {
        if (c != colon && !refCharOk(*c)) return 0;
    }
    return strchr(colon + 1, ':') == NULL;
}

int coreMaterialSizeOk(int w, int h) { return w == h && w >= 8 && w <= 128 && 128 % w == 0; }

int coreMaterialFloorOk(int floor) { return (floor >= 0 && floor <= 7) || (floor >= 16 && floor <= 23); }

int coreMaterialPathAt(const char *modsDir, const char *ref, char *out, size_t cap) {
    const char *colon;
    int n;

    if (!coreMaterialRefOk(ref)) return -1;
    colon = strchr(ref, ':');
    n = snprintf(out, cap, "%s/%.*s/materials/%s", modsDir, (int)(colon - ref), ref, colon + 1);
    return n < 0 || (size_t)n >= cap ? -1 : 0;
}

int coreMaterialPath(const char *stageDir, const char *ref, char *out, size_t cap) {
    char modsDir[1500];
    int n = snprintf(modsDir, sizeof modsDir, "%s/../../..", stageDir);

    return n < 0 || (size_t)n >= sizeof modsDir ? -1 : coreMaterialPathAt(modsDir, ref, out, cap);
}

/* the PNG header and the .json of the material whose path (no extension) is `base` */
static void readMaterialFiles(const char *base, const char *ref, CoreMaterial *out) {
    char path[1560], why[80];
    uint8_t *data = NULL;
    size_t len = 0;

    memset(out, 0, sizeof *out);
    out->floor = -1;
    snprintf(out->ref, sizeof out->ref, "%s", ref);
    snprintf(path, sizeof path, "%s.png", base);
    if (readFile(path, &data, &len) == 0) {
        PngImage im;

        memset(&im, 0, sizeof im);
        if (pngReadIndexed(data, len, &im, why, sizeof why) == 0) {
            out->w = im.w;
            out->h = im.h;
            if (coreMaterialSizeOk(im.w, im.h)) out->size = im.w;
        }
        pngImageFree(&im);
        free(data);
    }
    snprintf(path, sizeof path, "%s.json", base);
    data = NULL;
    if (readFile(path, &data, &len) == 0) {
        ExtJson root;

        if (extJsonParse(data, len, &root) == 0) {
            const ExtJson *f = extJsonGet(&root, "floor");

            if (root.t == 2 && isWhole(f, 0, 255) && coreMaterialFloorOk((int)f->num)) out->floor = (int)f->num;
            extJsonFree(&root);
        }
        free(data);
    }
}

int coreMaterialRead(const char *stageDir, const char *ref, CoreMaterial *out) {
    char base[1500];

    memset(out, 0, sizeof *out);
    out->floor = -1;
    if (coreMaterialPath(stageDir, ref, base, sizeof base) != 0) return -1;
    readMaterialFiles(base, ref, out);
    return 0;
}

int coreMaterialReadAt(const char *modsDir, const char *ref, CoreMaterial *out) {
    char base[1500];

    memset(out, 0, sizeof *out);
    out->floor = -1;
    if (coreMaterialPathAt(modsDir, ref, base, sizeof base) != 0) return -1;
    readMaterialFiles(base, ref, out);
    return 0;
}

const CoreMaterial *coreStageMaterial(const CoreStage *s, const char *ref) {
    int i;

    for (i = 0; i < s->nMaterials; i++) {
        if (strcmp(s->materials[i].ref, ref) == 0) return &s->materials[i];
    }
    return NULL;
}

/* the materials the parts name, each once (an entry that is not a well formed ref is left to the validator) */
void coreStageResolveMaterials(CoreStage *s, const char *stageDir) {
    const ExtJson *l = extJsonGet(&s->other, "backgroundParts");
    int i;

    free(s->materials);
    s->materials = NULL;
    s->nMaterials = 0;
    if (l == NULL || l->t != 4 || stageDir == NULL || stageDir[0] == '\0') return;
    for (i = 0; i < l->n; i++) {
        const ExtJson *m = l->v[i].t == 2 ? extJsonGet(&l->v[i], "material") : NULL;
        CoreMaterial mat, *nv;

        if (m == NULL || m->t != 1 || m->str == NULL || coreStageMaterial(s, m->str) != NULL || coreMaterialRead(stageDir, m->str, &mat) != 0) continue;
        nv = (CoreMaterial *)realloc(s->materials, sizeof(CoreMaterial) * (size_t)(s->nMaterials + 1));
        if (nv == NULL) return;
        s->materials = nv;
        s->materials[s->nMaterials++] = mat;
    }
}

/* one entry of "backgroundParts" read; 0 when its shape is wrong (the validator names the member). A part of a material that is not resolved reads with a 0 size rectangle. */
static int readPart(const CoreStage *cs, const ExtJson *e, CoreBackgroundPart *o) {
    const ExtJson *st = extJsonGet(e, "stage"), *fr = extJsonGet(e, "from"), *to = extJsonGet(e, "to"), *mk = extJsonGet(e, "mask"), *rp = extJsonGet(e, "repeat");
    const ExtJson *mat = e->t == 2 ? extJsonGet(e, "material") : NULL;
    int i;

    memset(o, 0, sizeof *o);
    if (e->t != 2 || to == NULL || to->t != 4 || to->n != 2) return 0;
    if (mat != NULL) { /* a material: no "stage"; "from" is optional (a rectangle of the tile) */
        if (st != NULL || mat->t != 1 || mat->str == NULL || !coreMaterialRefOk(mat->str)) return 0;
        if (fr != NULL && (fr->t != 4 || fr->n != 4)) return 0;
    } else if (!isWhole(st, 1, 65535) || fr == NULL || fr->t != 4 || fr->n != 4) {
        return 0;
    }
    for (i = 0; fr != NULL && i < 4; i++) {
        if (!isWhole(&fr->v[i], i < 2 ? 0 : 1, 65535)) return 0;
    }
    for (i = 0; i < 2; i++) {
        if (!isWhole(&to->v[i], 0, 65535)) return 0;
    }
    if (mk != NULL && (mk->t != 1 || mk->str == NULL || strlen(mk->str) >= CORE_MASK_MAX)) return 0;
    o->rx = o->ry = 1;
    if (rp != NULL) {
        if (rp->t != 4 || rp->n != 2 || !isWhole(&rp->v[0], 1, CORE_REPEAT_MAX) || !isWhole(&rp->v[1], 1, CORE_REPEAT_MAX)) return 0;
        o->rx = (int)rp->v[0].num;
        o->ry = (int)rp->v[1].num;
    }
    if (mat != NULL) {
        const CoreMaterial *m = cs != NULL ? coreStageMaterial(cs, mat->str) : NULL;

        snprintf(o->material, sizeof o->material, "%s", mat->str);
        o->fw = o->fh = m != NULL ? m->size : 0;
    } else {
        o->stage = (int)st->num;
    }
    if (fr != NULL) {
        o->fx = (int)fr->v[0].num;
        o->fy = (int)fr->v[1].num;
        o->fw = (int)fr->v[2].num;
        o->fh = (int)fr->v[3].num;
    }
    o->tx = (int)to->v[0].num;
    o->ty = (int)to->v[1].num;
    if (mk != NULL) snprintf(o->mask, sizeof o->mask, "%s", mk->str);
    return 1;
}

int coreBackgroundPartWidth(const CoreBackgroundPart *q) { return q->fw * (q->rx > 1 ? q->rx : 1); }
int coreBackgroundPartHeight(const CoreBackgroundPart *q) { return q->fh * (q->ry > 1 ? q->ry : 1); }

int coreStageBackgroundPartList(const CoreStage *s, CoreBackgroundPart **out, int *listed) {
    const ExtJson *l = extJsonGet(&s->other, "backgroundParts");
    CoreBackgroundPart *all;
    int i, n = 0;

    *out = NULL;
    if (listed != NULL) *listed = 0;
    if (l == NULL || l->t != 4) return 0;
    if (listed != NULL) *listed = l->n;
    if (l->n <= 0 || (all = (CoreBackgroundPart *)calloc((size_t)l->n, sizeof *all)) == NULL) return 0;
    for (i = 0; i < l->n; i++) {
        if (readPart(s, &l->v[i], &all[n])) n++;
    }
    *out = all;
    return n;
}

/* ---- a copy of an original stage as a new stage (ADR-019 section 3) ---- */

static int cloneJson(const ExtJson *src, ExtJson *dst) {
    int i;

    memset(dst, 0, sizeof *dst);
    dst->t = src->t;
    dst->num = src->num;
    if (src->str != NULL && (dst->str = dupString(src->str)) == NULL) return -1;
    if (src->n <= 0) return 0;
    dst->v = (ExtJson *)calloc((size_t)src->n, sizeof(ExtJson));
    if (dst->v == NULL) return -1;
    if (src->keys != NULL) {
        dst->keys = (char **)calloc((size_t)src->n, sizeof(char *));
        if (dst->keys == NULL) return -1;
    }
    dst->n = src->n; /* from here a failure frees what was made: the unmade members are zero */
    for (i = 0; i < src->n; i++) {
        if (src->keys != NULL && (dst->keys[i] = dupString(src->keys[i])) == NULL) return -1;
        if (cloneJson(&src->v[i], &dst->v[i])) return -1;
    }
    return 0;
}

static int cloneItem(const CoreItem *src, CoreItem *dst) {
    *dst = *src;
    dst->id = NULL;
    memset(&dst->rest, 0, sizeof dst->rest);
    dst->rest.t = 2;
    if (src->id != NULL && (dst->id = dupString(src->id)) == NULL) return -1;
    return cloneJson(&src->rest, &dst->rest);
}

static int cloneImage(const PngImage *src, PngImage *dst) {
    size_t n;

    *dst = *src;
    dst->px = NULL;
    dst->rgbPx = NULL;
    if (src->px == NULL) return 0;
    n = (size_t)src->w * (size_t)src->h;
    dst->px = (uint8_t *)malloc(n > 0 ? n : 1);
    if (dst->px == NULL) return -1;
    memcpy(dst->px, src->px, n);
    return 0;
}

/* ---- floor by reference (W32, ADR-021 am. 1) ---- */

static int readFloorPart(const ExtJson *e, CoreFloorPart *o) {
    const ExtJson *st = extJsonGet(e, "stage"), *fr = extJsonGet(e, "from"), *to = extJsonGet(e, "to"), *pl = extJsonGet(e, "planes");
    int i;

    memset(o, 0, sizeof *o);
    if (e->t != 2 || to == NULL || to->t != 4 || to->n != 2 || !isWhole(st, 1, 65535) || fr == NULL || fr->t != 4 || fr->n != 4) return 0;
    for (i = 0; i < 4; i++) {
        if (!isWhole(&fr->v[i], i < 2 ? 0 : 1, 65535)) return 0;
    }
    for (i = 0; i < 2; i++) {
        if (!isWhole(&to->v[i], 0, 65535)) return 0;
    }
    o->planes = CORE_FLOOR_PLANE_1 | CORE_FLOOR_PLANE_2;
    if (pl != NULL) {
        if (pl->t != 4 || pl->n < 1 || pl->n > 2) return 0;
        o->planes = 0;
        for (i = 0; i < pl->n; i++) {
            const ExtJson *n = &pl->v[i];

            if (n->t != 1 || n->str == NULL) return 0;
            if (!strcmp(n->str, "floor")) o->planes |= CORE_FLOOR_PLANE_1;
            else if (!strcmp(n->str, "floor1")) o->planes |= CORE_FLOOR_PLANE_2;
            else return 0;
        }
    }
    o->stage = (int)st->num;
    o->fx = (int)fr->v[0].num;
    o->fy = (int)fr->v[1].num;
    o->fw = (int)fr->v[2].num;
    o->fh = (int)fr->v[3].num;
    o->tx = (int)to->v[0].num;
    o->ty = (int)to->v[1].num;
    return 1;
}

int coreStageFloorPartList(const CoreStage *s, CoreFloorPart **out, int *listed) {
    const ExtJson *l = extJsonGet(&s->other, "floorParts");
    CoreFloorPart *all;
    int i, n = 0;

    *out = NULL;
    if (listed != NULL) *listed = 0;
    if (l == NULL || l->t != 4) return 0;
    if (listed != NULL) *listed = l->n;
    if (l->n <= 0 || (all = (CoreFloorPart *)calloc((size_t)l->n, sizeof *all)) == NULL) return 0;
    for (i = 0; i < l->n; i++) {
        if (readFloorPart(&l->v[i], &all[n])) n++;
    }
    *out = all;
    return n;
}

static void floorNote(CoreFloorNote note, void *ud, const char *fmt, ...) {
    char line[300];
    va_list ap;

    if (note == NULL) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    note(ud, line);
}

/* the exported plane `name` of an original stage (an absent file leaves it empty: 0) */
static int readSourceFloor(const char *dataDir, int stage, const char *name, PngImage *im) {
    char dir[1400];

    memset(im, 0, sizeof *im);
    snprintf(dir, sizeof dir, "%s/stages/s%03d", dataDir, stage);
    return readPlane(dir, name, 0, 0, im, NULL, 0) == 0 && im->px != NULL;
}

int coreStageComposeFloor(CoreStage *s, const char *dataDir, int (*stageExists)(int), CoreFloorNote note, void *ud, int *drawn, char *err, size_t errSize) {
    CoreFloorPart *parts;
    PngImage src, src1;
    int n, p, have = 0, have1 = 0, srcStage = -1, rc = 0, copied = 0, x, y;
    const int w = s->floor.w, h = s->floor.h;

    if (drawn != NULL) *drawn = 0;
    memset(&src, 0, sizeof src);
    memset(&src1, 0, sizeof src1);
    if (s->floorComposed || s->floor.px == NULL || dataDir == NULL || dataDir[0] == '\0') return 0;
    n = coreStageFloorPartList(s, &parts, NULL);
    if (n == 0) return 0;
    for (p = 0; p < n && rc == 0; p++) {
        const CoreFloorPart *q = &parts[p];
        int copy1;

        if (stageExists != NULL && !stageExists(q->stage)) {
            say(err, errSize, "/floorParts/%d: the stage %d is not a stage of the game", p, q->stage);
            rc = -1;
            break;
        }
        if (q->stage != srcStage) {
            pngImageFree(&src);
            pngImageFree(&src1);
            have = readSourceFloor(dataDir, q->stage, "floor.png", &src);
            have1 = readSourceFloor(dataDir, q->stage, "floor1.png", &src1);
            srcStage = q->stage;
        }
        if (!have) {
            floorNote(note, ud, "/floorParts/%d: the floor of the stage %d is not in your exported data (stages/s%03d/floor.png): the part is skipped and the mod's own floor stays there", p, q->stage, q->stage);
            continue;
        }
        if ((long long)q->fx + q->fw > src.w || (long long)q->fy + q->fh > src.h) {
            say(err, errSize, "/floorParts/%d: the rectangle [%d, %d, %d, %d] reaches outside the floor of the stage %d (%d x %d)", p, q->fx, q->fy, q->fw, q->fh, q->stage, src.w, src.h);
            rc = -1;
            break;
        }
        if ((long long)q->tx + q->fw > w || (long long)q->ty + q->fh > h) {
            say(err, errSize, "/floorParts/%d: the part ends at (%lld, %lld), outside the map (%d x %d)", p, (long long)q->tx + q->fw, (long long)q->ty + q->fh, w, h);
            rc = -1;
            break;
        }
        if (!s->floorComposed) { /* the first cell to copy: the mod's own planes are kept for the save */
            if (cloneImage(&s->floor, &s->floorBase) || cloneImage(&s->floor1, &s->floor1Base) || (s->floorCover = (uint8_t *)calloc((size_t)w * (size_t)h, 1)) == NULL) {
                say(err, errSize, "out of memory");
                rc = -1;
                break;
            }
            s->floorComposed = 1;
        }
        copy1 = (q->planes & CORE_FLOOR_PLANE_2) && have1 && src1.w == src.w && src1.h == src.h;
        if (copy1 && s->floor1.px == NULL) { /* the stage had no second floor: it gets a closed one the size of the map, and the part's cells go in it */
            if (cloneImage(&s->floor, &s->floor1)) {
                say(err, errSize, "out of memory");
                rc = -1;
                break;
            }
            memset(s->floor1.px, 0, (size_t)w * (size_t)h);
        }
        for (y = 0; y < q->fh; y++) {
            for (x = 0; x < q->fw; x++) {
                size_t di = (size_t)(q->ty + y) * (size_t)w + (size_t)(q->tx + x), si = (size_t)(q->fy + y) * (size_t)src.w + (size_t)(q->fx + x);

                if (q->planes & CORE_FLOOR_PLANE_1) {
                    s->floor.px[di] = src.px[si];
                    s->floorCover[di] |= 1;
                }
                if (copy1 && s->floor1.w == w && s->floor1.h == h) {
                    s->floor1.px[di] = src1.px[si];
                    s->floorCover[di] |= 2;
                }
            }
        }
        copied++;
    }
    pngImageFree(&src);
    pngImageFree(&src1);
    free(parts);
    if (drawn != NULL) *drawn = copied;
    return rc;
}

/* the planes coreStageSave writes: the mod's own floors, with the cells a part put there taken back out (the original's cells are never saved) */
static int saveFloorPlane(const PngImage *now, const PngImage *base, uint8_t bit, const uint8_t *cover, PngImage *out) {
    size_t n, i;

    if (base->px == NULL) {
        memset(out, 0, sizeof *out); /* the mod had no such plane: a plane the parts made is not the mod's */
        return 0;
    }
    if (cloneImage(now, out)) return -1;
    n = (size_t)now->w * (size_t)now->h;
    for (i = 0; i < n && out->px != NULL && base->w == now->w && base->h == now->h; i++) {
        if (cover[i] & bit) out->px[i] = base->px[i];
    }
    return 0;
}

/* the lines of the "notes" member, and the member names dropped from the items of one list */
typedef struct Dropped {
    char name[16][24];
    int n;
} Dropped;

static void droppedAdd(Dropped *d, const char *name) {
    int i;

    for (i = 0; i < d->n; i++) if (!strcmp(d->name[i], name)) return;
    if (d->n < 16) snprintf(d->name[d->n++], sizeof d->name[0], "%s", name);
}

/* removes every member of `o` that is not in keep[0..nKeep) and records its name */
static void keepMembers(ExtJson *o, const char *const *keep, int nKeep, Dropped *d) {
    int i, k = 0;

    for (i = 0; i < o->n; i++) {
        int j, found = 0;

        for (j = 0; j < nKeep; j++) if (!strcmp(o->keys[i], keep[j])) found = 1;
        if (found) {
            if (k != i) {
                o->keys[k] = o->keys[i];
                o->v[k] = o->v[i];
            }
            k++;
        } else {
            droppedAdd(d, o->keys[i]);
            free(o->keys[i]);
            extJsonFree(&o->v[i]);
        }
    }
    o->n = k;
}

static void removeMember(ExtJson *o, const char *key) {
    int i, k = 0;

    for (i = 0; i < o->n; i++) {
        if (!strcmp(o->keys[i], key)) {
            free(o->keys[i]);
            extJsonFree(&o->v[i]);
        } else {
            if (k != i) {
                o->keys[k] = o->keys[i];
                o->v[k] = o->v[i];
            }
            k++;
        }
    }
    o->n = k;
}

typedef struct Notes {
    ExtJson list; /* t 4 of strings */
    int bad;
} Notes;

static void noteAdd(Notes *n, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void noteAdd(Notes *n, const char *fmt, ...) {
    char line[400];
    va_list ap;
    ExtJson *nv;

    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    nv = (ExtJson *)realloc(n->list.v, sizeof(ExtJson) * (size_t)(n->list.n + 1));
    if (nv == NULL) {
        n->bad = 1;
        return;
    }
    n->list.v = nv;
    memset(&n->list.v[n->list.n], 0, sizeof(ExtJson));
    n->list.v[n->list.n].t = 1;
    n->list.v[n->list.n].str = dupString(line);
    if (n->list.v[n->list.n].str == NULL) {
        n->bad = 1;
        return;
    }
    n->list.n++;
}

static void noteDropped(Notes *n, const char *list, const Dropped *d, const char *why) {
    char names[400] = "";
    int i;

    if (d->n == 0) return;
    for (i = 0; i < d->n; i++) {
        size_t at = strlen(names);

        snprintf(names + at, sizeof names - at, "%s%s", i ? ", " : "", d->name[i]);
    }
    noteAdd(n, "%s: the members %s were left out (%s)", list, names, why);
}

/* appends a clone of `src` to `l`; 0, or -1 out of memory */
static int appendClone(CoreItemList *l, const CoreItem *src) {
    CoreItem *nv = (CoreItem *)realloc(l->v, sizeof(CoreItem) * (size_t)(l->n + 1));

    if (nv == NULL) return -1;
    l->v = nv;
    memset(&l->v[l->n], 0, sizeof(CoreItem));
    if (cloneItem(src, &l->v[l->n])) {
        itemFree(&l->v[l->n]);
        return -1;
    }
    l->n++;
    return 0;
}

static int sameText(const ExtJson *j, const char *text) {
    return j != NULL && j->t == 1 && j->str != NULL && !strcmp(j->str, text);
}

/* a talk of an actor: the preview line is the game's text, not for a mod */
static int stripPreviews(ExtJson *talks) {
    int i, n = 0;

    if (talks == NULL || talks->t != 4) return 0;
    for (i = 0; i < talks->n; i++) {
        if (talks->v[i].t == 2 && extJsonGet(&talks->v[i], "preview") != NULL) {
            removeMember(&talks->v[i], "preview");
            n++;
        }
    }
    return n;
}

static int setMember(ExtJson *o, const char *key, ExtJson *v) {
    removeMember(o, key);
    return putMember(o, key, v);
}

static ExtJson jNumber(double d) {
    ExtJson j;

    memset(&j, 0, sizeof j);
    j.num = d;
    return j;
}

static ExtJson jString(const char *s) {
    ExtJson j;

    memset(&j, 0, sizeof j);
    j.t = 1;
    j.str = dupString(s);
    return j;
}

/* The loader of new stages wants a real encounter (1 to 4095) in every battle of an area; the game's tables use encounter 0 for "nothing". Those are left out;
   an area left with no battle becomes a placeholder that never fires (rate 0), so the area numbers of areas.png keep their meaning. */
static void trimBattleSlots(CoreItem *it, Notes *notes) {
    ExtJson *slots = (ExtJson *)extJsonGet(&it->rest, "slots"), *rate;
    int i, k = 0, removed = 0;
    double music = 0;

    if (slots == NULL || slots->t != 4) return;
    for (i = 0; i < slots->n; i++) {
        const ExtJson *enc = slots->v[i].t == 2 ? extJsonGet(&slots->v[i], "encounter") : NULL, *mus = slots->v[i].t == 2 ? extJsonGet(&slots->v[i], "music") : NULL;

        if (isWhole(enc, 1, 4095)) {
            if (k != i) slots->v[k] = slots->v[i];
            k++;
        } else {
            if (removed == 0 && mus != NULL && mus->t == 0) music = mus->num;
            extJsonFree(&slots->v[i]);
            removed++;
        }
    }
    slots->n = k;
    if (removed == 0 && k > 0) return;
    if (k > 0) {
        noteAdd(notes, "battle %s: %d empty battles (encounter 0) left out; the draw now picks among the other %d", it->id != NULL ? it->id : "?", removed, k);
        return;
    }
    {
        ExtJson one, c;

        memset(&one, 0, sizeof one);
        one.t = 2;
        c = jNumber(1);
        putMember(&one, "encounter", &c);
        c = jNumber(1);
        putMember(&one, "stage", &c);
        c = jNumber(music);
        putMember(&one, "music", &c);
        slots->v = (ExtJson *)realloc(slots->v, sizeof(ExtJson));
        if (slots->v == NULL) {
            slots->n = 0;
            notes->bad = 1;
            return;
        }
        slots->v[0] = one;
        slots->n = 1;
    }
    if ((rate = (ExtJson *)extJsonGet(&it->rest, "rate")) != NULL && rate->t == 0) rate->num = 0;
    noteAdd(notes, "battle %s: no battles in the game (encounter 0); kept as an area that never fires (rate 0)", it->id != NULL ? it->id : "?");
}

int coreStageCopyOriginal(const CoreStage *orig, const char *modName, int (*characterOk)(int character), CoreStage *out, char *why, size_t whySize) {
    static const char *const keepActor[] = {"character", "sprite", "conditions", "talks"};
    static const char *const keepSlot[] = {"type", "arg", "stage", "event", "hideAnim", "place", "placeArg", "conditions"};
    static const char *const keepEvent[] = {"script", "text"};
    static const char *const keepBattle[] = {"area", "rate", "slots"};
    static const char *const keepObject[] = {"frame", "depth", "anim", "margin", "clutRow", "visible", "cycle", "cycleFirst", "cycleLast", "cycleDelay", "sortY", "cycleTime"};
    Notes notes;
    Dropped dActor, dSlot, dEvent, dBattle, dObject;
    unsigned char keptEvent[65536]; /* event ids that came along (the exits that name them follow them) */
    int number = coreStageOriginalNumber(orig), i, rc = 0, previews = 0, eventsLost = 0, spots = 0;
    ExtJson spotList, v;
    const ExtJson *j;
    char text[300];

    coreStageInit(out);
    memset(&notes, 0, sizeof notes);
    notes.list.t = 4;
    memset(&dActor, 0, sizeof dActor);
    memset(&dSlot, 0, sizeof dSlot);
    memset(&dEvent, 0, sizeof dEvent);
    memset(&dBattle, 0, sizeof dBattle);
    memset(&dObject, 0, sizeof dObject);
    memset(keptEvent, 0, sizeof keptEvent);
    memset(&spotList, 0, sizeof spotList);
    spotList.t = 4;
    if (number == 0) {
        say(why, whySize, "the stage is not an original one (it has no stage number)");
        goto fail;
    }
    if (orig->spawns.n < 1 || !orig->spawns.v[0].hasX || !orig->spawns.v[0].hasY) {
        say(why, whySize, "the original stage has no start position");
        goto fail;
    }
    out->hasTextFile = orig->hasTextFile;
    out->textFile = orig->textFile;
    out->hasSoundBank = orig->hasSoundBank;
    out->soundBank = orig->soundBank;

    /* the header: what the copy says about itself, the references to the game's own art, the way out, and what the stage plays and tints */
    snprintf(text, sizeof text,
             "Copy of the original stage %d made by the Studio. Its background and the sprite sheet of its objects are the game's own files, referenced and not copied; "
             "floor, floor1, areas and triggers derive from the original stage's map.",
             number);
    v = jString(text);
    rc |= v.str == NULL || setMember(&out->other, "about", &v);
    {
        ExtJson fb;
        const CoreItem *sp = &orig->spawns.v[0];

        memset(&fb, 0, sizeof fb);
        fb.t = 2;
        v = jNumber(number);
        rc |= putMember(&fb, "stage", &v);
        v = jNumber(sp->x);
        rc |= putMember(&fb, "x", &v);
        v = jNumber(sp->y);
        rc |= putMember(&fb, "y", &v);
        v = jNumber(sp->hasDir ? sp->dir : 0);
        rc |= putMember(&fb, "dir", &v);
        rc |= putMember(&out->other, "fallback", &fb);
    }
    {
        ExtJson bg;

        memset(&bg, 0, sizeof bg);
        bg.t = 2;
        v = jNumber(number);
        rc |= putMember(&bg, "stage", &v);
        rc |= putMember(&out->other, "background", &bg);
    }
    v = jNumber(number);
    rc |= putMember(&out->other, "objectSheet", &v);
    if ((j = extJsonGet(&orig->other, "music")) != NULL) {
        ExtJson c;

        rc |= cloneJson(j, &c) || putMember(&out->other, "music", &c);
    }
    if ((j = extJsonGet(&orig->other, "spriteColor")) != NULL) {
        ExtJson c;

        rc |= cloneJson(j, &c) || putMember(&out->other, "spriteColor", &c);
    }
    if (rc) goto nomem;

    for (i = 0; i < orig->spawns.n; i++) rc |= appendClone(&out->spawns, &orig->spawns.v[i]);
    if (rc) goto nomem;

    /* characters: the image slot is the port's to give; a character without a place cannot stand */
    for (i = 0; i < orig->actors.n; i++) {
        const CoreItem *src = &orig->actors.v[i];
        CoreItem *it;

        if (!src->hasX || !src->hasY) {
            noteAdd(&notes, "actor %s left out: it has no position", src->id != NULL ? src->id : "?");
            continue;
        }
        {
            const ExtJson *who = extJsonGet(&src->rest, "character");

            if (characterOk != NULL && isWhole(who, 0, 65535) && !characterOk((int)who->num)) {
                noteAdd(&notes, "actor %s left out: the game has no field sprite for the character %d (the actors after it move up one index)", src->id != NULL ? src->id : "?", (int)who->num);
                continue;
            }
        }
        if (appendClone(&out->actors, src)) goto nomem;
        it = &out->actors.v[out->actors.n - 1];
        keepMembers(&it->rest, keepActor, 4, &dActor);
        previews += stripPreviews((ExtJson *)extJsonGet(&it->rest, "talks"));
    }
    noteDropped(&notes, "actors", &dActor, "the port gives each character its own image slot; names and indices are the export's");

    /* events: kept when they have a script (a mod's event has no C start function) */
    for (i = 0; i < orig->events.n; i++) {
        const CoreItem *src = &orig->events.v[i];
        const ExtJson *id = extJsonGet(&src->rest, "id");

        if (extJsonGet(&src->rest, "script") == NULL) {
            eventsLost++;
            continue;
        }
        if (appendClone(&out->events, src)) goto nomem;
        keepMembers(&out->events.v[out->events.n - 1].rest, keepEvent, 2, &dEvent);
        if (isWhole(id, 0, 65535)) keptEvent[(int)id->num] = 1;
    }
    if (eventsLost > 0) noteAdd(&notes, "events: %d without a script left out (the game starts them from C code)", eventsLost);
    noteDropped(&notes, "events", &dEvent, "numbers, start and end marks and preview lines are the export's");

    /* exits: the exits that start an event name it by its new name */
    for (i = 0; i < orig->slots.n; i++) {
        const CoreItem *src = &orig->slots.v[i];
        CoreItem *it;
        const ExtJson *type, *arg;

        if (appendClone(&out->slots, src)) goto nomem;
        it = &out->slots.v[out->slots.n - 1];
        keepMembers(&it->rest, keepSlot, 8, &dSlot);
        type = extJsonGet(&it->rest, "type");
        arg = extJsonGet(&it->rest, "arg");
        if ((sameText(type, "event") || (type != NULL && type->t == 0 && type->num == 8)) && isWhole(arg, 0, 65535)) {
            if (keptEvent[(int)arg->num]) {
                snprintf(text, sizeof text, "%s:event-%d", modName, (int)arg->num);
                v = jString(text);
                removeMember(&it->rest, "arg");
                if (v.str == NULL || putMember(&it->rest, "event", &v)) goto nomem;
            } else {
                noteAdd(&notes, "slot %s starts the event %d, which was left out: it keeps the number", it->id != NULL ? it->id : "?", (int)arg->num);
            }
        }
    }
    noteDropped(&notes, "slots", &dSlot, "export-only members");

    for (i = 0; i < orig->battles.n; i++) {
        if (appendClone(&out->battles, &orig->battles.v[i])) goto nomem;
        keepMembers(&out->battles.v[out->battles.n - 1].rest, keepBattle, 3, &dBattle);
        trimBattleSlots(&out->battles.v[out->battles.n - 1], &notes);
    }
    noteDropped(&notes, "battles", &dBattle, "export-only members");

    /* objects: the hidden spots are their own section; the rest draw from the referenced sheet */
    for (i = 0; i < orig->objects.n; i++) {
        const CoreItem *src = &orig->objects.v[i];
        const ExtJson *kind = extJsonGet(&src->rest, "kind");

        if (sameText(kind, "hidden-spot")) {
            ExtJson sp, c;

            if (!src->hasX || !src->hasY || src->y < 1) {
                noteAdd(&notes, "hidden spot %s left out: it has no usable position", src->id != NULL ? src->id : "?");
                continue;
            }
            memset(&sp, 0, sizeof sp);
            sp.t = 2;
            c = jNumber(src->x);
            rc |= putMember(&sp, "x", &c);
            c = jNumber(src->y);
            rc |= putMember(&sp, "y", &c);
            {
                ExtJson *nv = (ExtJson *)realloc(spotList.v, sizeof(ExtJson) * (size_t)(spotList.n + 1));

                if (nv == NULL) goto nomem;
                spotList.v = nv;
                spotList.v[spotList.n++] = sp;
            }
            spots++;
            continue;
        }
        if (appendClone(&out->objects, src)) goto nomem;
        keepMembers(&out->objects.v[out->objects.n - 1].rest, keepObject, 12, &dObject);
    }
    noteDropped(&notes, "objects", &dObject, "export-only members");
    if (rc) goto nomem;
    if (spots > 0) {
        ExtJson hs;

        memset(&hs, 0, sizeof hs);
        hs.t = 2;
        rc |= putMember(&hs, "add", &spotList);
        rc |= putMember(&out->other, "hiddenSpots", &hs);
        memset(&spotList, 0, sizeof spotList);
        spotList.t = 4;
        noteAdd(&notes, "hiddenSpots: %d spots kept, the prizes of the original are not carried (add \"prize\" lists)", spots);
    }
    if (previews > 0) noteAdd(&notes, "actors: %d preview lines of the game's text left out", previews);

    if (cloneImage(&orig->floor, &out->floor) || cloneImage(&orig->floor1, &out->floor1) || cloneImage(&orig->areas, &out->areas) || cloneImage(&orig->triggers, &out->triggers)) goto nomem;
    if (rc) goto nomem;
    if (notes.bad) goto nomem;
    if (notes.list.n > 0) {
        if (putMember(&out->other, "notes", &notes.list)) goto nomem;
        memset(&notes.list, 0, sizeof notes.list);
    }
    extJsonFree(&spotList);
    extJsonFree(&notes.list);
    return 0;
nomem:
    say(why, whySize, "out of memory");
fail:
    extJsonFree(&spotList);
    extJsonFree(&notes.list);
    coreStageFree(out);
    return -1;
}

/* ---- a new blank stage ---- */

/* a closed band this wide around the map, so the player never walks off its edge */
#define BLANK_BORDER 16

static ExtJson jNumberList(const int *v, int n) {
    ExtJson l;
    int i;

    memset(&l, 0, sizeof l);
    l.t = 4;
    l.v = (ExtJson *)calloc((size_t)n, sizeof(ExtJson));
    if (l.v == NULL) return l;
    l.n = n;
    for (i = 0; i < n; i++) l.v[i].num = v[i];
    return l;
}

int coreStageNewBlank(int tilesW, int tilesH, const CoreBlankGround *ground, CoreStage *out, char *why, size_t whySize) {
    const CoreEngineLimits *lim = &coreEngineLimits;
    int w, h, x, y, rc = 0;
    ExtJson v;
    CoreItem *sp;

    coreStageInit(out);
    if (tilesW < 1 || tilesH < 1 || tilesW > lim->maxMapCells || tilesH > lim->maxMapCells || tilesW * tilesH > lim->maxBackgroundTiles) {
        say(why, whySize, "the map is %d x %d tiles of %d px; it needs 1 to %d tiles in all", tilesW, tilesH, lim->cellPixels, lim->maxBackgroundTiles);
        goto fail;
    }
    if (ground != NULL && ground->stage > 0 && (ground->w < 1 || ground->h < 1)) {
        say(why, whySize, "the ground's square is empty");
        goto fail;
    }
    w = tilesW * lim->cellPixels;
    h = tilesH * lim->cellPixels;

    v = jString("A new stage made blank by the Studio: a flat open floor with a closed border, a start in the middle and the ground drawn from an original stage's "
                "square, by reference (nothing of the game is copied).");
    rc |= v.str == NULL || setMember(&out->other, "about", &v);
    /* the header of Central Park (texts, sounds and music), the same the training-field example uses */
    out->hasTextFile = 1;
    out->textFile = 211;
    out->hasSoundBank = 1;
    out->soundBank = 9;
    {
        ExtJson m;

        memset(&m, 0, sizeof m);
        m.t = 2;
        v = jNumber(9);
        rc |= putMember(&m, "bank", &v);
        v = jNumber(0);
        rc |= putMember(&m, "track", &v);
        rc |= putMember(&out->other, "music", &m);
    }
    if (ground != NULL && ground->stage > 0) { /* the ground: one square of an original's background repeated over the whole map */
        const int from[4] = {ground->x, ground->y, ground->w, ground->h}, to[2] = {0, 0}, rep[2] = {(w + ground->w - 1) / ground->w, (h + ground->h - 1) / ground->h};
        ExtJson part, list;

        memset(&part, 0, sizeof part);
        part.t = 2;
        v = jNumber(ground->stage);
        rc |= putMember(&part, "stage", &v);
        v = jNumberList(from, 4);
        rc |= v.v == NULL || putMember(&part, "from", &v);
        v = jNumberList(to, 2);
        rc |= v.v == NULL || putMember(&part, "to", &v);
        v = jNumberList(rep, 2);
        rc |= v.v == NULL || putMember(&part, "repeat", &v);
        memset(&list, 0, sizeof list);
        list.t = 4;
        list.v = (ExtJson *)calloc(1, sizeof(ExtJson));
        if (list.v == NULL) {
            extJsonFree(&part);
            goto nomem;
        }
        list.v[0] = part;
        list.n = 1;
        rc |= putMember(&out->other, "backgroundParts", &list);
    }
    if (rc) goto nomem;

    /* the picture under the ground: one black colour */
    out->background.w = w;
    out->background.h = h;
    out->background.depth = 8;
    out->background.nPal = 1;
    out->background.px = (uint8_t *)calloc((size_t)w * (size_t)h, 1);
    /* the floor: flat and open, closed at the border */
    out->floor.w = w;
    out->floor.h = h;
    out->floor.depth = 8;
    out->floor.px = (uint8_t *)malloc((size_t)w * (size_t)h);
    /* the areas and triggers planes, empty: the area brush and the exits paint on them */
    out->areas.w = out->triggers.w = w;
    out->areas.h = out->triggers.h = h;
    out->areas.depth = out->triggers.depth = 8;
    out->areas.px = (uint8_t *)calloc((size_t)w * (size_t)h, 1);
    out->triggers.px = (uint8_t *)calloc((size_t)w * (size_t)h, 1);
    if (out->background.px == NULL || out->floor.px == NULL || out->areas.px == NULL || out->triggers.px == NULL) goto nomem;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            out->floor.px[(size_t)y * w + x] = (uint8_t)(x < BLANK_BORDER || y < BLANK_BORDER || x >= w - BLANK_BORDER || y >= h - BLANK_BORDER ? 0 : 1);

    sp = (CoreItem *)calloc(1, sizeof(CoreItem));
    if (sp == NULL) goto nomem;
    out->spawns.v = sp;
    out->spawns.n = 1;
    sp->id = dupString("start");
    sp->rest.t = 2;
    sp->hasX = sp->hasY = sp->hasDir = 1;
    sp->x = w / 2;
    sp->y = h / 2;
    sp->dir = 0;
    if (sp->id == NULL) goto nomem;
    return 0;
nomem:
    say(why, whySize, "out of memory");
fail:
    coreStageFree(out);
    return -1;
}

/* ---- one item of a patch's "add" list ---- */

int coreItemFromPatch(const ExtJson *obj, CoreItem *out) {
    ExtJson copy;
    int i;

    memset(out, 0, sizeof *out);
    out->rest.t = 2;
    if (obj == NULL || obj->t != 2) return -1;
    memset(&copy, 0, sizeof copy);
    copy.t = 2;
    if (cloneJson(obj, &copy)) {
        extJsonFree(&copy);
        return -1;
    }
    if (loadItem(&copy, out)) {
        extJsonFree(&copy);
        itemFree(out);
        memset(out, 0, sizeof *out);
        out->rest.t = 2;
        return -1;
    }
    extJsonFree(&copy);
    if (out->id == NULL) { /* the patch names its added item with "key": that is the id here */
        for (i = 0; i < out->rest.n; i++) {
            if (out->rest.keys[i] != NULL && !strcmp(out->rest.keys[i], "key") && out->rest.v[i].t == 1 && out->rest.v[i].str != NULL) {
                out->id = out->rest.v[i].str;
                out->rest.v[i].str = NULL;
                free(out->rest.keys[i]);
                extJsonFree(&out->rest.v[i]);
                memmove(&out->rest.keys[i], &out->rest.keys[i + 1], sizeof(char *) * (size_t)(out->rest.n - i - 1));
                memmove(&out->rest.v[i], &out->rest.v[i + 1], sizeof(ExtJson) * (size_t)(out->rest.n - i - 1));
                out->rest.n--;
                break;
            }
        }
    }
    return 0;
}

void coreItemFree(CoreItem *it) {
    itemFree(it);
    memset(it, 0, sizeof *it);
}

/* ---- the hiddenSpots section ---- */

int coreStageSpotsRead(CoreStage *s, const ExtJson *hs, int posInOther) {
    const ExtJson *add;
    ExtJson rest;
    CoreItemList list;
    int i, addPos = -1;

    if (hs == NULL || hs->t != 2 || s->hasSpots) return 1;
    add = extJsonGet(hs, "add");
    if (add != NULL && !listIsObjects(add)) return 1;
    memset(&list, 0, sizeof list);
    memset(&rest, 0, sizeof rest);
    rest.t = 2;
    if (add != NULL && add->n > 0) {
        list.v = (CoreItem *)calloc((size_t)add->n, sizeof(CoreItem));
        if (list.v == NULL) return -1;
    }
    for (i = 0; add != NULL && i < add->n; i++) {
        if (coreItemFromPatch(&add->v[i], &list.v[i])) {
            listFree(&list);
            return -1;
        }
        list.n = i + 1;
    }
    for (i = 0; i < hs->n; i++) {
        ExtJson c;
        char **nk;
        ExtJson *nv;

        if (!strcmp(hs->keys[i], "add")) {
            addPos = rest.n;
            continue;
        }
        nk = (char **)realloc(rest.keys, sizeof(char *) * (size_t)(rest.n + 1));
        if (nk == NULL) goto nomem;
        rest.keys = nk;
        nv = (ExtJson *)realloc(rest.v, sizeof(ExtJson) * (size_t)(rest.n + 1));
        if (nv == NULL) goto nomem;
        rest.v = nv;
        rest.keys[rest.n] = dupString(hs->keys[i]);
        memset(&rest.v[rest.n], 0, sizeof(ExtJson));
        if (rest.keys[rest.n] == NULL) goto nomem;
        rest.n++;
        if (cloneJson(&hs->v[i], &c)) {
            extJsonFree(&c);
            goto nomem;
        }
        rest.v[rest.n - 1] = c;
    }
    s->hasSpots = 1;
    s->spotsPos = posInOther;
    s->spotsAddPos = addPos;
    extJsonFree(&s->spotsRest);
    s->spotsRest = rest;
    listFree(&s->hiddenSpots);
    s->hiddenSpots = list;
    return 0;
nomem:
    extJsonFree(&rest);
    listFree(&list);
    return -1;
}

void coreStageSpotsEnsure(CoreStage *s) {
    if (s->hasSpots) return;
    s->hasSpots = 1;
    s->spotsPos = s->other.n;
    s->spotsAddPos = 0;
    s->spotsRest.t = 2;
}

/* ---- saving ---- */

static void putInt(ExtJsonBuf *b, int v) {
    extJsonPutNumber(b, (double)v);
}

static void putArea(ExtJsonBuf *b, const CoreArea *a, int depth) {
    extJsonBufPut(b, "{");
    extJsonPutKey(b, depth + 1, 1, "x");
    putInt(b, a->x);
    extJsonPutKey(b, depth + 1, 0, "y");
    putInt(b, a->y);
    extJsonPutKey(b, depth + 1, 0, "w");
    putInt(b, a->w);
    extJsonPutKey(b, depth + 1, 0, "h");
    putInt(b, a->h);
    if (a->hasFacing) {
        extJsonPutKey(b, depth + 1, 0, "facing");
        putInt(b, a->facing);
    }
    extJsonPutClose(b, depth, 1, '}');
}

/* the typed members first (id, x, y, dir, area), then the rest in file order */
static void putItem(ExtJsonBuf *b, const CoreItem *it, int depth) {
    int first = 1, i;

    extJsonBufPut(b, "{");
    if (it->id != NULL) {
        extJsonPutKey(b, depth + 1, first, "id");
        extJsonPutString(b, it->id);
        first = 0;
    }
    if (it->hasX) {
        extJsonPutKey(b, depth + 1, first, "x");
        putInt(b, it->x);
        first = 0;
    }
    if (it->hasY) {
        extJsonPutKey(b, depth + 1, first, "y");
        putInt(b, it->y);
        first = 0;
    }
    if (it->hasDir) {
        extJsonPutKey(b, depth + 1, first, "dir");
        putInt(b, it->dir);
        first = 0;
    }
    if (it->hasArea) {
        extJsonPutKey(b, depth + 1, first, "area");
        putArea(b, &it->area, depth + 1);
        first = 0;
    }
    for (i = 0; i < it->rest.n; i++) {
        extJsonPutKey(b, depth + 1, first, it->rest.keys[i]);
        extJsonPutValue(b, &it->rest.v[i], depth + 1);
        first = 0;
    }
    extJsonPutClose(b, depth, !first, '}');
}

static void putList(ExtJsonBuf *b, const CoreItemList *l, int depth) {
    int i;

    extJsonBufPut(b, "[");
    for (i = 0; i < l->n; i++) {
        extJsonPutSep(b, depth + 1, i == 0);
        putItem(b, &l->v[i], depth + 1);
    }
    extJsonPutClose(b, depth, l->n > 0, ']');
}

void coreStageSpotsWrite(ExtJsonBuf *b, const CoreStage *s, int depth) {
    int i, first = 1, wroteAdd = 0;
    int wantAdd = s->hiddenSpots.n > 0 || s->spotsAddPos >= 0;

    extJsonBufPut(b, "{");
    for (i = 0; i <= s->spotsRest.n; i++) {
        if (wantAdd && !wroteAdd && (i == s->spotsAddPos || (i == s->spotsRest.n && s->spotsAddPos < 0) || (i == s->spotsRest.n && s->spotsAddPos > s->spotsRest.n))) {
            extJsonPutKey(b, depth + 1, first, "add");
            putList(b, &s->hiddenSpots, depth + 1);
            first = 0;
            wroteAdd = 1;
        }
        if (i == s->spotsRest.n) break;
        extJsonPutKey(b, depth + 1, first, s->spotsRest.keys[i]);
        extJsonPutValue(b, &s->spotsRest.v[i], depth + 1);
        first = 0;
    }
    extJsonPutClose(b, depth, !first, '}');
}

/* $schema, format, textFile, soundBank, the other members, then the lists (an empty list is left out, but spawns) */
static void putStage(ExtJsonBuf *b, const CoreStage *s) {
    int first = 1, i, k;

    extJsonBufPut(b, "{");
    if (s->schema != NULL) {
        extJsonPutKey(b, 1, first, "$schema");
        extJsonPutString(b, s->schema);
        first = 0;
    }
    extJsonPutKey(b, 1, first, "format");
    extJsonPutString(b, s->format != NULL ? s->format : CORE_STAGE_FORMAT);
    first = 0;
    if (s->hasTextFile) {
        extJsonPutKey(b, 1, 0, "textFile");
        putInt(b, s->textFile);
    }
    if (s->hasSoundBank) {
        extJsonPutKey(b, 1, 0, "soundBank");
        putInt(b, s->soundBank);
    }
    for (i = 0; i <= s->other.n; i++) {
        if (s->hasSpots && (i == s->spotsPos || (i == s->other.n && s->spotsPos > s->other.n))) {
            extJsonPutKey(b, 1, 0, "hiddenSpots");
            coreStageSpotsWrite(b, s, 1);
        }
        if (i == s->other.n) break;
        extJsonPutKey(b, 1, 0, s->other.keys[i]);
        extJsonPutValue(b, &s->other.v[i], 1);
    }
    for (k = 0; k < NLISTS; k++) {
        const CoreItemList *l = listOfConst(s, k);

        if (l->n == 0 && k != 0) continue;
        extJsonPutKey(b, 1, 0, kListNames[k]);
        putList(b, l, 1);
    }
    extJsonPutClose(b, 0, 1, '}');
    extJsonBufPut(b, "\n");
}

static int writeFile(const char *path, const uint8_t *data, size_t len, char *err, size_t cap) {
    FILE *f = fopen(path, "wb");
    int ok;

    if (f == NULL) {
        say(err, cap, "%s: the file could not be written", path);
        return -1;
    }
    ok = fwrite(data, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        say(err, cap, "%s: the file could not be written", path);
        return -1;
    }
    return 0;
}

/* an indexed plane as a PNG: 4 bits when the indices allow it, else 8; a plane without a palette gets a grey ramp */
static int savePlane(const char *dir, const char *name, const PngImage *im, char *err, size_t cap) {
    char path[1500];
    uint8_t gray[256 * 3];
    const uint8_t *rgb = im->rgb;
    int nPal = im->nPal, depth = 4, i;
    size_t n = (size_t)im->w * (size_t)im->h;
    uint8_t *png = NULL;
    size_t pngLen = 0;
    int rc;

    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (im->px == NULL) {
        remove(path);
        return 0;
    }
    for (i = 0; (size_t)i < n; i++) if (im->px[i] >= 16) { depth = 8; break; }
    if (nPal <= 0) {
        for (i = 0; i < 256; i++) gray[i * 3] = gray[i * 3 + 1] = gray[i * 3 + 2] = (uint8_t)i;
        rgb = gray;
        nPal = 256;
    }
    if (depth == 4 && nPal > 16) nPal = 16; /* no index of the plane reaches past 15 */
    rc = pngWriteIndexed(im->px, im->w, im->h, depth, rgb, nPal, im->alpha, im->nAlpha < nPal ? im->nAlpha : nPal, &png, &pngLen);
    if (rc) {
        say(err, cap, "%s: the image could not be encoded", path);
        return -1;
    }
    rc = writeFile(path, png, pngLen, err, cap);
    free(png);
    return rc;
}

/* the in-memory files go to the folder, and a "piece-*.png" that the stage no longer holds is taken out */
static int saveFiles(const CoreStage *s, const char *dir, char *err, size_t cap) {
    char path[1500];
    DIR *d;
    struct dirent *e;
    int i;

    for (i = 0; i < s->nFiles; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, s->files[i].name);
        if (writeFile(path, s->files[i].data, s->files[i].len, err, cap)) return -1;
    }
    d = opendir(dir);
    if (d == NULL) return 0;
    while ((e = readdir(d)) != NULL) {
        size_t n = strlen(e->d_name);

        if (n > 9 && strncmp(e->d_name, "piece-", 6) == 0 && strcmp(e->d_name + n - 4, ".png") == 0 && coreStageFileGet(s, e->d_name) == NULL) {
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            remove(path);
        }
    }
    closedir(d);
    return 0;
}

int coreStageSave(const CoreStage *s, const char *dir, char *err, size_t errSize) {
    char path[1500];
    ExtJsonBuf b;
    int rc;

    memset(&b, 0, sizeof b);
    putStage(&b, s);
    if (b.failed) {
        extJsonBufFree(&b);
        say(err, errSize, "out of memory");
        return -1;
    }
    snprintf(path, sizeof path, "%s/" CORE_STAGE_FILE, dir);
    rc = writeFile(path, (const uint8_t *)b.data, b.len, err, errSize);
    extJsonBufFree(&b);
    if (rc) return -1;
    if (s->floor.px == NULL) {
        say(err, errSize, "%s/floor.png: a stage needs a floor", dir);
        return -1;
    }
    {
        PngImage f0 = s->floor, f1 = s->floor1;
        int bad;

        if (s->floorComposed && (saveFloorPlane(&s->floor, &s->floorBase, 1, s->floorCover, &f0) || saveFloorPlane(&s->floor1, &s->floor1Base, 2, s->floorCover, &f1))) {
            pngImageFree(&f0);
            say(err, errSize, "out of memory");
            return -1;
        }
        bad = savePlane(dir, "floor.png", &f0, err, errSize) || savePlane(dir, "floor1.png", &f1, err, errSize);
        if (s->floorComposed) {
            pngImageFree(&f0);
            pngImageFree(&f1);
        }
        if (bad || savePlane(dir, "areas.png", &s->areas, err, errSize) || savePlane(dir, "triggers.png", &s->triggers, err, errSize) ||
            savePlane(dir, "background.png", &s->background, err, errSize))
            return -1;
    }
    return saveFiles(s, dir, err, errSize);
}

/* ---- validation ---- */

void coreProblemsFree(CoreProblems *p) {
    free(p->v);
    memset(p, 0, sizeof *p);
}

static void prob(CoreProblems *p, int warning, const char *path, const char *fmt, ...) __attribute__((format(printf, 4, 5)));

static void prob(CoreProblems *p, int warning, const char *path, const char *fmt, ...) {
    va_list ap;
    CoreProblem *q;

    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 16;
        CoreProblem *nv = (CoreProblem *)realloc(p->v, sizeof(CoreProblem) * (size_t)cap);

        if (nv == NULL) return;
        p->v = nv;
        p->cap = cap;
    }
    q = &p->v[p->n++];
    q->warning = warning;
    snprintf(q->path, sizeof q->path, "%s", path);
    va_start(ap, fmt);
    vsnprintf(q->message, sizeof q->message, fmt, ap);
    va_end(ap);
}

typedef struct Map {
    int known; /* the floor says the size */
    int w, h;
} Map;

/* a member that must be a whole number lo..hi when it is there (checked on the JSON of a header member) */
static void checkWhole(CoreProblems *p, const ExtJson *o, const char *key, long lo, long hi, int required, const char *base) {
    const ExtJson *j = extJsonGet(o, key);
    char path[96];

    snprintf(path, sizeof path, "%s/%s", base, key);
    if (j == NULL) {
        if (required) prob(p, 0, path, "\"%s\" is required", key);
    } else if (!isWhole(j, lo, hi)) {
        prob(p, 0, path, "\"%s\" must be a whole number from %ld to %ld", key, lo, hi);
    }
}

/* what a material part names must exist and be a usable picture: a missing one is a warning (the game skips the part and plays), a PNG that cannot tile is an error */
static void checkMaterialPart(const CoreStage *s, const ExtJson *e, const char *path, CoreProblems *p) {
    const ExtJson *m = extJsonGet(e, "material"), *fr = extJsonGet(e, "from");
    const CoreMaterial *mat;

    if (m->t != 1 || m->str == NULL || !coreMaterialRefOk(m->str)) {
        prob(p, 0, path, "\"material\" must be \"<mod>:<name>\" (letters, digits, - and _), the way a mod's materials folder names a picture");
        return;
    }
    mat = coreStageMaterial(s, m->str);
    if (mat == NULL || (mat->w == 0 && mat->h == 0)) {
        prob(p, 1, path, "the material \"%s\" is not in the mod's materials folder (materials/<name>.png): the game skips this part", m->str);
        return;
    }
    if (mat->size == 0) {
        prob(p, 0, path, "the material \"%s\" is %d x %d: a material is a square whose side divides 128 (8, 16, 32, 64 or 128), so a painted square never crosses a background tile", m->str, mat->w, mat->h);
        return;
    }
    if (mat->floor < 0) prob(p, 1, path, "the material \"%s\" has no valid floor value (materials/<name>.json {\"floor\": 0, 1, 2-7 or 16-23}): the Studio paints no floor for it", m->str);
    if (fr != NULL && fr->t == 4 && fr->n == 4 && isWhole(&fr->v[0], 0, 65535) && isWhole(&fr->v[1], 0, 65535) && isWhole(&fr->v[2], 1, 65535) && isWhole(&fr->v[3], 1, 65535) &&
        ((long long)fr->v[0].num + (long long)fr->v[2].num > mat->size || (long long)fr->v[1].num + (long long)fr->v[3].num > mat->size))
        prob(p, 0, path, "\"from\" leaves the material's %d x %d picture", mat->size, mat->size);
}

/* "floorParts" (W32): the shape of each entry and that the destination lies inside the stage's map; the source rectangle is judged by the game, which has the original's floor */
static void checkFloorParts(const CoreStage *s, CoreProblems *p) {
    const ExtJson *l = extJsonGet(&s->other, "floorParts");
    int i;

    if (l == NULL) return;
    if (l->t != 4) {
        prob(p, 0, "/floorParts", "\"floorParts\" must be a list of {\"stage\", \"from\": [x, y, w, h], \"to\": [x, y]}");
        return;
    }
    for (i = 0; i < l->n; i++) {
        const ExtJson *e = &l->v[i];
        CoreFloorPart q;
        char path[64];
        int k;

        snprintf(path, sizeof path, "/floorParts/%d", i);
        if (e->t != 2) {
            prob(p, 0, path, "a floor part is an object {\"stage\", \"from\": [x, y, w, h], \"to\": [x, y]}");
            continue;
        }
        for (k = 0; k < e->n; k++) {
            const char *key = e->keys[k];

            if (strcmp(key, "stage") && strcmp(key, "from") && strcmp(key, "to") && strcmp(key, "planes")) {
                char kp[96];

                snprintf(kp, sizeof kp, "%s/%s", path, key);
                prob(p, 0, kp, "\"%s\" is not a member of a floor part (stage, from, to, planes)", key);
            }
        }
        if (!readFloorPart(e, &q)) {
            prob(p, 0, path, "a floor part needs \"stage\" (1 to 65535), \"from\" [x, y, w, h] (whole pixels, w and h from 1), \"to\" [x, y] and, optionally, \"planes\" (a list of \"floor\" and \"floor1\")");
            continue;
        }
        if (s->floor.px != NULL && ((long long)q.tx + q.fw > s->floor.w || (long long)q.ty + q.fh > s->floor.h))
            prob(p, 0, path, "the part ends at (%lld, %lld), outside the map (%d x %d): move it or make it smaller", (long long)q.tx + q.fw, (long long)q.ty + q.fh, s->floor.w, s->floor.h);
    }
}

/* "backgroundParts" (ADR-021): the shape of each entry and that the destination lies inside the stage's map; the source rectangle is judged by the game, which has the
   original's picture */
static void checkParts(const CoreStage *s, CoreProblems *p) {
    const ExtJson *l = extJsonGet(&s->other, "backgroundParts");
    int i;

    if (l == NULL) return;
    if (l->t != 4) {
        prob(p, 0, "/backgroundParts", "\"backgroundParts\" must be a list of {\"stage\", \"from\": [x, y, w, h], \"to\": [x, y]}");
        return;
    }
    for (i = 0; i < l->n; i++) {
        const ExtJson *e = &l->v[i];
        CoreBackgroundPart q;
        char path[64];
        int k;

        snprintf(path, sizeof path, "/backgroundParts/%d", i);
        if (e->t != 2) {
            prob(p, 0, path, "a background part is an object {\"stage\", \"from\": [x, y, w, h], \"to\": [x, y]}");
            continue;
        }
        for (k = 0; k < e->n; k++) {
            const char *key = e->keys[k];

            if (strcmp(key, "stage") && strcmp(key, "material") && strcmp(key, "from") && strcmp(key, "to") && strcmp(key, "mask") && strcmp(key, "repeat")) {
                char kp[96];

                snprintf(kp, sizeof kp, "%s/%s", path, key);
                prob(p, 0, kp, "\"%s\" is not a member of a background part (stage or material, from, to, mask, repeat)", key);
            }
        }
        if (extJsonGet(e, "material") != NULL) {
            checkMaterialPart(s, e, path, p);
            if (extJsonGet(e, "stage") != NULL) {
                prob(p, 0, path, "a background part takes its picture from \"stage\" or from \"material\", not both");
                continue;
            }
        }
        if (!readPart(s, e, &q)) {
            prob(p, 0, path, "a background part needs \"stage\" (1 to 65535), \"from\" [x, y, w, h] (whole pixels, w and h from 1), \"to\" [x, y] and, optionally, \"mask\" (a file name) and \"repeat\" [nx, ny] (whole numbers from 1)");
            continue;
        }
        if (s->floor.px != NULL && ((long long)q.tx + coreBackgroundPartWidth(&q) > s->floor.w || (long long)q.ty + coreBackgroundPartHeight(&q) > s->floor.h))
            prob(p, 0, path, "the part ends at (%lld, %lld), outside the map (%d x %d): move it or make it smaller", (long long)q.tx + coreBackgroundPartWidth(&q), (long long)q.ty + coreBackgroundPartHeight(&q), s->floor.w, s->floor.h);
        if (q.mask[0] != '\0') {
            const char *c;

            for (c = q.mask; *c != '\0'; c++) {
                if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_' || *c == '.')) break;
            }
            if (*c != '\0' || q.mask[0] == '.' || strlen(q.mask) < 5 || strcmp(q.mask + strlen(q.mask) - 4, ".png"))
                prob(p, 0, path, "\"mask\" must be the name of a PNG file in the stage's folder (a-z, 0-9, - _ and .png), not a path");
        }
    }
}

/* "pieces" (W13): the Studio's records of the pieces placed on the stage. The game ignores them (it reads what they baked); the validator checks their shape and that every thing
   a record says it generated is still there. All are warnings: a stage with a damaged record still plays, and the Studio can still remove what the record names. */
static int rleCellsOk(const char *t, long expect) {
    long total = 0;

    while (*t != '\0') {
        char *end;
        long v, n;

        while (*t == ' ') t++;
        if (*t == '\0') break;
        if (*t == '-') {
            t++;
        } else {
            v = strtol(t, &end, 10);
            if (end == t || v < 0 || v > 254) return 0;
            t = end;
        }
        if (*t != '*') return 0;
        n = strtol(t + 1, &end, 10);
        if (end == t + 1 || n < 1 || (total += n) > expect) return 0;
        t = end;
    }
    return total == expect;
}

static int hasItemId(const CoreItemList *l, const char *id) {
    int i;

    for (i = 0; i < l->n; i++) {
        if (l->v[i].id != NULL && !strcmp(l->v[i].id, id)) return 1;
    }
    return 0;
}

static void checkPieces(const CoreStage *s, CoreProblems *p) {
    const ExtJson *l = extJsonGet(&s->other, "pieces");
    int i;

    if (l == NULL) return;
    if (l->t != 4) {
        prob(p, 1, "/pieces", "\"pieces\" must be a list of {\"id\", \"piece\", \"at\": [x, y], \"bounds\": [x, y, w, h], ...}");
        return;
    }
    for (i = 0; i < l->n; i++) {
        const ExtJson *e = &l->v[i], *j, *k;
        char path[96], mp[128];
        int m, n;

        snprintf(path, sizeof path, "/pieces/%d", i);
        if (e->t != 2) {
            prob(p, 1, path, "a piece record is an object {\"id\", \"piece\", \"at\": [x, y], \"bounds\": [x, y, w, h], ...}");
            continue;
        }
        j = extJsonGet(e, "id");
        if (j == NULL || j->t != 1 || j->str == NULL || j->str[0] == '\0') {
            prob(p, 1, path, "a piece record needs an \"id\" (text)");
            continue;
        }
        for (m = 0; m < i; m++) {
            k = l->v[m].t == 2 ? extJsonGet(&l->v[m], "id") : NULL;
            if (k != NULL && k->t == 1 && k->str != NULL && !strcmp(k->str, j->str)) {
                prob(p, 1, path, "another piece record has the id \"%s\"", j->str);
                break;
            }
        }
        k = extJsonGet(e, "piece");
        if (k == NULL || k->t != 1 || k->str == NULL || k->str[0] == '\0') prob(p, 1, path, "the record \"%s\" needs \"piece\" (the id of the piece in the library)", j->str);
        k = extJsonGet(e, "at");
        if (k == NULL || k->t != 4 || k->n != 2 || !isWhole(&k->v[0], -65535, 65535) || !isWhole(&k->v[1], -65535, 65535)) prob(p, 1, path, "the record \"%s\" needs \"at\": [x, y]", j->str);
        k = extJsonGet(e, "bounds");
        if (k == NULL || k->t != 4 || k->n != 4) prob(p, 1, path, "the record \"%s\" needs \"bounds\": [x, y, w, h]", j->str);
        if ((k = extJsonGet(e, "part")) != NULL) {
            CoreBackgroundPart q, *all;
            int found = 0, np;

            if (!readPart(s, k, &q)) {
                prob(p, 1, path, "the record \"%s\" has a \"part\" that is not {\"stage\", \"from\", \"to\"}", j->str);
            } else {
                np = coreStageBackgroundPartList(s, &all, NULL);
                for (m = 0; m < np && !found; m++) {
                    found = all[m].stage == q.stage && all[m].fx == q.fx && all[m].fy == q.fy && all[m].fw == q.fw && all[m].fh == q.fh && all[m].tx == q.tx && all[m].ty == q.ty;
                }
                free(all);
                if (!found) prob(p, 1, path, "the record \"%s\": its background part [%d, %d, %d, %d] at (%d, %d) is not in \"backgroundParts\" any more", j->str, q.fx, q.fy, q.fw, q.fh, q.tx, q.ty);
            }
        }
        for (m = 0; m < 2; m++) {
            const char *key = m == 0 ? "slots" : "objects";
            const CoreItemList *items = m == 0 ? &s->slots : &s->objects;

            k = extJsonGet(e, key);
            if (k == NULL) continue;
            if (k->t != 4) {
                prob(p, 1, path, "the record \"%s\": \"%s\" must be a list of ids", j->str, key);
                continue;
            }
            for (n = 0; n < k->n; n++) {
                if (k->v[n].t != 1 || k->v[n].str == NULL) prob(p, 1, path, "the record \"%s\": \"%s\" must be a list of ids", j->str, key);
                else if (!hasItemId(items, k->v[n].str)) prob(p, 1, path, "the record \"%s\": its %s \"%s\" is not in the stage any more", j->str, m == 0 ? "slot" : "object", k->v[n].str);
            }
        }
        if ((k = extJsonGet(e, "hiddenSpots")) != NULL) {
            if (k->t != 4) {
                prob(p, 1, path, "the record \"%s\": \"hiddenSpots\" must be a list of [x, y]", j->str);
            } else {
                for (n = 0; n < k->n; n++) {
                    int a;
                    int found = 0;

                    if (k->v[n].t != 4 || k->v[n].n != 2 || k->v[n].v[0].t != 0 || k->v[n].v[1].t != 0) {
                        prob(p, 1, path, "the record \"%s\": \"hiddenSpots\" must be a list of [x, y]", j->str);
                        continue;
                    }
                    for (a = 0; a < s->hiddenSpots.n && !found; a++) {
                        found = s->hiddenSpots.v[a].hasX && s->hiddenSpots.v[a].hasY && s->hiddenSpots.v[a].x == (int)k->v[n].v[0].num && s->hiddenSpots.v[a].y == (int)k->v[n].v[1].num;
                    }
                    if (!found) prob(p, 1, path, "the record \"%s\": its kick tree at (%d, %d) is not in the stage any more", j->str, (int)k->v[n].v[0].num, (int)k->v[n].v[1].num);
                }
            }
        }
        if ((k = extJsonGet(e, "floor")) != NULL) {
            const ExtJson *rc = k->t == 2 ? extJsonGet(k, "rect") : NULL, *sm = k->t == 2 ? extJsonGet(k, "stamp") : NULL, *bf = k->t == 2 ? extJsonGet(k, "before") : NULL;

            snprintf(mp, sizeof mp, "the record \"%s\": \"floor\" must be {\"rect\": [x, y, w, h], \"stamp\": text, \"before\": text} with one value per cell of the window", j->str);
            if (rc == NULL || rc->t != 4 || rc->n != 4 || sm == NULL || sm->t != 1 || bf == NULL || bf->t != 1 || sm->str == NULL || bf->str == NULL || !isWhole(&rc->v[2], 1, 65535) ||
                !isWhole(&rc->v[3], 1, 65535) || !rleCellsOk(sm->str, (long)rc->v[2].num * (long)rc->v[3].num) || !rleCellsOk(bf->str, (long)rc->v[2].num * (long)rc->v[3].num))
                prob(p, 1, path, "%s", mp);
        }
    }
}

static void checkHeader(const CoreStage *s, CoreProblems *p) {
    const ExtJson *j;
    int i, k;

    if (s->format == NULL || strcmp(s->format, CORE_STAGE_FORMAT)) prob(p, 0, "/format", "\"format\" must be \"%s\"", CORE_STAGE_FORMAT);
    if (s->hasTextFile && (s->textFile < 1 || s->textFile > 65535)) prob(p, 0, "/textFile", "\"textFile\" must be a whole number from 1 to 65535");
    if (s->hasSoundBank && (s->soundBank < 0 || s->soundBank > 255)) prob(p, 0, "/soundBank", "\"soundBank\" must be a whole number from 0 to 255");
    if (extJsonGet(&s->other, "textFile") != NULL) prob(p, 0, "/textFile", "\"textFile\" must be a whole number from 1 to 65535");
    if (extJsonGet(&s->other, "soundBank") != NULL) prob(p, 0, "/soundBank", "\"soundBank\" must be a whole number from 0 to 255");
    for (k = 0; k < NLISTS; k++) {
        char path[32];

        snprintf(path, sizeof path, "/%s", kListNames[k]);
        if (extJsonGet(&s->other, kListNames[k]) != NULL) prob(p, 0, path, "\"%s\" must be a list of objects", kListNames[k]);
    }
    if ((j = extJsonGet(&s->other, "fallback")) != NULL) {
        if (j->t != 2) {
            prob(p, 0, "/fallback", "\"fallback\" must be an object {\"stage\", \"x\", \"y\", \"dir\"}");
        } else {
            checkWhole(p, j, "stage", 1, 65535, 1, "/fallback");
            checkWhole(p, j, "x", 0, 32767, 1, "/fallback");
            checkWhole(p, j, "y", 0, 32767, 1, "/fallback");
            checkWhole(p, j, "dir", 0, 7, 0, "/fallback");
        }
    }
    if ((j = extJsonGet(&s->other, "background")) != NULL) {
        if (j->t != 2) {
            prob(p, 0, "/background", "\"background\" must be an object {\"stage\": n}: the original stage whose map picture this stage uses");
        } else {
            checkWhole(p, j, "stage", 1, 65535, 1, "/background");
            if (s->background.px != NULL) prob(p, 0, "/background", "give background.png or a \"background\" that names an original stage, not both");
        }
    }
    if ((j = extJsonGet(&s->other, "objectSheet")) != NULL && !isWhole(j, 1, 65535))
        prob(p, 0, "/objectSheet", "\"objectSheet\" must be the number of the original stage whose sprite sheet draws the stage's objects");
    for (i = 0; i < s->objects.n; i++) {
        if (coreObjectSheet(s, &s->objects.v[i]) == 0 && extJsonGet(&s->objects.v[i].rest, "sheet") == NULL) {
            prob(p, 0, "/objectSheet", "the stage has objects: name the original stage whose sprite sheet draws them (\"objectSheet\": n, the default of the stage; an object can name its own with \"sheet\": n)");
            break;
        }
    }
    {
        int sheets[CORE_OBJECT_SHEETS_MAX + 1], n = coreStageSheets(s, sheets, CORE_OBJECT_SHEETS_MAX + 1);

        if (n > CORE_OBJECT_SHEETS_MAX) { /* a stage that mixes sheets gets a sheet the game builds (ADR-021): it has limits */
            prob(p, 0, "/objects", "too many different object sheets: more than %d (the objects of one stage name at most %d original stages)", CORE_OBJECT_SHEETS_MAX, CORE_OBJECT_SHEETS_MAX);
        } else if (n > 1) {
            int pictures = coreStageObjectPictures(s);

            if (pictures > CORE_OBJECT_PICTURES_MAX) prob(p, 0, "/objects", "too many different object pictures: %d of %d (remove some objects, or use fewer of the pieces, so that fewer different pictures are drawn)", pictures, CORE_OBJECT_PICTURES_MAX);
        }
    }
    checkParts(s, p);
    checkFloorParts(s, p);
    checkPieces(s, p);
    if ((j = extJsonGet(&s->other, "music")) != NULL) {
        if (j->t != 2) {
            prob(p, 0, "/music", "\"music\" must be an object {\"bank\", \"track\"}");
        } else {
            checkWhole(p, j, "bank", 0, 255, 1, "/music");
            checkWhole(p, j, "track", 0, 65535, 0, "/music");
        }
    }
    if ((j = extJsonGet(&s->other, "spriteColor")) != NULL) {
        int ok = j->t == 4 && j->n == 4;

        for (i = 0; ok && i < 4; i++) ok = isWhole(&j->v[i], 0, 255);
        if (!ok) prob(p, 0, "/spriteColor", "\"spriteColor\" must be a list of four whole numbers 0-255: r, g, b and cd");
    }
    if ((j = extJsonGet(&s->other, "banner")) != NULL) {
        const ExtJson *a = j->t == 2 ? extJsonGet(j, "area") : NULL, *pl = j->t == 2 ? extJsonGet(j, "place") : NULL;

        if (a == NULL || pl == NULL || a->t != 1 || pl->t != 1) prob(p, 0, "/banner", "\"banner\" needs \"area\" and \"place\", each a text name \"<mod>:<text>\"");
    }
}

/* the x, y, dir and area of an item; spawns also need x and y inside the map */
static void checkItemFields(const CoreItem *it, const char *list, int i, int isSpawn, const Map *map, CoreProblems *p) {
    int isBattle = !strcmp(list, "battles"); /* a battle entry's "area" is the number of its area, not a rectangle */
    static const char *const typed[4] = {"x", "y", "dir", "area"};
    char path[96];
    int t;

    for (t = 0; t < 4; t++) {
        if (extJsonGet(&it->rest, typed[t]) == NULL || (isBattle && t == 3)) continue;
        snprintf(path, sizeof path, "/%s/%d/%s", list, i, typed[t]);
        if (t == 3) prob(p, 0, path, "\"area\" must be an object {\"x\", \"y\", \"w\", \"h\"[, \"facing\"]} of whole numbers");
        else prob(p, 0, path, "\"%s\" must be a whole number", typed[t]);
    }
    if (it->hasDir && (it->dir < 0 || it->dir > 7)) {
        snprintf(path, sizeof path, "/%s/%d/dir", list, i);
        prob(p, 0, path, "\"dir\" must be a direction from 0 to 7");
    }
    if (isSpawn) {
        if (!it->hasX && extJsonGet(&it->rest, "x") == NULL) {
            snprintf(path, sizeof path, "/%s/%d/x", list, i);
            prob(p, 0, path, "a spawn needs \"x\" (pixels of the map)");
        }
        if (!it->hasY && extJsonGet(&it->rest, "y") == NULL) {
            snprintf(path, sizeof path, "/%s/%d/y", list, i);
            prob(p, 0, path, "a spawn needs \"y\" (pixels of the map)");
        }
        if (map->known && it->hasX && (it->x < 0 || it->x >= map->w)) {
            snprintf(path, sizeof path, "/%s/%d/x", list, i);
            prob(p, 0, path, "x %d is outside the map (%d x %d)", it->x, map->w, map->h);
        }
        if (map->known && it->hasY && (it->y < 0 || it->y >= map->h)) {
            snprintf(path, sizeof path, "/%s/%d/y", list, i);
            prob(p, 0, path, "y %d is outside the map (%d x %d)", it->y, map->w, map->h);
        }
    }
    if (it->hasArea) {
        const CoreArea *a = &it->area;

        if (a->w <= 0) {
            snprintf(path, sizeof path, "/%s/%d/area/w", list, i);
            prob(p, 0, path, "the area's width must be above 0");
        }
        if (a->h <= 0) {
            snprintf(path, sizeof path, "/%s/%d/area/h", list, i);
            prob(p, 0, path, "the area's height must be above 0");
        }
        if (map->known) {
            if (a->x < 0 || a->x >= map->w) {
                snprintf(path, sizeof path, "/%s/%d/area/x", list, i);
                prob(p, 0, path, "the area starts at x %d, outside the map (%d x %d)", a->x, map->w, map->h);
            } else if (a->w > 0 && (long long)a->x + a->w > map->w) {
                snprintf(path, sizeof path, "/%s/%d/area/w", list, i);
                prob(p, 0, path, "the area reaches x %lld, past the map's width %d", (long long)a->x + a->w, map->w);
            }
            if (a->y < 0 || a->y >= map->h) {
                snprintf(path, sizeof path, "/%s/%d/area/y", list, i);
                prob(p, 0, path, "the area starts at y %d, outside the map (%d x %d)", a->y, map->w, map->h);
            } else if (a->h > 0 && (long long)a->y + a->h > map->h) {
                snprintf(path, sizeof path, "/%s/%d/area/h", list, i);
                prob(p, 0, path, "the area reaches y %lld, past the map's height %d", (long long)a->y + a->h, map->h);
            }
        }
    }
}

/* an object of the map (ADR-019 section 3): the piece it draws is a frame of the stage's one sheet; every member is a small whole number */
static void checkObject(const CoreItem *it, int i, CoreProblems *p) {
    static const struct { const char *key; long lo, hi; } members[] = {
        {"frame", 0, 255}, {"depth", 0, 255}, {"anim", 0, 255}, {"margin", 1, 255}, {"clutRow", 0, 255}, {"visible", 0, 1}, {"cycle", 0, 3},
        {"cycleFirst", 0, 255}, {"cycleLast", 0, 255}, {"cycleDelay", 0, 255}, {"sortY", -32768, 32767}, {"cycleTime", -32768, 32767}};
    char path[96];
    int k, m;

    if (!it->hasX || !it->hasY) {
        snprintf(path, sizeof path, "/objects/%d", i);
        prob(p, 0, path, "an object needs \"x\" and \"y\" (pixels of the map)");
    }
    if ((it->hasX && (it->x < -32768 || it->x > 32767)) || (it->hasY && (it->y < -32768 || it->y > 32767))) {
        snprintf(path, sizeof path, "/objects/%d", i);
        prob(p, 0, path, "x and y must be from -32768 to 32767");
    }
    if (extJsonGet(&it->rest, "frame") == NULL) {
        snprintf(path, sizeof path, "/objects/%d/frame", i);
        prob(p, 0, path, "an object needs a \"frame\": the piece of the sheet it draws");
    }
    for (k = 0; k < it->rest.n; k++) {
        const char *key = it->rest.keys[k];
        const ExtJson *v = &it->rest.v[k];
        int known = 0;

        snprintf(path, sizeof path, "/objects/%d/%s", i, key);
        for (m = 0; m < (int)(sizeof members / sizeof members[0]); m++) {
            if (strcmp(key, members[m].key)) continue;
            known = 1;
            if (!isWhole(v, members[m].lo, members[m].hi)) prob(p, 0, path, "\"%s\" must be a whole number from %ld to %ld", key, members[m].lo, members[m].hi);
        }
        if (known) continue;
        if (!strcmp(key, "sheet")) {
            if (!isWhole(v, 1, 65535)) prob(p, 0, path, "\"sheet\" must be the number of the original stage whose sprite sheet draws this object");
        } else if (!strcmp(key, "kind")) prob(p, 0, path, "hidden spots are not objects: list them in \"hiddenSpots\"");
        else prob(p, 0, path, "\"%s\" is not an object member (frame, depth, anim, margin, clutRow, visible, cycle, cycleFirst, cycleLast, cycleDelay, sortY, cycleTime)", key);
    }
}

/* a battle entry: its list of battles against the engine's cap, and its optional seed */
static void checkBattle(const CoreItem *it, int i, CoreProblems *p) {
    const ExtJson *sl = extJsonGet(&it->rest, "slots"), *seed = extJsonGet(&it->rest, "seed");
    char path[96];

    if (sl != NULL && sl->t == 4 && sl->n > coreEngineLimits.maxBattlesPerArea) {
        snprintf(path, sizeof path, "/battles/%d/slots", i);
        prob(p, 0, path, "this area has %d battles; the engine admits %d", sl->n, coreEngineLimits.maxBattlesPerArea);
    }
    if (seed != NULL && !(seed->t == 0 && seed->num >= 0 && seed->num <= 4294967295.0 && (double)(uint32_t)seed->num == seed->num)) {
        snprintf(path, sizeof path, "/battles/%d/seed", i);
        prob(p, 0, path, "\"seed\" must be a whole number from 0 to 4294967295");
    }
    /* a battle that can fire loads its music's sound bank before the fight (pc/battle/menu.c, SOUND.loadBank((music >> 18) & 0x7F)); bank 0 and
       banks past the table have no files and stop the game. A placeholder that never fires (rate 0, as the original's empty areas) is left alone. */
    {
        const ExtJson *rate = extJsonGet(&it->rest, "rate");
        int k;

        if (rate == NULL || rate->t != 0 || rate->num <= 0 || sl == NULL || sl->t != 4) return;
        for (k = 0; k < sl->n; k++) {
            const ExtJson *mu = sl->v[k].t == 2 ? extJsonGet(&sl->v[k], "music") : NULL;
            long word = isWhole(mu, 0, 2147483647L) ? (long)mu->num : -1;

            if (extJsonGet(&sl->v[k], "encounter") == NULL) continue;
            if (coreBattleMusicBank(word) == 0) {
                snprintf(path, sizeof path, "/battles/%d/slots/%d/music", i, k);
                prob(p, 0, path, "the battle music %ld names no sound bank of the game: " CORE_BATTLE_MUSIC_ADVICE, word);
            }
        }
    }
}

/* the fights a stage's fishing and the prize of its hidden spots start: every result {"encounter", "stage", "music"} anywhere under `j` (a cell, a list of
   them, the default, a slot's cells) needs a music that names a sound bank, as a battle's slot does */
static void checkCatchMusic(const ExtJson *j, const char *path, CoreProblems *p) {
    char sub[200];
    int i;

    if (j == NULL || strlen(path) > 150) return;
    if (j->t == 2 && extJsonGet(j, "encounter") != NULL && extJsonGet(j, "music") != NULL) {
        const ExtJson *mu = extJsonGet(j, "music");
        long word = isWhole(mu, 0, 2147483647L) ? (long)mu->num : -1;

        if (coreBattleMusicBank(word) == 0) {
            snprintf(sub, sizeof sub, "%s/music", path);
            prob(p, 0, sub, "the battle music %ld names no sound bank of the game: " CORE_BATTLE_MUSIC_ADVICE, word);
        }
    }
    if (j->t != 2 && j->t != 4) return;
    for (i = 0; i < j->n; i++) {
        if (j->t == 2) snprintf(sub, sizeof sub, "%s/%s", path, j->keys[i]);
        else snprintf(sub, sizeof sub, "%s/%d", path, i);
        checkCatchMusic(&j->v[i], sub, p);
    }
}

typedef struct IdRef {
    const char *id;
    int list, index;
} IdRef;

static int idRefCmp(const void *a, const void *b) {
    const IdRef *x = (const IdRef *)a, *y = (const IdRef *)b;
    int c = strcmp(x->id, y->id);

    if (c) return c;
    if (x->list != y->list) return x->list - y->list;
    return x->index - y->index;
}

/* every id is there, well formed (1-48 of a-z, 0-9, - and _) and unique in the whole stage */
static void checkIds(const CoreStage *s, CoreProblems *p) {
    IdRef *refs;
    int total = 0, n = 0, k, i;

    for (k = 0; k < NLISTS; k++) total += listOfConst(s, k)->n;
    refs = (IdRef *)malloc(sizeof(IdRef) * (size_t)(total > 0 ? total : 1));
    if (refs == NULL) return;
    for (k = 0; k < NLISTS; k++) {
        const CoreItemList *l = listOfConst(s, k);

        for (i = 0; i < l->n; i++) {
            char path[96];

            snprintf(path, sizeof path, "/%s/%d/id", kListNames[k], i);
            if (l->v[i].id == NULL) {
                prob(p, 0, path, "\"id\" is required: 1 to 48 characters of a-z, 0-9, - and _");
            } else if (!extValidKey(l->v[i].id)) {
                prob(p, 0, path, "the id \"%s\" is not valid: 1 to 48 characters of a-z, 0-9, - and _", l->v[i].id);
            } else {
                refs[n].id = l->v[i].id;
                refs[n].list = k;
                refs[n].index = i;
                n++;
            }
        }
    }
    qsort(refs, (size_t)n, sizeof *refs, idRefCmp);
    for (i = 1; i < n; i++) {
        char path[96];

        if (strcmp(refs[i].id, refs[i - 1].id)) continue;
        snprintf(path, sizeof path, "/%s/%d/id", kListNames[refs[i].list], refs[i].index);
        prob(p, 0, path, "the id \"%s\" is already used by /%s/%d (ids are unique in the whole stage)", refs[i].id, kListNames[refs[i - 1].list], refs[i - 1].index);
    }
    free(refs);
}

static int floorValueOk(int v) {
    return v <= 7 || (v >= 16 && v <= 23);
}

/* the planes: sizes, the engine's caps on the map, the floor values, and what the other planes name against the lists */
static void checkPlanes(const CoreStage *s, const Map *map, CoreProblems *p) {
    const CoreEngineLimits *lim = &coreEngineLimits;
    const PngImage *fl = &s->floor;
    int maxSlot = -1, maxArea = 0;
    size_t i, n;

    if (fl->px == NULL) {
        prob(p, 0, "/floor.png", "floor.png is required");
        return;
    }
    if (fl->w % lim->cellPixels || fl->h % lim->cellPixels)
        prob(p, 0, "/floor.png", "the size %d x %d is not a multiple of %d (a map is made of tiles of %d x %d px)", fl->w, fl->h, lim->cellPixels, lim->cellPixels,
             lim->cellPixels);
    else if (fl->w / lim->cellPixels > lim->maxMapCells || fl->h / lim->cellPixels > lim->maxMapCells)
        prob(p, 0, "/floor.png", "the map is %d x %d tiles; the engine admits %d each way", fl->w / lim->cellPixels, fl->h / lim->cellPixels, lim->maxMapCells);
    else if (fl->w / lim->cellPixels * (fl->h / lim->cellPixels) > lim->maxBackgroundTiles)
        prob(p, 0, "/floor.png", "the map has %d tiles of %d px; the engine admits %d", fl->w / lim->cellPixels * (fl->h / lim->cellPixels), lim->cellPixels,
             lim->maxBackgroundTiles);
    {
        const struct { const char *name; const PngImage *im; } others[4] = {{"/floor1.png", &s->floor1}, {"/triggers.png", &s->triggers}, {"/areas.png", &s->areas}, {"/background.png", &s->background}};
        int k;

        for (k = 0; k < 4; k++) {
            if (others[k].im->px != NULL && (others[k].im->w != fl->w || others[k].im->h != fl->h))
                prob(p, 0, others[k].name, "it is %d x %d and the floor is %d x %d (every layer has one pixel per pixel of the map)", others[k].im->w, others[k].im->h, fl->w,
                     fl->h);
        }
    }
    n = (size_t)fl->w * (size_t)fl->h;
    for (i = 0; i < n; i++) {
        if (!floorValueOk(fl->px[i])) {
            prob(p, 0, "/floor.png", "the floor value %d (at %d, %d) has no meaning for the field: use 0 (closed), 1 (flat), 2-7 (slopes) or 16-23 (mirrored slopes)",
                 fl->px[i], (int)(i % (size_t)fl->w), (int)(i / (size_t)fl->w));
            break;
        }
    }
    if (s->floor1.px != NULL && s->floor1.w == fl->w && s->floor1.h == fl->h) {
        for (i = 0; i < n; i++) {
            if (!floorValueOk(s->floor1.px[i])) {
                prob(p, 0, "/floor1.png", "the floor value %d (at %d, %d) has no meaning for the field: use 0 (closed), 1 (flat), 2-7 (slopes) or 16-23 (mirrored slopes)",
                     s->floor1.px[i], (int)(i % (size_t)fl->w), (int)(i / (size_t)fl->w));
                break;
            }
        }
    }
    if (map->known && s->triggers.px != NULL && s->triggers.w == fl->w && s->triggers.h == fl->h) {
        for (i = 0; i < n; i++) if (s->triggers.px[i] != 0 && (s->triggers.px[i] & 0x1F) > maxSlot) maxSlot = s->triggers.px[i] & 0x1F;
        if (maxSlot >= s->slots.n)
            prob(p, 0, "/triggers.png", "a cell names the slot %d (a cell holds direction << 5 | slot) and the stage has %d slot(s): slots count from 0, in list order", maxSlot,
                 s->slots.n);
    }
    if (map->known && s->areas.px != NULL && s->areas.w == fl->w && s->areas.h == fl->h) {
        for (i = 0; i < n; i++) if (s->areas.px[i] > maxArea) maxArea = s->areas.px[i];
        if (maxArea > s->battles.n)
            prob(p, 0, "/areas.png", "a cell holds the area %d and the stage has %d battle entries: an area cell n is the n-th entry of \"battles\", from 1", maxArea,
                 s->battles.n);
    }
}

/* The characters 1, 0x6A, 0x146 and 0x147 are the player's own looks (include/field/field_map.h FIELD_CHARACTER_PLAYER; src/field/field_mode/field.c: the
   loop that makes the NPCs skips them, and createParty makes the player look like the first of them whose conditions hold). As an actor entry they never
   draw a character of their own. */
static void checkPlayerCharacter(const CoreItem *it, int index, CoreProblems *p) {
    const ExtJson *who = extJsonGet(&it->rest, "character");
    char path[96];

    if (who == NULL || who->t != 0 || !(who->num == 1 || who->num == 0x6A || who->num == 0x146 || who->num == 0x147)) return;
    snprintf(path, sizeof path, "/actors/%d/character", index);
    prob(p, 1, path, "character %d is one of the player's own characters: the game draws nothing for it as an actor here (when its conditions hold the player takes that look instead)", (int)who->num);
}

int coreStageValidate(const CoreStage *s, CoreProblems *out) {
    Map map;
    int k, i, errors = 0;

    map.known = s->floor.px != NULL && s->floor.w > 0 && s->floor.h > 0;
    map.w = s->floor.w;
    map.h = s->floor.h;
    checkHeader(s, out);
    if (s->spawns.n < 1 && extJsonGet(&s->other, "spawns") == NULL) prob(out, 0, "/spawns", "at least one spawn is needed (the first is the default)");
    checkIds(s, out);
    for (k = 0; k < NLISTS; k++) {
        const CoreItemList *l = listOfConst(s, k);

        for (i = 0; i < l->n; i++) {
            checkItemFields(&l->v[i], kListNames[k], i, k == 0, &map, out);
            if (k == 2) checkPlayerCharacter(&l->v[i], i, out);
            if (k == 4) checkBattle(&l->v[i], i, out);
            if (k == 5) checkObject(&l->v[i], i, out);
        }
    }
    if (s->hiddenSpots.n > 64) prob(out, 0, "/hiddenSpots/add", "the stage has %d hidden spots; the game admits 64", s->hiddenSpots.n);
    for (i = 0; i < s->hiddenSpots.n; i++) {
        const CoreItem *sp = &s->hiddenSpots.v[i];
        char path[96];

        snprintf(path, sizeof path, "/hiddenSpots/add/%d", i);
        if (!sp->hasX || !sp->hasY) prob(out, 0, path, "a hidden spot needs \"x\" and \"y\" (map pixels)");
        else if (sp->x < 0 || sp->x > 32767 || sp->y < 1 || sp->y > 32767) prob(out, 0, path, "x must be from 0 to 32767 and y from 1 to 32767 (the object table ends at y 0)");
    }
    checkCatchMusic(extJsonGet(&s->other, "fishing"), "/fishing", out);
    if (s->hasSpots) checkCatchMusic(extJsonGet(&s->spotsRest, "prize"), "/hiddenSpots/prize", out);
    if (s->slots.n > coreEngineLimits.maxTriggerSlots)
        prob(out, 0, "/slots", "the stage has %d slots; the engine admits %d", s->slots.n, coreEngineLimits.maxTriggerSlots);
    checkPlanes(s, &map, out);
    if (map.known && s->spawns.n > 0 && s->spawns.v[0].hasX && s->spawns.v[0].hasY && s->spawns.v[0].x >= 0 && s->spawns.v[0].x < map.w && s->spawns.v[0].y >= 0 &&
        s->spawns.v[0].y < map.h && s->floor.px[(size_t)s->spawns.v[0].y * (size_t)map.w + (size_t)s->spawns.v[0].x] == 0)
        prob(out, 1, "/spawns/0", "the default spawn is on a closed cell of floor.png (value 0): the player would begin inside a wall");
    for (i = 0; i < out->n; i++) if (!out->v[i].warning) errors++;
    return errors;
}
