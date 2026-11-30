// The commands that change a stage (see edit_history.h): moving, editing, inserting and removing an item, and painting
// a rectangle of a plane. Every tool and every Inspector field builds one of these and gives it to v.history.run.
#ifndef DW3_STUDIO_EDIT_COMMANDS_H
#define DW3_STUDIO_EDIT_COMMANDS_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "edit_history.h"
#include "stage_view.h"

// A CoreItem that owns its memory: copying it copies the id and the JSON. Commands keep their before/after in these.
struct ItemBox {
    CoreItem item;
    ItemBox();
    explicit ItemBox(const CoreItem &from);
    ItemBox(const ItemBox &o);
    ItemBox &operator=(const ItemBox &o);
    ~ItemBox();
};

// Changes of the members an item keeps as JSON (CoreItem::rest): set one, or take it out.
void itemSetRestNumber(CoreItem &it, const char *key, double value);
void itemSetRestString(CoreItem &it, const char *key, const char *value);
void itemRemoveRest(CoreItem &it, const char *key);
// Sets a member to the value written as JSON text ("[...]", "{...}", a number...); a text that does not parse changes nothing.
void itemSetRestJson(CoreItem &it, const char *key, const std::string &json);

// The stage's own note ("about", free text the game ignores): in a mod stage a member of the stage file, in a patch a member of the patch file.
// Empty takes it out. Null when the stage is read-only or the text is the same.
std::string stageAbout(const StageView &v);
std::unique_ptr<EditCommand> makeSetStageAboutCommand(const StageView &v, const std::string &text);
// The item's note ("about": free text for people, the game ignores it); empty when it has none.
std::string itemAbout(const CoreItem &item);
// Several commands that are one user action: applied in order, taken back in reverse (one Ctrl+Z).
std::unique_ptr<EditCommand> makeCompoundCommand(std::vector<std::unique_ptr<EditCommand>> parts, const std::string &label);

// Moves the item to (x, y). Null when the reference is stale or the item has no x and y.
std::unique_ptr<EditCommand> makeMoveItemCommand(const StageView &v, ItemRef item, int x, int y);

// Replaces the item by a copy that `change` has modified. Null when the reference is stale.
std::unique_ptr<EditCommand> makeEditItemCommand(const StageView &v, ItemRef item, const std::string &label,
                                                 const std::function<void(CoreItem &)> &change);

// Appends a copy of `item` to the list of `kind`, and selects it. Undo removes it.
std::unique_ptr<EditCommand> makeInsertItemCommand(const StageView &v, ItemKind kind, const CoreItem &item, const std::string &label);

// Puts an original item of a patch view (edited by the patch) back as the original stage has it: one undo step. Null when it is not edited.
std::unique_ptr<EditCommand> makeRevertItemCommand(const StageView &v, ItemRef item);

// Removes the item (and clears the selection). Undo puts it back at the same place. Null when the reference is stale or the item cannot be deleted (itemDeletable: the original's items in a patch stay).
// Deleting a slot also rewrites triggers.png (its cells become 0, the cells of later slots name the slot before) and
// deleting a battle rewrites areas.png and the "area" of the later battles the same way; undo restores all of it.
std::unique_ptr<EditCommand> makeDeleteItemCommand(const StageView &v, ItemRef item);

// A copy of the item (spawn, slot, actor, event or battle) with a new unique id, 16 px down and right of the original
// (a battle takes the next area number), appended to its list and selected. Null when the reference is stale.
std::unique_ptr<EditCommand> makeDuplicateItemCommand(const StageView &v, ItemRef item);

// A battle of an entry of "battles": {"encounter": number or "<mod>:<name>", "stage": n, "music": n}, as parseBattle (shim/stage_mods.c) reads it.
struct BattleSlot {
    std::string encounter; // a whole number or "<mod>:<name>"
    int stage = 1;
    int music = static_cast<int>(CORE_BATTLE_MUSIC); // the ordinary battle theme: 0 names no sound bank and stops the game
};
// A patch adds the next battle zone (battles.add) when the original's map paints its number (nextBattleAreaOnMap): safe defaults, the first fight of the stage copied. Null when it cannot.
std::unique_ptr<EditCommand> makeAddBattleZoneCommand(const StageView &v);
std::vector<BattleSlot> battleSlots(const CoreItem &battle); // empty when "slots" is not a list
void battleSetSlots(CoreItem &battle, const std::vector<BattleSlot> &slots); // writes "slots" as that list of objects

// The prize table of the stage's hidden spots ("hiddenSpots": {"prize": {"common": [...], "rare": [...]}}), shared by every spot: one row is a result as
// parseCatchOne (shim/stage_mods.c) reads it. `table` is 0 for "common", 1 for "rare".
struct PrizeRow {
    enum Kind { Encounter, Item, Nothing } kind = Encounter;
    std::string encounter; // Encounter: a whole number or "<mod>:<name>"
    int stage = 1, music = static_cast<int>(CORE_BATTLE_MUSIC); // music: the ordinary battle theme (0 stops the game)
    std::string item;      // Item: a whole number, "dw3:item/<id>" or "<mod>:<key>"
    int weight = 1;        // its share of the list (1 to 1000)
    bool hasWeight = false; // the file wrote "weight"
};
// The rows of a table; false when the table holds something the Studio cannot edit as rows (a member that is not a result), so the Inspector shows it read-only.
bool spotPrizes(const StageView &v, int table, std::vector<PrizeRow> &rows);
// Replaces the table by `rows` (an empty "rare" leaves the member out). Makes the "hiddenSpots" section when the stage has none. Null when the table is the same or the view is read-only.
std::unique_ptr<EditCommand> makeSetSpotPrizesCommand(const StageView &v, int table, const std::vector<PrizeRow> &rows);

// Moves the slot's area on the map so that its top left corner is at (x, y). Null when it has no area.
std::unique_ptr<EditCommand> makeMoveAreaCommand(const StageView &v, ItemRef slot, int x, int y);

// Sets the "stage" a slot leads to: a whole number (a stage of the game) or "<mod>:<name>"; empty takes it out.
std::unique_ptr<EditCommand> makeSetTargetCommand(const StageView &v, ItemRef slot, const std::string &text);

// What the placing tools do: a new spawn or actor at (x, y) with an auto id and a default direction, and a new exit
// (a slot with an area and no target yet). Each is selected after it is placed.
std::unique_ptr<EditCommand> makePlaceItemCommand(const StageView &v, ItemKind kind, int x, int y);
// The same for any kind of slot (the place flow, places.h): `id` is a free id (uniqueItemId), `setup` fills what makes the kind.
std::unique_ptr<EditCommand> makeDrawSlotCommand(const StageView &v, const std::string &id, const std::string &label, int x, int y, int w, int h,
                                                 const std::function<void(CoreItem &)> &setup);
std::unique_ptr<EditCommand> makeDrawExitCommand(const StageView &v, int x, int y, int w, int h);

// Paints the rectangle (clipped to the plane) with one value. Null when the plane is absent or nothing would change.
std::unique_ptr<EditCommand> makePaintRectCommand(const StageView &v, LayerId layer, int x, int y, int w, int h, int value);

// The paint of a stroke of the areas plane. When it paints the number that is one past the last battle entry ("+ new
// area"), the same command also appends the entry (auto id "area-N", rate 3, the first battle of the first entry or encounter 1)
// so the stage stays valid. Otherwise `paint` itself. Null when `paint` is null.
std::unique_ptr<EditCommand> makePaintAreaCommand(const StageView &v, std::unique_ptr<EditCommand> paint, int value);

// The stage's "backgroundParts" (ADR-021, docs/stages.md section 13): a part {"stage": N, "from": [x, y, w, h], "to": [x, y]} appended at the end of the list (drawn last), or the part
// at `index` taken out (the member goes when the list is empty). The picture the map shows is composed again. Null on a read-only stage or a patch, a stale index or a list that is not a list.
std::unique_ptr<EditCommand> makeAddBackgroundPartCommand(const StageView &v, int stage, int fx, int fy, int fw, int fh, int tx, int ty);
std::unique_ptr<EditCommand> makeRemoveBackgroundPartCommand(const StageView &v, int index);

// Sets the stage file's member `key` to the JSON text (it goes when the text is empty) as one edit; undo puts the old value back. Null on a read-only stage or a patch.
// The Studio's records ("pieces") are written this way.
std::unique_ptr<EditCommand> makeSetStageMemberCommand(const StageView &v, const char *key, const std::string &json, const std::string &label);

// Puts the file `name` (a mask PNG of a background part) into the stage's in-memory files (CoreStage.files: coreStageSave writes it, and takes out the "piece-*.png" it no longer holds), or
// takes it out when `bytes` is empty; undo puts the old bytes back. Null on a read-only stage or a patch, or when nothing changes.
std::unique_ptr<EditCommand> makeSetStageFileCommand(const StageView &v, const std::string &name, const std::vector<uint8_t> &bytes, const std::string &label);

// One background part to write: the members of an entry of "backgroundParts" ("repeat" only when rx or ry is above 1).
struct BgPartSpec {
    int stage = 0, fx = 0, fy = 0, fw = 0, fh = 0, tx = 0, ty = 0, rx = 1, ry = 1;
    std::string mask; // a file of the stage's folder (a stage file, below) or ""; written as "mask"
    std::string material; // "<mod>:<name>" (W16c): the source is the mod's material, not an original stage (`stage` is 0); written as "material" with its "from"
};
// Rewrites "backgroundParts" as ONE edit: takes out the entries at the indices of `drop` (ascending, of the list as it is) and appends `added` (drawn last). The member goes when the
// list ends empty. Null on a read-only stage or a patch, a list that is not a list, a stale index, or when nothing changes.
std::unique_ptr<EditCommand> makeBackgroundPartsCommand(const StageView &v, const std::vector<int> &drop, const std::vector<BgPartSpec> &added, const std::string &label);

// Rewrites "backgroundParts" as ONE edit, each entry listed in `replace` (index of the list as it is) taking out and its specs written IN ITS PLACE (none: the entry just goes), so the drawing
// order of everything else stays. Null on a read-only stage or a patch, a list that is not a list, a stale index, or when nothing changes.
std::unique_ptr<EditCommand> makeBackgroundPartsSpliceCommand(const StageView &v, const std::map<int, std::vector<BgPartSpec>> &replace, const std::string &label);

// Gives a stage that has no second floor an all-0 floor1.png the size of its floor (palette of the floor); undo takes it out again. Null on a read-only stage or a patch, when the stage
// already has one, or when it has no floor.
std::unique_ptr<EditCommand> makeAddFloor1Command(const StageView &v, const std::string &label);

// A command for pixels a stroke already painted: `before` and `after` hold w * h values of the rectangle.
std::unique_ptr<EditCommand> makePaintBufferCommand(LayerId layer, int x, int y, int w, int h, std::vector<uint8_t> before,
                                                    std::vector<uint8_t> after, const std::string &label);

#endif
