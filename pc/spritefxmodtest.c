/*
 * spritefxmodtest: the 2D effects a mod brings (shim/sprite_fx_mod.c, W37f). The format (parse, write, the refusals), the build (frames packed in the 256x256 page with their palettes, the
 * sheet, the TIM and the animation in the layouts the game's path reads: checked by drawing them with sprite_fx.c, which follows that path), and the registry (the folders of a mod, ids that
 * stay, the names a script file says). Pictures are made here: no game data.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core/png_write.h"
#include "shim/mods.h"
#include "shim/script_json.h"
#include "shim/sprite_fx.h"
#include "shim/sprite_fx_mod.h"
#include "shim/sprite_fx_hook.h"

static int failures;
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                 \
            failures++;                                                         \
        }                                                                       \
    } while (0)

/* a w x h picture of palette entry `ci` (palette: 0 transparent, 1 red, 2 green, 3 blue, ...) */
static SfxmPicture solid(int w, int h, int ci) {
    SfxmPicture p;
    int i;

    memset(&p, 0, sizeof p);
    p.w = w;
    p.h = h;
    p.idx = malloc((size_t)w * (size_t)h);
    memset(p.idx, ci, (size_t)w * (size_t)h);
    p.nPal = 20;
    for (i = 0; i < 256; i++) p.alpha[i] = 255;
    p.alpha[0] = 0;
    p.rgb[3] = 248; /* 1 red */
    p.rgb[7] = 248; /* 2 green */
    p.rgb[11] = 248; /* 3 blue */
    for (i = 4; i < 20; i++) p.rgb[i * 3] = (uint8_t)(i * 10), p.rgb[i * 3 + 1] = (uint8_t)(i * 5 + 50), p.rgb[i * 3 + 2] = 100;
    return p;
}

static const SfxmBuilt *gBuilt;
static unsigned char *serve(void *ud, int file, size_t *len) {
    unsigned char *c;

    (void)ud;
    if (file != 1) return NULL;
    c = malloc(gBuilt->fileLen);
    memcpy(c, gBuilt->file, gBuilt->fileLen);
    *len = gBuilt->fileLen;
    return c;
}

static int count(const uint8_t *rgba, int w, int h, int *r, int *g, int *b) {
    int i, n = 0;

    *r = *g = *b = 0;
    for (i = 0; i < w * h; i++)
        if (rgba[i * 4 + 3] != 0) {
            n++;
            *r += rgba[i * 4];
            *g += rgba[i * 4 + 1];
            *b += rgba[i * 4 + 2];
        }
    return n;
}

static void testFormat(void) {
    static const char good[] = "{\"format\": \"sprite-effect-v1\", \"replaces\": 33, \"frames\": [{\"image\": \"a.png\", \"ticks\": 3, \"offset\": [4, -5], \"scale\": [150, 200], \"blend\": \"add\"}, {\"image\": \"frames/b.png\"}]}";
    SfxmSpec s, s2;
    char why[200], *json = NULL;
    size_t len = 0;

    CHECK(sfxmSpecParse((const uint8_t *)good, strlen(good), &s, why, sizeof why) == 0);
    CHECK(s.replaces == 33 && s.nframes == 2);
    CHECK(s.frames[0].ticks == 3 && s.frames[0].offX == 4 && s.frames[0].offY == -5 && s.frames[0].scaleX == 150 && s.frames[0].scaleY == 200 && s.frames[0].blend == 1);
    CHECK(s.frames[1].ticks == 1 && s.frames[1].scaleX == 100 && s.frames[1].blend == -1); /* the defaults */
    CHECK(sfxmSpecToJson(&s, &json, &len) == 0);
    CHECK(sfxmSpecParse((const uint8_t *)json, len, &s2, why, sizeof why) == 0);
    CHECK(s2.nframes == 2 && s2.replaces == 33 && strcmp(s2.frames[1].image, "frames/b.png") == 0 && s2.frames[0].blend == 1 && s2.frames[0].scaleY == 200);
    free(json);
    {
        static const char *const bad[] = {
            "{\"format\": \"sprite-effect-v2\", \"frames\": [{\"image\": \"a.png\"}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": []}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"ticks\": 3}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"../a.png\"}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"a.png\", \"ticks\": 0}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"a.png\", \"scale\": [0, 100]}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"a.png\", \"blend\": \"glow\"}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"a.png\", \"colour\": 1}]}",
            "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"a.png\"}], \"loop\": true}",
        };
        size_t i;

        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            why[0] = '\0';
            CHECK(sfxmSpecParse((const uint8_t *)bad[i], strlen(bad[i]), &s, why, sizeof why) != 0 && why[0] != '\0');
        }
    }
}

static void testBuild(void) {
    SfxmSpec spec;
    SfxmPicture pics[3];
    SfxmBuilt b;
    char why[300];
    SfxTables t;
    SfxEntry entries[2];
    SfxSheet sheets[1];
    SfxIo io;
    SfxFx *fx;
    uint8_t *rgba = malloc(64 * 64 * 4);
    int r, g, bl, n;

    memset(&spec, 0, sizeof spec);
    spec.replaces = -1;
    spec.nframes = 3;
    strcpy(spec.frames[0].image, "a.png"), spec.frames[0].ticks = 5, spec.frames[0].scaleX = spec.frames[0].scaleY = 100, spec.frames[0].blend = -1;
    strcpy(spec.frames[1].image, "b.png"), spec.frames[1].ticks = 4, spec.frames[1].scaleX = spec.frames[1].scaleY = 200, spec.frames[1].offX = 6, spec.frames[1].offY = -3, spec.frames[1].blend = -1;
    strcpy(spec.frames[2].image, "c.png"), spec.frames[2].ticks = 2, spec.frames[2].scaleX = spec.frames[2].scaleY = 100, spec.frames[2].blend = 0;
    pics[0] = solid(8, 8, 1); /* red */
    pics[1] = solid(4, 6, 2); /* green, drawn at twice the size and moved */
    pics[2] = solid(10, 10, 3); /* blue, semi-transparent */
    CHECK(sfxmBuild(&spec, pics, &b, why, sizeof why) == 0);
    CHECK(b.ticks == 11);
    CHECK(b.atlasRows == 10 && b.rows == 11); /* three pictures side by side, the tallest 10 rows, and one row of palettes */
    CHECK(b.fileLen > 0);
    /* the game's reader draws it: the files are found by number, the page goes at (896, 256) */
    gBuilt = &b;
    io.file = serve;
    io.ud = NULL;
    sheets[0].images = 1 << 16 | SFXM_ENTRY_IMAGES;
    sheets[0].sheet = 1 << 16 | SFXM_ENTRY_SHEET;
    sheets[0].texX = SFXM_TEX_X;
    sheets[0].texY = SFXM_TEX_Y;
    entries[0].id = 3000, entries[0].sheet = 0, entries[0].file = 1 << 16 | SFXM_ENTRY_ANIMS;
    entries[1].id = -1;
    t.effects = entries;
    t.sheets = sheets;
    t.nSheets = 1;
    t.preloads = NULL;
    t.nPreloads = 0;
    if (sfxOpen(&t, &io, 3000, &fx, why, sizeof why) != 0) {
        printf("FAIL sfxOpen: %s\n", why);
        return;
    }
    CHECK(sfxTicks(fx) == 11 && sfxAnimCount(fx) == 1 && sfxSheetFrames(fx) == 3);
    n = sfxRender(fx, 0, 64, 64, 32, 32, rgba);
    CHECK(count(rgba, 64, 64, &r, &g, &bl) == 64 && n == 64); /* frame 1: an 8x8 red square, centred */
    CHECK(r / 64 >= 240 && g / 64 < 8 && bl / 64 < 8);
    CHECK(rgba[(32 * 64 + 32) * 4 + 3] != 0 && rgba[(27 * 64 + 27) * 4 + 3] == 0); /* the centre is red, (27,27) is outside (28..35) */
    CHECK(rgba[(28 * 64 + 28) * 4] > 200 && rgba[(35 * 64 + 35) * 4] > 200 && rgba[(36 * 64 + 36) * 4 + 3] == 0);
    n = sfxRender(fx, 7, 64, 64, 32, 32, rgba); /* frame 2: 4x6 at twice the size = 8x12, offset (6, -3) */
    CHECK(n == 96);
    count(rgba, 64, 64, &r, &g, &bl);
    CHECK(g / n >= 240 && r / n < 8 && bl / n < 8);
    CHECK(rgba[(32 - 3 + 0) * 64 * 4 + (32 + 6 - 4) * 4 + 3] != 0); /* its left edge is x 34, its top y 23 */
    CHECK(rgba[(22 * 64 + 40) * 4 + 3] == 0 && rgba[(23 * 64 + 34) * 4 + 3] != 0);
    n = sfxRender(fx, 10, 64, 64, 32, 32, rgba); /* frame 3: blue 10x10 and semi-transparent (alpha 128: the half blend) */
    CHECK(n == 100 && rgba[(32 * 64 + 32) * 4 + 3] == 128 && rgba[(32 * 64 + 32) * 4 + 2] > 200);
    CHECK((sfxApprox(fx) & SFX_APPROX_BLEND) != 0);
    sfxClose(fx);
    free(rgba);
    sfxmBuiltFree(&b);
    /* the refusals */
    {
        SfxmPicture many = solid(4, 4, 0);
        int i;

        for (i = 0; i < 16; i++) many.idx[i] = (uint8_t)(i + 1); /* 16 colours used */
        spec.nframes = 1;
        CHECK(sfxmBuild(&spec, &many, &b, why, sizeof why) != 0 && strstr(why, "more than 15 colours") != NULL);
        sfxmPictureFree(&many);
        many = solid(300, 4, 1);
        CHECK(sfxmBuild(&spec, &many, &b, why, sizeof why) != 0 && strstr(why, "at most 256") != NULL);
        sfxmPictureFree(&many);
        /* 30 frames of 100x100: two to a shelf, 15 shelves of 100 rows = 1500 rows */
        {
            SfxmPicture big[30];
            SfxmSpec s30 = spec;

            s30.nframes = 30;
            for (i = 0; i < 30; i++) big[i] = solid(100, 100, 1), strcpy(s30.frames[i].image, "x.png"), s30.frames[i].ticks = 1, s30.frames[i].scaleX = s30.frames[i].scaleY = 100, s30.frames[i].blend = -1;
            CHECK(sfxmBuild(&s30, big, &b, why, sizeof why) != 0 && strstr(why, "do not fit") != NULL);
            for (i = 0; i < 30; i++) sfxmPictureFree(&big[i]);
        }
    }
    sfxmPictureFree(&pics[0]);
    sfxmPictureFree(&pics[1]);
    sfxmPictureFree(&pics[2]);
}

static char gRoot[700];

static void putBytes(const char *rel, const uint8_t *data, size_t len) {
    char path[900], cmd[1000], *slash;
    FILE *f;

    snprintf(path, sizeof path, "%s/%s", gRoot, rel);
    snprintf(cmd, sizeof cmd, "mkdir -p '%s'", path);
    slash = strrchr(cmd, '/');
    *slash = '\'';
    slash[1] = 0;
    if (system(cmd)) {}
    f = fopen(path, "wb");
    if (f) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

static void putText(const char *rel, const char *text) { putBytes(rel, (const uint8_t *)text, strlen(text)); }

/* an indexed PNG of a w x h square of palette entry `ci` (0 transparent) */
static void putPng(const char *rel, int w, int h, int ci, int r, int g, int b) {
    uint8_t px[1024], rgb[6] = {0, 0, 0, 0, 0, 0}, alpha[1] = {0}, *png = NULL;
    size_t len = 0;

    memset(px, ci, sizeof px);
    rgb[3] = (uint8_t)r, rgb[4] = (uint8_t)g, rgb[5] = (uint8_t)b;
    if (pngWriteIndexed(px, w, h, 4, rgb, 2, alpha, 1, &png, &len) == 0) putBytes(rel, png, len);
    free(png);
}

static void testRegistry(void) {
    char root[800], rowsJson[600];
    ScriptRows rows;
    ScriptNames names;
    char why[200], *json = NULL;
    size_t len = 0;
    int id;

    snprintf(root, sizeof root, "%s/mods", gRoot);
    putText("mods/alpha/mod.json", "{\"format\":\"mod-v1\",\"name\":\"alpha\",\"version\":\"1.0\",\"kind\":\"content\"}");
    putText("mods/alpha/effects/spark/effect.json", "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"f0.png\", \"ticks\": 4}, {\"image\": \"f1.png\", \"ticks\": 4, \"scale\": [200, 200]}]}");
    putPng("mods/alpha/effects/spark/f0.png", 12, 12, 1, 255, 80, 0);
    putPng("mods/alpha/effects/spark/f1.png", 12, 12, 1, 255, 220, 0);
    putText("mods/alpha/effects/hit/effect.json", "{\"format\": \"sprite-effect-v1\", \"replaces\": 33, \"frames\": [{\"image\": \"h.png\", \"ticks\": 6}]}");
    putPng("mods/alpha/effects/hit/h.png", 16, 16, 1, 0, 200, 255);
    putText("mods/alpha/effects/broken/effect.json", "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"missing.png\"}]}");
    putText("mods/beta/mod.json", "{\"format\":\"mod-v1\",\"name\":\"beta\",\"version\":\"1.0\",\"kind\":\"assets\"}");
    putText("mods/beta/effects/ignored/effect.json", "{}");
    modsInit(root, NULL);
    CHECK(sfxmLoad() == 2); /* spark and hit; broken is rejected (logged), an assets mod is not read */
    CHECK(sfxmCount() == 2);
    id = sfxmIdOfName("alpha:spark");
    CHECK(id == SFXM_FIRST_ID);
    CHECK(sfxmIdOfName("alpha:hit") == -1 && sfxmFind(33) != NULL && strcmp(sfxmFind(33)->name, "hit") == 0);
    CHECK(sfxmNameOfId(id) != NULL && strcmp(sfxmNameOfId(id), "alpha:spark") == 0 && sfxmNameOfId(33) == NULL);
    CHECK(sfxmFind(id)->built.ticks == 8);
    /* a script file says the name, and the loader turns it into the id; written back it says the name again */
    sfxmInstallNames();
    snprintf(rowsJson, sizeof rowsJson, "{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"load_effect\", \"effect\": \"alpha:spark\"}, {\"do\": \"effect\", \"effect\": \"alpha:spark\", \"at\": [0, 0, 100]}, {\"do\": \"effect\", \"effect\": 33, \"at\": [0, 0, 0]}, {\"do\": \"end\"}]}");
    CHECK(scriptRowsFromJson((const unsigned char *)rowsJson, strlen(rowsJson), &rows, why, sizeof why) == 0);
    CHECK(rows.n == 4 && rows.r[0].v[0] == id && rows.r[1].v[0] == id && rows.r[2].v[0] == 33);
    CHECK(scriptRowsToJson(&rows, &json, &len) == 0 && strstr(json, "\"effect\": \"alpha:spark\"") != NULL && strstr(json, "\"effect\": 33") != NULL);
    free(json);
    scriptRowsFree(&rows);
    snprintf(rowsJson, sizeof rowsJson, "{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"effect\", \"effect\": \"alpha:nothing\", \"at\": [0, 0, 0]}, {\"do\": \"end\"}]}");
    CHECK(scriptRowsFromJson((const unsigned char *)rowsJson, strlen(rowsJson), &rows, why, sizeof why) != 0 && strstr(why, "\"effect\"") != NULL);
    /* without the names a name is not a number */
    memset(&names, 0, sizeof names);
    scriptJsonSetNames(&names);
    snprintf(rowsJson, sizeof rowsJson, "{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"effect\", \"effect\": \"alpha:spark\", \"at\": [0, 0, 0]}, {\"do\": \"end\"}]}");
    CHECK(scriptRowsFromJson((const unsigned char *)rowsJson, strlen(rowsJson), &rows, why, sizeof why) != 0);
    sfxmInstallNames();
    /* a new effect appears and the ids of the others stay (the Studio adds effects while it runs) */
    putText("mods/alpha/effects/aaa-first/effect.json", "{\"format\": \"sprite-effect-v1\", \"frames\": [{\"image\": \"f.png\"}]}");
    putPng("mods/alpha/effects/aaa-first/f.png", 8, 8, 1, 1, 2, 3);
    CHECK(sfxmLoad() == 3);
    CHECK(sfxmIdOfName("alpha:spark") == id && sfxmIdOfName("alpha:aaa-first") == id + 1);
    /* the preview's tables hold the game's entries and the mods' */
    {
        SfxEntry base[2] = {{5, 0, 0x100000}, {-1, 0, 0}};
        SfxSheet sh[1] = {{0, 0, 320, 256}};
        SfxTables game = {base, sh, 1, NULL, 0};
        const SfxTables *t = sfxmTables(&game);
        SfxFx *fx = NULL;
        SfxIo none = {NULL, NULL};

        CHECK(t != NULL && t->nSheets == 4);
        CHECK(sfxOpen(t, sfxmIo(&none), id, &fx, why, sizeof why) == 0 && sfxTicks(fx) == 8 && sfxSheetFrames(fx) == 2);
        sfxClose(fx);
        CHECK(sfxOpen(t, sfxmIo(&none), 33, &fx, why, sizeof why) == 0 && sfxTicks(fx) == 6); /* a replacement, found after the game's */
        sfxClose(fx);
    }
    sfxmReset();
    CHECK(sfxmCount() == 0);
}

/* The hooks (shim/sprite_fx_hook.c) are linked as the game links them: the game's two functions they stand in front of are stand-ins here that answer from the id alone and count their calls
   (the game's headers clash with libc here, so the types are the same layouts under local names) */
typedef struct { int x, y; } TVec2;
typedef struct { short vx, vy, vz, pad; } TSvec;
typedef struct { short id, sheet; int file; } TSpriteEntry;
typedef struct { char head[0x50]; int effect, sheet, file; TSvec pos; int count; } TSpriteEffect;

TSpriteEntry FIGHTSTG_spriteEffects[] = {{7, 0, 0}, {-1, 0, 0}};
char FILE_CACHE[0x1000];
void *FIGHTSTG_createSpriteAnim(void *data, void *pos, int sheet, void *texPos, int layerId) { return NULL; }
int emodLoad(void) { return 0; }
int emodHookInstall(void) { return 0; }
void emodInstallNames(void) {}

static int gRealFind, gRealStart;
static TSpriteEffect gFakeTask[4];

int __real_FIGHTSTG_findEffectSheet(int effect, int *images, int *sheet, TVec2 *texPos) {
    gRealFind++;
    *images = effect * 3 + 1;
    *sheet = effect * 5 + 2;
    texPos->x = (short)(effect + 11);
    texPos->y = (short)(effect + 13);
    return effect & 1;
}

TSpriteEffect *__real_FIGHTSTG_startSpriteEffect(int effect, const TSvec *pos) {
    gRealStart++;
    gFakeTask[effect & 3].effect = effect;
    gFakeTask[effect & 3].pos = *pos;
    return &gFakeTask[effect & 3];
}

int __wrap_FIGHTSTG_findEffectSheet(int effect, int *images, int *sheet, TVec2 *texPos);
TSpriteEffect *__wrap_FIGHTSTG_startSpriteEffect(int effect, const TSvec *pos);

/* W37 L259 probe: with the hook installed and no mod effect, the wrapped functions behave as the game's own for every id the game has (0..4000) and a few beyond. */
static void testHookPassesThrough(void) {
    int effect;

    sfxmReset();
    CHECK(sfxHookInstall() == 0);
    for (effect = 0; effect <= 4000; effect++) {
        int wi = -1, ws = -1, ri = -2, rs = -2;
        TVec2 wt = {-1, -1}, rt = {-2, -2};
        const TSvec pos = {(short)effect, 2, 3, 0};
        const int callsBefore = gRealFind, startsBefore = gRealStart;
        int wr, rr;
        TSpriteEffect *wtask, *rtask;

        wr = __wrap_FIGHTSTG_findEffectSheet(effect, &wi, &ws, &wt);
        CHECK(gRealFind == callsBefore + 1);
        rr = __real_FIGHTSTG_findEffectSheet(effect, &ri, &rs, &rt);
        CHECK(wr == rr && wi == ri && ws == rs && wt.x == rt.x && wt.y == rt.y);
        wtask = __wrap_FIGHTSTG_startSpriteEffect(effect, &pos);
        CHECK(gRealStart == startsBefore + 1);
        rtask = __real_FIGHTSTG_startSpriteEffect(effect, &pos);
        CHECK(wtask == rtask && wtask->effect == effect && wtask->pos.vx == pos.vx);
    }
}

/* the first number of every row of the game's table `name` in the source file (the rows between its "= {" and "};"), for both versions; returns how many were read, -1 if the file or table is missing */
static int gameTableIds(const char *file, const char *name, long *ids, int max) {
    FILE *f = fopen(file, "rb");
    char line[300];
    int n = 0, in = 0;

    if (f == NULL) return -1;
    while (fgets(line, sizeof line, f) != NULL) {
        if (!in) {
            in = strstr(line, name) != NULL && strstr(line, "= {") != NULL;
            continue;
        }
        if (strstr(line, "};") != NULL) {
            in = 0;
            continue;
        }
        if (strchr(line, '{') != NULL && n < max) ids[n++] = strtol(strchr(line, '{') + 1, NULL, 0);
    }
    fclose(f);
    return n > 0 ? n : -1;
}

/* W37 L259 probe: no id the game's own table has is one a mod's effect can get (the game's are read from its source, both versions), so a mod's id can never shadow a game effect by accident */
static void testGameIdsBelowMods(const char *source) {
    static long ids[400];
    int i, n = gameTableIds(source, "FIGHTSTG_spriteEffects[]", ids, 400);

    CHECK(n > 20);
    for (i = 0; i < n; i++) CHECK(ids[i] < SFXM_FIRST_ID);
}

int main(int argc, char **argv) {
    char tmpl[800];
    const char *source = argc > 1 ? argv[1] : "../src/battle/battle_mode/sprite_effect.c";


    snprintf(tmpl, sizeof tmpl, "%s/sfxmod-XXXXXX", getenv("DW3_TEST_TMP") != NULL ? getenv("DW3_TEST_TMP") : "/tmp");
    if (mkdtemp(tmpl) == NULL) {
        printf("no scratch folder\n");
        return 1;
    }
    snprintf(gRoot, sizeof gRoot, "%s", tmpl);
    testFormat();
    testBuild();
    testRegistry();
    testHookPassesThrough();
    testGameIdsBelowMods(source);
    {
        char cmd[800];

        snprintf(cmd, sizeof cmd, "rm -rf '%s'", gRoot);
        if (system(cmd)) {}
    }
    if (failures == 0) printf("spritefxmodtest: ok\n");
    return failures != 0;
}
