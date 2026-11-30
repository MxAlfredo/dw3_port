// The headless proof of the Studio's defaults; see smoke_defaults.h.
#include "smoke_defaults.h"

#include <chrono>
#include <cstdio>
#include <sstream>
#include <thread>

#include "behaviour.h"
#include "edit_commands.h"
#include "places.h"
#include "../core/stage_vocab.h"
#include "process_launch.h"
#include "session_copy.h"
#include "smoke_edit.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool run(StageView &v, std::unique_ptr<EditCommand> cmd, const std::string &what, std::string &err) {
    if (cmd == nullptr) return fail(err, "no command for: " + what);
    v.history.run(v, std::move(cmd));
    return true;
}

// Runs the command line with the headless environment; returns its exit code and output.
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

// The first line of `out` that says the game or the validator refused something.
std::string refusal(const std::string &out) {
    std::istringstream ss(out);
    std::string line;
    while (std::getline(ss, line))
        if (line.find("rejected") != std::string::npos || line.find("unknown key") != std::string::npos) return line;
    return "";
}

} // namespace

bool runDefaultsTest(std::unique_ptr<StageView> &pv, const std::function<bool(int, std::vector<std::string> &, std::string &)> &buildCommand, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-defaults needs a mod stage");
    int step = 0;
    auto say = [&step](const char *what) { std::printf("studio: defaults %d: %s\n", ++step, what); };

    // 1. a battle zone: the area brush's first stroke makes the entry; its fights are the defaults of BattleSlot (the "+ fight" button too)
    if (!run(*v, makePaintAreaCommand(*v, makePaintRectCommand(*v, LAYER_AREAS, 400, 300, 32, 32, 1), 1), "area brush", err)) return false;
    if (v->stage.battles.n != 1) return fail(err, "the area brush did not make the battle entry");
    if (!run(*v, makeEditItemCommand(*v, ItemRef{ItemKind::Battle, 0}, "add a fight", [](CoreItem &c) {
                 std::vector<BattleSlot> slots = battleSlots(c);
                 slots.push_back(BattleSlot{"1", 1}); // what "+ fight" and "reset" push
                 battleSetSlots(c, slots);
             }), "add a fight", err)) return false;
    const std::vector<BattleSlot> fights = battleSlots(v->stage.battles.v[0]);
    if (fights.size() < 2) return fail(err, "the battle zone has no fights");
    for (const BattleSlot &f : fights)
        if (coreBattleMusicBank(f.music) == 0) return fail(err, "a default fight has the music " + std::to_string(f.music) + ", which names no sound bank");
    say("a battle zone with its fights: every music names a sound bank");

    // 2. the prize rows of the hidden spots
    if (!run(*v, makePlaceItemCommand(*v, ItemKind::HiddenSpot, 300, 310), "hidden spot", err)) return false;
    PrizeRow enc, item, none;
    enc.encounter = "1";
    item.kind = PrizeRow::Item;
    item.item = "dw3:item/1";
    none.kind = PrizeRow::Nothing;
    if (coreBattleMusicBank(enc.music) == 0) return fail(err, "a default prize row has a music that names no sound bank");
    if (!run(*v, makeSetSpotPrizesCommand(*v, 0, {enc, item, none}), "common prizes", err)) return false;
    if (!run(*v, makeSetSpotPrizesCommand(*v, 1, {enc}), "rare prizes", err)) return false;
    say("a hidden spot with a common and a rare prize table");

    // 3. every place the Place tool makes, each on its own rectangle of the stage
    int x = 40;
    for (PlaceKind kind : placeableKinds()) {
        if (!run(*v, makePlaceCommand(*v, kind, x, 40, 24, 24), std::string("place ") + placeInfo(kind).label, err)) return false;
        x += 40;
        if (x > v->mapW - 40) return fail(err, "the blank stage is too small for every kind of place");
    }
    // a slot that leads nowhere is an error the Problems panel and the Test button say ("the exit has no target"): give each a stage as the Inspector does
    revalidateStage(*v);
    bool saidNoTarget = false;
    for (int i = 0; i < v->problems.n; i++) saidNoTarget |= std::string(v->problems.v[i].path).find("/stage") != std::string::npos && !v->problems.v[i].warning;
    for (int i = 0; i < v->stage.slots.n; i++) {
        const ExtJson &rest = v->stage.slots.v[i].rest;
        if (extJsonGet(&rest, "stage") != nullptr || extJsonGet(&rest, "event") != nullptr || extJsonGet(&rest, "arg") != nullptr) continue;
        if (!run(*v, makeSetTargetCommand(*v, ItemRef{ItemKind::Slot, i}, "330"), "exit target", err)) return false;
    }
    std::printf("studio: defaults: %d places placed; an exit without a target was %s\n", v->stage.slots.n, saidNoTarget ? "reported as a problem" : "not reported");
    say("one place of every kind");

    // 4. a spawn, an actor with a talk, an event
    if (!run(*v, makePlaceItemCommand(*v, ItemKind::Spawn, 200, 200), "spawn", err)) return false;
    if (!run(*v, makePlaceItemCommand(*v, ItemKind::Actor, 260, 200), "actor", err)) return false;
    const ItemRef actor = v->selected;
    if (!run(*v, makeAddTalkCommand(*v, actor, "Hello.", nullptr), "talk", err)) return false;
    ItemRef slotRef{ItemKind::Slot, 0};
    if (!run(*v, makeAddEventForSlotCommand(*v, slotRef), "event for an exit", err)) return false;
    say("a spawn, an actor with a talk, an event");

    // 5. the rows a new "start-battle" action starts with
    const Row battle = defaultRow("start-battle", v->mod, SCV_ACTION);
    if (battle.a.size() != 4 || !battle.a[3].num || coreBattleMusicBank(static_cast<long>(battle.a[3].n)) == 0)
        return fail(err, "a new start-battle row starts with a music that names no sound bank");
    say("a new start-battle row names a battle music");

    // 6. save, reload, validate
    revalidateStage(*v);
    if (v->errors != 0) {
        for (int i = 0; i < v->problems.n; i++) std::printf("studio: defaults problem %s: %s\n", v->problems.v[i].path, v->problems.v[i].message);
        return fail(err, "the stage the defaults made has " + std::to_string(v->errors) + " validation error(s)");
    }
    const std::string mod = v->mod, name = v->name;
    std::string reason;
    // the Save command of the Studio: the stage and the texts of its talks (the game refuses a talk whose text is not in the mod's file)
    if (!sessionSaveStage(*v, reason)) return fail(err, "saving: " + reason);
    v->history.markClean();
    if (!smokeReopen(pv, err)) return false;
    v = pv.get();
    CoreProblems problems = {};
    const int errors = coreStageValidate(&v->stage, &problems);
    for (int i = 0; i < problems.n; i++) std::printf("studio: defaults %s %s: %s\n", problems.v[i].warning ? "warning" : "problem", problems.v[i].path, problems.v[i].message);
    coreProblemsFree(&problems);
    if (errors != 0) return fail(err, "the saved stage has " + std::to_string(errors) + " error(s) from coreStageValidate");
    std::printf("studio: defaults: saved and reloaded, %d battle(s), %d slot(s), %d actor(s), %d event(s), %d hidden spot(s): 0 errors\n", v->stage.battles.n, v->stage.slots.n,
                v->stage.actors.n, v->stage.events.n, v->stage.hiddenSpots.n);

    // 7. the game's validator and the game itself
    std::vector<std::string> args;
    if (!buildCommand(120, args, reason)) return fail(err, "the game's command: " + reason);
    std::string out;
    int code = -1;
    const std::vector<std::string> validate = {args[0], args[1], "--validate-mod", mod};
    if (!runChild(validate, 120, code, out, err)) return false;
    std::printf("studio: defaults: --validate-mod %s exited with %d\n", mod.c_str(), code);
    if (code != 0) {
        std::printf("%s", out.c_str());
        return fail(err, "--validate-mod found errors in the stage the defaults made");
    }
    out.clear();
    if (!runChild(args, 180, code, out, err)) return false;
    const std::string bad = refusal(out);
    std::printf("studio: defaults: the game started on %s:%s and exited with %d%s%s\n", mod.c_str(), name.c_str(), code, bad.empty() ? "" : "; it said: ", bad.c_str());
    if (!bad.empty() || code != 0) {
        std::printf("%s", out.c_str());
        return fail(err, "the game did not run the stage the defaults made");
    }
    std::printf("studio: defaults script ok\n");
    return true;
}
