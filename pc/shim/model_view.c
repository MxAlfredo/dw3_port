/* A reader of a baked model archive for a viewer; see model_view.h. The layout is docs/formats.md 4.6 as model_bake.c writes it. */
#include "model_view.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Rd {
    const uint8_t *p;
    size_t len;
    char *err;
    size_t cap;
} Rd;

static int bad(Rd *r, const char *what) {
    if (r->err != NULL && r->cap > 0) snprintf(r->err, r->cap, "the model is damaged: %s", what);
    return -1;
}

static uint32_t u32(const uint8_t *q) { return (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24; }
static int16_t s16(const uint8_t *q) { return (int16_t)(uint16_t)(q[0] | q[1] << 8); }

/* the offset of entry i of the archive that starts at `base` (0: absent); -1 when it does not fit */
static long entryAt(Rd *r, size_t base, int i) {
    size_t at;
    if (base + 4 * (size_t)(i + 1) > r->len) return -1;
    at = u32(r->p + base + 4 * (size_t)i);
    if (at == 0) return 0;
    if (base + at >= r->len) return -1;
    return (long)(base + at);
}

static int parseMesh(Rd *r, size_t base, MvBone *b) {
    long v = entryAt(r, base, 0), n = entryAt(r, base, 1), c = entryAt(r, base, 2);
    size_t cap = 0, at;
    int quad = 0, lit = 0, tex = 0, k, i;
    int ub = 0, vb = 0, cx = 0, cy = 0;
    if (v <= 0 || n <= 0 || c <= 0) return bad(r, "a mesh entry is missing");
    b->nv = s16(r->p + v);
    b->nn = s16(r->p + n);
    if (b->nv < 0 || b->nn < 0 || (size_t)v + 6 + 6 * (size_t)b->nv > r->len || (size_t)n + 6 + 6 * (size_t)b->nn > r->len) return bad(r, "a mesh is cut short");
    b->v = (int16_t(*)[3])calloc((size_t)b->nv + 1, sizeof *b->v);
    b->n = (int16_t(*)[3])calloc((size_t)b->nn + 1, sizeof *b->n);
    if (b->v == NULL || b->n == NULL) return bad(r, "out of memory");
    for (i = 0; i < b->nv; i++)
        for (k = 0; k < 3; k++) b->v[i][k] = s16(r->p + v + 6 + 6 * i + 2 * k);
    for (i = 0; i < b->nn; i++)
        for (k = 0; k < 3; k++) b->n[i][k] = s16(r->p + n + 6 + 6 * i + 2 * k);
    at = (size_t)c;
    while (at < r->len && r->p[at] != 0xFF) {
        const unsigned op = r->p[at], hi = op >> 4, lo = op & 15;
        if (hi >= 8 && hi <= 14) {
            if (hi == 8) quad = (int)lo;
            if (hi == 9) tex = (int)lo;
            if (hi == 12) lit = (int)lo;
            at++;
        } else if (hi == 0 && lo == 1) {
            if (at + 7 > r->len) return bad(r, "a texture command is cut short");
            ub = r->p[at + 1];
            vb = r->p[at + 3];
            cx = r->p[at + 4];
            cy = r->p[at + 5];
            at += 7;
        } else if (hi == 0 && lo >= 2 && lo <= 5) {
            at += 4;
        } else if (hi == 0 && lo == 0) {
            while (at < r->len && r->p[at] == 0) {
                const int pk = quad ? 4 : 3;
                size_t need = 1 + (size_t)pk + (lit ? (size_t)pk : 0) + (tex ? 2 * (size_t)pk : 0);
                int q[4], nr[4], uv[4][2], tri;
                if (at + need > r->len) return bad(r, "a polygon is cut short");
                for (k = 0; k < pk; k++) q[k] = r->p[at + 1 + k];
                for (k = 0; k < pk; k++) nr[k] = lit ? r->p[at + 1 + pk + k] : 0;
                for (k = 0; k < pk; k++) {
                    const size_t o = at + 1 + pk + (lit ? (size_t)pk : 0) + 2 * (size_t)k;
                    uv[k][0] = tex ? (r->p[o] + ub) & 0xFF : 0;
                    uv[k][1] = tex ? (r->p[o + 1] + vb) & 0xFF : 0;
                }
                for (tri = 0; tri < (quad ? 2 : 1); tri++) {
                    static const int pick[2][3] = {{0, 1, 2}, {2, 1, 3}};
                    MvPoly *pl;
                    if ((size_t)b->np >= cap) {
                        MvPoly *grown;
                        cap = cap ? cap * 2 : 64;
                        grown = (MvPoly *)realloc(b->p, cap * sizeof *grown);
                        if (grown == NULL) return bad(r, "out of memory");
                        b->p = grown;
                    }
                    pl = &b->p[b->np++];
                    for (k = 0; k < 3; k++) {
                        const int s = pick[tri][k];
                        if (q[s] >= b->nv || (lit && nr[s] >= b->nn)) return bad(r, "a polygon names a vertex or normal that is not there");
                        pl->idx[k] = (uint8_t)q[s];
                        pl->nrm[k] = (uint8_t)(lit ? nr[s] : 0);
                        pl->uv[k][0] = (uint8_t)uv[s][0];
                        pl->uv[k][1] = (uint8_t)uv[s][1];
                    }
                    pl->clutX = (uint8_t)cx;
                    pl->clutY = (uint8_t)cy;
                }
                at += need;
            }
        } else {
            return bad(r, "a mesh has a command the game does not know");
        }
    }
    if (at >= r->len) return bad(r, "a mesh has no end");
    return 0;
}

static int parseKeys(Rd *r, size_t base, MvBone *b) {
    uint32_t o[4];
    int c, i;
    if (base + 16 > r->len) return bad(r, "the keys are cut short");
    for (c = 0; c < 4; c++) o[c] = u32(r->p + base + 4 * c);
    for (c = 0; c < 3; c++) {
        if (o[c + 1] < o[c] || base + o[c + 1] > r->len || (o[c + 1] - o[c]) % 8 != 0 || o[c + 1] == o[c]) return bad(r, "a list of keys does not fit");
        b->nk[c] = (int)((o[c + 1] - o[c]) / 8);
        b->k[c] = (MvKey *)calloc((size_t)b->nk[c], sizeof(MvKey));
        if (b->k[c] == NULL) return bad(r, "out of memory");
        for (i = 0; i < b->nk[c]; i++) {
            const uint8_t *q = r->p + base + o[c] + 8 * (size_t)i;
            b->k[c][i].x = s16(q);
            b->k[c][i].y = s16(q + 2);
            b->k[c][i].z = s16(q + 4);
            b->k[c][i].f = s16(q + 6);
        }
    }
    return 0;
}

static int parseTexture(Rd *r, size_t base, ModelView *mv) {
    size_t at, n, got = 0;
    uint8_t *raw;
    long t = entryAt(r, base, 2);
    if (t <= 0) return 0; /* no texture */
    if ((size_t)t + 8 + 8 > r->len) return bad(r, "the texture is cut short");
    at = (size_t)t + u32(r->p + t);
    if (at + 8 > r->len || memcmp(r->p + at, "RLEN", 4) != 0) return bad(r, "the texture is not RLEN");
    n = u32(r->p + at + 4);
    if (n < 20 + 2 * MV_TEX * 64 || n > 1u << 20) return bad(r, "the texture has the wrong size");
    raw = (uint8_t *)malloc(n);
    if (raw == NULL) return bad(r, "out of memory");
    at += 8;
    while (at < r->len && got < n) {
        const unsigned c = r->p[at++];
        if (c == 0) break;
        if (c & 0x80) {
            size_t run = c & 0x7F;
            if (at >= r->len || got + run > n) break;
            memset(raw + got, r->p[at++], run);
            got += run;
        } else {
            if (at + c > r->len || got + c > n) break;
            memcpy(raw + got, r->p + at, c);
            at += c;
            got += c;
        }
    }
    if (got != n || u32(raw) != 0x10 || u32(raw + 4) != 2 || (raw[16] | raw[17] << 8) != 64 || (raw[18] | raw[19] << 8) != MV_TEX) {
        free(raw);
        return bad(r, "the texture is not the 64x256 image of a model");
    }
    {
        int i;
        for (i = 0; i < MV_TEX * 64; i++) mv->tex[i] = (uint16_t)(raw[20 + 2 * i] | raw[21 + 2 * i] << 8);
    }
    free(raw);
    mv->hasTexture = 1;
    return 0;
}

static int parseMotions(Rd *r, size_t base, ModelView *mv) {
    int slot;
    for (slot = 0; slot < MV_SLOTS; slot++) {
        long e = entryAt(r, base, slot);
        size_t at, count = 0;
        MvStep *st;
        if (e < 0) return bad(r, "a motion slot does not fit");
        if (e == 0) continue;
        at = (size_t)e;
        while (at + 8 <= r->len && s16(r->p + at) != 0x7FFF && count < 20000) {
            count++;
            at += 8;
        }
        if (at + 8 > r->len) return bad(r, "a motion has no end");
        st = (MvStep *)calloc(count + 1, sizeof *st);
        if (st == NULL) return bad(r, "out of memory");
        for (at = 0; at < count; at++) {
            const uint8_t *q = r->p + e + 8 * at;
            st[at].index = s16(q);
            st[at].count = s16(q + 2);
            st[at].frame = s16(q + 4);
            st[at].endFrame = s16(q + 6);
        }
        mv->steps[slot] = st;
        mv->nsteps[slot] = (int)count;
    }
    return 0;
}

int modelViewParse(const uint8_t *blob, size_t len, ModelView *mv, char *err, size_t errCap) {
    Rd r;
    long model, motions;
    int i, nb;
    r.p = blob;
    r.len = len;
    r.err = err;
    r.cap = errCap;
    memset(mv, 0, sizeof *mv);
    if (blob == NULL || len < 16) {
        bad(&r, "too short");
        return -1;
    }
    model = entryAt(&r, 0, 1);
    motions = entryAt(&r, 0, 0);
    if (model <= 0 || (size_t)model + 8 > len) {
        bad(&r, "no model entry");
        return -1;
    }
    nb = (int)u32(blob + model + 4) + 1;
    if (nb < 2 || nb > 4096 || (size_t)model + 8 + 12 * (size_t)(nb - 1) > len) {
        bad(&r, "the bone count does not fit");
        return -1;
    }
    mv->nbones = nb;
    mv->bones = (MvBone *)calloc((size_t)nb, sizeof(MvBone));
    if (mv->bones == NULL) {
        bad(&r, "out of memory");
        return -1;
    }
    mv->bones[0].parent = -1;
    for (i = 1; i < nb; i++) {
        const uint8_t *q = blob + model + 8 + 12 * (size_t)(i - 1);
        const long mesh = entryAt(&r, 0, (int)u32(q + 4)), keys = entryAt(&r, 0, (int)u32(q + 8));
        const uint32_t parent = u32(q);
        if (parent >= (uint32_t)i || mesh <= 0 || keys <= 0) {
            bad(&r, "a bone does not fit");
            modelViewFree(mv);
            return -1;
        }
        mv->bones[i].parent = (int)parent;
        if (parseMesh(&r, (size_t)mesh, &mv->bones[i]) != 0 || parseKeys(&r, (size_t)keys, &mv->bones[i]) != 0) {
            modelViewFree(mv);
            return -1;
        }
    }
    if (parseTexture(&r, 0, mv) != 0 || (motions > 0 && parseMotions(&r, (size_t)motions, mv) != 0)) {
        modelViewFree(mv);
        return -1;
    }
    return 0;
}

void modelViewFree(ModelView *mv) {
    int i, c;
    if (mv == NULL) return;
    for (i = 0; mv->bones != NULL && i < mv->nbones; i++) {
        free(mv->bones[i].v);
        free(mv->bones[i].n);
        free(mv->bones[i].p);
        for (c = 0; c < 3; c++) free(mv->bones[i].k[c]);
    }
    free(mv->bones);
    for (i = 0; i < MV_SLOTS; i++) free(mv->steps[i]);
    memset(mv, 0, sizeof *mv);
}

/* ---- pose ---- */

static void sample(const MvBone *b, int comp, int frame, double out[3]) {
    const MvKey *k = b->k[comp];
    const int n = b->nk[comp];
    int i = 0;
    while (i < n && k[i].f < frame) i++;
    if (i >= n) i = n - 1;
    if (i == 0 || k[i].f == frame || k[i].f <= k[i - 1].f) {
        out[0] = k[i].x;
        out[1] = k[i].y;
        out[2] = k[i].z;
    } else {
        const double t = (double)(frame - k[i - 1].f) / (double)(k[i].f - k[i - 1].f);
        out[0] = k[i - 1].x + (k[i].x - k[i - 1].x) * t;
        out[1] = k[i - 1].y + (k[i].y - k[i - 1].y) * t;
        out[2] = k[i - 1].z + (k[i].z - k[i - 1].z) * t;
    }
}

/* one bone's three channels (position, rotation, scale: 4096 = 1.0) at a moment; bone 0 has none (the game sets the root's from its control) */
typedef struct Chan {
    double pos[3], rot[3], scl[3];
} Chan;

static void chansAt(const ModelView *mv, int frame, Chan *c) {
    int i;
    for (i = 0; i < mv->nbones; i++) {
        if (i == 0) {
            memset(&c[0], 0, sizeof c[0]);
            c[0].scl[0] = c[0].scl[1] = c[0].scl[2] = 4096.0;
            continue;
        }
        sample(&mv->bones[i], 0, frame, c[i].pos);
        sample(&mv->bones[i], 1, frame, c[i].rot);
        sample(&mv->bones[i], 2, frame, c[i].scl);
    }
}

/* the bones' world matrices and positions from their channels: local = R * diag(scale), world = parent * local */
static void buildPose(const ModelView *mv, const Chan *ch, double (*R)[9], double (*T)[3], uint8_t *visible) {
    int i, r, c, m;
    for (i = 0; i < mv->nbones; i++) {
        double L[9], tl[3];
        const double a = 2.0 * 3.14159265358979323846 / 4096.0;
        double sx, cx, sy, cy, sz, cz, Rl[9];
        const double *pos = ch[i].pos, *rot = ch[i].rot, *scl = ch[i].scl;
        visible[i] = 1;
        if (i == 0) {
            for (m = 0; m < 9; m++) R[0][m] = (m % 4 == 0) ? 1.0 : 0.0;
            T[0][0] = T[0][1] = T[0][2] = 0.0;
            continue;
        }
        sx = sin(rot[0] * a); cx = cos(rot[0] * a);
        sy = sin(rot[1] * a); cy = cos(rot[1] * a);
        sz = sin(rot[2] * a); cz = cos(rot[2] * a);
        Rl[0] = cz * cy; Rl[1] = cz * sy * sx - sz * cx; Rl[2] = cz * sy * cx + sz * sx;
        Rl[3] = sz * cy; Rl[4] = sz * sy * sx + cz * cx; Rl[5] = sz * sy * cx - cz * sx;
        Rl[6] = -sy;     Rl[7] = cy * sx;                Rl[8] = cy * cx;
        for (r = 0; r < 3; r++)
            for (c = 0; c < 3; c++) L[r * 3 + c] = Rl[r * 3 + c] * scl[c] / 4096.0;
        {
            const int p = mv->bones[i].parent;
            const double *Rp = R[p];
            for (r = 0; r < 3; r++) {
                for (c = 0; c < 3; c++) R[i][r * 3 + c] = Rp[r * 3] * L[c] + Rp[r * 3 + 1] * L[3 + c] + Rp[r * 3 + 2] * L[6 + c];
                tl[r] = pos[r];
            }
            for (r = 0; r < 3; r++) T[i][r] = Rp[r * 3] * tl[0] + Rp[r * 3 + 1] * tl[1] + Rp[r * 3 + 2] * tl[2] + T[p][r];
        }
        {
            const double ax = fabs(scl[0]), ay = fabs(scl[1]), az = fabs(scl[2]);
            visible[i] = (ax > 48 || ay > 48 || az > 48) ? 1 : 0;
        }
    }
}

static void poseFailed(const ModelView *mv, double (*R)[9], double (*T)[3], uint8_t *visible) {
    int i, m;
    for (i = 0; i < mv->nbones; i++) {
        for (m = 0; m < 9; m++) R[i][m] = (m % 4 == 0) ? 1.0 : 0.0;
        T[i][0] = T[i][1] = T[i][2] = 0.0;
        visible[i] = 0;
    }
}

void modelViewPose(const ModelView *mv, int frame, double (*R)[9], double (*T)[3], uint8_t *visible) {
    Chan *ch = (Chan *)malloc((size_t)(mv->nbones > 0 ? mv->nbones : 1) * sizeof *ch);
    if (ch == NULL) {
        poseFailed(mv, R, T, visible);
        return;
    }
    chansAt(mv, frame, ch);
    buildPose(mv, ch, R, T, visible);
    free(ch);
}

/* ---- motion ---- */

int modelViewMotion(const ModelView *mv, int slot, int *frames, int cap, int *loopFrom) {
    int n = 0, i, loop = -1;
    const MvStep *st;
    if (loopFrom != NULL) *loopFrom = -1;
    if (slot < 0 || slot >= MV_SLOTS || mv->nsteps[slot] == 0) return 0;
    st = mv->steps[slot];
    for (i = 0; i < mv->nsteps[slot]; i++) {
        int k;
        if (st[i].count == 0) {
            if (st[i].frame == -32768) loop = st[i].endFrame;
            break;
        }
        for (k = 0; k < st[i].count && n < cap; k++) frames[n++] = st[i].endFrame != 0 ? st[i].frame + k : -1; /* -1: a blend tick */
    }
    {
        int last = -1, j;
        for (j = n - 1; j >= 0; j--) { /* a blend tick holds the frame it blends to (the next one played, else the previous) */
            if (frames[j] >= 0) last = frames[j];
            else frames[j] = last;
        }
        last = -1;
        for (j = 0; j < n; j++) {
            if (frames[j] >= 0) last = frames[j];
            else frames[j] = last;
        }
        for (j = 0; j < n; j++)
            if (frames[j] < 0) frames[j] = 0;
    }
    if (loopFrom != NULL) *loopFrom = (loop >= 0 && n > 0) ? (loop < n ? loop : n - 1) : -1;
    return n;
}

/* The first frame of the idle motion (slot 0): the game's idleFrames[0] (model_mesh.c:327-331), which a blend "into -1" goes to and a blend with nothing before it starts from. */
static int idleFrame(const ModelView *mv) {
    return (mv->nsteps[0] > 0 && mv->steps[0][0].count != 0) ? mv->steps[0][0].frame : 0;
}

/* model_mesh.c FIGHTSTG_setMotion: a step with endFrame 0 and `count` ticks is `count` blend ticks toward the next step's frame (-1: the idle's), from the previous
   step's endFrame (the first step: 0xFFFF, the pose the model has), with the weight ((i + 1) << 12) / (count + 1); every other step plays frame, frame + 1... */
int modelViewTicks(const ModelView *mv, int slot, MvTick *out, int cap, int *loopFrom) {
    int n = 0, i, loop = -1;
    const MvStep *st;
    if (loopFrom != NULL) *loopFrom = -1;
    if (slot < 0 || slot >= MV_SLOTS || mv->nsteps[slot] == 0) return 0;
    st = mv->steps[slot];
    for (i = 0; i < mv->nsteps[slot]; i++) {
        int k;
        if (st[i].count == 0) {
            if (st[i].frame == -32768) loop = st[i].endFrame;
            break;
        }
        if (st[i].endFrame != 0) {
            for (k = 0; k < st[i].count && n < cap; k++, n++) {
                out[n].frame = st[i].frame + k;
                out[n].weight = -1;
                out[n].from = -1;
                out[n].start = n;
            }
        } else {
            int to = i + 1 < mv->nsteps[slot] ? st[i + 1].frame : 0;
            const int from = i > 0 && st[i - 1].endFrame >= 0 ? st[i - 1].endFrame : -1;
            if (to == -1) to = idleFrame(mv);
            for (k = 0; k < st[i].count && n < cap; k++, n++) {
                out[n].frame = to;
                out[n].weight = ((k + 1) << 12) / (st[i].count + 1);
                out[n].from = from;
                /* a blend toward the frame the last one blends toward keeps its starting pose (the game saves it when blendTarget changes) */
                if (n > 0 && out[n - 1].weight >= 0 && out[n - 1].frame == to) {
                    out[n].start = out[n - 1].start;
                    out[n].from = out[n - 1].from;
                } else {
                    out[n].start = n;
                }
            }
        }
    }
    if (loopFrom != NULL) *loopFrom = (loop >= 0 && n > 0) ? (loop < n ? loop : n - 1) : -1;
    return n;
}

/* model_mesh.c FIGHTSTG_blendBone: every channel moves from the starting pose toward the first key at or after the target frame (not interpolated between keys)
   by weight / 4096 (the GTE's GPF with IR0 = weight: a floor); a scale with a zero on either side is the key itself. */
static void blendChans(const ModelView *mv, const Chan *prev, int target, int weight, Chan *out) {
    int i, a, comp;
    for (i = 0; i < mv->nbones; i++) {
        if (i == 0) {
            out[0] = prev[0];
            continue;
        }
        for (comp = 0; comp < 3; comp++) {
            const MvBone *b = &mv->bones[i];
            const MvKey *k = b->k[comp];
            int j = 0;
            const double *pv = comp == 0 ? prev[i].pos : comp == 1 ? prev[i].rot : prev[i].scl;
            double *o = comp == 0 ? out[i].pos : comp == 1 ? out[i].rot : out[i].scl;
            double cur[3];
            while (j < b->nk[comp] && k[j].f < target) j++;
            if (j >= b->nk[comp]) j = b->nk[comp] - 1;
            cur[0] = k[j].x;
            cur[1] = k[j].y;
            cur[2] = k[j].z;
            if (comp == 2 && (pv[0] == 0 || pv[1] == 0 || pv[2] == 0 || cur[0] == 0 || cur[1] == 0 || cur[2] == 0)) {
                for (a = 0; a < 3; a++) o[a] = cur[a];
                continue;
            }
            for (a = 0; a < 3; a++) o[a] = pv[a] + floor((cur[a] - pv[a]) * weight / 4096.0);
        }
    }
}

static void tickChans(const ModelView *mv, const MvTick *t, int n, int i, Chan *out, Chan *work, int depth) {
    Chan *prev = work + (size_t)depth * (size_t)mv->nbones;
    if (i < 0 || i >= n || t[i].weight < 0) {
        chansAt(mv, i >= 0 && i < n ? t[i].frame : idleFrame(mv), out);
        return;
    }
    if (t[i].from >= 0) chansAt(mv, t[i].from, prev);
    else if (t[i].start > 0 && depth < 7) tickChans(mv, t, n, t[i].start - 1, prev, work, depth + 1);
    else chansAt(mv, idleFrame(mv), prev);
    blendChans(mv, prev, t[i].frame, t[i].weight, out);
}

void modelViewPoseTick(const ModelView *mv, const MvTick *ticks, int n, int i, double (*R)[9], double (*T)[3], uint8_t *visible) {
    const size_t nb = (size_t)(mv->nbones > 0 ? mv->nbones : 1);
    Chan *ch = (Chan *)malloc(nb * 9 * sizeof *ch); /* the result and 8 levels of starting poses */
    if (ch == NULL) {
        poseFailed(mv, R, T, visible);
        return;
    }
    tickChans(mv, ticks, n, i, ch, ch + nb, 0);
    buildPose(mv, ch, R, T, visible);
    free(ch);
}

/* ---- texture ---- */

static double edge(double ax, double ay, double bx, double by, double px, double py) { return (bx - ax) * (py - ay) - (by - ay) * (px - ax); }

static int inTri(const MvPoly *p, double x, double y) {
    const double x0 = p->uv[0][0], y0 = p->uv[0][1], x1 = p->uv[1][0], y1 = p->uv[1][1], x2 = p->uv[2][0], y2 = p->uv[2][1];
    const double e0 = edge(x0, y0, x1, y1, x, y), e1 = edge(x1, y1, x2, y2, x, y), e2 = edge(x2, y2, x0, y0, x, y);
    return (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0);
}

void modelViewTexture(const ModelView *mv, uint8_t *rgba) {
    static uint8_t cx[MV_TEX * MV_TEX], cy[MV_TEX * MV_TEX], set[MV_TEX * MV_TEX];
    int b, i, x, y;
    memset(rgba, 0, (size_t)MV_TEX * MV_TEX * 4);
    if (!mv->hasTexture) return;
    memset(set, 0, sizeof set);
    for (b = 1; b < mv->nbones; b++) {
        for (i = 0; i < mv->bones[b].np; i++) {
            const MvPoly *p = &mv->bones[b].p[i];
            int x0 = 255, x1 = 0, y0 = 255, y1 = 0, k;
            for (k = 0; k < 3; k++) {
                if (p->uv[k][0] < x0) x0 = p->uv[k][0];
                if (p->uv[k][0] > x1) x1 = p->uv[k][0];
                if (p->uv[k][1] < y0) y0 = p->uv[k][1];
                if (p->uv[k][1] > y1) y1 = p->uv[k][1];
            }
            for (y = y0; y <= y1; y++)
                for (x = x0; x <= x1; x++) {
                    int own = inTri(p, x + 0.5, y + 0.5);
                    for (k = 0; k < 3; k++) own = own || (p->uv[k][0] == x && p->uv[k][1] == y);
                    if (own) {
                        cx[y * MV_TEX + x] = p->clutX;
                        cy[y * MV_TEX + x] = p->clutY;
                        set[y * MV_TEX + x] = 1;
                    }
                }
        }
    }
    for (b = 1; b < mv->nbones; b++) { /* a pixel a polygon's edge touches but whose centre fell outside takes its CLUT (a texel the sampler may reach) */
        for (i = 0; i < mv->bones[b].np; i++) {
            const MvPoly *p = &mv->bones[b].p[i];
            int x0 = 255, x1 = 0, y0 = 255, y1 = 0, k;
            for (k = 0; k < 3; k++) {
                if (p->uv[k][0] < x0) x0 = p->uv[k][0];
                if (p->uv[k][0] > x1) x1 = p->uv[k][0];
                if (p->uv[k][1] < y0) y0 = p->uv[k][1];
                if (p->uv[k][1] > y1) y1 = p->uv[k][1];
            }
            for (y = y0; y <= y1; y++)
                for (x = x0; x <= x1; x++) {
                    if (set[y * MV_TEX + x]) continue;
                    if (inTri(p, x, y) || inTri(p, x + 1, y) || inTri(p, x, y + 1) || inTri(p, x + 1, y + 1)) {
                        cx[y * MV_TEX + x] = p->clutX;
                        cy[y * MV_TEX + x] = p->clutY;
                        set[y * MV_TEX + x] = 1;
                    }
                }
        }
    }
    for (y = 0; y < MV_TEX; y++)
        for (x = 0; x < MV_TEX; x++) {
            const unsigned hw = mv->tex[y * 64 + x / 4];
            const unsigned idx = (hw >> ((x % 4) * 4)) & 15;
            uint8_t *o = rgba + ((size_t)y * MV_TEX + x) * 4;
            unsigned c;
            if (!set[y * MV_TEX + x] || cy[y * MV_TEX + x] >= MV_TEX || cx[y * MV_TEX + x] + 15 >= 64 * 4 * 4) continue;
            c = mv->tex[(size_t)cy[y * MV_TEX + x] * 64 + cx[y * MV_TEX + x] + idx];
            if (c == 0) continue;
            o[0] = (uint8_t)((c & 31) * 255 / 31);
            o[1] = (uint8_t)(((c >> 5) & 31) * 255 / 31);
            o[2] = (uint8_t)(((c >> 10) & 31) * 255 / 31);
            o[3] = 255;
        }
}

/* ---- the model of one fighter with the motions of another ---- */

static int combineBad(char *err, size_t cap, const char *what) {
    if (err != NULL && cap > 0) snprintf(err, cap, "%s", what);
    return -1;
}

/* where entry `i` of the archive in p[0..len) starts (0: absent), and the end of that entry (the next entry's start or the end of the bytes); -1 when it does not fit */
static long entrySpan(const uint8_t *p, size_t len, int i, size_t *end) {
    size_t first = len, at, k;
    uint32_t v;
    if (len < 16 || 4 * (size_t)(i + 1) > len) return -1;
    v = u32(p + 4 * (size_t)i);
    if (v == 0) return 0;
    if (v >= len) return -1;
    at = v;
    *end = len;
    for (k = 0; 4 * k + 4 <= len && 4 * k < first; k++) {
        const uint32_t o = u32(p + 4 * k);
        if (o != 0 && o < first) first = o;
        if (o > at && o < *end) *end = o;
    }
    return (long)at;
}

int modelViewCombine(const uint8_t *model, size_t modelLen, const uint8_t *motions, size_t motionsLen, int fill, uint8_t **out, size_t *outLen,
                     char *err, size_t errCap) {
    size_t dummy = 0, mEnd = 0, pad, at, i;
    long me0, te0;
    uint8_t *buf;
    if (out != NULL) *out = NULL;
    if (out == NULL || outLen == NULL || model == NULL || motions == NULL) return combineBad(err, errCap, "no model or no motions given");
    if (fill < -1 || fill >= MV_SLOTS) return combineBad(err, errCap, "the fill slot is outside 0 to 61");
    me0 = entrySpan(model, modelLen, 1, &dummy);
    if (me0 <= 0) return combineBad(err, errCap, "the model has no model entry");
    te0 = entrySpan(motions, motionsLen, 0, &mEnd);
    if (te0 <= 0 || mEnd < (size_t)te0 + 4 * MV_SLOTS || u32(motions + te0) != 4 * MV_SLOTS) return combineBad(err, errCap, "the motions file has no motion table");
    pad = (modelLen + 3) / 4 * 4;
    buf = (uint8_t *)calloc(1, pad + (mEnd - (size_t)te0));
    if (buf == NULL) return combineBad(err, errCap, "out of memory");
    memcpy(buf, model, modelLen);
    memcpy(buf + pad, motions + te0, mEnd - (size_t)te0);
    buf[0] = (uint8_t)pad;
    buf[1] = (uint8_t)(pad >> 8);
    buf[2] = (uint8_t)(pad >> 16);
    buf[3] = (uint8_t)(pad >> 24);
    at = pad;
    if (fill >= 0) {
        const uint32_t want = u32(buf + at + 4 * (size_t)fill);
        if (want == 0) {
            free(buf);
            return combineBad(err, errCap, "the fill slot has no motion");
        }
        for (i = 0; i < MV_SLOTS; i++) {
            if (u32(buf + at + 4 * i) == 0) {
                buf[at + 4 * i] = (uint8_t)want;
                buf[at + 4 * i + 1] = (uint8_t)(want >> 8);
                buf[at + 4 * i + 2] = (uint8_t)(want >> 16);
                buf[at + 4 * i + 3] = (uint8_t)(want >> 24);
            }
        }
    }
    *out = buf;
    *outLen = pad + (mEnd - (size_t)te0);
    return 0;
}


/* ---- the game's battle camera ---- */

void modelViewFromRow(const MvCamRow *row, MvView *out) {
    out->eye[0] = row->pos[0];
    out->eye[1] = -(double)row->pos[1];
    out->eye[2] = -(double)row->pos[2];
    out->at[0] = row->ref[0];
    out->at[1] = -(double)row->ref[1];
    out->at[2] = -(double)row->ref[2];
    out->proj = row->proj;
}

void modelViewPlace(int partner, int distance, int height, double pos[3], int *yaw) {
    pos[0] = 0;
    pos[1] = -(double)height;
    pos[2] = partner ? -(double)(0x1400 + distance) : (double)(0x1400 + distance);
    *yaw = partner ? 0x800 : 0;
}

/* libgs's GsSetRefView2 (shim/host_gs.c): the rotation takes the view direction to +z (yaw about y, then pitch about x), the translation is that rotation of -eye */
void modelViewMatrix(const MvView *v, double rot[9], double trans[3]) {
    const double dx = v->at[0] - v->eye[0], dy = v->at[1] - v->eye[1], dz = v->at[2] - v->eye[2];
    const double r = sqrt(dx * dx + dy * dy + dz * dz), h = sqrt(dx * dx + dz * dz);
    double sp = 0, cp = 1, sy = 0, cy = 1, my[9], e[3];
    int i;
    if (r > 0) {
        sp = dy / r;
        cp = h / r;
    }
    if (h > 0) {
        sy = dx / h;
        cy = dz / h;
    }
    my[0] = cy; my[1] = 0; my[2] = -sy;
    my[3] = 0;  my[4] = 1; my[5] = 0;
    my[6] = sy; my[7] = 0; my[8] = cy;
    /* MX * MY, MX = [1 0 0; 0 cp -sp; 0 sp cp] */
    for (i = 0; i < 3; i++) {
        rot[i] = my[i];
        rot[3 + i] = cp * my[3 + i] - sp * my[6 + i];
        rot[6 + i] = sp * my[3 + i] + cp * my[6 + i];
    }
    for (i = 0; i < 3; i++) e[i] = -v->eye[i];
    for (i = 0; i < 3; i++) trans[i] = rot[i * 3] * e[0] + rot[i * 3 + 1] * e[1] + rot[i * 3 + 2] * e[2];
}

int modelViewProject(const MvView *v, const double p[3], double *sx, double *sy, double *sz) {
    double rot[9], tr[3], x, y, z;
    const double dx = v->at[0] - v->eye[0], dy = v->at[1] - v->eye[1], dz = v->at[2] - v->eye[2];
    *sx = *sy = *sz = 0;
    if (dx == 0 && dy == 0 && dz == 0) return -1; /* GsSetRefView2 refuses a view with no direction */
    modelViewMatrix(v, rot, tr);
    x = rot[0] * p[0] + rot[1] * p[1] + rot[2] * p[2] + tr[0];
    y = rot[3] * p[0] + rot[4] * p[1] + rot[5] * p[2] + tr[1];
    z = rot[6] * p[0] + rot[7] * p[1] + rot[8] * p[2] + tr[2];
    if (z < 1) return -1;
    *sx = v->proj * x / z;
    *sy = v->proj * y / z;
    *sz = z;
    return 0;
}
