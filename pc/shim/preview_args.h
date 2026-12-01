#ifndef PC_PREVIEW_ARGS_H
#define PC_PREVIEW_ARGS_H

/*
 * The technique preview (`boot <disc> --preview-technique`): the game's own battle test (WFIGHTTS) plays one battle script of a fighter, skipping its
 * menus. What to play comes from environment variables, so the Studio's "Play in the game" button and a headless proof ask for the same thing:
 *
 *   DW3_PREVIEW_FIGHTER  who casts it: an original Digimon ("dw3:digimon/<n>" or <n>) or a mod's ("<mod>:<key>"); the archive of effects of its model plays it
 *   DW3_PREVIEW_SCRIPT   the script of that archive, 0..17 (an explicit script wins over the technique's)
 *   DW3_PREVIEW_TECH     a technique ("dw3:tech/<n>", <n> or "<mod>:<key>"): its script, effect, sound and stage, as the battle takes them (WFIGHTMN_startTech)
 *   DW3_PREVIEW_SIDE     "partner" (0, the default) or "enemy" (1): the side the caster stands on
 *   DW3_PREVIEW_DNA      a DNA (pair technique) preview: the other form of the pair ("dw3:digimon/<n>" or "<mod>:<key>"); the fighter is the first form and the
 *                        script is the pair animation (12), which brings the pair's models in (pc/shim/dna_ext.h)
 *   DW3_PREVIEW_SPEED    the battle speed the preview plays at: normal, 1.5, 2 or 3 (an optional "x" in front); this run only, the player's setting is not read or
 *                        written. Without it the preview plays at the player's Battle speed setting (the script is a "turn running": the speed gate is open)
 *   DW3_PREVIEW_FRAMING  "up,back": the framing of a mod's DNA record for this run only (the pair's own file says otherwise); the Studio's reference pictures use it
 *                        to show a framing before it is saved
 *   DW3_PREVIEW_TARGET   who takes the hit (the same names as the fighter); the battle test's own fighter of the other side by default
 *
 * This file is the pure part (the parsing and the checks that need no game data); the game's names are looked up through PreviewHost.
 */
#include <stddef.h>

#define PREVIEW_SCRIPT_COUNT 18 /* the slots of a fighter's archive of effects */

typedef struct PreviewTech {
    int script;      /* TechData.script */
    int effect;      /* TechData.scriptEffect */
    int sound;       /* TechData.scriptSound */
    int stage;       /* the stage effect to play (TechData.scriptStage when the technique has an element or a family), or -1 */
} PreviewTech;

typedef struct PreviewHost {
    int (*fighter)(const char *name);                 /* the fighter id of a name, or -1 when there is none */
    int (*tech)(const char *name, PreviewTech *out);  /* 1 and the technique's script data, or 0 when there is no such technique */
} PreviewHost;

typedef struct PreviewArgs {
    int fighter;     /* the caster */
    int dna;         /* the other form of a DNA pair, -1 for none */
    int target;      /* the other side's fighter, -1 for the battle test's own */
    int side;        /* 0 the caster is the partner, 1 the enemy */
    int script;      /* 0..PREVIEW_SCRIPT_COUNT - 1 */
    int effect;      /* BattleScript.effect (0 when no technique says) */
    int sound;       /* BattleScript.sound (0x39, the battle test's, when no technique says) */
    int stage;       /* BattleScript.stage (-1: none) */
    int speed;       /* BATTLE_SPEED_* this run plays at, -1 for the player's setting */
    char fighterName[96], techName[96];
} PreviewArgs;

/* Reads the DW3_PREVIEW_* variables through `get` (getenv, or a test's table). 0 when none is set (no preview asked), 1 with *out filled, -1 with the
   reason in err (a name nothing has, a script out of 0..17, neither a script nor a technique, a fighter missing). */
int previewParse(const char *(*get)(const char *name), const PreviewHost *host, PreviewArgs *out, char *err, size_t cap);

/* The environment a launcher gives the game for this preview (the same names previewParse reads), as name/value pairs in out[0..n-1] (each value in
   its own buffer of vcap bytes): `fighter` and `tech` are the references as the Studio holds them ("dw3:digimon/<n>", "<mod>:<key>", "dw3:tech/<n>"),
   script -1 leaves the technique's. Returns n. */
int previewEnv(const char *fighter, int script, const char *tech, int side, const char *target, char names[][32], char values[][96], int max);

#endif
