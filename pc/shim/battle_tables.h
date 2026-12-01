#ifndef PC_BATTLE_TABLES_H
#define PC_BATTLE_TABLES_H

/*
 * Tables of the battle code that a script's playback needs, read in place from the built game by symbol (like sprite_fx_game.c does for the sprite effects), so
 * nothing is written down by hand here: FIGHTSTG_effectModels (src/battle/battle_mode/effect_model.c) and FIGHTSTG_jumps (move.c). Headless: no game state, no
 * drawing; the files they name are read by the caller (shim/model_export.h reads a model from them).
 */

/* The files of effect model `id` ((disc file << 16) | entry): its model and its motions. 1 when the game has the effect model, else 0. */
int battleEffectModel(int id, unsigned *model, unsigned *motions);
/* The ids of the effect models, in the table's order (up to `max`); returns how many there are. */
int battleEffectModelIds(int *ids, int max);

/* The jump of kind 1..6 (move.c FIGHTSTG_startJump): its height (game units) and its speed (the t it advances a frame, 0x1000 ends the jump). 1 when there is such a kind. */
int battleJump(int kind, int *height, int *speed);
/* How many ticks a jump of kind 1..6 lasts (the frames t takes to reach 0x1000), -1 for a kind the game does not have. */
int battleJumpTicks(int kind);

#endif
