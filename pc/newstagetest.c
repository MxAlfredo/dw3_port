#define _GNU_SOURCE 1
/*
 * Host test of the loader of the stages that mods add (new-stages T5, ADR-012): pc/shim/stage_new.c with the registry (mod_stages.c), the stage patch layer's
 * item parsers (stage_mods.c: the sections of a stage-v2 are plain lists read by the parsers of a patch's "add"), the stage core (core/stage.c: load and validate) and the codecs of T2 and T3.
 *   - a stage built from generated PNGs: registered, its TMPK (floor, triggers, areas) and PACK read back through the port's file layer and equal to the PNGs,
 *     the CLUT made from the palette, the header's values in the registry's MsStage, the sections applied to an empty stage;
 *   - the refusals, each with its reason in the log and no stage left behind: a bad file, a wrong format, a missing or odd-sized PNG, too many tiles, a floor value
 *     the game has no meaning for, a start outside the map, a fallback that is not a stage of the game, a patch in a new stage;
 *   - the checks of the map against the sections (a trigger cell naming a slot that is not there, an area cell with no battle area), done after the seal: the stage
 *     is refused whole, its mode stays taken and the others keep theirs, and a stage whose exit named it is refused with it.
 * No game, no disc. Scratch folder under $TMPDIR. Exit 0: every check held.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "engine/game_state.h"
#include "shim/ext_state.h"
#include "core/map_layers.h"
#include "core/map_pack.h"
#include "shim/mod_stages.h"
#include "shim/mods.h"
#include "core/png_read.h"
#include "core/png_write.h"
#include "shim/port_fs.h"
#include "core/stage_codes.h"
#include "shim/stage_mods.h"
#include "shim/stage_new.h"
#include "shim/text_data.h"

GameState GAME;
TechData TECHS_CARD[443]; /* the game's tables, which ext_state.c reaches */
DigimonData DIGIMON_DATA_CARD[55];

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stdout, "newstagetest: FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static char root[1024];

static void mk(const char *rel) {
    char cmd[1500], path[1300], *slash;

    snprintf(path, sizeof path, "%s/%s", root, rel);
    slash = strrchr(path, '/');
    *slash = '\0';
    snprintf(cmd, sizeof cmd, "mkdir -p '%s'", path);
    if (system(cmd) != 0) abort();
}

static void put(const char *rel, const char *text) {
    char path[1300];
    FILE *f;

    mk(rel);
    snprintf(path, sizeof path, "%s/%s", root, rel);
    f = fopen(path, "wb");
    if (!f) abort();
    fputs(text, f);
    fclose(f);
}

static void mod(const char *name) {
    char rel[200], body[200];

    snprintf(rel, sizeof rel, "%s/mod.json", name);
    snprintf(body, sizeof body, "{\"format\": \"mod-v1\", \"name\": \"%s\", \"version\": \"1.0\"}", name);
    put(rel, body);
}

static void palRgb(int i, uint8_t *rgb) {
    rgb[0] = (uint8_t)(i == 1 ? 255 : (i * 7) & 255);
    rgb[1] = (uint8_t)(i == 2 ? 255 : 0);
    rgb[2] = (uint8_t)(i == 3 ? 255 : (i * 3) & 255);
}

/* the PSX 1555 colour the loader must make of palette entry i: opaque (bit 15), 5 bits a channel */
static unsigned expClut(int i) {
    uint8_t c[3];

    palRgb(i, c);
    return 0x8000u | (unsigned)(c[0] >> 3) | ((unsigned)(c[1] >> 3) << 5) | ((unsigned)(c[2] >> 3) << 10);
}

/* an indexed PNG: 8 bit, a palette of `n` colours, index 0 transparent when `clear` */
static void png(const char *rel, const uint8_t *px, int w, int h, int n, int clear) {
    uint8_t rgb[256 * 3], alpha[1] = {0};
    uint8_t *out = NULL;
    size_t len = 0;
    char path[1300];
    FILE *f;
    int i;

    for (i = 0; i < n; i++) palRgb(i, rgb + i * 3);
    if (pngWriteIndexed(px, w, h, 8, rgb, n, clear ? alpha : NULL, clear ? 1 : 0, &out, &len) != 0) abort();
    mk(rel);
    snprintf(path, sizeof path, "%s/%s", root, rel);
    f = fopen(path, "wb");
    if (!f) abort();
    fwrite(out, 1, len, f);
    fclose(f);
    free(out);
}

/* a w x h plane filled by a rule of the cell */
static uint8_t *plane(int w, int h, int (*rule)(int x, int y)) {
    uint8_t *p = (uint8_t *)malloc((size_t)w * (size_t)h);
    int x, y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) p[y * w + x] = (uint8_t)rule(x, y);
    }
    return p;
}

static int ruleBack(int x, int y) { return ((x / 16) + (y / 16)) % 4; }              /* four colours, 16 px squares */
static int ruleFloor(int x, int y) { return x < 8 || y < 8 || x >= 248 || y >= 248 ? 0 : (x > 100 && x < 140 ? 2 : 1); } /* walls, a slope strip */
static int ruleTrig(int x, int y) { return x > 120 && x < 136 && y > 200 ? 32 : 0; }    /* dir 1, slot 0 */
static int ruleTrigBad(int x, int y) { return x > 120 && x < 136 && y > 200 ? 33 : 0; } /* slot 1: there is only slot 0 */
static int ruleArea(int x, int y) { return x > 20 && x < 90 && y > 20 && y < 90 ? 1 : 0; }
static int ruleAreaBad(int x, int y) { return x > 20 && x < 90 && y > 20 && y < 90 ? 2 : 0; }
static int ruleFloorBad(int x, int y) { return x < 8 ? 9 : 1; } /* 9 is no floor value */
static int ruleOne(int x, int y) { (void)x; (void)y; return 1; }
static int ruleZero(int x, int y) { (void)x; (void)y; return 0; }

typedef struct {
    int back, floor, trig, area; /* 0: the file is not written */
} Maps;

/* writes background/floor/triggers/areas of a stage folder (256 x 256: two by two tiles) */
static void maps(const char *dir, int bw, int bh, int (*floor)(int, int), int (*trig)(int, int), int (*area)(int, int)) {
    char rel[300];
    uint8_t *p;

    p = plane(bw, bh, ruleBack);
    snprintf(rel, sizeof rel, "%s/background.png", dir);
    png(rel, p, bw, bh, 4, 0);
    free(p);
    if (floor) {
        p = plane(bw, bh, floor);
        snprintf(rel, sizeof rel, "%s/floor.png", dir);
        png(rel, p, bw, bh, 24, 0);
        free(p);
    }
    if (trig) {
        p = plane(bw, bh, trig);
        snprintf(rel, sizeof rel, "%s/triggers.png", dir);
        png(rel, p, bw, bh, 64, 0);
        free(p);
    }
    if (area) {
        p = plane(bw, bh, area);
        snprintf(rel, sizeof rel, "%s/areas.png", dir);
        png(rel, p, bw, bh, 4, 0);
        free(p);
    }
}

static int sSavedErr = -1;

static void logBegin(const char *path) {
    int fd;

    fflush(stderr);
    sSavedErr = dup(2);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    dup2(fd, 2);
    close(fd);
}

static char *logEnd(const char *path) {
    FILE *f;
    long n;
    char *b;

    fflush(stderr);
    dup2(sSavedErr, 2);
    close(sSavedErr);
    f = fopen(path, "rb");
    if (!f) return strdup("");
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)calloc((size_t)n + 1, 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) b[0] = '\0';
    fclose(f);
    return b;
}

/* what FILE_CACHE's load does with a file: the sector count the wrapped getSectorCount answers, then CD_READER.read of all of them */
static int pfsReadFile(int file, uint8_t **out, size_t *len) {
    size_t n = 0, sectors;

    *out = NULL;
    if (pfsResolve(file, &n, 1, NULL) == NULL) return 0;
    sectors = (n + 2047) / 2048;
    *out = (uint8_t *)calloc(sectors, 2048);
    if (!*out || !pfsReadSectors(file, 0, (int)sectors, *out, NULL)) {
        free(*out);
        *out = NULL;
        return 0;
    }
    *len = sectors * 2048;
    return 1;
}

/* the host the game side builds in pc/boot.c, with the game's own stages reduced to 330 */
static int hostExists(int n) { return n == 330 || n == 331 || msModeOfNumber(n) >= 0; }
static int hostMode(int n) { return n == 330 ? 0x21D : msModeOfNumber(n) >= 0 ? msModeOfNumber(n) : 0; }
static int hostEncounter(int row) { return row >= 1 && row < 335; }
static int hostCharacter(int c) { return c >= 0 && c < 200; }

static void hostFill(SmHost *h) {
    memset(h, 0, sizeof *h);
    h->stageExists = hostExists;
    h->stageMode = hostMode;
    h->stageByName = msNumberOfKey;
    h->stageName = msKeyOfNumber;
    h->encounterOk = hostEncounter;
    h->characterOk = hostCharacter;
    h->newCheck = nsCheck;
    h->stageRefused = nsRefuse;
}

static const char *kGood =
    "{\"format\": \"stage-v2\", \"about\": \"a test stage\",\n"
    " \"fallback\": {\"stage\": 330, \"x\": 900, \"y\": 1000, \"dir\": 2},\n"
    " \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128, \"dir\": 3}, {\"id\": \"east-gate\", \"x\": 200, \"y\": 130, \"dir\": 1}],\n"
    " \"textFile\": 211, \"soundBank\": 9, \"music\": {\"bank\": 9, \"track\": 0},\n"
    " \"spriteColor\": [10, 20, 30, 1],\n"
    " \"actors\": [{\"id\": \"guide\", \"character\": 75, \"x\": 100, \"y\": 100, \"dir\": 2}],\n"
    " \"slots\": [{\"id\": \"back\", \"stage\": 330, \"x\": 900, \"y\": 1000, \"dir\": 0}],\n"
    " \"events\": [{\"id\": \"hello\", \"script\": [[\"wait\", 20], [\"end\"]]}],\n"
    " \"battles\": [{\"id\": \"grass\", \"area\": 1, \"rate\": 2, \"seed\": 4242, \"slots\": [{\"encounter\": 34, \"stage\": 1, \"music\": 1611137024}]}]}\n";

/* the one pass of pc/boot.c's pcInstallStageMods, without the game */
static void load(const char *order, SmHost *host) {
    hostFill(host);
    pfsInit(NULL, 100); /* no disc: the virtual numbers start at 100 */
    pfsClearVirtualFiles();
    msReset();
    nsReset();
    CHECK(modsInit(root, order) >= 0);
    nsScan(host);
    msSeal();
    smLoad(host);
    nsInstall();
}

static void testStage(const char *logPath) {
    SmHost host;
    char *log;
    MsStage *s;
    uint8_t *back;
    size_t bl;
    SdStage st;
    SmReport rep;
    int i, x, y;
    const uint8_t *e1, *e2, *e3;
    size_t l1, l2, l3;
    MlImage img;
    MpPack pk;
    MpTile tile;
    uint8_t *tileBuf;

    mod("tm");
    put("tm/stages/yard/stage.json", kGood);
    maps("tm/stages/yard", 256, 256, ruleFloor, ruleTrig, ruleArea);
    { /* the second floor (T5e): entry 4 of the TMPK */
        uint8_t *p1 = plane(256, 256, ruleOne);

        png("tm/stages/yard/floor1.png", p1, 256, 256, 24, 0);
        free(p1);
    }
    logBegin(logPath);
    load("tm", &host);
    log = logEnd(logPath);
    CHECK(strstr(log, "rejected") == NULL);
    free(log);

    CHECK(msCount() == 1 && msIsSealed());
    s = msByKey("tm:yard");
    CHECK(s != NULL && s->mode == MS_MODE_FIRST && msByMode(MS_MODE_FIRST) == s && msNumberOfKey("tm:yard") == MS_NUMBER_BASE);
    if (!s) return;
    CHECK(s->startX == 128 && s->startY == 128 && s->startDir == 3);
    /* the spawns: the game starts at the first, the others are kept with their ids */
    CHECK(s->nSpawns == 2 && s->spawns != NULL && !strcmp(s->spawns[0].id, "start") && s->spawns[0].x == 128 && s->spawns[0].dir == 3);
    CHECK(s->nSpawns == 2 && !strcmp(s->spawns[1].id, "east-gate") && s->spawns[1].x == 200 && s->spawns[1].y == 130 && s->spawns[1].dir == 1);
    CHECK(s->fallbackMode == 0x21D && s->fallbackX == 900 && s->fallbackY == 1000 && s->fallbackDir == 2);
    CHECK(s->textFile == 211 && s->soundBank == 9 && s->music == (0x60000000 | (9 << 18)));
    CHECK(s->spriteColor[0] == 10 && s->spriteColor[1] == 20 && s->spriteColor[2] == 30 && s->spriteColor[3] == 1);
    CHECK(s->layerFile > 0 && s->packFile > 0 && s->packFile != s->layerFile);
    CHECK(msLayerRef(s, 2) == ((s->layerFile << 16) | 2));

    /* the TMPK as the field's reader gets it: 5 entries (the sheet, floor, triggers, areas, the second floor), each layer equal to its PNG */
    CHECK(pfsReadFile(s->layerFile, &back, &bl) == 1);
    CHECK(mlArchiveCount(back, bl) == 5 && s->hasFloor1);
    {
        const uint8_t *e4;
        size_t l4;
        int bad4 = 0;

        CHECK(mlArchiveEntry(back, bl, 4, &e4, &l4) == ML_OK && mlDecode(e4, l4, &img) == ML_OK && img.w == 256 && img.h == 256);
        for (y = 0; y < 256 && img.v; y++) {
            for (x = 0; x < 256; x++) bad4 += img.v[y * 256 + x] != 1;
        }
        CHECK(bad4 == 0);
        mlImageFree(&img);
    }
    CHECK(mlArchiveEntry(back, bl, 1, &e1, &l1) == ML_OK && mlArchiveEntry(back, bl, 2, &e2, &l2) == ML_OK && mlArchiveEntry(back, bl, 3, &e3, &l3) == ML_OK);
    for (i = 1; i <= 3; i++) {
        static int (*const rules[4])(int, int) = {NULL, ruleFloor, ruleTrig, ruleArea};
        const uint8_t *e = i == 1 ? e1 : i == 2 ? e2 : e3;
        size_t el = i == 1 ? l1 : i == 2 ? l2 : l3;
        int bad = 0;

        CHECK(mlDecode(e, el, &img) == ML_OK && img.w == 256 && img.h == 256);
        for (y = 0; y < 256 && img.v; y++) {
            for (x = 0; x < 256; x++) bad += img.v[y * 256 + x] != (uint8_t)rules[i](x, y);
        }
        CHECK(bad == 0);
        mlImageFree(&img);
    }
    free(back);

    /* the PACK: 2 x 2 tiles of 128 px, each the background's own quarter; the CLUT is the palette in PSX 1555, opaque */
    CHECK(pfsReadFile(s->packFile, &back, &bl) == 1);
    CHECK(mpPackParse(back, bl, &pk) == MP_OK && pk.width == 2 && pk.height == 2);
    tileBuf = (uint8_t *)calloc(1, (size_t)pk.tileBytes);
    for (i = 0; i < 4; i++) {
        int bad = 0;

        CHECK(pk.sizes[i] > 0 && pfsReadSectors(s->packFile, 1 + i * (pk.tileBytes / 2048), pk.tileBytes / 2048, tileBuf, NULL) == 1);
        CHECK(mpTileDecode(tileBuf, pk.sizes[i], &tile) == MP_OK && tile.w == 128 && tile.h == 128);
        for (y = 0; y < 128 && tile.pix; y++) {
            for (x = 0; x < 128; x++) bad += tile.pix[y * 128 + x] != (uint8_t)ruleBack((i % 2) * 128 + x, (i / 2) * 128 + y);
        }
        CHECK(bad == 0);
        CHECK(tile.count[0] == 1 && tile.sp[0][0].w == 128 && tile.sp[0][0].h == 128);
        CHECK(tile.clut[1] == expClut(1) && tile.clut[2] == expClut(2) && tile.clut[3] == expClut(3) && tile.clut[0] == expClut(0));
        mpTileFree(&tile);
    }
    free(tileBuf);
    free(back);

    /* the sections, on an empty stage, as pcStagePatchHook merges them */
    memset(&st, 0, sizeof st);
    st.number = msNumberOfKey("tm:yard");
    st.battles.present = 1;
    CHECK(smHasPatches(st.number) && smPatchCount() == 1);
    CHECK(smApplyStage(st.number, &st, &rep) == 1);
    CHECK(rep.added == 1 && st.nactors == 1 && st.actors[0].character == 75 && st.actors[0].x == 100);
    CHECK(rep.slotsAdded == 1 && st.nslots == 1 && st.slots[0].type == 1 && st.slots[0].arg == 0x21D && !st.slots[0].hasArea);
    CHECK(rep.eventsAdded == 1 && st.nevents == 1 && st.events[0].id >= SM_EVENT_BASE);
    CHECK(rep.areasAdded == 1 && st.battles.nareas == 1 && st.battles.areas[0].rate == 2 && st.battles.areas[0].b[0].encounter == 34);
    sdStageFree(&st);
    msReset();
    nsReset();
    smUnload();
    pfsClearVirtualFiles();
}

/* a stage folder with `json` as stage.json and a 256 x 256 floor and background (no trigger or area layer: a case adds what it needs) */
static void bad(const char *name, const char *json) {
    char rel[300];

    snprintf(rel, sizeof rel, "tm/stages/%s/stage.json", name);
    put(rel, json);
    snprintf(rel, sizeof rel, "tm/stages/%s", name);
    maps(rel, 256, 256, ruleFloor, NULL, NULL);
}

static const char *kHead = "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128, \"dir\": 0}]";

static void testRefusals(const char *logPath) {
    SmHost host;
    char *log;
    char json[2000];
    uint8_t *p;

    mod("tm");
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -rf '%s/tm/stages'", root);
        if (system(cmd) != 0) abort();
    }
    put("tm/stages/ok/stage.json", kGood);
    maps("tm/stages/ok", 256, 256, ruleFloor, ruleTrig, ruleArea);

    put("tm/stages/notjson/stage.json", "this is not json");
    maps("tm/stages/notjson", 256, 256, ruleFloor, NULL, NULL);
    bad("wrongformat", "{\"format\": \"stage-patch-v1\"}");
    snprintf(json, sizeof json, "%s}", kHead);
    put("tm/stages/nofloor/stage.json", json);
    maps("tm/stages/nofloor", 256, 256, NULL, NULL, NULL);
    bad("nobackground", json);
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -f '%s/tm/stages/nobackground/background.png'", root);
        if (system(cmd) != 0) abort();
    }
    bad("oddsize", json);
    maps("tm/stages/oddsize", 200, 256, ruleFloor, NULL, NULL);
    bad("sizemismatch", json);
    p = plane(128, 256, ruleBack);
    png("tm/stages/sizemismatch/background.png", p, 128, 256, 4, 0);
    free(p);
    bad("floorvalue", json);
    p = plane(256, 256, ruleFloorBad);
    png("tm/stages/floorvalue/floor.png", p, 256, 256, 24, 0);
    free(p);
    bad("toomany", json);
    maps("tm/stages/toomany", 128 * 16, 128 * 16, ruleOne, NULL, NULL); /* 256 tiles, one over what the streamer keeps */
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\"}");
    bad("nostart", json);
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 5000, \"y\": 5, \"dir\": 0}]}");
    bad("startout", json);
    snprintf(json, sizeof json, "%s, \"fallback\": {\"stage\": 777, \"x\": 1, \"y\": 1, \"dir\": 0}}", kHead);
    bad("badfallback", json);
    snprintf(json, sizeof json, "%s, \"actors\": {\"patch\": [{\"index\": 0, \"x\": 5}]}}", kHead);
    bad("haspatch", json);
    snprintf(json, sizeof json, "%s, \"mystery\": 1}", kHead);
    bad("unknownkey", json);
    /* "pieces" is the Studio's record of the pieces placed on the stage (W13): the game draws the parts they made and ignores the record */
    snprintf(json, sizeof json, "%s, \"pieces\": [{\"id\": \"p-1\", \"piece\": \"palm-tree\", \"at\": [8, 8]}]}", kHead);
    put("tm/stages/withpieces/stage.json", json);
    maps("tm/stages/withpieces", 256, 256, ruleFloor, NULL, NULL);
    snprintf(json, sizeof json, "%s, \"music\": {\"bank\": 999, \"track\": 0}}", kHead);
    bad("badmusic", json);
    snprintf(json, sizeof json, "%s, \"battles\": [{\"id\": \"g\", \"area\": 1, \"rate\": 1, \"seed\": -5, \"slots\": [{\"encounter\": 34, \"stage\": 1, \"music\": 0}]}]}", kHead);
    bad("badseed", json);
    /* s<nnn> is an original stage's folder (its stage.json is a stage-patch-v1): a stage-v2 in it is never a new stage, and only the patch loader says why */
    snprintf(json, sizeof json, "%s}", kHead);
    put("tm/stages/s202/stage.json", json);
    maps("tm/stages/s202", 256, 256, ruleFloor, NULL, NULL);
    put("tm/stages/Bad Name/stage.json", json);
    maps("tm/stages/Bad Name", 256, 256, ruleFloor, NULL, NULL);

    logBegin(logPath);
    load("tm", &host);
    log = logEnd(logPath);
    if (getenv("NST_DEBUG")) fputs(log, stdout);
    /* unknownkey is good for the core: smLoad refuses it after the seal (it takes a mode, like bbb below). The others are refused by the scan and take none */
    CHECK(msCount() == 3 && msByKey("tm:ok") != NULL && msByKey("tm:haspatch") == NULL && msByKey("tm:unknownkey") == NULL);
    CHECK(strstr(log, "withpieces/stage.json rejected") == NULL); /* a stage with placed pieces loads in the game */
    CHECK(msByKey("tm:ok") != NULL && msByKey("tm:ok")->layerFile > 0 && msByKey("tm:ok")->mode == MS_MODE_FIRST);
    CHECK(strstr(log, "notjson/stage.json rejected: not a JSON object") != NULL);
    CHECK(strstr(log, "wrongformat/stage.json rejected: /format: \"format\" must be \"stage-v2\"") != NULL);
    CHECK(strstr(log, "nofloor/floor.png rejected: the file could not be read") != NULL);
    CHECK(strstr(log, "nobackground/background.png rejected: the file is required") != NULL);
    CHECK(strstr(log, "oddsize/floor.png rejected: the size 200 x 256 is not a multiple of 128") != NULL);
    CHECK(strstr(log, "sizemismatch/background.png rejected: it is 128 x 256 and the floor is 256 x 256") != NULL);
    CHECK(strstr(log, "floorvalue/floor.png rejected: the floor value 9") != NULL);
    CHECK(strstr(log, "toomany/floor.png rejected: the map has 256 tiles") != NULL);
    CHECK(strstr(log, "nostart/stage.json rejected: /spawns: at least one spawn is needed") != NULL);
    CHECK(strstr(log, "startout/stage.json rejected: /spawns/0/x: x 5000 is outside the map") != NULL);
    CHECK(strstr(log, "badfallback/stage.json rejected: \"fallback\".\"stage\" 777 is not a stage of the game") != NULL);
    CHECK(strstr(log, "haspatch/stage.json rejected: /actors: \"actors\" must be a list of objects") != NULL);
    CHECK(strstr(log, "unknownkey/stage.json rejected: the file: unknown key \"mystery\"") != NULL);
    CHECK(strstr(log, "badmusic/stage.json rejected: /music/bank: \"bank\" must be a whole number from 0 to 255") != NULL);
    CHECK(strstr(log, "badseed/stage.json rejected: /battles/0/seed: \"seed\" must be a whole number from 0 to 4294967295") != NULL);
    CHECK(strstr(log, "/ok/") == NULL);
    CHECK(msByKey("tm:s202") == NULL && strstr(log, "s202/stage.json rejected: \"format\" must be \"stage-patch-v1\"") != NULL);
    CHECK(strstr(log, "s202/floor.png") == NULL && strstr(log, "s202 ignored") == NULL); /* the new-stage loader leaves it alone: no second line */
    CHECK(strstr(log, "Bad Name ignored: a new stage's folder") != NULL);
    free(log);
    msReset();
    nsReset();
    smUnload();
    pfsClearVirtualFiles();
}

static int sChanged[64];
static int hostFirst(int k) { return k >= 0 && k < 64 ? 20 + k : -1; } /* any file the port can extend: its disc entries + 1 */
static void hostChanged(int k) { if (k >= 0 && k < 64) sChanged[k]++; }

/* the area name banner of a new stage (stage.json "banner"): two named texts appended to the area-name and place-name files once, when the stages load;
   a stage without it, or whose texts are not defined, has no entries (its banner stays off); a banner without "area" and "place" refuses the stage (the core's check) */
/* a stage folder with `json` as stage.json and a floor only (no trigger or area layer, so no slot or battle area has to exist) */
static void plain(const char *name, const char *json) {
    char rel[300];

    snprintf(rel, sizeof rel, "tm/stages/%s/stage.json", name);
    put(rel, json);
    snprintf(rel, sizeof rel, "tm/stages/%s", name);
    maps(rel, 256, 256, ruleFloor, NULL, NULL);
}

static void testBanner(const char *logPath) {
    SmHost host;
    char *log, json[2000];
    MsStage *a, *b, *c;
    int ka = tdStageTextK(0xAA - 1), kp = tdStageTextK(0xB8 - 1);

    mod("tm");
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -rf '%s/tm/stages'", root);
        if (system(cmd) != 0) abort();
    }
    put("tm/text/eng/stages.json",
        "{\"format\": \"stage-text-v1\", \"texts\": {\"yard-area\": \"Training Field\", \"yard-place\": \"Lower Floor\", \"other-place\": \"Upper Floor\"}}");
    put("tm/text/es-419/stages.json",
        "{\"format\": \"stage-text-v1\", \"texts\": {\"yard-area\": \"Campo de Entrenamiento\", \"yard-place\": \"Planta Baja\"}}");
    snprintf(json, sizeof json, "%s, \"banner\": {\"area\": \"tm:yard-area\", \"place\": \"tm:yard-place\"}}", kHead);
    plain("yard", json);
    snprintf(json, sizeof json, "%s, \"banner\": {\"area\": \"tm:yard-area\", \"place\": \"tm:other-place\"}}", kHead);
    plain("other", json);
    snprintf(json, sizeof json, "%s}", kHead);
    plain("plain", json);
    snprintf(json, sizeof json, "%s, \"banner\": {\"area\": \"tm:yard-area\", \"place\": \"tm:missing\"}}", kHead);
    plain("notext", json);
    snprintf(json, sizeof json, "%s, \"banner\": {\"area\": \"tm:yard-area\"}}", kHead);
    plain("noplace", json);

    memset(sChanged, 0, sizeof sChanged);
    logBegin(logPath);
    hostFill(&host);
    host.textFirst = hostFirst;
    host.textChanged = hostChanged;
    pfsInit(NULL, 100);
    pfsClearVirtualFiles();
    msReset();
    nsReset();
    CHECK(modsInit(root, "tm") >= 0);
    nsScan(&host);
    msSeal();
    smLoad(&host);
    nsInstall();
    log = logEnd(logPath);
    if (getenv("NST_DEBUG")) fputs(log, stdout);
    a = msByKey("tm:yard");
    b = msByKey("tm:other");
    c = msByKey("tm:plain");
    CHECK(msByKey("tm:noplace") == NULL);
    CHECK(strstr(log, "noplace/stage.json rejected: /banner: \"banner\" needs \"area\" and \"place\"") != NULL);
    CHECK(strstr(log, "stage tm:notext: the banner's place text \"tm:missing\" is not a line of any mod's text/eng/stages.json: no banner") != NULL);
    CHECK(ka >= 0 && kp >= 0 && ka != kp);
    CHECK(a != NULL && b != NULL && c != NULL && msByKey("tm:notext") != NULL);
    if (a && b && c) {
        /* the entries are the file's first one + the slot of the text: the big line is shared (one entry), the places have one each, in the order the stages are */
        CHECK(a->bannerAreaEntry == hostFirst(ka) && b->bannerAreaEntry == a->bannerAreaEntry);
        CHECK(a->bannerPlaceEntry != b->bannerPlaceEntry && a->bannerPlaceEntry >= hostFirst(kp) && a->bannerPlaceEntry <= hostFirst(kp) + 1 &&
              b->bannerPlaceEntry >= hostFirst(kp) && b->bannerPlaceEntry <= hostFirst(kp) + 1);
        CHECK(c->bannerAreaEntry == 0 && c->bannerPlaceEntry == 0 && msByKey("tm:notext")->bannerAreaEntry == 0 && msByKey("tm:notext")->bannerPlaceEntry == 0);
        CHECK(smTextCount(ka) == 1 && smTextCount(kp) == 2);
        CHECK(!strcmp(smTextOf(ka, 0, "eng"), "Training Field") && !strcmp(smTextOf(ka, 0, "es-419"), "Campo de Entrenamiento"));
        CHECK(!strcmp(smTextOf(kp, a->bannerPlaceEntry - hostFirst(kp), "eng"), "Lower Floor") && !strcmp(smTextOf(kp, a->bannerPlaceEntry - hostFirst(kp), "es-419"), "Planta Baja"));
        CHECK(!strcmp(smTextOf(kp, b->bannerPlaceEntry - hostFirst(kp), "es-419"), "Upper Floor")); /* a language without the line shows English */
        CHECK(sChanged[ka] >= 1 && sChanged[kp] >= 1); /* the text layer was told to serve the two files again */
    }
    free(log);
    msReset();
    nsReset();
    smUnload();
    pfsClearVirtualFiles();
}

static void testChecks(const char *logPath) {
    SmHost host;
    char *log;
    char json[2200];
    MsStage *a, *z;
    int modeA, modeZ, numZ;

    mod("tm");
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -rf '%s/tm/stages'", root);
        if (system(cmd) != 0) abort();
    }
    /* "aaa" is refused by the scan (its trigger layer names a slot it does not have: the core's check) and never registered; "bbb" has an exit to it and is refused
       after the seal by smLoad, keeping its mode; "mid" (an area cell with no battle entry) is refused by the scan; "zzy" and "zzz" stand */
    put("tm/stages/aaa/stage.json", kGood);
    maps("tm/stages/aaa", 256, 256, ruleFloor, ruleTrigBad, ruleArea);
    snprintf(json, sizeof json, "%s, \"slots\": [{\"id\": \"go\", \"stage\": \"tm:aaa\", \"x\": 5, \"y\": 6, \"dir\": 0}]}", kHead);
    put("tm/stages/bbb/stage.json", json);
    maps("tm/stages/bbb", 256, 256, ruleFloor, ruleTrig, NULL);
    put("tm/stages/mid/stage.json", kGood);
    maps("tm/stages/mid", 256, 256, ruleFloor, ruleTrig, ruleAreaBad); /* area 2, one battle area */
    snprintf(json, sizeof json, "%s}", kHead);
    put("tm/stages/zzz/stage.json", json);
    maps("tm/stages/zzz", 256, 256, ruleFloor, NULL, NULL);
    put("tm/stages/zzy/stage.json", json);
    maps("tm/stages/zzy", 256, 256, ruleFloor, ruleZero, NULL);

    logBegin(logPath);
    load("tm", &host);
    log = logEnd(logPath);
    if (getenv("NST_DEBUG")) fputs(log, stdout);
    CHECK(strstr(log, "aaa/triggers.png rejected: a cell names the slot 1") != NULL);
    CHECK(strstr(log, "bbb/stage.json rejected: slot 0: there is no stage \"tm:aaa\"") != NULL);
    CHECK(strstr(log, "mid/areas.png rejected: a cell holds the area 2") != NULL);
    free(log);
    /* the modes were given out before smLoad: bbb 0x300, zzy 0x301, zzz 0x302; bbb, refused after that, keeps its number */
    a = msAt(0);
    z = msByKey("tm:zzz");
    modeA = a ? a->mode : 0;
    modeZ = z ? z->mode : 0;
    numZ = msNumberOfKey("tm:zzz");
    CHECK(msCount() == 3 && a != NULL && a->refused && modeA == 0x300);
    CHECK(msByKey("tm:aaa") == NULL && msModeOfKey("tm:aaa") == -1 && msNumberOfKey("tm:aaa") == -1 && msByKey("tm:mid") == NULL);
    CHECK(msByMode(0x300) == NULL && msByKey("tm:bbb") == NULL && msModeOfKey("tm:bbb") == -1); /* refused: it stops being found, its mode stays taken */
    CHECK(z != NULL && modeZ == 0x302 && numZ == MS_NUMBER_BASE + 2 && msByMode(0x302) == z && msKeyOfNumber(numZ) != NULL);
    CHECK(z != NULL && z->layerFile > 0 && z->packFile > 0);
    CHECK(msByKey("tm:zzy") != NULL && msByKey("tm:zzy")->mode == 0x301);
    CHECK(!smHasPatches(MS_NUMBER_BASE) && smHasPatches(MS_NUMBER_BASE + 1) && smPatchCount() == 2 && smHasPatches(numZ)); /* the two that stand keep their (empty) file */
    msReset();
    nsReset();
    smUnload();
    pfsClearVirtualFiles();
}


/* ADR-019 section 3: a stage that borrows the background and the objects' sheet of an original. The loader finds the game's own numbers in the exported data
   (<data>/stages/s330/stage.json), builds the StageTile table of the "objects" (values, defaults and the end marker) and never needs a background.png. */
static void noBackground(const char *dir) {
    char cmd[1500];

    snprintf(cmd, sizeof cmd, "rm -f '%s/%s/background.png'", root, dir);
    if (system(cmd) != 0) abort();
}

static void testBorrow(const char *logPath) {
    SmHost host;
    char *log, json[2400];
    MsStage *s;
    const MsTile *t;
    char dataDir[1300];

    CHECK(sizeof(MsTile) == 18); /* the game's StageTile (include/field/field_map.h) */
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -rf '%s/tm'", root);
        if (system(cmd) != 0) abort();
    }
    mod("tm");
    snprintf(dataDir, sizeof dataDir, "%s/.data", root);
    put(".data/stages/s330/stage.json", "{\"format\": \"stage-v1\", \"stage\": 330, \"mapFile\": 702, \"sheetEntry\": 54067201, \"imageEntry\": 65536, \"imageFile\": 808}\n");
    assetSetData(dataDir);
    snprintf(json, sizeof json,
             "{\"format\": \"stage-v2\", \"background\": {\"stage\": 330}, \"objectSheet\": 330,\n"
             " \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128, \"dir\": 3}],\n"
             " \"hiddenSpots\": {\"add\": [{\"x\": 40, \"y\": 50}]},\n"
             " \"objects\": [{\"id\": \"obj-0\", \"x\": 100, \"y\": 120, \"frame\": 6, \"depth\": 2},\n"
             "   {\"id\": \"obj-1\", \"x\": 200, \"y\": 210, \"frame\": 9, \"anim\": 2, \"margin\": 7, \"clutRow\": 3, \"sortY\": 205, \"visible\": 0, \"cycle\": 1, \"cycleFirst\": 1, \"cycleLast\": 4, \"cycleDelay\": 5}]}\n");
    put("tm/stages/park/stage.json", json);
    maps("tm/stages/park", 256, 256, ruleFloor, NULL, NULL);
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -f '%s/tm/stages/park/background.png'", root); /* the stage ships no picture */
        if (system(cmd) != 0) abort();
    }
    /* the refusals: objects without a sheet, a sheet on an object, a picture and a reference, a stage the game does not have */
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"background\": {\"stage\": 330},\n \"objects\": [{\"id\": \"o\", \"x\": 1, \"y\": 1, \"frame\": 1}]}\n");
    put("tm/stages/nosheet/stage.json", json);
    maps("tm/stages/nosheet", 256, 256, ruleFloor, NULL, NULL);
    noBackground("tm/stages/nosheet");
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"background\": {\"stage\": 330}, \"objectSheet\": 330,\n \"objects\": [{\"id\": \"o\", \"x\": 1, \"y\": 1, \"frame\": 1, \"sheet\": 0}]}\n");
    put("tm/stages/persheet/stage.json", json);
    maps("tm/stages/persheet", 256, 256, ruleFloor, NULL, NULL);
    noBackground("tm/stages/persheet");
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"background\": {\"stage\": 330}}\n");
    put("tm/stages/both/stage.json", json);
    maps("tm/stages/both", 256, 256, ruleFloor, NULL, NULL); /* writes background.png too */
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"background\": {\"stage\": 777}}\n");
    put("tm/stages/gone/stage.json", json);
    maps("tm/stages/gone", 256, 256, ruleFloor, NULL, NULL);
    {
        char cmd[1500];

        snprintf(cmd, sizeof cmd, "rm -f '%s/tm/stages/gone/background.png'", root);
        if (system(cmd) != 0) abort();
    }
    /* ADR-021: parts of an original's background over the stage's own picture (its PACK is the stage's own, not the original's), a stage whose objects name two sheets (its own
       sprite sheet, an image archive) and one whose parts leave the map */
    {
        uint8_t *src = plane(256, 256, ruleBack);

        png(".data/stages/s330/background.png", src, 256, 256, 4, 0);
        free(src);
    }
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"backgroundParts\": [{\"stage\": 330, \"from\": [0, 0, 64, 64], \"to\": [64, 64]}]}\n");
    put("tm/stages/parts/stage.json", json);
    maps("tm/stages/parts", 256, 256, ruleFloor, NULL, NULL);
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"background\": {\"stage\": 330}, \"objectSheet\": 330,\n"
             " \"backgroundParts\": [{\"stage\": 331, \"from\": [0, 0, 8, 8], \"to\": [0, 0]}],\n"
             " \"objects\": [{\"id\": \"a\", \"x\": 1, \"y\": 1, \"frame\": 1}, {\"id\": \"b\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 331}]}\n");
    put("tm/stages/mixed/stage.json", json);
    maps("tm/stages/mixed", 256, 256, ruleFloor, NULL, NULL);
    noBackground("tm/stages/mixed");
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"backgroundParts\": [{\"stage\": 330, \"from\": [0, 0, 64, 64], \"to\": [200, 64]}]}\n");
    put("tm/stages/outside/stage.json", json);
    maps("tm/stages/outside", 256, 256, ruleFloor, NULL, NULL);
    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 128, \"y\": 128}], \"backgroundParts\": [{\"stage\": 330, \"from\": [200, 0, 64, 64], \"to\": [0, 0]}]}\n");
    put("tm/stages/pastsource/stage.json", json);
    maps("tm/stages/pastsource", 256, 256, ruleFloor, NULL, NULL);
    logBegin(logPath);
    load("tm", &host);
    log = logEnd(logPath);
    CHECK(strstr(log, "outside/stage.json rejected: /backgroundParts/0: the part ends at (264, 128), outside the map (256 x 256)") != NULL);
    CHECK(strstr(log, "pastsource/stage.json rejected: /backgroundParts/0: the rectangle [200, 0, 64, 64] reaches outside the picture of the stage 330 (256 x 256)") != NULL);
    CHECK(strstr(log, "the sheet 330: its exported objects (stages/s<nnn>/objects/objects.json) are not in your data") != NULL);
    CHECK(strstr(log, "mixed") == NULL || strstr(log, "mixed/stage.json rejected") == NULL);
    CHECK(strstr(log, "nosheet/stage.json rejected: /objectSheet: the stage has objects") != NULL);
    CHECK(strstr(log, "persheet/stage.json rejected: /objects/0/sheet: \"sheet\" must be the number of the original stage") != NULL);
    CHECK(strstr(log, "both/stage.json rejected: /background: give background.png or a \"background\"") != NULL);
    CHECK(strstr(log, "gone/stage.json rejected: \"background\" and \"objectSheet\" must name a stage of the game") != NULL);
    CHECK(strstr(log, "park") == NULL || strstr(log, "park/stage.json rejected") == NULL);
    free(log);
    CHECK(msCount() == 3); /* park, parts, mixed */
    s = msByKey("tm:parts");
    CHECK(s != NULL && s->bgStage == 0 && s->sheetStage == 0 && s->packFile > 0 && s->packFile != 702 && s->imageFile == 0); /* its own PACK: the part is drawn into it */
    s = msByKey("tm:mixed");
    CHECK(s != NULL && s->bgStage == 0 && s->sheetStage == 0 && s->packFile > 0 && s->imageFile > 0); /* two sheets: its own sheet (TMPK entry 0) and image archive */
    s = msByKey("tm:park");
    CHECK(s != NULL && s->bgStage == 330 && s->sheetStage == 330);
    if (s) {
        CHECK(s->packFile == 702 && s->sheetRef == 54067201); /* the original's own files, not virtual ones */
        CHECK(s->imageFile == 808 && s->imageEntry == 65536); /* the objects' pixels and CLUT rows: the original's image archives, or the frames draw black */
        CHECK(s->layerFile > 0 && s->layerFile != 702);
        t = (const MsTile *)s->objects;
        CHECK(t != NULL);
        if (t) {
            CHECK(t[0].x == 100 && t[0].y == 120 && t[0].frame == 6 && t[0].depth == 2 && t[0].anim == 0 && t[0].margin == 100 && t[0].visible == 1 && t[0].clutRow == 0 && t[0].sortY == 0);
            CHECK(t[1].x == 200 && t[1].y == 210 && t[1].frame == 9 && t[1].anim == 2 && t[1].margin == 7 && t[1].clutRow == 3 && t[1].sortY == 205 && t[1].visible == 0);
            CHECK(t[1].cycle == 1 && t[1].cycleFirst == 1 && t[1].cycleLast == 4 && t[1].cycleDelay == 5);
            CHECK(t[2].margin == 0 && t[2].y == 0 && t[2].x == 0 && t[2].frame == 0); /* the end of the table the game reads up to */
        }
    }
    msReset();
    nsReset();
    smUnload();
    pfsClearVirtualFiles();
    assetSetData(NULL);
}

int main(void) {
    char tmpl[] = "/tmp/newstagetest.XXXXXX";
    char *base = getenv("TMPDIR");
    char *dir;
    char logPath[1300];

    if (base && *base) {
        snprintf(root, sizeof root, "%s/newstagetest.XXXXXX", base);
        dir = mkdtemp(root);
    } else {
        dir = mkdtemp(tmpl);
        if (dir) snprintf(root, sizeof root, "%s", dir);
    }
    if (!dir) {
        fprintf(stdout, "newstagetest: no scratch folder\n");
        return 2;
    }
    snprintf(logPath, sizeof logPath, "%s/.log", root);
    testStage(logPath);
    testRefusals(logPath);
    testChecks(logPath);
    testBanner(logPath);
    testBorrow(logPath);
    {
        char cmd[1100];

        snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
        if (system(cmd) != 0) fprintf(stdout, "newstagetest: could not remove %s\n", root);
    }
    fprintf(stdout, failures ? "newstagetest: %d check(s) FAILED\n" : "newstagetest: ok\n", failures);
    return failures ? 1 : 0;
}
