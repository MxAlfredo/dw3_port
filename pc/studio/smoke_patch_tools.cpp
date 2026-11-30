// The headless proof of the patch tools; see smoke_patch_tools.h.
#include "smoke_patch_tools.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

#include "behaviour.h"
#include "edit_commands.h"
#include "inspector.h"
#include "modes.h"
#include "pieces.h"
#include "places.h"
#include "process_launch.h"
#include "session_copy.h"
#include "stage_browser.h"
#include "stage_copy.h"
#include "i18n.h"
#include "tools.h"

namespace {

const char *const kMod = "w20-patch-tools", *const kModZone = "w20-patch-tools-zone";

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool run(StageView &v, std::unique_ptr<EditCommand> cmd, const std::string &what, std::string &err) {
    if (cmd == nullptr) return fail(err, "no command for: " + what);
    v.history.run(v, std::move(cmd));
    return true;
}

bool contains(const std::vector<Tool> &tools, Tool t) {
    for (Tool x : tools)
        if (x == t) return true;
    return false;
}

std::vector<Tool> offeredByAnyMode() {
    std::vector<Tool> out;
    for (int m = 0; m < static_cast<int>(Mode::Count); m++)
        for (Tool t : modeToolsOffered(static_cast<Mode>(m)))
            if (!contains(out, t)) out.push_back(t);
    return out;
}

std::string fileOf(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool runChild(const std::vector<std::string> &args, int seconds, int &code, std::string &out, std::string &err) {
    ChildProcess child;
    std::string why;
    if (!child.start(args, {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}}, why)) return fail(err, "the process did not start: " + why);
    const auto t0 = std::chrono::steady_clock::now();
    while (child.poll(out)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(seconds)) {
            child.cancel();
            return fail(err, "the process did not finish in " + std::to_string(seconds) + " s");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    code = child.exitCode();
    return true;
}

// Create patch of the original `name` in the scratch mod and open it as a patch.
std::unique_ptr<StageView> makePatch(const char *mod, const std::string &name, const std::string &modsDir, std::string &err) {
    const std::string dir = originalStageFolder(name);
    std::string oerr;
    std::unique_ptr<StageView> orig = dir.empty() ? nullptr : openOriginalStageView(name, dir, oerr);
    if (orig == nullptr) {
        err = "original " + name + ": " + (dir.empty() ? std::string("the data folder is unknown") : oerr);
        return nullptr;
    }
    CopyResult made;
    if (!createPatchOfOriginal(*orig, mod, true, modsDir, made)) {
        err = "Create patch of " + name + ": " + made.error;
        return nullptr;
    }
    if (made.existed) {
        err = std::string("the scratch mod ") + mod + " already has a patch of " + name + ": run this proof on a fresh DW3_USER_DIR";
        return nullptr;
    }
    std::unique_ptr<StageView> p = openPatchStageView(mod, name, made.dir, oerr);
    if (p == nullptr) err = "the new patch of " + name + " does not open: " + oerr;
    return p;
}

bool reopenPatch(std::unique_ptr<StageView> &pv, std::string &err) {
    const std::string mod = pv->mod, name = pv->name, dir = pv->dir;
    std::unique_ptr<StageView> nv = openPatchStageView(mod, name, dir, err);
    if (nv == nullptr) return false;
    pv = std::move(nv);
    return true;
}

bool hasMember(const ExtJson *o, const char *key) { return o != nullptr && extJsonGet(o, key) != nullptr; }

} // namespace

bool runPatchToolsTest(const std::string &modsDir, const std::function<bool(const StageView &, int, std::vector<std::string> &, std::string &)> &buildCommand, std::string &err) {
    int step = 0;
    auto say = [&step](const std::string &what) { std::printf("studio: patch tools %d: %s\n", ++step, what.c_str()); };

    // 1. Create patch of s330 in a scratch mod
    std::unique_ptr<StageView> pv = makePatch(kMod, "s330", modsDir, err);
    if (pv == nullptr) return false;
    StageView *v = pv.get();
    if (!v->patch || v->readOnly) return fail(err, "the patch opened as an original");
    say("Create patch of s330 -> " + v->dir + "/stage.json opens as \"" + trf("Patch of %s", v->name.c_str()) + "\"");

    // 2. the tools: only the ones that add; every other one says why and what to do
    toolsSetStage(false, true);
    const std::vector<Tool> offered = offeredByAnyMode();
    for (Tool good : {Tool::Select, Tool::Actor, Tool::Exit, Tool::HiddenSpot})
        if (!contains(offered, good)) return fail(err, std::string("a patch lacks ") + toolInfo(good).name);
    for (Tool bad : {Tool::FloorBrush, Tool::AreaBrush, Tool::Spawn, Tool::Piece, Tool::Texture}) {
        if (contains(offered, bad)) return fail(err, std::string("a patch offers ") + toolInfo(bad).name);
        const std::string why = toolLockedReason(bad);
        if (why.size() < 40) return fail(err, std::string(toolInfo(bad).name) + " is off without saying why and what to do instead: \"" + why + "\"");
    }
    for (Tool good : {Tool::Select, Tool::Actor, Tool::Exit, Tool::HiddenSpot})
        if (!toolLockedReason(good).empty()) return fail(err, std::string(toolInfo(good).name) + " is offered but has a lock reason");
    say("the patch offers Select, Actor, Exit and Kick tree; Floor brush, Battle zone brush, Spawn, Pieces and Texture are off, each with a reason and what to do");

    // 3. one of each thing a patch adds
    const int firstActor = v->patchOriginal[static_cast<int>(ItemKind::Actor)], firstSlot = v->patchOriginal[static_cast<int>(ItemKind::Slot)];
    const int firstEvent = v->patchOriginal[static_cast<int>(ItemKind::Event)];
    if (!run(*v, makePlaceItemCommand(*v, ItemKind::Actor, 944, 1010), "actor", err)) return false;
    const ItemRef actor = v->selected;
    if (!run(*v, makeAddTalkCommand(*v, actor, "Hello from a patch.", nullptr), "talk", err)) return false;
    int x = 120;
    for (PlaceKind kind : placeableKinds()) {
        if (!run(*v, makePlaceCommand(*v, kind, x, 300, 32, 32), std::string("place ") + placeInfo(kind).label, err)) return false;
        x += 60;
    }
    for (int i = firstSlot; i < v->stage.slots.n; i++) { // the plain exit has no destination yet: give it one as the Inspector does
        const ExtJson &rest = v->stage.slots.v[i].rest;
        if (extJsonGet(&rest, "stage") != nullptr || extJsonGet(&rest, "event") != nullptr || extJsonGet(&rest, "arg") != nullptr) continue;
        if (!run(*v, makeSetTargetCommand(*v, ItemRef{ItemKind::Slot, i}, "330"), "exit target", err)) return false;
    }
    if (!run(*v, makeAddEventForSlotCommand(*v, ItemRef{ItemKind::Slot, firstSlot}), "event", err)) return false;
    if (!run(*v, makePlaceItemCommand(*v, ItemKind::HiddenSpot, 850, 975), "kick tree", err)) return false;
    // a map object: a frame of s330's own sheet (the Assets dock's Objects tab), movable, with depth and "sorted"
    const int firstObject = v->patchOriginal[static_cast<int>(ItemKind::Object)];
    const std::vector<ObjectVariant> &variants = objectVariants(330);
    if (variants.empty()) return fail(err, "s330 has no object variants in the exported data");
    {
        std::string why;
        if (!kindAddable(*v, ItemKind::Object)) return fail(err, "a patch cannot add an object");
        if (!run(*v, makePlaceObjectCommand(*v, variants[0], 600, 700, why), "object: " + why, err)) return false;
        const ItemRef obj = v->selected;
        if (obj.kind != ItemKind::Object || obj.index != firstObject || itemLocked(*v, obj) || !itemDeletable(*v, obj)) return fail(err, "the added object is locked or not deletable");
        if (!run(*v, makeEditItemCommand(*v, obj, "object depth", [](CoreItem &c) { itemSetRestNumber(c, "depth", 7); itemSetRestJson(c, "sorted", "true"); }), "object edit", err)) return false;
        if (!run(*v, makeMoveItemCommand(*v, obj, 640, 720), "object move", err)) return false;
        ObjectVariant other = variants[0];
        other.stage = 331;
        if (makePlaceObjectCommand(*v, other, 10, 10, why) != nullptr || why.empty()) return fail(err, "a patch took a frame of another stage's sheet");
    }
    const int addedActors = v->stage.actors.n - firstActor, addedSlots = v->stage.slots.n - firstSlot, addedEvents = v->stage.events.n - firstEvent;
    if (addedActors != 1 || addedSlots != static_cast<int>(placeableKinds().size()) || addedEvents < 1 || v->stage.hiddenSpots.n < 1) return fail(err, "the patch did not get one of everything");
    say("added " + std::to_string(addedActors) + " actor with a talk, " + std::to_string(addedSlots) + " places (exit, dig hole, port, fishing), " + std::to_string(addedEvents) + " event, 1 kick tree");

    // 4. an original battle zone changes through battles.patch: its rate and one fight (its number and how many fights it has stay)
    const int zones = v->patchOriginal[static_cast<int>(ItemKind::Battle)];
    int editedZone = -1;
    if (zones > 0) {
        const ItemRef zone{ItemKind::Battle, 0};
        if (itemLocked(*v, zone) || !battleZoneFixed(*v, zone)) return fail(err, "an original battle zone is locked or not fixed");
        if (kindAddable(*v, ItemKind::Battle)) return fail(err, "s330's map paints no battle zone the game lacks, yet a zone can be added");
        const int rate0 = static_cast<int>(extJsonGet(&v->stage.battles.v[0].rest, "rate")->num);
        const std::vector<BattleSlot> was = battleSlots(v->stage.battles.v[0]);
        if (was.size() != 8) return fail(err, "an original zone has " + std::to_string(was.size()) + " fights, not 8");
        if (!run(*v, makeEditItemCommand(*v, zone, "zone", [&](CoreItem &c) {
                     itemSetRestNumber(c, "rate", rate0 + 1);
                     std::vector<BattleSlot> now = battleSlots(c);
                     now[2].encounter = now[2].encounter == "5" ? "6" : "5";
                     battleSetSlots(c, now);
                 }), "battle zone", err)) return false;
        if (!itemEditedByPatch(*v, zone)) return fail(err, "an edited original zone is not marked as edited by the patch");
        editedZone = battleAreaNumber(v->stage.battles.v[0]);
        say("original battle zone " + std::to_string(editedZone) + ": rate " + std::to_string(rate0) + " -> " + std::to_string(rate0 + 1) + ", fight 3 changed (kept as a patch entry)");
    }

    // 5. valid before saving, and the same after a save and a reload
    revalidateStage(*v);
    if (v->errors != 0) {
        for (int i = 0; i < v->problems.n; i++) std::printf("studio: patch tools problem %s: %s\n", v->problems.v[i].path, v->problems.v[i].message);
        return fail(err, "the patch has " + std::to_string(v->errors) + " validation error(s)");
    }
    std::string reason;
    if (!sessionSaveStage(*v, reason)) return fail(err, "saving: " + reason);
    v->history.markClean();
    const std::string file = v->dir + "/stage.json", saved = fileOf(file);
    if (!reopenPatch(pv, err)) return false;
    v = pv.get();
    ExtJson root = {};
    if (extJsonParse(reinterpret_cast<const uint8_t *>(saved.data()), saved.size(), &root) != 0) return fail(err, "the saved patch is not JSON");
    const bool listsOk = hasMember(extJsonGet(&root, "actors"), "add") && hasMember(extJsonGet(&root, "slots"), "add") && hasMember(extJsonGet(&root, "events"), "add") &&
                         extJsonGet(&root, "hiddenSpots") != nullptr && (zones == 0 || hasMember(extJsonGet(&root, "battles"), "patch"));
    const ExtJson *objAdd = extJsonGet(extJsonGet(&root, "objects"), "add");
    const bool objectsOk = objAdd != nullptr && objAdd->t == 4 && objAdd->n == 1 && extJsonGet(&objAdd->v[0], "frame") != nullptr && static_cast<int>(extJsonGet(&objAdd->v[0], "frame")->num) == variants[0].frame &&
                           extJsonGet(&objAdd->v[0], "x") != nullptr && static_cast<int>(extJsonGet(&objAdd->v[0], "x")->num) == 640 && extJsonGet(&objAdd->v[0], "depth") != nullptr &&
                           static_cast<int>(extJsonGet(&objAdd->v[0], "depth")->num) == 7 && extJsonGet(&objAdd->v[0], "sorted") != nullptr && extJsonGet(&objAdd->v[0], "key") != nullptr &&
                           extJsonGet(&objAdd->v[0], "sheet") == nullptr && extJsonGet(&objAdd->v[0], "anim") == nullptr;
    if (!objectsOk) {
        extJsonFree(&root);
        return fail(err, "the saved patch lacks the objects.add entry (frame, x, depth 7, sorted, key):\n" + saved);
    }
    const bool noOriginals = !hasMember(&root, "background") && !hasMember(&root, "backgroundParts") && !hasMember(&root, "spawns") && !hasMember(&root, "pieces");
    extJsonFree(&root);
    if (!listsOk) return fail(err, "the saved patch lacks one of the add / patch lists:\n" + saved);
    if (!noOriginals) return fail(err, "the saved patch carries something that belongs to a stage of the mod's own");
    if (v->stage.objects.n != firstObject + 1 || itemIsOriginal(*v, ItemRef{ItemKind::Object, firstObject}) || extJsonGet(&v->stage.objects.v[firstObject].rest, "depth") == nullptr) return fail(err, "the reloaded patch lost the added object");
    if (v->stage.actors.n - firstActor != addedActors || v->stage.slots.n - firstSlot != addedSlots || v->stage.events.n - firstEvent != addedEvents) return fail(err, "the reloaded patch lost an added item");
    if (editedZone > 0 && (!itemEditedByPatch(*v, ItemRef{ItemKind::Battle, 0}) || battleAreaNumber(v->stage.battles.v[0]) != editedZone)) return fail(err, "the reloaded patch lost the battle zone change");
    revalidateStage(*v);
    if (v->errors != 0) return fail(err, "the reloaded patch has " + std::to_string(v->errors) + " validation error(s)");
    if (!sessionSaveStage(*v, reason)) return fail(err, "saving again: " + reason);
    if (fileOf(file) != saved) return fail(err, "saving the reloaded patch again changed the file");
    { // the game's own loader reads what the Studio wrote, the battles.patch entries included
        std::vector<std::string> cmd;
        std::string out, why;
        int code = -1;
        if (!buildCommand(*v, 120, cmd, why)) return fail(err, "the game's command: " + why);
        if (!runChild({cmd[0], cmd[1], "--validate-mod", kMod}, 120, code, out, err)) return false;
        if (code != 0) {
            std::printf("%s", out.c_str());
            return fail(err, "--validate-mod rejects the patch with the zone change");
        }
    }
    say("saved and reloaded: " + std::to_string(addedActors) + " actor, " + std::to_string(addedSlots) + " places, " + std::to_string(addedEvents) + " event(s), kick trees and the zone change are back; 0 errors; a second save is byte-identical");
    { // deleting the added object takes its entry out of the file; the original objects are never deleted
        if (itemDeletable(*v, ItemRef{ItemKind::Object, 0})) return fail(err, "an original object can be deleted in a patch");
        if (!run(*v, makeDeleteItemCommand(*v, ItemRef{ItemKind::Object, firstObject}), "delete the object", err)) return false;
        if (!sessionSaveStage(*v, reason)) return fail(err, "saving after deleting the object: " + reason);
        {
            const std::string after = fileOf(file);
            ExtJson aroot = {};
            if (extJsonParse(reinterpret_cast<const uint8_t *>(after.data()), after.size(), &aroot) != 0) return fail(err, "the patch saved after the delete is not JSON");
            const bool gone = extJsonGet(extJsonGet(&aroot, "objects"), "add") == nullptr;
            extJsonFree(&aroot);
            if (!gone) return fail(err, "the deleted object is still in the file");
        }
        v->history.undo(*v);
        if (!sessionSaveStage(*v, reason)) return fail(err, "saving after undo: " + reason);
        if (fileOf(file) != saved) return fail(err, "undoing the delete did not give back the saved file");
        say("a map object (frame " + std::to_string(variants[0].frame) + " of s330's sheet, depth 7, sorted) is saved as objects.add and comes back; deleting it takes it out of the file");
    }
    if (zones > 0) { // Revert to original takes the zone back to the game's values: nothing of it stays in the file
        if (!run(*v, makeRevertItemCommand(*v, ItemRef{ItemKind::Battle, 0}), "revert the zone", err)) return false;
        if (itemEditedByPatch(*v, ItemRef{ItemKind::Battle, 0})) return fail(err, "Revert to original left the zone edited");
        if (!sessionSaveStage(*v, reason)) return fail(err, "saving after the revert: " + reason);
        if (fileOf(file).find("\"battles\"") != std::string::npos && fileOf(file).find("\"patch\"") != std::string::npos && fileOf(file).find("\"area\": " + std::to_string(editedZone)) != std::string::npos)
            return fail(err, "Revert to original left an entry of the zone in the file");
        say("Revert to original takes the zone back and its entry leaves the file");
    }

    // 6. a stage whose map paints a battle zone the game has no fights for (s825: area 1, no list): the patch adds it, as battles.add without a "key"
    std::unique_ptr<StageView> av = makePatch(kModZone, "s825", modsDir, err);
    if (av == nullptr) return false;
    if (av->stage.battles.n != 0 || !nextBattleAreaOnMap(*av)) return fail(err, "s825 does not paint a battle zone the game lacks (the data changed?)");
    const std::vector<std::string> actions = inspectorStageActions(*av);
    if (actions.size() != 1 || actions[0] != "Add battle zone") return fail(err, "the patch does not offer \"Add battle zone\" (and only that)");
    if (!run(*av, makeAddBattleZoneCommand(*av), "add battle zone", err)) return false;
    if (kindAddable(*av, ItemKind::Battle)) return fail(err, "a second zone can be added though the map paints only the first");
    revalidateStage(*av);
    if (av->errors != 0) {
        for (int i = 0; i < av->problems.n; i++) std::printf("studio: patch tools problem %s: %s\n", av->problems.v[i].path, av->problems.v[i].message);
        return fail(err, "the s825 patch has " + std::to_string(av->errors) + " validation error(s)");
    }
    if (!sessionSaveStage(*av, reason)) return fail(err, "saving s825: " + reason);
    const std::string afile = av->dir + "/stage.json", atext = fileOf(afile);
    if (atext.find("\"add\"") == std::string::npos || atext.find("\"area\": 1") == std::string::npos || atext.find("\"key\"") != std::string::npos) return fail(err, "the s825 patch file is not a battles.add without a key:\n" + atext);
    if (!reopenPatch(av, err)) return false;
    if (av->stage.battles.n != 1 || battleAreaNumber(av->stage.battles.v[0]) != 1 || itemIsOriginal(*av, ItemRef{ItemKind::Battle, 0})) return fail(err, "the reloaded s825 patch lost the added zone");
    revalidateStage(*av);
    if (av->errors != 0) {
        for (int i = 0; i < av->problems.n; i++) std::printf("studio: patch tools problem %s: %s\n", av->problems.v[i].path, av->problems.v[i].message);
        std::printf("%s\n", fileOf(av->dir + "/stage.json").c_str());
        return fail(err, "the reloaded s825 patch has errors");
    }
    say("s825: the map paints zone 1 and the game has no fights for it: the patch adds it (battles.add, area 1, no key), saved and reloaded with 0 errors");

    // 7. the game's validator accepts the mod
    std::vector<std::string> args;
    if (!buildCommand(*pv, 120, args, reason)) return fail(err, "the game's command: " + reason);
    std::string out;
    int code = -1;
    for (const char *mod : {kMod, kModZone}) {
        out.clear();
        if (!runChild({args[0], args[1], "--validate-mod", mod}, 120, code, out, err)) return false;
        std::printf("studio: patch tools: --validate-mod %s exited with %d\n", mod, code);
        if (code != 0) {
            std::printf("%s", out.c_str());
            return fail(err, "--validate-mod found errors in the patches");
        }
    }
    toolsSetStage(false, false);
    std::printf("studio: patch tools script ok\n");
    return true;
}
