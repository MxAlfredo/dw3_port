/*
 * Host test of the Digimon Lab picture of a mod's form (World Editor W34j): shim/partner_art.c paLabFromPngFit (32x32, 16 colours, index 0 transparent) and
 * the sheet decoder shim/lab_sheet.c. No game and no window; the sheet is only decoded when DW3_LAB_SHEET names a folder with the disc's files f709.bin
 * (the lab's sheet archive) and f710.bin (its textures), as `file_dump` writes them.
 *
 * Exit 0: every check held.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/png_write.h"
#include "shim/lab_sheet.h"
#include "shim/partner_art.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stdout, "labpictest: FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

/* a w x h indexed PNG whose pixel (x, y) is (x + y) % n, palette of n colours, index 0 transparent */
static int makePng(int w, int h, int n, uint8_t **png, size_t *len) {
    uint8_t *px = malloc((size_t)w * (size_t)h), rgb[256 * 3], alpha[1] = {0};
    int x, y, i, rc;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) px[y * w + x] = (uint8_t)((x + y) % n);
    }
    for (i = 0; i < n; i++) {
        rgb[3 * i] = (uint8_t)(i * 255 / (n > 1 ? n - 1 : 1));
        rgb[3 * i + 1] = (uint8_t)(255 - i * 255 / (n > 1 ? n - 1 : 1));
        rgb[3 * i + 2] = (uint8_t)(i * 7);
    }
    rc = pngWriteIndexed(px, w, h, n > 16 ? 8 : 4, rgb, n, alpha, 1, png, len);
    free(px);
    return rc;
}

static uint8_t *readAll(const char *dir, const char *name, size_t *len) {
    char path[600];
    FILE *f;
    uint8_t *b;

    snprintf(path, sizeof path, "%s/%s", dir, name);
    f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    *len = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(*len);
    if (fread(b, 1, *len, f) != *len) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

int main(void) {
    uint8_t *png;
    size_t len;
    PaArt a;
    char why[200];
    int reduced;
    const char *sheet = getenv("DW3_LAB_SHEET");

    /* a 32x32 picture of 8 colours: one cell, palette and texels as the portrait's, index 0 transparent */
    CHECK(makePng(32, 32, 8, &png, &len) == 0);
    CHECK(paLabFromPngFit(png, len, &a, &reduced, why, sizeof why) == 0);
    CHECK(reduced == 0 && a.cells == 1 && a.w == 32 && a.h == 32 && a.rowHw == 8);
    CHECK(a.pal[0] == 0 && a.pal[7] != 0);
    CHECK(a.img[0] == 0x3210); /* texels 0,1,2,3 of row 0 in nibbles 0..3 */
    CHECK(a.img[8 * 5 + 1] == (uint16_t)(((9) % 8) | (((10) % 8) << 4) | (((11) % 8) << 8) | (((12) % 8) << 12))); /* row 5, texels 4..7 */
    paFree(&a);
    free(png);

    /* more than 16 colours: merged to 16, and said how many it had */
    CHECK(makePng(32, 32, 40, &png, &len) == 0);
    CHECK(paLabFromPngFit(png, len, &a, &reduced, why, sizeof why) == 0);
    CHECK(reduced == 40 && a.cells == 1);
    paFree(&a);
    free(png);

    /* a wrong size is refused, in words */
    CHECK(makePng(64, 32, 8, &png, &len) == 0);
    CHECK(paLabFromPngFit(png, len, &a, &reduced, why, sizeof why) != 0);
    CHECK(strstr(why, "32x32") != NULL && strstr(why, "64x32") != NULL);
    free(png);
    CHECK(makePng(32, 28, 8, &png, &len) == 0);
    CHECK(paLabFromPngFit(png, len, &a, &reduced, why, sizeof why) != 0);
    free(png);
    CHECK(paLabFromPngFit((const uint8_t *)"not a png", 9, &a, &reduced, why, sizeof why) != 0);

    if (sheet != NULL && sheet[0] != 0) {
        size_t n9 = 0, n10 = 0;
        uint8_t *f9 = readAll(sheet, "f709.bin", &n9), *f10 = readAll(sheet, "f710.bin", &n10);
        uint8_t px[LAB_SHEET_SIDE * LAB_SHEET_SIDE * 4];
        int f, i, opaque, ok = 0;
        const char *out = getenv("DW3_LAB_SHEET_OUT");
        uint8_t *contact = out != NULL ? calloc(8 * LAB_SHEET_SIDE * 7 * LAB_SHEET_SIDE, 3) : NULL;

        CHECK(f9 != NULL && f10 != NULL);
        for (f = 0; f9 != NULL && f10 != NULL && f < LAB_SHEET_FRAMES; f++) {
            if (labSheetFrame(f9, n9, f10, n10, f, px) != 0) continue; 
            for (i = 0, opaque = 0; i < LAB_SHEET_SIDE * LAB_SHEET_SIDE; i++) opaque += px[4 * i + 3] != 0;
            CHECK(opaque > 100);
            ok++;
            if (contact != NULL) { /* a contact sheet for a look: 8 frames a row, on grey */
                int x, y;

                for (y = 0; y < LAB_SHEET_SIDE; y++) {
                    for (x = 0; x < LAB_SHEET_SIDE; x++) {
                        const uint8_t *c = px + 4 * (y * LAB_SHEET_SIDE + x);
                        uint8_t *o = contact + 3 * ((size_t)((f / 8) * LAB_SHEET_SIDE + y) * 8 * LAB_SHEET_SIDE + (size_t)((f % 8) * LAB_SHEET_SIDE + x));

                        o[0] = c[3] ? c[0] : 90;
                        o[1] = c[3] ? c[1] : 90;
                        o[2] = c[3] ? c[2] : 90;
                    }
                }
            }
        }
        CHECK(ok == LAB_SHEET_FRAMES);
        CHECK(labSheetFrame(f9, n9, f10, n10, 200, px) != 0);
        if (contact != NULL) {
            uint8_t *o = NULL;
            size_t n = 0;
            FILE *f2;

            if (pngWriteRgb(contact, 8 * LAB_SHEET_SIDE, 7 * LAB_SHEET_SIDE, &o, &n) == 0 && (f2 = fopen(out, "wb")) != NULL) {
                fwrite(o, 1, n, f2);
                fclose(f2);
            }
            free(o);
            free(contact);
        }
        free(f9);
        free(f10);
        printf("labpictest: lab sheet decoded (%d frames)\n", ok);
    }
    if (failures) {
        fprintf(stdout, "labpictest: %d check(s) failed\n", failures);
        return 1;
    }
    fprintf(stdout, "labpictest: ok\n");
    return 0;
}
