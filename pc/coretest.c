/*
 * coretest: one minimal check per pc/core/ module (ADR-018 section 1). It links ONLY libdw3core.a and libc/libm, so a core file
 * that needs a symbol outside the core breaks this link.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/image_read.h"
#include "core/json.h"
#include "core/map_layers.h"
#include "core/map_pack.h"
#include "core/png_read.h"
#include "core/png_write.h"
#include "core/stage_codes.h"
#include "core/stage_vocab.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void testJson(void) {
    static const char doc[] = "{\"format\":\"x-v1\",\"n\":42,\"ok\":true,\"l\":[1,2],\"o\":{\"k\":\"v\\u00e9\"}}";
    ExtJson j;
    const ExtJson *f;
    CHECK(extJsonParse((const uint8_t *)doc, strlen(doc), &j) == 0);
    f = extJsonGet(&j, "format");
    CHECK(f != NULL && f->t == 1 && strcmp(f->str, "x-v1") == 0);
    f = extJsonGet(&j, "n");
    CHECK(f != NULL && f->t == 0 && extWhole(f->num, 0, 100) && !extWhole(f->num, 0, 41));
    f = extJsonGet(&j, "l");
    CHECK(f != NULL && f->t == 4 && f->n == 2);
    f = extJsonGet(&j, "o");
    CHECK(f != NULL && f->t == 2 && extJsonGet(f, "k") != NULL && strcmp(extJsonGet(f, "k")->str, "v\xc3\xa9") == 0);
    CHECK(extJsonGet(&j, "absent") == NULL);
    extJsonFree(&j);
    CHECK(extJsonParse((const uint8_t *)"[1]", 3, &j) != 0);
    CHECK(extValidKey("a-b_9") && !extValidKey("A") && !extValidKey(""));
}

static void testPng(void) {
    uint8_t px[8 * 4], rgb[3 * 3] = {0, 0, 0, 255, 0, 0, 0, 255, 0}, alpha[1] = {0};
    uint8_t *png = NULL;
    size_t len = 0;
    PngImage img;
    char why[64];
    int i;
    for (i = 0; i < 32; i++) px[i] = (uint8_t)(i % 3);
    CHECK(pngWriteIndexed(px, 8, 4, 8, rgb, 3, alpha, 1, &png, &len) == 0 && png != NULL);
    CHECK(pngReadIndexed(png, len, &img, why, sizeof why) == 0);
    CHECK(img.w == 8 && img.h == 4 && img.nPal == 3 && img.nAlpha == 1 && img.alpha[0] == 0);
    CHECK(memcmp(img.px, px, sizeof px) == 0 && memcmp(img.rgb, rgb, sizeof rgb) == 0);
    pngImageFree(&img);
    free(png);
}

static void testPngRgb(void) {
    uint8_t rgb[5 * 3 * 3], raw[3 * (5 * 3 + 1)], *png = NULL;
    size_t len = 0, got = 0, n, i;
    int y;
    for (i = 0; i < sizeof rgb; i++) rgb[i] = (uint8_t)(i * 7);
    CHECK(pngWriteRgb(rgb, 5, 3, &png, &len) == 0 && png != NULL);
    CHECK(len > 8 + 25 && memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0);
    CHECK(png[16 + 3] == 5 && png[20 + 3] == 3 && png[24] == 8 && png[25] == 2); /* IHDR: 5 x 3, 8 bits, truecolour */
    n = ((size_t)png[33] << 24) | ((size_t)png[34] << 16) | ((size_t)png[35] << 8) | png[36]; /* the IDAT chunk follows IHDR */
    CHECK(memcmp(png + 37, "IDAT", 4) == 0 && n > 6);
    CHECK(pngInflate(png + 41 + 2, n - 6, raw, sizeof raw, &got) == 0 && got == sizeof raw);
    for (y = 0; y < 3; y++) CHECK(raw[y * 16] == 0 && memcmp(raw + y * 16 + 1, rgb + y * 15, 15) == 0);
    CHECK(pngWriteRgb(rgb, 0, 3, &png, &len) != 0);
    free(png);
}

static void testLayers(void) {
    uint8_t *plane = calloc(128 * 128, 1), *enc = NULL;
    size_t len = 0;
    MlImage back;
    int i;
    CHECK(plane != NULL);
    for (i = 0; i < 128 * 128; i++) plane[i] = (uint8_t)((i / 128 / 8 + i % 128 / 8) % 5);
    CHECK(mlEncode(plane, 128, 128, &enc, &len) == ML_OK && enc != NULL);
    CHECK(mlDecode(enc, len, &back) == ML_OK && back.w == 128 && back.h == 128 && memcmp(back.v, plane, 128 * 128) == 0);
    mlImageFree(&back);
    free(enc);
    free(plane);
}

static void testPack(void) {
    MpTile t, back;
    uint8_t pix[16 * 8], *block = NULL;
    size_t len = 0;
    int i;
    memset(&t, 0, sizeof t);
    for (i = 0; i < (int)sizeof pix; i++) pix[i] = (uint8_t)(i / 16 % 4);
    mpTileSimple(&t, 16, 8, pix);
    t.rle = 1;
    for (i = 0; i < 4; i++) t.clut[i] = (uint16_t)(0x8000 | i * 37);
    CHECK(mpTileEncode(&t, &block, &len) == MP_OK && block != NULL && len % MP_SECTOR == 0);
    CHECK(mpTileDecode(block, len, &back) == MP_OK && back.rle == 1 && back.w == 16 && back.h == 8);
    CHECK(memcmp(back.pix, pix, sizeof pix) == 0 && memcmp(back.clut, t.clut, 4 * sizeof t.clut[0]) == 0);
    CHECK(back.count[0] == 1 && back.sp[0][0].w == 16 && back.sp[0][0].h == 8);
    mpTileFree(&back);
    free(block);
}

/* a 2x2 tile PACK: tile 0 solid red; tile 1 a 16x16 green/blue picture and, over it from list 1, its blue half at (100, 50); tile 2 empty; tile 3 an
   8x8 sprite at (-8, -4) with a transparent half, so it crosses into tile 0 and leaves what is there */
static void testBackground(void) {
    MpTile t[3];
    uint8_t pix0[128 * 128], pix1[16 * 16], pix3[8 * 8], *blocks[4] = {NULL, NULL, NULL, NULL}, *pack = NULL, *rgb = NULL, *px = NULL, pal[768], fp[768];
    size_t lens[4] = {0, 0, 0, 0}, packLen = 0;
    int w = 0, h = 0, bad = -1, n = 0, i;

    memset(t, 0, sizeof t);
    memset(pix0, 1, sizeof pix0);
    mpTileSimple(&t[0], 128, 128, pix0);
    t[0].clut[1] = 0x8000 | 31; /* red */
    for (i = 0; i < 16 * 16; i++) pix1[i] = (uint8_t)(i % 16 < 8 ? 1 : 2);
    mpTileSimple(&t[1], 16, 16, pix1);
    t[1].clut[1] = 0x8000 | (31 << 5);  /* green */
    t[1].clut[2] = 0x8000 | (31 << 10); /* blue */
    t[1].count[1] = 1;
    t[1].sp[1][0] = (MpSprite){100, 50, 8, 0, 8, 4};
    for (i = 0; i < 8 * 8; i++) pix3[i] = (uint8_t)(i % 8 < 4 ? 1 : 0);
    mpTileSimple(&t[2], 8, 8, pix3);
    t[2].clut[1] = 0x8000 | 31 | (31 << 10); /* magenta; entry 0 stays 0x0000: transparent */
    t[2].sp[0][0].x = -8;
    t[2].sp[0][0].y = -4;
    CHECK(mpTileEncode(&t[0], &blocks[0], &lens[0]) == MP_OK && mpTileEncode(&t[1], &blocks[1], &lens[1]) == MP_OK &&
          mpTileEncode(&t[2], &blocks[3], &lens[3]) == MP_OK);
    CHECK(mpPackBuild(2, 2, 0, (const uint8_t *const *)blocks, lens, &pack, &packLen) == MP_OK);
    CHECK(mpAssembleBackground(pack, packLen, &w, &h, &rgb, &bad) == MP_OK && w == 256 && h == 256 && bad == 0);
    CHECK(rgb != NULL);
    if (rgb != NULL) {
#define PIX(x, y) (rgb + ((size_t)(y) * 256 + (size_t)(x)) * 3)
        CHECK(PIX(10, 10)[0] == 255 && PIX(10, 10)[1] == 0 && PIX(10, 10)[2] == 0);       /* tile 0: red */
        CHECK(PIX(131, 5)[0] == 0 && PIX(131, 5)[1] == 255 && PIX(131, 5)[2] == 0);       /* tile 1's picture, left half: green */
        CHECK(PIX(140, 5)[0] == 0 && PIX(140, 5)[1] == 0 && PIX(140, 5)[2] == 255);       /* its right half: blue */
        CHECK(PIX(229, 52)[0] == 0 && PIX(229, 52)[1] == 0 && PIX(229, 52)[2] == 255);    /* the list 1 sprite, at (128 + 100 + 1, 50 + 2) */
        CHECK(PIX(10, 200)[0] == 0 && PIX(10, 200)[1] == 0 && PIX(10, 200)[2] == 0);      /* tile 2 is empty: black */
        CHECK(PIX(121, 126)[0] == 255 && PIX(121, 126)[1] == 0 && PIX(121, 126)[2] == 255); /* tile 3's sprite across the edge: magenta */
        CHECK(PIX(126, 126)[0] == 255 && PIX(126, 126)[1] == 0 && PIX(126, 126)[2] == 0);   /* its transparent half leaves tile 0's red */
        px = (uint8_t *)malloc((size_t)w * (size_t)h);
        CHECK(px != NULL && mpRgbToIndexed(rgb, w, h, px, pal, &n) == MP_OK && n == 5); /* black, red, green, blue, magenta */
        if (px != NULL && n == 5) {
            for (i = 0; i < w * h; i += 997) CHECK(memcmp(pal + px[i] * 3, rgb + (size_t)i * 3, 3) == 0);
        }
        /* a picture of more than 256 colours does not fit one palette */
        for (i = 0; i < 300; i++) {
            rgb[i * 3] = (uint8_t)i;
            rgb[i * 3 + 1] = (uint8_t)(i >> 8);
            rgb[i * 3 + 2] = 7;
        }
        CHECK(px != NULL && mpRgbToIndexed(rgb, w, h, px, pal, &n) == MP_ERR_LIMIT);
#undef PIX
        free(px);
    }
    CHECK(mpAssembleBackground(pack, 100, &w, &h, &px, NULL) != MP_OK);
    free(rgb);
    free(pack);
    for (i = 0; i < 4; i++) free(blocks[i]);
    mlFalsePalette(fp);
    CHECK(fp[0] == 0 && fp[1] == 0 && fp[2] == 0);
    for (i = 1; i < 256; i++) CHECK(fp[i * 3] || fp[i * 3 + 1] || fp[i * 3 + 2]);
    CHECK(memcmp(fp + 3, fp + 6, 3) != 0 && memcmp(fp + 6, fp + 9, 3) != 0);
}

/* stage_codes in the core: a list goes JSON -> words -> JSON and back unchanged, a raw code is kept; the vocabulary table (stage_vocab.c) lists
 * only kinds the parser accepts: a sample row of every kind compiles. */
static int stubModOp(void *ud, int kind, const char *name, int cmp, int n) {
    (void)ud; (void)name; (void)cmp; (void)n;
    return 0x6200 + kind;
}
static int stubActOp(void *ud, int kind, const int *args) {
    (void)ud; (void)args;
    return 0x6A00 + kind;
}

/* The named script rows (balloon, balloon-close, item-signal) are only names: each maps to exactly the raw command row the game reads, and back. */
/* core/image_read.c: a 3x2 GIF of two frames (made by PIL: frame 0 red with a blue and a green pixel, delay 100 ms; frame 1 yellow, 30 ms) and a BMP written here */
static void testImageRead(void) {
    static const uint8_t gif[] = {71,73,70,56,57,97,3,0,2,0,129,0,0,0,255,0,255,0,0,0,0,255,0,0,0,33,255,11,78,69,84,83,67,65,80,69,50,46,48,3,1,0,0,0,33,249,4,4,10,0,0,0,44,0,0,0,0,3,0,2,0,0,8,8,0,3,8,8,64,16,64,64,0,33,249,4,5,3,0,1,0,44,0,0,0,0,3,0,2,0,129,255,255,0,0,0,0,0,0,0,0,0,0,8,6,0,1,8,28,24,16,0,59};
    ImgFrame *f = NULL, bmp;
    int n = 0;
    char err[120];
    uint8_t b[14 + 40 + 2 * 8]; /* 2x2, 24 bits, rows of 8 bytes, bottom-up */

    CHECK(imgDecodeGif(gif, sizeof gif, &f, &n, err, sizeof err) == 0 && n == 2);
    CHECK(f[0].w == 3 && f[0].h == 2 && f[0].delayCs == 10 && f[1].delayCs == 3);
    CHECK(f[0].rgba[0] == 255 && f[0].rgba[1] == 0 && f[0].rgba[2] == 0 && f[0].rgba[3] == 255);                          /* (0,0) red */
    CHECK(f[0].rgba[4] == 0 && f[0].rgba[6] == 255);                                                                      /* (1,0) blue */
    CHECK(f[0].rgba[(1 * 3 + 2) * 4 + 1] == 255 && f[0].rgba[(1 * 3 + 2) * 4] == 0);                                      /* (2,1) green */
    CHECK(f[1].rgba[0] == 255 && f[1].rgba[1] == 255 && f[1].rgba[2] == 0 && f[1].rgba[(1 * 3 + 2) * 4 + 1] == 255);      /* yellow everywhere */
    imgFramesFree(f, n);
    CHECK(imgDecodeGif(gif, 20, &f, &n, err, sizeof err) == -1 && f == NULL);
    CHECK(imgDecodeGif((const uint8_t *)"GIF89a\0\0\0\0\0\0\0", 13, &f, &n, err, sizeof err) == -1);
    memset(b, 0, sizeof b);
    b[0] = 'B'; b[1] = 'M'; b[10] = 14 + 40; b[14] = 40; b[18] = 2; b[22] = 2; b[26] = 1; b[28] = 24;
    b[54] = 0; b[55] = 0; b[56] = 255;  /* bottom row, left pixel: B 0 G 0 R 255 = red */
    b[57] = 255; b[58] = 0; b[59] = 0;  /* bottom row, right pixel: blue */
    b[62] = 0; b[63] = 255; b[64] = 0;  /* top row, left pixel: green */
    CHECK(imgDecodeBmp(b, sizeof b, &bmp, err, sizeof err) == 0 && bmp.w == 2 && bmp.h == 2);
    CHECK(bmp.rgba[(1 * 2 + 0) * 4] == 255 && bmp.rgba[(1 * 2 + 1) * 4 + 2] == 255 && bmp.rgba[1] == 255 && bmp.rgba[3] == 255); /* bottom-up rows land top-down */
    free(bmp.rgba);
    CHECK(imgDecodeBmp(b, 30, &bmp, err, sizeof err) == -1);

    /* robustness: every truncation, a lot of damaged copies and absurd sizes end cleanly (ok or an error with a reason; no crash, no read past the data: run under
       -fsanitize=address,undefined to see it), and the sizes that would ask for gigabytes are refused before anything is allocated */
    {
        size_t cut;
        unsigned long seed = 12345;
        int it, rejectedBig = 0, goodAfterDamage = 0;
        uint8_t gcopy[sizeof gif], bcopy[sizeof b], big[sizeof gif];

        for (cut = 0; cut < sizeof gif; cut++) {
            err[0] = '\0';
            if (imgDecodeGif(gif, cut, &f, &n, err, sizeof err) == 0) imgFramesFree(f, n);
            else CHECK(f == NULL && err[0] != '\0');
        }
        for (cut = 0; cut < sizeof b; cut++) {
            err[0] = '\0';
            if (imgDecodeBmp(b, cut, &bmp, err, sizeof err) == 0) free(bmp.rgba);
            else CHECK(bmp.rgba == NULL && err[0] != '\0');
        }
        for (it = 0; it < 6000; it++) {
            int k, flips = 1 + (int)(seed % 4);

            memcpy(gcopy, gif, sizeof gif);
            memcpy(bcopy, b, sizeof b);
            for (k = 0; k < flips; k++) {
                seed = seed * 1103515245UL + 12345UL;
                gcopy[(seed >> 8) % sizeof gif] ^= (uint8_t)(1u << ((seed >> 4) & 7));
                seed = seed * 1103515245UL + 12345UL;
                bcopy[(seed >> 8) % sizeof b] ^= (uint8_t)(1u << ((seed >> 4) & 7));
            }
            if (imgDecodeGif(gcopy, sizeof gcopy, &f, &n, err, sizeof err) == 0) { goodAfterDamage++; imgFramesFree(f, n); }
            if (imgDecodeBmp(bcopy, sizeof bcopy, &bmp, err, sizeof err) == 0) free(bmp.rgba);
        }
        CHECK(goodAfterDamage > 0); /* some flips only change colours: the loop is not just failing every time */
        /* a logical screen of 65535 x 65535 and one of 4096 x 4096 (16 M pixels: over the cap), a BMP of 100000 x 100000 and one of 4096 x 4096 */
        memcpy(big, gif, sizeof gif);
        big[6] = 0xFF; big[7] = 0xFF; big[8] = 0xFF; big[9] = 0xFF;
        rejectedBig += imgDecodeGif(big, sizeof big, &f, &n, err, sizeof err) == -1 && f == NULL;
        big[6] = 0x00; big[7] = 0x10; big[8] = 0x00; big[9] = 0x10;
        rejectedBig += imgDecodeGif(big, sizeof big, &f, &n, err, sizeof err) == -1 && f == NULL;
        memcpy(bcopy, b, sizeof b);
        bcopy[18] = 0xA0; bcopy[19] = 0x86; bcopy[20] = 0x01; bcopy[22] = 0xA0; bcopy[23] = 0x86; bcopy[24] = 0x01;
        rejectedBig += imgDecodeBmp(bcopy, sizeof bcopy, &bmp, err, sizeof err) == -1 && bmp.rgba == NULL;
        bcopy[18] = 0x00; bcopy[19] = 0x10; bcopy[20] = 0; bcopy[22] = 0x00; bcopy[23] = 0x10; bcopy[24] = 0;
        rejectedBig += imgDecodeBmp(bcopy, sizeof bcopy, &bmp, err, sizeof err) == -1 && bmp.rgba == NULL;
        CHECK(rejectedBig == 4);
        /* a BMP header of 20 bytes (neither 12 nor 40 or more) is refused, not read past its end */
        memcpy(bcopy, b, sizeof b);
        bcopy[14] = 20;
        CHECK(imgDecodeBmp(bcopy, sizeof bcopy, &bmp, err, sizeof err) == -1);
    }
}

static void testScriptPresets(void) {
    /* name, args, raw id/command/argument */
    static const struct { const char *name; long args[3]; int n; long raw[3]; } T[] = {
        {"balloon", {0x98, 0, 803}, 3, {803, 805, 0x98}},
        {"balloon", {2, 1, 805}, 3, {805, 807, 2}},
        {"balloon", {0xC, 0, 806}, 3, {806, 805, 0xC}},
        {"balloon", {7, 2, 804}, 3, {804, 1026, 7}},
        {"balloon", {7, 5, 803}, 3, {803, 1029, 7}},
        {"balloon", {0x98, 10, 806}, 3, {806, 1034, 0x98}},
        {"balloon-close", {2, 803}, 2, {803, 806, 2}},
        {"balloon-close", {0x98, 806}, 2, {806, 806, 0x98}},
        {"item-signal", {1, 2}, 2, {813, 824, 2}},
        {"item-signal", {2, 1}, 2, {813, 825, 1}},
        {"item-signal", {3, 2}, 2, {813, 842, 2}},
    };
    size_t i;
    long raw[3], back[3];
    const char *name;

    for (i = 0; i < sizeof T / sizeof T[0]; i++) {
        CHECK(scvPresetToRaw(T[i].name, T[i].args, T[i].n, raw) == 1);
        CHECK(raw[0] == T[i].raw[0] && raw[1] == T[i].raw[1] && raw[2] == T[i].raw[2]);
        name = scvPresetFromRaw(raw[0], raw[1], raw[2], back);
        CHECK(name != NULL && !strcmp(name, T[i].name) && !memcmp(back, T[i].args, (size_t)T[i].n * sizeof back[0]));
        {   /* and the game's parser reads the raw row as the same three words after the command word */
            char doc[160];
            ExtJson j;
            int16_t *w = NULL;
            int n = 0;
            char err[120] = "";
            snprintf(doc, sizeof doc, "{\"l\":[[\"command\", %ld, %ld, %ld], [\"end\"]]}", raw[0], raw[1], raw[2]);
            CHECK(extJsonParse((const uint8_t *)doc, strlen(doc), &j) == 0);
            CHECK(scScriptFromJson(extJsonGet(&j, "l"), &w, &n, err, sizeof err) == 0 && n >= 4 && w[1] == raw[0] && w[2] == raw[1] && w[3] == raw[2]);
            free(w);
            extJsonFree(&j);
        }
    }
    /* what does not match stays raw: a slot outside 803..806, a character past 0x31F, a command the presets do not name, a negative argument */
    CHECK(scvPresetFromRaw(807, 805, 2, back) != NULL && scvPresetFromRaw(803, 805, 0x320, back) == NULL); /* 807 is a stage's own command now (s785) */
    CHECK(scvPresetFromRaw(803, 808, 2, back) == NULL && scvPresetFromRaw(803, 1025, 2, back) == NULL && scvPresetFromRaw(803, 1035, 2, back) == NULL && scvPresetFromRaw(803, 1024, 2, back) == NULL && scvPresetFromRaw(813, 826, 2, back) == NULL && scvPresetFromRaw(813, 824, -1, back) == NULL);
    /* and a preset row with a value out of range does not compile */
    {
        long bad[3] = {2, 2, 803};
        long past[3] = {2, 11, 803};
        CHECK(scvPresetToRaw("balloon", past, 3, raw) == 0 && scvPresetToRaw("balloon", bad, 3, raw) == 1 && raw[1] == 1026); /* style 2 is the ladder prompt now */
        CHECK(scvPresetToRaw("nope", bad, 3, raw) == 0 && scvPresetToRaw("balloon-close", bad, 3, raw) == 0);
    }
    CHECK(scvKindFindFor(SCV_SCRIPT, "balloon") != NULL && scvKindFindFor(SCV_SCRIPT, "item-signal") != NULL && scvKindFindFor(SCV_SCRIPT, "balloon-close") != NULL);
}

/* The field commands of task 813, the lift and a stage's own commands: named in the editor, the same raw rows in the file (W24 unit 1). */
static void testFieldCommandPresets(void) {
    int i, j;
    long raw[3], back[3], args[3];
    const char *name;

    CHECK(scvFieldCommandCount() == SCV_FIELD_COMMANDS);
    for (i = 0; i < scvFieldCommandCount(); i++) {
        const long code = scvFieldCommandCode(i);

        CHECK(scvFieldCommandName(i) != NULL && scvFieldCommandName(i)[0] != 0 && code >= 0x337 && code <= 0x386);
        CHECK(code != 0x338 && code != 0x339 && code != 0x34A); /* the icons are item-signal */
        CHECK(scvFieldCommandFind(code) == i);
        for (j = 0; j < i; j++) CHECK(scvFieldCommandCode(j) != code && strcmp(scvFieldCommandName(j), scvFieldCommandName(i)) != 0);
        for (j = 1; j <= 2; j++) { /* the game ignores the argument: 2 in most scripts, 1 in a few: both come back as they were */
            args[0] = i; args[1] = j;
            CHECK(scvPresetToRaw("field-command", args, 2, raw) == 1 && raw[0] == 813 && raw[1] == code && raw[2] == j);
            name = scvPresetFromRaw(raw[0], raw[1], raw[2], back);
            CHECK(name != NULL && !strcmp(name, "field-command") && back[0] == i && back[1] == j);
        }
    }
    CHECK(scvFieldCommandFind(0x338) == -1 && scvFieldCommandFind(1) == -1 && scvFieldCommandFind(0x348) == -1);
    CHECK(scvFieldCommandCode(scvFieldCommandFind(0x337)) == 0x337 && !strcmp(scvFieldCommandName(scvFieldCommandFind(0x372)), "Shake the camera"));
    CHECK(scvPresetFromRaw(813, 1, 0, back) == NULL && scvPresetFromRaw(813, 0x366, -1, back) == NULL && scvPresetFromRaw(813, 0x387, 2, back) == NULL);
    args[0] = SCV_FIELD_COMMANDS; args[1] = 2;
    CHECK(scvPresetToRaw("field-command", args, 2, raw) == 0);
    args[0] = 0; args[1] = 65536;
    CHECK(scvPresetToRaw("field-command", args, 2, raw) == 0);
    /* the icons stay item-signal */
    CHECK((name = scvPresetFromRaw(813, 824, 2, back)) != NULL && !strcmp(name, "item-signal"));

    /* the lift (s260): up is 0x348 = 840, down 0x349 = 841 */
    args[0] = 0; args[1] = 2;
    CHECK(scvPresetToRaw("lift", args, 2, raw) == 1 && raw[0] == 826 && raw[1] == 840 && raw[2] == 2);
    args[0] = 1;
    CHECK(scvPresetToRaw("lift", args, 2, raw) == 1 && raw[1] == 841);
    CHECK((name = scvPresetFromRaw(826, 841, 2, back)) != NULL && !strcmp(name, "lift") && back[0] == 1 && back[1] == 2);
    args[0] = 2;
    CHECK(scvPresetToRaw("lift", args, 2, raw) == 0);
    CHECK((name = scvPresetFromRaw(826, 5, 2, back)) != NULL && !strcmp(name, "stage-command")); /* another command of the same id is the stage's own */

    /* a stage's own commands: the owner is named, the numbers are kept */
    CHECK(scvStageCommandOwner(800) == 780 && scvStageCommandOwner(802) == 780 && scvStageCommandOwner(807) == 785 && scvStageCommandOwner(816) == 415 &&
          scvStageCommandOwner(828) == 455 && scvStageCommandOwner(855) == 925 && scvStageCommandOwner(803) == 0 && scvStageCommandOwner(813) == 0 &&
          scvStageCommandOwner(799) == 0 && scvStageCommandOwner(856) == 0);
    CHECK((name = scvPresetFromRaw(848, 5, -3, back)) != NULL && !strcmp(name, "stage-command") && back[0] == 848 && back[1] == 5 && back[2] == -3);
    args[0] = 848; args[1] = 5; args[2] = -3;
    CHECK(scvPresetToRaw("stage-command", args, 3, raw) == 1 && raw[0] == 848 && raw[1] == 5 && raw[2] == -3);
    args[0] = 803;
    CHECK(scvPresetToRaw("stage-command", args, 3, raw) == 0); /* no stage owns the balloons */
    CHECK(scvPresetFromRaw(803, 808, 2, back) == NULL && scvPresetFromRaw(850, 70000, 2, back) == NULL);
    CHECK(scvKindFindFor(SCV_SCRIPT, "field-command") != NULL && scvKindFindFor(SCV_SCRIPT, "lift") != NULL && scvKindFindFor(SCV_SCRIPT, "stage-command") != NULL);
    CHECK(scvKindFindFor(SCV_SCRIPT, "field-command")->args[1].advanced == 1 && scvKindFindFor(SCV_SCRIPT, "field-command")->args[1].def == 2 && scvKindFindFor(SCV_SCRIPT, "field-command")->args[0].advanced == 0);
}

static void testStageCodes(void) {
    static const char doc[] = "{\"l\":[[\"flag\",\"1A:1F\",1],[\"item\",\"dw3:item/18\",0],[\"special\",\"0x13\",1],[\"raw\",\"0x1234\",7]]}";
    StageCodeEnv env;
    ExtJson j;
    uint16_t *w = NULL;
    int n = 0, k;
    char err[160] = "";
    ScBuf out = {0};

    memset(&env, 0, sizeof env);
    env.modOp = stubModOp;
    env.actOp = stubActOp;
    CHECK(extJsonParse((const uint8_t *)doc, strlen(doc), &j) == 0);
    CHECK(scListFromJson(&env, extJsonGet(&j, "l"), &w, &n, err, sizeof err) == 0 && n == 8);
    CHECK(scListToJson(&env, w, n, &out) == 0 && out.b != NULL && strstr(out.b, "[\"flag\", \"1A:1F\", 1]") != NULL && strstr(out.b, "[\"raw\", \"0x1234\", 7]") != NULL);
    scFree(&out);
    free(w);
    extJsonFree(&j);
    CHECK(scCmpByName(">=") == SC_CMP_GE && scModNameValid("a-b:x_1") && !scModNameValid("a:X") && !scModNameValid("nocolon"));

    CHECK(scvKindCount() > 20 && scvKindFind("mod-flag") != NULL && scvKindFind("nope") == NULL);
    for (k = 0; k < scvKindCount(); k++) {
        const ScvKind *kd = scvKindAt(k);
        char row[400];
        char *p = row;
        char list[460];
        int a;

        if (!strcmp(kd->name, "raw")) continue;
        p += sprintf(p, "[\"%s\"", kd->name);
        for (a = 0; a < kd->nargs; a++) {
            const ScvArg *ag = &kd->args[a];

            switch (ag->kind) {
            case SCV_NUMBER: case SCV_BOOL: p += sprintf(p, ", %ld", ag->kind == SCV_BOOL ? 1L : ag->def != 0 ? ag->def : ag->lo); break; /* a number starts at its def (W18: a battle music of 0 would stop the game) */
            case SCV_FLAG: p += sprintf(p, ", \"1A:1F\""); break;
            case SCV_ITEM: p += sprintf(p, ", \"dw3:item/18\""); break;
            case SCV_CARD: p += sprintf(p, ", \"dw3:card/3\""); break;
            case SCV_SPECIAL: p += sprintf(p, ", \"0x13\""); break;
            case SCV_MODNAME: p += sprintf(p, ", \"test:a\""); break;
            case SCV_COMPARE: p += sprintf(p, ", \"<=\""); break;
            case SCV_STAGE: p += sprintf(p, ", 330"); break;
            case SCV_ENCOUNTER: p += sprintf(p, ", 1"); break;
            case SCV_SOUND: p += sprintf(p, ", \"select\""); break;
            case SCV_EVENT: p += sprintf(p, ", 1"); break;
            case SCV_DUEL: p += sprintf(p, ", \"1:0\""); break;
            case SCV_HEXCODE: p += sprintf(p, ", \"0x1234\""); break;
            case SCV_TEXT: case SCV_CHOICE: break; /* script kinds only: no condition or action has them */
            }
        }
        sprintf(p, "]");
        sprintf(list, "{\"l\":[%s]}", row);
        CHECK(extJsonParse((const uint8_t *)list, strlen(list), &j) == 0);
        err[0] = 0;
        if (scListFromJson(&env, extJsonGet(&j, "l"), &w, &n, err, sizeof err) != 0) printf("vocabulary row %s rejected: %s\n", row, err);
        CHECK(n == 2);
        free(w);
        w = NULL;
        extJsonFree(&j);
    }
    /* the lists the Studio offers hold only kinds usable there */
    CHECK(scvKindFor(SCV_CONDITION, 0) != NULL && (scvKindFor(SCV_CONDITION, 0)->uses & SCV_CONDITION));
    CHECK(scvKindFor(SCV_ACTION, 0) != NULL && (scvKindFor(SCV_ACTION, 0)->uses & SCV_ACTION));
    testScriptPresets();
    testFieldCommandPresets();
}

int main(void) {
    testImageRead();
    testJson();
    testPng();
    testPngRgb();
    testLayers();
    testPack();
    testBackground();
    testStageCodes();
    if (fails) {
        printf("coretest: %d failure(s)\n", fails);
        return 1;
    }
    printf("coretest: ok\n");
    return 0;
}
