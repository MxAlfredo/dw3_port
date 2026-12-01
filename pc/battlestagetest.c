/*
 * battlestagetest: the battle stage table (shim/battle_stage.c, W37g) on a synthetic table, no game data: the rows are read until the first whose model is 0, every field comes
 * from its offset in FightStageInfo (include/battle/battle_mode/stage.h), a black background is drawn as 1, 1, 1, the noBounds bones end at the first 0, and a light's
 * direction becomes the unit row the GTE's light matrix takes. The disc's own table (57 rows) is read by the Studio's proof (--studio-test-battle-stages).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "shim/battle_stage.h"

static int failures;
#define CHECK(c)                                                                                  \
    do {                                                                                          \
        if (!(c)) {                                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                   \
            failures++;                                                                           \
        }                                                                                         \
    } while (0)

static void put32(unsigned char *p, int v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

int main(void) {
    unsigned char t[BSTAGE_ROW * 4];
    BattleStage s[8];
    double rows[BSTAGE_LIGHTS][3];
    uint8_t clear[3];
    int n, i;

    memset(t, 0, sizeof t);
    /* row 0: model file 0x123 entry 7, motions file 0x124 entry 0, music 3, bg (10, 20, 30), noBounds 2, 5, 9 then the 0 */
    put32(t, 0x123 << 16 | 7);
    put32(t + 4, 0x124 << 16);
    put32(t + 8, 3);
    t[0x0C] = 10, t[0x0D] = 20, t[0x0E] = 30;
    t[0x10] = 2, t[0x11] = 5, t[0x12] = 9;
    /* light 0 points along +x (stored length 4096), white; light 1 along -y 100 long, colour (1, 2, 3); light 2 is off */
    put32(t + 0x18, 4096);
    t[0x18 + 12] = t[0x18 + 13] = t[0x18 + 14] = 255;
    put32(t + 0x28 + 4, -100);
    t[0x28 + 12] = 1, t[0x28 + 13] = 2, t[0x28 + 14] = 3;
    put32(t + 0x48, 11), put32(t + 0x4C, 22), put32(t + 0x50, 33);
    /* row 1: no music (-1), black background, eight noBounds bones, no motions */
    put32(t + BSTAGE_ROW, 0x200 << 16 | 1);
    put32(t + BSTAGE_ROW + 8, -1);
    for (i = 0; i < 8; i++) t[BSTAGE_ROW + 0x10 + i] = (unsigned char)(i + 1);
    /* row 2 is the terminator (model 0), row 3 is behind it and must not be read */
    put32(t + 3 * BSTAGE_ROW, 0x300 << 16);

    n = battleStageParse(t, sizeof t, s, 8);
    CHECK(n == 2);
    CHECK(s[0].model == (0x123u << 16 | 7) && s[0].motions == (0x124u << 16) && s[0].music == 3);
    CHECK(s[0].bg[0] == 10 && s[0].bg[1] == 20 && s[0].bg[2] == 30);
    CHECK(s[0].nNoBounds == 3 && s[0].noBounds[0] == 2 && s[0].noBounds[1] == 5 && s[0].noBounds[2] == 9);
    CHECK(s[0].light[0].dir[0] == 4096 && s[0].light[0].colour[1] == 255);
    CHECK(s[0].light[1].dir[1] == -100 && s[0].light[1].colour[2] == 3);
    CHECK(s[0].ambient[0] == 11 && s[0].ambient[1] == 22 && s[0].ambient[2] == 33);
    CHECK(s[1].music == -1 && s[1].motions == 0 && s[1].nNoBounds == 8 && s[1].noBounds[7] == 8);
    battleStageClear(&s[0], clear);
    CHECK(clear[0] == 10 && clear[1] == 20 && clear[2] == 30);
    battleStageClear(&s[1], clear); /* black is drawn as 1, 1, 1 */
    CHECK(clear[0] == 1 && clear[1] == 1 && clear[2] == 1);
    battleStageLightRows(&s[0], rows);
    CHECK(fabs(rows[0][0] + 1.0) < 1e-9 && rows[0][1] == 0 && rows[0][2] == 0); /* the row is minus the direction */
    CHECK(fabs(rows[1][1] - 1.0) < 1e-9);
    CHECK(rows[2][0] == 0 && rows[2][1] == 0 && rows[2][2] == 0); /* an off light */
    /* the count is the table's even when the caller keeps fewer; a table with no terminator ends with the bytes; a short tail is no row */
    CHECK(battleStageParse(t, sizeof t, s, 1) == 2);
    CHECK(battleStageParse(t, 2 * BSTAGE_ROW, NULL, 0) == 2);
    CHECK(battleStageParse(t, BSTAGE_ROW + 10, s, 8) == 1);
    CHECK(battleStageParse(NULL, 0, s, 8) == 0);
    if (failures == 0) printf("battlestagetest: ok\n");
    return failures != 0;
}
