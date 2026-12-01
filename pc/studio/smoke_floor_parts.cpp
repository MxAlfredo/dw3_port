// The headless proof of floor by reference; see smoke_floor_parts.h.
#include "smoke_floor_parts.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <utility>
#include <vector>

#include "stage_browser.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// The 8 px blocks (all 64 pixels open) reached on foot from (sx, sy): the walk check of the generator, on the floor the Studio shows.
std::set<std::pair<int, int>> flood(const PngImage &f, int sx, int sy) {
    const int B = 8, cw = f.w / B, ch = f.h / B;
    std::vector<char> open(static_cast<size_t>(cw) * ch, 1);
    for (int cy = 0; cy < ch; cy++)
        for (int cx = 0; cx < cw; cx++)
            for (int j = 0; j < B && open[static_cast<size_t>(cy) * cw + cx]; j++)
                for (int i = 0; i < B; i++)
                    if (f.px[static_cast<size_t>(cy * B + j) * f.w + cx * B + i] == 0) {
                        open[static_cast<size_t>(cy) * cw + cx] = 0;
                        break;
                    }
    std::set<std::pair<int, int>> seen;
    std::vector<std::pair<int, int>> todo;
    if (!open[static_cast<size_t>(sy / B) * cw + sx / B]) return seen;
    seen.insert({sx / B, sy / B});
    todo.push_back({sx / B, sy / B});
    while (!todo.empty()) {
        const std::pair<int, int> c = todo.back();
        todo.pop_back();
        const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto &k : d) {
            const int nx = c.first + k[0], ny = c.second + k[1];
            if (nx >= 0 && ny >= 0 && nx < cw && ny < ch && open[static_cast<size_t>(ny) * cw + nx] && seen.insert({nx, ny}).second) todo.push_back({nx, ny});
        }
    }
    return seen;
}

const CoreItem *spawnNamed(const StageView &v, const char *id) {
    for (int i = 0; i < v.stage.spawns.n; i++)
        if (v.stage.spawns.v[i].id != nullptr && std::string(v.stage.spawns.v[i].id) == id) return &v.stage.spawns.v[i];
    return nullptr;
}

} // namespace

bool runFloorPartsTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView &v = *pv;
    // a cell of the original's floor that is closed (a fence or a rock in the picture) which the generator's old hand-made swim band left open, chosen from the player's export
    const int fenceX = v.name == "tunnel" ? 272 : 438, fenceY = v.name == "tunnel" ? 342 : 253;
    CoreFloorPart *parts = nullptr;
    const int nParts = coreStageFloorPartList(&v.stage, &parts, nullptr);
    std::free(parts);
    if (nParts < 1) return fail(err, "the stage " + v.mod + ":" + v.name + " has no floorParts");
    if (!v.floorError.empty()) return fail(err, "the floor parts do not compose: " + v.floorError);
    if (!v.floorNote.empty()) return fail(err, "the export has no floor for the parts: " + v.floorNote);
    if (!v.stage.floorComposed) return fail(err, "the stage's floor was not composed from its floorParts");
    for (int i = 0; i < v.problems.n; i++) std::printf("studio: floor parts: problem%s %s: %s\n", v.problems.v[i].warning ? " (warning)" : "", v.problems.v[i].path, v.problems.v[i].message);
    std::printf("studio: floor parts: %d part(s) composed on %s:%s\n", nParts, v.mod.c_str(), v.name.c_str());

    const PngImage *shown = planeOf(v, LAYER_FLOOR); // what the Floor layer draws and the status bar reads
    if (shown == nullptr) return fail(err, "no floor plane");
    if (shown->px[static_cast<size_t>(fenceY) * shown->w + fenceX] != 0) return fail(err, "the cell (" + std::to_string(fenceX) + ", " + std::to_string(fenceY) + ") is open: the original's fence is not in the floor");
    int open = 0;
    for (size_t i = 0; i < static_cast<size_t>(shown->w) * shown->h; i++) open += shown->px[i] != 0;
    if (open < 1000) return fail(err, "the composed floor has only " + std::to_string(open) + " open pixels");
    std::printf("studio: floor parts: the fence cell (%d, %d) is closed; %d open pixels\n", fenceX, fenceY, open);

    const CoreItem *west = spawnNamed(v, "start"), *east = spawnNamed(v, "from-east");
    if (west == nullptr || east == nullptr) return fail(err, "the stage has no 'start' and 'from-east' spawns");
    const std::set<std::pair<int, int>> a = flood(*shown, west->x, west->y), b = flood(*shown, east->x, east->y);
    if (a.empty() || b.empty()) return fail(err, "an exit's arrival is on closed floor");
    if (!a.count({east->x / 8, east->y / 8}) || !b.count({west->x / 8, west->y / 8})) return fail(err, "the two ends do not walk to each other on the composed floor");
    std::printf("studio: floor parts: west <-> east reach on foot (%zu blocks)\n", a.size());

    // the save keeps the mod's own planes: floor.png has no open cell
    char why[300] = "";
    if (coreStageSave(&v.stage, v.dir.c_str(), why, sizeof why) != 0) return fail(err, std::string("save failed: ") + why);
    CoreStage back;
    coreStageInit(&back);
    if (coreStageLoad(&back, v.dir.c_str(), why, sizeof why) != 0) return fail(err, std::string("reload failed: ") + why);
    long saved = 0;
    for (size_t i = 0; i < static_cast<size_t>(back.floor.w) * back.floor.h; i++) saved += back.floor.px[i] != 0;
    const bool noFloor1 = back.floor1.px == nullptr;
    coreStageFree(&back);
    if (saved != 0) return fail(err, "the saved floor.png holds " + std::to_string(saved) + " cells of the original: only the mod's own floor may be saved");
    if (!noFloor1) return fail(err, "a floor1.png was saved");
    std::printf("studio: floor parts: saved floor.png keeps only the mod's own cells\n");
    std::printf("studio: floor parts ok\n");
    return true;
}
