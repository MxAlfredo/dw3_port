/*
 * spritefxtest: the 2D battle effect reader (shim/sprite_fx.c, W37b). A hand-made "disc file" holds a sprite sheet, a TIM archive (the first TIM RLEN-packed, the next plain),
 * and the animations of two effects: no game data. The effect's values per tick, the pictures of a plain and of a scaled frame, the refusals. The disc's own effects
 * are checked by the Studio's proof (--studio-test-scripts).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shim/sprite_fx.h"

static int failures;
#define CHECK(c)                                                                                  \
    do {                                                                                          \
        if (!(c)) {                                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                   \
            failures++;                                                                           \
        }                                                                                         \
    } while (0)

typedef struct Buf {
    unsigned char b[4096];
    size_t n;
} Buf;

static void u8(Buf *o, int v) { o->b[o->n++] = (unsigned char)v; }
static void u16(Buf *o, int v) { u8(o, v & 0xFF), u8(o, v >> 8 & 0xFF); }
static void u32(Buf *o, unsigned v) { u16(o, (int)(v & 0xFFFF)), u16(o, (int)(v >> 16)); }

/* a 16-bit TIM (no CLUT): the image block as it goes to VRAM, w halfwords x h rows */
static void tim(Buf *o, int w, int h, const int *halfwords) {
    int i;

    u32(o, 0x10);
    u32(o, 2);
    u32(o, 12 + (unsigned)(w * h * 2));
    u16(o, 0), u16(o, 0), u16(o, w), u16(o, h);
    for (i = 0; i < w * h; i++) u16(o, halfwords[i]);
}

/* an RLEN entry of `src`: "RLEN", the unpacked size, then literal runs and repeat runs of the zero bytes, ended by a 0 */
static void rlen(Buf *o, const Buf *src) {
    size_t i = 0;

    u32(o, 0x4E454C52);
    u32(o, (unsigned)src->n);
    while (i < src->n) {
        size_t run = 0;

        while (i + run < src->n && src->b[i + run] == 0 && run < 100) run++;
        if (run >= 4) {
            u8(o, 0x80 | (int)run);
            u8(o, 0);
            i += run;
        } else {
            size_t lit = 0;

            while (i + lit < src->n && lit < 100 && !(src->b[i + lit] == 0 && i + lit + 3 < src->n && src->b[i + lit + 1] == 0 && src->b[i + lit + 2] == 0 && src->b[i + lit + 3] == 0)) lit++;
            if (lit == 0) lit = 1;
            u8(o, (int)lit);
            memcpy(o->b + o->n, src->b + i, lit);
            o->n += lit;
            i += lit;
        }
    }
    u8(o, 0);
}

/* the file: a table of 3 entries (the sheet, the animations of two effects... see below) then the entries */
static Buf gFile;

static void anim(Buf *o, int flags, int stride, int duration, const int *init, const int *rows, int nrows) {
    int i;

    u16(o, flags), u16(o, stride), u16(o, duration);
    for (i = 0; i < 9; i++) u16(o, init[i]);
    for (i = 0; i < nrows; i++) u16(o, rows[i]);
}

static void build(void) {
    Buf sheet = {{0}, 0}, images = {{0}, 0}, plain = {{0}, 0}, rl = {{0}, 0}, a1 = {{0}, 0}, a2 = {{0}, 0}, an = {{0}, 0};
    /* the texture block: 16 halfwords x 3 rows; row 0: the texels 1 2 3 4 | 1 2 3 4 | 1 2 3 4... (two halfwords), row 1 transparent, row 2 the palette */
    int image[16 * 3] = {0};
    size_t i, off0, off1;
    int init1[9] = {7, 0, 0, 0, 4096, 4096, 0, 0, 0}, init2[9] = {7, 0, 0, 0, 8192, 8192, 0, 0, 0};
    int rows1[6] = {7, 10, 9, 11, 7, 12};
    Buf file = {{0}, 0};

    image[0] = 0x4321;
    image[1] = 0x4321;
    image[32 + 1] = 0x001F; /* the palette at the sheet's CLUT row: colour 1 red, 2 green, 3 blue, 4 white with the semi-transparent bit */
    image[32 + 2] = 0x03E0;
    image[32 + 3] = 0x7C00;
    image[32 + 4] = 0xFFFF;
    /* the sheet: parts at 16, ids at 44, frames at 48 (frame ids 7 and 9) */
    u32(&sheet, 16), u32(&sheet, 44), u32(&sheet, 48), u32(&sheet, 60);
    u16(&sheet, 0), u16(&sheet, 0), u16(&sheet, 4), u16(&sheet, 2), u16(&sheet, 0), u16(&sheet, 2), u16(&sheet, 0); /* part 0: (0,0) 4x2, CLUT row +2 */
    u16(&sheet, 4), u16(&sheet, 0), u16(&sheet, 2), u16(&sheet, 2), u16(&sheet, 0), u16(&sheet, 2), u16(&sheet, 0);  /* part 1: (4,0) 2x2 */
    u8(&sheet, 7), u8(&sheet, 9);
    u16(&sheet, 0); /* up to 48 */
    u16(&sheet, 1), u16(&sheet, 0), u16(&sheet, -1), u16(&sheet, 0), u16(&sheet, 0), u16(&sheet, 0);                                   /* frame 7: part 0 at (0, 0) */
    u16(&sheet, 2), u16(&sheet, 0), u16(&sheet, -1), u16(&sheet, 1), u16(&sheet, 4), u16(&sheet, 0), u16(&sheet, 0), u16(&sheet, 0), u16(&sheet, 0); /* frame 9: parts 1 at (4,0) and 0 at (0,0) */
    CHECK(sheet.n == 48 + 12 + 18);
    /* the images archive: two entries, the first plain and the second RLEN-packed (the same picture) */
    tim(&plain, 16, 3, image);
    rlen(&rl, &plain);
    u32(&images, 12);
    u32(&images, 12 + (unsigned)rl.n);
    u32(&images, 0);
    memcpy(images.b + images.n, rl.b, rl.n), images.n += rl.n; /* the RLEN entry goes to the sheet's place, the plain one 0x40 halfwords to its right */
    memcpy(images.b + images.n, plain.b, plain.n), images.n += plain.n;
    /* the animations: effect 5 has one with a changing frame and x, effect 6 one that scales by 2 */
    anim(&a1, 1 | 4, 2, 3, init1, rows1, 6);
    anim(&a2, 0, 0, 2, init2, NULL, 0);
    u32(&an, 12), u32(&an, 0), u32(&an, 0);
    memcpy(an.b + an.n, a1.b, a1.n), an.n += a1.n;
    /* the file: entries 0 sheet, 1 animations of effect 5, 2 images, 3 animations of effect 6 */
    u32(&file, 16);
    off0 = file.n;
    u32(&file, 0), u32(&file, 0), u32(&file, 0);
    off1 = 16 + sheet.n;
    (void)off1;
    {
        size_t at = 16;

        memcpy(file.b + 0, (unsigned char[]){0}, 0);
        file.n = 0;
        u32(&file, 16);
        u32(&file, (unsigned)(at += sheet.n));
        u32(&file, (unsigned)(at += an.n));
        u32(&file, (unsigned)(at += images.n));
        memcpy(file.b + file.n, sheet.b, sheet.n), file.n += sheet.n;
        memcpy(file.b + file.n, an.b, an.n), file.n += an.n;
        memcpy(file.b + file.n, images.b, images.n), file.n += images.n;
        /* effect 6's animations */
        {
            Buf an2 = {{0}, 0};

            u32(&an2, 8), u32(&an2, 0);
            memcpy(an2.b + an2.n, a2.b, a2.n), an2.n += a2.n;
            memcpy(file.b + file.n, an2.b, an2.n), file.n += an2.n;
        }
    }
    (void)off0;
    (void)i;
    gFile = file;
}

static unsigned char *readFile(void *ud, int file, size_t *len) {
    unsigned char *out;

    (void)ud;
    if (file != 1) return NULL;
    out = malloc(gFile.n);
    memcpy(out, gFile.b, gFile.n);
    *len = gFile.n;
    return out;
}

int main(void) {
    static const SfxEntry effects[] = {{5, 0, (1 << 16) | 1}, {6, 0, (1 << 16) | 3}, {-1, 0, 0}};
    static const SfxSheet sheets[] = {{(1 << 16) | 2, (1 << 16) | 0, 128, 16}};
    SfxTables t = {effects, sheets, 1, NULL, 0};
    SfxIo io = {readFile, NULL};
    SfxFx *fx;
    SfxState s;
    char why[200];
    uint8_t rgba[32 * 16 * 4];
    int ids[8];

    build();
    CHECK(sfxEffectIds(&t, ids, 8) == 2 && ids[0] == 5 && ids[1] == 6);
    CHECK(sfxOpen(&t, &io, 9, &fx, why, sizeof why) == -1 && strstr(why, "no sprite effect 9") != NULL);
    CHECK(sfxOpen(&t, &io, 5, &fx, why, sizeof why) == 0);
    if (fx == NULL) return 1;
    CHECK(sfxTicks(fx) == 3 && sfxAnimCount(fx) == 1 && sfxSheetFrames(fx) == 2);
    CHECK(sfxState(fx, 0, 0, &s) == 0 && s.frame == 7 && s.x == 10 && s.scaleX == 4096 && s.drawn);
    CHECK(sfxState(fx, 0, 1, &s) == 0 && s.frame == 9 && s.x == 11);
    CHECK(sfxState(fx, 0, 2, &s) == 0 && s.frame == 7 && s.x == 12);
    CHECK(sfxState(fx, 0, 3, &s) == -1 && sfxState(fx, 1, 0, &s) == -1);
    /* tick 0: frame 7 is part 0 (the texels 1 2 3 4 of the first row) at the effect's place plus the animation's x of 10 */
    CHECK(sfxRender(fx, 0, 32, 16, 2, 4, rgba) == 4);
    CHECK(rgba[(4 * 32 + 12) * 4] == 255 && rgba[(4 * 32 + 12) * 4 + 3] == 255);     /* texel 1: red */
    CHECK(rgba[(4 * 32 + 13) * 4 + 1] == 255 && rgba[(4 * 32 + 13) * 4] == 0);       /* texel 2: green */
    CHECK(rgba[(4 * 32 + 14) * 4 + 2] == 255);                                        /* texel 3: blue */
    CHECK(rgba[(4 * 32 + 15) * 4] == 255 && rgba[(4 * 32 + 15) * 4 + 2] == 255);     /* texel 4: white */
    CHECK(rgba[(5 * 32 + 12) * 4 + 3] == 0 && rgba[(4 * 32 + 11) * 4 + 3] == 0);     /* the row below and the pixel before: nothing */
    /* tick 1: frame 9 adds part 1 (the next two texels, the second halfword's 1 2) 4 pixels to the right, one x further */
    CHECK(sfxRender(fx, 1, 32, 16, 2, 4, rgba) == 4 + 2);
    CHECK(sfxRender(fx, 3, 32, 16, 2, 4, rgba) == 0);
    CHECK((sfxApprox(fx) & SFX_APPROX_ORDER) != 0);
    sfxClose(fx);
    /* effect 6: scaled by 2 (a quad): each texel of the first row is two pixels wide and two high */
    CHECK(sfxOpen(&t, &io, 6, &fx, why, sizeof why) == 0);
    if (fx == NULL) return 1;
    CHECK(sfxTicks(fx) == 2);
    CHECK(sfxRender(fx, 0, 32, 16, 4, 4, rgba) == 16);
    CHECK(rgba[(4 * 32 + 4) * 4] == 255 && rgba[(5 * 32 + 5) * 4] == 255 && rgba[(4 * 32 + 6) * 4 + 1] == 255 && rgba[(4 * 32 + 6) * 4] == 0);
    sfxClose(fx);
    /* a file that cannot be read is said */
    {
        SfxIo none = {NULL, NULL};

        CHECK(sfxOpen(&t, &none, 5, &fx, why, sizeof why) == -1 && why[0] != '\0');
    }
    if (failures == 0) printf("spritefxtest: ok\n");
    return failures != 0;
}
