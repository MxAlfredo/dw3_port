/*
 * 2D battle effects a mod brings; see sprite_fx_mod.h. The three files built here are read by sprite_fx.c (the Studio's picture) and by the game's own sprite effect path
 * (src/battle/battle_mode/sprite_effect.c, sprite_anim.c, gfx/sprite_drawer.c), whose layouts sprite_fx.c documents.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mods.h"
#include "port_log.h"
#include "script_json.h"
#include "sprite_fx_mod.h"
#include "text_data.h"
#include "../core/json.h"
#include "../core/png_read.h"

static void say(char *why, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#include <stdarg.h>
static void say(char *why, size_t cap, const char *fmt, ...) {
    va_list ap;

    if (why == NULL || cap == 0) return;
    va_start(ap, fmt);
    vsnprintf(why, cap, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------------ pictures */

void sfxmPictureFree(SfxmPicture *p) {
    free(p->idx);
    memset(p, 0, sizeof *p);
}

int sfxmPictureFromPng(const uint8_t *png, size_t len, SfxmPicture *out, char *why, size_t whyCap) {
    PngImage img;
    int i;
    char w[160] = "";

    memset(out, 0, sizeof *out);
    memset(&img, 0, sizeof img);
    if (pngReadIndexed(png, len, &img, w, sizeof w) != 0) {
        say(why, whyCap, "not an indexed PNG (colour type 3, as the game's textures are): %s", w);
        return -1;
    }
    out->w = img.w;
    out->h = img.h;
    out->idx = img.px; /* the picture keeps the pixels; the rest of the PngImage is plain data */
    img.px = NULL;
    out->nPal = img.nPal;
    memcpy(out->rgb, img.rgb, sizeof out->rgb);
    for (i = 0; i < 256; i++) out->alpha[i] = i < img.nAlpha ? img.alpha[i] : 255;
    pngImageFree(&img);
    return 0;
}

int sfxmPictureRead(const char *path, SfxmPicture *out, char *why, size_t whyCap) {
    uint8_t *data = NULL;
    size_t len = 0;
    int rc;

    memset(out, 0, sizeof *out);
    if (tdReadFile(path, &data, &len) != 0) {
        say(why, whyCap, "%s cannot be read", path);
        return -1;
    }
    rc = sfxmPictureFromPng(data, len, out, why, whyCap);
    free(data);
    return rc;
}

/* ------------------------------------------------------------------ the file */

static const char *const kBlend[] = {"half", "add", "subtract", "quarter"};

int sfxmSpecParse(const uint8_t *json, size_t len, SfxmSpec *out, char *why, size_t whyCap) {
    ExtJson root;
    const ExtJson *x, *frames;
    int i;

    memset(out, 0, sizeof *out);
    out->replaces = -1;
    memset(&root, 0, sizeof root);
    if (extJsonParse(json, len, &root) != 0) {
        say(why, whyCap, "not valid JSON");
        return -1;
    }
#define FAIL(...) do { say(why, whyCap, __VA_ARGS__); extJsonFree(&root); return -1; } while (0)
    x = extJsonGet(&root, "format");
    if (x == NULL || x->t != 1 || strcmp(x->str, "sprite-effect-v1") != 0) FAIL("\"format\" must be \"sprite-effect-v1\"");
    x = extJsonGet(&root, "replaces");
    if (x != NULL) {
        if (x->t != 0 || !extWhole(x->num, 0, 32767)) FAIL("\"replaces\" must be the id of an effect of the game (0 to 32767)");
        out->replaces = (int)x->num;
    }
    frames = extJsonGet(&root, "frames");
    if (frames == NULL || frames->t != 4 || frames->n < 1) FAIL("\"frames\" must be a list with at least one frame");
    if (frames->n > SFXM_MAX_FRAMES) FAIL("an effect has at most %d frames", SFXM_MAX_FRAMES);
    for (i = 0; i < frames->n; i++) {
        const ExtJson *f = &frames->v[i], *p;
        SfxmFrame *o = &out->frames[i];

        if (f->t != 2) FAIL("frame %d must be an object", i + 1);
        o->ticks = 1;
        o->scaleX = o->scaleY = 100;
        o->blend = -1;
        p = extJsonGet(f, "image");
        if (p == NULL || p->t != 1 || p->str[0] == '\0' || strlen(p->str) >= sizeof o->image || p->str[0] == '/' || strstr(p->str, "..") != NULL || strchr(p->str, '\\') != NULL)
            FAIL("frame %d: \"image\" must be a path of a PNG inside the effect's folder", i + 1);
        strcpy(o->image, p->str);
        p = extJsonGet(f, "ticks");
        if (p != NULL) {
            if (p->t != 0 || !extWhole(p->num, 1, 600)) FAIL("frame %d: \"ticks\" must be a whole number from 1 to 600", i + 1);
            o->ticks = (int)p->num;
        }
        p = extJsonGet(f, "offset");
        if (p != NULL) {
            if (p->t != 4 || p->n != 2 || p->v[0].t != 0 || p->v[1].t != 0 || !extWhole(p->v[0].num, -32768, 32767) || !extWhole(p->v[1].num, -32768, 32767)) FAIL("frame %d: \"offset\" must be [x, y], whole numbers of 16 bits", i + 1);
            o->offX = (int)p->v[0].num;
            o->offY = (int)p->v[1].num;
        }
        p = extJsonGet(f, "scale");
        if (p != NULL) {
            if (p->t != 4 || p->n != 2 || p->v[0].t != 0 || p->v[1].t != 0 || !extWhole(p->v[0].num, 1, 800) || !extWhole(p->v[1].num, 1, 800)) FAIL("frame %d: \"scale\" must be [x, y] in percent, 1 to 800", i + 1);
            o->scaleX = (int)p->v[0].num;
            o->scaleY = (int)p->v[1].num;
        }
        p = extJsonGet(f, "blend");
        if (p != NULL) {
            int b = -1, k;

            if (p->t != 1) FAIL("frame %d: \"blend\" must be \"none\", \"half\", \"add\", \"subtract\" or \"quarter\"", i + 1);
            if (strcmp(p->str, "none") != 0) {
                for (k = 0; k < 4; k++)
                    if (strcmp(p->str, kBlend[k]) == 0) b = k;
                if (b < 0) FAIL("frame %d: \"blend\" must be \"none\", \"half\", \"add\", \"subtract\" or \"quarter\"", i + 1);
            }
            o->blend = b;
        }
        if (f->n != 1 + (extJsonGet(f, "ticks") != NULL) + (extJsonGet(f, "offset") != NULL) + (extJsonGet(f, "scale") != NULL) + (extJsonGet(f, "blend") != NULL)) FAIL("frame %d has a field the format does not take", i + 1);
    }
    if (root.n != 2 + (extJsonGet(&root, "replaces") != NULL)) FAIL("the file has a field the format does not take");
    out->nframes = frames->n;
#undef FAIL
    extJsonFree(&root);
    return 0;
}

int sfxmSpecToJson(const SfxmSpec *s, char **json, size_t *len) {
    ExtJsonBuf b;
    int i;

    memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{\n  \"format\": \"sprite-effect-v1\"");
    if (s->replaces >= 0) {
        extJsonBufPut(&b, ",\n  \"replaces\": ");
        extJsonPutNumber(&b, s->replaces);
    }
    extJsonBufPut(&b, ",\n  \"frames\": [");
    for (i = 0; i < s->nframes; i++) {
        const SfxmFrame *f = &s->frames[i];

        extJsonBufPut(&b, i == 0 ? "\n    {" : ",\n    {");
        extJsonBufPut(&b, "\"image\": ");
        extJsonPutString(&b, f->image);
        extJsonBufPut(&b, ", \"ticks\": ");
        extJsonPutNumber(&b, f->ticks);
        extJsonBufPut(&b, ", \"offset\": [");
        extJsonPutNumber(&b, f->offX);
        extJsonBufPut(&b, ", ");
        extJsonPutNumber(&b, f->offY);
        extJsonBufPut(&b, "], \"scale\": [");
        extJsonPutNumber(&b, f->scaleX);
        extJsonBufPut(&b, ", ");
        extJsonPutNumber(&b, f->scaleY);
        extJsonBufPut(&b, "], \"blend\": ");
        extJsonPutString(&b, f->blend >= 0 && f->blend < 4 ? kBlend[f->blend] : "none");
        extJsonBufPut(&b, "}");
    }
    extJsonBufPut(&b, s->nframes > 0 ? "\n  ]\n}\n" : "]\n}\n");
    if (b.failed) {
        extJsonBufFree(&b);
        return -1;
    }
    *json = b.data;
    *len = b.len;
    return 0;
}

/* ------------------------------------------------------------------ building */

typedef struct Out {
    uint8_t *b;
    size_t n, cap;
} Out;

static void put8(Out *o, int v) {
    if (o->n == o->cap) {
        o->cap = o->cap ? o->cap * 2 : 256;
        o->b = realloc(o->b, o->cap);
    }
    o->b[o->n++] = (uint8_t)v;
}
static void put16(Out *o, int v) { put8(o, v & 0xFF), put8(o, v >> 8 & 0xFF); }
static void put32(Out *o, unsigned v) { put16(o, (int)(v & 0xFFFF)), put16(o, (int)(v >> 16)); }

void sfxmBuiltFree(SfxmBuilt *b) {
    free(b->file);
    memset(b, 0, sizeof *b);
}

/* a file of the game's layout holding the three entries of an effect, as the game's own effect files do (one file, the sheet and the animations in it: a script's "load" waits for the file):
   the offset table (entry 0 the sprite sheet, 1 the animations, 2 the TIMs, then the 0 the loaders look for) and the entries, each on a multiple of 4. The animations and the TIMs are archives
   of one entry themselves, as the game's references name an entry that is one. */
static uint8_t *innerArchive(const Out *entry, size_t *len) {
    uint8_t *p = malloc(entry->n + 8);

    if (p == NULL) return NULL;
    memset(p, 0, 8);
    p[0] = 8;
    memcpy(p + 8, entry->b, entry->n);
    *len = entry->n + 8;
    return p;
}

static size_t pad4(size_t n) { return (n + 3) & ~(size_t)3; }

static int fileOf(const Out *sheet, const Out *anims, const Out *tim, uint8_t **file, size_t *len) {
    size_t an = 0, tn = 0, o0 = 16, o1, o2, total;
    uint8_t *a = innerArchive(anims, &an), *t = innerArchive(tim, &tn), *f = NULL;
    int rc = -1;

    if (a == NULL || t == NULL) goto done;
    o1 = o0 + pad4(sheet->n);
    o2 = o1 + pad4(an);
    total = o2 + pad4(tn);
    f = calloc(total, 1);
    if (f == NULL) goto done;
    {
        const size_t at[3] = {o0, o1, o2};
        int k;

        for (k = 0; k < 3; k++) {
            f[4 * k] = (uint8_t)at[k], f[4 * k + 1] = (uint8_t)(at[k] >> 8), f[4 * k + 2] = (uint8_t)(at[k] >> 16), f[4 * k + 3] = (uint8_t)(at[k] >> 24);
        }
    }
    memcpy(f + o0, sheet->b, sheet->n);
    memcpy(f + o1, a, an);
    memcpy(f + o2, t, tn);
    *file = f;
    *len = total;
    rc = 0;
done:
    if (rc != 0) free(f);
    free(a);
    free(t);
    return rc;
}

static uint16_t colour15(int r, int g, int b, int stp) {
    int c = (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10;

    if (c == 0) c = 0x0421; /* 0 is the transparent texel: an opaque black is the darkest colour that is not */
    return (uint16_t)(c | (stp ? 0x8000 : 0));
}

int sfxmBuild(const SfxmSpec *spec, const SfxmPicture *pics, SfxmBuilt *out, char *why, size_t whyCap) {
    int n = spec->nframes, i, x = 0, y = 0, shelf = 0, atlasRows, palRows, rows;
    int (*pos)[2] = NULL;
    uint8_t *tex = NULL; /* PAGE x rows texels, one per byte, until packed */
    uint8_t (*maps)[256] = NULL; /* per picture: palette entry -> its number in the 4-bit palette (0 transparent) */
    uint16_t (*pal16)[16] = NULL;
    Out sheet = {0}, anims = {0}, tim = {0};
    int rc = -1, partsAt, framesAt, idsAt, ticks = 0, t;

    memset(out, 0, sizeof *out);
    if (n < 1 || n > SFXM_MAX_FRAMES) {
        say(why, whyCap, "an effect has 1 to %d frames", SFXM_MAX_FRAMES);
        return -1;
    }
    pos = calloc((size_t)n, sizeof *pos);
    pal16 = calloc((size_t)n, sizeof *pal16);
    maps = calloc((size_t)n, sizeof *maps);
    if (pos == NULL || pal16 == NULL || maps == NULL) goto done;
    /* each picture: its colours (at most 15 used, the transparent ones aside) and its place in the page, in shelves */
    for (i = 0; i < n; i++) {
        const SfxmPicture *p = &pics[i];
        int used[256] = {0}, k, nused = 0;
        size_t px;

        if (p->w < 1 || p->h < 1 || p->w > SFXM_PAGE || p->h > SFXM_PAGE - 4) {
            say(why, whyCap, "frame %d (%s) is %dx%d: a frame is at most %dx%d texels", i + 1, spec->frames[i].image, p->w, p->h, SFXM_PAGE, SFXM_PAGE - 4);
            goto done;
        }
        for (px = 0; px < (size_t)p->w * (size_t)p->h; px++)
            if (p->idx[px] < 256 && p->alpha[p->idx[px]] >= 128) used[p->idx[px]] = 1;
        for (k = 0; k < 256; k++) {
            if (used[k]) {
                if (nused >= SFXM_COLOURS) {
                    say(why, whyCap, "frame %d (%s) uses more than %d colours: the game's 4-bit textures hold %d and a transparent one; reduce its palette", i + 1, spec->frames[i].image, SFXM_COLOURS, SFXM_COLOURS);
                    goto done;
                }
                maps[i][k] = (uint8_t)++nused;
                pal16[i][nused] = colour15(p->rgb[k * 3], p->rgb[k * 3 + 1], p->rgb[k * 3 + 2], spec->frames[i].blend >= 0);
            }
        }
        if (x + p->w > SFXM_PAGE) {
            x = 0;
            y += shelf;
            shelf = 0;
        }
        pos[i][0] = x;
        pos[i][1] = y;
        x += p->w;
        if (p->h > shelf) shelf = p->h;
    }
    atlasRows = y + shelf;
    palRows = (n + 3) / 4;
    rows = atlasRows + palRows;
    if (rows > SFXM_PAGE) {
        say(why, whyCap, "the frames do not fit the 256x256 page: they take %d rows and their palettes %d more (at most %d in all)", atlasRows, palRows, SFXM_PAGE);
        goto done;
    }
    tex = calloc((size_t)SFXM_PAGE * (size_t)rows, 1);
    if (tex == NULL) goto done;
    for (i = 0; i < n; i++) {
        const SfxmPicture *p = &pics[i];
        int yy, xx;

        for (yy = 0; yy < p->h; yy++)
            for (xx = 0; xx < p->w; xx++) {
                int v = p->idx[(size_t)yy * (size_t)p->w + (size_t)xx];

                tex[(size_t)(pos[i][1] + yy) * SFXM_PAGE + (size_t)(pos[i][0] + xx)] = (uint8_t)(p->alpha[v] >= 128 ? maps[i][v] : 0);
            }
    }
    /* the TIM: 4-bit, no CLUT, 64 halfwords wide: the texels (four to a halfword, the first in the low nibble) and under them the palettes, four to a row */
    put32(&tim, 0x10);
    put32(&tim, 0);
    put32(&tim, 12 + 64u * (unsigned)rows * 2);
    put16(&tim, 0), put16(&tim, 0), put16(&tim, 64), put16(&tim, rows);
    {
        int r, c;

        for (r = 0; r < atlasRows; r++)
            for (c = 0; c < 64; c++) {
                const uint8_t *q = tex + (size_t)r * SFXM_PAGE + (size_t)c * 4;

                put16(&tim, q[0] | q[1] << 4 | q[2] << 8 | q[3] << 12);
            }
        for (r = 0; r < palRows; r++)
            for (c = 0; c < 64; c++) {
                int f = r * 4 + c / 16;

                put16(&tim, f < n ? pal16[f][c % 16] : 0);
            }
    }
    /* the sheet: [parts offset][ids offset][one offset per frame], the parts (14 bytes), the frames, the ids */
    partsAt = (2 + n) * 4;
    framesAt = partsAt + 14 * n;
    idsAt = framesAt + n * (6 + 6);
    put32(&sheet, (unsigned)partsAt);
    put32(&sheet, (unsigned)idsAt);
    for (i = 0; i < n; i++) put32(&sheet, (unsigned)(framesAt + i * 12));
    for (i = 0; i < n; i++) { /* part: u, v, w, h, clut x, clut y (relative to the page), mode 0 (4-bit) */
        put16(&sheet, pos[i][0]);
        put16(&sheet, pos[i][1]);
        put16(&sheet, pics[i].w);
        put16(&sheet, pics[i].h);
        put16(&sheet, (i % 4) * 16);
        put16(&sheet, atlasRows + i / 4);
        put16(&sheet, 0);
    }
    for (i = 0; i < n; i++) { /* frame: one part, the CLUT row 0, the blend; the part is centred on the effect's position */
        put16(&sheet, 1);
        put16(&sheet, 0);
        put16(&sheet, spec->frames[i].blend);
        put16(&sheet, i);
        put16(&sheet, -pics[i].w / 2);
        put16(&sheet, -pics[i].h / 2);
    }
    for (i = 0; i < n; i++) put8(&sheet, i);
    /* the animation: flags 0x3D (frame, x, y, scale x, scale y), five values a tick, the first tick's in the initial values */
    for (i = 0; i < n; i++) ticks += spec->frames[i].ticks;
    if (ticks > SFX_MAX_TICKS) {
        say(why, whyCap, "the effect lasts %d ticks: at most %d (%d seconds)", ticks, SFX_MAX_TICKS, SFX_MAX_TICKS / 60);
        goto done;
    }
    put16(&anims, 0x3D);
    put16(&anims, 5);
    put16(&anims, ticks);
    put16(&anims, 0); /* frame */
    put16(&anims, 0); /* clut row */
    put16(&anims, spec->frames[0].offX);
    put16(&anims, spec->frames[0].offY);
    put16(&anims, spec->frames[0].scaleX * 4096 / 100);
    put16(&anims, spec->frames[0].scaleY * 4096 / 100);
    put16(&anims, 0), put16(&anims, 0), put16(&anims, 0);
    for (i = 0; i < n; i++)
        for (t = 0; t < spec->frames[i].ticks; t++) {
            put16(&anims, i);
            put16(&anims, spec->frames[i].offX);
            put16(&anims, spec->frames[i].offY);
            put16(&anims, spec->frames[i].scaleX * 4096 / 100);
            put16(&anims, spec->frames[i].scaleY * 4096 / 100);
        }
    if (fileOf(&sheet, &anims, &tim, &out->file, &out->fileLen) != 0) goto done;
    out->ticks = ticks;
    out->atlasRows = atlasRows;
    out->rows = rows;
    rc = 0;
done:
    free(pos);
    free(pal16);
    free(maps);
    free(tex);
    free(tim.b);
    free(sheet.b);
    free(anims.b);
    return rc;
}

/* ------------------------------------------------------------------ the mods' effects */

#define MAX_EFFECTS 256

static SfxmEffect *sEffects[MAX_EFFECTS];
static int sCount;
static unsigned sGeneration = 1;
static int sLoaded; /* sfxmLoad (or sfxmReset) ran: a count asked before that reads the mods first */
/* ids kept for the whole run, so an effect added while the Studio is open never changes another's id */
static struct {
    char full[120];
    int id;
} sAssigned[MAX_EFFECTS];
static int sAssignedCount, sNextId = SFXM_FIRST_ID;

void sfxmReset(void) {
    int i;

    sLoaded = 1;
    sGeneration++;
    for (i = 0; i < sCount; i++) {
        sfxmBuiltFree(&sEffects[i]->built);
        free(sEffects[i]);
        sEffects[i] = NULL;
    }
    sCount = 0;
}

static int idFor(const char *full) {
    int i;

    for (i = 0; i < sAssignedCount; i++)
        if (strcmp(sAssigned[i].full, full) == 0) return sAssigned[i].id;
    if (sAssignedCount >= MAX_EFFECTS) return -1;
    snprintf(sAssigned[sAssignedCount].full, sizeof sAssigned[0].full, "%s", full);
    sAssigned[sAssignedCount].id = sNextId++;
    return sAssigned[sAssignedCount++].id;
}

int sfxmBuildFolder(const char *dir, const SfxmSpec *spec, SfxmBuilt *built, char *why, size_t whyCap) {
    char path[1200];
    SfxmPicture *pics = NULL;
    int i, rc = -1;

    memset(built, 0, sizeof *built);
    pics = calloc((size_t)(spec->nframes > 0 ? spec->nframes : 1), sizeof *pics);
    if (pics == NULL) return -1;
    for (i = 0; i < spec->nframes; i++) {
        char w[200] = "";

        snprintf(path, sizeof path, "%s/%s", dir, spec->frames[i].image);
        if (sfxmPictureRead(path, &pics[i], w, sizeof w) != 0) {
            say(why, whyCap, "frame %d: %s", i + 1, w);
            goto done;
        }
    }
    rc = sfxmBuild(spec, pics, built, why, whyCap);
done:
    for (i = 0; i < spec->nframes; i++) sfxmPictureFree(&pics[i]);
    free(pics);
    return rc;
}

int sfxmReadFolder(const char *dir, SfxmSpec *spec, SfxmBuilt *built, char *why, size_t whyCap) {
    char path[1200];
    uint8_t *data = NULL;
    size_t len = 0;
    int rc;

    memset(built, 0, sizeof *built);
    snprintf(path, sizeof path, "%s/effect.json", dir);
    if (tdReadFile(path, &data, &len) != 0) {
        say(why, whyCap, "%s cannot be read", path);
        return -1;
    }
    rc = sfxmSpecParse(data, len, spec, why, whyCap);
    free(data);
    return rc != 0 ? -1 : sfxmBuildFolder(dir, spec, built, why, whyCap);
}

static int byName(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int sfxmLoad(void) {
    int m;

    sfxmReset();
    for (m = 0; m < modsCount(); m++) {
        char root[1200], dir[1400];
        DIR *d;
        struct dirent *e;
        char *names[MAX_EFFECTS];
        int n = 0, i;

        if (strcmp(modsKindOf(m), "content") != 0 || !assetModDir(m, NULL, "effects", root, sizeof root)) continue;
        d = opendir(root);
        if (d == NULL) continue;
        while ((e = readdir(d)) != NULL && n < MAX_EFFECTS) {
            if (e->d_name[0] == '.' || !extValidKey(e->d_name)) continue;
            names[n++] = strdup(e->d_name);
        }
        closedir(d);
        qsort(names, (size_t)n, sizeof names[0], byName);
        for (i = 0; i < n; i++) {
            SfxmEffect *fx = calloc(1, sizeof *fx);
            char why[300] = "", full[120];

            snprintf(dir, sizeof dir, "%s/%s", root, names[i]);
            if (fx == NULL) {
                free(names[i]);
                continue;
            }
            if (sCount >= MAX_EFFECTS || sfxmReadFolder(dir, &fx->spec, &fx->built, why, sizeof why) != 0) {
                plogLine("sprite-fx", "%s rejected: %s\n", dir, why[0] != '\0' ? why : "too many effects");
                free(fx);
                free(names[i]);
                continue;
            }
            snprintf(fx->mod, sizeof fx->mod, "%s", modsNameOf(m));
            snprintf(fx->name, sizeof fx->name, "%s", names[i]);
            fx->replaces = fx->spec.replaces;
            snprintf(full, sizeof full, "%s:%s", fx->mod, fx->name);
            fx->id = fx->replaces >= 0 ? fx->replaces : idFor(full);
            if (fx->id < 0) {
                plogLine("sprite-fx", "%s rejected: too many effects\n", dir);
                sfxmBuiltFree(&fx->built);
                free(fx);
                free(names[i]);
                continue;
            }
            PLOG("sprite-fx", PLOG_MODS, "sprite effect %s:%s ready as %d (%d frames, %d ticks)%s\n", fx->mod, fx->name, fx->id, fx->spec.nframes, fx->built.ticks, fx->replaces >= 0 ? ", replaces the game's" : "");
            sEffects[sCount++] = fx;
            free(names[i]);
        }
    }
    return sCount;
}

int sfxmCount(void) {
    if (!sLoaded) sfxmLoad(); /* a unit that asks before the game's loaders ran (the Studio's panels) reads the mods first */
    return sCount;
}
unsigned sfxmGeneration(void) { return sGeneration; }
const SfxmEffect *sfxmAt(int i) { return i >= 0 && i < sCount ? sEffects[i] : NULL; }

const SfxmEffect *sfxmFind(int id) {
    const SfxmEffect *found = NULL;
    int i;

    if (!sLoaded) sfxmLoad();
    for (i = 0; i < sCount; i++)
        if (sEffects[i]->id == id) found = sEffects[i]; /* the last mod wins, as the game's own "last entry" does */
    return found;
}

int sfxmIdOfName(const char *fullName) {
    int i;

    if (!sLoaded) sfxmLoad();
    for (i = 0; i < sCount; i++) {
        char full[120];

        snprintf(full, sizeof full, "%s:%s", sEffects[i]->mod, sEffects[i]->name);
        if (sEffects[i]->replaces < 0 && strcmp(full, fullName) == 0) return sEffects[i]->id;
    }
    return -1;
}

const char *sfxmNameOfId(int id) {
    static char name[120];
    const SfxmEffect *fx = sfxmFind(id); /* reads the mods when nobody has yet */

    if (fx == NULL || fx->replaces >= 0) return NULL;
    snprintf(name, sizeof name, "%s:%s", fx->mod, fx->name);
    return name;
}

/* ------------------------------------------------------------------ for the Studio's preview */

static SfxTables sMerged;
static SfxEntry *sMergedEntries;
static SfxSheet *sMergedSheets;
static const SfxIo *sBase;
static SfxIo sIo;

/* synthetic file numbers: one to an effect */
static unsigned char *serve(void *ud, int file, size_t *len) {
    const int i = file - SFXM_FILE_BASE;
    unsigned char *copy;

    (void)ud;
    if (file < SFXM_FILE_BASE || i >= sCount) return sBase != NULL && sBase->file != NULL ? sBase->file(sBase->ud, file, len) : NULL;
    copy = malloc(sEffects[i]->built.fileLen);
    if (copy == NULL) return NULL;
    memcpy(copy, sEffects[i]->built.file, sEffects[i]->built.fileLen);
    *len = sEffects[i]->built.fileLen;
    return copy;
}

const SfxTables *sfxmTables(const SfxTables *game) {
    int n = 0, i;

    free(sMergedEntries);
    free(sMergedSheets);
    sMergedEntries = NULL;
    sMergedSheets = NULL;
    if (game == NULL) return NULL;
    while (game->effects[n].id != -1) n++;
    sMergedEntries = malloc(((size_t)n + (size_t)sCount + 1) * sizeof *sMergedEntries);
    sMergedSheets = malloc(((size_t)game->nSheets + (size_t)sCount + 1) * sizeof *sMergedSheets);
    if (sMergedEntries == NULL || sMergedSheets == NULL) return NULL;
    memcpy(sMergedEntries, game->effects, (size_t)n * sizeof *sMergedEntries);
    memcpy(sMergedSheets, game->sheets, (size_t)game->nSheets * sizeof *sMergedSheets);
    for (i = 0; i < sCount; i++) {
        const int file = SFXM_FILE_BASE + i;

        sMergedSheets[game->nSheets + i].images = file << 16 | SFXM_ENTRY_IMAGES;
        sMergedSheets[game->nSheets + i].sheet = file << 16 | SFXM_ENTRY_SHEET;
        sMergedSheets[game->nSheets + i].texX = SFXM_TEX_X;
        sMergedSheets[game->nSheets + i].texY = SFXM_TEX_Y;
        sMergedEntries[n + i].id = sEffects[i]->id;
        sMergedEntries[n + i].sheet = game->nSheets + i;
        sMergedEntries[n + i].file = file << 16 | SFXM_ENTRY_ANIMS;
    }
    sMergedEntries[n + sCount].id = -1;
    sMergedEntries[n + sCount].sheet = 0;
    sMergedEntries[n + sCount].file = 0;
    sMerged = *game;
    sMerged.effects = sMergedEntries;
    sMerged.sheets = sMergedSheets;
    sMerged.nSheets = game->nSheets + sCount;
    return &sMerged;
}

const SfxIo *sfxmIo(const SfxIo *base) {
    sBase = base;
    sIo.file = serve;
    sIo.ud = NULL;
    return &sIo;
}

/* ------------------------------------------------------------------ the names a script file may say */

static int idOfName(void *ud, int kind, const char *name) {
    (void)ud;
    return kind == SF_EFFECT ? sfxmIdOfName(name) : -1;
}

static const char *nameOfId(void *ud, int kind, int id) {
    (void)ud;
    return kind == SF_EFFECT ? sfxmNameOfId(id) : NULL;
}

/* The names are known from the start of the program wherever this unit is linked: the first script file that names an effect reads the mods (a Studio panel, a test, the game's loaders
   all ask the same way). */
__attribute__((constructor)) static void installNamesAtStart(void) { sfxmInstallNames(); }

void sfxmInstallNames(void) {
    ScriptNames n;

    n.idOf = idOfName;
    n.nameOf = nameOfId;
    n.ud = NULL;
    scriptJsonAddNames(&n);
}

/* ------------------------------------------------------------------ one effect on its own, for the editor's preview */

static const SfxmBuilt *sOpenBuilt;

static unsigned char *serveOne(void *ud, int file, size_t *len) {
    unsigned char *copy;

    (void)ud;
    if (file != 1 || sOpenBuilt == NULL) return NULL;
    copy = malloc(sOpenBuilt->fileLen);
    if (copy == NULL) return NULL;
    memcpy(copy, sOpenBuilt->file, sOpenBuilt->fileLen);
    *len = sOpenBuilt->fileLen;
    return copy;
}

int sfxmOpenBuilt(const SfxmBuilt *b, SfxFx **out, char *why, size_t whyCap) {
    SfxEntry entries[2];
    SfxSheet sheet;
    SfxTables t;
    SfxIo io;

    sheet.images = 1 << 16 | SFXM_ENTRY_IMAGES;
    sheet.sheet = 1 << 16 | SFXM_ENTRY_SHEET;
    sheet.texX = SFXM_TEX_X;
    sheet.texY = SFXM_TEX_Y;
    entries[0].id = 1;
    entries[0].sheet = 0;
    entries[0].file = 1 << 16 | SFXM_ENTRY_ANIMS;
    entries[1].id = -1;
    entries[1].sheet = 0;
    entries[1].file = 0;
    t.effects = entries;
    t.sheets = &sheet;
    t.nSheets = 1;
    t.preloads = NULL;
    t.nPreloads = 0;
    io.file = serveOne;
    io.ud = NULL;
    sOpenBuilt = b; /* read while sfxOpen runs: the effect keeps its own copy of what it needs */
    return sfxOpen(&t, &io, 1, out, why, whyCap);
}
