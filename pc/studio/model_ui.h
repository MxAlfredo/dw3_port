// The 3D model panel of the World Editor (W7, ADR-020; a docked panel since W21g): the 3D view of the model the game would build (orbit, zoom, texture, a motion
// played by slot) always on top, and tabs below: "Slots" (where each motion slot of the model comes from), "Techniques" (W21f: each technique's script, its motion
// slots and whether the model has them) and, for a model of the mod's own, "Model" (the model.json form: template and effects donors by name, the motion map, the
// fill; the original beside the mod's, Save keeps what the form does not edit and shows the baker's own lines). The document is model_doc.h's, the pose and the
// triangles model_scene.h's; the bake is the game's (model_bake.h).
#ifndef DW3_STUDIO_MODEL_UI_H
#define DW3_STUDIO_MODEL_UI_H

#include <cstddef>
#include <string>
#include <vector>

struct StageBrowser;

// The panel's title (View menu, docking).
extern const char *const kModelWindow;
// The docks of the open model (Battle, beside the Inspector): the technique and slot lists, the model.json form and the battle stage behind it.
extern const char *const kSlotsWindow;
extern const char *const kTechniquesWindow;
extern const char *const kModelFormWindow;
extern const char *const kStageWindow;
// Asks for the panel on the model `key` of `mod` (digimon/<key>/model/); when the mod has none the window offers to make one from an original ("New model").
// An empty key opens the "New model" panel.
void modelEditorRequest(const std::string &mod, const std::string &key);
// Asks for the read-only view of an original fighter's exported model (id = the fighter's number).
void modelEditorViewOriginal(int id);
// What a Digimon of a mod has for a 3D model: nothing yet, a model/ folder of its own, or a model taken by reference from original fighters (digimon.json "model";
// then the folder is not read, as the loader does).
enum class ModelSource { None, Own, ByReference };
ModelSource modelEditorSourceOf(const std::string &mod, const std::string &key);
// Opens the read-only viewer on the model (and motions) a Digimon of `mod` takes by reference; false when it takes none.
bool modelEditorViewByReference(const std::string &mod, const std::string &key);
// W21d/W21e: the compact 3D view inside a Digimon's form (call it inside a collapsible section, every frame): the model the game would build from the Digimon's
// own model/ folder or from its donors (model of A, motions of B, fill; model_doc.h modelEffective), buttons to play it by role, and the origin of each slot
// (own / inherited / filled / missing) with "Inherit the common ones" for an own model. `key` is the Digimon's folder name in `mod`.
void modelInlineView(const std::string &mod, const std::string &key, bool partner, const StageBrowser &b);
// Call once a frame: frees the compact view's GL texture and scene when no form drew it the frame before (W28: nothing stays resident after a form closes).
void modelInlineBeginFrame();
// For the proof: processes a pending request as the window would on its first frame (without drawing) and says what it would show, then drops the viewers.
struct ModelProbe {
    bool creating = false;   // the "Create the model" panel
    int originalId = -1;     // the read-only original (by reference: the model's fighter)
    int motionsId = -1;      // by reference: the fighter whose motions it plays
    std::string owner;       // by reference: the Digimon of the mod
    size_t slots = 0;        // the motion slots the viewer can play
    bool panel = false;      // the docked "3D model" panel is open (the request opens it; there is no modal window)
};
ModelProbe modelEditorProbe();
// Presets for the screenshots and the proof: opens the model and plays `slot` (-1: the rest pose) paused halfway through its ticks; `battle` turns the game's battle camera on.
void modelEditorShow(const std::string &mod, const std::string &key, int slot, bool scrollEnd = false, int tab = -1, bool battle = false);
// The same for the read-only view of original fighter `id` (the screenshots: "dw3:<id>[:<slot>][:battle]").
void modelEditorShowOriginal(int id, int slot, bool battle);
// W37g: the screenshots' stage ("...:stage<n>" on --studio-shot-model): the player's battle stage and the model view's, -1 none, -2 as it is by default.
void modelEditorPresetStage(int stage);
// W38b: shows battle stage `stage` in the 3D view under the battle camera (behind the technique when one plays). With no model open it opens the original fighter `fallbackFighter` to stand in front of it.
void modelEditorShowStage(int stage, int fallbackFighter);
// Opens (or brings forward) the panel on the Digimon `key` of `mod`: its own model/ folder, its model by reference, or the offer to create one. `tab`: 0 Slots,
// 1 Techniques, 2 Model (-1: the one it had). What "View model", "3D model..." and the Digimon form's 3D view call.
void modelEditorOpen(const std::string &mod, const std::string &key, int tab = -1);
// The command line the window's check button runs (python, the importer in tools/, the model.json, --check); empty when tools/model_import.py is not found.
std::vector<std::string> modelCheckCommand(const std::string &modelJson);
void drawModelEditor(const StageBrowser &b); // call it every frame (a dockable panel: nothing is drawn while it is closed)
bool modelEditorIsOpen();

#endif
