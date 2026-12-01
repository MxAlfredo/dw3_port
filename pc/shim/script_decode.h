#ifndef PC_SCRIPT_DECODE_H
#define PC_SCRIPT_DECODE_H

/*
 * A battle script (one of the 18 of a fighter's effects archive, src/battle/battle_mode/battle_script.c) as a list of commands on the game's clock,
 * with no game, no disc and no drawing: bytes in, rows out. A future server or tool can reuse it as it is. The byte format has one reader, script_mirror.c
 * (scriptWalk: the command lengths); this file reads the fields of each command the way FIGHTSTG_runScript* do and follows the script's clock.
 *
 * The clock is the battle's own: one tick is a 60 Hz frame (what GFX.funcs.getFrameTime() counts, so a wait of N lasts N ticks) and a command starts on the
 * tick the commands before it have left it on. Everything the script itself decides is exact. What the game decides from the outside is approximated, and the
 * command says so (ScriptCmd.approx): how long a motion or a jump the script waits for lasts (the motion lengths come from the caller when it has the
 * model), how long a file takes to load, and which sound a hit picks. An approximated command takes 0 ticks unless the caller knows better.
 *
 * What the technique gives the script (TechData.scriptEffect / scriptStage / scriptSound) resolves the placeholders the game resolves the same way: sprite
 * effect 9999, stage 0x38 and the hit sounds 0x62/0x63.
 */

#include <stddef.h>

#define SCRIPT_MAX_ARGS 16 /* the longest command (a camera with a view of its own) has 17 words, the opcode and 16 more */
#define SCRIPT_UNKNOWN (-2) /* a technique value the caller does not give */

/* ScriptCmd.approx: what the clock guessed for this command */
enum {
    SCRIPT_APPROX_MOTION = 1,  /* waits for a motion whose length is not known (it is counted as 0 ticks) */
    SCRIPT_APPROX_JUMP = 2,    /* waits for a jump whose length the caller does not know (counted as 0 ticks) */
    SCRIPT_APPROX_LOAD = 4,    /* waits for a file to load (how long it takes depends on the disc; counted as 0 ticks) */
    SCRIPT_APPROX_HIT = 8,     /* the sound the game plays depends on the result of the hit */
    SCRIPT_APPROX_UNRESOLVED = 16, /* names the technique's own effect or stage, which the caller did not give */
    SCRIPT_APPROX_TAIL = 32,   /* the closing command: the game also waits for sprite effects, jumps and the target's reaction script that are still running */
    SCRIPT_APPROX_STAGE = 64   /* a stage that resolves to none while the command carries fade times: the game leaves those words and would read them as commands */
};

/* what a command is: the script's opcode (battle_script.c FIGHTSTG_updateBattleScript) */
enum {
    SCRIPT_END = 0, SCRIPT_HITS = 1, SCRIPT_MODEL = 2, SCRIPT_EFFECT = 3, SCRIPT_STAGE = 4, SCRIPT_CAMERA = 5, SCRIPT_EFFECT_MODEL = 6,
    SCRIPT_FADE = 7, SCRIPT_NOP8 = 8, SCRIPT_NOP9 = 9, SCRIPT_SOUND = 10, SCRIPT_WAIT = 11, SCRIPT_END_FF = 255
};

typedef struct ScriptCmd {
    int word;  /* the word the command starts at in the script */
    int words; /* its length in words, the opcode included */
    int op;    /* SCRIPT_* */
    int sub;   /* the second word where the command has a sub-command: the model command (0 motion, 1/2 show/hide, 3 move, 4 turn, 5 jump, 6 add, 7 home, 8 away,
                  9 remove), the mode of a sprite effect / stage / effect model (0 start, 1 load), the camera's mode (0 by number, 1 own view), the fade (0 out, 1
                  in), the hits kind (0 last hit's reaction, 5 next hit's); 0 otherwise */
    int type;  /* a model command: the model it names (0 the script's own side, 1-3 the partner's slots, 4-6 the enemy's), -1 for every other command */
    int model; /* that model as the game numbers it (0..2 the partner's, 0x10..0x12 the enemy's), -1 when none */
    int id;    /* what the command names: the motion (model 0; 1 is the idle, 0 waits), the jump kind, the fighter (model 6), the sprite effect, the stage, the effect
                  model, the camera number, the sound, the wait's ticks; -1 when it names nothing. A placeholder is already the technique's value */
    int own;   /* 1 when `id` came from the technique (9999, 0x38 or a hit sound), 0 when the script says it */
    int pos[3], rot[3]; /* where it puts things (a model move, a sprite effect, an effect model), as the game takes them (y and z of a model move and an effect model
                           are negated, the rest as the script says); `hasPos` says whether there is one */
    int hasPos;
    int nargs;
    int args[SCRIPT_MAX_ARGS]; /* the words after the opcode, as the script says (the signed 16-bit values) */
    int start; /* the tick it runs on */
    int ticks; /* the ticks the script waits at it before the next command (waits, waits for motions); 0 for the rest */
    int approx;
} ScriptCmd;

typedef struct ScriptContext {
    int script;   /* which of the 18 it is (12 loads models, so its loads are approximated); -1 when not known */
    int enemy;    /* 1 when the caster is an enemy: the script's own side is then the models 0x10..0x12 */
    int effect;   /* TechData.scriptEffect (the 9999 of sprite effect commands) or SCRIPT_UNKNOWN */
    int stage;    /* the stage the technique gives (WFIGHTMN_startTech: TechData.scriptStage when the technique has an element or a family, else -1) or SCRIPT_UNKNOWN */
    int sound;    /* TechData.scriptSound (the hit sounds 0x62/0x63) or SCRIPT_UNKNOWN */
    /* the ticks motion `motion` of `model` (0..2, 0x10..0x12) lasts until it is done, or -1 when the caller does not know (the target's, a motion that loops) */
    int (*motionTicks)(void *ud, int model, int motion);
    /* the ticks sprite effect `effect` lasts, or -1 when unknown: the script's end waits for it (it enters ScriptDecoded.total) */
    int (*effectTicks)(void *ud, int effect);
    /* W37c: the ticks a jump of kind 1..6 lasts (the game's jump table: FIGHTSTG_jumps, shim/battle_tables.h), or -1 when the caller does not know: a script's wait for its jump then
       counts 0 ticks and is flagged SCRIPT_APPROX_JUMP. NULL: not known. */
    int (*jumpTicks)(void *ud, int kind);
    void *ud;
} ScriptContext;

typedef struct ScriptDecoded {
    ScriptCmd *cmd; /* malloc'ed */
    int n;          /* including the closing command */
    int endTick;    /* the tick the closing command runs on: the script's own length */
    int total;      /* endTick, or when the sprite effects it started are known and last longer, the tick the last of them ends */
    int approx;     /* every approximation of every command, or'ed */
} ScriptDecoded;

/* Decodes the script at `in` (`avail` bytes). 0 and *out filled (free it with scriptDecodedFree), or -1 with one line in `why` (what scriptLength says: the script
   ends without a closing command, a command the game does not have...). `ctx` may be NULL (nothing resolved, nothing known). */
int scriptDecode(const unsigned char *in, size_t avail, const ScriptContext *ctx, ScriptDecoded *out, char *why, size_t whyCap);
void scriptDecodedFree(ScriptDecoded *d);

#endif
