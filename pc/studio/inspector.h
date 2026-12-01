// The Inspector panel: the mod picked in the Mods panel and, when the map has one, the selected item.
// Every field of an item that has a typed editor (id, place, direction, area, an exit's target, a battle's area, rate and
// battles) is one undoable command; the other members are shown as JSON.
#ifndef DW3_STUDIO_INSPECTOR_H
#define DW3_STUDIO_INSPECTOR_H

#include <functional>
#include <string>
#include <vector>

#include "stage_view.h"

struct StageBrowser;

extern const char *const kInspectorWindow;

// `view` may be null; selectedMod is an index in modsReportAt or -1. `browser` lists the stages an exit can lead to.
// --studio-shot-modal fights|prizes: opens that dialog for the selected item (the screenshot).
void inspectorRequestModal(const char *which);

void drawInspector(int selectedMod, StageView *view, StageBrowser *browser);
// True when the last frame's Inspector drew something of the field's stage (its banner, the selected item, the stage's own properties or its test profile): Battle never does (W38b).
bool inspectorShowedField();

// W37f: a selection inside a big centre view (a row of a script, an effect) shows its own properties here, like Unity's Inspector for the selected object: the view hands
// the Inspector what to draw (`draw` runs inside the panel, every frame) and the title. It goes away when the user selects something else on the map or in the Mods panel, or
// when the view clears it. `stillValid` (optional) says when what it shows is gone (the script was closed).
void inspectorSetSelection(const std::string &title, std::function<void()> draw, std::function<bool()> stillValid = nullptr);
void inspectorClearSelection();
bool inspectorHasSelection();

// The groups (collapsible headers) the Inspector draws for the item, in order, by their English names: "Exit" / "Destination" / "Spot values" (a place), "Position", "Appearance"
// (an actor's character, an object's picture), "Behaviour", "Battle", "Prizes", "Notes" (collapsed until wanted) and "Other fields". The name of the item sits above them. Empty for no item.
std::vector<std::string> inspectorGroupsFor(const StageView &v, ItemRef ref);
// The primary actions the Inspector offers for the stage as a whole: "Create patch" on an original stage (the only one), none on a mod stage or a patch.
std::vector<std::string> inspectorStageActions(const StageView &v);
// The badge at the top of the Inspector in the Studio's language: "Original (read-only)", "Patch of s330", empty for a mod's own stage.
std::string inspectorBadge(const StageView &v);

// What a click in the Inspector asked the Studio to do; taking it clears it.
struct InspectorRequest {
    bool createPatch = false; // the "Create patch" button of an original stage: open the dialog that picks the mod
    bool test = false;        // the "Test" button of the Test mode
    std::string setEnabledMod; // the "Turn the mod on" / "Turn the mod off" button of a mod: the mod's folder name (empty: none); `enable` says which
    bool enable = false;
    std::string openMod, openStage, openEvent; // a link of the Main character section: open this stage of the mod and select its event (empty: none)
};
// Asks the Studio to open <mod>:<stage> and select the event (empty: none); the Studio takes it with inspectorTakeRequest.
void inspectorRequestOpenStage(const std::string &mod, const std::string &stage, const std::string &event);
// The "Turn the mod on" / "Turn the mod off" button of a mod (also what the headless proof calls): asks the Studio to turn <mod> on or off.
void inspectorRequestSetEnabled(const std::string &mod, bool enable);
InspectorRequest inspectorTakeRequest();

#endif
