/*
 * stagecoretest: the stage-v2 model of pc/core/stage.c (ADR-018 section 2). It links ONLY libdw3core.a and libc/libm.
 * It builds a synthetic stage in a scratch directory ($TMPDIR, default /tmp), generating the PNGs with png_write.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/png_write.h"
#include "core/stage.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char sRoot[500];

/* the first `cap` well formed parts of the stage in `out`; how many parts the stage has */
static int partsOf(const CoreStage *s, CoreBackgroundPart *out, int cap) {
    CoreBackgroundPart *all;
    const int n = coreStageBackgroundPartList(s, &all, NULL);

    if (n > 0) memcpy(out, all, sizeof *out * (size_t)(n < cap ? n : cap));
    free(all);
    return n;
}

static void writeBytes(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "wb");

    if (f == NULL) { printf("cannot write %s\n", path); exit(2); }
    fwrite(data, 1, len, f);
    fclose(f);
}

/* a w x h plane filled with `fill`, with a 64-entry grey palette; `mark` (may be NULL) is set at (mx, my) */
static void writePlane(const char *dir, const char *name, int w, int h, int fill, int mx, int my, int mark) {
    uint8_t rgb[64 * 3], *px = (uint8_t *)malloc((size_t)w * (size_t)h), *png = NULL;
    size_t len = 0;
    char path[1000];
    int i;

    for (i = 0; i < 64; i++) rgb[i * 3] = rgb[i * 3 + 1] = rgb[i * 3 + 2] = (uint8_t)(i * 4);
    memset(px, fill, (size_t)w * (size_t)h);
    if (mark >= 0) px[my * w + mx] = (uint8_t)mark;
    CHECK(pngWriteIndexed(px, w, h, 8, rgb, 64, NULL, 0, &png, &len) == 0);
    snprintf(path, sizeof path, "%s/%s", dir, name);
    writeBytes(path, png, len);
    free(png);
    free(px);
}

static void makeDir(const char *name, char *out, size_t cap) {
    snprintf(out, cap, "%s/%s", sRoot, name);
    mkdir(out, 0755);
}

static void removeStage(const char *dir) {
    static const char *const files[] = {"stage.json", "floor.png", "floor1.png", "areas.png", "triggers.png", "background.png"};
    char path[1000];
    size_t i;

    for (i = 0; i < sizeof files / sizeof *files; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        remove(path);
    }
    rmdir(dir);
}

static char *readAll(const char *dir, const char *name, size_t *len) {
    char path[1000];
    FILE *f;
    char *buf;

    snprintf(path, sizeof path, "%s/%s", dir, name);
    f = fopen(path, "rb");
    if (f == NULL) { *len = 0; return NULL; }
    fseek(f, 0, SEEK_END);
    *len = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc(*len + 1);
    CHECK(fread(buf, 1, *len, f) == *len);
    buf[*len] = '\0';
    fclose(f);
    return buf;
}

static int sameFile(const char *dirA, const char *dirB, const char *name) {
    size_t la, lb;
    char *a = readAll(dirA, name, &la), *b = readAll(dirB, name, &lb);
    int same = a != NULL && b != NULL && la == lb && memcmp(a, b, la) == 0;

    free(a);
    free(b);
    return same;
}

/* ---- the stage under test ---- */

static const char *const kSpawns = "[{\"id\":\"main\",\"x\":100,\"y\":100,\"dir\":4}]";
static const char *const kSlots =
    "[{\"id\":\"park\",\"stage\":330,\"x\":5,\"y\":6,\"dir\":0,\"area\":{\"x\":10,\"y\":10,\"w\":32,\"h\":16,\"facing\":2},"
    "\"custom\":{\"deep\":[1,2,{\"k\":null,\"s\":\"a\\u00e9\\\"b\"}],\"flag\":false}}]";
static const char *const kBattles = "[{\"id\":\"grass\",\"area\":1,\"rate\":3,\"seed\":7,\"slots\":[{\"encounter\":1,\"stage\":1,\"music\":1610874880}]}]";

static void buildJson(char *out, size_t cap, const char *spawns, const char *slots, const char *battles) {
    snprintf(out, cap,
             "{\"$schema\":\"x.json\",\"format\":\"stage-v2\",\"about\":\"hi\",\"fallback\":{\"stage\":330,\"x\":10,\"y\":10},"
             "\"textFile\":211,\"soundBank\":9,\"music\":{\"bank\":9,\"track\":0},\"spriteColor\":[1,2,3,0],\"spawns\":%s,\"slots\":%s,"
             "\"actors\":[{\"id\":\"ranger\",\"character\":69,\"x\":50,\"y\":60,\"dir\":2,\"about\":\"Guards the gate.\",\"talks\":[{\"text\":\"m:t\"}]}],\"events\":[],"
             "\"battles\":%s,\"mystery\":true}",
             spawns, slots, battles);
}

/* writes a stage folder with the given stage.json and planes (a size of 0 leaves the plane out) */
static void makeStage(const char *dir, const char *json, int floorW, int floorH, int trigW, int trigH) {
    char path[1000];

    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, json, strlen(json));
    writePlane(dir, "floor.png", floorW, floorH, 1, 0, 0, -1);
    writePlane(dir, "areas.png", floorW, floorH, 0, 140, 140, 1);
    if (trigW > 0) writePlane(dir, "triggers.png", trigW, trigH, 0, 20, 20, 32);
    writePlane(dir, "background.png", floorW, floorH, 3, 0, 0, -1);
}

static int hasProblem(const CoreProblems *p, const char *path) {
    int i;

    for (i = 0; i < p->n; i++) if (!strcmp(p->v[i].path, path) && !p->v[i].warning) return 1;
    return 0;
}

/* whether some error's message starts with `text` */
static int problemSays(const CoreProblems *p, const char *text) {
    int i;

    for (i = 0; i < p->n; i++) if (!p->v[i].warning && !strncmp(p->v[i].message, text, strlen(text))) return 1;
    return 0;
}

/* loads `json` with 256 x 256 planes (or the sizes given) and says whether validation names `path` */
static int bad(const char *json, int floorW, int floorH, int trigW, int trigH, const char *path) {
    char dir[800], err[300];
    CoreStage s;
    CoreProblems p;
    int found, rc;

    makeDir("bad", dir, sizeof dir);
    makeStage(dir, json, floorW, floorH, trigW, trigH);
    memset(&p, 0, sizeof p);
    rc = coreStageLoad(&s, dir, err, sizeof err);
    CHECK(rc == 0);
    if (rc != 0) { printf("  load: %s\n", err); removeStage(dir); return 0; }
    CHECK(coreStageValidate(&s, &p) > 0);
    found = hasProblem(&p, path);
    if (!found) {
        int i;

        printf("  expected a problem at %s; got:\n", path);
        for (i = 0; i < p.n; i++) printf("    %s: %s\n", p.v[i].path, p.v[i].message);
    }
    coreProblemsFree(&p);
    coreStageFree(&s);
    removeStage(dir);
    return found;
}

static void testGood(void) {
    char json[4000], dirA[800], dirB[800], dirC[800], err[300];
    CoreStage s;
    CoreProblems p;
    char *text;
    size_t len;
    static const char *const files[] = {"stage.json", "floor.png", "areas.png", "triggers.png", "background.png"};
    size_t i;

    buildJson(json, sizeof json, kSpawns, kSlots, kBattles);
    makeDir("a", dirA, sizeof dirA);
    makeDir("b", dirB, sizeof dirB);
    makeDir("c", dirC, sizeof dirC);
    makeStage(dirA, json, 256, 256, 256, 256);

    memset(&p, 0, sizeof p);
    CHECK(coreStageLoad(&s, dirA, err, sizeof err) == 0);
    CHECK(coreStageValidate(&s, &p) == 0);
    CHECK(p.n == 0);
    coreProblemsFree(&p);
    CHECK(s.spawns.n == 1 && s.spawns.v[0].id != NULL && !strcmp(s.spawns.v[0].id, "main") && s.spawns.v[0].x == 100 && s.spawns.v[0].dir == 4);
    CHECK(s.slots.n == 1 && s.slots.v[0].hasArea && s.slots.v[0].area.w == 32 && s.slots.v[0].area.hasFacing && s.slots.v[0].area.facing == 2);
    CHECK(s.actors.n == 1 && s.events.n == 0 && s.battles.n == 1);
    CHECK(extJsonGet(&s.actors.v[0].rest, "about") != NULL);
    CHECK(s.hasTextFile && s.textFile == 211 && s.hasSoundBank && s.soundBank == 9);
    CHECK(s.floor.w == 256 && s.floor.h == 256 && s.areas.px != NULL && s.triggers.px != NULL && s.background.px != NULL);

    /* save -> load -> save is byte-identical, and nothing the model does not type is lost */
    CHECK(coreStageSave(&s, dirB, err, sizeof err) == 0 || printf("  %s\n", err));
    coreStageFree(&s);
    CHECK(coreStageLoad(&s, dirB, err, sizeof err) == 0);
    CHECK(coreStageSave(&s, dirC, err, sizeof err) == 0);
    for (i = 0; i < sizeof files / sizeof *files; i++) {
        CHECK(sameFile(dirB, dirC, files[i]));
        if (!sameFile(dirB, dirC, files[i])) printf("  differs: %s\n", files[i]);
    }
    text = readAll(dirB, "stage.json", &len);
    CHECK(text != NULL);
    if (text != NULL) {
        CHECK(strstr(text, "\"mystery\": true") != NULL);
        CHECK(strstr(text, "\"$schema\": \"x.json\"") != NULL);
        CHECK(strstr(text, "\"deep\": [") != NULL && strstr(text, "\"k\": null") != NULL && strstr(text, "\"flag\": false") != NULL);
        CHECK(strstr(text, "\"s\": \"a\xc3\xa9\\\"b\"") != NULL);
        CHECK(strstr(text, "\"spriteColor\": [1, 2, 3, 0]") != NULL);
        CHECK(strstr(text, "\"talks\"") != NULL && strstr(text, "\"character\": 69") != NULL && strstr(text, "\"seed\": 7") != NULL);
        CHECK(strstr(text, "\"about\": \"Guards the gate.\"") != NULL);
        CHECK(text[len - 1] == '\n');
        free(text);
    }
    coreStageFree(&s);
    removeStage(dirA);
    removeStage(dirB);
    removeStage(dirC);
}

static void testLoadFailures(void) {
    char dir[800], path[1000], err[300];
    CoreStage s;

    makeDir("lf", dir, sizeof dir);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) != 0); /* nothing there */
    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, "{\"format\":\"stage-v2\"}", 21);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) != 0); /* no floor.png */
    writeBytes(path, "[1]", 3);
    writePlane(dir, "floor.png", 128, 128, 1, 0, 0, -1);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) != 0); /* not an object */
    removeStage(dir);
}

static void testRules(void) {
    char json[4000], slots[2000], battles[2000], many[1200];
    int i;

    buildJson(json, sizeof json, "[]", kSlots, kBattles);
    CHECK(bad(json, 256, 256, 256, 256, "/spawns"));

    snprintf(slots, sizeof slots, "[{\"id\":\"main\",\"x\":1}]"); /* the id of the spawn */
    buildJson(json, sizeof json, kSpawns, slots, kBattles);
    CHECK(bad(json, 256, 256, 256, 256, "/slots/0/id"));

    snprintf(slots, sizeof slots, "[{\"id\":\"Bad Id\"}]");
    buildJson(json, sizeof json, kSpawns, slots, kBattles);
    CHECK(bad(json, 256, 256, 256, 256, "/slots/0/id"));

    snprintf(slots, sizeof slots, "[{\"id\":\"a\"},{\"id\":\"b\",\"area\":{\"x\":250,\"y\":10,\"w\":32,\"h\":16}}]");
    buildJson(json, sizeof json, kSpawns, slots, kBattles);
    CHECK(bad(json, 256, 256, 256, 256, "/slots/1/area/w"));

    buildJson(json, sizeof json, kSpawns, kSlots, kBattles);
    CHECK(bad(json, 200, 200, 0, 0, "/floor.png")); /* not a multiple of 128 */
    CHECK(bad(json, 256, 256, 128, 256, "/triggers.png")); /* the layers differ in size */

    many[0] = '\0';
    for (i = 0; i < 9; i++) strcat(many, i ? ",{\"encounter\":1,\"stage\":1,\"music\":1610874880}" : "{\"encounter\":1,\"stage\":1,\"music\":1610874880}");
    snprintf(battles, sizeof battles, "[{\"id\":\"grass\",\"area\":1,\"rate\":3,\"slots\":[%s]}]", many);
    buildJson(json, sizeof json, kSpawns, kSlots, battles);
    CHECK(bad(json, 256, 256, 256, 256, "/battles/0/slots"));

    snprintf(battles, sizeof battles, "[{\"id\":\"grass\",\"area\":1,\"rate\":3,\"seed\":-1,\"slots\":[]}]");
    buildJson(json, sizeof json, kSpawns, kSlots, battles);
    CHECK(bad(json, 256, 256, 256, 256, "/battles/0/seed"));

    snprintf(slots, sizeof slots, "[{\"id\":\"a\",\"x\":1.5}]"); /* a typed member of the wrong shape is kept and named */
    buildJson(json, sizeof json, kSpawns, slots, kBattles);
    CHECK(bad(json, 256, 256, 256, 256, "/slots/0/x"));

    buildJson(json, sizeof json, kSpawns, "[]", kBattles); /* the triggers plane names slot 0 */
    CHECK(bad(json, 256, 256, 256, 256, "/triggers.png"));
    buildJson(json, sizeof json, kSpawns, kSlots, "[]"); /* the areas plane names area 1 */
    CHECK(bad(json, 256, 256, 256, 256, "/areas.png"));

    /* the engine's caps are a const table */
    CHECK(coreEngineLimits.maxMapCells == 255 && coreEngineLimits.cellPixels == 128 && coreEngineLimits.maxBackgroundTiles == 255);
    CHECK(coreEngineLimits.maxTriggerSlots == 32 && coreEngineLimits.maxBattlesPerArea == 8);
}


/* stage-v2 keeps an "objects" list and a second floor: save -> load -> save is byte-identical, and the second floor is validated like the floor */
static void testObjectsFloor1(void) {
    char json[4000], dirA[800], dirB[800], dirC[800], err[300];
    CoreStage s;
    CoreProblems p;
    char *text;
    size_t len;

    buildJson(json, sizeof json, kSpawns, kSlots, kBattles);
    {
        char *end = strrchr(json, '}');

        snprintf(end, 300, ",\"objectSheet\":330,\"objects\":[{\"id\":\"tree-1\",\"x\":300,\"y\":310,\"frame\":6,\"depth\":2},{\"id\":\"sign\",\"x\":40,\"y\":50,\"frame\":3}]}");
    }
    makeDir("f1a", dirA, sizeof dirA);
    makeDir("f1b", dirB, sizeof dirB);
    makeDir("f1c", dirC, sizeof dirC);
    makeStage(dirA, json, 256, 256, 256, 256);
    writePlane(dirA, "floor1.png", 256, 256, 1, 4, 4, 2);

    memset(&p, 0, sizeof p);
    CHECK(coreStageLoad(&s, dirA, err, sizeof err) == 0);
    CHECK(coreStageValidate(&s, &p) == 0);
    coreProblemsFree(&p);
    {
        /* W22: the player's own characters (1, 0x6A, 0x146, 0x147) draw nothing as an actor: a warning, not an error; a normal character none */
        ExtJson *who = (ExtJson *)extJsonGet(&s.actors.v[0].rest, "character");
        static const int own[] = {1, 0x6A, 0x146, 0x147};
        size_t k;
        int i, found;

        CHECK(who != NULL);
        for (k = 0; who != NULL && k < sizeof own / sizeof own[0]; k++) {
            who->num = own[k];
            memset(&p, 0, sizeof p);
            CHECK(coreStageValidate(&s, &p) == 0); /* only a warning */
            for (i = 0, found = 0; i < p.n; i++) found |= p.v[i].warning && !strcmp(p.v[i].path, "/actors/0/character") && strstr(p.v[i].message, "player's own") != NULL;
            CHECK(found);
            coreProblemsFree(&p);
        }
        if (who != NULL) who->num = 2;
        memset(&p, 0, sizeof p);
        CHECK(coreStageValidate(&s, &p) == 0 && p.n == 0);
        coreProblemsFree(&p);
        if (who != NULL) who->num = 69;
    }
    CHECK(s.objects.n == 2 && !strcmp(s.objects.v[0].id, "tree-1") && s.objects.v[0].x == 300 && s.objects.v[0].y == 310 && s.objects.v[0].rest.n == 2);
    CHECK(s.floor1.px != NULL && s.floor1.w == 256 && s.floor1.px[4 * 256 + 4] == 2);
    CHECK(coreStageSave(&s, dirB, err, sizeof err) == 0);
    coreStageFree(&s);
    CHECK(coreStageLoad(&s, dirB, err, sizeof err) == 0);
    CHECK(coreStageSave(&s, dirC, err, sizeof err) == 0);
    CHECK(sameFile(dirB, dirC, "stage.json") && sameFile(dirB, dirC, "floor1.png"));
    text = readAll(dirB, "stage.json", &len);
    CHECK(text != NULL && strstr(text, "\"objects\": [") != NULL && strstr(text, "\"frame\": 6") != NULL);
    free(text);
    /* an object with the id of a spawn is a duplicate; the second floor has its own size and value rules */
    free(s.objects.v[1].id);
    s.objects.v[1].id = strdup("main");
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&s, &p) > 0 && hasProblem(&p, "/objects/1/id"));
    coreProblemsFree(&p);
    free(s.objects.v[1].id);
    s.objects.v[1].id = strdup("sign");
    s.floor1.px[0] = 9;
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&s, &p) > 0 && hasProblem(&p, "/floor1.png"));
    coreProblemsFree(&p);
    pngImageFree(&s.floor1);
    CHECK(coreStageSave(&s, dirC, err, sizeof err) == 0); /* an absent second floor removes its file */
    CHECK(access("/", 0) == 0);
    {
        char path[1000];

        snprintf(path, sizeof path, "%s/floor1.png", dirC);
        CHECK(access(path, 0) != 0);
    }
    coreStageFree(&s);
    removeStage(dirA);
    removeStage(dirB);
    removeStage(dirC);
}


static int noSprite5(int character) { return character != 5; }

/* Copy as new stage: references, copied layers, converted lists, hidden spots and a note for every member that did not convert */
static void testCopyOfOriginal(const CoreStage *orig) {
    CoreStage c;
    CoreProblems p;
    char err[300], dir[800], dir2[800];
    const ExtJson *j, *notes;
    char *text;
    size_t len;
    int i, droppedEvent = 0, previews = 0, droppedActor = 0;

    CHECK(coreStageCopyOriginal(orig, "park", noSprite5, &c, err, sizeof err) == 0);
    CHECK(coreStageBackgroundStage(&c) == 330 && coreStageObjectSheet(&c) == 330 && c.background.px == NULL && c.background.rgbPx == NULL);
    j = extJsonGet(&c.other, "fallback");
    CHECK(j != NULL && extJsonGet(j, "stage")->num == 330 && extJsonGet(j, "x")->num == 100 && extJsonGet(j, "y")->num == 120 && extJsonGet(j, "dir")->num == 3);
    CHECK(c.hasTextFile && c.textFile == 211 && c.hasSoundBank && extJsonGet(&c.other, "music") != NULL && extJsonGet(&c.other, "spriteColor") != NULL);
    CHECK(c.floor.px != NULL && c.floor.px != orig->floor.px && c.floor1.px != NULL && c.areas.px != NULL && c.triggers.px != NULL && c.floor.w == 256);
    CHECK(c.spawns.n == 1 && !strcmp(c.spawns.v[0].id, "start"));
    /* objects: the hidden spot is a hiddenSpots entry, the other keeps its frame; the export's "kind" is gone */
    CHECK(c.objects.n == 1 && !strcmp(c.objects.v[0].id, "obj-0") && extJsonGet(&c.objects.v[0].rest, "frame") != NULL);
    j = extJsonGet(&c.other, "hiddenSpots");
    CHECK(j != NULL && extJsonGet(j, "add")->n == 1 && extJsonGet(extJsonGet(j, "add")->v, "x")->num == 20 && extJsonGet(extJsonGet(j, "add")->v, "y")->num == 30);
    /* actors: only what the loader of new stages parses; the preview line is the game's text and does not travel */
    CHECK(c.actors.n == 1 && extJsonGet(&c.actors.v[0].rest, "character") != NULL && extJsonGet(&c.actors.v[0].rest, "image") == NULL && extJsonGet(&c.actors.v[0].rest, "name") == NULL &&
          extJsonGet(&c.actors.v[0].rest, "index") == NULL);
    j = extJsonGet(&c.actors.v[0].rest, "talks");
    CHECK(j != NULL && j->n == 1 && extJsonGet(&j->v[0], "entry") != NULL && extJsonGet(&j->v[0], "preview") == NULL);
    /* events: the one with a script stays under its new name; the one without is dropped; the exit that starts it names it */
    CHECK(c.events.n == 2 && !strcmp(c.events.v[0].id, "event-205") && extJsonGet(&c.events.v[0].rest, "id") == NULL && extJsonGet(&c.events.v[0].rest, "start") == NULL);
    CHECK(c.slots.n == 3 && extJsonGet(&c.slots.v[2].rest, "arg") == NULL && !strcmp(extJsonGet(&c.slots.v[2].rest, "event")->str, "park:event-205") && c.slots.v[2].hasArea);
    CHECK(c.battles.n == 2 && extJsonGet(&c.battles.v[0].rest, "slots") != NULL);
    /* an area with no real battle keeps its number as a placeholder that never fires */
    j = extJsonGet(&c.battles.v[1].rest, "slots");
    CHECK(j != NULL && j->n == 1 && extJsonGet(&j->v[0], "encounter")->num == 1 && extJsonGet(&c.battles.v[1].rest, "rate")->num == 0);
    notes = extJsonGet(&c.other, "notes");
    CHECK(notes != NULL && notes->t == 4 && notes->n >= 3);
    for (i = 0; notes != NULL && i < notes->n; i++) {
        if (strstr(notes->v[i].str, "without a script") != NULL) droppedEvent = 1;
        if (strstr(notes->v[i].str, "preview") != NULL) previews = 1;
        if (strstr(notes->v[i].str, "actor actor-1 left out") != NULL) droppedActor = 1;
    }
    CHECK(droppedEvent && previews && droppedActor);
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&c, &p) == 0);
    coreProblemsFree(&p);
    /* it saves as stage-v2 without a background.png and loads back the same (save -> load -> save is byte-identical) */
    makeDir("copy1", dir, sizeof dir);
    makeDir("copy2", dir2, sizeof dir2);
    CHECK(coreStageSave(&c, dir, err, sizeof err) == 0);
    {
        char path[900];

        snprintf(path, sizeof path, "%s/background.png", dir);
        CHECK(access(path, 0) != 0);
    }
    coreStageFree(&c);
    CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0 && coreStageBackgroundStage(&c) == 330 && c.objects.n == 1);
    CHECK(coreStageSave(&c, dir2, err, sizeof err) == 0 && sameFile(dir, dir2, "stage.json"));
    text = readAll(dir, "stage.json", &len);
    CHECK(text != NULL && strstr(text, "\"background\": {") != NULL && strstr(text, "\"objectSheet\": 330") != NULL && strstr(text, "retail") == NULL);
    free(text);
    /* the rules of the references: objects need a sheet, a sheet an object member, a background one source, no per-object sheet */
    {
        ExtJson *rest = &c.objects.v[0].rest;

        rest->keys = (char **)realloc(rest->keys, sizeof(char *) * (size_t)(rest->n + 1));
        rest->v = (ExtJson *)realloc(rest->v, sizeof(ExtJson) * (size_t)(rest->n + 1));
        rest->keys[rest->n] = strdup("sheet");
        memset(&rest->v[rest->n], 0, sizeof(ExtJson));
        rest->v[rest->n].num = 5;
        rest->n++;
        memset(&p, 0, sizeof p);
        CHECK(coreStageValidate(&c, &p) == 0 && !hasProblem(&p, "/objects/0/sheet")); /* ADR-021: an object may name its own sheet */
        coreProblemsFree(&p);
        {
            int sheets[4];

            CHECK(coreObjectSheet(&c, &c.objects.v[0]) == 5 && coreStageSheets(&c, sheets, 4) == 1 && sheets[0] == 5);
        }
        rest->v[rest->n - 1].num = 0; /* not a stage number */
        memset(&p, 0, sizeof p);
        CHECK(coreStageValidate(&c, &p) > 0 && hasProblem(&p, "/objects/0/sheet"));
        coreProblemsFree(&p);
        rest->v[rest->n - 1].num = 330;
        CHECK(coreObjectSheet(&c, &c.objects.v[0]) == 330);
    }
    coreStageFree(&c);
    removeStage(dir);
    removeStage(dir2);
}

/* ADR-021: "backgroundParts" and the per-object "sheet" read, validate and round-trip (the shim composes them; this is the model) */
static void testParts(void) {
    static const char *const kJson =
        "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"background\": {\"stage\": 330}, \"objectSheet\": 330,\n"
        " \"backgroundParts\": [{\"stage\": 200, \"from\": [10, 20, 30, 40], \"to\": [50, 60]}, {\"stage\": 330, \"from\": [0, 0, 8, 8], \"to\": [100, 100], \"mask\": \"bridge-mask.png\"},\n"
        "  {\"stage\": 200, \"from\": [0, 0, 16, 16], \"to\": [32, 32], \"repeat\": [3, 2]}],\n"
        " \"objects\": [{\"id\": \"a\", \"x\": 1, \"y\": 1, \"frame\": 1}, {\"id\": \"b\", \"x\": 2, \"y\": 2, \"frame\": 3, \"sheet\": 200}, {\"id\": \"c\", \"x\": 3, \"y\": 3, \"frame\": 3, \"sheet\": 200}]}\n";
    static const struct { const char *json; const char *path; } bad[] = {
        {"[{\"stage\": 0, \"from\": [0, 0, 8, 8], \"to\": [0, 0]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 0, 8], \"to\": [0, 0]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8], \"to\": [0, 0]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [250, 0]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 250]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"mask\": \"../x.png\"}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"colour\": 1}]", "/backgroundParts/0/colour"},
        {"{\"stage\": 200}", "/backgroundParts"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [0, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [2]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": 2}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [1.5, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 16, 16], \"to\": [0, 0], \"repeat\": [17, 1]}]", "/backgroundParts/0"}, /* 272 px wide on a 256 px map */
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [-1, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [4097, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [1e30, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [\"2\", 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [null, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [1, 1, 1]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": {\"x\": 1}}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0], \"repeat\": [4096, 4096]}]", "/backgroundParts/0"},
        {"[{\"stage\": 200, \"from\": [0, 0, 65535, 65535], \"to\": [0, 0], \"repeat\": [4096, 4096]}]", "/backgroundParts/0"}, /* product near the int limit */
    };
    char dir[800], err[300], path[900];
    CoreStage c;
    CoreProblems p;
    CoreBackgroundPart parts[4];
    int sheets[4];
    char *text;
    size_t len;
    size_t i;

    makeDir("parts", dir, sizeof dir);
    writePlane(dir, "floor.png", 256, 256, 1, 0, 0, -1);
    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, kJson, strlen(kJson));
    coreStageInit(&c);
    CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0);
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&c, &p) == 0);
    coreProblemsFree(&p);
    CHECK(partsOf(&c, parts, 4) == 3);
    CHECK(parts[0].rx == 1 && parts[0].ry == 1 && coreBackgroundPartWidth(&parts[0]) == 30 && coreBackgroundPartHeight(&parts[0]) == 40);
    CHECK(parts[2].fw == 16 && parts[2].rx == 3 && parts[2].ry == 2 && coreBackgroundPartWidth(&parts[2]) == 48 && coreBackgroundPartHeight(&parts[2]) == 32 && parts[2].tx == 32);
    CHECK(parts[0].stage == 200 && parts[0].fx == 10 && parts[0].fy == 20 && parts[0].fw == 30 && parts[0].fh == 40 && parts[0].tx == 50 && parts[0].ty == 60 && parts[0].mask[0] == '\0');
    CHECK(parts[1].stage == 330 && parts[1].tx == 100 && !strcmp(parts[1].mask, "bridge-mask.png"));
    CHECK(coreStageSheets(&c, sheets, 4) == 2 && sheets[0] == 330 && sheets[1] == 200); /* in order of first use; the default first */
    CHECK(coreObjectSheet(&c, &c.objects.v[0]) == 330 && coreObjectSheet(&c, &c.objects.v[1]) == 200);
    /* the round trip: a save writes the same bytes again, and the numbers stay */
    {
        char dir2[800];

        makeDir("parts2", dir2, sizeof dir2);
        char dir3[800];
        CoreStage again;

        makeDir("parts3", dir3, sizeof dir3);
        CHECK(coreStageSave(&c, dir2, err, sizeof err) == 0);
        text = readAll(dir2, "stage.json", &len);
        CHECK(text != NULL && strstr(text, "\"backgroundParts\"") != NULL && strstr(text, "\"sheet\": 200") != NULL && strstr(text, "\"mask\": \"bridge-mask.png\"") != NULL && strstr(text, "\"repeat\": [3, 2]") != NULL);
        free(text);
        coreStageInit(&again);
        CHECK(coreStageLoad(&again, dir2, err, sizeof err) == 0 && coreStageSave(&again, dir3, err, sizeof err) == 0 && sameFile(dir2, dir3, "stage.json"));
        CHECK(partsOf(&again, parts, 4) == 3 && parts[1].fw == 8 && parts[2].rx == 3 && parts[2].ry == 2 && coreStageSheets(&again, sheets, 4) == 2);
        coreStageFree(&again);
        removeStage(dir2);
        removeStage(dir3);
    }
    for (i = 0; i < sizeof bad / sizeof *bad; i++) {
        CoreStage b;
        char json[1200];

        snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"background\": {\"stage\": 330}, \"backgroundParts\": %s}\n", bad[i].json);
        snprintf(path, sizeof path, "%s/stage.json", dir);
        writeBytes(path, json, strlen(json));
        coreStageInit(&b);
        CHECK(coreStageLoad(&b, dir, err, sizeof err) == 0);
        memset(&p, 0, sizeof p);
        CHECK(coreStageValidate(&b, &p) > 0 && hasProblem(&p, bad[i].path));
        coreProblemsFree(&p);
        coreStageFree(&b);
    }
    coreStageFree(&c);
    removeStage(dir);
}

/* W13: "pieces" records round-trip through the model and the validator warns about a record whose generated things are gone */
static void testPieceRecords(void) {
    char dir[800], err[300], path[1000], json[2000];
    CoreProblems p;
    CoreStage c;
    unsigned i;
    static const struct { const char *rec; const char *what; } bad[] = {
        {"{\"id\": \"a-1\", \"piece\": \"a\", \"at\": [0, 0], \"bounds\": [0, 0, 8, 8], \"slots\": [\"gone-1\"]}", "its slot \"gone-1\" is not in the stage any more"},
        {"{\"id\": \"a-1\", \"piece\": \"a\", \"at\": [0, 0], \"bounds\": [0, 0, 8, 8], \"objects\": [\"gone-2\"]}", "its object \"gone-2\" is not in the stage any more"},
        {"{\"id\": \"a-1\", \"piece\": \"a\", \"at\": [0, 0], \"bounds\": [0, 0, 8, 8], \"part\": {\"stage\": 330, \"from\": [0, 0, 8, 8], \"to\": [0, 0]}}", "is not in \"backgroundParts\" any more"},
        {"{\"id\": \"a-1\", \"piece\": \"a\", \"at\": [0, 0], \"bounds\": [0, 0, 8, 8], \"floor\": {\"rect\": [0, 0, 2, 2], \"stamp\": \"1*3\", \"before\": \"1*4\"}}", "one value per cell"},
        {"{\"id\": \"a-1\", \"piece\": \"a\", \"at\": [0]}", "needs \"at\""},
    };

    makeDir("pieces", dir, sizeof dir);
    writePlane(dir, "floor.png", 64, 64, 1, 0, 0, -1);
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"pieces\": [{\"id\": \"a-1\", \"piece\": \"a\", \"at\": [0, 0], \"bounds\": [0, 0, 8, 8], \"floor\": {\"rect\": [0, 0, 2, 2], \"stamp\": \"-*1 1*3\", \"before\": \"1*4\"}}]}\n");
    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, json, strlen(json));
    coreStageInit(&c);
    CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0);
    memset(&p, 0, sizeof p);
    coreStageValidate(&c, &p);
    for (i = 0; i < (unsigned)p.n; i++) CHECK(strncmp(p.v[i].path, "/pieces", 7) != 0); /* a well formed record raises nothing */
    coreProblemsFree(&p);
    coreStageFree(&c);
    for (i = 0; i < sizeof bad / sizeof *bad; i++) {
        int found = 0, k;

        snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"pieces\": [%s]}\n", bad[i].rec);
        writeBytes(path, json, strlen(json));
        coreStageInit(&c);
        CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0);
        memset(&p, 0, sizeof p);
        coreStageValidate(&c, &p);
        for (k = 0; k < p.n; k++) found |= strncmp(p.v[k].path, "/pieces/0", 9) == 0 && p.v[k].warning == 1 && strstr(p.v[k].message, bad[i].what) != NULL;
        CHECK(found);
        coreProblemsFree(&p);
        coreStageFree(&c);
    }
    removeStage(dir);
}

/* coreStageFromOriginal reads a stage-v1 version 5 folder: a synthetic one with every kind the export writes */
static void testFromOriginal(void) {
    static const char *const kOriginal =
        "{\"format\":\"stage-v1\",\"about\":\"x\",\"stage\":330,\"name\":\"WSTAG330\",\"textFile\":211,\"soundBank\":9,\"music\":1610612739,\"spriteColor\":[10,20,30,1],"
        "\"start\":{\"x\":25600,\"y\":30720,\"dir\":3},"
        "\"objects\":[{\"id\":\"obj-0\",\"x\":787,\"y\":422,\"frame\":6,\"anim\":0},{\"id\":\"obj-1\",\"x\":20,\"y\":30,\"anim\":255,\"kind\":\"hidden-spot\"}],"
        "\"actors\":[{\"index\":0,\"character\":27,\"name\":\"Fusilier\",\"image\":2,\"x\":90,\"y\":80,\"dir\":7,\"talks\":[{\"entry\":4,\"preview\":\"hello\"}]},{\"character\":5,\"x\":10,\"y\":11,\"dir\":1}],"
        "\"slots\":[{\"type\":\"exit\",\"arg\":514,\"x\":256,\"y\":480,\"dir\":5},{\"type\":\"exit\",\"arg\":542,\"x\":124,\"y\":126,\"dir\":7,\"key\":\"to-gym\"},"
        "{\"type\":\"event\",\"arg\":205,\"x\":0,\"y\":0,\"dir\":0,\"area\":{\"x\":10,\"y\":10,\"w\":20,\"h\":20}}],"
        "\"events\":[{\"id\":205,\"start\":true,\"script\":[[\"end\"]]},{\"script\":[[\"end\"]]},{\"id\":7,\"text\":{\"file\":1,\"entry\":2}}],"
        "\"battles\":{\"place\":0,\"serial\":1,\"areas\":[{\"area\":1,\"rate\":3,\"slots\":[{\"encounter\":34,\"stage\":1,\"music\":1610874880}]},{\"area\":2,\"rate\":1,\"slots\":[]}]}}";
    char dir[800], err[300], path[1000];
    CoreStage s;
    CoreProblems p;
    uint8_t *rgb = (uint8_t *)calloc(256 * 256 * 3, 1), *png = NULL;
    size_t len = 0;
    const ExtJson *orig;

    makeDir("orig", dir, sizeof dir);
    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, kOriginal, strlen(kOriginal));
    writePlane(dir, "floor.png", 256, 256, 1, 0, 0, -1);
    writePlane(dir, "floor1.png", 256, 256, 0, 10, 10, 1);
    writePlane(dir, "areas.png", 256, 256, 0, 5, 5, 1);
    writePlane(dir, "triggers.png", 256, 256, 0, 20, 20, 32);
    /* the export writes the background in true colour when its colours do not fit 256 */
    rgb[0] = 200; rgb[1] = 100; rgb[2] = 50;
    CHECK(pngWriteRgb(rgb, 256, 256, &png, &len) == 0);
    snprintf(path, sizeof path, "%s/background.png", dir);
    writeBytes(path, png, len);
    free(png);
    free(rgb);

    CHECK(coreStageFromOriginal(dir, &s, err, sizeof err) == 0);
    CHECK(s.floor.w == 256 && s.floor1.px != NULL && s.floor1.px[10 * 256 + 10] == 1 && s.areas.px != NULL && s.triggers.px != NULL);
    CHECK(s.background.px == NULL && s.background.rgbPx != NULL && s.background.w == 256 && s.background.rgbPx[0] == 200 && s.background.rgbPx[2] == 50);
    CHECK(s.spawns.n == 1 && !strcmp(s.spawns.v[0].id, "start") && s.spawns.v[0].x == 100 && s.spawns.v[0].y == 120 && s.spawns.v[0].dir == 3);
    CHECK(s.hasTextFile && s.textFile == 211 && s.hasSoundBank && s.soundBank == 9);
    CHECK(s.objects.n == 2 && !strcmp(s.objects.v[0].id, "obj-0") && s.objects.v[0].x == 787 && s.objects.v[0].y == 422 && extJsonGet(&s.objects.v[0].rest, "frame") != NULL);
    CHECK(!strcmp(s.objects.v[1].id, "obj-1") && extJsonGet(&s.objects.v[1].rest, "kind") != NULL);
    CHECK(s.actors.n == 2 && !strcmp(s.actors.v[0].id, "actor-0") && s.actors.v[0].x == 90 && s.actors.v[0].dir == 7 && !strcmp(s.actors.v[1].id, "actor-1"));
    CHECK(s.slots.n == 3 && !strcmp(s.slots.v[0].id, "slot-0") && s.slots.v[0].x == 256 && !strcmp(s.slots.v[1].id, "to-gym")); /* a "key" is a stable id */
    CHECK(s.events.n == 3 && !strcmp(s.events.v[0].id, "event-205") && !strcmp(s.events.v[1].id, "event-1") && extJsonGet(&s.events.v[0].rest, "script") != NULL);
    CHECK(s.battles.n == 2 && !strcmp(s.battles.v[0].id, "battle-1") && !strcmp(s.battles.v[1].id, "battle-2") && extJsonGet(&s.battles.v[0].rest, "area")->num == 1 &&
          extJsonGet(&s.battles.v[0].rest, "slots") != NULL);
    orig = extJsonGet(&s.other, "original");
    CHECK(orig != NULL && extJsonGet(orig, "stage")->num == 330 && !strcmp(extJsonGet(orig, "name")->str, "WSTAG330"));
    memset(&p, 0, sizeof p);
    coreStageValidate(&s, &p); /* the ids of one kind never collide with another's */
    CHECK(!hasProblem(&p, "/actors/0/id") && !hasProblem(&p, "/slots/1/id") && !hasProblem(&p, "/objects/0/id"));
    coreProblemsFree(&p);
    CHECK(coreStageOriginalNumber(&s) == 330 && extJsonGet(&s.other, "music") != NULL && extJsonGet(extJsonGet(&s.other, "music"), "track")->num == 3 &&
          extJsonGet(extJsonGet(&s.other, "music"), "bank")->num == 0 && extJsonGet(&s.other, "spriteColor") != NULL);
    testCopyOfOriginal(&s);
    coreStageFree(&s);

    /* a folder without a floor, and one that is not there */
    snprintf(path, sizeof path, "%s/floor.png", dir);
    remove(path);
    CHECK(coreStageFromOriginal(dir, &s, err, sizeof err) != 0 && err[0] != '\0');
    makeDir("nope", path, sizeof path);
    CHECK(coreStageFromOriginal(path, &s, err, sizeof err) != 0);
    rmdir(path);
    removeStage(dir);
}

/* one item of a patch's "add" list: the key becomes the id, x/y/dir typed, the rest kept */
static void testPatchItem(void) {
    static const char text[] = "{\"key\": \"fisher\", \"character\": 43, \"x\": 900, \"y\": 960, \"dir\": 2, \"talks\": [{\"text\": \"m:t\"}]}";
    ExtJson j;
    CoreItem it;

    CHECK(extJsonParse((const uint8_t *)text, sizeof text - 1, &j) == 0);
    CHECK(coreItemFromPatch(&j, &it) == 0);
    CHECK(it.id != NULL && !strcmp(it.id, "fisher") && it.hasX && it.x == 900 && it.hasY && it.y == 960 && it.hasDir && it.dir == 2);
    CHECK(extJsonGet(&it.rest, "key") == NULL && extJsonGet(&it.rest, "character") != NULL && extJsonGet(&it.rest, "talks") != NULL);
    CHECK(extJsonGet(&j, "key") != NULL); /* the source is not changed */
    coreItemFree(&it);
    extJsonFree(&j);
}

/* "hiddenSpots": the points are typed, the prize and any other member stay as written, the section keeps its place, and save -> load -> save is byte-identical */
static void testHiddenSpots(void) {
    static const char text[] =
        "{\n  \"format\": \"stage-v2\",\n  \"music\": {\"bank\": 9},\n"
        "  \"hiddenSpots\": {\n    \"prize\": {\"common\": [{\"encounter\": 5, \"stage\": 1, \"music\": 1610874880, \"weight\": 3}]},\n"
        "    \"add\": [{\"x\": 520, \"y\": 150}, {\"x\": 610, \"y\": 190}],\n    \"note\": 1\n  },\n"
        "  \"about\": \"x\",\n  \"spawns\": [{\"id\": \"start\", \"x\": 4, \"y\": 4, \"dir\": 0}]\n}\n";
    char a[600], b[600], err[300];
    CoreStage st, st2;
    CoreProblems pr = {0};
    size_t len, len2;
    char *t1, *t2, *t3;
    int i;

    makeDir("spots-a", a, sizeof a);
    makeDir("spots-b", b, sizeof b);
    writePlane(a, "floor.png", 128, 128, 1, 0, 0, -1);
    {
        char path[700];
        snprintf(path, sizeof path, "%s/stage.json", a);
        writeBytes(path, text, sizeof text - 1);
    }
    CHECK(coreStageLoad(&st, a, err, sizeof err) == 0);
    CHECK(st.hasSpots && st.hiddenSpots.n == 2 && st.hiddenSpots.v[1].x == 610 && st.hiddenSpots.v[1].y == 190 && st.hiddenSpots.v[0].id == NULL);
    CHECK(extJsonGet(&st.other, "hiddenSpots") == NULL && st.other.n == 2);
    CHECK(extJsonGet(&st.spotsRest, "prize") != NULL && extJsonGet(&st.spotsRest, "note") != NULL && st.spotsRest.n == 2);
    CHECK(coreStageValidate(&st, &pr) == 0);
    coreProblemsFree(&pr);
    CHECK(coreStageSave(&st, b, err, sizeof err) == 0);
    t1 = readAll(b, "stage.json", &len);
    CHECK(t1 != NULL && strstr(t1, "\"hiddenSpots\"") != NULL && strstr(t1, "\"music\"") < strstr(t1, "\"hiddenSpots\"") && strstr(t1, "\"hiddenSpots\"") < strstr(t1, "\"about\""));
    CHECK(strstr(t1, "\"prize\"") < strstr(t1, "\"add\"") && strstr(t1, "\"add\"") < strstr(t1, "\"note\""));
    CHECK(coreStageLoad(&st2, b, err, sizeof err) == 0);
    CHECK(coreStageSave(&st2, b, err, sizeof err) == 0);
    t2 = readAll(b, "stage.json", &len2);
    CHECK(t2 != NULL && len == len2 && !memcmp(t1, t2, len));
    /* an edit: move a spot, add one, take one out */
    st2.hiddenSpots.v[0].x = 111;
    st2.hiddenSpots.v = (CoreItem *)realloc(st2.hiddenSpots.v, sizeof(CoreItem) * 3);
    memset(&st2.hiddenSpots.v[2], 0, sizeof(CoreItem));
    st2.hiddenSpots.v[2].rest.t = 2;
    st2.hiddenSpots.v[2].hasX = st2.hiddenSpots.v[2].hasY = 1;
    st2.hiddenSpots.v[2].x = 5;
    st2.hiddenSpots.v[2].y = 6;
    st2.hiddenSpots.n = 3;
    CHECK(coreStageSave(&st2, b, err, sizeof err) == 0);
    t3 = readAll(b, "stage.json", &len);
    CHECK(t3 != NULL && strstr(t3, "111") != NULL && strstr(t3, "\"note\"") != NULL);
    coreStageFree(&st2);
    CHECK(coreStageLoad(&st2, b, err, sizeof err) == 0 && st2.hiddenSpots.n == 3 && st2.hiddenSpots.v[2].y == 6 && st2.hiddenSpots.v[0].x == 111);
    coreStageFree(&st2);
    /* a stage without the section gets one at the end of its other members; a section that is not understood stays in other */
    coreStageFree(&st);
    for (i = 0; i < 2; i++) {
        static const char *const bad[2] = {"{\"format\": \"stage-v2\", \"hiddenSpots\": 4, \"spawns\": [{\"id\": \"s\", \"x\": 1, \"y\": 1}]}\n",
                                           "{\"format\": \"stage-v2\", \"hiddenSpots\": {\"add\": [1]}, \"spawns\": [{\"id\": \"s\", \"x\": 1, \"y\": 1}]}\n"};
        char path[700];

        snprintf(path, sizeof path, "%s/stage.json", a);
        writeBytes(path, bad[i], strlen(bad[i]));
        CHECK(coreStageLoad(&st, a, err, sizeof err) == 0);
        CHECK(!st.hasSpots && st.hiddenSpots.n == 0 && extJsonGet(&st.other, "hiddenSpots") != NULL);
        coreStageFree(&st);
    }
    {
        char path[700];
        const char *plain = "{\"format\": \"stage-v2\", \"music\": {\"bank\": 1}, \"spawns\": [{\"id\": \"s\", \"x\": 1, \"y\": 1}]}\n";

        snprintf(path, sizeof path, "%s/stage.json", a);
        writeBytes(path, plain, strlen(plain));
        CHECK(coreStageLoad(&st, a, err, sizeof err) == 0 && !st.hasSpots);
        coreStageSpotsEnsure(&st);
        CHECK(coreStageSave(&st, b, err, sizeof err) == 0);
        free(t3);
        t3 = readAll(b, "stage.json", &len);
        CHECK(t3 != NULL && strstr(t3, "\"music\"") < strstr(t3, "\"hiddenSpots\"") && strstr(t3, "\"add\": []") != NULL);
        coreStageFree(&st);
    }
    free(t1);
    free(t2);
    free(t3);
    removeStage(a);
    removeStage(b);
}

/* New stage > Blank: a valid stage-v2 of the asked size, open inside a closed border, a start in the middle, the ground by reference */
static void testBlank(void) {
    CoreStage c;
    CoreProblems p;
    CoreBlankGround grass = {330, 402, 768, 32, 32};
    char err[300], dir[800], dir2[800], path[900];
    const ExtJson *parts, *rep;

    CHECK(coreStageNewBlank(8, 5, &grass, &c, err, sizeof err) == 0);
    CHECK(c.floor.w == 1024 && c.floor.h == 640 && c.background.w == 1024 && c.background.h == 640 && c.background.px != NULL);
    CHECK(c.floor.px[0] == 0 && c.floor.px[15 * 1024 + 15] == 0 && c.floor.px[16 * 1024 + 16] == 1 && c.floor.px[639 * 1024 + 1023] == 0 && c.floor.px[320 * 1024 + 512] == 1);
    CHECK(c.spawns.n == 1 && !strcmp(c.spawns.v[0].id, "start") && c.spawns.v[0].x == 512 && c.spawns.v[0].y == 320);
    /* the areas and triggers planes are there and empty, so the area brush and the exits have a plane to paint on */
    CHECK(c.areas.px != NULL && c.areas.w == 1024 && c.areas.h == 640 && c.areas.px[320 * 1024 + 512] == 0);
    CHECK(c.triggers.px != NULL && c.triggers.w == 1024 && c.triggers.h == 640 && c.triggers.px[320 * 1024 + 512] == 0);
    parts = extJsonGet(&c.other, "backgroundParts");
    CHECK(parts != NULL && parts->t == 4 && parts->n == 1 && extJsonGet(&parts->v[0], "stage")->num == 330);
    rep = parts != NULL && parts->n == 1 ? extJsonGet(&parts->v[0], "repeat") : NULL;
    CHECK(rep != NULL && rep->n == 2 && rep->v[0].num == 32 && rep->v[1].num == 20);
    CHECK(coreStageBackgroundStage(&c) == 0 && c.hasSoundBank && c.hasTextFile && extJsonGet(&c.other, "music") != NULL);
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&c, &p) == 0);
    coreProblemsFree(&p);
    /* it saves with its own background.png and loads back the same */
    makeDir("blank1", dir, sizeof dir);
    makeDir("blank2", dir2, sizeof dir2);
    CHECK(coreStageSave(&c, dir, err, sizeof err) == 0);
    snprintf(path, sizeof path, "%s/background.png", dir);
    CHECK(access(path, 0) == 0);
    coreStageFree(&c);
    CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0 && c.floor.w == 1024 && c.spawns.n == 1);
    CHECK(coreStageSave(&c, dir2, err, sizeof err) == 0 && sameFile(dir, dir2, "stage.json") && sameFile(dir, dir2, "floor.png"));
    coreStageFree(&c);
    /* no ground: no parts, the map stays black */
    CHECK(coreStageNewBlank(2, 2, NULL, &c, err, sizeof err) == 0 && extJsonGet(&c.other, "backgroundParts") == NULL && c.floor.w == 256);
    coreStageFree(&c);
    /* sizes the engine cannot hold are refused with a reason */
    err[0] = '\0';
    CHECK(coreStageNewBlank(16, 16, &grass, &c, err, sizeof err) != 0 && strstr(err, "255") != NULL);
    CHECK(coreStageNewBlank(0, 4, &grass, &c, err, sizeof err) != 0);
}

/* W16c: "materials": a mod's own tiling PNG (mods/<mod>/materials/<name>.png + .json {"floor"}) painted by a part {"material": "<mod>:<name>", "to", "repeat"} */
static void writeMaterial(const char *matDir, const char *name, int w, int h, const char *json) {
    uint8_t rgb[3 * 4] = {0, 0, 0, 200, 150, 90, 120, 80, 40, 255, 255, 255}, *px = (uint8_t *)malloc((size_t)w * (size_t)h), *png = NULL;
    size_t len = 0;
    char path[1000];
    int i;

    for (i = 0; i < w * h; i++) px[i] = (uint8_t)(1 + (i % 3));
    CHECK(pngWriteIndexed(px, w, h, 8, rgb, 4, NULL, 0, &png, &len) == 0);
    snprintf(path, sizeof path, "%s/%s.png", matDir, name);
    writeBytes(path, png, len);
    free(png);
    free(px);
    if (json != NULL) {
        snprintf(path, sizeof path, "%s/%s.json", matDir, name);
        writeBytes(path, json, strlen(json));
    }
}

static int hasWarning(const CoreProblems *p, const char *path) {
    int i;

    for (i = 0; i < p->n; i++) if (!strcmp(p->v[i].path, path) && p->v[i].warning) return 1;
    return 0;
}

static void testMaterials(void) {
    char mod[800], stages[800], dir[800], mats[800], err[300], path[900], json[1200];
    CoreStage c;
    CoreProblems p;
    CoreBackgroundPart parts[8];
    const CoreMaterial *m;
    char *text;
    size_t len;
    int i;
    static const struct { const char *part; const char *path; } bad[] = {
        {"{\"material\": \"m:odd\", \"to\": [0, 0]}", "/backgroundParts/0"},                                   /* 24 px: not a divisor of 128 */
        {"{\"material\": \"m:wide\", \"to\": [0, 0]}", "/backgroundParts/0"},                                  /* 32 x 16: not square */
        {"{\"material\": \"wood\", \"to\": [0, 0]}", "/backgroundParts/0"},                                    /* no mod */
        {"{\"material\": \"../x:wood\", \"to\": [0, 0]}", "/backgroundParts/0"},                               /* a path, not a name */
        {"{\"material\": \"m:wood\", \"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 0]}", "/backgroundParts/0"}, /* two sources */
        {"{\"material\": \"m:wood\", \"to\": [200, 0], \"repeat\": [3, 1]}", "/backgroundParts/0"},            /* leaves the 256 px map */
        {"{\"material\": \"m:wood\", \"from\": [0, 0, 40, 8], \"to\": [0, 0]}", "/backgroundParts/0"},          /* the rectangle leaves the 32 px tile */
        {"{\"material\": \"m:wood\", \"to\": [0, 0], \"colour\": 1}", "/backgroundParts/0/colour"},
    };

    snprintf(mod, sizeof mod, "%s/mods", sRoot);
    mkdir(mod, 0755);
    snprintf(mod, sizeof mod, "%s/mods/m", sRoot);
    mkdir(mod, 0755);
    snprintf(stages, sizeof stages, "%s/stages", mod);
    mkdir(stages, 0755);
    snprintf(dir, sizeof dir, "%s/stages/s", mod);
    mkdir(dir, 0755);
    snprintf(mats, sizeof mats, "%s/materials", mod);
    mkdir(mats, 0755);
    writeMaterial(mats, "wood", 32, 32, "{\"floor\": 16, \"about\": \"planks\"}");
    writeMaterial(mats, "odd", 24, 24, "{\"floor\": 1}");
    writeMaterial(mats, "wide", 32, 16, "{\"floor\": 1}");
    writeMaterial(mats, "nofloor", 16, 16, NULL);
    writePlane(dir, "floor.png", 256, 256, 1, 0, 0, -1);
    snprintf(json, sizeof json,
             "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"backgroundParts\": [{\"material\": \"m:wood\", \"to\": [32, 32], \"repeat\": [3, 2]},"
             " {\"material\": \"m:wood\", \"from\": [8, 8, 16, 8], \"to\": [0, 0], \"mask\": \"x.png\"}, {\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [0, 64]}, {\"material\": \"m:gone\", \"to\": [0, 96]},"
             " {\"material\": \"m:nofloor\", \"to\": [0, 128]}]}\n");
    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, json, strlen(json));
    coreStageInit(&c);
    CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0);
    CHECK(partsOf(&c, parts, 8) == 5);
    CHECK(!strcmp(parts[0].material, "m:wood") && parts[0].stage == 0 && parts[0].fw == 32 && parts[0].fh == 32 && parts[0].fx == 0 && parts[0].rx == 3 && parts[0].ry == 2);
    CHECK(coreBackgroundPartWidth(&parts[0]) == 96 && coreBackgroundPartHeight(&parts[0]) == 64 && parts[0].tx == 32 && parts[0].ty == 32);
    CHECK(!strcmp(parts[1].material, "m:wood") && parts[1].fx == 8 && parts[1].fy == 8 && parts[1].fw == 16 && parts[1].fh == 8 && !strcmp(parts[1].mask, "x.png"));
    CHECK(parts[2].material[0] == '\0' && parts[2].stage == 200 && parts[2].fw == 8);
    m = coreStageMaterial(&c, "m:wood");
    CHECK(m != NULL && m->size == 32 && m->floor == 16);
    CHECK(coreStageMaterial(&c, "m:gone") != NULL && coreStageMaterial(&c, "m:gone")->size == 0); /* looked for and not there */
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&c, &p) == 0); /* a missing material is a warning: the game skips the part and plays */
    CHECK(hasWarning(&p, "/backgroundParts/3"));  /* m:gone is not in the mod's materials folder */
    CHECK(hasWarning(&p, "/backgroundParts/4"));  /* m:nofloor has no floor value */
    coreProblemsFree(&p);
    {
        char dir2[800];
        CoreStage again;

        snprintf(dir2, sizeof dir2, "%s/stages/s2", mod);
        mkdir(dir2, 0755);
        CHECK(coreStageSave(&c, dir2, err, sizeof err) == 0);
        text = readAll(dir2, "stage.json", &len);
        CHECK(text != NULL && strstr(text, "\"material\": \"m:wood\"") != NULL && strstr(text, "\"repeat\": [3, 2]") != NULL);
        free(text);
        coreStageInit(&again);
        CHECK(coreStageLoad(&again, dir2, err, sizeof err) == 0 && partsOf(&again, parts, 8) == 5 && parts[0].fw == 32);
        coreStageFree(&again);
        removeStage(dir2);
    }
    coreStageFree(&c);
    for (i = 0; i < (int)(sizeof bad / sizeof *bad); i++) {
        CoreStage b;

        snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"backgroundParts\": [%s]}\n", bad[i].part);
        writeBytes(path, json, strlen(json));
        coreStageInit(&b);
        CHECK(coreStageLoad(&b, dir, err, sizeof err) == 0);
        memset(&p, 0, sizeof p);
        CHECK(coreStageValidate(&b, &p) > 0 && hasProblem(&p, bad[i].path));
        if (!(hasProblem(&p, bad[i].path))) printf("  case %d\n", i);
        coreProblemsFree(&p);
        coreStageFree(&b);
    }
    /* an original-source part keeps working as before in a stage that has no material */
    {
        static const char *const js = "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"backgroundParts\": [{\"stage\": 200, \"from\": [0, 0, 8, 8], \"to\": [4, 4]}]}\n";
        CoreStage b;

        writeBytes(path, js, strlen(js));
        coreStageInit(&b);
        CHECK(coreStageLoad(&b, dir, err, sizeof err) == 0 && b.nMaterials == 0 && partsOf(&b, parts, 8) == 1 && parts[0].stage == 200 && parts[0].material[0] == '\0');
        memset(&p, 0, sizeof p);
        CHECK(coreStageValidate(&b, &p) == 0);
        coreProblemsFree(&p);
        coreStageFree(&b);
    }
}

/* a battle that can fire needs a battle music whose sound bank exists: music 0 asks for bank 0, which has no files, and the battle menu
   stops the game (sound.c loadSoundBankInto reads SOUND_BANK_FILES[0]->headFile); a placeholder that never fires (rate 0) is left alone */
/* A stage takes as many background parts as it likes: the parts end up in one picture. 600 parts parse clean and keep their order and numbers. */
static void testManyParts(void) {
    enum { N = 600 };
    char dir[800], path[1500], err[256] = "";
    char *json = (char *)malloc(200 + (size_t)N * 80), *at;
    CoreBackgroundPart *all = NULL;
    CoreProblems p;
    CoreStage c;
    int i, ok = 1;

    makeDir("manyparts", dir, sizeof dir);
    writePlane(dir, "floor.png", 256, 256, 1, 0, 0, -1);
    at = json + sprintf(json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"backgroundParts\": [");
    for (i = 0; i < N; i++) at += sprintf(at, "%s{\"stage\": 200, \"from\": [%d, 0, 8, 8], \"to\": [%d, %d]}", i ? ", " : "", i, (i % 30) * 8, (i / 30) * 8);
    strcpy(at, "]}\n");
    snprintf(path, sizeof path, "%s/stage.json", dir);
    writeBytes(path, json, strlen(json));
    free(json);
    coreStageInit(&c);
    CHECK(coreStageLoad(&c, dir, err, sizeof err) == 0);
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&c, &p) == 0 && p.n == 0);
    coreProblemsFree(&p);
    CHECK(coreStageBackgroundPartList(&c, &all, &i) == N && i == N);
    for (i = 0; i < N; i++) ok = ok && all[i].stage == 200 && all[i].fx == i && all[i].tx == (i % 30) * 8 && all[i].ty == (i / 30) * 8;
    CHECK(ok);
    free(all);
    coreStageFree(&c);
    removeStage(dir);
}

/* ---- floor by reference (W32) ---- */

/* a w x h plane of `fill` with the cells marks[i] = {x, y, value} set */
static void writeCells(const char *dir, const char *name, int w, int h, int fill, const int (*marks)[3], int nMarks) {
    uint8_t rgb[64 * 3], *px = (uint8_t *)malloc((size_t)w * (size_t)h), *png = NULL;
    size_t len = 0;
    char path[1000];
    int i;

    for (i = 0; i < 64; i++) rgb[i * 3] = rgb[i * 3 + 1] = rgb[i * 3 + 2] = (uint8_t)(i * 4);
    memset(px, fill, (size_t)w * (size_t)h);
    for (i = 0; i < nMarks; i++) px[marks[i][1] * w + marks[i][0]] = (uint8_t)marks[i][2];
    CHECK(pngWriteIndexed(px, w, h, 8, rgb, 64, NULL, 0, &png, &len) == 0);
    snprintf(path, sizeof path, "%s/%s", dir, name);
    writeBytes(path, png, len);
    free(png);
    free(px);
}

static int sNotes;
static void countNote(void *ud, const char *line) {
    (void)ud;
    if (strstr(line, "not in your exported data") != NULL) sNotes++;
}
static int noStage(int n) { return n != 777; }

static void testFloorParts(void) {
    static const int srcFloor[][3] = {{64, 64, 1}, {65, 64, 5}, {66, 64, 22}};
    static const int srcFloor1[][3] = {{70, 70, 22}};
    char data[800], srcDir[900], mod[800], copy[800], path[1000], err[300] = "";
    char json[1000];
    CoreFloorPart *parts = NULL;
    CoreStage s;
    CoreProblems p;
    int drawn = -1, listed = 0;
    FILE *f;

    /* the player's export: stage 900 has a closed floor with three marked cells and a second floor with one */
    makeDir("fl-data", data, sizeof data);
    snprintf(srcDir, sizeof srcDir, "%s/stages", data);
    mkdir(srcDir, 0755);
    snprintf(srcDir, sizeof srcDir, "%s/stages/s900", data);
    mkdir(srcDir, 0755);
    writeCells(srcDir, "floor.png", 256, 256, 0, srcFloor, 3);
    writeCells(srcDir, "floor1.png", 256, 256, 0, srcFloor1, 1);

    /* the mod: an open floor of its own, and parts: a window of 900 (both floors), one of an unexported stage 901 (skipped, a note) */
    makeDir("fl-mod", mod, sizeof mod);
    snprintf(json, sizeof json,
             "{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":100,\"y\":100,\"dir\":0}],"
             "\"floorParts\":[{\"stage\":900,\"from\":[64,64,64,64],\"to\":[0,0]},{\"stage\":901,\"from\":[0,0,8,8],\"to\":[200,200]}]}");
    snprintf(path, sizeof path, "%s/stage.json", mod);
    writeBytes(path, json, strlen(json));
    writePlane(mod, "floor.png", 256, 256, 1, 0, 0, -1);

    coreStageInit(&s);
    CHECK(coreStageLoad(&s, mod, err, sizeof err) == 0);
    CHECK(coreStageFloorPartList(&s, &parts, &listed) == 2 && listed == 2 && parts[0].stage == 900 && parts[0].fw == 64 && parts[0].planes == 3 && parts[1].tx == 200);
    free(parts);
    memset(&p, 0, sizeof p);
    CHECK(coreStageValidate(&s, &p) == 0);
    coreProblemsFree(&p);
    sNotes = 0;
    CHECK(coreStageComposeFloor(&s, data, NULL, countNote, NULL, &drawn, err, sizeof err) == 0 && drawn == 1 && sNotes == 1);
    CHECK(s.floor.px[0] == 1 && s.floor.px[1] == 5 && s.floor.px[2] == 22 && s.floor.px[3] == 0); /* the source's cells, closed ones too */
    CHECK(s.floor.px[100 * 256 + 100] == 1 && s.floor.px[200 * 256 + 200] == 1);                  /* outside the part: the mod's own floor */
    CHECK(s.floor1.px != NULL && s.floor1.px[6 * 256 + 6] == 22 && s.floor1.px[0] == 0);          /* the second floor the part made */
    CHECK(coreStageComposeFloor(&s, data, NULL, NULL, NULL, &drawn, err, sizeof err) == 0 && drawn == 0); /* twice does nothing */

    /* a save keeps the mod's own planes: the original's cells never reach the file, and the plane the part made is not written */
    makeDir("fl-copy", copy, sizeof copy);
    CHECK(coreStageSave(&s, copy, err, sizeof err) == 0);
    {
        CoreStage back;
        size_t i;
        int same = 1;

        coreStageInit(&back);
        CHECK(coreStageLoad(&back, copy, err, sizeof err) == 0 && back.floor.w == 256 && back.floor1.px == NULL);
        for (i = 0; i < 256 * 256 && back.floor.px != NULL; i++) same = same && back.floor.px[i] == 1; /* the mod's own floor, every cell */
        CHECK(same);
        coreStageFree(&back);
    }
    snprintf(path, sizeof path, "%s/floor1.png", copy);
    f = fopen(path, "rb");
    CHECK(f == NULL);
    if (f != NULL) fclose(f);
    coreStageFree(&s);

    /* the planes member: only the first floor */
    snprintf(json, sizeof json,
             "{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":100,\"y\":100,\"dir\":0}],\"floorParts\":[{\"stage\":900,\"from\":[64,64,64,64],\"to\":[0,0],\"planes\":[\"floor\"]}]}");
    snprintf(path, sizeof path, "%s/stage.json", mod);
    writeBytes(path, json, strlen(json));
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, mod, err, sizeof err) == 0);
    CHECK(coreStageComposeFloor(&s, data, NULL, NULL, NULL, &drawn, err, sizeof err) == 0 && drawn == 1 && s.floor.px[1] == 5 && s.floor1.px == NULL);
    coreStageFree(&s);

    /* a stage that is not the game's, and a rectangle outside the source floor, are named in words */
    snprintf(json, sizeof json, "{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":100,\"y\":100,\"dir\":0}],\"floorParts\":[{\"stage\":777,\"from\":[0,0,8,8],\"to\":[0,0]}]}");
    writeBytes(path, json, strlen(json));
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, mod, err, sizeof err) == 0);
    CHECK(coreStageComposeFloor(&s, data, noStage, NULL, NULL, &drawn, err, sizeof err) != 0 && strstr(err, "not a stage of the game") != NULL);
    coreStageFree(&s);
    snprintf(json, sizeof json, "{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":100,\"y\":100,\"dir\":0}],\"floorParts\":[{\"stage\":900,\"from\":[200,200,100,100],\"to\":[0,0]}]}");
    writeBytes(path, json, strlen(json));
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, mod, err, sizeof err) == 0);
    CHECK(coreStageComposeFloor(&s, data, NULL, NULL, NULL, &drawn, err, sizeof err) != 0 && strstr(err, "reaches outside the floor of the stage 900") != NULL);
    coreStageFree(&s);

    /* validation: the shape of a part and its destination */
    CHECK(bad("{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":1,\"y\":1,\"dir\":0}],\"floorParts\":[{\"stage\":900,\"from\":[0,0,64,64],\"to\":[200,0]}]}", 256, 256, 0, 0, "/floorParts/0"));
    CHECK(bad("{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":1,\"y\":1,\"dir\":0}],\"floorParts\":[{\"stage\":900,\"from\":[0,0,64],\"to\":[0,0]}]}", 256, 256, 0, 0, "/floorParts/0"));
    CHECK(bad("{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":1,\"y\":1,\"dir\":0}],\"floorParts\":[{\"stage\":900,\"from\":[0,0,8,8],\"to\":[0,0],\"planes\":[\"walls\"]}]}", 256, 256, 0, 0, "/floorParts/0"));
    CHECK(bad("{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":1,\"y\":1,\"dir\":0}],\"floorParts\":[{\"stage\":900,\"from\":[0,0,8,8],\"to\":[0,0],\"mask\":\"a.png\"}]}", 256, 256, 0, 0, "/floorParts/0/mask"));
    CHECK(bad("{\"format\":\"stage-v2\",\"spawns\":[{\"id\":\"a\",\"x\":1,\"y\":1,\"dir\":0}],\"floorParts\":{}}", 256, 256, 0, 0, "/floorParts"));
    removeStage(mod);
    removeStage(copy);
    remove(strcat(strcpy(path, srcDir), "/floor.png"));
    remove(strcat(strcpy(path, srcDir), "/floor1.png"));
    rmdir(srcDir);
    snprintf(path, sizeof path, "%s/stages", data);
    rmdir(path);
    rmdir(data);
}

static void addBattle(CoreStage *c, const char *json) {
    ExtJson o;
    CoreItem it;

    CHECK(extJsonParse((const uint8_t *)json, strlen(json), &o) == 0);
    CHECK(coreItemFromPatch(&o, &it) == 0);
    extJsonFree(&o);
    c->battles.v = (CoreItem *)realloc(c->battles.v, sizeof(CoreItem) * (size_t)(c->battles.n + 1));
    c->battles.v[c->battles.n++] = it;
}

static void testBattleMusic(void) {
    CoreStage c;
    CoreProblems p;
    char err[300];

    CHECK(coreStageNewBlank(2, 2, NULL, &c, err, sizeof err) == 0);
    addBattle(&c, "{\"id\": \"silent\", \"area\": 1, \"rate\": 3, \"slots\": [{\"encounter\": 253, \"stage\": 1, \"music\": 0}]}");
    addBattle(&c, "{\"id\": \"ok\", \"area\": 2, \"rate\": 3, \"slots\": [{\"encounter\": 253, \"stage\": 1, \"music\": 1610874880}]}");
    addBattle(&c, "{\"id\": \"never\", \"area\": 3, \"rate\": 0, \"slots\": [{\"encounter\": 1, \"stage\": 0, \"music\": 0}]}");
    addBattle(&c, "{\"id\": \"bank99\", \"area\": 4, \"rate\": 3, \"slots\": [{\"encounter\": 253, \"stage\": 1, \"music\": 1635778560}]}");
    memset(&p, 0, sizeof p);
    coreStageValidate(&c, &p);
    CHECK(hasProblem(&p, "/battles/0/slots/0/music"));
    CHECK(!hasProblem(&p, "/battles/1/slots/0/music"));
    CHECK(!hasProblem(&p, "/battles/2/slots/0/music"));
    CHECK(hasProblem(&p, "/battles/3/slots/0/music"));
    coreProblemsFree(&p);
    coreStageFree(&c);
}

/* W18: fishing results and the hidden spots' prize start fights too: the same music rule as the battles' slots */
static void testCatchMusic(void) {
    static const char text[] =
        "{\n  \"format\": \"stage-v2\",\n"
        "  \"fishing\": {\"default\": {\"1\": {\"encounter\": 12, \"stage\": 1, \"music\": 0}},\n"
        "    \"slots\": [{\"id\": \"pond\", \"1\": [{\"item\": 5}, {\"encounter\": 12, \"stage\": 1, \"music\": 1610874880}], \"2\": {\"encounter\": 12, \"stage\": 1, \"music\": 7}}]},\n"
        "  \"hiddenSpots\": {\"prize\": {\"common\": [{\"encounter\": 5, \"stage\": 1, \"music\": 0}], \"rare\": {\"encounter\": 5, \"stage\": 1, \"music\": 1610874880}},\n"
        "    \"add\": [{\"x\": 520, \"y\": 150}]},\n"
        "  \"spawns\": [{\"id\": \"start\", \"x\": 4, \"y\": 4, \"dir\": 0}]\n}\n";
    char a[600], err[300], path[700];
    CoreStage st;
    CoreProblems pr = {0};

    makeDir("catch-a", a, sizeof a);
    writePlane(a, "floor.png", 128, 128, 1, 0, 0, -1);
    snprintf(path, sizeof path, "%s/stage.json", a);
    writeBytes(path, text, sizeof text - 1);
    CHECK(coreStageLoad(&st, a, err, sizeof err) == 0);
    coreStageValidate(&st, &pr);
    CHECK(hasProblem(&pr, "/fishing/default/1/music"));
    CHECK(!hasProblem(&pr, "/fishing/slots/0/1/1/music"));
    CHECK(hasProblem(&pr, "/fishing/slots/0/2/music"));
    CHECK(hasProblem(&pr, "/hiddenSpots/prize/common/0/music"));
    CHECK(!hasProblem(&pr, "/hiddenSpots/prize/rare/music"));
    coreProblemsFree(&pr);
    coreStageFree(&st);
}

/* L118: a stage that mixes sheets gets a merged sheet with 254 frame ids and 64 sheets at most (ADR-021): the validator says so before the game refuses it.
   Only the frames the objects use count (frames 0 and 200 of a sheet are two pictures, not 201), and a frame cycle counts each of its frames. */
static void addObject(CoreStage *c, int sheet, int frame, const char *extra) {
    char json[240];
    ExtJson o;
    CoreItem it;

    snprintf(json, sizeof json, "{\"id\": \"o%d\", \"x\": 10, \"y\": 10, \"sheet\": %d, \"frame\": %d%s}", c->objects.n, sheet, frame, extra);
    CHECK(extJsonParse((const uint8_t *)json, strlen(json), &o) == 0);
    CHECK(coreItemFromPatch(&o, &it) == 0);
    extJsonFree(&o);
    c->objects.v = (CoreItem *)realloc(c->objects.v, sizeof(CoreItem) * (size_t)(c->objects.n + 1));
    c->objects.v[c->objects.n++] = it;
}

static void testObjectPictures(void) {
    CoreStage c;
    CoreProblems p;
    char err[300];
    int i;

    CHECK(coreStageNewBlank(2, 2, NULL, &c, err, sizeof err) == 0);
    addObject(&c, 200, 0, "");
    addObject(&c, 200, 200, "");
    addObject(&c, 201, 0, "");
    addObject(&c, 201, 0, ""); /* the same picture twice is one */
    addObject(&c, 202, 5, ",\"cycle\": 1, \"cycleFirst\": 5, \"cycleLast\": 8");
    addObject(&c, 203, 9, ",\"anim\": 255"); /* a kick tree draws the field's own sheet */
    CHECK(coreStageObjectPictures(&c) == 2 + 1 + 4);
    memset(&p, 0, sizeof p);
    coreStageValidate(&c, &p);
    CHECK(!hasProblem(&p, "/objects"));
    coreProblemsFree(&p);
    for (i = 0; i < 254; i++) addObject(&c, 300 + i / 100, i % 100 + 10, ""); /* 254 more pictures of 3 more sheets: 261 in all */
    CHECK(coreStageObjectPictures(&c) == 7 + 254);
    memset(&p, 0, sizeof p);
    coreStageValidate(&c, &p);
    CHECK(hasProblem(&p, "/objects") && problemSays(&p, "too many different object pictures: 261 of 254"));
    coreProblemsFree(&p);
    coreStageFree(&c);
    /* one sheet is the borrowed-sheet case: no merge, no limit */
    CHECK(coreStageNewBlank(2, 2, NULL, &c, err, sizeof err) == 0);
    for (i = 0; i < 255; i++) addObject(&c, 200, i, "");
    memset(&p, 0, sizeof p);
    coreStageValidate(&c, &p);
    CHECK(!hasProblem(&p, "/objects"));
    coreProblemsFree(&p);
    coreStageFree(&c);
    /* more than 64 sheets */
    CHECK(coreStageNewBlank(2, 2, NULL, &c, err, sizeof err) == 0);
    for (i = 0; i < 65; i++) addObject(&c, 100 + i, 0, "");
    memset(&p, 0, sizeof p);
    coreStageValidate(&c, &p);
    CHECK(problemSays(&p, "too many different object sheets: more than 64"));
    coreProblemsFree(&p);
    coreStageFree(&c);
}

int main(void) {
    const char *tmp = getenv("TMPDIR");
    char tmpl[500];

    snprintf(tmpl, sizeof tmpl, "%s/stagecoretest-XXXXXX", tmp != NULL && tmp[0] ? tmp : "/tmp");
    if (mkdtemp(tmpl) == NULL) { printf("no scratch directory\n"); return 2; }
    snprintf(sRoot, sizeof sRoot, "%s", tmpl);
    testGood();
    testLoadFailures();
    testRules();
    testObjectsFloor1();
    testFromOriginal();
    testPieceRecords();
    testPatchItem();
    testHiddenSpots();
    testParts();
    testBlank();
    testBattleMusic();
    testCatchMusic();
    testObjectPictures();
    testMaterials();
    testManyParts();
    testFloorParts();
    rmdir(sRoot);
    printf(fails ? "stagecoretest: %d FAILED\n" : "stagecoretest: ok\n", fails);
    return fails != 0;
}
