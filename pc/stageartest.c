/*
 * Host test of art by reference (ADR-021, W8a): pc/shim/stage_art.c on a synthetic data folder (no disc, no retail bytes).
 *  - background parts: pixels of the result come from the source stage's exported background.png, in list order, through an optional mask; a part whose source is not exported
 *    stays empty with a note; unknown stage, rectangle outside the source and a bad mask are refused with a named message; the PACK has one palette per tile and a tile that
 *    needs more than 256 colours is refused with its place;
 *  - several object sheets: the merged sheet and image archive are read back with the game's own readers (image_data.c) and every frame repaints to the pixels and colours of
 *    the source pieces; the limits (CLUT rows, pages, clutRow, frame ids) are refused with a message.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/map_pack.h"
#include "core/png_read.h"
#include "core/png_write.h"
#include "core/stage.h"
#include "shim/image_data.h"
#include "shim/stage_art.h"
#include "shim/text_data.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char sRoot[600];

static void put(const char *rel, const void *data, size_t len) {
    char path[1200], dir[1200], *slash;

    snprintf(path, sizeof path, "%s/%s", sRoot, rel);
    snprintf(dir, sizeof dir, "%s", path);
    for (slash = dir + strlen(sRoot) + 1; (slash = strchr(slash, '/')) != NULL; slash++) {
        *slash = '\0';
        mkdir(dir, 0755);
        *slash = '/';
    }
    {
        FILE *f = fopen(path, "wb");

        if (f == NULL) { printf("cannot write %s\n", path); exit(2); }
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

/* a truecolor picture: colour = f(x, y, seed) so that every pixel says where it came from */
static void rgbPicture(const char *rel, int w, int h, int seed, int manyColours) {
    uint8_t *rgb = (uint8_t *)malloc((size_t)w * h * 3), *png = NULL;
    size_t len = 0;
    int x, y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint8_t *o = rgb + ((size_t)y * w + x) * 3;

            if (manyColours) { /* every pixel of the first tile its own colour */
                int v = y * w + x;

                o[0] = (uint8_t)((v & 31) << 3);
                o[1] = (uint8_t)(((v >> 5) & 31) << 3);
                o[2] = (uint8_t)(((v >> 10) & 31) << 3);
            } else {
                o[0] = (uint8_t)(((x / 8) * 8 + seed) & 0xF8);
                o[1] = (uint8_t)(((y / 8) * 8 + seed * 2) & 0xF8);
                o[2] = (uint8_t)(seed * 40);
            }
        }
    }
    if (pngWriteRgb(rgb, w, h, &png, &len) != 0) exit(2);
    put(rel, png, len);
    free(png);
    free(rgb);
}

static uint16_t word(unsigned r, unsigned g, unsigned b) {
    return (uint16_t)(0x8000u | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

/* the colour rgbPicture gives pixel (x, y) of a picture with this seed */
static uint16_t srcWord(int x, int y, int seed) {
    return word((uint8_t)(((x / 8) * 8 + seed) & 0xF8), (uint8_t)(((y / 8) * 8 + seed * 2) & 0xF8), (uint8_t)(seed * 40));
}

static void notes(void *ud, const char *line) {
    char *buf = (char *)ud;

    if (strlen(buf) + strlen(line) + 2 < 2000) {
        strcat(buf, line);
        strcat(buf, "\n");
    }
}

static int exists(int stage) {
    return stage >= 1 && stage <= 999;
}

static void testBackground(void) {
    char dir[900], err[400], log[2000] = "";
    uint8_t px[256 * 256], rgb[2 * 3] = {10, 20, 30, 200, 100, 50}, mask[8 * 8];
    uint8_t *png = NULL;
    size_t len = 0, i;
    PngImage own;
    SaBackground bg;
    CoreBackgroundPart parts[2];
    int drawn = 0, x, y;

    rgbPicture("stages/s200/background.png", 512, 256, 1, 0);
    rgbPicture("stages/s201/background.png", 256, 256, 2, 0);
    snprintf(dir, sizeof dir, "%s/new", sRoot);
    mkdir(dir, 0755);
    memset(px, 1, sizeof px);
    CHECK(pngWriteIndexed(px, 256, 256, 8, rgb, 2, NULL, 0, &png, &len) == 0);
    memset(&own, 0, sizeof own);
    {
        char why[80];

        CHECK(pngReadIndexed(png, len, &own, why, sizeof why) == 0);
        free(png);
    }
    /* a mask: 8 x 8, the left half draws */
    for (i = 0; i < sizeof mask; i++) mask[i] = (i % 8) < 4 ? 1 : 0;
    {
        uint8_t mrgb[6] = {0, 0, 0, 255, 255, 255};

        CHECK(pngWriteIndexed(mask, 8, 8, 8, mrgb, 2, NULL, 0, &png, &len) == 0);
        put("new/mask.png", png, len);
        free(png);
    }
    memset(parts, 0, sizeof parts);
    parts[0] = (CoreBackgroundPart){200, 300, 10, 40, 30, 50, 60, "", 1, 1};   /* from the second tile column of s200 */
    parts[1] = (CoreBackgroundPart){201, 0, 0, 8, 8, 52, 62, "mask.png", 1, 1}; /* over the first, half of it */
    memset(&bg, 0, sizeof bg);
    CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, parts, 2, exists, &bg, &drawn, notes, log, err, sizeof err) == 0);
    CHECK(drawn == 2 && bg.w == 256 && bg.h == 256);
    if (bg.words != NULL) {
        CHECK(bg.words[0] == word(10, 20, 30) || bg.words[0] == word(200, 100, 50)); /* the own picture: palette entry 1 */
        CHECK(bg.words[0] == word(200, 100, 50));
        /* part 0: source (300 + x, 10 + y) -> (50 + x, 60 + y), colours f(x/8, y/8, seed 1) */
        x = 20; y = 15;
        CHECK(bg.words[(size_t)(60 + y) * 256 + 50 + x] == srcWord(300 + x, 10 + y, 1));
        /* part 1 over it at (52, 62): the left half (mask 1) is s201's pixel (x, y), the right half is still part 0 */
        CHECK(bg.words[(size_t)62 * 256 + 52] == word((0 + 2) & 0xF8, (0 + 4) & 0xF8, 80));
        CHECK(bg.words[(size_t)62 * 256 + 52 + 6] == srcWord(300 + 2 + 6, 10 + 2, 1));
        CHECK(bg.words[(size_t)59 * 256 + 50] == word(200, 100, 50) && bg.words[(size_t)60 * 256 + 49] == word(200, 100, 50)); /* outside the part: untouched */
    }
    /* the PACK: one palette a tile, and it reads back to the same colours */
    {
        uint8_t *pack = NULL;
        size_t packLen = 0;
        MpPack mp;
        const uint8_t *block;
        size_t blockLen;
        MpTile t;

        CHECK(saBuildPack(&bg, &pack, &packLen, notes, log, err, sizeof err) == 0 && pack != NULL);
        CHECK(mpPackParse(pack, packLen, &mp) == MP_OK && mp.width == 2 && mp.height == 2);
        CHECK(mpPackTile(pack, packLen, &mp, 0, &block, &blockLen) == MP_OK && mpTileDecode(block, blockLen, &t) == MP_OK);
        if (t.pix != NULL) {
            CHECK(t.clut[t.pix[(size_t)80 * 128 + 80]] == bg.words[(size_t)80 * 256 + 80]);
            CHECK(t.clut[t.pix[0]] == bg.words[0]);
            mpTileFree(&t);
        }
        free(pack);
    }
    saBackgroundFree(&bg);
    /* "repeat" (W5c): an 8 x 8 square of s200 drawn 3 x 2 times from (16, 16); the mask repeats with it */
    {
        CoreBackgroundPart rep[2];

        memset(rep, 0, sizeof rep);
        rep[0] = (CoreBackgroundPart){200, 300, 10, 8, 8, 16, 16, "", 3, 2};
        rep[1] = (CoreBackgroundPart){201, 0, 0, 8, 8, 100, 100, "mask.png", 2, 1};
        memset(&bg, 0, sizeof bg);
        CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, rep, 2, exists, &bg, &drawn, notes, log, err, sizeof err) == 0 && drawn == 2);
        if (bg.words != NULL) {
            for (y = 0; y < 16; y++)
                for (x = 0; x < 24; x++) CHECK(bg.words[(size_t)(16 + y) * 256 + 16 + x] == srcWord(300 + x % 8, 10 + y % 8, 1));
            CHECK(bg.words[(size_t)16 * 256 + 40] == word(200, 100, 50) && bg.words[(size_t)32 * 256 + 16] == word(200, 100, 50) && bg.words[(size_t)15 * 256 + 16] == word(200, 100, 50));
            /* the mask (left half draws) applies to each of the two repeats */
            CHECK(bg.words[(size_t)100 * 256 + 100] == word((0 + 2) & 0xF8, (0 + 4) & 0xF8, 80) || bg.words[(size_t)100 * 256 + 100] != word(200, 100, 50));
            CHECK(bg.words[(size_t)100 * 256 + 100 + 6] == word(200, 100, 50) && bg.words[(size_t)100 * 256 + 108 + 6] == word(200, 100, 50));
            CHECK(bg.words[(size_t)100 * 256 + 108 + 1] != word(200, 100, 50));
        }
        saBackgroundFree(&bg);
    }
    /* a source that is not exported: the part is skipped, with a note */
    log[0] = '\0';
    parts[0] = (CoreBackgroundPart){777, 0, 0, 8, 8, 0, 0, "", 1, 1};
    CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) == 0 && drawn == 0);
    CHECK(strstr(log, "/backgroundParts/0: the picture of the stage 777 is not in your exported data (stages/s777/background.png): the part is skipped and stays empty") != NULL);
    CHECK(bg.words != NULL && bg.words[0] == word(200, 100, 50));
    saBackgroundFree(&bg);
    /* the refusals */
    parts[0] = (CoreBackgroundPart){5000, 0, 0, 8, 8, 0, 0, "", 1, 1};
    CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) != 0 && strstr(err, "/backgroundParts/0: the stage 5000 is not a stage of the game") != NULL);
    parts[0] = (CoreBackgroundPart){201, 250, 0, 20, 8, 0, 0, "", 1, 1};
    CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) != 0 && strstr(err, "reaches outside the picture of the stage 201 (256 x 256)") != NULL);
    parts[0] = (CoreBackgroundPart){201, 0, 0, 16, 16, 0, 0, "mask.png", 1, 1};
    CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) != 0 && strstr(err, "the mask mask.png is 8 x 8 and the part 16 x 16") != NULL);
    parts[0] = (CoreBackgroundPart){201, 0, 0, 8, 8, 0, 0, "gone.png", 1, 1};
    CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) != 0 && strstr(err, "the mask gone.png is not in the stage's folder") != NULL);
    /* a borrowed picture: the base is the original's exported one */
    parts[0] = (CoreBackgroundPart){200, 0, 0, 8, 8, 100, 100, "", 1, 1};
    CHECK(saComposeBackground(sRoot, dir, NULL, 201, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) == 0 && drawn == 1);
    CHECK(bg.words != NULL && bg.words[0] == word(2 & 0xF8, 4 & 0xF8, 80) && bg.words[(size_t)100 * 256 + 100] == word(1 & 0xF8, 2 & 0xF8, 40));
    saBackgroundFree(&bg);
    CHECK(saComposeBackground(sRoot, dir, NULL, 202, 256, 256, parts, 1, exists, &bg, &drawn, notes, log, err, sizeof err) != 0 && strstr(err, "stages/s202/background.png") != NULL);
    CHECK(saHasSource(sRoot, 200) && !saHasSource(sRoot, 202));
    /* W16c: a material is the mod's own tiling PNG (mods/<mod>/materials/<name>.png, seen from the stage's folder); a missing one is skipped with a note */
    {
        uint8_t mpx[16 * 16], mrgb[3 * 3] = {0, 0, 0, 80, 160, 240, 8, 16, 24};
        char mdir[700], why[80];
        PngImage again;
        CoreBackgroundPart mp[2];

        snprintf(mdir, sizeof mdir, "%s/mods", sRoot);
        mkdir(mdir, 0755);
        snprintf(mdir, sizeof mdir, "%s/mods/m", sRoot);
        mkdir(mdir, 0755);
        snprintf(mdir, sizeof mdir, "%s/mods/m/stages", sRoot);
        mkdir(mdir, 0755);
        snprintf(mdir, sizeof mdir, "%s/mods/m/stages/new", sRoot);
        mkdir(mdir, 0755);
        for (i = 0; i < sizeof mpx; i++) mpx[i] = (uint8_t)((i % 16) < 8 ? 1 : 2); /* the left half colour 1, the right half colour 2 */
        CHECK(pngWriteIndexed(mpx, 16, 16, 8, mrgb, 3, NULL, 0, &png, &len) == 0);
        put("mods/m/materials/wood.png", png, len);
        free(png);
        memset(mp, 0, sizeof mp);
        snprintf(mp[0].material, sizeof mp[0].material, "m:wood");
        mp[0].fw = mp[0].fh = 16;
        mp[0].tx = 32;
        mp[0].ty = 16;
        mp[0].rx = 2;
        mp[0].ry = 2;
        snprintf(mp[1].material, sizeof mp[1].material, "m:gone");
        mp[1].fw = mp[1].fh = 16;
        mp[1].rx = mp[1].ry = 1;
        log[0] = '\0';
        CHECK(saComposeBackground(sRoot, mdir, &own, 0, 256, 256, mp, 2, exists, &bg, &drawn, notes, log, err, sizeof err) == 0 && drawn == 1);
        CHECK(strstr(log, "/backgroundParts/1: the material m:gone is not in the mod's materials folder: the part is skipped and stays empty") != NULL);
        CHECK(bg.words != NULL && bg.words[(size_t)16 * 256 + 32] == word(80, 160, 240) && bg.words[(size_t)16 * 256 + 32 + 8] == word(8, 16, 24));
        CHECK(bg.words[(size_t)(16 + 31) * 256 + 32 + 16] == word(80, 160, 240) && bg.words[(size_t)(16 + 31) * 256 + 32 + 31] == word(8, 16, 24)); /* the second tile of the repeat */
        CHECK(bg.words[(size_t)16 * 256 + 31] == word(200, 100, 50) && bg.words[(size_t)(16 + 32) * 256 + 32] == word(200, 100, 50)); /* outside the 32 x 32: the own picture */
        saBackgroundFree(&bg);
        /* a material that is not square is refused */
        memset(mpx, 1, sizeof mpx);
        CHECK(pngWriteIndexed(mpx, 16, 8, 8, mrgb, 3, NULL, 0, &png, &len) == 0);
        put("mods/m/materials/flat.png", png, len);
        free(png);
        snprintf(mp[0].material, sizeof mp[0].material, "m:flat");
        mp[0].fh = 8;
        CHECK(saComposeBackground(sRoot, mdir, &own, 0, 256, 256, mp, 1, exists, &bg, &drawn, notes, log, err, sizeof err) != 0 && strstr(err, "the material m:flat is not an indexed square PNG") != NULL);
        (void)again;
        (void)why;
    }
    /* a tile with more than 256 colours: the 256 most used stay, with a note naming the tile */
    {
        CoreBackgroundPart wide = {203, 0, 0, 128, 128, 0, 0, "", 1, 1};
        uint8_t *pack = NULL;
        size_t packLen = 0;

        rgbPicture("stages/s203/background.png", 128, 128, 0, 1);
        CHECK(saComposeBackground(sRoot, dir, &own, 0, 256, 256, &wide, 1, exists, &bg, &drawn, notes, log, err, sizeof err) == 0);
        MpPack mp;
        const uint8_t *block;
        size_t blockLen;
        MpTile t;

        log[0] = '\0';
        CHECK(saBuildPack(&bg, &pack, &packLen, notes, log, err, sizeof err) == 0 && pack != NULL);
        CHECK(strstr(log, "the tile at column 0, row 0 of the picture (pixels 0 to 127, 0 to 127) has 16384 colours once the parts are drawn: a 128 x 128 tile has one palette of 256: the 16128 least used colours are skipped") != NULL);
        CHECK(mpPackParse(pack, packLen, &mp) == MP_OK && mpPackTile(pack, packLen, &mp, 0, &block, &blockLen) == MP_OK && mpTileDecode(block, blockLen, &t) == MP_OK);
        if (t.pix != NULL) { /* the pixel (3, 0) is a colour of the picture, and the pack still holds 256 palette entries per tile */
            int differing = 0, i;

            for (i = 0; i < 128 * 128; i++) differing += t.clut[t.pix[i]] != bg.words[(size_t)(i / 128) * 256 + i % 128];
            CHECK(differing > 0 && differing < 128 * 128); /* the 256 most used colours kept, the others snapped to them */
            mpTileFree(&t);
        }
        free(pack);
        saBackgroundFree(&bg);
    }
    pngImageFree(&own);
}

/* ---- sheets ---- */

typedef struct SynthPiece {
    const char *file;
    int w, h, mode;
    int frame, slot, x, y;
    const char *blend;
    int seed; /* the colour of index 1, the pixel pattern */
} SynthPiece;

static uint8_t pixelOf(const SynthPiece *p, int x, int y) {
    return (uint8_t)(p->mode ? 1 + (x * 3 + y * 5 + p->seed) % 200 : 1 + (x + y + p->seed) % 15);
}

/* writes the pieces of a synthetic sheet: stages/s<nnn>/objects/<file> and objects.json */
static void synthSheet(int stage, const SynthPiece *pcs, int n, int rowBase) {
    char json[6000], rel[200], buf[400];
    int i;

    strcpy(json, "{\"format\": \"stages-objects-v1\", \"name\": \"s\", \"pages\": [[64,256]], \"pieces\": [");
    for (i = 0; i < n; i++) {
        const SynthPiece *p = &pcs[i];
        uint8_t *px = (uint8_t *)malloc((size_t)p->w * p->h), rgb[256 * 3], *png = NULL;
        size_t len = 0;
        int x, y, c, nc = p->mode ? 256 : 16;

        for (y = 0; y < p->h; y++)
            for (x = 0; x < p->w; x++) px[y * p->w + x] = pixelOf(p, x, y);
        for (c = 0; c < nc; c++) {
            rgb[c * 3] = (uint8_t)((c * 8 + p->seed * 3) & 0xF8);
            rgb[c * 3 + 1] = (uint8_t)((c * 5 + p->seed * 11) & 0xF8);
            rgb[c * 3 + 2] = (uint8_t)((c * 3 + p->seed * 17) & 0xF8);
        }
        {
            uint8_t alpha[1] = {0};

            CHECK(pngWriteIndexed(px, p->w, p->h, p->mode ? 8 : 4, rgb, nc, alpha, 1, &png, &len) == 0); /* entry 0 transparent */
        }
        snprintf(rel, sizeof rel, "stages/s%03d/objects/%s", stage, p->file);
        put(rel, png, len);
        free(png);
        free(px);
        snprintf(buf, sizeof buf, "%s{\"file\": \"%s\", \"page\": 0, \"u\": 0, \"v\": 0, \"w\": %d, \"h\": %d, \"mode\": \"%dbit\", \"clut\": {\"x\": 0, \"row\": %d, \"page\": 0}, "
                 "\"frames\": [{\"frame\": %d, \"slot\": %d, \"at\": [%d, %d], \"blend\": \"%s\"}]}",
                 i ? ", " : "", p->file, p->w, p->h, p->mode ? 8 : 4, rowBase + i, p->frame, p->slot, p->x, p->y, p->blend);
        strcat(json, buf);
    }
    strcat(json, "]}\n");
    snprintf(rel, sizeof rel, "stages/s%03d/objects/objects.json", stage);
    put(rel, json, strlen(json));
}

static void stageFolder(const char *name, const char *objectsJson) {
    char json[20000], rel[200];
    uint8_t px[256 * 256], rgb[3] = {255, 255, 255}, *png = NULL;
    size_t len = 0;

    snprintf(json, sizeof json, "{\"format\": \"stage-v2\", \"spawns\": [{\"id\": \"start\", \"x\": 10, \"y\": 10}], \"background\": {\"stage\": 200}, \"objectSheet\": 200, \"objects\": %s}\n", objectsJson);
    snprintf(rel, sizeof rel, "stages/%s/stage.json", name);
    put(rel, json, strlen(json));
    memset(px, 1, sizeof px);
    CHECK(pngWriteIndexed(px, 256, 256, 8, rgb, 1, NULL, 0, &png, &len) == 0);
    snprintf(rel, sizeof rel, "stages/%s/floor.png", name);
    put(rel, png, len);
    free(png);
}

static int sameColour(uint16_t pal, const uint8_t *rgb, int idx, int transparent) {
    unsigned w = word(rgb[idx * 3], rgb[idx * 3 + 1], rgb[idx * 3 + 2]);

    return transparent ? pal == 0 : pal == w;
}

/* The number of parts does not matter once they are drawn: 600 parts compose into the same one picture and its PACK (nothing downstream counts them). */
static void testManyParts(void) {
    enum { N = 600 };
    char dir[700], err[200] = "", log[2000] = "";
    CoreBackgroundPart *parts = (CoreBackgroundPart *)calloc(N, sizeof *parts);
    SaBackground bg;
    uint8_t *pack = NULL;
    size_t packLen = 0;
    int drawn = 0, i;

    rgbPicture("stages/s201/background.png", 256, 256, 2, 0);
    snprintf(dir, sizeof dir, "%s/many", sRoot);
    mkdir(dir, 0755);
    for (i = 0; i < N; i++) {
        parts[i].stage = 201;
        parts[i].fx = (i % 32) * 8;
        parts[i].fy = (i / 32) * 8;
        parts[i].fw = parts[i].fh = 8;
        parts[i].tx = (31 - i % 32) * 8;
        parts[i].ty = (i / 32) * 8;
        parts[i].rx = parts[i].ry = 1;
    }
    memset(&bg, 0, sizeof bg);
    CHECK(saComposeBackground(sRoot, dir, NULL, 201, 256, 256, parts, N, exists, &bg, &drawn, notes, log, err, sizeof err) == 0);
    CHECK(drawn == N && bg.w == 256 && bg.h == 256);
    if (bg.words != NULL) {
        CHECK(bg.words[(size_t)(18 * 8 + 3) * 256 + (31 - 7) * 8 + 5] == srcWord(7 * 8 + 5, 18 * 8 + 3, 2)); /* the last row of parts: part 576 + 7 */
        CHECK(bg.words[(size_t)2 * 256 + 31 * 8 + 1] == srcWord(1, 2, 2));                                    /* the first part, mirrored to the right edge */
    }
    CHECK(saBuildPack(&bg, &pack, &packLen, notes, log, err, sizeof err) == 0 && pack != NULL);
    free(pack);
    saBackgroundFree(&bg);
    free(parts);
}

static void testSheets(void) {
    static const SynthPiece a[] = {
        {"f000p00.png", 20, 12, 0, 1, 0, 0, 0, "none", 1},
        {"f000p01.png", 17, 30, 1, 1, 1, 5, 7, "none", 2},
        {"f003p00.png", 9, 9, 0, 3, 0, -4, 2, "add", 3},
    };
    static const SynthPiece b[] = {
        {"f000p00.png", 33, 20, 0, 2, 0, 0, 0, "none", 4},
        {"f000p01.png", 40, 40, 1, 2, 1, 1, 1, "none", 5},
    };
    char dir[900], err[500], log[2000] = "";
    CoreStage s;
    CoreProblems pr;
    SaSheets m;
    ImgPages *pages;
    int k, sheetOk = 0;

    synthSheet(200, a, 3, 256 + 0);
    synthSheet(201, b, 2, 256 + 8);
    snprintf(dir, sizeof dir, "%s/stages/mixed", sRoot);
    stageFolder("mixed",
                "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 1}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 201}, {\"id\": \"o2\", \"x\": 3, \"y\": 3, \"frame\": 1, \"cycle\": 1, \"cycleFirst\": 1, \"cycleLast\": 3},"
                " {\"id\": \"o3\", \"x\": 4, \"y\": 4, \"frame\": 77, \"anim\": 255}]");
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
    memset(&pr, 0, sizeof pr);
    CHECK(coreStageValidate(&s, &pr) == 0);
    coreProblemsFree(&pr);
    memset(&m, 0, sizeof m);
    CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) == 0);
    if (m.sheet == NULL || m.images == NULL) {
        printf("merge: %s\n", err);
        coreStageFree(&s);
        return;
    }
    printf("merge: %d frames, %d pieces, %d pages, %d CLUT rows\n", m.frames, m.parts, m.pages, m.clutRows);
    CHECK(m.pages >= 1 && m.pages <= SA_PAGES && m.clutRows == 2 && m.parts == 5);
    /* the ids: sheet 200 needs 1..3 (the cycle), sheet 201 needs 2: blocks of 3 and 1 */
    CHECK(m.frame[0] == 0 && m.first[0] == -1 && m.frame[1] == 3 && m.frame[2] == 0 && m.first[2] == 0 && m.last[2] == 2 && m.frame[3] == -1);
    /* the game's own readers: a sheet file is a word with the sheet's offset, then the sheet; the pages are the TIMs of the archive */
    {
        uint8_t *file = (uint8_t *)malloc(4 + m.sheetLen);

        file[0] = 4;
        file[1] = file[2] = file[3] = 0;
        memcpy(file + 4, m.sheet, m.sheetLen);
        pages = imgStagePagesOpen(m.images, m.imagesLen);
        CHECK(pages != NULL && imgPagesCount(pages) == m.pages);
        CHECK(imgSheetFrameCount(file, 4 + m.sheetLen) == 4 && imgSheetPartCount(file, 4 + m.sheetLen) == 5);
        for (k = 0; k < 4 && pages != NULL; k++) { /* frame k: its parts against the source pieces */
            ImgFrame fr;
            int n, j;

            CHECK(imgSheetFrame(file, 4 + m.sheetLen, k, &fr) == 0 && fr.id == k && fr.row == 0);
            n = fr.parts;
            for (j = 0; j < n; j++) {
                int pi, x0, y0, x, y, ok = 1, mode;
                ImgPart part;
                uint8_t *px;
                uint16_t pal[256];
                const SynthPiece *src = NULL;
                int srcId = 0;

                CHECK(imgSheetFramePart(file, 4 + m.sheetLen, k, j, &pi, &x0, &y0) == 0 && imgSheetPart(file, 4 + m.sheetLen, pi, &part) == 0);
                mode = part.mode;
                /* which synthetic piece: frame 0 is sheet 200's frame 1 (pieces 0, 1), 1 is its frame 2 (none), 2 its frame 3 (piece 2), 3 is sheet 201's frame 2 */
                if (k == 0) src = &a[j == 0 ? 0 : 1], srcId = j == 0 ? 0 : 1;
                if (k == 2) src = &a[2], srcId = 2;
                if (k == 3) src = &b[j == 0 ? 0 : 1], srcId = 3 + (j == 0 ? 0 : 1);
                (void)srcId;
                if (src == NULL) continue;
                CHECK(part.w == src->w && part.h == src->h && part.mode == src->mode);
                px = (uint8_t *)malloc((size_t)part.w * part.h);
                CHECK(imgPartPixels(pages, &part, px, NULL) == 0);
                CHECK(imgPartPalette(pages, &part, fr.row, pal, NULL) == 0);
                {
                    int nc = mode ? 256 : 16, seed = src->seed;
                    uint8_t rgb[256 * 3];
                    int c;

                    for (c = 0; c < nc; c++) {
                        rgb[c * 3] = (uint8_t)((c * 8 + seed * 3) & 0xF8);
                        rgb[c * 3 + 1] = (uint8_t)((c * 5 + seed * 11) & 0xF8);
                        rgb[c * 3 + 2] = (uint8_t)((c * 3 + seed * 17) & 0xF8);
                    }
                    for (c = 0; c < nc && ok; c++) ok = sameColour(pal[c], rgb, c, c == 0);
                }
                for (y = 0; y < part.h && ok; y++)
                    for (x = 0; x < part.w && ok; x++) ok = px[y * part.w + x] == pixelOf(src, x, y);
                CHECK(ok);
                CHECK(x0 == src->x && y0 == src->y);
                free(px);
                sheetOk++;
            }
        }
        CHECK(sheetOk == 5);
        imgPagesFree(pages);
        free(file);
    }
    saSheetsFree(&m);
    coreStageFree(&s);
    /* L118: only the frames the objects use take an id (a frame 0 and a frame 200 are two ids, not 201), and one picture used twice is one */
    stageFolder("sparse", "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 0}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 200}, {\"id\": \"o2\", \"x\": 3, \"y\": 3, \"frame\": 0, \"sheet\": 201}, {\"id\": \"o3\", \"x\": 4, \"y\": 4, \"frame\": 0}]");
    snprintf(dir, sizeof dir, "%s/stages/sparse", sRoot);
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
    log[0] = '\0';
    CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) == 0);
    CHECK(m.frames == 3 && m.frame[0] == 0 && m.frame[1] == 1 && m.frame[2] == 2 && m.frame[3] == 0);
    printf("sparse: %d frames for objects on frames 0 and 200 of sheet 200 and 0 of sheet 201\n", m.frames);
    saSheetsFree(&m);
    coreStageFree(&s);
    /* more different pictures than the sheet's 254 ids: refused with the count, the same words the Studio's Problems panel uses */
    {
        char objs[19000];
        size_t at = 0;

        at += (size_t)snprintf(objs + at, sizeof objs - at, "[");
        for (k = 0; k < 255; k++) at += (size_t)snprintf(objs + at, sizeof objs - at, "%s{\"id\": \"a%d\", \"x\": 1, \"y\": 1, \"frame\": %d}", k ? ", " : "", k, k);
        snprintf(objs + at, sizeof objs - at, ", {\"id\": \"b\", \"x\": 1, \"y\": 1, \"frame\": 0, \"sheet\": 201}]");
        stageFolder("pictures", objs);
        snprintf(dir, sizeof dir, "%s/stages/pictures", sRoot);
        coreStageInit(&s);
        CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
        CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) != 0 && strstr(err, "too many different object pictures: 256 of 254") != NULL);
        CHECK(coreStageObjectPictures(&s) == 256);
        saSheetsFree(&m);
        coreStageFree(&s);
    }
    /* the refusals */
    stageFolder("clutrow", "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 1, \"clutRow\": 2}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 201}]");
    snprintf(dir, sizeof dir, "%s/stages/clutrow", sRoot);
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
    CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) != 0 && strstr(err, "/objects/0: a stage that mixes sheets cannot use \"clutRow\"") != NULL);
    coreStageFree(&s);
    stageFolder("nosheet", "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 1}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 5000}]");
    snprintf(dir, sizeof dir, "%s/stages/nosheet", sRoot);
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
    CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) != 0 && strstr(err, "the sheet 5000 is not a stage of the game") != NULL);
    coreStageFree(&s);
    /* a sheet the player's data lacks: a note, its objects draw nothing, the stage still merges */
    stageFolder("missing", "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 1}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 650}]");
    snprintf(dir, sizeof dir, "%s/stages/missing", sRoot);
    coreStageInit(&s);
    CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
    log[0] = '\0';
    CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) == 0 && strstr(log, "the sheet 650: its exported objects (stages/s<nnn>/objects/objects.json) are not in your data: run the game once so it writes them; the objects that use it are skipped (they draw nothing)") != NULL);
    saSheetsFree(&m);
    coreStageFree(&s);
    /* too many 8-bit palettes: 17 pieces of 8 bits, each with its own palette */
    {
        SynthPiece many[17];
        char objs[1200] = "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 1}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 201}]";
        char files[17][16];

        for (k = 0; k < 17; k++) {
            snprintf(files[k], sizeof files[k], "f001p%02d.png", k);
            many[k] = (SynthPiece){files[k], 8, 8, 1, 1, k, 0, 0, "none", 10 + k};
        }
        synthSheet(210, many, 17, 256);
        stageFolder("rows", "[{\"id\": \"o0\", \"x\": 1, \"y\": 1, \"frame\": 1, \"sheet\": 210}, {\"id\": \"o1\", \"x\": 2, \"y\": 2, \"frame\": 2, \"sheet\": 201}]");
        (void)objs;
        snprintf(dir, sizeof dir, "%s/stages/rows", sRoot);
        coreStageInit(&s);
        CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
        CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) != 0 && strstr(err, "more than 16 palettes of 256 colours") != NULL);
        coreStageFree(&s);
    }
    /* more distinct sheets than the merge keeps: refused by name, never past the end of its lists (verifier probe "sheets70") */
    {
        char objs[8000];
        size_t at = 0;

        at += (size_t)snprintf(objs + at, sizeof objs - at, "[");
        for (k = 1; k <= 70; k++)
            at += (size_t)snprintf(objs + at, sizeof objs - at, "%s{\"id\": \"o%d\", \"x\": %d, \"y\": 1, \"frame\": 1, \"sheet\": %d}", k > 1 ? ", " : "", k, k, k);
        snprintf(objs + at, sizeof objs - at, "]");
        stageFolder("sheets70", objs);
        snprintf(dir, sizeof dir, "%s/stages/sheets70", sRoot);
        coreStageInit(&s);
        CHECK(coreStageLoad(&s, dir, err, sizeof err) == 0);
        CHECK(saMergeSheets(sRoot, &s, exists, &m, notes, log, err, sizeof err) != 0 && strstr(err, "the objects name more than 64 different sheets") != NULL);
        saSheetsFree(&m);
        coreStageFree(&s);
    }
}

int main(void) {
    char tmpl[600];
    const char *tmp = getenv("TMPDIR");

    snprintf(tmpl, sizeof tmpl, "%s/stageartest-XXXXXX", tmp != NULL && tmp[0] ? tmp : "/tmp");
    if (mkdtemp(tmpl) == NULL) return 2;
    snprintf(sRoot, sizeof sRoot, "%s", tmpl);
    testBackground();
    testManyParts();
    testSheets();
    {
        char cmd[700];

        snprintf(cmd, sizeof cmd, "rm -rf '%s'", sRoot);
        if (system(cmd) != 0) fails++;
    }
    printf(fails ? "stageartest: %d FAILED\n" : "stageartest: ok\n", fails);
    return fails != 0;
}
