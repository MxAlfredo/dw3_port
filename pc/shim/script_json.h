#ifndef PC_SCRIPT_JSON_H
#define PC_SCRIPT_JSON_H

/*
 * W37e: a battle script as a readable file a mod can carry, and back. The game's script is 16-bit words (src/battle/battle_mode/battle_script.c); this is the
 * same script as rows with named fields, one command per row, in a JSON file ("digimon-script-v1"). Headless (no game, no disc, no drawing): the Studio
 * edits the rows, the loader (digimon_ext.c) turns the file into bytes once when the mods load, and the proof round-trips every original script.
 *
 *   { "format": "digimon-script-v1",
 *     "commands": [
 *       {"do": "load_effect", "effect": 9999},
 *       {"do": "motion", "model": 0, "motion": 14},
 *       {"do": "wait", "ticks": 12},
 *       {"do": "effect", "effect": 9999, "at": [0, -300, 3000]},
 *       {"do": "end"} ] }
 *
 * The byte format has one reader, script_mirror.c's scriptWalk: it says how long each command is, and this file only names the words of each. A command
 * is written exactly as the game reads it (no unit conversion: the y and z of a position and a rotation are what the script holds, the game negates them), so the
 * decode of any script encodes back to the same bytes.
 */

#include <stddef.h>

#define SCRIPT_ROW_VALS 16 /* the most values one command has (a camera with a view of its own: the fade time and 14 more) */
#define SCRIPT_MAX_ROWS 4096

/* what a field names, so a caller can check or offer it: */
enum {
    SF_NUM = 0,     /* a plain number */
    SF_MODEL,       /* the model a command names by type: 0 the script's own side, 1-3 the partner's slots, 4-6 the enemy's */
    SF_MOTION,      /* a motion: 0 waits for the one playing, 1 goes back to idle, 2 and more the motion slot */
    SF_JUMP,        /* a jump kind: 0 waits for the jump, 1-6 starts one */
    SF_FIGHTER,     /* a fighter (the model an "add" brings in) */
    SF_EFFECT,      /* a sprite effect (9999: the technique's own) */
    SF_EFFECT_MODEL,/* an effect model */
    SF_STAGE,       /* a stage (0x38: the technique's own, -1 none, 0 the battle's) */
    SF_SOUND,       /* a battle sound (0x62 and 0x63: the hit's) */
    SF_VIEW,        /* a camera view by number (0..7) */
    SF_TIME,        /* a time in ticks (0: at once) */
    SF_POS,         /* a coordinate */
    SF_ROT,         /* a rotation (4096 to a turn) */
    SF_HITS         /* what the hits command starts */
};

typedef struct ScriptField {
    const char *name; /* the JSON key; a field of `count` 3 is a list "at": [x, y, z] */
    int kind;         /* SF_* */
    int count;        /* values it takes (1 or 3) */
    int word;         /* the word of the command it starts at (the opcode is word 0) */
    int optional;     /* only when the command's length says so (a jump's distance, a stage's fade times) */
} ScriptField;

typedef struct ScriptCmdDef {
    const char *name; /* the "do" of the row */
    int op;           /* the opcode */
    int sub;          /* the value of the sub-command word, -1 when there is none */
    int subWord;      /* its word */
    int nf;
    ScriptField f[6];
} ScriptCmdDef;

int scriptDefCount(void);
const ScriptCmdDef *scriptDef(int i);
int scriptDefByName(const char *name); /* -1 when there is none */
int scriptFieldValues(const ScriptCmdDef *d); /* the values a row of this command holds, optional ones included */

typedef struct ScriptRow {
    int def;                   /* index of the command */
    int v[SCRIPT_ROW_VALS];    /* its values in field order (a list field takes three), optional fields at the end; unused ones 0 */
} ScriptRow;

typedef struct ScriptRows {
    ScriptRow *r;
    int n;
} ScriptRows;

void scriptRowsFree(ScriptRows *s);
/* a row of command `def` with the values a new one starts with */
ScriptRow scriptRowNew(int def);
/* how many words the row takes in the script (the walker's rule: a jump of kind 4 has a distance, a stage that is not none has its fade times) */
int scriptRowWords(const ScriptRow *r);
/* whether optional field `k` of the row is part of it */
int scriptFieldPresent(const ScriptRow *r, int k);

/* bytes to rows: through scriptWalk, so a script the game's reader refuses is refused here (`why` says what). 0 or -1 */
int scriptRowsFromBytes(const unsigned char *in, size_t avail, ScriptRows *out, char *why, size_t whyCap);
/* rows to bytes (malloc'ed, *len bytes). The last row, and only it, is a closing command. 0 or -1 with `why` ("row 3 (move): ...") */
int scriptRowsToBytes(const ScriptRows *s, unsigned char **out, size_t *len, char *why, size_t whyCap);

/* W37f: the effects and effect models a mod adds have names ("<mod>:<name>"), and a file may say them where it would say the id: {"do": "effect", "effect": "my-mod:spark", ...}.
   The names are the caller's (shim/sprite_fx_mod.h and its effect-model twin keep them): idOf turns a name into the id the game will run it as (-1: no such effect), nameOf an id
   into the name to write ("<mod>:<name>"), or NULL for an id of the game's own. `kind` is SF_EFFECT or SF_EFFECT_MODEL. Without names (the default) a file says numbers only.
   Up to four sources are asked in turn (the sprite effects and the effect models are two); Add keeps one entry per source (the same functions again replace the entry), Set replaces all
   of them with `n` (NULL: none). */
typedef struct ScriptNames {
    int (*idOf)(void *ud, int kind, const char *name);
    const char *(*nameOf)(void *ud, int kind, int id);
    void *ud;
} ScriptNames;
void scriptJsonSetNames(const ScriptNames *n);
void scriptJsonAddNames(const ScriptNames *n);

/* the file's text (malloc'ed) and back; `why` names the row and the field */
int scriptRowsToJson(const ScriptRows *s, char **json, size_t *len);
int scriptRowsFromJson(const unsigned char *json, size_t len, ScriptRows *out, char *why, size_t whyCap);

/* What a modder's row may say: the ranges the interpreter takes, and, when the caller knows them, which ids exist. Every callback is optional (NULL: not checked)
   and returns 1 when the id is fine. */
typedef struct ScriptCheck {
    int (*motionOk)(void *ud, int model, int motion); /* the motion slot of the script's own models (type 0..3 partner/own) */
    int (*effectOk)(void *ud, int id);
    int (*effectModelOk)(void *ud, int id);
    int (*fighterOk)(void *ud, int id);
    int (*stageOk)(void *ud, int id);
    int (*soundOk)(void *ud, int id);
    void *ud;
} ScriptCheck;

/* 0 when the row is one the interpreter runs as written, else -1 with one line in `why` */
int scriptRowCheck(const ScriptRow *r, const ScriptCheck *chk, char *why, size_t whyCap);
/* every row (and the shape: it ends in one closing command, at most SCRIPT_MAX_ROWS rows): the index of the first bad row in *bad (-1 when it is the shape) and -1, or 0 */
int scriptRowsCheck(const ScriptRows *s, const ScriptCheck *chk, int *bad, char *why, size_t whyCap);

#endif
