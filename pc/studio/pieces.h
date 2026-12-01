// The piece library (W8b, ADR-021 section 3): pieces and object variants a modder places on a mod stage from the Pieces palette.
//
// A piece is what a map needs to look AND play right in one unit (docs/modding/map-rules.md, rule 7.1: the picture and the floor always match):
//   - art by reference: a rectangle of an original stage's background ("backgroundParts" of the stage; the mod keeps only the numbers, the pixels come
//     from the player's own disc when the game loads the stage);
//   - the floor cells under it: a piece whose art is a region of an original stage ("floorFromArt") stamps the EXACT floor.png / floor1.png cells under that region, read from the
//     player's own export when it is placed (ADR-021 amendment 1: the collision travels with the art); the piece file keeps the region, never the cells. Pieces with no such region hold
//     numbers (a rectangle and a value, a polygon and a value) that are stamped as they are, generated from the dimensions of map-rules.md;
//   - the slots it needs (drop, climb pairs, an exit door) as areas of the stage's slot list (the trigger strips: stage-v2 slots carry an "area", so the
//     mod's triggers.png is not needed);
//   - objects of an original's sheet (object "sheet": N) and hidden spots (kick trees).
// Placing one is ONE undoable edit; removing one is one too.
#ifndef DW3_STUDIO_PIECES_H
#define DW3_STUDIO_PIECES_H

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "edit_commands.h"
#include "edit_history.h"
#include "stage_view.h"

struct PRect {
    int x = 0, y = 0, w = 0, h = 0;
};

// One stamp of the floor: a rectangle or a polygon (corner points) set to a floor value (docs/modding/map-rules.md section 1 for the values).
struct PieceStamp {
    bool isPoly = false;
    PRect r;
    std::vector<std::pair<int, int>> poly;
    int value = 0;
    // A stretched piece's floor (W15d) is worked out cell by cell: its stamps are row runs [y, x0, x1) (piece coordinates) of one value. Never written to pieces-v1.
    bool isRuns = false;
    std::vector<std::array<int, 3>> runs;
};

// A slot of the piece, in the piece's own coordinates: the rectangle is its trigger strip (the slot's "area").
struct PieceSlot {
    std::string name; // "drop", "down", "up", "door": the end of the slot's id
    std::string type; // "drop", "climb-up", "climb-down" or "exit"
    bool hasArg = false;
    int arg = 0;
    PRect rect;
    int facing = -1; // 0-7; -1 any
    // An exit (a door) carries where it leads: its destination point and the way the player faces there ("to": [x, y, dir]); the stage it leads to is "arg".
    bool hasDest = false;
    int destX = 0, destY = 0, destDir = 0;
    // The other numeric members of the original slot a capture keeps (an exit's hideAnim, place, placeArg...), as written.
    std::vector<std::pair<std::string, int>> extra;
};

// An object of an original stage's sheet, at an offset from the piece's anchor.
struct PieceObject {
    int sheet = 0, frame = 0, dx = 0, dy = 0;
    int depth = 4, margin = 100;
    // What a captured object also keeps of the original: its y-sort offset, its palette animation and its animation number (0 = none).
    // sortY is an OFFSET from the piece's origin (the object is drawn sorted at origin y + sortY, the foot line); hasSortY false: the game draws it by its own y.
    int sortY = 0, anim = 0, cycleFirst = 0, cycleLast = 0, cycleDelay = 0;
    bool hasCycle = false, hasSortY = false;
};

// A character of the original that stood inside a captured region: where it stood (relative to the piece's origin), the way it faced and everything else it had (kind, look, conditions,
// talks...) as the JSON text of its members. Talks and events keep the REFERENCES of the original (text entries, story flags): they are copied as they are, see pieceCapture.
struct PieceActor {
    int dx = 0, dy = 0;
    bool hasDir = false;
    int dir = 0;
    std::string rest; // a JSON object
};

// One row run of a pixel mask: the pixels [x0, x1) of row y (art coordinates).
struct MaskRun {
    int y = 0, x0 = 0, x1 = 0;
};

// The stretch of a piece of stairs, ladders, bridges or drops (W15d): where its repeatable middle segment is, in art coordinates. The middle segment is the strip between the line through
// (fx, fy) and the line through (fx + sx, fy + sy), both at right angles to the step (sx, sy): a vertical step (0, h) is a band of h rows, a horizontal (w, 0) one of w columns, anything else
// a diagonal strip. Stretching to N repeats the strip N times, each copy moved by the step; what lies after it moves by (N - 1) steps. Our own numbers, never pixels.
struct PieceStretch {
    bool on = false;
    int sx = 0, sy = 0, fx = 0, fy = 0;
};

// One part of a piece's picture when it is not just "art" (a stretched piece, W15d): a rectangle of the original's background drawn at (dx, dy) from the piece's origin, repeated rx x ry
// times side by side, with its own cut-out (w * h bytes, 1 = drawn; empty = the whole rectangle).
struct ArtPart {
    PRect from;
    int dx = 0, dy = 0, rx = 1, ry = 1;
    std::vector<uint8_t> mask;
};

struct PieceDef {
    std::string id, name, about;
    std::string category; // drops, ladders, stairs, bridges, buildings, props
    bool builtin = false;
    bool hasArt = false;
    int artStage = 0; // the original stage whose background is the art
    PRect art;        // the rectangle of that background; it is also the piece's own origin: every other coordinate is relative to its top left
    // The cut-out of the art (W15): the piece is only what lies inside the "add" polygons and outside the "subtract" ones (corner points in art coordinates, even-odd, a pixel is
    // inside when its centre is). Our own numbers, never pixels: placing the piece rasterizes them into the indexed PNG mask the engine reads. Empty: the whole rectangle.
    std::vector<std::vector<std::pair<int, int>>> maskAdd, maskSub;
    // The same cut-out as pixels, for a selection made with a brush or a magic wand (W15b): row runs, "rows": [[y, x0, x1], ...] with x1 not included. Drawn together with the "add" polygons
    // (minus the "subtract" ones). Our own numbers, never the pixels of the game.
    std::vector<MaskRun> maskRows;
    bool hasMask() const { return !maskAdd.empty() || !maskRows.empty(); }
    std::vector<PieceStamp> floor;
    // W10a, "collision travels with the art" (ADR-021 am. 1): the piece's floor is the exact cells of floor.png and floor1.png under its art (and its cut-out), read from the player's own export
    // when the piece is placed. The piece file keeps only this flag ("floorFromArt": true), never the cells. `floor` (generated stamps) can still add to it.
    bool floorFromArt = false;
    std::vector<PieceStamp> floor1; // the second floor's stamps: only ever filled in memory by pieceResolveFloor, never read from or written to pieces-v1
    std::vector<PieceSlot> slots;
    std::vector<PieceObject> objects;
    std::vector<std::pair<int, int>> hiddenSpots; // kick trees, at an offset from the anchor
    std::vector<PieceActor> actors;               // characters of the original that stood inside a captured region
    PieceStretch stretch;                         // W15d: a piece of stairs, ladders, bridges or drops the modder can make longer or shorter on the map
    std::vector<ArtPart> artParts;                // set only on a piece stretched by pieceStretched(): the picture in as many parts as it needs (art stays the origin)
};

// Whether a piece of this category can declare a stretch (stairs, ladders, bridges, drops: props, buildings and decals never).
bool pieceStretchAllowed(const std::string &category);
// The most segments a stretched piece takes.
int pieceStretchMax();
// The piece as it stands when its middle segment is repeated n times (n from 1: 1 is the piece itself): the picture cut into the start, the middle copies and the end with the cut-out of each,
// the floor rebuilt cell by cell, a climb strip that touches the middle made longer by (n - 1) steps, and everything that lies after the middle (a door, a drop, an object, a kick tree, a
// character) moved by (n - 1) steps. A piece with no stretch, or n of 1, comes back as it is.
PieceDef pieceStretched(const PieceDef &p, int n);
// The picture of a piece as parts (a plain piece: one part, its art).
std::vector<ArtPart> pieceArtParts(const PieceDef &p);

// "movement" (drops, ladders, stairs, bridges), "buildings" or "props" (props and decals): the palette's filter chips.
const char *pieceGroup(const PieceDef &p);
// The box around everything the piece draws or changes, relative to the origin: the art rectangle, the stamps, the strips, the objects.
PRect pieceBounds(const PieceDef &p);
// The box of the piece stretched to n segments.
PRect pieceBoundsStretched(const PieceDef &p, int n);

// The mask of the piece as one byte per art pixel (w * h, row by row): 1 = the piece draws it, 0 = the picture under it stays. All 1 when the piece has no mask.
std::vector<uint8_t> pieceMaskPixels(const PieceDef &p);
// The same as the indexed PNG the engine reads as a part's "mask" (index 0 = transparent, 1 = drawn); empty when the piece has no art or no mask.
std::vector<uint8_t> pieceMaskPng(const PieceDef &p);
// The file name of the mask of a placed piece: "piece-<record id>.png" in the stage's folder.
std::string pieceMaskFileName(const std::string &recordId);

// pieces-v1: {"format": "pieces-v1", "pieces": [{id, name?, about?, category, art: {stage, rect, mask?: {add: [poly...], subtract?: [poly...]}}, floor: [{rect|poly, value}], slots: [...], objects: [...], hiddenSpots: [[dx, dy]]}]}.
bool piecesParse(const std::string &text, std::vector<PieceDef> &out, std::string &err);
std::string piecesToJson(const std::vector<PieceDef> &list);

// The piece as it is placed: a piece with "floorFromArt" gets the exact floor.png cells (into `floor`, as row runs) and floor1.png cells (into `floor1`) of the original stage under its art and
// inside its cut-out, read from the player's export; any other piece comes back as it is. False with a reason when the export does not have the stage's floor.
bool pieceResolveFloor(const PieceDef &p, PieceDef &out, std::string &why);

// The starter catalogue (studio/pieces_builtin.inc) then the modder's own pieces (<user folder>/studio-pieces.json), read once; reloaded on request.
const std::vector<PieceDef> &pieceCatalogue();
void pieceCatalogueReload();
const PieceDef *pieceFind(const std::string &id);
// The text of a piece in the Studio's language (the starter pieces are translated; the modder's own show as they wrote them).
std::string pieceName(const PieceDef &p);
std::string pieceAbout(const PieceDef &p);
// The name of the catalogue piece whose picture is frame `frame` of the sheet of stage `sheet` (a stage object that matches a piece reads as that piece: "Launch tower"); the starter
// pieces come first. "" when no piece uses that sheet and frame.
std::string pieceNameForObject(int sheet, int frame);
// Where the modder's own pieces are kept; empty when the user folder is unknown.
std::string pieceUserFile();

// "Save as piece": a piece from a region of an ORIGINAL stage: the art is the region of its background; the slots inside the region (drop, climb up/down, exit
// strips of its triggers plane) come with their type, arg and direction, and the floor is the original's own (floorFromArt: the cells are read from the player's export when the piece is placed). False with a reason when the view is not an original stage or the region is empty.
bool pieceFromOriginal(const StageView &orig, const PRect &region, const std::string &name, const std::string &category, PieceDef &out, std::string &why);
// One climb, drop or door slot of an original stage as the piece capture sees it: its type name, its "arg" (hasArg), its trigger strip on the MAP (not piece coordinates) and the way the strip faces (-1 any).
struct OriginalSlot {
    std::string type;
    bool hasArg = false;
    int arg = 0;
    PRect rect;
    int facing = -1;
};
// The slots whose strip lies wholly inside `region` as the piece's slots (strips relative to the region's top left): drops and doors are named drop / door, a climb-down pairs with the nearest
// climb-up of the same arg below it ("down" / "up"). A non-exit slot with no arg is skipped. pieceFromOriginal and the "Found in the game" scan (pieces_found.h) share it.
std::vector<PieceSlot> pieceSlotsInRegion(const std::vector<OriginalSlot> &slots, const PRect &region);
// Adds the piece to the modder's own file (replacing one with the same id) and to the catalogue. False with a reason when the file cannot be written.
bool pieceSaveUser(const PieceDef &p, std::string &why);
// W15g: delete / rename one of the modder's own pieces (Mine). The starter pieces refuse (false with a reason). Placed copies stay on their stages: their records keep working from the
// record alone (pieceRecordDef is then null), see pieceRecordWarnings.
bool pieceDeleteUser(const std::string &id, std::string &why);
bool pieceRenameUser(const std::string &id, const std::string &name, std::string &why);
// How many placed copies of a piece there are: in the open stage (from memory, so unsaved ones count) and in the "pieces" records of the stages of the mods (from disk, the open stage left out).
struct PieceUse {
    int inOpen = 0, inOthers = 0;
    std::vector<std::string> stages; // "<mod>:<stage>" of the other stages that hold copies
};
PieceUse pieceUserUse(const std::string &id, const StageView *open);
// An id for the piece: the name in lower case with - for the spaces, unique in the catalogue.
std::string pieceMakeId(const std::string &name);

// Placing: the piece's origin goes to (x, y) of the map (moved to fit the map). ONE edit: the background part, the floor cells, the slots, the objects and the hidden
// spots. Null with a reason in why when it cannot go: a read-only stage or a patch, a map with no floor, a piece bigger than the map.
std::unique_ptr<EditCommand> makePlacePieceCommand(const StageView &v, const PieceDef &p, int x, int y, std::string &why);
// Where the piece will stand when placed at (x, y): the same fit as makePlacePieceCommand (the origin of the piece on the map).
void pieceFitOrigin(const StageView &v, const PieceDef &p, int x, int y, int *ox, int *oy);

// "Edit cut-out..." / "Save as piece" (W15b, pieces_select.h): a piece from a PIXEL selection of an original stage's background, with what stood inside it. See pieceCapture there.

// ---- placed pieces: the records of "pieces" (W13) ----
//
// A placed piece is a RECORD of the stage's "pieces" list, written by the Studio next to what the piece baked (the game reads only the baked output and ignores the record):
//   {"id": "stairs-48-1", "piece": "stairs-48", "at": [x, y], "bounds": [x, y, w, h],
//    "part": {"stage": 375, "from": [x, y, w, h], "to": [x, y]},           the background part it added (absent for a piece with no art)
//    "slots": ["stairs-48-up-1"], "objects": ["palm-1"], "actors": ["gym-actor-1"], "hiddenSpots": [[x, y]],   exactly the items it added, by id (kick trees by place)
//    "floor": {"rect": [x, y, w, h], "stamp": "RLE", "before": "RLE"}}     the floor window it stamped: the value of every stamped cell ("-" = not stamped) and what the cells held before
//    "floor1": {...the same, for floor1.png}, "copiedFloor": true            the floor cells came from the original's floor.png / floor1.png under the part(s) (W10a)
// An RLE is "value*count" tokens separated by spaces over the window row by row (w * h cells). Removing the record takes back ONLY what it generated: the part, the listed slots and
// objects and spots, and every stamped cell that still holds its stamp goes back to its `before` value (a cell somebody painted since stays). It never depends on the catalogue.
struct PieceRecord {
    std::string id, piece;
    int x = 0, y = 0; // the origin the piece stands at ("at")
    PRect bounds;     // the box around everything it generated, on the map
    bool hasPart = false;
    BgPartSpec part; // its "mask" is the file the placement wrote (piece-<id>.png); "" for a piece with none
    // A stretched piece (W15d) has more than one part: `part` is the first, these are the rest in drawing order (a middle segment with its "repeat", the end...). stretch is the number of
    // middle segments (0: the piece is not stretchable); it is the source of truth for the length, the parts are what it generated.
    std::vector<BgPartSpec> more;
    int stretch = 0;
    std::vector<std::string> slots, objects, actors;
    std::vector<std::pair<int, int>> spots;
    bool hasFloor = false;
    PRect win;
    std::string stamp, before; // RLE
    // The second floor window the piece stamped (floor1.png), the same shape as the floor's: {"floor1": {"rect", "stamp", "before"}}.
    bool hasFloor1 = false;
    PRect win1;
    std::string stamp1, before1;
    // The piece's floor was copied from the original's (the art's regions are `part` and `more`): {"copiedFloor": true}. The Studio can warn about it when the mod is published.
    bool copiedFloor = false;
};
// The well formed records in list order (a malformed entry is skipped: the stage validator names it).
std::vector<PieceRecord> pieceRecords(const StageView &v);
// The record with this id; null when none.
const PieceRecord *pieceRecordFind(const std::vector<PieceRecord> &list, const std::string &id);
// The catalogue piece of the record (null when its id is not in the catalogue: the record still moves and removes), and the words the UI shows for it.
const PieceDef *pieceRecordDef(const PieceRecord &r);
std::string pieceRecordTitle(const PieceRecord &r);
// The topmost record (the last placed) whose box holds the map point; its id, or "" when none.
std::string pieceRecordAt(const StageView &v, int mx, int my);
// True when this background part is the art of a placed piece (the texture brush leaves those alone).
bool pieceOwnsPart(const StageView &v, const CoreBackgroundPart &q);
// A click of the Select tool on the map point (mx, my): picks the placed piece there unless a map item (`hit`) is under the cursor. An item the piece itself generated (its slots and objects:
// the strips cover most of it) counts as the piece. Sets v.pieceSelected and v.pieceSelId (and clears v.selected) and returns true when a piece was picked; false clears it.
bool pieceSelectAt(StageView &v, int mx, int my, ItemRef hit);
// Selects the record by id (the Scene tree's row).
void pieceSelectRecord(StageView &v, const std::string &id);
// The selected piece: its list index (-1 when none, or when the record is gone) and a copy of it.
int pieceSelection(const StageView &v, PieceRecord *out);
// Removes the record `id` and everything it generated as ONE edit (the Inspector's button, Delete, the context menu and the Scene tree all run this).
std::unique_ptr<EditCommand> makeRemovePieceCommand(const StageView &v, const std::string &id, std::string &why);
// Moves the record and everything it generated by (dx, dy) as ONE edit (the delta is cut so the piece stays on the map); null with a reason when it cannot move or does not move.
std::unique_ptr<EditCommand> makeMovePieceCommand(const StageView &v, const std::string &id, int dx, int dy, std::string &why);
// The length of a placed stretchable piece (W15d): rebuilds everything it generated for n middle segments as ONE edit (the picture parts with their cut-outs, the floor, the climb strips; a
// door, a drop, an object or a character is moved, never copied). Null with a reason when the piece cannot stretch, n is out of range, it does not fit the map, or the length does not change.
std::unique_ptr<EditCommand> makeStretchPieceCommand(const StageView &v, const std::string &id, int n, std::string &why);
// The resize handle of a placed piece on the map: the point (map pixels) at the end of its bounds along the step, and the step. False when the piece cannot stretch.
bool pieceStretchHandle(const StageView &v, const PieceRecord &r, int *hx, int *hy, int *sx, int *sy);
// Stretches the selected piece to n segments as one undoable edit. False with a reason when there is none or it cannot.
bool pieceStretchSelected(StageView &v, int n, std::string &why);
// Removes / moves the selected piece as one undoable edit. False with a reason in why when there is none.
bool pieceRemoveSelected(StageView &v, std::string &why);
bool pieceMoveSelected(StageView &v, int dx, int dy, std::string &why);
// What the validator adds on top of the core's check of the list: the records whose piece is not in the catalogue (path, message). A warning: the record still works.
void pieceRecordWarnings(const StageView &v, std::vector<std::pair<std::string, std::string>> &out);

// ---- objects of the originals ----

// One way an original stage uses an object frame: what an object of its stage.json says (frame, depth, margin, animation). Placing one gives the mod stage an object
// with "sheet": <stage> and those members.
struct ObjectVariant {
    int stage = 0;
    int frame = 0, depth = 4, margin = 100, anim = 0;
    int cycle = 0, cycleFirst = 0, cycleLast = 0, cycleDelay = 0;
    bool hasSortY = false; // the original draws it y-sorted at "sortY": its offset from the object's own y (W10a), so a placed copy is sorted against the player the same way
    int sortOff = 0;
    int uses = 0; // how many objects of the stage are this
    std::vector<std::pair<int, int>> at; // where the stage uses it (the objects' x, y): the footprint is measured there
    int frames() const { return cycle == 1 && cycleLast >= cycleFirst ? cycleLast - cycleFirst + 1 : 1; }
    bool animated() const { return frames() > 1; }
};
// The variants of an original stage, most used first (kick trees and objects the game draws from the field's common sheet are left out); empty when its data is not exported.
const std::vector<ObjectVariant> &objectVariants(int stage);
// W10b: the collision an object frame had in its own stage: the closed (0) cells of that stage's floor.png under the object's lower part (its "base": from kObjectBaseUp px above to kObjectBaseDown px under the sort line when the game y-sorts the object, else its point) that lie under a pixel the frame draws, as row runs [dy, dx0, dx1) from the object's point. Measured from the player's own export (never stored in a
// repo or a mod file) at the first use, once per variant and Studio run; the variant's instance with the median count of closed cells stands for it. ok is false when the stage's floor or sheet
// is not exported; an object with no closed base (a flat decal, an object over open ground) has ok true and no cells.
constexpr int kObjectBaseUp = 40, kObjectBaseDown = 8;
struct ObjectFootprint {
    bool ok = false;
    int cells = 0;
    std::vector<std::array<int, 3>> runs;
};
const ObjectFootprint &objectFootprint(const ObjectVariant &o);
// Every original stage that has objects in the export, ascending (the browse-all grid of the Assets dock), with the cached variants of objectVariants().
const std::vector<int> &objectStagesWithData();
// Places the object with its sheet reference and sort offset; on a mod stage (never a patch) also copies its footprint into the floor as ONE undoable edit: a piece-like record
// ("object-s<stage>-f<frame>") that Remove undoes cell by cell like any piece. An object with no footprint is just the object.
std::unique_ptr<EditCommand> makePlaceObjectCommand(const StageView &v, const ObjectVariant &o, int x, int y, std::string &why);

#endif
