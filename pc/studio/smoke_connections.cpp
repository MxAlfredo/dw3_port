// The headless proof of the connections between stages; see smoke_connections.h.
#include "smoke_connections.h"

#include <cstdio>
#include <cstring>

#include "connections.h"
#include "edit_commands.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

int slotIndex(const StageView &v, const char *id) {
    for (int i = 0; i < v.stage.slots.n; i++)
        if (v.stage.slots.v[i].id != nullptr && std::strcmp(v.stage.slots.v[i].id, id) == 0) return i;
    return -1;
}

const WayIn *findWay(const std::vector<WayIn> &list, const std::string &mod, const std::string &name, const char *id) {
    for (const WayIn &w : list)
        if (w.fromMod == mod && w.fromName == name && w.slotId == id) return &w;
    return nullptr;
}

} // namespace

bool runConnectionsTest(std::unique_ptr<StageView> &pv, StageBrowser &browser, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch || v->mod != "training-field" || v->name != "lower")
        return fail(err, "--studio-test-connections needs training-field:lower as a mod stage (run it on a scratch DW3_USER_DIR copy)");

    // ---- 1. the arrival picked on the map: x, y and the facing in one edit, taken back by one undo ----
    const int stairs = slotIndex(*v, "stairs-up");
    if (stairs < 0) return fail(err, "the stage has no exit stairs-up");
    const ItemRef ref{ItemKind::Slot, stairs};
    const int x0 = v->stage.slots.v[stairs].x, y0 = v->stage.slots.v[stairs].y, d0 = v->stage.slots.v[stairs].dir;
    const int depth = v->history.undoDepth();
    std::unique_ptr<EditCommand> pick = makePickArrivalCommand(*v, ref, 123, 456, (d0 + 3) % 8);
    if (pick == nullptr) return fail(err, "makePickArrivalCommand gave nothing for a new arrival");
    v->history.run(*v, std::move(pick));
    const CoreItem &s1 = v->stage.slots.v[stairs];
    if (s1.x != 123 || s1.y != 456 || s1.dir != (d0 + 3) % 8) return fail(err, "the picked arrival is not x 123, y 456 and the new facing (got " + std::to_string(s1.x) + ", " + std::to_string(s1.y) + ", " + std::to_string(s1.dir) + "; was " + std::to_string(x0) + ", " + std::to_string(y0) + ", " + std::to_string(d0) + ")");
    if (v->history.undoDepth() != depth + 1) return fail(err, "picking the arrival is not one undo step");
    v->history.undo(*v);
    const CoreItem &s2 = v->stage.slots.v[stairs];
    if (s2.x != x0 || s2.y != y0 || s2.dir != d0) return fail(err, "undo did not bring the arrival back");
    if (makePickArrivalCommand(*v, ref, x0, y0, d0) != nullptr) return fail(err, "picking the same arrival made a command");
    v->history.run(*v, makePickArrivalCommand(*v, ref, 99999, -5, 9)); // the game's pixels are 0..8191 and the facings 0..7
    const CoreItem &s3 = v->stage.slots.v[stairs];
    if (s3.x != 8191 || s3.y != 0 || s3.dir != 7) return fail(err, "an arrival outside the map was not clamped to 8191, 0 and facing 7");
    v->history.undo(*v);
    std::printf("studio: connections: pick arrival ok (one undo step, clamped to 0..8191 and 0..7)\n");

    // ---- 4. ways in: the originals' exits (named by mode) and the mods' exits (named by stage) ----
    waysInInvalidate();
    const std::vector<WayIn> &into330 = waysInto("330", &browser);
    int fromOriginals = 0;
    for (const WayIn &w : into330)
        if (w.fromMod == kOriginalMod) fromOriginals++;
    if (fromOriginals < 3) return fail(err, "only " + std::to_string(fromOriginals) + " exits of the originals arrive at stage 330 (expected several)");
    const WayIn *park = findWay(into330, "training-field", "lower", "park");
    if (park == nullptr || park->x != 952 || park->y != 412) return fail(err, "the mod's exit park (arrives at 952, 412) is not listed as a way into stage 330");
    const WayIn *up = findWay(waysInto("training-field:upper", &browser), "training-field", "lower", "stairs-up");
    if (up == nullptr || up->x != x0 || up->y != y0 || up->dir != d0 || up->kind != PlaceKind::Exit) return fail(err, "stairs-up is not listed as a way into training-field:upper with its arrival");
    if (!waysInto("training-field:lower", &browser).empty() && findWay(waysInto("training-field:lower", &browser), "training-field", "lower", "stairs-up") != nullptr)
        return fail(err, "stairs-up is listed as a way into its own stage");
    if (connectionExitsRewritten(0) || !connectionExitsRewritten(830) || !connectionExitsRewritten(870)) return fail(err, "the stages whose exits the game rewrites are not named");
    for (const WayIn &w : into330)
        if (w.fromMod == kOriginalMod && connectionExitsRewritten(std::atoi(w.fromName.c_str() + 1))) return fail(err, "a placeholder exit of a seabed or tunnel stage is listed");
    std::printf("studio: connections: ways in ok (%d exits of the originals into stage 330, mod exits into 330 and training-field:upper)\n", fromOriginals);

    // ---- 3. the way back: an exit in the target mod stage that returns here; an original target is refused ----
    std::string mod, name, why;
    if (!wayBackTarget(*v, ref, mod, name, why) || mod != "training-field" || name != "upper") return fail(err, "the target of stairs-up is not training-field:upper (" + why + ")");
    WayBack spec;
    if (!wayBackSpec(*v, ref, spec, why)) return fail(err, "no way back for stairs-up: " + why);
    float cx = 0, cy = 0;
    itemCentre(*v, ref, &cx, &cy);
    if (spec.sourceKey != "training-field:lower" || spec.centreX != x0 || spec.centreY != y0 || spec.backX != static_cast<int>(cx) || spec.backY != static_cast<int>(cy))
        return fail(err, "the way back does not arrive at the middle of stairs-up or leave from the arrival point");
    std::string load;
    std::unique_ptr<StageView> target = openStageView(mod, name, stageFolder(mod, name), load);
    if (target == nullptr) return fail(err, "could not open the target stage: " + load);
    const int before = target->stage.slots.n, targetDepth = target->history.undoDepth();
    std::unique_ptr<EditCommand> back = makeWayBackCommand(*target, spec);
    if (back == nullptr) return fail(err, "makeWayBackCommand gave nothing");
    target->history.run(*target, std::move(back));
    if (target->stage.slots.n != before + 1 || target->history.undoDepth() != targetDepth + 1) return fail(err, "the way back is not one new slot in one undo step");
    const CoreItem &nb = target->stage.slots.v[target->stage.slots.n - 1];
    if (connectionTargetText(nb) != "training-field:lower" || nb.x != spec.backX || nb.y != spec.backY || nb.dir != spec.backDir)
        return fail(err, "the way back does not lead to training-field:lower at the middle of stairs-up");
    if (!nb.hasArea || spec.centreX < nb.area.x || spec.centreX > nb.area.x + nb.area.w || spec.centreY < nb.area.y || spec.centreY > nb.area.y + nb.area.h)
        return fail(err, "the way back's rectangle does not cover the arrival point");
    if (!nb.area.hasFacing || nb.area.facing != spec.facing) return fail(err, "the way back does not open facing back the way the player came");
    if (!(target->selected == ItemRef{ItemKind::Slot, target->stage.slots.n - 1})) return fail(err, "the new way back is not selected");
    target->history.undo(*target);
    if (target->stage.slots.n != before) return fail(err, "undo did not take the way back out");
    // The buttons' request: open the target, add the way back there and bring the arrival point to the middle.
    connectionsRequestOpen(mod, name, spec.centreX, spec.centreY, &spec);
    connectionsAfterOpen(*target);
    if (target->stage.slots.n != before + 1 || !target->centrePending || static_cast<int>(target->centreX) != spec.centreX || static_cast<int>(target->centreY) != spec.centreY)
        return fail(err, "the open request did not add the way back and centre the arrival point");
    if (connectionsNotice(*target).empty()) return fail(err, "the unsaved way back has no notice");
    const int parkSlot = slotIndex(*v, "park"); // an original target cannot take it: it is read-only
    if (parkSlot < 0 || wayBackTarget(*v, ItemRef{ItemKind::Slot, parkSlot}, mod, name, why) || why.empty()) return fail(err, "the way back to an original stage was not refused with a reason");
    std::printf("studio: connections: way back ok (one slot in %s:%s, selected, an original target refused: %s)\n", "training-field", "upper", why.c_str());
    std::printf("studio: connections script ok\n");
    return true;
}
