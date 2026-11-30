// The headless proof of the Scene tree; see smoke_scene_tree.h.
#include "smoke_scene_tree.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

#include "edit_commands.h"
#include "map_view.h"
#include "pieces.h"
#include "smoke_pieces.h"
#include "scene_tree.h"
#include "modes.h"
#include "ui_scale.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

const SceneGroup *groupOf(const std::vector<SceneGroup> &groups, SceneGroupId id) {
    for (const SceneGroup &g : groups)
        if (g.id == id) return &g;
    return nullptr;
}

int rows(const std::vector<SceneGroup> &groups) {
    int n = 0;
    for (const SceneGroup &g : groups) n += static_cast<int>(g.entries.size());
    return n;
}

std::string upper(std::string s) {
    for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// The first map pixel whose floor value satisfies `want`; false when there is none.
template <typename F> bool findFloor(const StageView &v, F want, int *x, int *y, int *value) {
    for (int py = 0; py < v.mapH; py++)
        for (int px = 0; px < v.mapW; px++) {
            const int f = planeValue(v, LAYER_FLOOR, px, py);
            if (f >= 0 && want(f)) {
                *x = px;
                *y = py;
                *value = f;
                return true;
            }
        }
    return false;
}

} // namespace

bool runSceneTreeTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-scene-tree needs a mod stage (run it on a scratch copy of training-field:lower)");

    // ---- every item of the stage, by kind, with the right counts ----
    std::vector<SceneGroup> all = sceneTreeBuild(*v, "");
    const struct { SceneGroupId id; int expect; const char *name; } expect[] = {
        {SceneGroupId::Spawns, v->stage.spawns.n, "spawns"},       {SceneGroupId::Actors, v->stage.actors.n, "actors"},
        {SceneGroupId::Exits, v->stage.slots.n, "exits"},          {SceneGroupId::Events, v->stage.events.n, "events"},
        {SceneGroupId::Battles, v->stage.battles.n, "battles"},    {SceneGroupId::Objects, plainObjectCount(*v), "objects"},
        {SceneGroupId::HiddenSpots, kickTreeCount(*v), "hidden spots"}, {SceneGroupId::Pieces, 0, "pieces"}};
    if (all.size() != 8) return fail(err, "the tree has " + std::to_string(all.size()) + " groups, expected 8");
    std::string counts;
    int itemTotal = 0;
    for (const auto &e : expect) {
        const SceneGroup *g = groupOf(all, e.id);
        if (g == nullptr) return fail(err, std::string("the tree lacks the group ") + e.name);
        if (g->total != e.expect || static_cast<int>(g->entries.size()) != e.expect)
            return fail(err, std::string("the group ") + e.name + " lists " + std::to_string(g->entries.size()) + " of " + std::to_string(g->total) + " rows, the stage has " + std::to_string(e.expect));
        counts += std::to_string(e.expect) + " " + e.name + ", ";
        itemTotal += e.expect;
    }
    if (itemTotal < 1) return fail(err, "the stage has no items to list");
    for (const SceneGroup &g : all) // every row names a real item
        for (const SceneEntry &e : g.entries)
            if (!e.piece && itemOf(*v, e.ref) == nullptr) return fail(err, "a row names an item that does not exist");
    std::printf("studio: scene tree lists %s%d rows\n", counts.c_str(), itemTotal);

    // ---- a row selects its item: the selection the map's Select tool makes ----
    int selected = 0;
    for (const SceneGroup &g : all) {
        if (g.entries.empty()) continue;
        const SceneEntry &e = g.entries.back();
        v->selected = ItemRef();
        v->pieceSelected = false;
        sceneSelect(*v, e);
        if (!(v->selected == e.ref) || v->pieceSelected) return fail(err, std::string("selecting a row of ") + sceneGroupName(g.id) + " did not select its item");
        if (!sceneEntrySelected(*v, e)) return fail(err, "the selected row is not shown as selected");
        const SceneEntry &other = g.entries.front();
        if (g.entries.size() > 1 && sceneEntrySelected(*v, other)) return fail(err, "two rows of a group are shown as selected");
        if (sceneEntryTitle(*v, e).empty()) return fail(err, "a row has no text");
        selected++;
    }
    std::printf("studio: scene tree selected a row of each of %d groups: v.selected is the row's item\n", selected);

    // ---- double click: the map centres on the row ----
    {
        const SceneGroup *g = groupOf(all, SceneGroupId::Actors);
        if (g == nullptr || g->entries.empty()) return fail(err, "the stage has no actor to centre on");
        float cx = 0, cy = 0;
        if (!itemCentre(*v, g->entries[0].ref, &cx, &cy)) return fail(err, "the first actor has no place");
        v->centrePending = false;
        if (!sceneCentre(*v, g->entries[0]) || !v->centrePending || v->centreX != cx || v->centreY != cy) return fail(err, "centring on a row did not ask the map for the item's place");
        std::printf("studio: scene tree centred on %s at (%.0f,%.0f)\n", sceneEntryTitle(*v, g->entries[0]).c_str(), cx, cy);
    }

    // ---- Delete: one undoable edit that takes the row away ----
    {
        const SceneGroup *g = groupOf(all, SceneGroupId::HiddenSpots);
        if (g != nullptr && !g->entries.empty()) {
            const int before = g->total, depth = v->history.undoDepth();
            if (!sceneDelete(*v, g->entries.back())) return fail(err, "Delete on a hidden spot row did nothing");
            const SceneGroup *after = groupOf(sceneTreeBuild(*v, ""), SceneGroupId::HiddenSpots);
            std::vector<SceneGroup> now = sceneTreeBuild(*v, "");
            after = groupOf(now, SceneGroupId::HiddenSpots);
            if (after->total != before - 1 || v->history.undoDepth() != depth + 1) return fail(err, "Delete did not remove exactly one hidden spot as one undo step");
            v->history.undo(*v);
            std::vector<SceneGroup> back = sceneTreeBuild(*v, "");
            if (groupOf(back, SceneGroupId::HiddenSpots)->total != before) return fail(err, "undo did not bring the hidden spot back");
            std::printf("studio: scene tree delete removed 1 hidden spot (%d -> %d) as one edit, undo brought it back\n", before, before - 1);
        }
    }

    // ---- a placed piece is a row, selected with the piece selection ----
    {
        if (!smokeRegisterArtPieces(err)) return false;
        const PieceDef *drop = pieceFind("cliff-drop-22");
        if (drop == nullptr) return fail(err, "the art fixtures lack cliff-drop-22");
        std::string why;
        std::unique_ptr<EditCommand> cmd = makePlacePieceCommand(*v, *drop, 400, 40, why);
        if (cmd == nullptr) return fail(err, "placing the piece gave no command: " + why);
        v->history.run(*v, std::move(cmd));
        std::vector<SceneGroup> now = sceneTreeBuild(*v, "");
        const SceneGroup *pg = groupOf(now, SceneGroupId::Pieces);
        if (pg == nullptr || pg->total != 1 || pg->entries.size() != 1 || !pg->entries[0].piece) return fail(err, "the placed piece is not the one row of the Pieces group");
        v->selected = ItemRef();
        sceneSelect(*v, pg->entries[0]);
        PieceRecord sel;
        if (pieceSelection(*v, &sel) < 0 || sel.id != pg->entries[0].recordId || !sceneEntrySelected(*v, pg->entries[0])) return fail(err, "selecting the piece row did not select the placed piece");
        if (sceneEntryTitle(*v, pg->entries[0]).find(pieceName(*drop)) != 0) return fail(err, "the piece row is not named for the piece");
        if (!sceneDelete(*v, pg->entries[0])) return fail(err, "Delete on the piece row did nothing");
        if (groupOf(sceneTreeBuild(*v, ""), SceneGroupId::Pieces)->total != 0) return fail(err, "Delete on the piece row did not remove the piece");
        v->history.undo(*v); // the removal
        v->history.undo(*v); // the placing
        if (groupOf(sceneTreeBuild(*v, ""), SceneGroupId::Pieces)->total != 0) return fail(err, "undoing the placing left a piece row");
        std::printf("studio: scene tree piece row: placed, selected as the piece, removed by Delete, undone\n");
    }

    // ---- W17: by default only the mode's layers and groups, with "Show all" kept in studio.ini ----
    {
        auto ids = [](const std::vector<SceneGroup> &gs) {
            std::string out;
            for (const SceneGroup &g : gs) out += (out.empty() ? "" : ",") + std::string(sceneGroupName(g.id));
            return out;
        };
        sceneSetShowAll(false);
        const std::vector<SceneGroup> t = sceneTreeBuildFor(*v, "", Mode::Terrain, false);
        const std::vector<SceneGroup> o = sceneTreeBuildFor(*v, "", Mode::Objects, false);
        const std::vector<SceneGroup> e = sceneTreeBuildFor(*v, "", Mode::Events, false);
        const std::vector<SceneGroup> a = sceneTreeBuildFor(*v, "", Mode::Events, true);
        const std::string wantO = std::string(sceneGroupName(SceneGroupId::Objects)) + "," + sceneGroupName(SceneGroupId::Pieces) + "," + sceneGroupName(SceneGroupId::HiddenSpots);
        const std::string wantE = std::string(sceneGroupName(SceneGroupId::Spawns)) + "," + sceneGroupName(SceneGroupId::Actors) + "," + sceneGroupName(SceneGroupId::Exits) + "," +
                                  sceneGroupName(SceneGroupId::Events) + "," + sceneGroupName(SceneGroupId::Battles);
        if (!t.empty() || !sceneLayersShownIn(Mode::Terrain, false)) return fail(err, "Terrain should show the layers and no group, it shows [" + ids(t) + "]");
        if (ids(o) != wantO || sceneLayersShownIn(Mode::Objects, false)) return fail(err, "Objects shows [" + ids(o) + "], expected [" + wantO + "] and no layers");
        if (ids(e) != wantE || sceneLayersShownIn(Mode::Events, false)) return fail(err, "Characters & events shows [" + ids(e) + "], expected [" + wantE + "] and no layers");
        if (a.size() != 8 || !sceneLayersShownIn(Mode::Events, true)) return fail(err, "Show all lists " + std::to_string(a.size()) + " groups and the layers, expected 8");
        if (sceneTreeBuildFor(*v, "", Mode::Story, false).size() != 8 || sceneTreeBuildFor(*v, "", Mode::Test, false).size() != 8 || !sceneLayersShownIn(Mode::Story, false))
            return fail(err, "Story and Test own nothing of the stage: they list everything");
        // the same filter drives the map's markers
        setMode(Mode::Terrain);
        if (sceneKindShown(ItemKind::Actor) || sceneKindShown(ItemKind::Object)) return fail(err, "Terrain's map still draws actors or objects");
        setMode(Mode::Events);
        if (!sceneKindShown(ItemKind::Actor) || !sceneKindShown(ItemKind::Slot) || sceneKindShown(ItemKind::Object) || sceneKindShown(ItemKind::HiddenSpot)) return fail(err, "Characters & events' markers do not follow its groups");
        setMode(Mode::Objects);
        if (!sceneKindShown(ItemKind::Object) || !sceneKindShown(ItemKind::HiddenSpot) || sceneKindShown(ItemKind::Spawn)) return fail(err, "Objects' markers do not follow its groups");
        sceneSetShowAll(true);
        if (!sceneKindShown(ItemKind::Spawn) || !sceneShowAll() || !uiPrefShowAll()) return fail(err, "Show all did not show every kind or was not kept in studio.ini");
        sceneSetShowAll(false);
        if (sceneShowAll() || uiPrefShowAll()) return fail(err, "turning Show all off was not kept");
        // selecting a row of a hidden group still works (the selection is the stage's, not the filter's)
        const SceneGroup *ag = groupOf(all, SceneGroupId::Actors);
        v->selected = ItemRef();
        sceneSelect(*v, ag->entries.front());
        if (!(v->selected == ag->entries.front().ref)) return fail(err, "a row of a group the mode hides could not be selected");
        setMode(Mode::Terrain);
        std::printf("studio: scene tree filter: Terrain [layers], Objects [%s], Characters & events [%s]; Show all lists 8 groups and the layers, kept in studio.ini\n", wantO.c_str(), wantE.c_str());
    }

    // ---- the eye of a layer ----
    {
        sceneSetLayerVisible(*v, LAYER_FLOOR, false);
        if (v->layers[LAYER_FLOOR].visible) return fail(err, "hiding the Floor layer left it visible");
        if (!v->layers[LAYER_BACKGROUND].visible) return fail(err, "hiding the Floor layer hid the background too");
        sceneSetLayerVisible(*v, LAYER_FLOOR, true);
        if (!v->layers[LAYER_FLOOR].visible) return fail(err, "showing the Floor layer left it hidden");
        std::printf("studio: scene tree eye hid the Floor layer and showed it again\n");
    }

    // ---- the search ----
    {
        const SceneGroup *g = groupOf(all, SceneGroupId::Exits);
        std::string key;
        for (const SceneEntry &e : g->entries) {
            const CoreItem *it = itemOf(*v, e.ref);
            if (it != nullptr && it->id != nullptr && it->id[0] != '\0') {
                key = it->id;
                break;
            }
        }
        if (key.empty()) return fail(err, "no exit has an id to search for");
        std::vector<SceneGroup> found = sceneTreeBuild(*v, upper(key)); // case does not matter
        const int n = rows(found);
        if (n < 1 || n >= itemTotal) return fail(err, "searching for \"" + key + "\" gave " + std::to_string(n) + " rows of " + std::to_string(itemTotal));
        for (const SceneGroup &fg : found) {
            if (fg.total != groupOf(all, fg.id)->total) return fail(err, "the search changed a group's total");
            for (const SceneEntry &e : fg.entries) {
                const CoreItem *it = itemOf(*v, e.ref);
                if (it == nullptr || it->id == nullptr || upper(it->id).find(upper(key)) == std::string::npos) {
                    if (sceneEntryTitle(*v, e).find(key) == std::string::npos) return fail(err, "a row that does not match \"" + key + "\" is in the search result");
                }
            }
        }
        if (rows(sceneTreeBuild(*v, "zzz-no-such-thing")) != 0) return fail(err, "a search that matches nothing still lists rows");
        if (rows(sceneTreeBuild(*v, "")) != itemTotal) return fail(err, "clearing the search did not list every row again");
        std::printf("studio: scene tree search \"%s\": %d of %d rows, none for a text nothing has, all again when cleared\n", upper(key).c_str(), n, itemTotal);
    }

    // ---- the status bar names the floor under a cell ----
    {
        int x = 0, y = 0, f = 0;
        if (!findFloor(*v, [](int f) { return f == 0; }, &x, &y, &f)) return fail(err, "the stage has no closed floor cell");
        if (mapStatusFloorName(*v, x, y) != tr("Closed")) return fail(err, "the status bar does not say Closed for floor 0, it says \"" + mapStatusFloorName(*v, x, y) + "\"");
        if (!findFloor(*v, [](int f) { return f == 1; }, &x, &y, &f)) return fail(err, "the stage has no flat floor cell");
        if (mapStatusFloorName(*v, x, y) != tr("Flat")) return fail(err, "the status bar does not say Flat for floor 1");
        if (!findFloor(*v, [](int f) { return (f >= 2 && f <= 7) || (f >= 16 && f <= 23); }, &x, &y, &f)) return fail(err, "the stage has no ramp cell");
        const std::string ramp = mapStatusFloorName(*v, x, y), want = trf(f < 8 ? "Ramp %d" : "Mirrored ramp %d", f);
        if (ramp != want) return fail(err, "the status bar says \"" + ramp + "\" for floor " + std::to_string(f) + ", expected \"" + want + "\"");
        if (!mapStatusFloorName(*v, -1, -1).empty() || !mapStatusFloorName(*v, v->mapW, 0).empty()) return fail(err, "the status bar names a floor outside the map");
        std::printf("studio: status bar floor under a cell: 0 Closed, 1 Flat, %d \"%s\"\n", f, ramp.c_str());
    }

    std::printf("studio: scene-tree script ok\n");
    return true;
}
