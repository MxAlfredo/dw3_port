#ifndef CORE_STAGE_VOCAB_H
#define CORE_STAGE_VOCAB_H

/*
 * The vocabulary of conditions and actions as DATA, for an editor to build its forms from (Studio T5j, S9). Part of libdw3core: portable C99, libc
 * only. It describes what scListFromJson (stage_codes.c, pairFromJson and its port-action switch) accepts, one row a kind, and nothing else:
 * a kind that is not in stage_codes.c is not here, and the argument ranges are the ones its parser checks (the source function is named in
 * stage_vocab.c next to each row). A row of the Studio is the JSON array [name, arg1, arg2, ...] in the order of `args`.
 *
 * `uses` says where the game takes the kind: a stage item's "conditions" list (SCV_CONDITION, src/engine/game/events.c checkCondition), a talk's
 * or slot's "actions" list (SCV_ACTION, applyAction and the port's pcModApply), or both. The names the port adds as actions only (give-money, warp,
 * ...) are always-true when written as a condition (stage_codes.h), so they are not offered there.
 */

enum { SCV_CONDITION = 1, SCV_ACTION = 2, SCV_SCRIPT = 4 };

typedef enum {
    SCV_NUMBER,    /* a whole number lo..hi */
    SCV_BOOL,      /* 0 or 1 (the pair's value: for a condition "holds" or "does not hold", for an action "set" or "clear") */
    SCV_FLAG,      /* "GG:III" of the game's own flags (two hex numbers: group and flag) */
    SCV_ITEM,      /* "dw3:item/<id>", "<mod>:<key>" or a number 0..511 */
    SCV_CARD,      /* "dw3:card/<id>", "<mod>:<key>" or a number 0..511 */
    SCV_SPECIAL,   /* a row of SPECIAL_CONDITIONS: a number, "0xNN" or a mod's "<mod>:<name>" */
    SCV_MODNAME,   /* a mod variable "<mod>:<name>" (shim/stage_mods.c keeps it by name in the save) */
    SCV_COMPARE,   /* "==", "!=", ">=", ">", "<=", "<" */
    SCV_STAGE,     /* a stage number (1..65535) or a mod's "<mod>:<name>" */
    SCV_ENCOUNTER, /* a row of field_encounters (1..4095) or a mod's "<mod>:<name>" */
    SCV_SOUND,     /* one of the shared sounds (scSoundName) */
    SCV_EVENT,     /* an event id (1..65535) or a mod's "<mod>:<name>" */
    SCV_DUEL,      /* "opponent:variant": two hex numbers, the variant 0 or 1 */
    SCV_HEXCODE,   /* "0xHHHH" of a raw code */
    SCV_TEXT,      /* a talk command's text: "<mod>:<name>" of the mod's stage texts, or the number of a line of the stage's own text file */
    SCV_CHOICE     /* a whole number lo..hi where the editor names each value (a script preset's style, signal or balloon number) */
} ScvArgKind;

#define SCV_ARGS_MAX 5

typedef struct ScvArg {
    const char *label;  /* what the form says: "flag", "amount" */
    ScvArgKind kind;
    long lo, hi;        /* SCV_NUMBER and SCV_BOOL: the range the parser accepts */
    int optional;       /* the parser takes the pair without it (item class, mod-var "holds") */
    long def;           /* SCV_NUMBER: the value a new row starts with, when it is not the lowest one (0: the lowest, `lo`); it must be one the game runs */
    int advanced;       /* the editor keeps it behind a "numbers" toggle: a number the game ignores or a raw id (script presets only) */
} ScvArg;

typedef struct ScvKind {
    const char *name;     /* "mod-flag": element 0 of the JSON row */
    int uses;             /* SCV_CONDITION | SCV_ACTION */
    const char *asCondition; /* one line for the form when used as a condition, NULL when it cannot be */
    const char *asAction;    /* the same as an action */
    int nargs;
    ScvArg args[SCV_ARGS_MAX];
} ScvKind;

int scvKindCount(void);
const ScvKind *scvKindAt(int i);
const ScvKind *scvKindFind(const char *name); /* NULL when unknown (the editor then shows the row as raw) */

/* The kinds usable in a list of conditions (SCV_CONDITION), of actions (SCV_ACTION) or of an event's script (SCV_SCRIPT), in table order: the i-th,
   or NULL past the end. A script kind's one line is its `asAction`. */
const ScvKind *scvKindFor(int use, int i);
/* The kind of that name for a list: `use` is SCV_CONDITION, SCV_ACTION, both or'ed (the condition and action table: scvKindFind), or SCV_SCRIPT (the
   commands of scScriptFromJson: place, pose, command, walk, talk, wait...). NULL when unknown. A name can be in both tables ("place"). */
const ScvKind *scvKindFindFor(int use, const char *name);

/*
 * Named script rows ("presets"). A preset is only a NAME for a raw ["command", id, command, argument] row: the stage.json keeps the raw row, which is
 * what the game reads (scScriptFromJson accepts no preset name), and an editor shows the name when the raw row matches. The three presets are the
 * script commands the game has for the balloon over a head (src/field/field_mode/balloon.c, FIELDSTG_balloonCommand) and the player's icon, the
 * "satellite" (commands.c FIELDSTG_handleFieldCommand, FIELD_COMMAND_ICON1..3):
 *
 *   ["balloon", character, style, balloon]   <->  ["command", balloon, 805 | 807 | 1024 + style, character]   balloon 803..806 (four at once);
 *                                                 style 0 = 805, style 1 = 807 (the only two the game's own handler knows), style 2..10 = 1024 + style: a
 *                                                 command number the original handler ignores, which the port's balloon (pc/field/balloon.c) reads as the
 *                                                 row of FIELDSTG_triggerAnims of that number
 *   ["balloon-close", character, balloon]    <->  ["command", balloon, 806, character]
 *   ["item-signal", signal, argument]        <->  ["command", 813, 824|825|842, argument]               signal 1..3 (0x338, 0x339, 0x34A)
 *   ["field-command", which, argument]       <->  ["command", 813, scvFieldCommandCode(which), argument]  the other commands of task 813 (below); the
 *                                                 game ignores the argument (the scripts write 2, a few write 1 or a stage number): kept as it is
 *   ["lift", direction, argument]            <->  ["command", 826, 840 | 841, argument]                 direction 0 up, 1 down (lift.c LIFT_UP, LIFT_DOWN)
 *   ["stage-command", id, command, argument] <->  ["command", id, command, argument]                    ids 800..855 that one original stage owns
 *                                                 (scvStageCommandOwner): the same three numbers, with the stage that runs them named
 *
 * The ranges are the ones that match: a raw row with other values stays a raw command.
 */
/* The balloon animations a script can ask for: the rows of FIELDSTG_triggerAnims (src/field/field_mode/data/fieldstg.c), 0..10. */
#define SCV_BALLOON_STYLES 11
#define SCV_BALLOON_STYLE_BASE 1024
#define SCV_PRESET_BALLOON "balloon"
#define SCV_PRESET_BALLOON_CLOSE "balloon-close"
#define SCV_PRESET_ITEM_SIGNAL "item-signal"
#define SCV_FIELD_COMMANDS 46
#define SCV_PRESET_FIELD_COMMAND "field-command"
#define SCV_PRESET_LIFT "lift"
#define SCV_PRESET_STAGE_COMMAND "stage-command"

/* The field commands of task 813 (include/field/field_map.h FIELD_COMMAND_*, src/field/field_mode/commands.c) except the three icon ones, which
   "item-signal" names: halt the partners, hide or show a group of map objects, shake the camera, search the event spot and the sounds by their
   SOUNDTST name (a continuous sound is followed by its stop command). `i` runs 0 .. scvFieldCommandCount() - 1. */
int scvFieldCommandCount(void);
const char *scvFieldCommandName(int i); /* the words the editor shows, in English ("Halt the partners", "Sound GAYALOOP (continuous)") */
long scvFieldCommandCode(int i);        /* the command number the script row holds (0x337 = 823 ...) */
int scvFieldCommandFind(long code);     /* the index of a command number, -1 when it is none of them */
/* The original stage that owns a script command id of 800..855 (the id's task exists in that stage only), 0 when none is known. 803..806 (balloons),
   803..806 (balloons) and 813 (the field commands) are shared by many stages: 0. */
int scvStageCommandOwner(long id);

/* The raw command row (id, command, argument) of a preset row of `n` whole-number arguments; 0 when `name` is no preset, `n` is wrong or a value is out of range. */
int scvPresetToRaw(const char *name, const long *args, int n, long raw[3]);
/* The preset of a raw command row: its name (one of the SCV_PRESET_* strings) with the arguments in the order above (`args` takes 3); NULL when none matches. */
const char *scvPresetFromRaw(long id, long command, long argument, long args[3]);

#endif
