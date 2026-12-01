// W37e: authoring a technique script for a mod Digimon. ScriptDoc is the headless half of the script editor: the rows of one script (shim/script_json.h: one command per row with
// named fields), undo and redo, the per-row checks against the ids the game has and the motion slots the model has, the bytes the game would run (so the player plays the
// script in memory, before any save) and the file the loader reads (digimon/<key>/scripts/slot<N>.json, docs/modding/battle-scripts.md). Nothing here draws.
#ifndef DW3_STUDIO_TECH_EDIT_H
#define DW3_STUDIO_TECH_EDIT_H

#include <cstdint>
#include <string>
#include <vector>

#include "model_doc.h"
#include "model_techs.h"

extern "C" {
#include "../shim/script_json.h"
}

// What a row's ids are checked against: the game's sprite effects and effect models, the fighters, and the motion slots of the caster's model (`slots` bit n: slot n has a motion;
// 0 when the model is not known: not checked). `partner`: the script is the partner side's (its own model is type 0 and 1), else the enemy's (0 and 4).
struct ScriptEnv {
    uint64_t slots = 0;
    bool haveSlots = false;
    bool partner = true;
};

class ScriptDoc {
public:
    // The script as it is in `bytes` (an original's, or a mod's own encoded), to be saved at `path`.
    bool openBytes(const unsigned char *bytes, size_t len, const std::string &path, std::string &why);
    // The mod's own file.
    bool openFile(const std::string &path, std::string &why);
    bool isOpen() const { return open_; }
    const std::string &path() const { return path_; }
    const std::vector<ScriptRow> &rows() const { return rows_; }
    uint64_t revision() const { return revision_; } // changes with every edit, undo and redo: the player restarts on it
    bool dirty() const { return dirty_; }

    // Edits. Each is one undo step; a value is any whole number (the check says whether the interpreter takes it).
    void setValue(int row, int index, int value);
    void setKind(int row, int def); // the row becomes another command, with that command's starting values
    void insert(int at, int def);   // before row `at` (rows().size(): at the end, but the closing command stays last)
    void erase(int row);
    void moveRow(int row, int delta);
    // W37f, the timeline's edits. `starts` is the tick each row runs on (the decode of the rows as they are now: one entry per row); the clock only moves by waits, so a command
    // is put at a tick by where it sits among the waits: before the wait that starts at that tick, or, inside a plain wait, between its two halves (the wait is split so every other
    // command keeps its tick and the script's length does not change). A command that itself waits (a motion that waits for its end) does not move: move a wait instead.
    // Both are one undo step; false and a reason when nothing was done. `at` returns the row's new index.
    bool moveToTick(int row, int tick, const std::vector<int> &starts, int &at, std::string &why);
    // A new command of kind `def` at `tick` (in the same way).
    bool insertAtTick(int def, int tick, const std::vector<int> &starts, int &at, std::string &why);
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

    // The checks of every row and of the shape: the first bad row (-1 when it is the shape) and one line; true when the interpreter would run it as written.
    bool check(const ScriptEnv &env, int &badRow, std::string &why) const;
    // One row's check (for the red mark on each row).
    bool checkRow(const ScriptEnv &env, int row, std::string &why) const;
    // The bytes the game runs.
    bool bytes(std::vector<unsigned char> &out, std::string &why) const;
    // Writes the file (creating scripts/); the script must pass `check`.
    bool save(const ScriptEnv &env, std::string &why);

private:
    void push();
    void changed();
    bool open_ = false, dirty_ = false;
    std::string path_;
    std::vector<ScriptRow> rows_;
    std::vector<std::vector<ScriptRow>> undo_, redo_;
    uint64_t revision_ = 1;
};

// The ids the game has, for the pickers: sprite effects, effect models.
const std::vector<int> &scriptEffectIds();
const std::vector<int> &scriptEffectModelIds();

// The environment of the Digimon `key`'s technique: its caster's motion slots come from the effective model (model_doc.h modelEffective).
ScriptEnv scriptEnvOf(const EffectiveModel &model, bool partner);

// Copies slot `slot` of original fighter `fighter`'s archive into `path` as the Digimon's own script file, turned to the form's side when the fighter is of the other
// (`formPartner`; script_mirror.h scriptConvert, the form standing at `to` = its place). False and a reason when it cannot (an empty slot, a camera of its own on the other side).
bool scriptCopyFromOriginal(int fighter, int slot, bool formPartner, int toHeight, int toDistance, const std::string &path, std::string &why);

// Where the Digimon `key` of `mod` stands: its own height and distance, else those of the fighter whose effects archive it plays (`effectsFighter`).
void scriptFormPlace(const std::string &mod, const std::string &key, int effectsFighter, int &height, int &distance);

// "scripts/slot5.json" for the slot's own file name.
std::string scriptFileName(int slot);

#endif
