/* The battle stage table; see battle_stage.h. */
#include "battle_stage.h"

#include <math.h>
#include <string.h>

static int32_t s32At(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }

int battleStageParse(const uint8_t *file, size_t len, BattleStage *out, int max) {
    int n = 0;
    size_t at;

    if (file == NULL) return 0;
    for (at = 0; at + BSTAGE_ROW <= len; at += BSTAGE_ROW, n++) {
        const uint8_t *r = file + at;
        BattleStage *s;
        int i, k;

        if (s32At(r) == 0) break;
        if (out == NULL || n >= max) continue;
        s = &out[n];
        memset(s, 0, sizeof *s);
        s->model = (unsigned)s32At(r);
        s->motions = (unsigned)s32At(r + 4);
        s->music = s32At(r + 8);
        for (k = 0; k < 3; k++) s->bg[k] = r[0x0C + k];
        for (i = 0; i < BSTAGE_NO_BOUNDS && r[0x10 + i] != 0; i++) s->noBounds[i] = r[0x10 + i];
        s->nNoBounds = i;
        for (i = 0; i < BSTAGE_LIGHTS; i++) {
            const uint8_t *g = r + 0x18 + 16 * i; /* GsF_LIGHT: vx, vy, vz (s32), r, g, b */
            for (k = 0; k < 3; k++) {
                s->light[i].dir[k] = s32At(g + 4 * k);
                s->light[i].colour[k] = g[12 + k];
            }
        }
        for (k = 0; k < 3; k++) s->ambient[k] = s32At(r + 0x48 + 4 * k);
    }
    return n;
}

void battleStageClear(const BattleStage *s, uint8_t rgb[3]) {
    if (s->bg[0] != 0 || s->bg[1] != 0 || s->bg[2] != 0) memcpy(rgb, s->bg, 3);
    else rgb[0] = rgb[1] = rgb[2] = 1;
}

void battleStageLightRows(const BattleStage *s, double rows[BSTAGE_LIGHTS][3]) {
    int i, k;

    for (i = 0; i < BSTAGE_LIGHTS; i++) {
        const double x = s->light[i].dir[0], y = s->light[i].dir[1], z = s->light[i].dir[2], len = sqrt(x * x + y * y + z * z);
        for (k = 0; k < 3; k++) rows[i][k] = len > 0 ? -(k == 0 ? x : k == 1 ? y : z) / len : 0.0;
    }
}
