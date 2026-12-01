#ifndef PC_TECH_PLAY_H
#define PC_TECH_PLAY_H

/*
 * A decoded battle script played on one clock (World Editor W37c): for every 60 Hz tick of the technique, what the screen has: where the caster stands and which motion
 * it plays, which sprite effects and effect models are alive (and where), where the camera looks from, and the ticks the hits land on. Headless, with no game, no
 * GL and no files: the script (script_decode.h), the effects' lengths and the camera rows come in through TechPlayCtx, and the Studio draws what a frame says. A future
 * server or tool can reuse it as it is.
 *
 * It follows src/battle/battle_mode/battle_script.c and move.c: the own model's commands (a motion by slot, show and hide, move over a time, turn, jump kinds 1..6 with
 * the game's table, home / away), the sprite effects (at most 8 alive, a start with all 8 busy is lost, as the game's children->spriteEffects[]), the effect models (at
 * most 3, children->effects[], each plays its motion 0 until it ends), and the camera (a fighter's shot or a view of its own, cut or faded over a time; battle_camera.c
 * lerps position, target and projection by t). The script is played as the game would, a tick at a time; what the game decides outside the script is not played and is
 * said in `notShown` and in the frames' approx flags (the screen fades, the sounds, the target's reaction script, the models of the other side). The models of
 * the other side are tracked (where they stand, shown or not) so the caller can draw a stand-in.
 */

#include "model_view.h"
#include "script_decode.h"

#define TECH_PLAY_MODELS 6      /* the partner's 0..2 and the enemy's 0x10..0x12 */
#define TECH_PLAY_SPRITES 8     /* BattleScriptChildren.spriteEffects */
#define TECH_PLAY_EFFECT_MODELS 3 /* BattleScriptChildren.effects */
#define TECH_PLAY_HITS 16

/* TechTimeline.notShown */
enum {
    /* 1 was the stage changes: W37g plays them (TechFrame.stage) */
    TECH_PLAY_NO_FADE = 2,    /* screen fades */
    TECH_PLAY_NO_SOUND = 4,   /* sounds */
    TECH_PLAY_NO_REACTION = 8,/* the target's reaction script after a hit */
    TECH_PLAY_NO_OTHERS = 16, /* commands on a model the Studio has no model for (the other side's, the partner's other slots): tracked as stand-ins */
    TECH_PLAY_NO_UNKNOWN_EFFECT = 32 /* a sprite effect or an effect model whose length is not known: not drawn */
};

typedef struct TechModel {
    int exists;    /* the model is in the battle */
    int visible;   /* its layer is on (the script's show / hide) */
    double pos[3]; /* where it stands (the stage's coordinates, y down) */
    int rot[3];    /* its turn about x, y, z (4096 a turn); a partner is turned 0x800 about y at home */
    int motion;    /* the motion slot it plays, -1 the idle one */
    int motionStart; /* the tick that motion started */
} TechModel;

typedef struct TechSprite {
    int cmd;       /* the script command that started it (an index of ScriptDecoded.cmd) */
    int effect;    /* the sprite effect id */
    int pos[3];    /* the script's position; z 0x7FFF or -1: the screen position (x, y) in pixels from the centre (sprite_anim.c) */
    int start, end; /* the tick it started and the tick it is over on */
    int screen;    /* 1 when pos is a screen position */
} TechSprite;

typedef struct TechEffectModel {
    int cmd, id;
    double pos[3];
    int rot[3];
    int start, end;
} TechEffectModel;

typedef struct TechCamera {
    MvView view;   /* the view the battle camera has this tick (the fade already in) */
    int cmd;       /* the camera command that set or started the fade, -1 before the first one */
    int shot;      /* the fighter's shot it names (0..7), -1 for a view of its own or before the first command */
    int fading;    /* 1 while it moves toward its view */
    int approx;    /* a view of its own with a turn or a translation (GsRVIEW2's coordinate): not applied */
} TechCamera;

typedef struct TechFrame {
    int stage;     /* W37g: the battle stage the script's stage command made current (battle_stage.h): its id, or -1 for the battle's own (before any command and after "back to the battle's stage") */
    TechModel model[TECH_PLAY_MODELS];
    int nSprites;
    TechSprite sprites[TECH_PLAY_SPRITES];
    int nEffectModels;
    TechEffectModel effectModels[TECH_PLAY_EFFECT_MODELS];
    TechCamera camera;
} TechFrame;

typedef struct TechPlayCtx {
    int enemy;                     /* the caster stands on the enemy side (its models are 0x10..0x12) */
    double home[TECH_PLAY_MODELS][3]; /* where each model stands (modelViewPlace for the fighter of that side) */
    int homeYaw[TECH_PLAY_MODELS];    /* and its turn about y (0x800 a partner, 0 an enemy) */
    int exists[TECH_PLAY_MODELS];     /* the models the battle has before the script (the main one of each side) */
    int enemyCameras;              /* the enemy's FighterInfoEnemy.cameraCount: shot 0 is the partner's camera of that number - 1 (battle_camera.c); 0: 3 */
    MvView startView;              /* the battle camera's view when the script starts (before its first camera command) */
    /* the view of camera row `row` of the fighter on the partner side (0) or the enemy side (1); 0 and *out, or -1 when it has none */
    int (*cameraRow)(void *ud, int side, int row, MvView *out);
    /* the ticks effect model `id` lasts (its motion 0), or -1 when not known */
    int (*effectModelTicks)(void *ud, int id);
    /* the jump of kind 1..6 (move.c FIGHTSTG_jumps): 0 and its height and its speed (the t it advances a tick; 0x1000 ends it), or -1 for a kind the game has not */
    int (*jump)(void *ud, int kind, int *height, int *speed);
    int (*effectTicks)(void *ud, int effect); /* the ticks sprite effect `effect` lasts, -1 when not known (the same callback the decoder takes) */
    void *ud;
} TechPlayCtx;

typedef struct TechTimeline {
    TechFrame *frames;  /* frames[0..n-1]: the ticks from 0 to the technique's last */
    int n;
    int notShown;       /* TECH_PLAY_NO_* */
    int peakSprites, peakEffectModels;       /* the most alive at one tick */
    int lostSprites, lostEffectModels;       /* starts the game drops because its slots are all busy */
    int hits, hitTick[TECH_PLAY_HITS], hitKind[TECH_PLAY_HITS]; /* the script's hit commands (ScriptCmd.sub: 0 last hit's reaction, 5 next hit's) */
    int cameraCmds, shotsMissing;            /* camera commands, and fighter shots whose row the caller could not give (the view stays) */
} TechTimeline;

/* Plays `d` tick by tick. 0 and *out (free it with techTimelineFree), or -1 with one line in `why`. `ctx.enemy` must be what the decoder's context had. */
int techTimelineBuild(const ScriptDecoded *d, const TechPlayCtx *ctx, TechTimeline *out, char *why, size_t whyCap);
void techTimelineFree(TechTimeline *p);
/* The frame at `tick` (clamped to the first and the last). NULL when there is none. */
const TechFrame *techTimelineFrame(const TechTimeline *p, int tick);
/* The model slot (0..5) a game model number (0..2, 0x10..0x12) is. */
int techPlaySlot(int model);

#endif
