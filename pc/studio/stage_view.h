// The stage the Studio has open (ADR-017 section 3): the CoreStage read through pc/core, its problems, one GL
// texture set per map layer, the selected item and the camera of the map view.
//
// Nothing here draws with ImGui; the panels (map_view, inspector, problems_panel) read and change a StageView.
#ifndef DW3_STUDIO_STAGE_VIEW_H
#define DW3_STUDIO_STAGE_VIEW_H

#include <SDL_opengl.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "edit_history.h"
#include "mod_texts.h"

extern "C" {
#include "../core/stage.h"
}

// The well formed background parts of the stage in list order (a stage takes as many as it likes); *listed (optional) is how many entries the list holds.
inline std::vector<CoreBackgroundPart> backgroundParts(const CoreStage &s, int *listed = nullptr) {
    CoreBackgroundPart *all = nullptr;
    const int n = coreStageBackgroundPartList(&s, &all, listed);
    std::vector<CoreBackgroundPart> out(all, all + n);
    std::free(all);
    return out;
}

// The order is the order they are stacked and listed. LAYER_FLOOR1 is the second floor some original stages have (FIELD_MAP_FLOOR1).
enum LayerId { LAYER_BACKGROUND, LAYER_FLOOR, LAYER_FLOOR1, LAYER_AREAS, LAYER_TRIGGERS, LAYER_COUNT };

// The lists of a stage that have items on the map.
// HiddenSpot is a point of the stage's "hiddenSpots.add" (the kick trees): it has no id and its prize table is the stage's, shared by all of them.
enum class ItemKind { None, Spawn, Slot, Actor, Event, Battle, Object, HiddenSpot };

struct ItemRef {
    ItemKind kind = ItemKind::None;
    int index = -1;
    bool operator==(const ItemRef &o) const { return kind == o.kind && index == o.index; }
};

// One map layer as GL textures. A big map is cut in tiles because a GPU limits the size of one texture.
struct LayerTexture {
    struct Tile {
        GLuint id;
        int x, y, w, h; // where the tile sits in the map, in pixels
    };
    std::vector<Tile> tiles;
    std::vector<int> present; // the values the plane holds, ascending (the legend lists these)
    bool visible = true;
    float opacity = 1.0f;
    bool locked = false; // the Scene tree's lock: a locked plane is not painted by the brushes (it still shows and can be read with the picker)
};

// The pixels of an entry of "battles": the box around the cells of areas.png with that number.
struct BattleBox {
    bool valid = false;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // x1, y1 exclusive
};

struct StageView {
    std::string mod, name, dir; // "<mod>:<name>" is the stage's key; dir is its folder
    // An original stage of the game (ADR-019): mod is kOriginalMod, name "s330", dir its exported folder. It opens read-only: no tool changes it,
    // the Inspector shows it without editing and it cannot be saved. originalName is the stage's own name ("WSTAG330"), empty when unknown.
    bool readOnly = false;
    std::string originalName;
    // A patch of an original stage (a mod's stages/sNNN folder, stage-patch-v1; T5o): the view holds the original stage, then the items the patch adds
    // (actors.add, slots.add, events.add, battles.add) after the original's own, in the same lists. Only the added items can be changed: itemLocked() says which.
    // The original's items are the first patchOriginal[kind] of each list; patchRaw is the file as read, and a save writes it back with only the add lists replaced.
    bool patch = false;
    int patchOriginal[8] = {}; // by ItemKind: how many items of each list belong to the original stage
    // The original's actors, slots and objects can be edited in a patch (T5g): the view shows them as the patch makes them, patchBase keeps what the original had
    // (by ItemKind, the text of each original item as patchItemText wrote it) so a save writes only the members that differ, as "patch" entries, and "Revert to original" can put an item back.
    std::vector<std::string> patchBase[8];
    ExtJson patchRaw = {};
    CoreStage stage;
    // The picture of a stage whose "background" names an original stage (ADR-019): the Studio shows the original's exported background.png.
    // It is only drawn; it is never part of the stage and never saved.
    PngImage borrowedBackground = {};
    CoreProblems problems = {};
    int errors = 0;
    // "floorParts" (W32): what coreStageComposeFloor said when the stage was opened. The floor the map shows and the checks read is the composed one (the original's cells from the
    // player's own export over the mod's own floor); the save writes only the mod's own. floorError is a part the export cannot honour; floorNote a part whose floor is not exported.
    std::string floorError, floorNote;
    int mapW = 0, mapH = 0;
    std::vector<BattleBox> battleBoxes; // one per entry of stage.battles
    // The box around the cells of triggers.png that name each slot: where a slot WITHOUT an "area" stands (the original stages: their slots live in the plane).
    // A cache that slotRect() refreshes when the slot count or the plane changes.
    mutable std::vector<BattleBox> slotBoxes;
    mutable int slotBoxesFor = -1;
    mutable const void *slotBoxesPlane = nullptr;
    bool texturesUploaded = false;
    int framesDrawn = 0; // frames of the map view drawn since the textures went up

    LayerTexture layers[LAYER_COUNT];
    int labelMode = 0; // the ids beside the items on the map: 0 auto (the selected and hovered items, and every item from 100 % zoom), 1 all, 2 none
    bool showOverlay[8] = {false, true, true, true, true, true, true, true}; // by ItemKind: spawns, slots, actors, events, battles, objects, hidden spots

    ModTexts texts, savedTexts; // the mod's named texts (text/<lang>/stages.json): the edited ones and what is on disk; saved with the stage

    EditHistory history; // the changes made since the stage was loaded; history.dirty() tells unsaved work

    ItemRef selected;
    // A placed piece the Select tool picked (W8b, W13): the id of its record in "pieces". It is looked up again every time (pieceSelection in pieces.h), so an undo or a
    // removal that takes the piece away clears the selection by itself. Never set together with `selected`.
    bool pieceSelected = false;
    std::string pieceSelId;
    int pieceStretchPreview = 0; // the resize handle of the picked piece being dragged: the segments the release would give (0: no drag)
    int pieceDragDX = 0, pieceDragDY = 0; // the Select tool's drag of the picked piece, in progress (the outline follows it; the move is one command at the release)
    // Camera of the map view: screen = canvas origin + (originX, originY) + map pixel * zoom.
    float zoom = 1.0f, originX = 0.0f, originY = 0.0f;
    bool autoFit = true; // the map is fitted to the view every frame until the user zooms or pans
    bool centrePending = false;
    float centreX = 0.0f, centreY = 0.0f; // map pixel to bring to the middle of the view

    StageView();
    ~StageView();
    StageView(const StageView &) = delete;
    StageView &operator=(const StageView &) = delete;
};

const char *layerName(LayerId id);
// The number a battle names in areas.png ("area": 2); 0 when it has none.
int battleAreaNumber(const CoreItem &b);
const char *kindName(ItemKind k);   // the English name: ids and JSON paths use it
const char *kindLabel(ItemKind k);  // the same in the Studio's language, for what the user reads
const char *kindPlural(ItemKind k); // "Actors": the Show on the map checkboxes

// The "mod" of an original stage: the key of one is "original:s330".
extern const char *const kOriginalMod;

// The most objects a stage can have before the Studio hides their markers at first (a map with more is a thicket of squares; the Scene tree turns them on).
extern const int kObjectsShownAtFirst;

// Reads the exported stage-v1 folder <dir> with coreStageFromOriginal; the view is read-only. Null and a reason in err when it cannot be loaded.
std::unique_ptr<StageView> openOriginalStageView(const std::string &name, const std::string &dir, std::string &err);

// Opens the patch <dir> (<mod dir>/stages/sNNN, "format": "stage-patch-v1") of the original stage `name` ("s330"): the exported original plus the patch's added items.
// Editable, but only the added items. Null and a reason in err when the file or the exported data cannot be read.
std::unique_ptr<StageView> openPatchStageView(const std::string &mod, const std::string &name, const std::string &dir, std::string &err);

// Applies the patch file's "patch" entries (actors, slots, objects: by "index") to the original items of the view; patchBase must hold the original first.
void applyPatchEntries(StageView &v);

// Writes the patch back to <v.dir>/stage.json: the file as it was read, with each "add" list replaced by the added items now in the view and the
// "patch" entries of actors, slots and objects rewritten: one {"index": n, <the members that differ from the original>} per changed original item (an entry that no longer differs goes). False with a reason in err.
bool savePatchFile(StageView &v, std::string &err);

// True when the item cannot be changed: any item of an original stage, and in a patch the original's items of the lists a patch cannot edit (spawns, events,
// battles; the original's actors, slots and objects can be edited: the changes are saved as "patch" entries). Every command that edits or moves an item asks this;
// the tools and the Inspector disable themselves with it.
bool itemLocked(const StageView &v, ItemRef r);
// True for an item of the original stage inside a patch view (edited or not).
bool itemIsOriginal(const StageView &v, ItemRef r);
// True when the item can be deleted: not in an original stage, and in a patch only the added items (the original's are never deleted by a patch from the Studio).
bool itemDeletable(const StageView &v, ItemRef r);
// True when the original item (an actor, slot or object of a patch view) differs from the original stage: the patch will hold a "patch" entry for it.
bool itemEditedByPatch(const StageView &v, ItemRef r);
// The text of an item (its members in file order, the id as "key") and the item back from it; the pair the snapshots of patchBase use.
std::string patchItemText(const CoreItem &it);
bool patchItemFromText(const std::string &text, CoreItem *out); // free the item with coreItemFree
// False for the lists a patch cannot add to (spawns and objects; battles are the areas plane): a place or a duplicate of those is refused in a patch.
bool kindAddable(const StageView &v, ItemKind k);
// An original battle zone of a patch: its rate and fights can change (battles.patch, by its area) but not its number or how many fights it has.
bool battleZoneFixed(const StageView &v, ItemRef r);
// A patch can add a zone only for a number the original's map already paints: the one after the stage's last (docs/stages.md section 10).
bool nextBattleAreaOnMap(const StageView &v);

// Reads <dir> with coreStageLoad and validates it. Null and a reason in err when the stage cannot be loaded.
std::unique_ptr<StageView> openStageView(const std::string &mod, const std::string &name, const std::string &dir,
                                         std::string &err);

// Reads the exported background.png of original stage `n` (truecolour) into `out`; false when the data does not have it.
bool stageReadOriginalBackground(int n, PngImage &out);
// Reads the exported floor.png of original stage `n` (indexed: a pixel's index is its floor value) into `out`; false when the data does not have it. Free with pngImageFree.
bool stageReadOriginalFloor(int n, PngImage &out);
// The same for floor1.png, the second floor (only the stages with two floors have one).
bool stageReadOriginalFloor1(int n, PngImage &out);
// The same for triggers.png (the slots' strips: a cell is direction << 5 | slot number).
bool stageReadOriginalTriggers(int n, PngImage &out);
// Composes the picture the map shows again after the stage's "backgroundParts" changed (and uploads it when the textures are up). Only edit commands call this.
void stageBackgroundChanged(StageView &v);

// Runs the validation again after the stage changed (an original stage is not validated: it is the game's own data) (an edit, an undo, a save); updates v.problems and v.errors.
void revalidateStage(StageView &v);

// Builds the textures of every layer. Needs the GL context; call it once, before the first draw.
void uploadStageTextures(StageView &v);

// The value of a plane at a map pixel; -1 when the plane is absent or the pixel is outside the map.
int planeValue(const StageView &v, LayerId layer, int x, int y);

int itemCount(const StageView &v, ItemKind k);
// One kind of thing, "kick tree", whatever the source: a point of "hiddenSpots.add" or an original stage's object of kind "hidden-spot".
bool isKickTreeObject(const CoreItem &item);
bool isKickTreeRef(const StageView &v, ItemRef r);
int kickTreeCount(const StageView &v);   // both sources
int plainObjectCount(const StageView &v); // the objects that are not kick trees
const char *itemKindLabel(const StageView &v, ItemRef r); // kindLabel, saying "kick tree" for an object that is one
const CoreItem *itemOf(const StageView &v, ItemRef r); // null when the reference is stale
CoreItem *itemOfMutable(StageView &v, ItemRef r);      // same, to change it; only edit commands call this
// Where slot `i` stands on the map as a rectangle (x1, y1 exclusive): its "area", or the box around its cells of triggers.png. False when it has neither.
bool slotRect(const StageView &v, int i, int *x0, int *y0, int *x1, int *y1);

// The middle of the item on the map, when it has a place there (a slot without "area" has none).
bool itemCentre(const StageView &v, ItemRef r, float *x, float *y);
// "<kind> <id>" for a tooltip, a list or the inspector's title. An actor or an event the export numbered ("actor-3") is named for what it is:
// the character's name (a mod's own id stays as it is), else the first words it says: "Leomon (actor-3)".
std::string itemTitle(const StageView &v, ItemRef r);
// The short name of an actor or an event that has no id of its own ("Leomon", "\"Hello...\""); empty when the item has an id a person chose or nothing names it.
// `withTalks` also looks at the first words of its talks (slower: the label on the map leaves it out).
std::string itemName(const StageView &v, ItemRef r, bool withTalks = true);
// The item a problem path such as "/slots/2/area/w" names; kind None when it names no item.
ItemRef itemFromPath(const char *path);

// The list an item kind lives in, to insert or remove entries; only edit commands call this.
CoreItemList *listOfMutable(StageView &v, ItemKind k);
// The pixels of a plane; null when the plane is absent.
const PngImage *planeOf(const StageView &v, LayerId layer);
// The pixels of a plane to paint on; null when the plane is absent. Only edit commands and brush tools call this.
PngImage *planeMutable(StageView &v, LayerId layer);
// Tells the view that the rectangle of a plane changed: the touched texture tiles are uploaded again. `settled` false
// (a stroke in progress) skips the slower work: the legend values and, for the areas, the battle boxes.
void stagePlaneChanged(StageView &v, LayerId layer, int x, int y, int w, int h, bool settled);
// Tells the view that the second floor was created or taken out: its texture is rebuilt. Only edit commands call this.
void stageFloor1Changed(StageView &v);
// Tells the view that the list of battles (or the "area" of one) changed: the boxes the map draws are computed again.
void stageBattlesChanged(StageView &v);
// An id for a new item: "<prefix>-N", the first N from the list's length + 1 that no item of the stage uses.
std::string uniqueItemId(const StageView &v, const char *prefix, ItemKind kind);
// True when another item of the stage (not `except`) has this id.
bool itemIdTaken(const StageView &v, const char *id, ItemRef except);

#endif
