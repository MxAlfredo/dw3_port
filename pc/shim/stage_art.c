/*
 * Art by reference for new stages: see stage_art.h (ADR-021).
 */
#include "stage_art.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/json.h"
#include "../core/map_pack.h"
#include "../core/png_read.h"
#include "text_data.h"

#define TILE 128

static void say(char *err, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void say(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;

    if (!err || !cap) return;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

static void note(SaNote fn, void *ud, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void note(SaNote fn, void *ud, const char *fmt, ...) {
    char line[400];
    va_list ap;

    if (!fn) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    fn(ud, line);
}

/* a 15-bit colour of 8-bit channels, the opaque bit set */
static uint16_t word555(unsigned r, unsigned g, unsigned b) {
    return (uint16_t)(0x8000u | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

/* the colour of palette entry i of an indexed PNG: a tRNS entry of 0 is the transparent word 0 */
static uint16_t paletteWord(const PngImage *im, int i) {
    if (i >= im->nPal) return 0;
    if (i < im->nAlpha && im->alpha[i] == 0) return 0;
    return word555(im->rgb[i * 3], im->rgb[i * 3 + 1], im->rgb[i * 3 + 2]);
}

/* ---- 1. background parts ---- */

void saBackgroundFree(SaBackground *b) {
    free(b->words);
    memset(b, 0, sizeof *b);
}

/* the exported background of an original stage (<data>/stages/s<nnn>/background.png, truecolor): 0, or -1 when the player's data has none */
static int readSource(const char *dataDir, int stage, PngImage *im) {
    char path[1500], why[80];
    uint8_t *bytes = NULL;
    size_t len = 0;
    int rc;

    memset(im, 0, sizeof *im);
    if (dataDir == NULL) return -1;
    snprintf(path, sizeof path, "%s/stages/s%03d/background.png", dataDir, stage);
    if (tdReadFile(path, &bytes, &len) != 0) return -1;
    rc = pngReadPicture(bytes, len, im, why, sizeof why);
    free(bytes);
    if (rc != 0) {
        pngImageFree(im);
        return -1;
    }
    if (im->rgbPx == NULL && im->px == NULL) return -1;
    return 0;
}

int saHasSource(const char *dataDir, int stage) {
    PngImage im;
    int ok = readSource(dataDir, stage, &im) == 0;

    if (ok) pngImageFree(&im);
    return ok;
}

/* the colour of pixel i of a source picture (truecolor, or indexed with a palette) */
static uint16_t sourceWord(const PngImage *im, size_t i) {
    if (im->rgbPx != NULL) return word555(im->rgbPx[i * 3], im->rgbPx[i * 3 + 1], im->rgbPx[i * 3 + 2]);
    return paletteWord(im, im->px[i]);
}

int saComposeBackground(const char *dataDir, const char *dir, const PngImage *own, int borrowed, int mapW, int mapH, const CoreBackgroundPart *parts, int nParts,
                        int (*stageExists)(int), SaBackground *out, int *drawn, SaNote noteFn, void *ud, char *err, size_t cap) {
    PngImage base, src, mask, mat;
    uint16_t *w;
    size_t n = (size_t)mapW * (size_t)mapH, i;
    int p, y, x, srcStage = -1; /* the stage whose picture `src` holds: parts that borrow from the same stage decode it once, not once each */

    memset(out, 0, sizeof *out);
    memset(&base, 0, sizeof base);
    memset(&src, 0, sizeof src);
    memset(&mat, 0, sizeof mat);
    if (drawn != NULL) *drawn = 0;
    w = (uint16_t *)calloc(n, sizeof *w);
    if (w == NULL) {
        say(err, cap, "out of memory");
        return -1;
    }
    if (own != NULL && own->px != NULL) {
        if (own->w != mapW || own->h != mapH) {
            say(err, cap, "the picture is %d x %d and the map %d x %d", own->w, own->h, mapW, mapH);
            goto fail;
        }
        for (i = 0; i < n; i++) w[i] = paletteWord(own, own->px[i]);
    } else {
        if (readSource(dataDir, borrowed, &base) != 0) {
            say(err, cap, "the picture of the stage %d (\"background\") is not in your exported data (stages/s%03d/background.png): run the game once so it writes it", borrowed, borrowed);
            goto fail;
        }
        if (base.w != mapW || base.h != mapH) {
            say(err, cap, "the stage %d's picture is %d x %d and this stage's map is %d x %d: a borrowed background needs the same size", borrowed, base.w, base.h, mapW, mapH);
            pngImageFree(&base);
            goto fail;
        }
        for (i = 0; i < n; i++) w[i] = sourceWord(&base, i);
        pngImageFree(&base);
    }
    for (p = 0; p < nParts; p++) {
        const CoreBackgroundPart *q = &parts[p];
        const uint8_t *mk = NULL;
        const PngImage *pic = &src; /* where the part's pixels come from: the original's picture or the material's */

        memset(&mask, 0, sizeof mask);
        if (q->material[0] == '\0' && (q->stage >= 100000 || (stageExists != NULL && !stageExists(q->stage)))) {
            say(err, cap, "/backgroundParts/%d: the stage %d is not a stage of the game", p, q->stage);
            goto fail;
        }
        if (q->mask[0] != '\0') {
            char path[1500], why[80];
            uint8_t *bytes = NULL;
            size_t len = 0;

            snprintf(path, sizeof path, "%s/%s", dir, q->mask);
            if (tdReadFile(path, &bytes, &len) != 0) {
                say(err, cap, "/backgroundParts/%d: the mask %s is not in the stage's folder", p, q->mask);
                goto fail;
            }
            if (pngReadIndexed(bytes, len, &mask, why, sizeof why) != 0) {
                free(bytes);
                say(err, cap, "/backgroundParts/%d: the mask %s is not an indexed PNG (%s)", p, q->mask, why);
                goto fail;
            }
            free(bytes);
            if (mask.w != q->fw || mask.h != q->fh) {
                say(err, cap, "/backgroundParts/%d: the mask %s is %d x %d and the part %d x %d", p, q->mask, mask.w, mask.h, q->fw, q->fh);
                pngImageFree(&mask);
                goto fail;
            }
            mk = mask.px;
        }
        if (q->material[0] != '\0') { /* the mod's own tiling picture (W16c): a missing one is skipped with a note, like an original that is not exported */
            char base[1500], file[1560], why[80];
            uint8_t *bytes = NULL;
            size_t len = 0;

            pngImageFree(&mat);
            memset(&mat, 0, sizeof mat);
            if (coreMaterialPath(dir, q->material, base, sizeof base) != 0 || (snprintf(file, sizeof file, "%s.png", base), tdReadFile(file, &bytes, &len)) != 0) {
                note(noteFn, ud, "/backgroundParts/%d: the material %s is not in the mod's materials folder: the part is skipped and stays empty", p, q->material);
                pngImageFree(&mask);
                continue;
            }
            if (pngReadIndexed(bytes, len, &mat, why, sizeof why) != 0 || !coreMaterialSizeOk(mat.w, mat.h)) {
                free(bytes);
                say(err, cap, "/backgroundParts/%d: the material %s is not an indexed square PNG of 8, 16, 32, 64 or 128 px", p, q->material);
                pngImageFree(&mat);
                pngImageFree(&mask);
                goto fail;
            }
            free(bytes);
            pic = &mat;
        } else if (q->stage != srcStage) {
            pngImageFree(&src);
            memset(&src, 0, sizeof src);
            srcStage = -1;
            if (readSource(dataDir, q->stage, &src) != 0) {
                note(noteFn, ud, "/backgroundParts/%d: the picture of the stage %d is not in your exported data (stages/s%03d/background.png): the part is skipped and stays empty", p, q->stage, q->stage);
                pngImageFree(&mask);
                continue;
            }
            srcStage = q->stage;
        }
        if ((long long)q->fx + q->fw > pic->w || (long long)q->fy + q->fh > pic->h || q->fw == 0 || q->fh == 0) {
            if (q->material[0] != '\0')
                say(err, cap, "/backgroundParts/%d: the rectangle [%d, %d, %d, %d] does not fit the material %s (%d x %d)", p, q->fx, q->fy, q->fw, q->fh, q->material, pic->w, pic->h);
            else
                say(err, cap, "/backgroundParts/%d: the rectangle [%d, %d, %d, %d] reaches outside the picture of the stage %d (%d x %d)", p, q->fx, q->fy, q->fw, q->fh, q->stage, pic->w, pic->h);
            pngImageFree(&mask);
            goto fail;
        }
        /* "repeat": the rectangle is drawn rx x ry times side by side (the texture brush paints a floor of one tile in one part) */
        for (y = 0; y < q->fh * (q->ry > 1 ? q->ry : 1); y++) {
            for (x = 0; x < q->fw * (q->rx > 1 ? q->rx : 1); x++) {
                int sx = x % q->fw, sy = y % q->fh;
                size_t si = (size_t)(q->fy + sy) * (size_t)pic->w + (size_t)(q->fx + sx);
                size_t di = (size_t)(q->ty + y) * (size_t)mapW + (size_t)(q->tx + x);

                if (mk != NULL && mk[(size_t)sy * (size_t)q->fw + (size_t)sx] == 0) continue;
                if ((q->tx + x) >= mapW || (q->ty + y) >= mapH) continue; /* the core already refuses a part that leaves the map */
                w[di] = sourceWord(pic, si);
            }
        }
        if (drawn != NULL) (*drawn)++;
        pngImageFree(&mask);
    }
    pngImageFree(&src);
    pngImageFree(&mat);
    out->w = mapW;
    out->h = mapH;
    out->words = w;
    return 0;
fail:
    pngImageFree(&src);
    pngImageFree(&mat);
    free(w);
    return -1;
}

typedef struct Colour {
    uint16_t word;
    int count;
    int slot; /* its index in the tile's palette */
} Colour;

static int cmpWord(const void *a, const void *b) {
    return (int)((const Colour *)a)->word - (int)((const Colour *)b)->word;
}

static int cmpCount(const void *a, const void *b) {
    const Colour *x = (const Colour *)a, *y = (const Colour *)b;

    return y->count != x->count ? y->count - x->count : (int)x->word - (int)y->word;
}

static int channelGap(uint16_t a, uint16_t b) {
    int dr = (int)(a & 31) - (int)(b & 31), dg = (int)((a >> 5) & 31) - (int)((b >> 5) & 31), db = (int)((a >> 10) & 31) - (int)((b >> 10) & 31);

    return dr * dr + dg * dg + db * db;
}

/* The palette of one tile: its distinct colours, and when there are more than a tile's CLUT holds the 256 most used (the rest take the nearest of them). Fills the tile's
   indices in pix and its CLUT; returns the number of distinct colours the tile had, or -1 on no memory. */
static int tilePalette(const SaBackground *bg, int tx, int ty, uint8_t *pix, uint16_t *clut) {
    Colour *list = (Colour *)malloc(sizeof *list * TILE * TILE);
    int n = 0, i, k, y, x, distinct;

    if (list == NULL) return -1;
    for (y = 0; y < TILE; y++) {
        for (x = 0; x < TILE; x++) {
            list[y * TILE + x].word = bg->words[(size_t)(ty * TILE + y) * (size_t)bg->w + (size_t)(tx * TILE + x)];
            list[y * TILE + x].count = 1;
        }
    }
    qsort(list, TILE * TILE, sizeof *list, cmpWord);
    for (i = 0; i < TILE * TILE; i++) { /* the runs of one colour: n distinct entries, sorted by word */
        if (n > 0 && list[n - 1].word == list[i].word) list[n - 1].count++;
        else list[n++] = (Colour){list[i].word, 1, -1};
    }
    distinct = n;
    if (n <= MP_CLUT) {
        for (i = 0; i < n; i++) {
            list[i].slot = i;
            clut[i] = list[i].word;
        }
    } else {
        Colour *byCount = (Colour *)malloc(sizeof *byCount * (size_t)n);

        if (byCount == NULL) {
            free(list);
            return -1;
        }
        memcpy(byCount, list, sizeof *byCount * (size_t)n);
        qsort(byCount, (size_t)n, sizeof *byCount, cmpCount);
        for (i = 0; i < MP_CLUT; i++) clut[i] = byCount[i].word;
        for (i = 0; i < n; i++) { /* a colour that is in the palette is its own slot; the others take the nearest one */
            int best = 0, gap = 1 << 30;

            for (k = 0; k < MP_CLUT; k++) {
                int g = channelGap(list[i].word, clut[k]);

                if (g < gap) {
                    gap = g;
                    best = k;
                }
            }
            list[i].slot = best;
        }
        free(byCount);
    }
    for (y = 0; y < TILE; y++) {
        for (x = 0; x < TILE; x++) {
            uint16_t w = bg->words[(size_t)(ty * TILE + y) * (size_t)bg->w + (size_t)(tx * TILE + x)];
            int lo = 0, hi = n - 1;

            while (lo < hi) { /* the colour in the sorted distinct list */
                int mid = (lo + hi) / 2;

                if (list[mid].word < w) lo = mid + 1;
                else hi = mid;
            }
            pix[y * TILE + x] = (uint8_t)list[lo].slot;
        }
    }
    free(list);
    return distinct;
}

int saBuildPack(const SaBackground *bg, uint8_t **pack, size_t *packLen, SaNote noteFn, void *ud, char *err, size_t cap) {
    int tw = bg->w / TILE, th = bg->h / TILE, n = tw * th, t, rc;
    uint8_t **blocks = (uint8_t **)calloc((size_t)n, sizeof *blocks);
    size_t *lens = (size_t *)calloc((size_t)n, sizeof *lens);
    uint8_t *pix = (uint8_t *)malloc((size_t)TILE * TILE);
    int ok = 0;

    if (blocks == NULL || lens == NULL || pix == NULL) {
        say(err, cap, "out of memory");
        goto done;
    }
    for (t = 0; t < n; t++) {
        MpTile tile;
        uint16_t palette[MP_CLUT];
        int colours;

        memset(palette, 0, sizeof palette);
        colours = tilePalette(bg, t % tw, t / tw, pix, palette);
        if (colours < 0) {
            say(err, cap, "out of memory");
            goto done;
        }
        if (colours > MP_CLUT) {
            note(noteFn, ud, "the tile at column %d, row %d of the picture (pixels %d to %d, %d to %d) has %d colours once the parts are drawn: a 128 x 128 tile has one palette of %d: the %d least used colours are skipped and their pixels take the nearest of the others",
                 t % tw, t / tw, (t % tw) * TILE, (t % tw) * TILE + TILE - 1, (t / tw) * TILE, (t / tw) * TILE + TILE - 1, colours, MP_CLUT, colours - MP_CLUT);
        }
        memset(&tile, 0, sizeof tile);
        mpTileSimple(&tile, TILE, TILE, pix); /* clears the tile: the palette goes in after */
        memcpy(tile.clut, palette, sizeof palette);
        tile.rle = 1;
        rc = mpTileEncode(&tile, &blocks[t], &lens[t]);
        if (rc != MP_OK) {
            say(err, cap, "tile %d: %s", t, mpErrorText(rc));
            goto done;
        }
    }
    rc = mpPackBuild(tw, th, 0, (const uint8_t *const *)blocks, lens, pack, packLen);
    if (rc != MP_OK) {
        say(err, cap, "the tiles do not fit a PACK: %s", mpErrorText(rc));
        goto done;
    }
    ok = 1;
done:
    if (blocks != NULL) {
        for (t = 0; t < n; t++) free(blocks[t]);
    }
    free(blocks);
    free(lens);
    free(pix);
    return ok ? 0 : -1;
}

/* ---- 2. several object sheets ---- */

typedef struct Piece {
    int sheet;
    char file[64];
    int w, h, mode; /* mode 0: 4-bit, 1: 8-bit */
    uint8_t *px;
    uint16_t pal[256];
    int page, col, row; /* where the pixels go: halfword column of the page and row */
    int palPage, palCol, palRow; /* 4-bit: where the 16 halfwords go; 8-bit: palRow is the row of the alternate CLUT area */
    int used;
} Piece;

typedef struct Use {
    int piece, slot, x, y, rate;
} Use;

typedef struct MFrame {
    Use *use;
    int n, cap;
    int sheet, srcId; /* where it came from (sheet stage, frame id) */
} MFrame;

typedef struct Doc { /* the exported objects.json of one sheet, as far as the merge needs it */
    int stage;
    ExtJson root;
    int ok;
} Doc;

static void pieceFree(Piece *p) {
    free(p->px);
}

static int rateOf(const char *blend) {
    static const char *const names[] = {"average", "add", "subtract", "quarter"};
    int i;

    for (i = 0; blend != NULL && i < 4; i++) {
        if (!strcmp(blend, names[i])) return i;
    }
    return -1;
}

static int docLoad(const char *dataDir, int stage, Doc *d, const char **why) {
    char path[1500];
    uint8_t *bytes = NULL;
    size_t len = 0;
    const ExtJson *pieces;

    memset(d, 0, sizeof *d);
    d->stage = stage;
    snprintf(path, sizeof path, "%s/stages/s%03d/objects/objects.json", dataDir != NULL ? dataDir : "", stage);
    if (dataDir == NULL || tdReadFile(path, &bytes, &len) != 0) {
        *why = "its exported objects (stages/s<nnn>/objects/objects.json) are not in your data: run the game once so it writes them";
        return -1;
    }
    if (extJsonParse(bytes, len, &d->root) != 0) {
        free(bytes);
        *why = "its objects.json is not JSON";
        return -1;
    }
    free(bytes);
    pieces = extJsonGet(&d->root, "pieces");
    if (extJsonGet(&d->root, "unexported") != NULL || pieces == NULL || pieces->t != 4) {
        extJsonFree(&d->root);
        memset(&d->root, 0, sizeof d->root);
        *why = "the game has no object pieces for it (its objects.json says \"unexported\")";
        return -1;
    }
    d->ok = 1;
    return 0;
}

static int pieceLoad(const char *dataDir, int stage, const ExtJson *pj, Piece *p, char *err, size_t cap) {
    char path[1500], why[80];
    const ExtJson *f = extJsonGet(pj, "file"), *mode = extJsonGet(pj, "mode");
    uint8_t *bytes = NULL;
    size_t len = 0;
    PngImage im;
    int i;

    memset(p, 0, sizeof *p);
    p->sheet = stage;
    snprintf(p->file, sizeof p->file, "%s", f->str);
    snprintf(path, sizeof path, "%s/stages/s%03d/objects/%s", dataDir, stage, f->str);
    if (tdReadFile(path, &bytes, &len) != 0) {
        say(err, cap, "the piece stages/s%03d/objects/%s is not in your data", stage, f->str);
        return -1;
    }
    if (pngReadIndexed(bytes, len, &im, why, sizeof why) != 0) {
        free(bytes);
        say(err, cap, "the piece stages/s%03d/objects/%s is not an indexed PNG (%s)", stage, f->str, why);
        return -1;
    }
    free(bytes);
    p->mode = mode != NULL && mode->str != NULL && !strcmp(mode->str, "8bit") ? 1 : 0;
    p->w = im.w;
    p->h = im.h;
    if (im.w < 1 || im.h < 1 || im.w > (p->mode ? 128 : 256) || im.h > SA_PAGE_H || im.nPal > (p->mode ? 256 : 16)) {
        say(err, cap, "the piece stages/s%03d/objects/%s (%d x %d, %d colours) does not fit a page of %s texels", stage, f->str, im.w, im.h, im.nPal, p->mode ? "128 x 256 8-bit" : "256 x 256 4-bit");
        pngImageFree(&im);
        return -1;
    }
    p->px = im.px; /* taken over */
    im.px = NULL;
    for (i = 0; i < (p->mode ? 256 : 16); i++) p->pal[i] = paletteWord(&im, i);
    pngImageFree(&im);
    return 0;
}

/* ---- the pages ---- */

typedef struct Atlas {
    uint8_t used[SA_PAGES][SA_PAGE_H][SA_PAGE_W]; /* halfwords taken */
    uint16_t px[SA_PAGES][SA_PAGE_H * SA_PAGE_W];
    int pages;      /* highest page used + 1 */
    uint16_t clut[SA_CLUT_ROWS][256];
    int clutRows;
} Atlas;

static int rectFree(const Atlas *a, int page, int col, int row, int hw, int rows) {
    int y, x;

    if (col + hw > SA_PAGE_W || row + rows > SA_PAGE_H) return 0;
    for (y = row; y < row + rows; y++) {
        for (x = col; x < col + hw; x++) {
            if (a->used[page][y][x]) return 0;
        }
    }
    return 1;
}

static void rectTake(Atlas *a, int page, int col, int row, int hw, int rows) {
    int y;

    for (y = row; y < row + rows; y++) memset(&a->used[page][y][col], 1, (size_t)hw);
    if (page + 1 > a->pages) a->pages = page + 1;
}

/* first fit; `step` is the alignment of the column (4-bit palettes sit on a multiple of 16 halfwords: a CLUT's x is) */
static int place(Atlas *a, int hw, int rows, int step, int *page, int *col, int *row) {
    int p, r, c;

    for (p = 0; p < SA_PAGES; p++) {
        for (r = 0; r + rows <= SA_PAGE_H; r++) {
            for (c = 0; c + hw <= SA_PAGE_W; c += step) {
                if (rectFree(a, p, c, r, hw, rows)) {
                    rectTake(a, p, c, r, hw, rows);
                    *page = p;
                    *col = c;
                    *row = r;
                    return 0;
                }
            }
        }
    }
    return -1;
}

static void putU16(uint8_t *o, unsigned v) {
    o[0] = (uint8_t)v;
    o[1] = (uint8_t)(v >> 8);
}

static void putU32(uint8_t *o, uint32_t v) {
    putU16(o, v & 0xFFFF);
    putU16(o + 2, v >> 16);
}

void saSheetsFree(SaSheets *m) {
    free(m->sheet);
    free(m->images);
    free(m->frame);
    free(m->first);
    free(m->last);
    memset(m, 0, sizeof *m);
}

/* the frames of sheet `sheet` an object needs: its frame, and the frames of its cycle */
typedef struct Need {
    int sheet, lo, hi; /* the lowest and highest frame the objects use (hi < 0: none) */
    int16_t id[256];         /* merged id of each frame the objects use, -1 for the others: the used frames take consecutive ids in the order of their own, so a cycle (a run of ids) stays a run */
} Need;

static int cmpUse(const void *a, const void *b) {
    return ((const Use *)a)->slot - ((const Use *)b)->slot;
}

static int addUse(MFrame *f, const Use *u) {
    if (f->n == f->cap) {
        Use *g = (Use *)realloc(f->use, sizeof *g * (size_t)(f->cap ? f->cap * 2 : 4));

        if (g == NULL) return -1;
        f->use = g;
        f->cap = f->cap ? f->cap * 2 : 4;
    }
    f->use[f->n++] = *u;
    return 0;
}

static int itemNumber(const CoreItem *it, const char *key, int def) {
    const ExtJson *j = extJsonGet(&it->rest, key);

    return j != NULL && j->t == 0 ? (int)j->num : def;
}

int saMergeSheets(const char *dataDir, const CoreStage *s, int (*stageExists)(int), SaSheets *out, SaNote noteFn, void *ud, char *err, size_t cap) {
    int sheets[SA_MAX_SHEETS + 1], nSheets, i, k, f, total = 0, rc = -1;
    Need need[SA_MAX_SHEETS];
    Doc docs[64];
    Piece *pieces = NULL;
    int nPieces = 0, capPieces = 0;
    MFrame *frames = NULL;
    Atlas *atlas = NULL;
    uint8_t *sheet = NULL, *images = NULL;
    size_t sheetLen = 0, imagesLen = 0, pos;
    int nParts = 0;

    memset(out, 0, sizeof *out);
    memset(docs, 0, sizeof docs);
    nSheets = coreStageSheets(s, sheets, SA_MAX_SHEETS + 1);
    out->nObjects = s->objects.n;
    out->frame = (int *)malloc(sizeof(int) * (size_t)(s->objects.n + 1));
    out->first = (int *)malloc(sizeof(int) * (size_t)(s->objects.n + 1));
    out->last = (int *)malloc(sizeof(int) * (size_t)(s->objects.n + 1));
    atlas = (Atlas *)calloc(1, sizeof *atlas);
    if (out->frame == NULL || out->first == NULL || out->last == NULL || atlas == NULL) {
        say(err, cap, "out of memory");
        goto done;
    }
    if (nSheets > SA_MAX_SHEETS) {
        say(err, cap, "the objects name more than %d different sheets", SA_MAX_SHEETS);
        goto done;
    }
    for (i = 0; i < s->objects.n; i++) out->frame[i] = out->first[i] = out->last[i] = -1;
    /* which frames of which sheet the objects need; the ids of a sheet keep their distances (a cycle runs over consecutive ids) */
    for (k = 0; k < nSheets; k++) {
        need[k].sheet = sheets[k];
        need[k].lo = 1 << 20;
        need[k].hi = -1;
        for (f = 0; f < 256; f++) need[k].id[f] = -1;
        if (stageExists != NULL && !stageExists(sheets[k])) {
            say(err, cap, "the sheet %d is not a stage of the game", sheets[k]);
            goto done;
        }
    }
    for (i = 0; i < s->objects.n; i++) {
        const CoreItem *it = &s->objects.v[i];
        int sh = coreObjectSheet(s, it), cycle = itemNumber(it, "cycle", 0), a, b;

        if (itemNumber(it, "anim", 0) == 255) continue; /* a kick tree: it draws a frame of the field's own sheet */
        if (itemNumber(it, "clutRow", 0) != 0 || cycle >= 2) {
            say(err, cap, "/objects/%d: a stage that mixes sheets cannot use \"clutRow\" or the palette cycles (cycle 2 and 3): the palette rows other than the frame's own are not in the exported pieces", i);
            goto done;
        }
        for (k = 0; k < nSheets && need[k].sheet != sh; k++) {
        }
        a = b = itemNumber(it, "frame", 0);
        if (cycle == 1) {
            if (itemNumber(it, "cycleFirst", 0) < a) a = itemNumber(it, "cycleFirst", 0);
            if (itemNumber(it, "cycleLast", 0) > b) b = itemNumber(it, "cycleLast", 0);
        }
        if (a < need[k].lo) need[k].lo = a;
        if (b > need[k].hi) need[k].hi = b;
        for (f = a; f <= b; f++) need[k].id[f] = 0; /* used (the merged id comes next) */
    }
    for (k = 0; k < nSheets; k++) {
        if (need[k].hi < 0) {
            need[k].lo = need[k].hi = 0;
            /* no object uses it (every one of them is a kick tree): nothing to merge */
            continue;
        }
        for (f = need[k].lo; f <= need[k].hi; f++) {
            if (need[k].id[f] == 0) need[k].id[f] = (int16_t)total++;
        }
    }
    if (total > SA_MAX_FRAMES) {
        say(err, cap, "too many different object pictures: %d of %d", total, SA_MAX_FRAMES);
        goto done;
    }
    frames = (MFrame *)calloc((size_t)(total ? total : 1), sizeof *frames);
    if (frames == NULL) {
        say(err, cap, "out of memory");
        goto done;
    }
    for (i = 0; i < s->objects.n; i++) {
        const CoreItem *it = &s->objects.v[i];
        int sh = coreObjectSheet(s, it), cycle = itemNumber(it, "cycle", 0);

        if (itemNumber(it, "anim", 0) == 255) continue;
        for (k = 0; k < nSheets && need[k].sheet != sh; k++) {
        }
        out->frame[i] = need[k].id[itemNumber(it, "frame", 0)];
        if (cycle == 1) {
            out->first[i] = need[k].id[itemNumber(it, "cycleFirst", 0)];
            out->last[i] = need[k].id[itemNumber(it, "cycleLast", 0)];
        }
    }
    /* the pieces of every frame a sheet's range names */
    for (k = 0; k < nSheets; k++) {
        const ExtJson *pj;
        const char *why = NULL;

        if (need[k].hi < 0) continue;
        if (docLoad(dataDir, need[k].sheet, &docs[k], &why) != 0) {
            note(noteFn, ud, "the sheet %d: %s; the objects that use it are skipped (they draw nothing)", need[k].sheet, why);
            continue;
        }
        pj = extJsonGet(&docs[k].root, "pieces");
        for (i = 0; i < pj->n; i++) {
            const ExtJson *p = &pj->v[i], *file = extJsonGet(p, "file"), *fl = extJsonGet(p, "frames");
            int pi = -1;

            if (file == NULL || file->t != 1 || file->str == NULL || fl == NULL || fl->t != 4) continue; /* an unexported piece: nothing to draw */
            for (f = 0; f < fl->n; f++) {
                const ExtJson *u = &fl->v[f], *fr = extJsonGet(u, "frame"), *sl = extJsonGet(u, "slot"), *at = extJsonGet(u, "at"), *bl = extJsonGet(u, "blend");
                int id, mf;
                Use use;

                if (fr == NULL || fr->t != 0 || sl == NULL || sl->t != 0 || at == NULL || at->t != 4 || at->n != 2) continue;
                id = (int)fr->num;
                if (id < 0 || id > 255 || need[k].id[id] < 0) continue; /* a frame no object uses */
                if (pi < 0) {
                    if (nPieces == capPieces) {
                        Piece *g = (Piece *)realloc(pieces, sizeof *g * (size_t)(capPieces ? capPieces * 2 : 32));

                        if (g == NULL) {
                            say(err, cap, "out of memory");
                            goto done;
                        }
                        pieces = g;
                        capPieces = capPieces ? capPieces * 2 : 32;
                    }
                    if (pieceLoad(dataDir, need[k].sheet, p, &pieces[nPieces], err, cap) != 0) goto done;
                    pi = nPieces++;
                }
                mf = need[k].id[id];
                use.piece = pi;
                use.slot = (int)sl->num;
                use.x = (int)at->v[0].num;
                use.y = (int)at->v[1].num;
                use.rate = rateOf(bl != NULL ? bl->str : NULL);
                if (addUse(&frames[mf], &use) != 0) {
                    say(err, cap, "out of memory");
                    goto done;
                }
                pieces[pi].used = 1;
            }
        }
    }
    /* the pages: big pieces first, so the small ones fill the gaps */
    {
        int *order = (int *)malloc(sizeof(int) * (size_t)(nPieces ? nPieces : 1));
        int a, b;

        if (order == NULL) {
            say(err, cap, "out of memory");
            goto done;
        }
        for (a = 0; a < nPieces; a++) order[a] = a;
        for (a = 1; a < nPieces; a++) { /* insertion sort by area, descending: stable */
            int v = order[a];
            long av = (long)pieces[v].w * pieces[v].h;

            for (b = a - 1; b >= 0 && (long)pieces[order[b]].w * pieces[order[b]].h < av; b--) order[b + 1] = order[b];
            order[b + 1] = v;
        }
        for (a = 0; a < nPieces; a++) {
            Piece *p = &pieces[order[a]];
            int hw = p->mode ? (p->w + 1) / 2 : (p->w + 3) / 4, x, y;

            if (place(atlas, hw, p->h, 1, &p->page, &p->col, &p->row) != 0) {
                say(err, cap, "the pieces of the sheets do not fit the %d pages the objects have in VRAM (%d x %d halfwords each): use fewer or smaller pieces", SA_PAGES, SA_PAGE_W, SA_PAGE_H);
                free(order);
                goto done;
            }
            for (y = 0; y < p->h; y++) {
                for (x = 0; x < p->w; x++) {
                    unsigned v = p->px[(size_t)y * (size_t)p->w + (size_t)x];
                    uint16_t *hwp = &atlas->px[p->page][(size_t)(p->row + y) * SA_PAGE_W + (size_t)(p->col + (p->mode ? x / 2 : x / 4))];

                    if (p->mode) *hwp = (uint16_t)(*hwp | ((v & 255u) << (8 * (x % 2))));
                    else *hwp = (uint16_t)(*hwp | ((v & 15u) << (4 * (x % 4))));
                }
            }
        }
        free(order);
        for (a = 0; a < nPieces; a++) {
            Piece *p = &pieces[a];
            int r, dup = -1;

            if (p->mode) { /* a row of the alternate CLUT area; a palette another piece has already is shared */
                for (b = 0; b < a && dup < 0; b++) {
                    if (pieces[b].mode && !memcmp(pieces[b].pal, p->pal, sizeof p->pal)) dup = b;
                }
                if (dup >= 0) {
                    p->palRow = pieces[dup].palRow;
                    continue;
                }
                if (atlas->clutRows == SA_CLUT_ROWS) {
                    say(err, cap, "the 8-bit pieces of the sheets need more than %d palettes of 256 colours (the alternate CLUT area has %d rows)", SA_CLUT_ROWS, SA_CLUT_ROWS);
                    goto done;
                }
                p->palRow = atlas->clutRows++;
                memcpy(atlas->clut[p->palRow], p->pal, sizeof p->pal);
            } else {
                for (b = 0; b < a && dup < 0; b++) {
                    if (!pieces[b].mode && !memcmp(pieces[b].pal, p->pal, 16 * sizeof(uint16_t))) dup = b;
                }
                if (dup >= 0) {
                    p->palPage = pieces[dup].palPage;
                    p->palCol = pieces[dup].palCol;
                    p->palRow = pieces[dup].palRow;
                    continue;
                }
                if (place(atlas, 16, 1, 16, &p->palPage, &p->palCol, &p->palRow) != 0) {
                    say(err, cap, "the pages have no room left for the 4-bit palettes of the pieces (16 halfwords each, on a multiple of 16)");
                    goto done;
                }
                for (r = 0; r < 16; r++) atlas->px[p->palPage][(size_t)p->palRow * SA_PAGE_W + (size_t)(p->palCol + r)] = p->pal[r];
            }
        }
    }
    /* the sprite sheet: parts (one a piece used), ids 0..total-1, and the frames */
    {
        size_t partsOff = 8 + 4 * (size_t)total, idsOff, frameBase, *frameOff;
        int a;

        for (a = 0; a < nPieces; a++) nParts++;
        if (nParts == 0) nParts = 1; /* a sheet needs a part to be one: a stage whose sheets have no data still loads, drawing nothing */
        idsOff = partsOff + 14 * (size_t)nParts;
        frameBase = (idsOff + (size_t)total + 1 + 1) & ~(size_t)1;
        frameOff = (size_t *)calloc((size_t)(total ? total : 1), sizeof *frameOff);
        if (frameOff == NULL) {
            say(err, cap, "out of memory");
            goto done;
        }
        sheetLen = frameBase;
        for (f = 0; f < total; f++) {
            if (frames[f].n > 1) qsort(frames[f].use, (size_t)frames[f].n, sizeof(Use), cmpUse);
            frameOff[f] = sheetLen;
            sheetLen += 6 + 6 * (size_t)frames[f].n;
        }
        sheetLen = (sheetLen + 3) & ~(size_t)3;
        sheet = (uint8_t *)calloc(sheetLen, 1);
        if (sheet == NULL) {
            free(frameOff);
            say(err, cap, "out of memory");
            goto done;
        }
        putU32(sheet, (uint32_t)partsOff);
        putU32(sheet + 4, (uint32_t)idsOff);
        for (f = 0; f < total; f++) putU32(sheet + 8 + 4 * (size_t)f, (uint32_t)frameOff[f]);
        for (a = 0; a < nPieces; a++) {
            const Piece *p = &pieces[a];
            uint8_t *o = sheet + partsOff + 14 * (size_t)a;
            int u = p->mode ? 2 * (p->page * SA_PAGE_W + p->col) : 4 * (p->page * SA_PAGE_W + p->col);
            int cx = p->mode ? 0 : p->palPage * SA_PAGE_W + p->palCol, cy = p->mode ? 256 + p->palRow : p->palRow;

            putU16(o, (unsigned)u);
            putU16(o + 2, (unsigned)p->row);
            putU16(o + 4, (unsigned)p->w);
            putU16(o + 6, (unsigned)p->h);
            putU16(o + 8, (unsigned)cx);
            putU16(o + 10, (unsigned)cy);
            putU16(o + 12, (unsigned)p->mode);
        }
        for (f = 0; f < total; f++) sheet[idsOff + (size_t)f] = (uint8_t)f;
        sheet[idsOff + (size_t)total] = 255;
        for (f = 0; f < total; f++) {
            uint8_t *o = sheet + frameOff[f];
            int n = frames[f].n, rate = n > 0 ? frames[f].use[0].rate : -1, j;

            putU16(o, (unsigned)n);
            putU16(o + 2, 0);
            putU16(o + 4, (unsigned)(rate & 0xFFFF));
            for (j = 0; j < n; j++) {
                putU16(o + 6 + 6 * (size_t)j, (unsigned)frames[f].use[j].piece);
                putU16(o + 8 + 6 * (size_t)j, (unsigned)(frames[f].use[j].x & 0xFFFF));
                putU16(o + 10 + 6 * (size_t)j, (unsigned)(frames[f].use[j].y & 0xFFFF));
            }
        }
        free(frameOff);
    }
    /* the image archive: one TIM a page; the first carries the 8-bit CLUT rows (8-bit TIM), the others are plain 16-bit images */
    {
        int pages = atlas->pages > 0 ? atlas->pages : 1, pg;
        size_t clutBytes = atlas->clutRows > 0 ? 12 + (size_t)atlas->clutRows * 256 * 2 : 0, head = 4 * ((size_t)pages + 1), total2;
        size_t imgBytes = 12 + (size_t)SA_PAGE_W * SA_PAGE_H * 2;

        total2 = head;
        for (pg = 0; pg < pages; pg++) total2 += 8 + (pg == 0 ? clutBytes : 0) + imgBytes;
        images = (uint8_t *)calloc(total2, 1);
        if (images == NULL) {
            say(err, cap, "out of memory");
            goto done;
        }
        imagesLen = total2;
        putU32(images, (uint32_t)head);
        pos = head;
        for (pg = 0; pg < pages; pg++) {
            uint8_t *t = images + pos;
            size_t at = 8;
            int hasClut = pg == 0 && atlas->clutRows > 0;

            putU32(images + 4 * (size_t)pg, (uint32_t)pos);
            putU32(t, 0x10);
            putU32(t + 4, hasClut ? (8u | 1u) : 2u);
            if (hasClut) {
                putU32(t + at, (uint32_t)clutBytes);
                putU16(t + at + 4, 0);
                putU16(t + at + 6, 0x1F0);
                putU16(t + at + 8, 256);
                putU16(t + at + 10, (unsigned)atlas->clutRows);
                memcpy(t + at + 12, atlas->clut, (size_t)atlas->clutRows * 256 * 2);
                at += clutBytes;
            }
            putU32(t + at, (uint32_t)imgBytes);
            putU16(t + at + 4, (unsigned)(0x140 + 0x40 * pg));
            putU16(t + at + 6, 0x100);
            putU16(t + at + 8, SA_PAGE_W);
            putU16(t + at + 10, SA_PAGE_H);
            for (k = 0; k < SA_PAGE_W * SA_PAGE_H; k++) putU16(t + at + 12 + 2 * (size_t)k, atlas->px[pg][k]);
            pos += 8 + (pg == 0 ? clutBytes : 0) + imgBytes;
        }
    }
    out->sheet = sheet;
    out->sheetLen = sheetLen;
    out->images = images;
    out->imagesLen = imagesLen;
    out->pages = atlas->pages;
    out->clutRows = atlas->clutRows;
    out->frames = total;
    out->parts = nPieces;
    sheet = images = NULL;
    rc = 0;
done:
    for (k = 0; k < 64; k++) {
        if (docs[k].ok) extJsonFree(&docs[k].root);
    }
    for (i = 0; i < nPieces; i++) pieceFree(&pieces[i]);
    free(pieces);
    if (frames != NULL) {
        for (i = 0; i < total; i++) free(frames[i].use);
    }
    free(frames);
    free(atlas);
    free(sheet);
    free(images);
    if (rc != 0) saSheetsFree(out);
    return rc;
}
