/* The Digimon Lab's picture sheet decoded from the player's disc (lab_sheet.h). */
#include "lab_sheet.h"

#include <stdlib.h>
#include <string.h>

#include "image_data.h"

#define PAGES 3 /* the picture texture is three pages of 128 pixels (64 halfwords) side by side */

typedef struct Want {
    uint8_t *tim[PAGES];
    size_t len[PAGES];
} Want;

static int u32at(const uint8_t *p, size_t n, size_t off, uint32_t *v) {
    if (off + 4 > n) return -1;
    *v = (uint32_t)p[off] | (uint32_t)p[off + 1] << 8 | (uint32_t)p[off + 2] << 16 | (uint32_t)p[off + 3] << 24;
    return 0;
}

static int s16at(const uint8_t *p, size_t n, size_t off, int *v) {
    if (off + 2 > n) return -1;
    *v = (int16_t)(p[off] | p[off + 1] << 8);
    return 0;
}

static int visit(void *ctx, const int *chain, int depth, const uint8_t *tim, size_t len) {
    Want *w = ctx;

    if (depth != 1 || chain[0] < 0 || chain[0] >= PAGES || w->tim[chain[0]] != NULL) return 0;
    w->tim[chain[0]] = malloc(len);
    if (w->tim[chain[0]] != NULL) {
        memcpy(w->tim[chain[0]], tim, len);
        w->len[chain[0]] = len;
    }
    return 0;
}

int labSheetFrame(const uint8_t *sheetFile, size_t sheetLen, const uint8_t *texFile, size_t texLen, int frame, uint8_t rgba[LAB_SHEET_SIDE * LAB_SHEET_SIDE * 4]) {
    uint32_t base, po, io, fo;
    size_t ids;
    int count = 0, i, found = -1, part, u, v, row, x, y, rc = -1;
    Want w;
    ImgTim pg[PAGES];

    memset(&w, 0, sizeof w);

    if (frame < 0 || sheetFile == NULL || texFile == NULL || u32at(sheetFile, sheetLen, 4, &base) != 0 || u32at(sheetFile, sheetLen, base, &po) != 0 ||
        u32at(sheetFile, sheetLen, base + 4, &io) != 0) {
        return -1;
    }
    ids = base + io;
    for (i = 0; ids + (size_t)i < sheetLen && sheetFile[ids + i] != 255; i++) {
        if (sheetFile[ids + i] == frame) found = i;
        count++;
    }
    if (found < 0 || u32at(sheetFile, sheetLen, base + 8 + 4 * (size_t)found, &fo) != 0) return -1;
    /* frame list: parts, CLUT row, opacity, then (part index, x, y) */
    if (s16at(sheetFile, sheetLen, base + fo, &i) != 0 || i < 1 || s16at(sheetFile, sheetLen, base + fo + 6, &part) != 0) return -1;
    if (s16at(sheetFile, sheetLen, base + fo + 2, &row) != 0) return -1;
    if (s16at(sheetFile, sheetLen, base + po + 14 * (size_t)part + 0, &u) != 0 || s16at(sheetFile, sheetLen, base + po + 14 * (size_t)part + 2, &v) != 0 ||
        s16at(sheetFile, sheetLen, base + po + 14 * (size_t)part + 10, &i) != 0) {
        return -1;
    }
    row += i - 256; /* the alternate CLUT area starts at row -256 of the drawer */
    /* entry 2 of the texture archive is itself an archive of the three pages: an 8-bit TIM with the 54 palettes, then two raw pages */
    if (u32at(texFile, texLen, 8, &fo) == 0 && fo < texLen) imgWalk(texFile + fo, texLen - fo, visit, &w);
    for (i = 0; i < PAGES; i++) {
        if (w.tim[i] == NULL || imgTimParse(w.tim[i], w.len[i], &pg[i]) != 0) break;
    }
    if (i == PAGES && pg[0].mode == 1 && pg[0].clut != NULL && pg[0].cw >= 256 && row >= 0 && row < pg[0].ch && u >= 0 && v >= 0 && v + LAB_SHEET_SIDE <= pg[0].ih &&
        u + LAB_SHEET_SIDE <= PAGES * 128) {
        for (y = 0; y < LAB_SHEET_SIDE; y++) {
            for (x = 0; x < LAB_SHEET_SIDE; x++) {
                int px = u + x, k = px / 128;
                int idx = pg[k].img[(size_t)(v + y) * 128 + (size_t)(px % 128)];
                const uint8_t *c = pg[0].clut + ((size_t)row * (size_t)pg[0].cw + (size_t)idx) * 2;
                uint16_t col = (uint16_t)(c[0] | c[1] << 8);
                uint8_t rgb[3], a;

                imgColor(col, rgb, &a);
                memcpy(rgba + 4 * (y * LAB_SHEET_SIDE + x), rgb, 3);
                rgba[4 * (y * LAB_SHEET_SIDE + x) + 3] = a ? 255 : 0;
            }
        }
        rc = 0;
    }
    for (i = 0; i < PAGES; i++) free(w.tim[i]);
    (void)count;
    return rc;
}
