// W37e: the script editor window. It edits a mod Digimon's own script (tech_edit.h ScriptDoc): a row per command with named fields and a value box or a picker for each, a
// red mark and the reason on a row the game's interpreter would not run, insert / delete / move, undo and redo; the technique's document saves it. The 3D model panel plays the script from memory on
// every edit (no save needed): the editor hands it the decoded script through `play`.
#ifndef DW3_STUDIO_TECH_EDIT_UI_H
#define DW3_STUDIO_TECH_EDIT_UI_H

#include <functional>
#include <string>

#include "model_doc.h"
#include "model_techs.h"
#include "stage_browser.h"
#include "tech_script.h"

struct ScriptEditorHost {
    std::string mod, key;                  // the Digimon
    int slot = -1;                         // the script slot being edited (0..17)
    TechRow row;                           // a technique that plays it: what it gives the script (effect, stage, sound)
    bool partner = true;                   // the Digimon's side
    EffectiveModel model;                  // its effective model: the motion slots it has
    std::function<const ModelView *()> motions; // the model parsed, for the motion lengths (null when none)
    std::function<void(const TechScript &, bool keepTick)> play; // plays the decoded script in the player
    std::function<void()> saved;           // after a save: the panel reloads the Digimon's techniques
    std::function<double()> playTick;      // W37f: the player's clock on this script (-1 when it is not playing it): the timeline's playhead
    std::function<void(int)> seek;         // W37f: a click on the timeline's ruler moves the player there
};

// Opens the editor on the Digimon's own script file digimon/<key>/<file> (scripts/slot<N>.json); false and a reason when it cannot be read.
bool scriptEditorOpen(const ScriptEditorHost &host, const std::string &path, std::string &why);
bool scriptEditorIsOpen();
void scriptEditorClose();
// Whether the open script has changes that are not on disk, and the write of them (false with the reason when the game's interpreter would refuse a command): the
// Save and the "*" of the technique's document cover them. Closing the editor drops the changes (the document reopens the file).
// For the proof: one edit of the open script (a wait inserted first); false when no script is open.
bool scriptEditorTestEdit();
bool scriptEditorDirty();
// Edit > Undo and Redo on the open script (the same steps as the editor's own buttons and keys).
bool scriptEditorCanUndo();
bool scriptEditorCanRedo();
void scriptEditorUndo();
void scriptEditorRedo();
bool scriptEditorSave(std::string &why);
// The editor's content, drawn inside the Script section of a technique's document (tech_doc.h); the title it would carry.
std::string scriptEditorTitle();
void drawScriptEditorBody(const StageBrowser &b);
// The selected row: its fields are in the Inspector (inspector.h inspectorSetSelection), edited there with the same checks and undo as the list. -1 when none.
void scriptEditorSelectRow(int row);
int scriptEditorSelectedRow();
// The slot the open editor edits, -1 when none is open.
int scriptEditorSlot();

#endif
