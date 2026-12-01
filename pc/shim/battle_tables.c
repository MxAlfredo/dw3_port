/*
 * The effect model and jump tables of the built game (battle_tables.h): FIGHTSTG_effectModels and FIGHTSTG_jumps read in place; their layouts are those of
 * include/battle/battle_mode/model.h (EffectModelEntry, JumpParams), as plain data.
 */
#include "battle_tables.h"

typedef struct GameEffectModel {
    int id;
    int file;
    int motionFile;
} GameEffectModel;

typedef struct GameJump {
    int height;
    int speed;
} GameJump;

_Static_assert(sizeof(GameEffectModel) == 12 && sizeof(GameJump) == 8, "battle_tables.c reads the game's EffectModelEntry and JumpParams as bytes");

extern GameEffectModel FIGHTSTG_effectModels[];
extern GameJump FIGHTSTG_jumps[];

#define GAME_JUMP_KINDS 6 /* FIGHTSTG_startJump: kinds 1..6 */

int battleEffectModel(int id, unsigned *model, unsigned *motions) {
    const GameEffectModel *e;

    for (e = FIGHTSTG_effectModels; e->id != 0; e++) {
        if (e->id != id) continue;
        if (model != 0) *model = (unsigned)e->file;
        if (motions != 0) *motions = (unsigned)e->motionFile;
        return 1;
    }
    return 0;
}

int battleEffectModelIds(int *ids, int max) {
    const GameEffectModel *e;
    int n = 0;

    for (e = FIGHTSTG_effectModels; e->id != 0; e++, n++)
        if (n < max) ids[n] = e->id;
    return n;
}

int battleJump(int kind, int *height, int *speed) {
    if (kind < 1 || kind > GAME_JUMP_KINDS) return 0;
    if (height != 0) *height = FIGHTSTG_jumps[kind - 1].height;
    if (speed != 0) *speed = FIGHTSTG_jumps[kind - 1].speed;
    return 1;
}

int battleJumpTicks(int kind) {
    int speed;

    if (!battleJump(kind, 0, &speed) || speed <= 0) return -1;
    return (0x1000 + speed - 1) / speed;
}
