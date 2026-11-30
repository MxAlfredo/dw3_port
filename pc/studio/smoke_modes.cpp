// The headless proof of the editing modes; see smoke_modes.h.
#include "smoke_modes.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "inspector.h"
#include "modes.h"
#include "stage_browser.h"
#include "stage_copy.h"
#include "tools.h"
#include "i18n.h"
#include "theme.h"
#include "ui_scale.h"
#include "process_launch.h"
#include <chrono>
#include <thread>

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string names(const std::vector<Tool> &tools) {
    std::string out;
    for (Tool t : tools) out += (out.empty() ? "" : ",") + std::string(toolInfo(t).name);
    return out;
}

std::string join(const std::vector<std::string> &v) {
    std::string out;
    for (const std::string &s : v) out += (out.empty() ? "" : ",") + s;
    return out;
}

bool contains(const std::vector<Tool> &tools, Tool t) {
    for (Tool x : tools)
        if (x == t) return true;
    return false;
}

// Every tool any mode offers on the stage the tools were last told about.
std::vector<Tool> offeredByAnyMode() {
    std::vector<Tool> out;
    for (int m = 0; m < static_cast<int>(Mode::Count); m++)
        for (Tool t : modeToolsOffered(static_cast<Mode>(m)))
            if (!contains(out, t)) out.push_back(t);
    return out;
}

} // namespace

bool runModesTest(std::unique_ptr<StageView> &pv, const std::string &modsDir, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-modes needs a mod stage (run it on a scratch copy of training-field:lower)");

    // ---- every mode offers exactly its tools ----
    toolsSetStage(false, false);
    const std::vector<Tool> expected[] = {
        {Tool::Select, Tool::FloorBrush, Tool::AreaBrush, Tool::Texture}, // Terrain: the brushes, never pieces
        {Tool::Select, Tool::HiddenSpot, Tool::Piece},                    // Objects: pieces and hidden spots
        {Tool::Select, Tool::Spawn, Tool::Actor, Tool::Exit},             // Characters & events: who and what happens (W17: no second place for a tool)
        {Tool::Select},                                                                  // Story
        {Tool::Select},                                                                  // Test
    };
    for (int m = 0; m < static_cast<int>(Mode::Count); m++) {
        const std::vector<Tool> got = modeToolsOffered(static_cast<Mode>(m));
        if (got != expected[m]) return fail(err, std::string("mode ") + modeName(static_cast<Mode>(m)) + " offers " + names(got) + ", expected " + names(expected[m]));
        std::printf("studio: modes: %s offers %s\n", modeName(static_cast<Mode>(m)), names(got).c_str());
    }

    // ---- W17: nothing is offered twice, and no tool is called "Place" (the exit tool says what it makes) ----
    {
        for (int t = 0; t < static_cast<int>(Tool::Count); t++) {
            int modes = 0;
            for (int m = 0; m < static_cast<int>(Mode::Count); m++)
                if (modeHasTool(static_cast<Mode>(m), static_cast<Tool>(t)) && static_cast<Tool>(t) != Tool::Select) modes++;
            if (modes > 1) return fail(err, std::string("the tool ") + toolInfo(static_cast<Tool>(t)).name + " is offered by " + std::to_string(modes) + " modes");
            if (std::string(toolInfo(static_cast<Tool>(t)).name) == "Place") return fail(err, "a tool is still called Place");
        }
        toolState().placeKind = PlaceKind::Exit;
        if (toolLabel(Tool::Exit) != tr("Exit")) return fail(err, "the exit tool's label is \"" + toolLabel(Tool::Exit) + "\", expected the translated \"Exit\" (\"" + tr("Exit") + "\")");
        if (toolLabel(Tool::Spawn) != tr("Spawn point") || toolLabel(Tool::Actor) != tr("Actor")) return fail(err, "the Spawn / Actor tools do not say what they make");
        if (std::string(toolIcon(Tool::Exit)) != themeKindIcon(ItemKind::Slot) || std::string(toolIcon(Tool::Spawn)) != themeKindIcon(ItemKind::Spawn) ||
            std::string(toolIcon(Tool::Actor)) != themeKindIcon(ItemKind::Actor) || std::string(toolIcon(Tool::HiddenSpot)) != themeKindIcon(ItemKind::HiddenSpot))
            return fail(err, "a tool's icon is not the icon of the kind it makes");
        toolState().placeKind = PlaceKind::DigHole;
        if (toolLabel(Tool::Exit) != tr("Dig hole")) return fail(err, "the place tool does not take the name of the kind chosen");
        toolState().placeKind = PlaceKind::Exit;
        std::printf("studio: modes: no tool in two modes, none called Place; the exit tool says \"%s\" and uses the exit's icon\n", toolLabel(Tool::Exit).c_str());
    }

    // ---- a tool shortcut switches to a mode that has the tool; a mode change drops a tool the mode lacks ----
    setMode(Mode::Terrain);
    toolChoose(Tool::Actor);
    if (currentMode() != Mode::Events || activeTool() != Tool::Actor) return fail(err, "choosing Actor in Terrain did not switch to Characters & events");
    toolChoose(Tool::FloorBrush);
    if (currentMode() != Mode::Terrain || activeTool() != Tool::FloorBrush) return fail(err, "choosing the Floor brush in Characters & events did not switch to Terrain");
    toolChoose(Tool::HiddenSpot);
    if (currentMode() != Mode::Objects) return fail(err, "choosing Hidden spots did not switch to Objects");
    setMode(Mode::Story);
    toolChoose(Tool::Select);
    if (currentMode() != Mode::Story || activeTool() != Tool::Select) return fail(err, "choosing Select left the Story mode");
    setMode(Mode::Events);
    toolChoose(Tool::Spawn);
    setMode(Mode::Terrain);
    if (activeTool() != Tool::Select) return fail(err, "a mode without the active tool should fall back to Select");
    std::printf("studio: modes: a tool's key switches to the first mode that has it (Actor -> Characters & events, Floor brush -> Terrain, Hidden spots -> Objects); a mode without the tool falls back to Select\n");

    // ---- the selection survives every mode; the mode is kept for the next session ----
    v->selected = ItemRef{ItemKind::Actor, 0};
    for (int m = 0; m < static_cast<int>(Mode::Count); m++) {
        setMode(static_cast<Mode>(m));
        if (!(v->selected == ItemRef{ItemKind::Actor, 0})) return fail(err, "the selection changed with the mode");
        if (uiPrefMode() != m) return fail(err, "the mode was not kept for the next session");
    }
    setMode(Mode::Terrain);
    std::printf("studio: modes: the selected actor stays selected through all %d modes; the mode is kept in studio.ini\n", static_cast<int>(Mode::Count));

    // ---- the Inspector's groups for an actor, a slot and a hidden spot are data ----
    {
        const std::vector<std::string> actor = inspectorGroupsFor(*v, ItemRef{ItemKind::Actor, 0});
        const std::vector<std::string> head(actor.begin(), actor.begin() + std::min<size_t>(actor.size(), 4));
        if (join(head) != "Position,Appearance,Behaviour,Notes") return fail(err, "an actor's groups are " + join(actor) + ", expected Position,Appearance,Behaviour,Notes first");
        if (v->stage.slots.n == 0 || v->stage.hiddenSpots.n == 0) return fail(err, "the stage has no exit or hidden spot to check");
        const std::vector<std::string> slot = inspectorGroupsFor(*v, ItemRef{ItemKind::Slot, 0});
        if (slot.empty() || (slot[0] != "Exit" && slot[0] != "Destination" && slot[0] != "Spot values") || join(slot).find("Notes") == std::string::npos) return fail(err, "a slot's groups are " + join(slot));
        const std::vector<std::string> spot = inspectorGroupsFor(*v, ItemRef{ItemKind::HiddenSpot, 0});
        if (join(spot).find("Notes") != std::string::npos || join(spot).find("Position") == std::string::npos) return fail(err, "a hidden spot's groups are " + join(spot));
        if (!inspectorGroupsFor(*v, ItemRef{ItemKind::Actor, 9999}).empty()) return fail(err, "a stale reference should have no groups");
        std::printf("studio: modes: Inspector groups: actor [%s]; exit [%s]; hidden spot [%s]\n", join(actor).c_str(), join(slot).c_str(), join(spot).c_str());
        if (!inspectorStageActions(*v).empty() || !inspectorBadge(*v).empty()) return fail(err, "a mod's own stage has no badge and no stage action");
    }

    // ---- an original stage: Select (+ Pieces), the badge and "Create patch" ----
    {
        const std::string dir = originalStageFolder("s330");
        std::string oerr;
        std::unique_ptr<StageView> orig = dir.empty() ? nullptr : openOriginalStageView("s330", dir, oerr);
        if (orig == nullptr) return fail(err, "original s330: " + (dir.empty() ? std::string("the data folder is unknown") : oerr));
        toolsSetStage(true, false);
        const std::vector<Tool> any = offeredByAnyMode();
        if (any.size() != 2 || !contains(any, Tool::Select) || !contains(any, Tool::Piece)) return fail(err, "an original offers " + names(any) + ", expected Select and Pieces only");
        if (modeToolsOffered(Mode::Events) != std::vector<Tool>{Tool::Select}) return fail(err, "an original offers more than Select in Characters & events");
        toolChoose(Tool::FloorBrush);
        if (activeTool() != Tool::Select) return fail(err, "the Floor brush is usable on an original");
        const std::vector<std::string> actions = inspectorStageActions(*orig);
        if (actions.size() != 1 || actions[0] != "Create patch") return fail(err, "an original's actions are " + join(actions) + ", expected Create patch");
        if (inspectorBadge(*orig) != tr("Original (read-only)")) return fail(err, "the original's badge is \"" + inspectorBadge(*orig) + "\"");
        std::printf("studio: modes: original s330 offers %s; badge \"%s\"; the one action is \"%s\"\n", names(any).c_str(), inspectorBadge(*orig).c_str(), actions[0].c_str());

        // Create patch: the smallest patch in a new mod, opened as a patch; a second one finds the first
        CopyResult made;
        if (!createPatchOfOriginal(*orig, "w11-modes-test", true, modsDir, made)) return fail(err, "Create patch: " + made.error);
        if (made.existed) return fail(err, "a new mod cannot already have the patch");
        std::ifstream f(made.dir + "/stage.json");
        std::stringstream text;
        text << f.rdbuf();
        if (text.str().find("\"stage-patch-v1\"") == std::string::npos) return fail(err, "the patch file is not a stage-patch-v1");
        std::unique_ptr<StageView> opened = openPatchStageView("w11-modes-test", "s330", made.dir, oerr);
        if (opened == nullptr || !opened->patch) return fail(err, "the new patch does not open as a patch: " + oerr);
        CopyResult again;
        if (!createPatchOfOriginal(*orig, "w11-modes-test", true, modsDir, again) || !again.existed) return fail(err, "Create patch twice should find the first patch");
        std::printf("studio: modes: Create patch wrote %s/stage.json (%zu bytes), it opens as \"%s\" and a second Create patch finds it\n", made.dir.c_str(), text.str().size(), inspectorBadge(*opened).c_str());
        if (inspectorBadge(*opened) != trf("Patch of %s", "s330")) return fail(err, "the patch's badge is \"" + inspectorBadge(*opened) + "\"");
    }

    // ---- a patch: only the tools that add ----
    {
        const std::string dir = stageFolder("betamon-pack", "s330");
        std::string oerr;
        std::unique_ptr<StageView> patch = dir.empty() ? nullptr : openPatchStageView("betamon-pack", "s330", dir, oerr);
        if (patch == nullptr) return fail(err, "betamon-pack:s330: " + (dir.empty() ? std::string("not found") : oerr));
        toolsSetStage(false, true);
        const std::vector<Tool> any = offeredByAnyMode();
        for (Tool bad : {Tool::FloorBrush, Tool::AreaBrush, Tool::Spawn, Tool::Texture, Tool::Piece})
            if (contains(any, bad)) return fail(err, std::string("a patch offers ") + toolInfo(bad).name);
        for (Tool good : {Tool::Select, Tool::Actor, Tool::Exit, Tool::HiddenSpot})
            if (!contains(any, good)) return fail(err, std::string("a patch lacks ") + toolInfo(good).name);
        if (!inspectorStageActions(*patch).empty()) return fail(err, "a patch has no Create patch action");
        std::printf("studio: modes: patch s330 offers %s; badge \"%s\"\n", names(any).c_str(), inspectorBadge(*patch).c_str());
    }
    toolsSetStage(false, false);
    setMode(Mode::Terrain);
#ifndef _WIN32
    { // Test starts one game at a time: the handle of a running child says "running" until it ends (L91)
        std::string why;
        long long h = 0;
        if (!launchProcess({"/bin/sh", "-c", "sleep 1"}, {}, false, nullptr, why, &h) || h == 0) return fail(err, "a child to watch could not start: " + why);
        if (!processRunning(h)) return fail(err, "a child that sleeps 1 s is not running right after it started");
        int waited = 0;
        while (processRunning(h) && waited < 50) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            waited++;
        }
        if (processRunning(h)) return fail(err, "a child that sleeps 1 s still runs after 5 s");
        if (processRunning(0)) return fail(err, "no handle reads as running");
        std::printf("studio: modes: a Test child reads as running until it ends (%d00 ms)\n", waited);
    }
#endif
    std::printf("studio: modes script ok\n");
    return true;
}
