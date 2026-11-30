/*
 * The vocabulary table; see stage_vocab.h. Every row cites the code in stage_codes.c it is read from, so the table cannot drift from the parser
 * unnoticed (core tests parse every row's default back through scListFromJson).
 */
#include "stage_vocab.h"

#include <string.h>

#include "stage_codes.h"


static const ScvKind KINDS[] = {
    /* pairFromJson "flag": hexPair, isFlagGroup, VALUE 0..0xFFFF (events.c setBit/testBit use it as 0 or 1) */
    {"flag", SCV_CONDITION | SCV_ACTION, "the game's flag is set (1) or clear (0)", "set (1) or clear (0) the game's flag", 2, {{"flag", SCV_FLAG, 0, 0, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "mod-flag": scModNameValid, value 0..1 (SC_MOD_FLAG) */
    {"mod-flag", SCV_CONDITION | SCV_ACTION, "the mod flag is set (1) or clear (0)", "set (1) or clear (0) the mod flag", 2, {{"flag", SCV_MODNAME, 0, 0, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "mod-var": name, cmp (scCmpByName), number -0x7FFFFFFF..0x7FFFFFFF, optional 0/1 "holds" (SC_MOD_VAR) */
    {"mod-var", SCV_CONDITION, "the mod counter compares to the number", NULL, 4, {{"counter", SCV_MODNAME, 0, 0, 0}, {"is", SCV_COMPARE, 0, 0, 0}, {"number", SCV_NUMBER, -0x7FFFFFFFL, 0x7FFFFFFFL, 0}, {"holds", SCV_BOOL, 0, 1, 1}}},
    /* "set-var": name, value 0..0xFFFF (SC_MOD_SET) */
    {"set-var", SCV_ACTION, NULL, "make the mod counter this number", 2, {{"counter", SCV_MODNAME, 0, 0, 0}, {"number", SCV_NUMBER, 0, 0xFFFF, 0}}},
    /* "ask": name (SC_MOD_ASK); the answer is 1 (yes) or 2 (no) */
    {"ask", SCV_ACTION, NULL, "after the line, ask Yes/No; the counter becomes 1 (yes) or 2 (no)", 1, {{"answer counter", SCV_MODNAME, 0, 0, 0}}},
    /* "item": refId "item" (number 0..0x1FF, "dw3:item/<id>" or registry name), VALUE, optional class 0..7 */
    {"item", SCV_CONDITION | SCV_ACTION, "the player has (1) or lacks (0) the item", "give (1) or take away (0) the item", 2, {{"item", SCV_ITEM, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "card": refId "card" */
    {"card", SCV_CONDITION | SCV_ACTION, "the player has (1) or lacks (0) the card", "give (1) or take away (0) the card", 2, {{"card", SCV_CARD, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "special": number 0..0x1FF, "0xNN" or a mod's "<mod>:<name>" (env->resolve "special"); events.c applyAction runs checkSpecialCondition(id, 1) */
    {"special", SCV_CONDITION | SCV_ACTION, "the special condition holds (1) or does not (0)", "run the special action (the game's own row of SPECIAL_CONDITIONS)", 2, {{"special", SCV_SPECIAL, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "progress": whole 0..0x1FF, VALUE */
    {"progress", SCV_CONDITION, "the story progress is (1) or is not (0) this number", NULL, 2, {{"progress", SCV_NUMBER, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "party-stat": whole 0..0x1FF, VALUE */
    {"party-stat", SCV_CONDITION, "the party's total reaches (1) or does not reach (0) the threshold row", NULL, 2, {{"threshold row", SCV_NUMBER, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "place": whole 1..30; "place-arg": whole 1..0x1FF-29 (checkWarpArg) */
    {"place", SCV_CONDITION, "the player arrived from this place (warp)", NULL, 2, {{"place", SCV_NUMBER, 1, 30, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    {"place-arg", SCV_CONDITION, "the warp's argument is this number", NULL, 2, {{"argument", SCV_NUMBER, 1, 0x1FF - 29, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "event-battle", "start-event", "training": whole 0..0x1FF, VALUE (applyAction groups 0x74, 0x90, 0x94) */
    {"event-battle", SCV_ACTION, NULL, "start the game's event battle", 2, {{"battle", SCV_NUMBER, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    {"start-event", SCV_ACTION, NULL, "start the listed event of the stage", 2, {{"event", SCV_NUMBER, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    {"training", SCV_ACTION, NULL, "go to the training screen", 2, {{"training", SCV_NUMBER, 0, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "card-battle": hexPair "opponent:variant", variant 0 or 1 */
    {"card-battle", SCV_ACTION, NULL, "start a card game", 2, {{"opponent:variant", SCV_DUEL, 0, 0, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "shop" 0..29, "card-shop" 49..67 and 70..74, "inn" the rest of 30..0x1FF: the parser checks the range per kind */
    {"shop", SCV_ACTION, NULL, "open the item shop", 2, {{"shop", SCV_NUMBER, 0, 29, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    {"card-shop", SCV_ACTION, NULL, "open the card shop", 2, {{"shop", SCV_NUMBER, 49, 74, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    {"inn", SCV_ACTION, NULL, "open the inn", 2, {{"inn", SCV_NUMBER, 30, 0x1FF, 0}, {"value", SCV_BOOL, 0, 1, 0}}},
    /* "lab", "naming": no reference, VALUE only */
    {"lab", SCV_ACTION, NULL, "open the Digi-Lab", 1, {{"value", SCV_BOOL, 0, 1, 0}}},
    {"naming", SCV_ACTION, NULL, "open the naming screen", 1, {{"value", SCV_BOOL, 0, 1, 0}}},
    /* the port's actions, SC_ACT_* (stage_codes.h): arguments and ranges are the switch of pairFromJson */
    {"give-money", SCV_ACTION, NULL, "the player gets money", 1, {{"amount", SCV_NUMBER, 0, SC_MONEY_MAX, 0}}},
    {"take-money", SCV_ACTION, NULL, "the player pays money", 1, {{"amount", SCV_NUMBER, 0, SC_MONEY_MAX, 0}}},
    {"set-progress", SCV_ACTION, NULL, "set the story progress", 1, {{"progress", SCV_NUMBER, 0, SC_PROGRESS_MAX, 0}}},
    {"warp", SCV_ACTION, NULL, "leave for another stage", 4, {{"stage", SCV_STAGE, 1, 0xFFFF, 0}, {"x", SCV_NUMBER, 0, 8191, 0}, {"y", SCV_NUMBER, 0, 8191, 0}, {"direction", SCV_NUMBER, 0, 7, 0}}},
    {"sound", SCV_ACTION, NULL, "play a shared sound", 1, {{"sound", SCV_SOUND, 0, 0, 0}}},
    {"start-battle", SCV_ACTION, NULL, "start a field battle", 3, {{"encounter", SCV_ENCOUNTER, 1, 4095, 0}, {"fight stage", SCV_NUMBER, 0, 0x7FFFFFFFL, 0, 1}, {"music", SCV_NUMBER, 0, 0x7FFFFFFFL, 0, CORE_BATTLE_MUSIC}}},
    {"run-event", SCV_ACTION, NULL, "run an event of the stage", 1, {{"event", SCV_EVENT, 1, 0xFFFF, 0}}},
    {"refresh-actors", SCV_ACTION, NULL, "make the stage's actors again in place (no stage load): the ones whose conditions now hold appear, the others go", 0, {{0}}},
    /* "raw": the code the vocabulary has no name for, shown read-only */
    {"raw", SCV_CONDITION | SCV_ACTION, "a code this table has no name for (kept as it is)", "a code this table has no name for (kept as it is)", 2, {{"code", SCV_HEXCODE, 0, 0, 0}, {"value", SCV_NUMBER, 0, 0xFFFF, 0}}},
};

#define KIND_COUNT ((int)(sizeof KINDS / sizeof KINDS[0]))

/* The commands of an event script (scScriptFromJson / CMDS in stage_codes.c, FIELDSTG_runEvent): each argument is a whole number -32768..65535 there.
   The ranges below are the ones that make sense for the game; "pose" takes a character id below 0x320 and "command" one from 0x320 (that parser check). */
static const ScvKind SCRIPT_KINDS[] = {
    {"place", SCV_SCRIPT, NULL, "put a character at a point of the map", 3, {{"character", SCV_NUMBER, 0, 0x31F, 0}, {"x", SCV_NUMBER, 0, 32767, 0}, {"y", SCV_NUMBER, 0, 32767, 0}}},
    {"pose", SCV_SCRIPT, NULL, "set a character's animation set and facing", 3, {{"character", SCV_NUMBER, 0, 0x31F, 0}, {"set", SCV_NUMBER, 0, 255, 0}, {"dir", SCV_NUMBER, 0, 7, 0}}},
    {"command", SCV_SCRIPT, NULL, "run one of the game's script commands (ids 800 and up)", 3, {{"command id", SCV_NUMBER, 0x320, 32767, 0}, {"command", SCV_NUMBER, -32768, 65535, 0}, {"argument", SCV_NUMBER, -32768, 65535, 0}}},
    /* presets: names for the raw command rows above, see scvPresetToRaw; the stage.json never holds these names */
    {SCV_PRESET_BALLOON, SCV_SCRIPT, NULL, "a balloon over a character: style 0 is the red exclamation mark, 1 the scribble, 2-10 the other pictures of the balloon sheet and from 11 the emotes of a mod by name", 3, {{"character", SCV_NUMBER, 0, 0x31F, 0}, {"style", SCV_CHOICE, 0, SCV_BALLOON_STYLES - 1, 0}, {"balloon", SCV_CHOICE, 803, 806, 0}}},
    {SCV_PRESET_BALLOON_CLOSE, SCV_SCRIPT, NULL, "close a balloon: it pops shut", 2, {{"character", SCV_NUMBER, 0, 0x31F, 0}, {"balloon", SCV_CHOICE, 803, 806, 0}}},
    {SCV_PRESET_ITEM_SIGNAL, SCV_SCRIPT, NULL, "the flash of the icon that follows the player", 2, {{"signal", SCV_CHOICE, 1, 3, 0}, {"argument", SCV_NUMBER, 0, 65535, 0}}},
    {SCV_PRESET_FIELD_COMMAND, SCV_SCRIPT, NULL, "a command of the field: stop the partners, show or hide a group of objects, shake the camera, search the event spot or play a sound of the game's sound test", 2, {{"field command", SCV_CHOICE, 0, SCV_FIELD_COMMANDS - 1, 0}, {"argument", SCV_NUMBER, 0, 65535, 0, 2, 1}}},
    {SCV_PRESET_LIFT, SCV_SCRIPT, NULL, "move the lift of the stage up or down", 2, {{"direction", SCV_CHOICE, 0, 1, 0}, {"argument", SCV_NUMBER, 0, 65535, 0, 2, 1}}},
    {SCV_PRESET_STAGE_COMMAND, SCV_SCRIPT, NULL, "a command that one original stage owns: only that stage understands it", 3, {{"command id", SCV_NUMBER, 800, 855, 0, 0, 1}, {"command", SCV_NUMBER, -32768, 65535, 0, 0, 1}, {"argument", SCV_NUMBER, -32768, 65535, 0, 0, 1}}},
    {"walk", SCV_SCRIPT, NULL, "a character walks to a point, then faces a direction", 4, {{"character", SCV_NUMBER, 0, 0x31F, 0}, {"x", SCV_NUMBER, 0, 32767, 0}, {"y", SCV_NUMBER, 0, 32767, 0}, {"dir", SCV_NUMBER, 0, 7, 0}}},
    {"talk", SCV_SCRIPT, NULL, "a text box says a line", 4, {{"box", SCV_NUMBER, 0, 255, 0}, {"text", SCV_TEXT, 0, 65534, 0}, {"character", SCV_NUMBER, 0, 0x31F, 0}, {"kind", SCV_NUMBER, 0, 255, 0}}},
    {"wait", SCV_SCRIPT, NULL, "wait some frames (60 a second)", 1, {{"frames", SCV_NUMBER, 0, 32767, 0}}},
    {"wait-box", SCV_SCRIPT, NULL, "wait until the text box closes", 0, {{0}}},
    {"wait-walk", SCV_SCRIPT, NULL, "wait until the character gets to its goal", 1, {{"character", SCV_NUMBER, 0, 0x31F, 0}}},
    {"wait-anim", SCV_SCRIPT, NULL, "wait until the character's animation ends", 1, {{"character", SCV_NUMBER, 0, 0x31F, 0}}},
    {"leave", SCV_SCRIPT, NULL, "leave the field at a point (ends the event)", 4, {{"mode", SCV_NUMBER, 0, 255, 0}, {"x", SCV_NUMBER, 0, 32767, 0}, {"y", SCV_NUMBER, 0, 32767, 0}, {"dir", SCV_NUMBER, 0, 7, 0}}},
    {"follow", SCV_SCRIPT, NULL, "the camera follows a character (snap 1: at once)", 2, {{"snap", SCV_NUMBER, 0, 1, 0}, {"character", SCV_NUMBER, 0, 0x31F, 0}}},
    {"look-at", SCV_SCRIPT, NULL, "the camera points at a spot (snap 1: at once)", 3, {{"snap", SCV_NUMBER, 0, 1, 0}, {"x", SCV_NUMBER, 0, 32767, 0}, {"y", SCV_NUMBER, 0, 32767, 0}}},
};
#define SCRIPT_KIND_COUNT ((int)(sizeof SCRIPT_KINDS / sizeof SCRIPT_KINDS[0]))

int scvKindCount(void) { return KIND_COUNT; }

const ScvKind *scvKindAt(int i) { return i >= 0 && i < KIND_COUNT ? &KINDS[i] : NULL; }

const ScvKind *scvKindFind(const char *name) {
    int i;

    if (!name) return NULL;
    for (i = 0; i < KIND_COUNT; i++)
        if (!strcmp(KINDS[i].name, name)) return &KINDS[i];
    return NULL;
}

const ScvKind *scvKindFor(int use, int i) {
    int k, seen = 0;

    if (use & SCV_SCRIPT) return i >= 0 && i < SCRIPT_KIND_COUNT ? &SCRIPT_KINDS[i] : NULL;

    for (k = 0; k < KIND_COUNT; k++) {
        if (!(KINDS[k].uses & use) || !strcmp(KINDS[k].name, "raw")) continue;
        if (seen++ == i) return &KINDS[k];
    }
    return NULL;
}

const ScvKind *scvKindFindFor(int use, const char *name) {
    int i;

    if (!name) return NULL;
    if (use & SCV_SCRIPT) {
        for (i = 0; i < SCRIPT_KIND_COUNT; i++)
            if (!strcmp(SCRIPT_KINDS[i].name, name)) return &SCRIPT_KINDS[i];
        return NULL;
    }
    return scvKindFind(name);
}

/* The field commands of task 813 (field_map.h): the icons are "item-signal" and not here. A continuous sound is paired with its stop. */
static const struct { long code; const char *name; } FIELD_COMMANDS[SCV_FIELD_COMMANDS] = {
    {0x337, "Halt the partners (they stop following)"},
    {0x34D, "Hide the map objects of group 0"}, {0x34E, "Hide the map objects of group 1"}, {0x34F, "Hide the map objects of group 2"},
    {0x350, "Hide the map objects of group 3"}, {0x351, "Hide the map objects of group 4"}, {0x352, "Hide the map objects of group 5"},
    {0x353, "Show the map objects of group 0"}, {0x354, "Show the map objects of group 1"}, {0x355, "Show the map objects of group 2"},
    {0x356, "Show the map objects of group 3"}, {0x357, "Show the map objects of group 4"}, {0x358, "Show the map objects of group 5"},
    {0x372, "Shake the camera"}, {0x373, "Stop shaking the camera"},
    {0x376, "Search the event spot"},
    {0x365, "Sound INFO_SIG"}, {0x368, "Sound WEAR_OFF"}, {0x369, "Sound DEMO_BGM"}, {0x36A, "Sound SE000002"}, {0x36B, "Sound BEAM_SHT"},
    {0x36C, "Sound SWITCH02"}, {0x36D, "Sound MASK_SET"}, {0x36E, "Sound BM_ERASE"}, {0x36F, "Sound LD_ERASE"}, {0x374, "Sound TRAP_OFF"},
    {0x375, "Sound SAVEDEMO"}, {0x377, "Sound SWITCH03"}, {0x378, "Sound SN_ENTRY"}, {0x379, "Sound SN_ERASE"}, {0x37A, "Sound TELEPORT"},
    {0x37C, "Sound BULB_003"}, {0x37D, "Sound GONDRA_S"}, {0x37E, "Sound PIYOPIYO"}, {0x37F, "Sound COMCD103"}, {0x380, "Sound COMCD201"},
    {0x381, "Sound COMCD111"}, {0x383, "Sound SWITCH01"},
    {0x366, "Sound GAYALOOP (continuous)"}, {0x367, "Stop sound GAYALOOP"},
    {0x370, "Sound PLAYER11 (continuous)"}, {0x371, "Stop sound PLAYER11"},
    {0x382, "Sound BEAM_HIT (continuous)"}, {0x386, "Stop sound BEAM_HIT"},
    {0x384, "Sound COMCD115 (continuous)"}, {0x385, "Stop sound COMCD115"},
};

int scvFieldCommandCount(void) { return SCV_FIELD_COMMANDS; }
const char *scvFieldCommandName(int i) { return i >= 0 && i < SCV_FIELD_COMMANDS ? FIELD_COMMANDS[i].name : NULL; }
long scvFieldCommandCode(int i) { return i >= 0 && i < SCV_FIELD_COMMANDS ? FIELD_COMMANDS[i].code : -1; }
int scvFieldCommandFind(long code) {
    int i;

    for (i = 0; i < SCV_FIELD_COMMANDS; i++)
        if (FIELD_COMMANDS[i].code == code) return i;
    return -1;
}

/* The stage that owns each script command id (the id's task exists in that stage's files only): FIELDSTG_scriptCommands of data/fieldstg.c with the stages
   that use it (every original stage.json), 800..855 in order. 0: shared (balloons 803-806, the field commands 813) or no stage uses it (833, 834). */
static const short STAGE_COMMAND_OWNER[56] = {
    780, 780, 780, 0, 0, 0, 0, 785, 790, 790, 212, 415, 415, 0, 680, 225,  /* 800-815 */
    415, 415, 415, 415, 415, 415, 415, 415, 415, 415, 260, 261, 455, 526, 460, 310, /* 816-831 */
    310, 325, 326, 785, 795, 800, 311, 800, 805, 805, 810, 810, 810, 820, 750, 545, /* 832-847 */
    545, 620, 305, 306, 310, 820, 926, 925,                                          /* 848-855 */
};

int scvStageCommandOwner(long id) { return id >= 800 && id <= 855 ? STAGE_COMMAND_OWNER[id - 800] : 0; }

/* The command of the icon's substate 1, 2 and 3: FIELD_COMMAND_ICON1, ICON2, ICON3 (include/field/field_map.h). */
static const long SIGNAL_COMMAND[3] = {824, 825, 842};
/* The lift's: LIFT_UP 0x348, LIFT_DOWN 0x349 (src/field/field_mode/lift.c) */
static const long LIFT_COMMAND[2] = {840, 841};

int scvPresetToRaw(const char *name, const long *args, int n, long raw[3]) {
    if (!name || !args || !raw) return 0;
    if (!strcmp(name, SCV_PRESET_BALLOON) && n == 3) {
        if (args[0] < 0 || args[0] > 0x31F || args[1] < 0 || args[1] >= SCV_BALLOON_STYLES || args[2] < 803 || args[2] > 806) return 0;
        raw[0] = args[2]; raw[1] = args[1] == 0 ? 805 : args[1] == 1 ? 807 : SCV_BALLOON_STYLE_BASE + args[1]; raw[2] = args[0];
        return 1;
    }
    if (!strcmp(name, SCV_PRESET_BALLOON_CLOSE) && n == 2) {
        if (args[0] < 0 || args[0] > 0x31F || args[1] < 803 || args[1] > 806) return 0;
        raw[0] = args[1]; raw[1] = 806; raw[2] = args[0];
        return 1;
    }
    if (!strcmp(name, SCV_PRESET_ITEM_SIGNAL) && n == 2) {
        if (args[0] < 1 || args[0] > 3 || args[1] < 0 || args[1] > 65535) return 0;
        raw[0] = 813; raw[1] = SIGNAL_COMMAND[args[0] - 1]; raw[2] = args[1];
        return 1;
    }
    if (!strcmp(name, SCV_PRESET_FIELD_COMMAND) && n == 2) {
        if (args[0] < 0 || args[0] >= SCV_FIELD_COMMANDS || args[1] < 0 || args[1] > 65535) return 0;
        raw[0] = 813; raw[1] = FIELD_COMMANDS[args[0]].code; raw[2] = args[1];
        return 1;
    }
    if (!strcmp(name, SCV_PRESET_LIFT) && n == 2) {
        if (args[0] < 0 || args[0] > 1 || args[1] < 0 || args[1] > 65535) return 0;
        raw[0] = 826; raw[1] = LIFT_COMMAND[args[0]]; raw[2] = args[1];
        return 1;
    }
    if (!strcmp(name, SCV_PRESET_STAGE_COMMAND) && n == 3) {
        if (!scvStageCommandOwner(args[0]) || args[1] < -32768 || args[1] > 65535 || args[2] < -32768 || args[2] > 65535) return 0;
        raw[0] = args[0]; raw[1] = args[1]; raw[2] = args[2];
        return 1;
    }
    return 0;
}

const char *scvPresetFromRaw(long id, long command, long argument, long args[3]) {
    int i;

    if (!args) return NULL;
    if (id >= 803 && id <= 806 && argument >= 0 && argument <= 0x31F) {
        if (command == 805 || command == 807 || (command >= SCV_BALLOON_STYLE_BASE + 2 && command < SCV_BALLOON_STYLE_BASE + SCV_BALLOON_STYLES)) {
            args[0] = argument; args[1] = command == 805 ? 0 : command == 807 ? 1 : command - SCV_BALLOON_STYLE_BASE; args[2] = id;
            return SCV_PRESET_BALLOON;
        }
        if (command == 806) {
            args[0] = argument; args[1] = id;
            return SCV_PRESET_BALLOON_CLOSE;
        }
    }
    if (id == 813 && argument >= 0 && argument <= 65535) {
        for (i = 0; i < 3; i++)
            if (command == SIGNAL_COMMAND[i]) {
                args[0] = i + 1; args[1] = argument;
                return SCV_PRESET_ITEM_SIGNAL;
            }
        i = scvFieldCommandFind(command);
        if (i >= 0) {
            args[0] = i; args[1] = argument;
            return SCV_PRESET_FIELD_COMMAND;
        }
        return NULL;
    }
    if (id == 826 && argument >= 0 && argument <= 65535 && (command == LIFT_COMMAND[0] || command == LIFT_COMMAND[1])) {
        args[0] = command == LIFT_COMMAND[1]; args[1] = argument;
        return SCV_PRESET_LIFT;
    }
    if (scvStageCommandOwner(id) && command >= -32768 && command <= 65535 && argument >= -32768 && argument <= 65535) {
        args[0] = id; args[1] = command; args[2] = argument;
        return SCV_PRESET_STAGE_COMMAND;
    }
    return NULL;
}
