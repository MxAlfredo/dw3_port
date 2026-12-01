// The headless proof of the edit path; see smoke_edit.h.
#include "smoke_edit.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <sstream>

#include "edit_commands.h"
#include "catalogue.h"
#include "kick_tree.h"
#include "i18n.h"
#include "pieces.h"
#include "places.h"
#include "stage_browser.h"
#include "test_profile.h"

namespace {

ItemRef findItem(const StageView &v, const std::string &id) {
    const ItemKind kinds[] = {ItemKind::Spawn, ItemKind::Slot, ItemKind::Actor, ItemKind::Event};
    for (ItemKind k : kinds)
        for (int i = 0; i < itemCount(v, k); i++) {
            ItemRef r{k, i};
            const CoreItem *it = itemOf(v, r);
            if (it != nullptr && it->id != nullptr && id == it->id && it->hasX && it->hasY) return r;
        }
    return ItemRef();
}

bool at(const StageView &v, ItemRef r, int x, int y) {
    const CoreItem *it = itemOf(v, r);
    return it != nullptr && it->x == x && it->y == y;
}

// The item's position in the stage.json on disk; false when the stage does not load or the item is not there.
bool positionOnDisk(const StageView &v, ItemRef r, int *x, int *y, std::string &err) {
    CoreStage fresh;
    coreStageInit(&fresh);
    char why[256] = "";
    if (coreStageLoad(&fresh, v.dir.c_str(), why, sizeof why) != 0) {
        err = std::string("reload failed: ") + why;
        coreStageFree(&fresh);
        return false;
    }
    const CoreItemList &list = r.kind == ItemKind::Spawn ? fresh.spawns : r.kind == ItemKind::Slot ? fresh.slots
                             : r.kind == ItemKind::Actor ? fresh.actors : fresh.events;
    bool found = r.index < list.n && list.v[r.index].hasX && list.v[r.index].hasY;
    if (found) {
        *x = list.v[r.index].x;
        *y = list.v[r.index].y;
    } else {
        err = "the saved stage has lost the item";
    }
    coreStageFree(&fresh);
    return found;
}

} // namespace

bool runMoveTest(StageView &v, const std::string &id, int dx, int dy, std::string &err) {
    ItemRef r = findItem(v, id);
    if (r.kind == ItemKind::None) {
        err = "no item with x and y is named " + id;
        return false;
    }
    int x0 = itemOf(v, r)->x, y0 = itemOf(v, r)->y, x1 = x0 + dx, y1 = y0 + dy;
    if (v.history.dirty()) { err = "a freshly opened stage is dirty"; return false; }

    std::unique_ptr<EditCommand> move = makeMoveItemCommand(v, r, x1, y1);
    if (move == nullptr) { err = "the move command could not be made"; return false; }
    v.history.run(v, std::move(move));
    if (!at(v, r, x1, y1) || !v.history.dirty() || !v.history.canUndo()) { err = "the move did not apply"; return false; }
    v.history.undo(v);
    if (!at(v, r, x0, y0) || v.history.dirty() || !v.history.canRedo()) { err = "undo did not restore the position"; return false; }
    v.history.redo(v);
    if (!at(v, r, x1, y1) || !v.history.dirty()) { err = "redo did not move again"; return false; }

    { // the stage's note: undoable, and saved with the stage
        const std::string before = stageAbout(v);
        std::unique_ptr<EditCommand> note = makeSetStageAboutCommand(v, "A note about this stage.");
        if (note == nullptr) { err = "the stage note command could not be made"; return false; }
        v.history.run(v, std::move(note));
        if (stageAbout(v) != "A note about this stage.") { err = "the stage note did not apply"; return false; }
        v.history.undo(v);
        if (stageAbout(v) != before) { err = "undo did not restore the stage note"; return false; }
        v.history.redo(v);
        if (stageAbout(v) != "A note about this stage.") { err = "redo did not set the stage note"; return false; }
    }

    char why[256] = "";
    if (coreStageSave(&v.stage, v.dir.c_str(), why, sizeof why) != 0) { err = std::string("save failed: ") + why; return false; }
    v.history.markClean();
    revalidateStage(v);
    {
        std::ifstream in(v.dir + "/stage.json");
        std::stringstream ss;
        ss << in.rdbuf();
        if (ss.str().find("\"about\": \"A note about this stage.\"") == std::string::npos) { err = "the saved stage.json has no stage note"; return false; }
    }
    std::printf("studio: edit %s moved, undo ok, redo ok, stage note ok, saved\n", id.c_str());

    int sx = 0, sy = 0;
    if (!positionOnDisk(v, r, &sx, &sy, err)) return false;
    if (sx != x1 || sy != y1) {
        err = "the saved position is " + std::to_string(sx) + "," + std::to_string(sy) + ", expected " + std::to_string(x1) + "," + std::to_string(y1);
        return false;
    }
    std::printf("studio: reload ok\n");
    return true;
}

namespace {

struct Block {
    int x = 0, y = 0;
};

// The first block of size x size, aligned to 8 px, where the floor is open everywhere (not 0), the plane `layer` holds
// something else than `value`, and that does not touch the block `avoid` (also size x size; pass -1 for none).
bool findBlock(const StageView &v, LayerId layer, int value, int size, const Block &avoid, Block *out) {
    for (int y = 0; y + size <= v.mapH; y += 8) {
        for (int x = 0; x + size <= v.mapW; x += 8) {
            if (avoid.x >= 0 && x < avoid.x + size && avoid.x < x + size && y < avoid.y + size && avoid.y < y + size) continue;
            bool ok = true;
            for (int yy = y; yy < y + size && ok; yy++)
                for (int xx = x; xx < x + size && ok; xx++) ok = planeValue(v, LAYER_FLOOR, xx, yy) > 0 && planeValue(v, layer, xx, yy) != value;
            if (ok) {
                out->x = x;
                out->y = y;
                return true;
            }
        }
    }
    return false;
}

bool blockIs(const CoreStage &s, LayerId layer, const Block &b, int size, int value) {
    const PngImage &img = layer == LAYER_FLOOR ? s.floor : s.areas;
    if (img.px == nullptr) return false;
    for (int y = b.y; y < b.y + size; y++)
        for (int x = b.x; x < b.x + size; x++)
            if (img.px[static_cast<size_t>(y) * img.w + x] != value) return false;
    return true;
}

std::string readFile(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Saves the stage to a scratch folder and reads back the text of stage.json and the bytes of the planes, so two
// stages can be compared whole.
bool snapshot(const CoreStage &s, const char *tag, std::string &out, std::string &err) {
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / (std::string("dw3-studio-edit-") + tag);
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    char why[256] = "";
    if (coreStageSave(&s, dir.string().c_str(), why, sizeof why) != 0) {
        err = std::string("snapshot save failed: ") + why;
        return false;
    }
    out.clear();
    for (const char *name : {"stage.json", "floor.png", "areas.png", "triggers.png"}) out += name + std::string("\n") + readFile(dir / name) + "\n";
    std::filesystem::remove_all(dir, ec);
    return true;
}

const CoreItem *byId(const CoreItemList &l, const char *id) {
    for (int i = 0; i < l.n; i++)
        if (l.v[i].id != nullptr && std::strcmp(l.v[i].id, id) == 0) return &l.v[i];
    return nullptr;
}

bool run(StageView &v, std::unique_ptr<EditCommand> cmd, const char *what, std::string &err) {
    if (cmd == nullptr) {
        err = std::string("the command could not be made: ") + what;
        return false;
    }
    v.history.run(v, std::move(cmd));
    std::printf("studio: edit step: %s\n", what);
    return true;
}

} // namespace

bool runEditTest(StageView &v, std::string &err) {
    if (v.history.dirty()) { err = "a freshly opened stage is dirty"; return false; }
    if (v.stage.areas.px == nullptr || v.stage.battles.n < 1) { err = "the test needs a stage with areas.png and a battle entry"; return false; }
    std::string loaded;
    if (!snapshot(v.stage, "loaded", loaded, err)) return false;
    const int spawns0 = v.stage.spawns.n, actors0 = v.stage.actors.n, slots0 = v.stage.slots.n;

    Block floorBlock, areaBlock;
    if (!findBlock(v, LAYER_FLOOR, 0, 32, Block{-1, -1}, &floorBlock) || !findBlock(v, LAYER_AREAS, 1, 32, floorBlock, &areaBlock)) {
        err = "no open 32 x 32 block to paint on";
        return false;
    }
    if (!run(v, makePaintRectCommand(v, LAYER_FLOOR, floorBlock.x, floorBlock.y, 32, 32, 0), "paint a 32 x 32 floor block with 0 (closed)", err)) return false;
    if (!blockIs(v.stage, LAYER_FLOOR, floorBlock, 32, 0)) { err = "the floor block was not painted"; return false; }
    if (!run(v, makePaintRectCommand(v, LAYER_AREAS, areaBlock.x, areaBlock.y, 32, 32, 1), "paint a 32 x 32 block of area 1", err)) return false;
    if (!blockIs(v.stage, LAYER_AREAS, areaBlock, 32, 1)) { err = "the area block was not painted"; return false; }

    int sx = areaBlock.x + 4, sy = areaBlock.y + 4;
    if (!run(v, makePlaceItemCommand(v, ItemKind::Spawn, sx, sy), "place a spawn", err)) return false;
    ItemRef spawn = v.selected;
    if (spawn.kind != ItemKind::Spawn || itemCount(v, ItemKind::Spawn) != spawns0 + 1) { err = "the spawn was not placed and selected"; return false; }
    std::string spawnId = itemOf(v, spawn)->id;
    if (!run(v, makePlaceItemCommand(v, ItemKind::Actor, areaBlock.x + 20, areaBlock.y + 20), "place an actor", err)) return false;
    ItemRef actor = v.selected;
    if (actor.kind != ItemKind::Actor || itemCount(v, ItemKind::Actor) != actors0 + 1) { err = "the actor was not placed and selected"; return false; }
    std::string actorId = itemOf(v, actor)->id;

    if (!run(v, makeDrawExitCommand(v, areaBlock.x, areaBlock.y + 8, 16, 16), "draw an exit", err)) return false;
    ItemRef exitRef = v.selected;
    if (exitRef.kind != ItemKind::Slot || itemCount(v, ItemKind::Slot) != slots0 + 1) { err = "the exit was not drawn and selected"; return false; }
    std::string exitId = itemOf(v, exitRef)->id;
    revalidateStage(v);
    if (v.errors == 0) { err = "an exit without a target should be a problem"; return false; }
    std::printf("studio: edit exit has no target yet: %d problem(s)\n", v.errors);
    if (!run(v, makeSetTargetCommand(v, exitRef, "training-field:upper"), "set the exit's target stage", err)) return false;
    if (!run(v, makeEditItemCommand(v, exitRef, "set exit target place", [](CoreItem &c) { c.x = 120; c.y = 392; c.dir = 4; }), "set the exit's target x, y, dir", err)) return false;

    if (!run(v, makeMoveItemCommand(v, spawn, sx + 8, sy + 8), "move the spawn by 8, 8", err)) return false;
    if (!run(v, makeMoveAreaCommand(v, exitRef, areaBlock.x + 8, areaBlock.y + 8), "move the exit's area by 8, 0", err)) return false;
    revalidateStage(v);
    if (v.errors != 0) { err = "validation found " + std::to_string(v.errors) + " error(s) after the script: " + (v.problems.n > 0 ? v.problems.v[0].message : ""); return false; }
    std::string edited;
    if (!snapshot(v.stage, "edited", edited, err)) return false;

    int undone = 0;
    while (v.history.canUndo()) {
        v.history.undo(v);
        undone++;
    }
    std::string back;
    if (!snapshot(v.stage, "undone", back, err)) return false;
    if (back != loaded || v.history.dirty()) { err = "after undoing all the stage differs from the loaded one"; return false; }
    std::printf("studio: edit undo all (%d steps): the stage equals the loaded one\n", undone);
    int redone = 0;
    while (v.history.canRedo()) {
        v.history.redo(v);
        redone++;
    }
    std::string again;
    if (!snapshot(v.stage, "redone", again, err)) return false;
    if (again != edited) { err = "after redoing all the stage differs from the edited one"; return false; }
    std::printf("studio: edit redo all (%d steps): the stage equals the edited one\n", redone);

    char why[256] = "";
    if (coreStageSave(&v.stage, v.dir.c_str(), why, sizeof why) != 0) { err = std::string("save failed: ") + why; return false; }
    v.history.markClean();
    CoreStage fresh;
    coreStageInit(&fresh);
    if (coreStageLoad(&fresh, v.dir.c_str(), why, sizeof why) != 0) { err = std::string("reload failed: ") + why; coreStageFree(&fresh); return false; }
    bool ok = true;
    const CoreItem *sp = byId(fresh.spawns, spawnId.c_str()), *ac = byId(fresh.actors, actorId.c_str()), *ex = byId(fresh.slots, exitId.c_str());
    const ExtJson *target = ex != nullptr ? extJsonGet(&ex->rest, "stage") : nullptr;
    const ExtJson *character = ac != nullptr ? extJsonGet(&ac->rest, "character") : nullptr;
    if (!blockIs(fresh, LAYER_FLOOR, floorBlock, 32, 0)) { err = "the saved floor block is not 0"; ok = false; }
    else if (!blockIs(fresh, LAYER_AREAS, areaBlock, 32, 1)) { err = "the saved area block is not 1"; ok = false; }
    else if (sp == nullptr || sp->x != sx + 8 || sp->y != sy + 8) { err = "the saved spawn is missing or not moved"; ok = false; }
    else if (ac == nullptr || character == nullptr) { err = "the saved actor is missing or has no character"; ok = false; }
    else if (ex == nullptr || !ex->hasArea || ex->area.x != areaBlock.x + 8 || ex->area.y != areaBlock.y + 8 || ex->area.w != 16) { err = "the saved exit is missing or not moved"; ok = false; }
    else if (target == nullptr || target->t != 1 || std::strcmp(target->str, "training-field:upper") != 0 || ex->x != 120 || ex->y != 392 || ex->dir != 4) { err = "the saved exit has not its target"; ok = false; }
    CoreProblems problems = {};
    int errors = ok ? coreStageValidate(&fresh, &problems) : 0;
    if (ok && errors != 0) { err = "the saved stage has " + std::to_string(errors) + " validation error(s): " + problems.v[0].message; ok = false; }
    coreProblemsFree(&problems);
    coreStageFree(&fresh);
    if (!ok) return false;
    revalidateStage(v);
    std::printf("studio: edit saved, reload ok: every change is there, 0 validation errors\n");
    std::printf("studio: edit script ok\n");
    return true;
}

// A battle music other than the default one that still names a sound bank (bank 2, track 0): the validator refuses a music no bank has.
const long kOtherBattleMusic = CORE_BATTLE_MUSIC + (1L << 18);

// ---- --studio-test-edit2 ---------------------------------------------------------------------------------------

namespace {

bool saveView(StageView &v, std::string &err) {
    char why[256] = "";
    if (coreStageSave(&v.stage, v.dir.c_str(), why, sizeof why) != 0) {
        err = std::string("save failed: ") + why;
        return false;
    }
    v.history.markClean();
    return true;
}

// Opens the stage's folder again: a view with the saved state and an empty history.
bool reopen(std::unique_ptr<StageView> &pv, std::string &err) {
    std::string mod = pv->mod, name = pv->name, dir = pv->dir;
    std::unique_ptr<StageView> nv = openStageView(mod, name, dir, err);
    if (nv == nullptr) return false;
    pv = std::move(nv);
    return true;
}

// A plane of zeros as big as the floor, written with the core API into the stage's folder.
bool addTriggersPlane(const StageView &v, std::string &err) {
    CoreStage s;
    coreStageInit(&s);
    char why[256] = "";
    if (coreStageLoad(&s, v.dir.c_str(), why, sizeof why) != 0) {
        err = std::string("load failed: ") + why;
        coreStageFree(&s);
        return false;
    }
    s.triggers.w = s.floor.w;
    s.triggers.h = s.floor.h;
    s.triggers.depth = 8;
    s.triggers.px = static_cast<uint8_t *>(std::calloc(static_cast<size_t>(s.floor.w) * s.floor.h, 1));
    bool ok = s.triggers.px != nullptr && coreStageSave(&s, v.dir.c_str(), why, sizeof why) == 0;
    if (!ok) err = std::string("could not write triggers.png: ") + why;
    coreStageFree(&s);
    return ok;
}

int slotIndexOf(const StageView &v, const std::string &id) {
    for (int i = 0; i < v.stage.slots.n; i++)
        if (v.stage.slots.v[i].id != nullptr && id == v.stage.slots.v[i].id) return i;
    return -1;
}

int battleIndexOf(const StageView &v, const std::string &id) {
    for (int i = 0; i < v.stage.battles.n; i++)
        if (v.stage.battles.v[i].id != nullptr && id == v.stage.battles.v[i].id) return i;
    return -1;
}

int areaOfBattle(const CoreItem &b) {
    const ExtJson *a = extJsonGet(&b.rest, "area");
    return a != nullptr && a->t == 0 ? static_cast<int>(a->num) : -1;
}

bool noErrors(StageView &v, const char *when, std::string &err) {
    revalidateStage(v);
    if (v.errors == 0) return true;
    err = std::string("validation found ") + std::to_string(v.errors) + " error(s) " + when + ": " + (v.problems.n > 0 ? v.problems.v[0].message : "");
    return false;
}

const int kTriggerX = 8, kTriggerStep = 16, kTriggerY = 8; // the 8 x 8 cell of slot k is at x = 8 + 16 k, y = 8

int triggerOf(const StageView &v, int k) { return planeValue(v, LAYER_TRIGGERS, kTriggerX + kTriggerStep * k, kTriggerY); }

} // namespace

bool runEditTest2(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->stage.battles.n < 2 || v->stage.areas.px == nullptr || v->stage.spawns.n < 1) { err = "the test needs a stage with areas.png, two battle entries and a spawn"; return false; }
    if (v->mapW < 64 || v->mapH < 32) { err = "the map is too small for the test"; return false; }

    // Prepare: a triggers plane, three slots, each with a cell of its own (direction 1, slot k) and a target.
    bool prepared = false;
    if (v->stage.triggers.px == nullptr) {
        if (!addTriggersPlane(*v, err) || !reopen(pv, err)) return false;
        v = pv.get();
        prepared = true;
    }
    if (v->stage.triggers.px == nullptr) { err = "the stage still has no triggers plane"; return false; }
    while (v->stage.slots.n < 3) {
        int n = v->stage.slots.n;
        if (!run(*v, makeDrawExitCommand(*v, 8 + 24 * n, 40, 16, 16), "prepare: draw an exit", err)) return false;
        if (!run(*v, makeSetTargetCommand(*v, v->selected, "training-field:lower"), "prepare: give it a target", err)) return false;
        prepared = true;
    }
    for (int k = 0; k < 3; k++)
        if (triggerOf(*v, k) != (32 | k) && !run(*v, makePaintRectCommand(*v, LAYER_TRIGGERS, kTriggerX + kTriggerStep * k, kTriggerY, 8, 8, 32 | k), "prepare: paint a trigger cell", err)) return false;
    if (prepared || v->history.dirty()) {
        if (!noErrors(*v, "after the preparation", err) || !saveView(*v, err) || !reopen(pv, err)) return false;
        v = pv.get();
    }
    std::string loaded;
    if (!snapshot(v->stage, "e2-loaded", loaded, err)) return false;
    const int slots0 = v->stage.slots.n, battles0 = v->stage.battles.n, spawns0 = v->stage.spawns.n;
    for (int k = 0; k < 3; k++)
        if (triggerOf(*v, k) != (32 | k)) { err = "the prepared triggers plane is not as expected"; return false; }

    // 1. Delete the middle slot: its cells go to 0, the cells of the later slot name the slot before.
    std::string midId = v->stage.slots.v[1].id, lastId = v->stage.slots.v[2].id;
    std::string beforeDelete;
    if (!snapshot(v->stage, "e2-before-slot", beforeDelete, err)) return false;
    if (!run(*v, makeDeleteItemCommand(*v, ItemRef{ItemKind::Slot, 1}), "delete the middle slot", err)) return false;
    if (v->stage.slots.n != slots0 - 1 || slotIndexOf(*v, midId) != -1 || slotIndexOf(*v, lastId) != 1) { err = "the slot was not removed"; return false; }
    if (triggerOf(*v, 0) != 32 || triggerOf(*v, 1) != 0 || triggerOf(*v, 2) != (32 | 1)) { err = "the triggers plane was not remapped after deleting a slot"; return false; }
    if (!noErrors(*v, "after deleting a slot", err)) return false;
    v->history.undo(*v);
    std::string afterUndo;
    if (!snapshot(v->stage, "e2-undo-slot", afterUndo, err)) return false;
    if (afterUndo != beforeDelete || triggerOf(*v, 1) != 33 || triggerOf(*v, 2) != 34) { err = "undo did not restore the slot and the triggers plane"; return false; }
    v->history.redo(*v);
    if (triggerOf(*v, 0) != 32 || triggerOf(*v, 1) != 0 || triggerOf(*v, 2) != 33 || v->stage.slots.n != slots0 - 1) { err = "redo did not delete the slot and remap again"; return false; }
    std::printf("studio: edit2 delete slot: triggers 32,33,34 -> 32,0,33; undo and redo ok\n");

    // 2. "+ new area": the first stroke also adds the battle entry.
    int value = v->stage.battles.n + 1;
    Block ab;
    if (!findBlock(*v, LAYER_AREAS, value, 32, Block{-1, -1}, &ab)) { err = "no open 32 x 32 block for the new area"; return false; }
    if (!run(*v, makePaintAreaCommand(*v, makePaintRectCommand(*v, LAYER_AREAS, ab.x, ab.y, 32, 32, value), value), "paint a new area (and its battle)", err)) return false;
    if (v->stage.battles.n != battles0 + 1 || !blockIs(v->stage, LAYER_AREAS, ab, 32, value)) { err = "the new area did not paint or add its battle"; return false; }
    std::string newBattle = v->stage.battles.v[battles0].id != nullptr ? v->stage.battles.v[battles0].id : "";
    if (newBattle != "area-" + std::to_string(battles0 + 1) || areaOfBattle(v->stage.battles.v[battles0]) != value || battleSlots(v->stage.battles.v[battles0]).empty()) { err = "the new battle entry is not as expected"; return false; }
    if (v->battleBoxes.size() != static_cast<size_t>(v->stage.battles.n) || !v->battleBoxes[battles0].valid) { err = "the battle box of the new area is missing"; return false; }
    if (!noErrors(*v, "after a new area", err)) return false;
    v->history.undo(*v);
    if (v->stage.battles.n != battles0 || blockIs(v->stage, LAYER_AREAS, ab, 32, value)) { err = "undo did not take the new area and its battle back"; return false; }
    v->history.redo(*v);
    if (v->stage.battles.n != battles0 + 1 || !blockIs(v->stage, LAYER_AREAS, ab, 32, value)) { err = "redo did not bring the new area back"; return false; }
    std::printf("studio: edit2 new area %d: battle %s added in the same command; undo and redo ok; 0 errors\n", value, newBattle.c_str());

    // 2b. Edit it like the Inspector: the rate, and a second battle in its list.
    ItemRef nb{ItemKind::Battle, battles0};
    size_t slotsBefore = battleSlots(v->stage.battles.v[battles0]).size();
    if (slotsBefore < 1 || slotsBefore > 7) { err = "the new battle has no room for one more battle"; return false; }
    if (!run(*v, makeEditItemCommand(*v, nb, "set rate", [](CoreItem &c) { itemSetRestNumber(c, "rate", 5); }), "set the new battle's rate to 5", err)) return false;
    if (!run(*v, makeEditItemCommand(*v, nb, "add a battle", [](CoreItem &c) {
            std::vector<BattleSlot> s = battleSlots(c);
            s.push_back(BattleSlot{"2", 3, kOtherBattleMusic});
            battleSetSlots(c, s);
        }), "add a battle (encounter 2, stage 3, the music of sound bank 2) to it", err)) return false;
    std::vector<BattleSlot> bs = battleSlots(v->stage.battles.v[battles0]);
    const ExtJson *rawSlots = extJsonGet(&v->stage.battles.v[battles0].rest, "slots");
    const ExtJson *rate = extJsonGet(&v->stage.battles.v[battles0].rest, "rate");
    if (bs.size() != slotsBefore + 1 || bs.back().encounter != "2" || bs.back().stage != 3 || bs.back().music != kOtherBattleMusic || rate == nullptr || rate->num != 5) { err = "the battle edits are not there"; return false; }
    if (rawSlots == nullptr || rawSlots->t != 4 || extJsonGet(&rawSlots->v[rawSlots->n - 1], "encounter") == nullptr || extJsonGet(&rawSlots->v[rawSlots->n - 1], "encounter")->t != 0) { err = "a numeric encounter must stay a JSON number"; return false; }
    if (!noErrors(*v, "after editing a battle", err)) return false;

    // 3. Delete the first battle: its cells go to 0, the later areas move down, the later battles' "area" follows.
    int gone = areaOfBattle(v->stage.battles.v[0]);
    std::string goneId = v->stage.battles.v[0].id;
    std::vector<uint8_t> areasBefore(v->stage.areas.px, v->stage.areas.px + static_cast<size_t>(v->stage.areas.w) * v->stage.areas.h);
    std::vector<int> numbersBefore;
    for (int i = 0; i < v->stage.battles.n; i++) numbersBefore.push_back(areaOfBattle(v->stage.battles.v[i]));
    if (gone < 1) { err = "the first battle has no area number"; return false; }
    if (!run(*v, makeDeleteItemCommand(*v, ItemRef{ItemKind::Battle, 0}), "delete the first battle", err)) return false;
    bool same = v->stage.battles.n == battles0 && battleIndexOf(*v, goneId) == -1;
    for (size_t i = 0; i < areasBefore.size() && same; i++) {
        int c = areasBefore[i], want = c == gone ? 0 : c > gone ? c - 1 : c;
        same = v->stage.areas.px[i] == want;
    }
    for (int i = 0; i < v->stage.battles.n && same; i++) same = areaOfBattle(v->stage.battles.v[i]) == (numbersBefore[i + 1] > gone ? numbersBefore[i + 1] - 1 : numbersBefore[i + 1]);
    if (!same) { err = "deleting a battle did not renumber areas.png and the later battles"; return false; }
    if (v->battleBoxes.size() != static_cast<size_t>(v->stage.battles.n)) { err = "the battle boxes were not recomputed"; return false; }
    if (!noErrors(*v, "after deleting a battle", err)) return false;
    v->history.undo(*v);
    bool restored = v->stage.battles.n == battles0 + 1 && battleIndexOf(*v, goneId) == 0 && std::equal(areasBefore.begin(), areasBefore.end(), v->stage.areas.px);
    for (int i = 0; i < v->stage.battles.n && restored; i++) restored = areaOfBattle(v->stage.battles.v[i]) == numbersBefore[i];
    if (!restored) { err = "undo did not restore the battle, areas.png and the area numbers"; return false; }
    v->history.redo(*v);
    if (v->stage.battles.n != battles0 || battleIndexOf(*v, goneId) != -1) { err = "redo did not delete the battle again"; return false; }
    std::printf("studio: edit2 delete battle %s (area %d): areas.png and the later areas renumbered; undo and redo ok; 0 errors\n", goneId.c_str(), gone);

    // 4. An exit's target: a stage of a mod (a string) and the number of an original stage (a number).
    // The last exit that has a rectangle on the map (a fishing spot or a trigger the stage ends with may have none: the copy moves the rectangle).
    int exIndex = v->stage.slots.n - 1;
    while (exIndex > 0 && !(v->stage.slots.v[exIndex].hasArea && placeKindOf(v->stage.slots.v[exIndex]) == PlaceKind::Exit)) exIndex--;
    ItemRef ex{ItemKind::Slot, exIndex};
    if (!run(*v, makeSetTargetCommand(*v, ex, "training-field:upper"), "set an exit's target to training-field:upper", err)) return false;
    const ExtJson *t = extJsonGet(&itemOf(*v, ex)->rest, "stage");
    if (t == nullptr || t->t != 1 || std::strcmp(t->str, "training-field:upper") != 0) { err = "the target is not a string \"<mod>:<name>\""; return false; }
    if (!run(*v, makeSetTargetCommand(*v, ex, "12"), "set the same exit's target to the original stage 12", err)) return false;
    t = extJsonGet(&itemOf(*v, ex)->rest, "stage");
    if (t == nullptr || t->t != 0 || t->num != 12) { err = "the target is not the number 12"; return false; }
    if (!run(*v, makeSetTargetCommand(*v, ex, "training-field:lower"), "set it back to training-field:lower", err)) return false;
    std::string exId = itemOf(*v, ex)->id;

    // 5. Duplicate a spawn, an exit and a battle.
    ItemRef sp{ItemKind::Spawn, 0};
    int sx = itemOf(*v, sp)->x, sy = itemOf(*v, sp)->y, ax = itemOf(*v, ex)->area.x, ay = itemOf(*v, ex)->area.y;
    std::string spId = itemOf(*v, sp)->id;
    if (!run(*v, makeDuplicateItemCommand(*v, sp), "duplicate the first spawn", err)) return false;
    const CoreItem *c = itemOf(*v, v->selected);
    if (v->stage.spawns.n != spawns0 + 1 || v->selected.kind != ItemKind::Spawn || c == nullptr || spId == c->id || c->x != std::min(sx + 16, v->mapW - 1) || c->y != std::min(sy + 16, v->mapH - 1)) { err = "the spawn copy is not as expected"; return false; }
    if (!run(*v, makeDuplicateItemCommand(*v, ex), "duplicate the exit", err)) return false;
    c = itemOf(*v, v->selected);
    if (v->stage.slots.n != slots0 || c == nullptr || exId == c->id || !c->hasArea || c->area.x != std::min(ax + 16, v->mapW - c->area.w) || c->area.y != std::min(ay + 16, v->mapH - c->area.h)) { err = "the exit copy is not as expected"; return false; }
    if (!run(*v, makeDuplicateItemCommand(*v, ItemRef{ItemKind::Battle, 0}), "duplicate a battle", err)) return false;
    c = itemOf(*v, v->selected);
    if (v->stage.battles.n != battles0 + 1 || c == nullptr || areaOfBattle(*c) != battles0 + 1 || battleSlots(*c).empty()) { err = "the battle copy is not as expected"; return false; }
    if (!noErrors(*v, "after the duplicates", err)) return false;
    std::string edited;
    if (!snapshot(v->stage, "e2-edited", edited, err)) return false;

    int undone = 0;
    while (v->history.canUndo()) { v->history.undo(*v); undone++; }
    std::string back;
    if (!snapshot(v->stage, "e2-undone", back, err)) return false;
    if (back != loaded || v->history.dirty()) { err = "after undoing all the stage differs from the loaded one"; return false; }
    std::printf("studio: edit2 undo all (%d steps): the stage equals the loaded one\n", undone);
    int redone = 0;
    while (v->history.canRedo()) { v->history.redo(*v); redone++; }
    std::string again;
    if (!snapshot(v->stage, "e2-redone", again, err)) return false;
    if (again != edited) { err = "after redoing all the stage differs from the edited one"; return false; }
    std::printf("studio: edit2 redo all (%d steps): the stage equals the edited one\n", redone);

    if (!saveView(*v, err)) return false;
    CoreStage fresh;
    coreStageInit(&fresh);
    char why[256] = "";
    if (coreStageLoad(&fresh, v->dir.c_str(), why, sizeof why) != 0) { err = std::string("reload failed: ") + why; coreStageFree(&fresh); return false; }
    const CoreItem *lastSlot = byId(fresh.slots, exId.c_str()); // the exit whose target was set (not its copy)
    const ExtJson *lt = lastSlot != nullptr ? extJsonGet(&lastSlot->rest, "stage") : nullptr;
    bool ok = fresh.slots.n == slots0 && fresh.battles.n == battles0 + 1 && fresh.spawns.n == spawns0 + 1 && byId(fresh.slots, midId.c_str()) == nullptr &&
              byId(fresh.battles, goneId.c_str()) == nullptr && byId(fresh.battles, newBattle.c_str()) != nullptr && lt != nullptr && lt->t == 1 &&
              fresh.triggers.px != nullptr && fresh.triggers.px[static_cast<size_t>(kTriggerY) * fresh.triggers.w + kTriggerX + kTriggerStep * 1] == 0 &&
              fresh.triggers.px[static_cast<size_t>(kTriggerY) * fresh.triggers.w + kTriggerX + kTriggerStep * 2] == 33;
    if (!ok) err = "the saved stage has not the edits";
    CoreProblems problems = {};
    int errors = ok ? coreStageValidate(&fresh, &problems) : 0;
    if (ok && errors != 0) { err = "the saved stage has " + std::to_string(errors) + " validation error(s): " + problems.v[0].message; ok = false; }
    coreProblemsFree(&problems);
    coreStageFree(&fresh);
    if (!ok) return false;
    revalidateStage(*v);
    std::printf("studio: edit2 saved, reload ok: every change is there, 0 validation errors\n");
    std::printf("studio: edit2 script ok\n");
    return true;
}

// ---- --studio-test-hidden --------------------------------------------------------------------------------------

namespace {

std::string fileText(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// The spots and the common prize weights of a view as one line, to compare states.
std::string spotsLine(const StageView &v) {
    std::string s;
    for (int i = 0; i < v.stage.hiddenSpots.n; i++) s += std::to_string(v.stage.hiddenSpots.v[i].x) + "," + std::to_string(v.stage.hiddenSpots.v[i].y) + ";";
    for (int t = 0; t < 2; t++) {
        std::vector<PrizeRow> rows;
        s += spotPrizes(v, t, rows) ? "|" : "|?";
        for (const PrizeRow &r : rows) s += r.encounter + r.item + "/" + std::to_string(r.weight) + (r.hasWeight ? "w" : "") + ",";
    }
    return s;
}

bool runCmd(StageView &v, std::unique_ptr<EditCommand> cmd, const char *what, std::string &err) {
    if (cmd == nullptr) {
        err = std::string("no command for ") + what;
        return false;
    }
    v.history.run(v, std::move(cmd));
    return true;
}

} // namespace

bool runArtTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v->stage);
    const int n = static_cast<int>(parts.size());
    int sheets[8];
    const int nSheets = coreStageSheets(&v->stage, sheets, 8);
    if (n < 1 || nSheets < 2) { err = "the stage needs backgroundParts and objects on two sheets (a copy of the w8a-art proof mod)"; return false; }
    std::printf("studio: art %s has %d background parts and %d object sheets\n", (v->mod + ":" + v->name).c_str(), n, nSheets);
    // the picture: the first part's pixels come from the original's exported background (when the player's data has it)
    const CoreBackgroundPart &p0 = parts[0];
    PngImage src = {};
    char name[16];
    std::snprintf(name, sizeof name, "s%03d", p0.stage);
    const std::string folder = originalStageFolder(name);
    bool haveSource = false;
    if (!folder.empty()) {
        std::ifstream f(folder + "/background.png", std::ios::binary);
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        char why[80];
        haveSource = !data.empty() && pngReadPicture(data.data(), data.size(), &src, why, sizeof why) == 0 && src.rgbPx != nullptr;
    }
    if (haveSource) {
        const PngImage &pic = v->borrowedBackground;
        if (pic.rgbPx == nullptr || pic.w != v->mapW || pic.h != v->mapH) { err = "the composed picture is missing"; pngImageFree(&src); return false; }
        int bad = 0, checked = 0;
        for (int y = 0; y < p0.fh && y < 40; y++)
            for (int x = 0; x < p0.fw && x < 40; x++) {
                const uint8_t *a = &pic.rgbPx[((static_cast<size_t>(p0.ty + y)) * pic.w + p0.tx + x) * 3], *b = &src.rgbPx[((static_cast<size_t>(p0.fy + y)) * src.w + p0.fx + x) * 3];
                checked++;
                bad += std::memcmp(a, b, 3) != 0; // the first part is drawn first; only a later part could cover it, and the proof mod places those elsewhere
            }
        if (bad > 0) { err = "the first part's pixels differ from the original's picture in " + std::to_string(bad) + " of " + std::to_string(checked); pngImageFree(&src); return false; }
        std::printf("studio: art part 0 = stage %d [%d,%d,%d,%d] -> (%d,%d): %d pixels equal the exported picture\n", p0.stage, p0.fx, p0.fy, p0.fw, p0.fh, p0.tx, p0.ty, checked);
    } else {
        std::printf("studio: art skipped the picture check: stage %d has no exported background in this data folder\n", p0.stage);
    }
    pngImageFree(&src);
    // a frame of each sheet from the exported pieces
    for (int i = 0; i < v->stage.objects.n; i++) {
        const CoreItem &it = v->stage.objects.v[i];
        const ExtJson *fr = extJsonGet(&it.rest, "frame");
        KickTreeImage im;
        std::string why;
        if (fr == nullptr) continue;
        if (stageFrameCompose(catalogue().dataDir, coreObjectSheet(&v->stage, &it), static_cast<int>(fr->num), im, why))
            std::printf("studio: art object %s: frame %d of the sheet %d is %d x %d (%d pieces)\n", it.id, static_cast<int>(fr->num), coreObjectSheet(&v->stage, &it), im.w, im.h, im.pieces);
        else
            std::printf("studio: art object %s: frame %d of the sheet %d not drawn (%s)\n", it.id, static_cast<int>(fr->num), coreObjectSheet(&v->stage, &it), why.c_str());
    }
    // the round trip: save and reopen keep every number
    if (!saveView(*v, err) || !reopen(pv, err)) return false;
    v = pv.get();
    const std::vector<CoreBackgroundPart> again = backgroundParts(v->stage);
    int sheets2[8];
    if (static_cast<int>(again.size()) != n || coreStageSheets(&v->stage, sheets2, 8) != nSheets || std::memcmp(parts.data(), again.data(), sizeof(CoreBackgroundPart) * static_cast<size_t>(n)) != 0) {
        err = "the parts or the sheets changed in a save and reopen";
        return false;
    }
    if (v->errors != 0) { err = "the saved stage has validation errors"; return false; }
    std::printf("studio: art saved, reopened: %d parts and %d sheets unchanged, 0 validation errors\n", n, nSheets);
    std::printf("studio: art script ok\n");
    return true;
}

bool runHiddenTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    const bool patch = v->patch;
    const int n0 = v->stage.hiddenSpots.n;
    { // one kind: the original objects of kind "hidden-spot" count as kick trees and leave the Objects count
        int originals = 0;
        for (int i = 0; i < v->stage.objects.n; i++) originals += isKickTreeObject(v->stage.objects.v[i]) ? 1 : 0;
        if (kickTreeCount(*v) != n0 + originals || plainObjectCount(*v) != v->stage.objects.n - originals) { err = "the kick tree and object counts do not add up"; return false; }
        if (originals > 0) {
            if (v->mod == "original" && v->name == "s330" && originals != 38) { err = "original s330 should hold 38 kick trees, it holds " + std::to_string(originals); return false; }
            std::printf("studio: hidden %s has %d kick trees (%d original, %d added) and %d other objects\n", (v->mod + ":" + v->name).c_str(), kickTreeCount(*v), originals, n0, plainObjectCount(*v));
        }
        if (v->readOnly) { // an original stage cannot be edited: the counts are its proof
            std::printf("studio: hidden script ok (read-only stage: counts only)\n");
            return true;
        }
    }
    if (!patch && n0 != 5) { err = "the stage should list 5 hidden spots, it lists " + std::to_string(n0); return false; }
    std::printf("studio: hidden %s lists %d hidden spots\n", (v->mod + ":" + v->name).c_str(), n0);
    { // the kick tree picture: frame 56 of the field's common sprites, both pieces placed (trunk 24x72 at -12,-66; crown 56x56 at -28,-99)
        KickTreeImage kt;
        std::string why;
        if (!kickTreeCompose(catalogue().dataDir, kt, why)) std::printf("studio: hidden kick tree picture not checked: %s\n", why.c_str());
        else {
            auto opaque = [&](int x0, int y0, int x1, int y1) { // opaque pixels in a box of the picture
                int n = 0;
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++) n += kt.rgba[(static_cast<size_t>(y) * kt.w + x) * 4 + 3] != 0;
                return n;
            };
            const int cx = kt.originX, base = kt.originY; // the roots: the spot's point
            if (kt.w != 56 || kt.h != 105 || kt.originX != 28 || kt.originY != 99 || kt.pieces != 2) { err = "the kick tree picture is " + std::to_string(kt.w) + "x" + std::to_string(kt.h) + " with " + std::to_string(kt.pieces) + " pieces"; return false; }
            if (opaque(cx - 12, base - 20, cx + 12, base + 6) == 0 || opaque(0, 0, kt.w, 40) == 0) { err = "the kick tree picture lacks the trunk or the crown"; return false; }
            std::printf("studio: hidden kick tree picture %dx%d, origin %d,%d, %d pieces, %d opaque pixels\n", kt.w, kt.h, kt.originX, kt.originY, kt.pieces, opaque(0, 0, kt.w, kt.h));
        }
    }
    if (!patch) {
        for (int i = 0; i < n0; i++)
            if (itemLocked(*v, ItemRef{ItemKind::HiddenSpot, i}) || itemCount(*v, ItemKind::HiddenSpot) != n0) { err = "a hidden spot is locked"; return false; }
    }
    std::vector<PrizeRow> common;
    if (!patch && (!spotPrizes(*v, 0, common) || common.empty())) { err = "the common prize table cannot be read"; return false; }
    const std::string start = spotsLine(*v);
    const int prizeBefore = common.empty() ? 0 : common[0].weight;

    // move one, add one, delete one, edit a weight
    if (n0 > 0) {
        const CoreItem *first = itemOf(*v, ItemRef{ItemKind::HiddenSpot, 0});
        if (!runCmd(*v, makeMoveItemCommand(*v, ItemRef{ItemKind::HiddenSpot, 0}, first->x + 10, first->y + 12), "move", err)) return false;
    }
    if (!runCmd(*v, makePlaceItemCommand(*v, ItemKind::HiddenSpot, 300, 310), "place", err)) return false;
    if (v->stage.hiddenSpots.n != n0 + 1 || !v->stage.hasSpots) { err = "the placed spot is not in the list"; return false; }
    if (n0 > 1) {
        if (!runCmd(*v, makeDuplicateItemCommand(*v, ItemRef{ItemKind::HiddenSpot, 1}), "duplicate", err)) return false;
        if (v->stage.hiddenSpots.n != n0 + 2 || v->stage.hiddenSpots.v[n0 + 1].id != nullptr) { err = "the duplicate of a spot is wrong (it has no id)"; return false; }
        if (!runCmd(*v, makeDeleteItemCommand(*v, ItemRef{ItemKind::HiddenSpot, n0 + 1}), "delete the copy", err)) return false;
        if (!runCmd(*v, makeDeleteItemCommand(*v, ItemRef{ItemKind::HiddenSpot, 1}), "delete", err)) return false;
        if (v->stage.hiddenSpots.n != n0) { err = "the stage should hold " + std::to_string(n0) + " spots again"; return false; }
    }
    std::vector<PrizeRow> rows = common;
    if (rows.empty()) { // a patch without a table: give it one result
        PrizeRow r;
        r.encounter = "1";
        rows.push_back(r);
    }
    rows[0].weight = 7;
    rows[0].hasWeight = true;
    if (!runCmd(*v, makeSetSpotPrizesCommand(*v, 0, rows), "prize", err)) return false;
    const std::string edited = spotsLine(*v);
    if (edited == start) { err = "the edits changed nothing"; return false; }
    std::printf("studio: hidden moved one, added one, deleted one, set a prize weight to 7\n");

    int undone = 0;
    while (v->history.canUndo()) { v->history.undo(*v); undone++; }
    if (spotsLine(*v) != start || prizeBefore == 7) { err = "after undoing all the stage differs from the start"; return false; }
    if (n0 == 0 && v->stage.hasSpots) { err = "undo left the hiddenSpots section the edits made"; return false; }
    int redone = 0;
    while (v->history.canRedo()) { v->history.redo(*v); redone++; }
    if (spotsLine(*v) != edited) { err = "after redoing all the stage differs from the edited one"; return false; }
    std::printf("studio: hidden undo all (%d) equals the start, redo all (%d) equals the edit\n", undone, redone);

    // save and open again
    if (patch) {
        if (!savePatchFile(*v, err)) return false;
        v->history.markClean();
        std::unique_ptr<StageView> nv = openPatchStageView(v->mod, v->name, v->dir, err);
        if (nv == nullptr) return false;
        pv = std::move(nv);
    } else {
        if (!saveView(*v, err)) return false;
        if (!reopen(pv, err)) return false;
    }
    v = pv.get();
    if (spotsLine(*v) != edited) { err = "the saved stage differs: " + spotsLine(*v) + " vs " + edited; return false; }
    const std::string text = fileText(v->dir + "/stage.json");
    ExtJson root = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) { err = "the saved stage.json is not JSON"; return false; }
    const ExtJson *hs = extJsonGet(&root, "hiddenSpots"), *add = hs != nullptr ? extJsonGet(hs, "add") : nullptr;
    const ExtJson *prize = hs != nullptr ? extJsonGet(hs, "prize") : nullptr, *com = prize != nullptr ? extJsonGet(prize, "common") : nullptr;
    const ExtJson *w0 = com != nullptr && com->t == 4 && com->n > 0 ? extJsonGet(&com->v[0], "weight") : nullptr;
    const bool ok = add != nullptr && add->t == 4 && add->n == (n0 > 1 ? n0 : n0 + 1) && add->n == v->stage.hiddenSpots.n && w0 != nullptr && w0->t == 0 && w0->num == 7;
    if (!ok) err = "the saved stage.json has " + std::to_string(add != nullptr ? add->n : -1) + " spots in hiddenSpots.add and the weight of the first prize is " + (w0 != nullptr ? std::to_string(w0->num) : "missing");
    extJsonFree(&root);
    if (!ok) return false;
    revalidateStage(*v);
    if (v->errors != 0) { err = "the saved stage has validation errors"; return false; }
    std::printf("studio: hidden saved: stage.json holds hiddenSpots.add with %d entries and the prize edit; reload equals; 0 problems\n", v->stage.hiddenSpots.n);
    std::printf("studio: hidden script ok\n");
    return true;
}

// ---- --studio-test-places ---------------------------------------------------------------------------------------

namespace {

// Every slot of the view as one line (id, kind, type, destination, area, conditions), to compare states.
std::string placesLine(const StageView &v) {
    std::string out;
    for (int i = 0; i < v.stage.slots.n; i++) {
        const CoreItem &it = v.stage.slots.v[i];
        out += std::string(it.id != nullptr ? it.id : "?") + "/" + std::to_string(static_cast<int>(placeKindOf(it))) + "/";
        for (const char *key : {"type", "stage", "arg", "conditions"}) {
            const ExtJson *m = extJsonGet(&it.rest, key);
            char *text = nullptr;
            size_t len = 0;
            if (m != nullptr && extJsonWrite(m, &text, &len) == 0 && text != nullptr) out += std::string(text, len);
            std::free(text);
            out += ",";
        }
        out += std::to_string(it.x) + "," + std::to_string(it.y) + "," + std::to_string(it.dir);
        if (it.hasArea) out += "@" + std::to_string(it.area.x) + "," + std::to_string(it.area.y) + "," + std::to_string(it.area.w) + "," + std::to_string(it.area.h);
        out += ";";
    }
    return out;
}

int slotOfKind(const StageView &v, PlaceKind k, int from = 0) {
    for (int i = from; i < v.stage.slots.n; i++)
        if (placeKindOf(v.stage.slots.v[i]) == k) return i;
    return -1;
}

std::string needsOf(const StageView &v, int i) {
    std::string out;
    for (const std::string &line : placeRequirements(v.stage.slots.v[i], false)) out += (out.empty() ? "" : " | ") + line;
    return out;
}

bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

} // namespace

bool runPlacesTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    const StudioLang lang = i18nLanguage();
    i18nSetLanguage(StudioLang::English); // the words are compared in English
    struct Restore {
        StudioLang l;
        ~Restore() { i18nSetLanguage(l); }
    } restore{lang};

    if (v->readOnly) { // an original stage: its slots are recognised with their requirements (original:s401 holds a port and two dig holes)
        const int port = slotOfKind(*v, PlaceKind::SubPort), dig = slotOfKind(*v, PlaceKind::DigHole);
        if (port < 0 || dig < 0) { err = "the stage has no Submarimon port or no dig hole"; return false; }
        const std::string portNeeds = needsOf(*v, port), digNeeds = needsOf(*v, dig);
        std::printf("studio: places %s: port slot %d: %s\n", v->name.c_str(), port, portNeeds.c_str());
        std::printf("studio: places %s: dig hole slot %d: %s\n", v->name.c_str(), dig, digNeeds.c_str());
        if (!has(portNeeds, "step 15") || !has(portNeeds, "Digi-Egg of Sincerity")) { err = "the port's requirement is not the Digi-Egg of Sincerity at step 15: " + portNeeds; return false; }
        if (!has(digNeeds, "step 30") || !has(digNeeds, "Digi-Egg of Knowledge")) { err = "the dig hole's requirement is not the Digi-Egg of Knowledge at step 30: " + digNeeds; return false; }
        int x0, y0, x1, y1;
        if (!slotRect(*v, port, &x0, &y0, &x1, &y1) || !slotRect(*v, dig, &x0, &y0, &x1, &y1)) { err = "the port or the dig hole has no place on the map (triggers.png)"; return false; }
        std::printf("studio: places the dig hole stands at %d,%d to %d,%d on the map\n", x0, y0, x1, y1);
        const int fish = slotOfKind(*v, PlaceKind::Fishing);
        if (fish >= 0) std::printf("studio: places fishing slot %d: %s\n", fish, needsOf(*v, fish).c_str());
        std::printf("studio: places script ok (read-only stage: kinds and requirements)\n");
        return true;
    }

    const std::string start = placesLine(*v);
    const int n0 = v->stage.slots.n;
    if (!runCmd(*v, makePlaceCommand(*v, PlaceKind::DigHole, 40, 40, 32, 32), "dig hole", err)) return false;
    if (!runCmd(*v, makePlaceCommand(*v, PlaceKind::SubPort, 100, 40, 32, 32), "port", err)) return false;
    if (!runCmd(*v, makePlaceCommand(*v, PlaceKind::Fishing, 160, 40, 32, 32), "fishing spot", err)) return false;
    if (v->stage.slots.n != n0 + 3) { err = "three places were not added"; return false; }
    { // the game's own marks go under a dig hole and a port in the same edit (L181): the pieces are the ones the Assets dock lists
        const std::vector<PieceRecord> marks = pieceRecords(*v);
        int holes = 0, ports = 0;
        for (const PieceRecord &r : marks) {
            holes += r.piece == "dig-hole-mark" ? 1 : 0;
            ports += r.piece == "submarimon-port-mark" ? 1 : 0;
        }
        if (holes != 1 || ports != 1) { err = "a dig hole and a port do not bring their marks (" + std::to_string(holes) + " hole marks, " + std::to_string(ports) + " port marks)"; return false; }
        std::printf("studio: places: a dig hole and a port each bring the game's mark (pieces dig-hole-mark, submarimon-port-mark)\n");
    }
    const CoreItem &dig = v->stage.slots.v[n0], &port = v->stage.slots.v[n0 + 1], &fish = v->stage.slots.v[n0 + 2];
    if (placeKindOf(dig) != PlaceKind::DigHole || placeKindOf(port) != PlaceKind::SubPort || placeKindOf(fish) != PlaceKind::Fishing) { err = "the new places are not recognised"; return false; }
    auto restNumber = [](const CoreItem &it, const char *key) { const ExtJson *m = extJsonGet(&it.rest, key); return m != nullptr && m->t == 0 ? static_cast<int>(m->num) : -1; };
    auto restText = [](const CoreItem &it, const char *key) { const ExtJson *m = extJsonGet(&it.rest, key); return m != nullptr && m->t == 1 && m->str != nullptr ? std::string(m->str) : std::string(); };
    if (restText(dig, "type") != "warp-1" || restNumber(dig, "stage") != 745 || dig.x != 176 || dig.y != 248 || dig.dir != 7) { err = "the dig hole's type or destination is wrong"; return false; }
    if (restText(port, "type") != "warp-0" || restNumber(port, "stage") != 736 || port.x != 576 || port.y != 216 || port.dir != 1) { err = "the port's type or destination is wrong"; return false; }
    if (restText(fish, "type") != "gauge") { err = "the fishing spot's type is wrong"; return false; }
    const std::string digNeeds = needsOf(*v, n0), portNeeds = needsOf(*v, n0 + 1), fishNeeds = needsOf(*v, n0 + 2);
    std::printf("studio: places dig hole: warp-1 -> stage 745 at 176,248 dir 7; %s\n", digNeeds.c_str());
    std::printf("studio: places port: warp-0 -> stage 736 at 576,216 dir 1; %s\n", portNeeds.c_str());
    std::printf("studio: places fishing spot: gauge; %s\n", fishNeeds.c_str());
    if (!has(digNeeds, "step 30") || !has(portNeeds, "step 15") || !has(fishNeeds, "Fishing Pole")) { err = "a new place does not carry the requirement the originals use"; return false; }
    const std::string edited = placesLine(*v);
    { // the test profile suggests a story progress that opens the gates the places ask for (30: both the Digi-Egg of Sincerity and the one of Knowledge are given)
        const TestProfile sug = profileSuggest(*v);
        if (!sug.hasProgress || sug.progress < 30) { err = "the suggested test profile does not open the dig hole (progress " + std::to_string(sug.progress) + ")"; return false; }
        bool pole = false;
        for (const auto &it : sug.items) pole = pole || it.first == "dw3:item/5";
        std::printf("studio: places suggested test profile: story progress %d%s\n", sug.progress, pole ? ", with the Fishing Pole" : "");
    }

    int undone = 0;
    while (v->history.canUndo()) { v->history.undo(*v); undone++; }
    if (placesLine(*v) != start) { err = "after undoing all the slots differ from the start"; return false; }
    int redone = 0;
    while (v->history.canRedo()) { v->history.redo(*v); redone++; }
    if (placesLine(*v) != edited) { err = "after redoing all the slots differ from the edited ones"; return false; }
    std::printf("studio: places undo all (%d) equals the start, redo all (%d) equals the edit\n", undone, redone);

    if (v->patch) { // a patch of an original stage: the places are slots.add of the patch file
        if (!savePatchFile(*v, err)) return false;
        v->history.markClean();
        std::unique_ptr<StageView> nv = openPatchStageView(v->mod, v->name, v->dir, err);
        if (nv == nullptr) return false;
        pv = std::move(nv);
    } else if (!saveView(*v, err) || !reopen(pv, err)) {
        return false;
    }
    v = pv.get();
    if (placesLine(*v) != edited) { err = "the saved stage differs: " + placesLine(*v) + " vs " + edited; return false; }
    revalidateStage(*v);
    if (v->errors != 0) { err = "the saved stage has validation errors"; return false; }
    std::printf("studio: places saved and reloaded equal, %d slots, 0 problems\n", v->stage.slots.n);
    std::printf("studio: places script ok\n");
    return true;
}

// ---- shared by the other headless proofs -------------------------------------------------------------------------

bool smokeSaveView(StageView &v, std::string &err) { return saveView(v, err); }
bool smokeReopen(std::unique_ptr<StageView> &pv, std::string &err) { return reopen(pv, err); }
