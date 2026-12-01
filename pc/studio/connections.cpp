// Connections between stages; see connections.h.
#include "connections.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
}
#include "edit_commands.h"
#include "i18n.h"
#include "stage_browser.h"

namespace fs = std::filesystem;

namespace {

const int kMaxPixel = 8191;  // the game reads a slot's x and y as pixels of a map at most this big
const int kBackAreaW = 48, kBackAreaH = 32; // the rectangle of a way back: as big as a doorway

int dirAway(int d) { return ((d % 8) + 8 + 4) % 8; }

long numberOf(const ExtJson *j, long fallback = 0) { return j != nullptr && j->t == 0 ? static_cast<long>(j->num) : fallback; }

struct Json {
    ExtJson root{};
    bool ok = false;
    ~Json() { if (ok) extJsonFree(&root); }
};

bool loadJson(const fs::path &p, Json &out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    out.ok = extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out.root) == 0;
    return out.ok;
}

// What a slot row of a stage.json names: "stage" (a stage number or "<mod>:<name>") or, in the export of the originals, "arg": a game MODE (the first mode of the stage).
struct RowTarget {
    std::string stage; // "330", "<mod>:<name>"; empty when the row names a mode or nothing
    int mode = -1;
};
RowTarget targetOfRow(const ExtJson &slot) {
    RowTarget out;
    const ExtJson *t = extJsonGet(&slot, "stage");
    if (t == nullptr) {
        const ExtJson *arg = extJsonGet(&slot, "arg");
        if (arg != nullptr && arg->t == 0 && extJsonGet(&slot, "type") != nullptr) out.mode = static_cast<int>(arg->num);
    } else if (t->t == 1 && t->str != nullptr) {
        out.stage = t->str;
    } else if (t->t == 0) {
        out.stage = std::to_string(static_cast<long>(t->num));
    }
    return out;
}

std::string originalName(int number) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "s%03d", number);
    return buf;
}

std::string safeId(const std::string &text) {
    std::string out;
    for (char c : text) {
        const char l = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        out += (std::isalnum(static_cast<unsigned char>(l)) || l == '_') ? l : '-';
    }
    return out;
}

// ---- the index ----

std::map<std::string, std::vector<WayIn>> gIndex;
bool gIndexBuilt = false, gIndexMods = false; // gIndexMods: the mods' stages are in it (the first build can come before the Studio's browser is known)
const std::vector<WayIn> kNone;
const StageBrowser *gBrowser = nullptr;

std::string titleOfOriginal(const std::string &name, const StageBrowser *browser) {
    const std::vector<OriginalStage> &list = browser != nullptr && !browser->originals.empty() ? browser->originals : knownOriginalStages();
    for (const OriginalStage &o : list)
        if (o.name == name) return o.title.empty() ? name : o.title;
    return name;
}

std::map<int, std::vector<int>> gModeStages; // first game mode -> the original stages that run it (a mode can be shared by two stages)
struct ModeExit {
    int mode;
    WayIn way;
};
std::vector<ModeExit> gModeExits; // the originals' exits, which name a mode: resolved once every stage's modes are known

// The exits of one list of slot rows (a stage.json "slots" or a patch's "slots.add"), added to the index under the stage they lead to.
void readSlots(const ExtJson *slots, const std::string &mod, const std::string &name, const std::string &title) {
    for (int i = 0; slots != nullptr && slots->t == 4 && i < slots->n; i++) {
        const ExtJson &s = slots->v[i];
        if (s.t != 2) continue;
        if (!connectionLeaves(placeKindOfJson(s))) continue;
        const RowTarget target = targetOfRow(s);
        WayIn w;
        w.fromMod = mod;
        w.fromName = name;
        w.fromTitle = title;
        w.kind = placeKindOfJson(s);
        const ExtJson *id = extJsonGet(&s, "id");
        if (id == nullptr) id = extJsonGet(&s, "key"); // a patch's added slot
        w.slotId = id != nullptr && id->t == 1 && id->str != nullptr ? id->str : "";
        w.x = static_cast<int>(numberOf(extJsonGet(&s, "x")));
        w.y = static_cast<int>(numberOf(extJsonGet(&s, "y")));
        w.dir = static_cast<int>(numberOf(extJsonGet(&s, "dir")));
        if (target.mode >= 0) {
            gModeExits.push_back({target.mode, std::move(w)});
            continue;
        }
        std::string tmod, tname;
        if (!connectionResolve(target.stage, tmod, tname)) continue;
        const std::string key = tmod == kOriginalMod ? std::to_string(std::atoi(tname.c_str() + 1)) : target.stage;
        gIndex[key].push_back(std::move(w));
    }
}

void buildIndex(const StageBrowser *browser) {
    gIndex.clear();
    gModeStages.clear();
    gModeExits.clear();
    gIndexBuilt = true;
    gIndexMods = browser != nullptr;
    const std::vector<OriginalStage> &originals = browser != nullptr && !browser->originals.empty() ? browser->originals : knownOriginalStages();
    for (const OriginalStage &o : originals) {
        if (!isOriginalStageName(o.name.c_str())) continue;
        const int number = std::atoi(o.name.c_str() + 1);
        const std::string dir = originalStageFolder(o.name);
        Json j;
        if (dir.empty() || !loadJson(fs::path(dir) / "stage.json", j)) continue;
        const ExtJson *modes = extJsonGet(&j.root, "modes");
        if (modes != nullptr && modes->t == 4 && modes->n > 0 && modes->v[0].t == 0) gModeStages[static_cast<int>(modes->v[0].num)].push_back(number);
        if (connectionExitsRewritten(number)) continue; // placeholder exits: the game writes the real ones when the stage starts
        readSlots(extJsonGet(&j.root, "slots"), kOriginalMod, o.name, o.title.empty() ? o.name : o.title);
    }
    for (int i = 0; browser != nullptr && i < modsReportCount() && i < static_cast<int>(browser->stagesOfMod.size()); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE) continue;
        const std::string mod = r->name;
        for (const std::string &name : browser->stagesOfMod[i]) {
            Json j;
            if (!loadJson(fs::path(stageFolder(mod, name)) / "stage.json", j)) continue;
            readSlots(extJsonGet(&j.root, "slots"), mod, name, mod + ":" + name);
        }
        if (i < static_cast<int>(browser->patchesOfMod.size()))
            for (const std::string &name : browser->patchesOfMod[i]) { // a patch's added exits arrive like any other
                Json j;
                if (!loadJson(fs::path(stageFolder(mod, name)) / "stage.json", j)) continue;
                const ExtJson *slots = extJsonGet(&j.root, "slots");
                readSlots(slots != nullptr ? extJsonGet(slots, "add") : nullptr, mod, name, mod + ": " + titleOfOriginal(name, browser));
            }
    }
    for (ModeExit &e : gModeExits) { // an exit that names a mode arrives at every stage that runs it first
        const auto it = gModeStages.find(e.mode);
        if (it == gModeStages.end()) continue;
        for (int stage : it->second) gIndex[std::to_string(stage)].push_back(e.way);
    }
    gModeExits.clear();
}

// What a click on "Open the target stage" and "Make the way back" asked: applied once the Studio has opened the stage.
struct Pending {
    bool active = false;
    std::string mod, name;
    int cx = 0, cy = 0;
    bool hasBack = false;
    WayBack back;
} gPending;
std::string gNotice;

} // namespace

bool connectionResolve(const std::string &target, std::string &mod, std::string &name) {
    if (target.empty()) return false;
    if (target.find_first_not_of("0123456789") == std::string::npos) {
        if (target.size() > 4) return false;
        const int n = std::atoi(target.c_str());
        if (n <= 0) return false;
        mod = kOriginalMod;
        name = originalName(n);
        return true;
    }
    const size_t colon = target.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= target.size()) return false;
    mod = target.substr(0, colon);
    name = target.substr(colon + 1);
    return true;
}

int connectionStageOfMode(int mode) {
    if (!gIndexBuilt) buildIndex(gBrowser);
    const auto it = gModeStages.find(mode);
    return it == gModeStages.end() || it->second.empty() ? 0 : *std::min_element(it->second.begin(), it->second.end());
}

std::string connectionTargetText(const CoreItem &it) {
    const ExtJson *t = extJsonGet(&it.rest, "stage");
    if (t == nullptr) { // an original's slots (the export) hold the first game mode of the stage as "arg"
        const PlaceKind kind = placeKindOf(it);
        const ExtJson *arg = extJsonGet(&it.rest, "arg");
        if (!connectionLeaves(kind) || arg == nullptr || arg->t != 0 || extJsonGet(&it.rest, "type") == nullptr) return "";
        const int stage = connectionStageOfMode(static_cast<int>(arg->num));
        return stage > 0 ? std::to_string(stage) : "";
    }
    if (t->t == 1 && t->str != nullptr) return t->str;
    if (t->t == 0) return std::to_string(static_cast<long>(t->num));
    return "";
}

std::string connectionKeyOf(const StageView &v) {
    if (v.mod == kOriginalMod || (v.patch && isOriginalStageName(v.name.c_str()))) return std::to_string(std::atoi(v.name.c_str() + 1));
    return v.mod + ":" + v.name;
}

bool connectionLeaves(PlaceKind kind) { return kind == PlaceKind::Exit || kind == PlaceKind::DigHole || kind == PlaceKind::SubPort || kind == PlaceKind::LaunchOut; }

bool connectionStageExists(const std::string &mod, const std::string &name) {
    const std::string dir = mod == kOriginalMod ? originalStageFolder(name) : stageFolder(mod, name);
    std::error_code ec;
    return !dir.empty() && fs::exists(fs::path(dir) / "stage.json", ec);
}

bool connectionExitsRewritten(int n) { return (n >= 825 && n <= 860) || (n >= 960 && n <= 967) || (n >= 865 && n <= 895) || (n >= 968 && n <= 974); }

std::unique_ptr<EditCommand> makePickArrivalCommand(const StageView &v, ItemRef slot, int x, int y, int dir) {
    const CoreItem *it = itemOf(v, slot);
    if (it == nullptr || slot.kind != ItemKind::Slot) return nullptr;
    x = std::clamp(x, 0, kMaxPixel);
    y = std::clamp(y, 0, kMaxPixel);
    dir = std::clamp(dir, 0, 7);
    if (x == it->x && y == it->y && (!it->hasDir || dir == it->dir)) return nullptr;
    // One replace of the slot (x, y and facing together): a move and a facing edit built side by side would each restore the other's old value on undo and redo.
    return makeEditItemCommand(v, slot, trf("pick the arrival of %s", itemTitle(v, slot).c_str()), [x, y, dir](CoreItem &c) {
        c.x = x;
        c.y = y;
        if (c.hasDir) c.dir = dir;
    });
}

bool wayBackTarget(const StageView &source, ItemRef slot, std::string &mod, std::string &name, std::string &why) {
    const CoreItem *it = itemOf(source, slot);
    if (it == nullptr || slot.kind != ItemKind::Slot || !connectionLeaves(placeKindOf(*it))) {
        why = tr("Only an exit, a dig hole or a port has a way back.");
        return false;
    }
    if (!connectionResolve(connectionTargetText(*it), mod, name)) {
        why = tr("Choose the stage it leads to first.");
        return false;
    }
    if (mod == kOriginalMod) {
        why = tr("The target is a stage of the game and cannot be changed: make a patch of it in a mod first, or point the exit to a stage of your mod.");
        return false;
    }
    if (!connectionStageExists(mod, name)) {
        why = tr("The target stage was not found in the mods.");
        return false;
    }
    return true;
}

bool wayBackSpec(const StageView &source, ItemRef slot, WayBack &out, std::string &why) {
    std::string mod, name;
    if (!wayBackTarget(source, slot, mod, name, why)) return false;
    const CoreItem *it = itemOf(source, slot);
    float cx = 0, cy = 0;
    if (!itemCentre(source, slot, &cx, &cy)) {
        why = tr("This exit has no place on the map yet: draw its rectangle first.");
        return false;
    }
    out.sourceKey = connectionKeyOf(source);
    out.sourceTitle = source.name;
    out.centreX = it->x;
    out.centreY = it->y;
    out.backX = static_cast<int>(cx);
    out.backY = static_cast<int>(cy);
    out.backDir = it->hasArea && it->area.hasFacing ? dirAway(it->area.facing) : it->dir;
    out.facing = dirAway(it->dir);
    return true;
}

std::unique_ptr<EditCommand> makeWayBackCommand(const StageView &target, const WayBack &spec) {
    if (target.readOnly || spec.sourceKey.empty()) return nullptr;
    std::string id = ("back-to-" + safeId(spec.sourceKey)).substr(0, 40);
    if (itemIdTaken(target, id.c_str(), ItemRef())) {
        const std::string base = id;
        for (int n = 2; n < 1000 && itemIdTaken(target, id.c_str(), ItemRef()); n++) id = base + "-" + std::to_string(n);
    }
    const int ax = std::clamp(spec.centreX, 0, kMaxPixel), ay = std::clamp(spec.centreY, 0, kMaxPixel);
    const int w = std::min(kBackAreaW, std::max(target.mapW, 1)), h = std::min(kBackAreaH, std::max(target.mapH, 1));
    const int x = std::clamp(ax - w / 2, 0, std::max(target.mapW - w, 0)), y = std::clamp(ay - h / 2, 0, std::max(target.mapH - h, 0));
    const WayBack s = spec;
    return makeDrawSlotCommand(target, id, trf("add the way back to %s", s.sourceKey.c_str()), x, y, w, h, [s](CoreItem &it) {
        if (s.sourceKey.find_first_not_of("0123456789") == std::string::npos) itemSetRestNumber(it, "stage", std::atof(s.sourceKey.c_str()));
        else itemSetRestString(it, "stage", s.sourceKey.c_str());
        it.x = std::clamp(s.backX, 0, kMaxPixel);
        it.y = std::clamp(s.backY, 0, kMaxPixel);
        it.dir = std::clamp(s.backDir, 0, 7);
        it.area.hasFacing = 1; // the exit opens when the player faces back the way they came, so arriving on it never sends them straight back
        it.area.facing = std::clamp(s.facing, 0, 7);
    });
}

const std::vector<WayIn> &waysInto(const std::string &key, const StageBrowser *browser) {
    if (!gIndexBuilt || (browser != nullptr && !gIndexMods)) buildIndex(browser);
    const auto it = gIndex.find(key);
    return it == gIndex.end() ? kNone : it->second;
}

void waysInInvalidate() { gIndexBuilt = false; }

void connectionsSetBrowser(const StageBrowser *browser) { gBrowser = browser; }
const StageBrowser *connectionsBrowser() { return gBrowser; }

void connectionsRequestOpen(const std::string &mod, const std::string &name, int cx, int cy, const WayBack *back) {
    gPending = Pending();
    gPending.active = true;
    gPending.mod = mod;
    gPending.name = name;
    gPending.cx = cx;
    gPending.cy = cy;
    if (back != nullptr) {
        gPending.hasBack = true;
        gPending.back = *back;
    }
}

void connectionsAfterOpen(StageView &v) {
    if (!gPending.active) return;
    const Pending p = gPending;
    gPending = Pending();
    if (v.mod != p.mod || v.name != p.name) return;
    if (p.hasBack && !v.readOnly) {
        std::unique_ptr<EditCommand> cmd = makeWayBackCommand(v, p.back);
        if (cmd != nullptr) {
            v.history.run(v, std::move(cmd));
            gNotice = trf("The way back to %s was added to this stage. Save it (Ctrl+S) to keep it.", p.back.sourceKey.c_str());
        }
    }
    v.autoFit = false;
    v.centrePending = true;
    v.centreX = static_cast<float>(p.cx);
    v.centreY = static_cast<float>(p.cy);
}

std::string connectionsNotice(const StageView &v) {
    if (!v.history.dirty()) gNotice.clear();
    return gNotice;
}
