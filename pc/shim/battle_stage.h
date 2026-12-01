#ifndef PC_BATTLE_STAGE_H
#define PC_BATTLE_STAGE_H

/*
 * The game's battle stages (World Editor W37g): FILE_FIGHT_STAGES (disc file 0x1CB on the EU disc), a table of FightStageInfo rows (include/battle/battle_mode/stage.h) that
 * ends with a row whose model is 0 (57 rows in the original). A stage is an ordinary battle model: FIGHTSTG_updateStage builds it with the same plain model task as an
 * effect model, its textures at VRAM (0x280, 0), up to three 64 halfword pages side by side. This reads the table and turns a row into what a viewer needs: where the
 * model and its motions are, the colour the screen clears to, the bones whose bounds check is off, and the three flat lights and the ambient colour as numbers to shade with.
 * Portable C99, libc only, no state; the bytes come from the caller (the disc's file), nothing of the game is kept here.
 */

#include <stddef.h>
#include <stdint.h>

#define BSTAGE_ROW 0x58      /* sizeof(FightStageInfo) */
#define BSTAGE_NO_BOUNDS 8   /* FightStageInfo.noBoundsBones */
#define BSTAGE_LIGHTS 3

/* GsSetFlatLight's light as the game's table holds it. `dir` is the direction as stored (not unit length); a light whose direction is all zero is off. */
typedef struct BattleStageLight {
    int dir[3];
    int colour[3]; /* 0..255 */
} BattleStageLight;

typedef struct BattleStage {
    unsigned model;     /* file << 16 | entry: the stage's model (entry `model & 0xFFFF` of disc file `model >> 16`) */
    unsigned motions;   /* the same for its motion table; 0 when the stage has none */
    int music;          /* an index of FIGHTSTG_stageMusic, or -1 */
    uint8_t bg[3];      /* the colour the screen clears to; FIGHTSTG_fadeStage draws a black one as 1, 1, 1 (see below) */
    uint8_t noBounds[BSTAGE_NO_BOUNDS]; /* the bones given setBoneNoBoundsCheck, up to a 0 */
    int nNoBounds;
    BattleStageLight light[BSTAGE_LIGHTS];
    int ambient[3];     /* SetBackColor's colour, as the table holds it */
} BattleStage;

/* The rows of the table in `file[0..len)`: up to `max` are written to `out` and the number of rows the table has is returned (it ends at the first row whose model is 0, or at
   the end of the bytes). */
int battleStageParse(const uint8_t *file, size_t len, BattleStage *out, int max);

/* The colour the game clears the screen to for stage `s` once its fade-in is over: a black background is drawn as 1, 1, 1. */
void battleStageClear(const BattleStage *s, uint8_t rgb[3]);

/* The light that shades a normal (x, y, z in the stage's coordinates, unit length): the three lights' directions turned into the rows the GTE's light matrix takes (minus the
   direction, unit length) and their colours, for a viewer that shades by hand. rows[i] is (0, 0, 0) for a light that is off. */
void battleStageLightRows(const BattleStage *s, double rows[BSTAGE_LIGHTS][3]);

#endif
