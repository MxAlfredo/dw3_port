// Connections between stages (W25, S20): where an exit, a dig hole or a Submarimon port arrives (picked on the target map), the way back, and the
// "Ways in" of a stage: every exit of the originals and of the enabled mods that leads to it. The functions here have no window; connections_ui.cpp
// draws the buttons, the picker and the list, and --studio-test-connections (smoke_connections.cpp) runs the same functions the buttons call.
#ifndef DW3_STUDIO_CONNECTIONS_H
#define DW3_STUDIO_CONNECTIONS_H

#include <memory>
#include <string>
#include <vector>

#include "edit_history.h"
#include "places.h"
#include "stage_view.h"

struct StageBrowser;

// The place a "stage" member names: "330" (an original stage, folder s330) or "<mod>:<name>" (a mod's stage). False for an empty or unreadable text.
bool connectionResolve(const std::string &target, std::string &mod, std::string &name);
// The stage a slot leads to, as the "stage" member names it ("330", "<mod>:<name>"; "" when it has none). A slot of an original (the export) holds the first game MODE of the
// stage as "arg": the original stage that runs that mode is named (the lowest number when two stages share it).
int connectionStageOfMode(int mode); // 0 when no original stage runs it
std::string connectionTargetText(const CoreItem &slot);
// The text other stages use to name the open one: the number for an original stage and a patch of one, "<mod>:<name>" for a mod's stage.
std::string connectionKeyOf(const StageView &v);
// The kinds of place that lead to another stage (an exit, a dig hole, a Submarimon port, a launch out).
bool connectionLeaves(PlaceKind kind);
// True when the stage exists on disk (an exported original or a stage of an enabled mod): it can be shown and opened.
bool connectionStageExists(const std::string &mod, const std::string &name);
// The original stages whose exits the game writes again when the stage starts (the seabed and the tunnels: updateStage copies a place point of its C table,
// src/field/stages/common/update_stage_places.inc.c), so the exits their stage.json holds are placeholders.
bool connectionExitsRewritten(int stageNumber);

// ---- 1. the arrival, picked on the map ----

// Where the exit arrives in its target stage, as one undoable edit: x and y (clamped to the game's 0..8191 pixels) and the facing (0..7). Null when the slot is stale or locked.
std::unique_ptr<EditCommand> makePickArrivalCommand(const StageView &v, ItemRef slot, int x, int y, int dir);

// ---- 3. the way back ----

// What a way back is made of: the exit that is added to the target stage.
struct WayBack {
    std::string sourceKey;   // the stage it leads back to (connectionKeyOf of the stage the exit is in)
    std::string sourceTitle; // for the label
    int centreX = 0, centreY = 0; // the arrival point of the exit in the target stage: the middle of the new exit
    int backX = 0, backY = 0;     // where the new exit arrives in the source stage: the middle of this exit
    int backDir = 0;              // the facing it arrives with: away from this exit
    int facing = 0;               // the direction the player must face to use the new exit: back toward where they came from
};
// The target stage of a way back (a stage of a mod the user can edit); false and a reason in `why` when it cannot be made (an original target is read-only, no target, a missing stage...).
bool wayBackTarget(const StageView &source, ItemRef slot, std::string &mod, std::string &name, std::string &why);
// What the way back of that exit would be. False and a reason in `why` when the exit has no place on this map or no target.
bool wayBackSpec(const StageView &source, ItemRef slot, WayBack &out, std::string &why);
// Adds the exit to `target` (the open view of the target stage), selected, as one undo step. Null when the target cannot take a slot.
std::unique_ptr<EditCommand> makeWayBackCommand(const StageView &target, const WayBack &spec);

// ---- 4. ways in ----

struct WayIn {
    std::string fromMod, fromName; // the stage the exit is in: kOriginalMod + "s330", or the mod + its stage (a patch is the mod + "s330")
    std::string fromTitle;         // "Central Park" or "<mod>:<name>"
    PlaceKind kind = PlaceKind::Exit;
    std::string slotId;            // the exit's id when it has one
    int x = 0, y = 0, dir = 0;     // where it arrives in the stage
};
// Every exit that arrives at `key` (connectionKeyOf). The index is built from the stage files the first time (and after waysInInvalidate): the originals' stage.json and the
// enabled mods' stages and patches; it is not read again while the Studio runs, so it names what is saved on disk.
const std::vector<WayIn> &waysInto(const std::string &key, const StageBrowser *browser);
// Forgets the index: the next waysInto builds it again (after a stage was saved or the mods were scanned again).
void waysInInvalidate();

// ---- what the Studio does with the buttons ----

// Remembers the Studio's browser (the stage names, the mods) for the map's markers and the Ways in list.
void connectionsSetBrowser(const StageBrowser *browser);
const StageBrowser *connectionsBrowser();
// What to tell the user about the connection edit that is waiting to be saved (the way back was added to this stage); empty when there is nothing, and once the stage is saved.
std::string connectionsNotice(const StageView &v);
// Asks the Studio to open the target stage and bring the arrival point to the middle of the map; when `wayBack` is true the new exit is added to it too.
void connectionsRequestOpen(const std::string &mod, const std::string &name, int centreX, int centreY, const WayBack *wayBack);
// The Studio calls this right after a stage was opened by that request: centres the view and adds the way back when one was asked.
void connectionsAfterOpen(StageView &v);

// ---- the windows (connections_ui.cpp) ----

// The rows of the Exit / Destination section of the Inspector, inside its grid: "Pick on the target map...", "Open the target stage" and "Make the way back".
void connectionsDrawTargetRows(StageView &v, const CoreItem &slot);
// The modal that shows the target stage and takes the click; call it every frame with the open stage.
void connectionsDrawModals(StageView *view);
// The "Ways in" section of the Inspector (a stage with nothing selected).
void connectionsDrawWaysIn(StageView &v);
// The one line under the Inspector's banner while a connection edit waits to be saved.
void connectionsDrawNotice(StageView &v);
// The small markers of the arrival points of every way in, over the map; `origin` is the screen position of map pixel (0, 0).
void connectionsDrawArrivals(const StageView &v, ImDrawList *dl, ImVec2 origin, float zoom);
// Frees the target stage the picker holds.
void connectionsFree();

#endif
