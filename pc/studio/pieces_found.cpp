// "Found in the game": see pieces_found.h.
#include "pieces_found.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "../core/json.h"
#include "i18n.h"
#include "stage_browser.h"
#include "stage_view.h"

namespace {

std::vector<PieceDef> gFound;
bool gScanned = false;
std::map<int, std::string> gPlace; // stage -> "s330  Central Park"

int num(const ExtJson *j, int def) { return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : def; }

bool slopeValue(int v) { return (v >= 2 && v <= 7) || (v >= 18 && v <= 22); }

// Pads the rect, then grows it while slope cells touch its border (8 px a step), within the map and the size cap.
PRect candidateRegion(const PngImage &floor, PRect r) {
    auto clamp = [&](PRect &q) {
        const int x0 = std::max(0, q.x), y0 = std::max(0, q.y), x1 = std::min(floor.w, q.x + q.w), y1 = std::min(floor.h, q.y + q.h);
        q = {x0, y0, x1 - x0, y1 - y0};
    };
    r = {r.x - kFoundPad, r.y - kFoundPad, r.w + 2 * kFoundPad, r.h + 2 * kFoundPad};
    clamp(r);
    auto touches = [&](int x0, int y0, int x1, int y1) { // the cells [x0,x1) x [y0,y1)
        for (int y = std::max(0, y0); y < std::min(floor.h, y1); y++)
            for (int x = std::max(0, x0); x < std::min(floor.w, x1); x++)
                if (slopeValue(floor.px[static_cast<size_t>(y) * floor.w + x])) return true;
        return false;
    };
    for (int guard = 0; guard < 64; guard++) {
        PRect q = r; // a side grows only while the region stays within the cap (the strips themselves are never cut)
        if (r.w + 8 <= kFoundMaxSide && touches(r.x - 1, r.y, r.x, r.y + r.h)) { q.x -= 8; q.w += 8; }
        if (q.w + 8 <= kFoundMaxSide && touches(r.x + r.w, r.y, r.x + r.w + 1, r.y + r.h)) q.w += 8;
        if (r.h + 8 <= kFoundMaxSide && touches(r.x, r.y - 1, r.x + r.w, r.y)) { q.y -= 8; q.h += 8; }
        if (q.h + 8 <= kFoundMaxSide && touches(r.x, r.y + r.h, r.x + r.w, r.y + r.h + 1)) q.h += 8;
        clamp(q);
        if (q.x == r.x && q.y == r.y && q.w == r.w && q.h == r.h) break;
        r = q;
    }
    return r;
}

void scan() {
    gScanned = true;
    std::map<std::string, int> nameCount; // "Ladder, Central Park" -> how many so far
    for (const OriginalStage &os : knownOriginalStages()) {
        const int stage = os.name.size() >= 2 ? std::atoi(os.name.c_str() + 1) : 0;
        const std::string folder = stage > 0 ? originalStageFolder(os.name) : std::string();
        if (folder.empty()) continue;
        std::ifstream f(folder + "/stage.json", std::ios::binary);
        if (!f) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string text = ss.str();
        if (text.find("\"climb-") == std::string::npos && text.find("\"drop\"") == std::string::npos) continue; // most stages have neither: no PNG is read for them
        ExtJson root = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) continue;
        PngImage trig = {}, floor = {};
        if (!stageReadOriginalTriggers(stage, trig) || !stageReadOriginalFloor(stage, floor)) {
            pngImageFree(&trig);
            pngImageFree(&floor);
            extJsonFree(&root);
            continue;
        }
        const ExtJson *slots = extJsonGet(&root, "slots");
        const int n = slots != nullptr && slots->t == 4 ? std::min(slots->n, 32) : 0; // a trigger cell holds the slot number in 5 bits
        struct Box {
            bool valid = false;
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            int facing = -1;
        };
        std::vector<Box> boxes(static_cast<size_t>(n));
        for (int y = 0; y < trig.h; y++)
            for (int x = 0; x < trig.w; x++) {
                const unsigned c = trig.px[static_cast<size_t>(y) * trig.w + x];
                if (c == 0 || static_cast<int>(c & 0x1F) >= n) continue;
                Box &b = boxes[c & 0x1F];
                if (!b.valid) b = {true, x, y, x + 1, y + 1, static_cast<int>((c >> 5) & 7)};
                else {
                    b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y);
                    b.x1 = std::max(b.x1, x + 1); b.y1 = std::max(b.y1, y + 1);
                }
            }
        std::vector<OriginalSlot> raw;
        std::vector<int> ups, downs, drops; // indices into raw
        for (int i = 0; i < n; i++) {
            const ExtJson &s = slots->v[i];
            const ExtJson *t = extJsonGet(&s, "type");
            if (t == nullptr || t->t != 1 || t->str == nullptr || !boxes[static_cast<size_t>(i)].valid) continue;
            const std::string type = t->str;
            if (type != "climb-up" && type != "climb-down" && type != "drop") continue;
            OriginalSlot o;
            o.type = type;
            o.hasArg = extJsonGet(&s, "arg") != nullptr;
            o.arg = num(extJsonGet(&s, "arg"), 0);
            const Box &b = boxes[static_cast<size_t>(i)];
            o.rect = {b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0};
            o.facing = b.facing;
            (type == "climb-up" ? ups : type == "climb-down" ? downs : drops).push_back(static_cast<int>(raw.size()));
            raw.push_back(o);
        }
        std::string place = os.title.empty() ? os.area : os.title;
        if (place.empty()) place = os.name;
        gPlace[stage] = os.name + "  " + place;
        std::set<std::array<int, 4>> seen;
        int ladders = 0, dropsMade = 0;
        auto emit = [&](const std::string &kind, const std::vector<int> &which) {
            int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
            for (int i : which) {
                const PRect &r = raw[static_cast<size_t>(i)].rect;
                x0 = std::min(x0, r.x); y0 = std::min(y0, r.y); x1 = std::max(x1, r.x + r.w); y1 = std::max(y1, r.y + r.h);
            }
            const PRect region = candidateRegion(floor, {x0, y0, x1 - x0, y1 - y0});
            if (region.w < 16 || region.h < 16 || !seen.insert({region.x, region.y, region.w, region.h}).second) return;
            PieceDef p;
            const int idx = kind == "ladder" ? ++ladders : ++dropsMade;
            p.id = "found-" + os.name + "-" + kind + "-" + std::to_string(idx);
            const std::string base = std::string(kind == "ladder" ? tr("Ladder") : tr("Drop")) + ", " + place;
            p.name = base + " " + std::to_string(++nameCount[base]);
            p.category = kind == "ladder" ? "ladders" : "drops";
            p.hasArt = true;
            p.artStage = stage;
            p.art = region;
            p.floorFromArt = true;
            p.slots = pieceSlotsInRegion(raw, region);
            gFound.push_back(std::move(p));
        };
        for (int d : downs) { // a climb-down with the nearest climb-up of the same arg below it
            int best = -1;
            for (int u : ups)
                if (raw[static_cast<size_t>(u)].arg == raw[static_cast<size_t>(d)].arg && raw[static_cast<size_t>(u)].rect.y > raw[static_cast<size_t>(d)].rect.y &&
                    (best < 0 || raw[static_cast<size_t>(u)].rect.y < raw[static_cast<size_t>(best)].rect.y))
                    best = u;
            if (best >= 0) emit("ladder", {d, best});
        }
        for (int d : drops) emit("drop", {d});
        pngImageFree(&trig);
        pngImageFree(&floor);
        extJsonFree(&root);
    }
}

} // namespace

const std::vector<PieceDef> &piecesFound() {
    if (!gScanned) scan();
    return gFound;
}

const PieceDef *piecesFoundFind(const std::string &id) {
    if (id.rfind("found-", 0) != 0) return nullptr;
    for (const PieceDef &p : gFound)
        if (p.id == id) return &p;
    return nullptr;
}

std::string piecesFoundPlace(const PieceDef &p) {
    const auto it = gPlace.find(p.artStage);
    return it != gPlace.end() ? it->second : "s" + std::to_string(p.artStage);
}
