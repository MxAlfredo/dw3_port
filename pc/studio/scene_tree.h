// The Scene tree (W11 slice 3): what the open stage holds, as the Godot/Unity "scene" panel. The stage, its map layers (eye, lock, opacity, legend on hover) and its items
// grouped by kind (spawns, actors, exits, events, battles, objects, hidden spots) and the pieces placed on it, each row with the kind's icon in its family colour.
// A click selects the item on the map and in the Inspector (the same selection the Select tool makes), a double click centres the map on it, Delete and the right-click
// menu run the commands the map's Delete key and menu run. The model (sceneTreeBuild) has no ImGui, so the headless proof reads the same rows the panel draws.
#ifndef DW3_STUDIO_SCENE_TREE_H
#define DW3_STUDIO_SCENE_TREE_H

#include <string>
#include <vector>

#include "modes.h"
#include "stage_view.h"

extern const char *const kSceneWindow;

enum class SceneGroupId { Spawns, Actors, Exits, Events, Battles, Objects, HiddenSpots, Pieces };

// One row: an item of the stage (`ref`), or a placed piece (`piece`: its record in "pieces", by id, with its box on the map).
struct SceneEntry {
    ItemRef ref;
    bool piece = false;
    std::string recordId;
    int px = 0, py = 0, pw = 0, ph = 0;
};

struct SceneGroup {
    SceneGroupId id = SceneGroupId::Spawns;
    int total = 0;                  // every item of the kind, whatever the search says
    std::vector<SceneEntry> entries; // the ones that match the search (all of them with an empty search)
};

const char *sceneGroupName(SceneGroupId id); // in the Studio's language
ItemKind sceneGroupKind(SceneGroupId id);    // the kind whose icon and colour the group uses (Pieces: Object)

// The groups of the stage in the order the tree lists them, filtered by `search` (case-insensitive; a row matches when its id, its name or its kind's name has the text).
std::vector<SceneGroup> sceneTreeBuild(const StageView &v, const std::string &search);
// W17: by default the tree lists only what belongs to the editing mode, so each thing is in one place: Terrain the layers; Objects Objects, Pieces and Hidden spots; Characters & events
// Spawns, Actors, Exits, Events and Battles. Story and Test own nothing of the stage, so they list everything. "Show all" (kept in studio.ini) lists everything in every mode.
// The filter only hides rows and map markers: the selection, the Inspector and every command work on hidden things too (a click on the map in another mode keeps working only on what the map
// draws; the selected item is always drawn).
bool sceneShowAll();
void sceneSetShowAll(bool on);
bool sceneLayersShownIn(Mode m, bool showAll);
std::vector<SceneGroup> sceneTreeBuildFor(const StageView &v, const std::string &search, Mode m, bool showAll);
// True when the current mode (and Show all) draws the kind's markers on the map.
bool sceneKindShown(ItemKind kind);
// The row's text: the item's name and id, or the piece's name.
std::string sceneEntryTitle(const StageView &v, const SceneEntry &e);
bool sceneEntrySelected(const StageView &v, const SceneEntry &e);
// Selects the row: what a click of the Select tool on the map does (v.selected for an item, the piece selection for a piece).
void sceneSelect(StageView &v, const SceneEntry &e);
// Brings the row's place to the middle of the map; false when it has none (a slot without an area).
bool sceneCentre(StageView &v, const SceneEntry &e);
// The map's Delete key: removes the item (asking first when others mention its id) or the piece, one undoable edit. False when it cannot be removed.
bool sceneDelete(StageView &v, const SceneEntry &e);
// The eye of a layer row.
void sceneSetLayerVisible(StageView &v, LayerId id, bool visible);

// The panel. `view` may be null (no stage open).
void drawScenePanel(StageView *view);

#endif
