#ifndef PC_BATTLE_PREVIEW_H
#define PC_BATTLE_PREVIEW_H

/*
 * The technique preview's game side (parameters: shim/preview_args.h). The battle test WFIGHTTS (src/debug/battle_test/) lists its fighters, motions and
 * effects in menus and plays a picked effect as a battle script (pickEffect); the preview does the same with what the environment said, so the script,
 * the model's motions, the 2D effects, the camera and the sound are the game's own code. The tick runs after each update of the battle test (the task
 * registry's runner, shim/task_registry.c): it puts the fighters in, checks the script, plays it, and plays it again when it ends.
 */
#include "preview_args.h"

typedef struct BattleTest BattleTest;
typedef struct BattleTestChildren BattleTestChildren;

/* Arms the preview with what previewParse read; the tick does nothing until then */
void battlePreviewArm(const PreviewArgs *args);
int battlePreviewArmed(void);

/* 1 while the preview's script plays (the preview has no battle menu task, so this is its "turn running": the battle speed gate, gfx_engine.c) */
int battlePreviewPlaying(void);
/* The preview's own BATTLE_SPEED_* (DW3_PREVIEW_SPEED), or -1 for the player's setting */
int battlePreviewSpeed(void);

/* One frame of the preview, after the battle test's own update */
void battlePreviewTick(BattleTest *task, BattleTestChildren *children);

/* Ends the run when the escape key is down (SDL's keyboard state; the window's close button already does) */
void previewQuitOnEscape(void);

#endif
