// An actor's whole behaviour (T5j, S9): when it appears ("conditions") and its talks in order, each with a text, conditions and actions.
// The model reads and writes the item's JSON members through the shapes shim/stage_mods.c reads (readTalks, readCodes) and the vocabulary of
// core/stage_vocab.h; every change is ONE undoable command that replaces those members (history.run), so nothing here has its own undo.
#ifndef DW3_STUDIO_BEHAVIOUR_H
#define DW3_STUDIO_BEHAVIOUR_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "edit_history.h"
#include "stage_view.h"

// One element of a condition or action row: a number or a string.
struct Arg {
    bool num = false;
    double n = 0;
    std::string s;
    bool operator==(const Arg &o) const { return num == o.num && n == o.n && s == o.s; }
};

// One row: ["kind", args...]. A row that is not a list of numbers and strings is `opaque`: kept as its JSON text, shown read-only.
struct Row {
    std::vector<Arg> a;
    bool opaque = false;
    std::string json;
    std::string kind() const { return !a.empty() && !a[0].num ? a[0].s : ""; }
    bool operator==(const Row &o) const { return opaque == o.opaque && a == o.a && json == o.json; }
};

struct Talk {
    std::string text;       // "<mod>:<name>" of a text of the mod; empty when the talk uses `entry`
    bool hasEntry = false;  // the game's own line of the stage's text file (read-only here)
    int entry = 0;
    std::vector<Row> conditions, actions;
    std::vector<std::pair<std::string, std::string>> extras; // members this editor does not know, as JSON text (kept)
    bool operator==(const Talk &o) const {
        return text == o.text && hasEntry == o.hasEntry && entry == o.entry && conditions == o.conditions && actions == o.actions && extras == o.extras;
    }
};

struct Behaviour {
    std::vector<Row> conditions; // "appears when"
    std::vector<Talk> talks;
    bool operator==(const Behaviour &o) const { return conditions == o.conditions && talks == o.talks; }
};

Behaviour behaviourOf(const CoreItem &actor);

// The first words a talk says, in the Studio's language, for a label (about `maxChars` characters, no speaker or codes). A mod's text comes from the
// stage's texts (the Spanish interface: es-419, then spa, then English); the game's own line from the user's exported text (talk_text.h). Empty when the
// words are not known (no text, or the data is not exported).
std::string talkWordsOf(const StageView &v, const Talk &t, size_t maxChars);

// The speaker label the game shows above a talk comes from its text: "{hablante}Fello{hablante}Thanks..." (code 0207, the
// alias pc/shim/text_codec.c reads). The actor's id is never shown in the game.
// The label a text starts with ("Fello"); empty when it has none or uses the game's own header ({speaker-of:FILE:entry}).
std::string speakerOfText(const std::string &text);
// The text with its label set to `name`: replaced, added in front, or taken out when `name` is empty. A text that starts
// with the game's own header comes back unchanged.
std::string textWithSpeaker(const std::string &text, const std::string &name);
// Writes "conditions" and "talks" into the item (a list that is empty takes its member out).
void behaviourStore(CoreItem &actor, const Behaviour &b);
// The change of an actor's behaviour as one command. Null when the reference is stale or nothing changes.
std::unique_ptr<EditCommand> makeSetBehaviourCommand(const StageView &v, ItemRef actor, const Behaviour &b, const std::string &label);

// "+ talk": appends a talk with a text of its own (a new name "<mod>:<stage>-<actor>-<n>" whose English line is `english`) and no rows, as ONE command
// (the talk and the text undo together). `name` receives the full text name. Null when the reference is stale.
std::unique_ptr<EditCommand> makeAddTalkCommand(const StageView &v, ItemRef actor, const std::string &english, std::string *name);
// "Write my own text" on a talk that says a line of the stage's own text file: gives talk `index` a text of the mod (English line `english`), one command.
std::unique_ptr<EditCommand> makeOwnTextCommand(const StageView &v, ItemRef actor, size_t index, const std::string &english);

// A row of a kind with every argument at a value the parser accepts (a flag name is `name`, an item the first one is not guessed: "dw3:item/1").
// `use` picks the table of core/stage_vocab.h: SCV_CONDITION | SCV_ACTION (the default) or SCV_SCRIPT (an event's commands).
Row defaultRow(const char *kind, const std::string &modName, int use = 3);
// The row as the JSON text a list holds.
std::string rowJson(const Row &r);

// ---- an event's script (T16, S9) ----
// An event of a stage holds no conditions or actions: it is a script of commands (["walk", 2, 191, 400, 3], ["talk", 0, "<mod>:<name>", 2, 0]...) that
// runs when something starts it: a slot of the type "event" (whose "conditions" say when) or a "run-event" action (src/field/field_mode/trigger.c,
// FIELDSTG_runEvent). The terminator ["end"] is not a row: `end` keeps it (a script that ends with an unknown word, ["end", "0x0900"], is kept as it is).
struct EventScript {
    std::vector<Row> rows;
    Row end;
    bool operator==(const EventScript &o) const { return rows == o.rows && end == o.end; }
};
EventScript scriptOf(const CoreItem &event);
// A script row as the editor holds it and as the stage.json holds it: a raw ["command", id, command, argument] row that is one of the named rows of
// core/stage_vocab.h (balloon, balloon-close, item-signal) is held by its name; a named row is written back as the raw row. Any other row comes back unchanged.
Row scriptRowFromRaw(const Row &raw);
Row scriptRowToRaw(const Row &row);
// Writes "script" (rows, then the terminator).
void scriptStore(CoreItem &event, const EventScript &s);
// The rows that are talk commands, as indexes into rows.
std::vector<size_t> scriptTalkRows(const EventScript &s);
// The change of an event's script as one command. Null when the reference is stale or nothing changes.
std::unique_ptr<EditCommand> makeSetScriptCommand(const StageView &v, ItemRef event, const EventScript &s, const std::string &label);
// "+ talk": a talk command with a text of its own ("<mod>:<stage>-<event>-<n>", English line `english`) before the terminator, one command.
// `name` receives the full text name. Null when the reference is stale.
std::unique_ptr<EditCommand> makeAddEventTalkCommand(const StageView &v, ItemRef event, const std::string &english, std::string *name);
// A new event (id "event-N", script just ["end"]) appended to the stage, selected: one command. Null in a stage that cannot take events.
std::unique_ptr<EditCommand> makeAddEventCommand(const StageView &v);
// One undo step: a new event (an empty script) and the slot starting it ("event": "<mod>:<id>", its "stage" taken out).
// The new event ends up selected. Null where events cannot be added (an original stage).
std::unique_ptr<EditCommand> makeAddEventForSlotCommand(const StageView &v, ItemRef slot);
// The slots of the stage that start the event (their "event" member names "<mod>:<id>", or an original export's "arg" is the event's "id").
std::vector<ItemRef> slotsStartingEvent(const StageView &v, const CoreItem &event);

// ---- the names the pickers list ----
struct RefEntry {
    std::string key;     // "dw3:item/18" or "betamon-pack:betamon-ddna"
    std::string title;   // "Digi Ball" or the mod's English name
    std::string search;  // lower case
    std::string group;   // a picker lists the entries of a group under its header (the story chapter of a game flag); empty: no groups
    std::string subgroup; // under the group header, a dim line that says which milestone the following entries belong to; empty: none
    std::string detail;  // a dim second line under the title (who, where, when); when set the picker shows no raw key beside the title
    std::string tip;     // the tooltip of the row (the raw key and the longer text); empty: key, title and detail
};
// Items and cards of the game (data/content/*.json) and of the enabled mods (content/items.json "new", cards/<key>/card.json). Loaded once, cached.
const std::vector<RefEntry> &itemEntries();
const std::vector<RefEntry> &cardEntries();
// The Digimon of the game (data/content/digimon.json), the partners' forms first: key "dw3:digimon/<n>", title the English name.
const std::vector<RefEntry> &digimonEntries();
// Every special condition a stage can name: the game's rows (key their number, title what the row does) then the enabled mods' ("<mod>:<name>").
const std::vector<RefEntry> &specialEntries();
// The story windows of data/tables/progress_ranges.json: {row, min, max}, by row. Empty when the data is not exported.
struct ProgressRange { int row, min, max; };
std::vector<ProgressRange> progressRangeList();
// What a special condition does in words: a game row by its number ("58", "0x3A"), or a mod's by name; empty when unknown.
std::string specialMeaning(const std::string &key);
// The one written form of a game special condition: "0x13" for 19 or "0x13" or "19" (two hex digits at least, as the stage files and the pickers write
// it); a mod's "<mod>:<name>" and anything else stay as they are.
std::string specialKey(const std::string &text);
// A partner of the game by its number 0-7 (the special conditions' arg), "" past it.
const char *gamePartnerName(int i);
// The "<mod>:<name>" of the special conditions the enabled mods add (tables/special_conditions.json).
const std::vector<std::string> &modSpecialNames();
// What a mod's special condition row does, in words, from its primitive, op and arg (the meanings of pc/shim/game_tables.c's
// special_conditions table): "the party's levels add up to 45 or more". Empty for a name no enabled mod defines.
std::string modSpecialMeaning(const std::string &name);
// The story progress window a special condition asks for when it is a progress-range row (primitive 3): its row of
// progress_ranges, min and max included (src/engine/game/events.c checkProgressRange). `special` is a mod's "<mod>:<name>" or
// a row of the game's table ("0x1A", "26"), read from the exported data/tables. False for any other row.
bool specialProgressWindow(const std::string &special, int *min, int *max);
// True when the special condition is the level-sum one (primitive 1, op 5); `threshold` receives the sum the party's levels must reach (arg * 15 + 30).
bool modSpecialLevelSum(const std::string &name, int *threshold);
void refEntriesReload();

#endif
