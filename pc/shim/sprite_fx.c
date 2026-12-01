/*
 * The game's 2D battle effects as pictures: see sprite_fx.h. Read from src/battle/battle_mode/sprite_effect.c, sprite_anim.c, src/engine/gfx/sprite_drawer.c and
 * tim_loader.c (the port's copy, shim/tim_loader_pc.c, is the same loader).
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sprite_fx.h"

#define RLEN_MAGIC 0x4E454C52 /* include/engine/file.h */
#define ONE 0x1000

typedef struct Anim {
    int flags, stride, duration;
    SfxState *state; /* duration entries */
} Anim;

struct SfxFx {
    int effect;
    int nanims;
    Anim *anims;
    int ticks;
    uint8_t *sheet; /* the sprite sheet's bytes */
    size_t sheetLen;
    int nframes;
    int texX, texY;
    uint16_t *vram; /* SFX_VRAM_W x SFX_VRAM_H halfwords */
    int approx;
};

static void say(char *why, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#include <stdarg.h>
static void say(char *why, size_t cap, const char *fmt, ...) {
    va_list ap;

    if (why == NULL || cap == 0) return;
    va_start(ap, fmt);
    vsnprintf(why, cap, fmt, ap);
    va_end(ap);
}

static unsigned le32(const uint8_t *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static int le16s(const uint8_t *p) {
    return (int16_t)(p[0] | p[1] << 8);
}

/* ---------------------------------------------------------------- archives */

/* A slice of a disc file: an entry (file<<16 | entry: the offset at the file's table) or, with entry -1, the file itself. Bounded by the next offset or the end. */
typedef struct Slice {
    const uint8_t *p;
    size_t len;
} Slice;

/* the table of an archive at `a` (len bytes): how many offsets it has (the first offset is where the table ends) */
static size_t tableCount(Slice a) {
    size_t n;

    if (a.len < 4) return 0;
    n = le32(a.p) / 4;
    return n * 4 <= a.len ? n : 0;
}

/* entry i of the archive `a`: its slice, p NULL when the table ends there (an offset of 0, as the loaders read it) or it lies outside */
static Slice entryOf(Slice a, size_t i) {
    Slice out = {NULL, 0};
    size_t n = tableCount(a), j, off, end;

    if (i >= n) return out;
    off = le32(a.p + 4 * i);
    if (off == 0 || off >= a.len) return out;
    end = a.len;
    for (j = 0; j < n; j++) {
        size_t o = le32(a.p + 4 * j);

        if (o > off && o < end) end = o;
    }
    out.p = a.p + off;
    out.len = end - off;
    return out;
}

typedef struct Files {
    const SfxIo *io;
    struct {
        int file;
        unsigned char *data;
        size_t len;
    } have[8];
    int n;
} Files;

static Slice fileOf(Files *f, int file) {
    Slice s = {NULL, 0};
    int i;

    for (i = 0; i < f->n; i++)
        if (f->have[i].file == file) {
            s.p = f->have[i].data;
            s.len = f->have[i].len;
            return s;
        }
    if (f->n == 8) return s;
    f->have[f->n].data = f->io->file != NULL ? f->io->file(f->io->ud, file, &f->have[f->n].len) : NULL;
    f->have[f->n].file = file;
    if (f->have[f->n].data == NULL) return s;
    s.p = f->have[f->n].data;
    s.len = f->have[f->n].len;
    f->n++;
    return s;
}

static void filesFree(Files *f) {
    int i;

    for (i = 0; i < f->n; i++) free(f->have[i].data);
    f->n = 0;
}

static Slice refOf(Files *f, int ref) {
    Slice file = fileOf(f, ref >> 16);
    Slice none = {NULL, 0};

    return file.p == NULL ? none : entryOf(file, (size_t)(ref & 0xFFFF));
}

/* ---------------------------------------------------------------- VRAM and TIMs */

static void vramPut(uint16_t *vram, int x, int y, int w, int h, const uint8_t *px, size_t avail) {
    int r, c;

    for (r = 0; r < h; r++)
        for (c = 0; c < w; c++) {
            size_t at = ((size_t)r * (size_t)w + (size_t)c) * 2;

            if (at + 2 > avail) return;
            if (x + c >= 0 && x + c < SFX_VRAM_W && y + r >= 0 && y + r < SFX_VRAM_H) vram[(y + r) * SFX_VRAM_W + x + c] = (uint16_t)(px[at] | px[at + 1] << 8);
        }
}

/* tim_loader_pc.c loadTim: the CLUT of a 4/8-bit TIM goes to the loader's CLUT position (0, 0: the battle never sets it) and the image to (x, y) as it is */
static int loadTim(uint16_t *vram, const uint8_t *tim, size_t len, int x, int y) {
    size_t at = 8;
    unsigned flag;

    if (len < 8) return -1;
    flag = le32(tim + 4);
    if (flag & 8) {
        size_t size;

        if (at + 12 > len) return -1;
        size = le32(tim + at);
        if ((flag & 7) <= 1) vramPut(vram, 0, 0, (int)(tim[at + 8] | tim[at + 9] << 8), (int)(tim[at + 10] | tim[at + 11] << 8), tim + at + 12, len - at - 12);
        if (size < 12 || at + size > len) return -1;
        at += size;
    }
    if (at + 12 > len) return -1;
    vramPut(vram, x, y, (int)(tim[at + 8] | tim[at + 9] << 8), (int)(tim[at + 10] | tim[at + 11] << 8), tim + at + 12, len - at - 12);
    return 0;
}

/* timLoaderLoadArchive: every entry side by side 0x40 halfwords apart, RLEN-packed ones unpacked first (a run byte with bit 7: that many copies of the next byte,
   otherwise that many bytes copied; a 0 ends it) */
static int loadArchive(uint16_t *vram, Slice a, int x, int y) {
    size_t n = tableCount(a), i;
    uint8_t *buf = malloc(0x20000);

    if (buf == NULL) return -1;
    for (i = 0; i < n; i++) {
        Slice e = entryOf(a, i);

        if (e.p == NULL) break;
        if (e.len >= 8 && le32(e.p) == RLEN_MAGIC) {
            const uint8_t *src = e.p + 8, *end = e.p + e.len;
            size_t o = 0;

            while (src < end && *src != 0) {
                int c = *src, k;

                if (c & 0x80) {
                    int run = c & 0x7F;

                    if (src + 1 >= end || o + (size_t)run > 0x20000) break;
                    for (k = 0; k < run; k++) buf[o++] = src[1];
                    src += 2;
                } else {
                    if (src + 1 + c > end || o + (size_t)c > 0x20000) break;
                    memcpy(buf + o, src + 1, (size_t)c);
                    o += (size_t)c;
                    src += 1 + c;
                }
            }
            loadTim(vram, buf, o, x, y);
        } else {
            loadTim(vram, e.p, e.len, x, y);
        }
        x += 0x40;
    }
    free(buf);
    return 0;
}

/* ---------------------------------------------------------------- opening an effect */

static int readAnim(Anim *an, Slice e, int *approx, char *why, size_t cap) {
    int16_t init[9];
    size_t words = e.len / 2, at = 12, t;
    int16_t v[9];
    int i;

    if (words < 12) {
        say(why, cap, "an animation of the effect has only %zu words", words);
        return -1;
    }
    an->flags = le16s(e.p);
    an->stride = le16s(e.p + 2);
    an->duration = le16s(e.p + 4);
    if (an->duration < 0 || an->duration > SFX_MAX_TICKS || an->stride < 0 || an->stride > 9) {
        say(why, cap, "an animation of the effect lasts %d ticks with %d values a tick", an->duration, an->stride);
        return -1;
    }
    for (i = 0; i < 9; i++) init[i] = (int16_t)le16s(e.p + 6 + 2 * i);
    memcpy(v, init, sizeof v);
    an->state = calloc((size_t)(an->duration > 0 ? an->duration : 1), sizeof *an->state);
    if (an->state == NULL) return -1;
    for (t = 0; t < (size_t)an->duration; t++) {
        size_t row = at + t * (size_t)an->stride, k = 0;
        int bit;
        int slot[9] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100}; /* frame, clutRow, x, y, scale x, scale y, rot x, rot y, rot z */

        for (bit = 0; bit < 9; bit++) {
            if (!(an->flags & slot[bit])) continue;
            if ((row + k) * 2 + 2 <= e.len) v[bit] = (int16_t)le16s(e.p + (row + k) * 2);
            else {
                v[bit] = 0;
                *approx |= SFX_APPROX_BOUNDS;
            }
            k++;
        }
        an->state[t].frame = v[0];
        an->state[t].clutRow = v[1];
        an->state[t].x = v[2];
        an->state[t].y = v[3];
        an->state[t].scaleX = v[4];
        an->state[t].scaleY = v[5];
        an->state[t].rotX = v[6];
        an->state[t].rotY = v[7];
        an->state[t].rotZ = v[8];
        an->state[t].drawn = v[4] != 0 && v[5] != 0;
    }
    return 0;
}

int sfxOpen(const SfxTables *t, const SfxIo *io, int effect, SfxFx **out, char *why, size_t whyCap) {
    const SfxEntry *entry, *found = NULL;
    const SfxSheet *sh;
    Files files;
    SfxFx *fx = NULL;
    Slice anims, sheet;
    size_t count, i;

    *out = NULL;
    memset(&files, 0, sizeof files);
    files.io = io;
    for (entry = t->effects; entry->id != -1; entry++)
        if (entry->id == effect) found = entry; /* FIGHTSTG_startSpriteEffect takes the last one */
    if (found == NULL) {
        say(why, whyCap, "the game has no sprite effect %d", effect);
        return -1;
    }
    if (found->sheet < 0 || found->sheet >= t->nSheets) {
        say(why, whyCap, "sprite effect %d names sheet %d, which does not exist", effect, found->sheet);
        return -1;
    }
    sh = &t->sheets[found->sheet];
    fx = calloc(1, sizeof *fx);
    if (fx == NULL) return -1;
    fx->effect = effect;
    fx->texX = sh->texX;
    fx->texY = sh->texY;
    fx->approx = SFX_APPROX_ORDER;
    fx->vram = calloc((size_t)SFX_VRAM_W * SFX_VRAM_H, sizeof *fx->vram);
    if (fx->vram == NULL) goto fail;
    sheet = sh->sheet != 0 ? refOf(&files, sh->sheet) : (Slice){NULL, 0};
    if (sheet.p == NULL || sheet.len < 12) {
        say(why, whyCap, "sprite effect %d has no sprite sheet to read (file %d)", effect, sh->sheet >> 16);
        goto fail;
    }
    fx->sheet = malloc(sheet.len);
    if (fx->sheet == NULL) goto fail;
    memcpy(fx->sheet, sheet.p, sheet.len);
    fx->sheetLen = sheet.len;
    {
        unsigned parts = le32(sheet.p);

        fx->nframes = parts >= 8 ? (int)(parts / 4) - 2 : 0; /* the frame offsets run from word 2 to the parts */
    }
    if (sh->images != 0) { /* the script's command 3/1 */
        Slice images = refOf(&files, sh->images);

        if (images.p == NULL) {
            say(why, whyCap, "the images of sprite effect %d (file %d) cannot be read", effect, sh->images >> 16);
            goto fail;
        }
        loadArchive(fx->vram, images, sh->texX, sh->texY);
    } else {
        for (i = 0; i < (size_t)t->nPreloads; i++) {
            Slice file;

            if (t->preloads[i].x != sh->texX || t->preloads[i].y != sh->texY) continue;
            file = fileOf(&files, t->preloads[i].file);
            if (file.p == NULL) {
                say(why, whyCap, "file %d of the battle menu's images cannot be read", t->preloads[i].file);
                goto fail;
            }
            loadArchive(fx->vram, file, t->preloads[i].x, t->preloads[i].y);
        }
    }
    anims = refOf(&files, found->file);
    if (anims.p == NULL) {
        say(why, whyCap, "the animations of sprite effect %d (file %d) cannot be read", effect, found->file >> 16);
        goto fail;
    }
    for (count = 0; count < 30; count++) /* sprite_effect.c: up to 30, ended by an offset of 0 */
        if (entryOf(anims, count).p == NULL) break;
    if (count == 0) {
        say(why, whyCap, "sprite effect %d has no animation", effect);
        goto fail;
    }
    fx->anims = calloc(count, sizeof *fx->anims);
    if (fx->anims == NULL) goto fail;
    for (i = 0; i < count; i++) {
        if (readAnim(&fx->anims[i], entryOf(anims, i), &fx->approx, why, whyCap) != 0) {
            fx->nanims = (int)i + 1;
            goto fail;
        }
        fx->nanims = (int)i + 1;
        if (fx->anims[i].duration > fx->ticks) fx->ticks = fx->anims[i].duration;
    }
    filesFree(&files);
    *out = fx;
    return 0;
fail:
    filesFree(&files);
    sfxClose(fx);
    return -1;
}

void sfxClose(SfxFx *fx) {
    int i;

    if (fx == NULL) return;
    for (i = 0; i < fx->nanims; i++) free(fx->anims[i].state);
    free(fx->anims);
    free(fx->sheet);
    free(fx->vram);
    free(fx);
}

int sfxTicks(const SfxFx *fx) { return fx->ticks; }
int sfxAnimCount(const SfxFx *fx) { return fx->nanims; }
int sfxAnimTicks(const SfxFx *fx, int anim) { return anim >= 0 && anim < fx->nanims ? fx->anims[anim].duration : 0; }
int sfxApprox(const SfxFx *fx) { return fx->approx; }
int sfxSheetFrames(const SfxFx *fx) { return fx->nframes; }

int sfxState(const SfxFx *fx, int anim, int tick, SfxState *out) {
    if (anim < 0 || anim >= fx->nanims || tick < 0 || tick >= fx->anims[anim].duration) return -1;
    *out = fx->anims[anim].state[tick];
    return 0;
}

int sfxEffectIds(const SfxTables *t, int *ids, int max) {
    const SfxEntry *e;
    int n = 0, i, j;

    for (e = t->effects; e->id != -1; e++) {
        int seen = 0;

        for (i = 0; i < n && i < max; i++) seen = seen || ids[i] == e->id;
        if (seen) continue;
        if (n < max) ids[n] = e->id;
        n++;
    }
    for (i = 0; i < n && i < max; i++) /* ascending */
        for (j = i + 1; j < n && j < max; j++)
            if (ids[j] < ids[i]) {
                int tmp = ids[i];

                ids[i] = ids[j];
                ids[j] = tmp;
            }
    return n;
}

/* ---------------------------------------------------------------- drawing */

typedef struct Part {
    int u, v, w, h, clutX, clutY, mode;
} Part;

static int partAt(const SfxFx *fx, unsigned parts, int index, Part *p) {
    size_t o = (size_t)parts + 14 * (size_t)index;

    if (index < 0 || o + 14 > fx->sheetLen) return 0;
    p->u = le16s(fx->sheet + o);
    p->v = le16s(fx->sheet + o + 2);
    p->w = le16s(fx->sheet + o + 4);
    p->h = le16s(fx->sheet + o + 6);
    p->clutX = le16s(fx->sheet + o + 8);
    p->clutY = le16s(fx->sheet + o + 10);
    p->mode = le16s(fx->sheet + o + 12);
    return 1;
}

typedef struct Pen {
    uint8_t *rgba;
    int w, h;
    int count;
} Pen;

static void plot(Pen *pen, int x, int y, uint16_t c, int alpha) {
    uint8_t *d;
    int r, g, b;

    if (x < 0 || y < 0 || x >= pen->w || y >= pen->h) return;
    r = (c & 31) << 3 | (c & 31) >> 2;
    g = (c >> 5 & 31) << 3 | (c >> 5 & 31) >> 2;
    b = (c >> 10 & 31) << 3 | (c >> 10 & 31) >> 2;
    d = pen->rgba + ((size_t)y * (size_t)pen->w + (size_t)x) * 4;
    if (alpha >= 255 || d[3] == 0) { /* over what is there: opaque replaces, a see-through texel over nothing is itself */
        d[0] = (uint8_t)r;
        d[1] = (uint8_t)g;
        d[2] = (uint8_t)b;
        d[3] = (uint8_t)alpha;
    } else {
        int a = alpha, da = d[3], oa = a + da * (255 - a) / 255;

        d[0] = (uint8_t)((r * a + d[0] * da * (255 - a) / 255) / (oa > 0 ? oa : 1));
        d[1] = (uint8_t)((g * a + d[1] * da * (255 - a) / 255) / (oa > 0 ? oa : 1));
        d[2] = (uint8_t)((b * a + d[2] * da * (255 - a) / 255) / (oa > 0 ? oa : 1));
        d[3] = (uint8_t)oa;
    }
    pen->count++;
}

/* the texel (u, v) of a part: the texture is read page by page as the GPU does: the page is the 64 halfwords the sprite's u/4 falls in, the u0 within it is 8 bits */
static int texel(const SfxFx *fx, const Part *p, int dx, int dy, int clutX, int clutY, uint16_t *colour, int *stp) {
    int page = ((fx->texX + p->u / 4) / 64) * 64, u0 = (p->u & 0xFF) + dx;
    uint16_t hw;
    int idx;
    int vy = fx->texY + p->v + dy;

    if (vy < 0 || vy >= SFX_VRAM_H) return 0;
    u0 &= 0xFF;
    hw = fx->vram[vy * SFX_VRAM_W + page + (u0 >> 2)];
    idx = hw >> (4 * (u0 & 3)) & 15;
    *colour = fx->vram[(clutY & 511) * SFX_VRAM_W + (clutX & ~15) + idx];
    *stp = *colour >> 15;
    return *colour != 0; /* colour 0 is transparent */
}

static int sinOf(int a) { return (int)lround(sin((double)(a & 0xFFF) * 6.283185307179586 / 4096.0) * 4096.0); }
static int cosOf(int a) { return (int)lround(cos((double)(a & 0xFFF) * 6.283185307179586 / 4096.0) * 4096.0); }

/* RotMatrixYXZ (Ry * Rx * Rz), then ScaleMatrix (the columns scaled): the 2x2 that moves a point of the sprite's plane (its z is 0) */
static void matrix2(const SfxState *s, int m[2][2]) {
    int sx = sinOf(s->rotX), cx = cosOf(s->rotX), sy = sinOf(s->rotY), cy = cosOf(s->rotY), sz = sinOf(s->rotZ), cz = cosOf(s->rotZ);
    int rx[3][3] = {{ONE, 0, 0}, {0, cx, -sx}, {0, sx, cx}};
    int ry[3][3] = {{cy, 0, sy}, {0, ONE, 0}, {-sy, 0, cy}};
    int rz[3][3] = {{cz, -sz, 0}, {sz, cz, 0}, {0, 0, ONE}};
    int a[3][3], r[3][3], i, j, k;
    int scale[3] = {s->scaleX, s->scaleY, ONE};

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            long long sum = 0;

            for (k = 0; k < 3; k++) sum += (long long)ry[i][k] * rx[k][j];
            a[i][j] = (int)(sum >> 12);
        }
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            long long sum = 0;

            for (k = 0; k < 3; k++) sum += (long long)a[i][k] * rz[k][j];
            r[i][j] = (int)(sum >> 12);
        }
    for (i = 0; i < 2; i++)
        for (j = 0; j < 2; j++) m[i][j] = r[i][j] * scale[j] >> 12;
}

static void drawFrame(SfxFx *fx, const SfxState *s, int px, int py, Pen *pen) {
    unsigned parts, ids, frameOff;
    int i = 0, n, count, frameRow, abr, semi, pi;
    int transform = s->scaleX != ONE || s->scaleY != ONE || s->rotX != 0 || s->rotY != 0 || s->rotZ != 0;
    const uint8_t *p;
    size_t at;

    if (fx->sheetLen < 12) return;
    parts = le32(fx->sheet);
    ids = le32(fx->sheet + 4);
    if (ids >= fx->sheetLen) return;
    n = fx->nframes;
    for (i = 0; i < n && ids + (size_t)i < fx->sheetLen; i++)
        if ((int)fx->sheet[ids + (size_t)i] == s->frame) break;
    if (i >= n || ids + (size_t)i >= fx->sheetLen) return; /* the game would loop on a frame it does not have; nothing is drawn */
    frameOff = le32(fx->sheet + 4 * (size_t)(i + 2));
    if ((size_t)frameOff + 6 > fx->sheetLen) {
        fx->approx |= SFX_APPROX_BOUNDS;
        return;
    }
    p = fx->sheet + frameOff;
    count = le16s(p);
    frameRow = le16s(p + 2);
    abr = le16s(p + 4);
    semi = abr != -1;
    if (semi) fx->approx |= SFX_APPROX_BLEND;
    at = (size_t)frameOff + 6;
    if (count < 0 || at + (size_t)count * 6 > fx->sheetLen) {
        fx->approx |= SFX_APPROX_BOUNDS;
        return;
    }
    if (transform && (s->rotX != 0 || s->rotY != 0 || s->rotZ != 0)) fx->approx |= SFX_APPROX_ROT;
    for (pi = 0; pi < count; pi++) { /* the first part first: it is drawn under the ones after it (see SFX_APPROX_ORDER) */
        const uint8_t *q = fx->sheet + at + (size_t)pi * 6;
        Part part;
        int ox = le16s(q + 2), oy = le16s(q + 4), clutX, clutY, dx, dy;

        if (!partAt(fx, parts, le16s(q), &part)) {
            fx->approx |= SFX_APPROX_BOUNDS;
            continue;
        }
        if (part.mode != 0) {
            fx->approx |= SFX_APPROX_MODE1;
            continue;
        }
        clutX = fx->texX + part.clutX;
        clutY = fx->texY + part.clutY + frameRow + s->clutRow;
        if (!transform) {
            for (dy = 0; dy < part.h; dy++)
                for (dx = 0; dx < part.w; dx++) {
                    uint16_t c;
                    int stp;

                    if (texel(fx, &part, dx, dy, clutX, clutY, &c, &stp))
                        plot(pen, px + ox + dx, py + oy + dy, c, semi && stp ? (abr == 1 ? 192 : abr == 3 ? 64 : 128) : 255);
                }
        } else {
            int m[2][2], x, y, minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30), k;
            double det;
            int cx[4] = {ox, ox + part.w, ox, ox + part.w}, cy[4] = {oy, oy, oy + part.h, oy + part.h};

            matrix2(s, m);
            for (k = 0; k < 4; k++) {
                int X = (m[0][0] * cx[k] + m[0][1] * cy[k]) >> 12, Y = (m[1][0] * cx[k] + m[1][1] * cy[k]) >> 12;

                if (X < minX) minX = X;
                if (X > maxX) maxX = X;
                if (Y < minY) minY = Y;
                if (Y > maxY) maxY = Y;
            }
            /* the quad's edges: the parallelogram from the part's corner by its width and height through the matrix */
            det = (double)m[0][0] * m[1][1] - (double)m[0][1] * m[1][0];
            if (det == 0) continue;
            for (y = minY; y <= maxY; y++)
                for (x = minX; x <= maxX; x++) {
                    /* the sprite-plane point this screen pixel's centre comes from: M^-1 (X + 0.5, Y + 0.5) */
                    double X = x + 0.5, Y = y + 0.5, sx = ((double)m[1][1] * X - (double)m[0][1] * Y) * 4096.0 / det, sy = (-(double)m[1][0] * X + (double)m[0][0] * Y) * 4096.0 / det;
                    int tx = (int)floor(sx) - ox, ty = (int)floor(sy) - oy;
                    uint16_t c;
                    int stp;

                    if (tx < 0 || ty < 0 || tx >= part.w || ty >= part.h) continue;
                    if (texel(fx, &part, tx, ty, clutX, clutY, &c, &stp)) plot(pen, px + x, py + y, c, semi && stp ? (abr == 1 ? 192 : abr == 3 ? 64 : 128) : 255);
                }
        }
    }
}

int sfxRender(const SfxFx *cfx, int tick, int w, int h, int posX, int posY, uint8_t *rgba) {
    SfxFx *fx = (SfxFx *)cfx; /* approx flags are noticed while drawing */
    Pen pen;
    int a;

    memset(rgba, 0, (size_t)w * (size_t)h * 4);
    pen.rgba = rgba;
    pen.w = w;
    pen.h = h;
    pen.count = 0;
    for (a = fx->nanims - 1; a >= 0; a--) { /* the last animation first: the ordering table draws it under the earlier ones */
        const SfxState *s;

        if (tick < 0 || tick >= fx->anims[a].duration) continue;
        s = &fx->anims[a].state[tick];
        if (!s->drawn) continue;
        drawFrame(fx, s, posX + s->x, posY + s->y, &pen);
    }
    return pen.count;
}
