// The test profile of a stage; see test_profile.h.
#include "test_profile.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "behaviour.h"
#include "behaviour_ui.h"
#include "catalogue.h"
#include "flags_panel.h"
#include "i18n.h"
#include "pickers.h"
#include "imgui.h"
#include "imgui_internal.h" // ActiveId: a text field keeps what is typed while it is active
#include "icons.h"
#include "theme.h"
#include "usage.h"
#include "ui_widgets.h"

extern "C" {
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

const char *const kStudioProfileFormat = "test-profile-v1";

namespace {

namespace fs = std::filesystem;

const int kPartyMax = 3;
const int kLevelMax = 99;
const int kItemMax = 99;
const int kMoneyMax = 9999999;
const char *const kFishingPole = "dw3:item/5"; // pc/boot.c: the harness state names the two tools
const char *const kTreeBoots = "dw3:item/4";
const int kStarterTeam[3] = {0, 6, 7}; // STARTER_PARTIES[0] (src/engine/game/party.c)

std::string quote(const std::string &s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c == '\n') out += "\\n";
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += static_cast<char>(c);
    }
    return out + "\"";
}

std::string jsonText(const ExtJson &j) {
    ExtJsonBuf b = {};
    extJsonPutValue(&b, &j, 0);
    std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

int clampInt(double d, int lo, int hi) {
    long n = static_cast<long>(d);
    return static_cast<int>(std::max<long>(lo, std::min<long>(hi, n)));
}

std::string partnerKey(int n) { return "dw3:partner/" + std::to_string(n); }

} // namespace

// ---- the file ----------------------------------------------------------------------------------------------------------------------------------

std::string profileJson(const TestProfile &p) {
    std::string out = "{\n  \"format\": " + quote(kStudioProfileFormat);
    if (!p.about.empty()) out += ",\n  \"about\": " + quote(p.about);
    if (!p.party.empty()) {
        out += ",\n  \"party\": [";
        for (size_t i = 0; i < p.party.size(); i++) {
            const ProfilePartner &m = p.party[i];
            out += std::string(i ? ",\n    " : "\n    ") + "{\"partner\": " + quote(m.partner);
            if (!m.form.empty()) out += ", \"form\": " + quote(m.form);
            out += ", \"level\": " + std::to_string(m.level);
            if (m.firstOnly) out += ", \"forms\": \"first\"";
            out += "}";
        }
        out += "\n  ]";
    }
    if (!p.items.empty()) {
        out += ",\n  \"items\": {";
        for (size_t i = 0; i < p.items.size(); i++) out += std::string(i ? ",\n    " : "\n    ") + quote(p.items[i].first) + ": " + std::to_string(p.items[i].second);
        out += "\n  }";
    }
    if (p.hasMoney) out += ",\n  \"money\": " + std::to_string(p.money);
    if (p.hasProgress) out += ",\n  \"progress\": " + std::to_string(p.progress);
    if (!p.flags.empty()) {
        out += ",\n  \"flags\": [";
        for (size_t i = 0; i < p.flags.size(); i++) out += (i ? ", " : "") + quote(p.flags[i]);
        out += "]";
    }
    if (!p.modVars.empty()) {
        out += ",\n  \"modVars\": {";
        for (size_t i = 0; i < p.modVars.size(); i++) out += std::string(i ? ",\n    " : "\n    ") + quote(p.modVars[i].first) + ": " + std::to_string(p.modVars[i].second);
        out += "\n  }";
    }
    for (const auto &e : p.extras) out += ",\n  " + quote(e.first) + ": " + e.second;
    return out + "\n}\n";
}

bool profileParse(const std::string &text, TestProfile &out, std::string &err) {
    ExtJson root = {};
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0 || root.t != 2) {
        err = "not a JSON object";
        extJsonFree(&root);
        return false;
    }
    TestProfile p;
    const ExtJson *fmt = extJsonGet(&root, "format");
    if (fmt != nullptr && !(fmt->t == 1 && fmt->str != nullptr && std::strcmp(fmt->str, kStudioProfileFormat) == 0)) {
        err = std::string("\"format\" is not ") + kStudioProfileFormat;
        extJsonFree(&root);
        return false;
    }
    for (int i = 0; i < root.n; i++) {
        const std::string key = root.keys[i];
        const ExtJson &v = root.v[i];
        if (key == "format") continue;
        if (key == "about" && v.t == 1 && v.str != nullptr) p.about = v.str;
        else if (key == "party" && v.t == 4) {
            for (int k = 0; k < v.n && static_cast<int>(p.party.size()) < kPartyMax; k++) {
                const ExtJson &m = v.v[k];
                const ExtJson *who = extJsonGet(&m, "partner");
                if (m.t != 2 || who == nullptr || who->t != 1 || who->str == nullptr) continue;
                ProfilePartner pp;
                pp.partner = who->str;
                const ExtJson *form = extJsonGet(&m, "form"), *lv = extJsonGet(&m, "level");
                if (form != nullptr && form->t == 1 && form->str != nullptr) pp.form = form->str;
                const ExtJson *forms = extJsonGet(&m, "forms");
                pp.firstOnly = forms != nullptr && forms->t == 1 && forms->str != nullptr && std::strcmp(forms->str, "first") == 0;
                if (lv != nullptr && lv->t == 0) pp.level = clampInt(lv->num, 1, kLevelMax);
                p.party.push_back(pp);
            }
        } else if (key == "items" && v.t == 2) {
            for (int k = 0; k < v.n; k++)
                if (v.v[k].t == 0) p.items.emplace_back(v.keys[k], clampInt(v.v[k].num, 1, kItemMax));
        } else if (key == "money" && v.t == 0) {
            p.hasMoney = true;
            p.money = clampInt(v.num, 0, kMoneyMax);
        } else if (key == "progress" && v.t == 0) {
            p.hasProgress = true;
            p.progress = clampInt(v.num, 0, 0x1FF);
        } else if (key == "flags" && v.t == 4) {
            for (int k = 0; k < v.n; k++)
                if (v.v[k].t == 1 && v.v[k].str != nullptr) p.flags.push_back(v.v[k].str);
        } else if (key == "modVars" && v.t == 2) {
            for (int k = 0; k < v.n; k++)
                if (v.v[k].t == 0) p.modVars.emplace_back(v.keys[k], static_cast<int>(v.v[k].num));
        } else {
            p.extras.emplace_back(key, jsonText(v));
        }
    }
    extJsonFree(&root);
    out = std::move(p);
    return true;
}

bool profileLoad(const std::string &path, TestProfile &out, std::string &err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err = "cannot be read";
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return profileParse(ss.str(), out, err);
}

bool profileSave(const std::string &path, const TestProfile &p, std::string &err) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << profileJson(p);
    if (!out.good()) {
        err = "cannot be written";
        return false;
    }
    return true;
}

std::string profilePathOf(const StageView &v) {
    if (v.readOnly && !v.patch) { // an original stage: <user folder>/tests/sNNN.json (the user folder is the one that holds mods/)
        char mods[PP_CAP];
        if (!portPath(PP_MODS, mods, sizeof mods)) return "";
        return (fs::path(mods).parent_path() / "tests" / (v.name + ".json")).string();
    }
    fs::path dir(v.dir); // <mod>/stages/<name>
    if (!dir.has_filename()) dir = dir.parent_path();
    if (dir.empty()) return "";
    return (dir.parent_path().parent_path() / "tests" / (v.name + ".json")).string();
}

// ---- the suggestion ---------------------------------------------------------------------------------------------------------------------------

namespace {

struct Scan {
    std::vector<std::string> items;
    std::vector<std::string> rewards; // items the stage's own talks give: what the player earns there, never handed out at the start
    std::vector<std::string> vars;
    std::vector<int> thresholds;
    bool hasProgress = false;
    int progress = 0;
    std::vector<std::pair<int, int>> showWindows; // the story progress windows the actors' "appears when" ask for (min, max included)
};

void addUnique(std::vector<std::string> &v, const std::string &s) {
    if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
}

std::string argString(const Arg &a) { return a.num ? std::to_string(static_cast<long>(a.n)) : a.s; }

std::string itemKey(const Arg &what) {
    std::string key = argString(what);
    if (!key.empty() && key.find_first_not_of("0123456789") == std::string::npos) key = "dw3:item/" + key;
    return key;
}

// The items a list of actions gives (["item", <item>, 1]).
void scanRewards(const std::vector<Row> &rows, Scan &out) {
    for (const Row &r : rows)
        if (!r.opaque && r.a.size() >= 3 && r.kind() == "item" && r.a[2].num && r.a[2].n >= 1) addUnique(out.rewards, itemKey(r.a[1]));
}

void scanRows(const std::vector<Row> &rows, Scan &out) {
    for (const Row &r : rows) {
        if (r.opaque || r.a.size() < 3) continue;
        const std::string kind = r.kind();
        const Arg &what = r.a[1], &value = r.a[2];
        const bool on = value.num ? value.n >= 1 : false;
        if (kind == "item" && on) {
            std::string key = itemKey(what);
            if (!key.empty()) addUnique(out.items, key);
        } else if (kind == "mod-flag" || kind == "mod-var") { // a variable of a mod; the game's own battle-won/card-won ones are not set here
            const std::string name = what.s;
            if (!what.num && name.find(':') != std::string::npos && name.compare(0, 4, "dw3:") != 0) addUnique(out.vars, name);
        } else if (kind == "progress" && what.num && value.num && value.n != 0) {
            out.hasProgress = true;
            out.progress = static_cast<int>(what.n);
        } else if (kind == "special" && !what.num) {
            int t = 0;
            if (modSpecialLevelSum(what.s, &t)) out.thresholds.push_back(t);
        }
    }
}

// `from`: the first item to read (a patch reads only what it adds: the original's own actors are not the patch's business).
// The progress an actor needs to be on the map: its progress-range specials (value 1) and exact "progress" rows.
void scanShowWindows(const std::vector<Row> &rows, Scan &out) {
    for (const Row &r : rows) {
        if (r.opaque || r.a.size() < 3 || !r.a[2].num) continue;
        int lo = 0, hi = 0;
        if (r.kind() == "special" && r.a[2].n == 1 && specialProgressWindow(argString(r.a[1]), &lo, &hi)) out.showWindows.push_back({lo, hi});
        else if (r.kind() == "progress" && r.a[1].num && r.a[2].n != 0) out.showWindows.push_back({static_cast<int>(r.a[1].n), static_cast<int>(r.a[1].n)});
    }
}

void scanList(const CoreItemList &list, int from, Scan &out) {
    for (int i = from; i < list.n; i++) {
        const Behaviour b = behaviourOf(list.v[i]);
        scanRows(b.conditions, out);
        scanShowWindows(b.conditions, out);
        for (const Talk &t : b.talks) {
            scanRows(t.conditions, out);
            scanRewards(t.actions, out);
        }
    }
}

Scan scanStage(const StageView &v) {
    Scan s;
    auto first = [&](ItemKind k) { return v.patch ? v.patchOriginal[static_cast<int>(k)] : 0; };
    scanList(v.stage.actors, first(ItemKind::Actor), s);
    scanList(v.stage.events, first(ItemKind::Event), s);
    scanList(v.stage.slots, first(ItemKind::Slot), s);
    return s;
}

// A member holding something: a list or object with an element, or any other value.
bool memberFilled(const ExtJson *o, const char *key) {
    const ExtJson *m = extJsonGet(o, key);
    return m != nullptr && ((m->t != 2 && m->t != 4) || m->n > 0);
}

bool stageHas(const StageView &v, const char *key) { return memberFilled(&v.stage.other, key) || (v.patch && memberFilled(&v.patchRaw, key)); }

bool hasFishing(const StageView &v) { return stageHas(v, "fishing"); }

bool hasHiddenSpots(const StageView &v) {
    if (stageHas(v, "hiddenSpots") || v.stage.hiddenSpots.n > 0 || v.stage.spotsRest.n > 0) return true; // the section is typed in the model
    for (int i = 0; i < v.stage.objects.n; i++) { // an original stage lists them as objects of kind "hidden-spot"
        const ExtJson *k = extJsonGet(&v.stage.objects.v[i].rest, "kind");
        if (k != nullptr && k->t == 1 && k->str != nullptr && std::strcmp(k->str, "hidden-spot") == 0) return true;
    }
    return false;
}

} // namespace

ProgressView profileProgressView(const StageView &v, int progress) {
    ProgressView out;
    std::set<int> changes;
    for (int i = 0; i < v.stage.actors.n; i++) {
        const CoreItem &a = v.stage.actors.v[i];
        Scan s;
        scanShowWindows(behaviourOf(a).conditions, s);
        if (s.showWindows.empty()) {
            out.untied++;
            continue;
        }
        out.tied++;
        bool on = true;
        for (const auto &w : s.showWindows) {
            on = on && progress >= w.first && progress <= w.second;
            changes.insert(w.first);
            changes.insert(w.second + 1);
        }
        if (!on) continue;
        out.shown++;
        const std::string name = itemName(v, ItemRef{ItemKind::Actor, i});
        out.names.push_back(name.empty() ? std::string(a.id != nullptr ? a.id : "?") + " (" + actorLookLabel(a, v.mod) + ")" : name);
    }
    out.changes.assign(changes.begin(), changes.end());
    return out;
}

ProfileWindows profileWindows(const StageView &v) {
    ProfileWindows w;
    const Scan s = scanStage(v);
    if (s.thresholds.empty()) return w;
    w.any = true;
    w.lowest = *std::min_element(s.thresholds.begin(), s.thresholds.end());
    w.highest = *std::max_element(s.thresholds.begin(), s.thresholds.end());
    return w;
}

int profileLevelSum(const TestProfile &p) {
    int sum = 0;
    for (const ProfilePartner &m : p.party) sum += m.level;
    return sum;
}

void profileSetLevelSum(TestProfile &p, int sum) {
    if (p.party.empty())
        for (int id : kStarterTeam) p.party.push_back({partnerKey(id), "", 10});
    const int n = static_cast<int>(p.party.size());
    sum = std::max(n, std::min(sum, n * kLevelMax));
    for (int i = 0; i < n; i++) p.party[i].level = sum / n + (i < sum % n ? 1 : 0);
}

void profilePresetSums(const ProfileWindows &w, int partyCount, int *below, int *inside, int *above) {
    const int n = partyCount > 0 ? partyCount : kPartyMax;
    *below = *inside = *above = -1;
    if (!w.any) return;
    if (w.lowest - 1 >= n) *below = (w.lowest - 1) / n * n; // an even split just under the lowest threshold
    if (w.highest <= n * kLevelMax) *above = (w.highest + n - 1) / n * n;
    if (w.highest > w.lowest) {
        int mid = (w.lowest + w.highest + n - 1) / 2 / n * n; // the middle of the window, an even split
        if (mid >= w.highest) mid = (w.highest - 1) / n * n;
        if (mid >= w.lowest) *inside = mid;
    }
}

TestProfile profileSuggest(const StageView &v) {
    TestProfile p;
    const Scan s = scanStage(v);
    std::vector<std::string> items;
    if (hasFishing(v)) items.push_back(kFishingPole);
    if (hasHiddenSpots(v)) addUnique(items, kTreeBoots);
    for (const std::string &i : s.items)
        if (std::find(s.rewards.begin(), s.rewards.end(), i) == s.rewards.end()) addUnique(items, i); // a reward of the stage is what the test is about
    for (const std::string &i : items) p.items.emplace_back(i, 1);
    for (const std::string &n : s.vars) p.modVars.emplace_back(n, 0);
    if (!s.showWindows.empty()) { // the progress that puts the most actors on the map (a test at progress 0 shows an empty stage)
        int best = -1, bestCount = 0, top = 0;
        for (const auto &w : s.showWindows) top = std::max(top, w.second);
        for (int g = 0; g <= top; g++) {
            int count = 0;
            for (const auto &w : s.showWindows) count += g >= w.first && g <= w.second;
            bool better = count > bestCount || (count == bestCount && count > 0 && best < 4 && g >= 4); // 4 and up: the field menu works (field.c)
            if (better) best = g, bestCount = count;
        }
        if (best >= 0) {
            p.hasProgress = true;
            p.progress = best;
        }
    } else if (s.hasProgress) {
        p.hasProgress = true;
        p.progress = s.progress;
    }
    ProfileWindows w = profileWindows(v);
    int sum = 30; // level 10 each
    if (w.any) {
        int below, inside, above;
        profilePresetSums(w, kPartyMax, &below, &inside, &above);
        sum = inside >= 0 ? inside : above >= 0 ? above : w.lowest;
    }
    profileSetLevelSum(p, sum);
    p.about = "Suggested from what the stage holds.";
    return p;
}

// ---- the state of the section ---------------------------------------------------------------------------------------------------------------

namespace {

struct State {
    const StageView *view = nullptr;
    std::string key, path;
    bool fileExists = false;
    TestProfile base, edited; // base: what the file holds, or the suggestion while there is no file
    int depth = -1, serial = -1;
    std::string message;      // the result of the last save, or why the file could not be read
    bool messageBad = false;
};
State gS;
std::string gLastNote;
int gShotFormOpen = 0; // the screenshot opens the first Digivolution select after this many frames
int gShotFrames = 0; // frames the section keeps itself scrolled into view (the screenshot)

void loadState(const StageView &v) {
    gS = State();
    gS.view = &v;
    gS.key = v.mod + ":" + v.name + (v.patch ? "#patch" : "");
    gS.depth = v.history.undoDepth();
    gS.serial = v.history.serial();
    gS.path = profilePathOf(v);
    std::string err;
    std::error_code ec;
    if (!gS.path.empty() && fs::exists(gS.path, ec)) {
        if (profileLoad(gS.path, gS.base, err)) {
            gS.fileExists = true;
        } else {
            gS.message = trf("The profile file could not be read (%s); the suggested one is shown.", err.c_str());
            gS.messageBad = true;
        }
    }
    if (!gS.fileExists) gS.base = profileSuggest(v);
    gS.edited = gS.base;
}

State &ensureState(const StageView &v) {
    const std::string key = v.mod + ":" + v.name + (v.patch ? "#patch" : "");
    if (gS.view != &v || gS.key != key) loadState(v);
    else if (!gS.fileExists && gS.edited == gS.base && (gS.depth != v.history.undoDepth() || gS.serial != v.history.serial())) {
        gS.depth = v.history.undoDepth(); // the stage changed and the profile was not touched: the suggestion follows it
        gS.serial = v.history.serial();
        gS.base = profileSuggest(v);
        gS.edited = gS.base;
    }
    return gS;
}

std::string cachePathFor(const StageView &v) {
    char dir[PP_CAP];
    if (!portPath(PP_CACHE, dir, sizeof dir)) return "";
    std::string name = v.mod + "-" + v.name;
    for (char &c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) c = '_';
    return std::string(dir) + "/test-profile-" + name + ".json";
}

} // namespace

void profileForget() { gS = State(); }

TestProfile &profileCurrent(const StageView &v) { return ensureState(v).edited; }

bool profileDirty(const StageView &v) {
    const State &st = ensureState(v);
    return !(st.edited == st.base);
}

bool profileSaveCurrent(const StageView &v, std::string &err) {
    State &st = ensureState(v);
    if (st.path.empty()) {
        err = "there is no folder to keep it in";
        return false;
    }
    if (!profileSave(st.path, st.edited, err)) return false;
    st.base = st.edited;
    st.fileExists = true;
    return true;
}

int gShotFlagTick = -1; // --studio-shot-flags: counts the frames the editor's flag list is drawn; the picker opens at the third

int gShotProgressTick = -1; // --studio-shot-progress: the story progress select opens at the third frame the Money and story section is drawn

void profileRequestShot(bool flagPicker, bool progressPicker) {
    gShotFrames = 4;
    gShotFormOpen = progressPicker ? 0 : 4;
    gShotFlagTick = flagPicker ? 0 : -1;
    gShotProgressTick = progressPicker ? 0 : -1;
}

const std::string &profileLastTestNote() { return gLastNote; }

bool profileForTest(const StageView &v, std::string &path, std::string &note, std::string &err) {
    State &st = ensureState(v);
    if (st.fileExists && st.edited == st.base) {
        path = st.path;
        note = trf("the saved test profile (%s)", path.c_str());
    } else {
        path = cachePathFor(v);
        if (path.empty() || !profileSave(path, st.edited, err)) {
            if (err.empty() || path.empty()) err = "the Studio's cache folder cannot be written";
            return false;
        }
        note = st.fileExists ? tr("the test profile as edited here (not saved to its file)") : tr("the profile suggested from the stage (nothing saved yet)");
    }
    gLastNote = note;
    return true;
}

// ---- the section ------------------------------------------------------------------------------------------------------------------------------

namespace {


// A partner's title from a partner.json: "title" as text (the exported originals) or {"eng": ...} (a mod's).
std::string partnerTitleOf(const fs::path &file, std::string *discId) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    ExtJson root = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) return "";
    std::string title;
    const ExtJson *t = extJsonGet(&root, "title");
    if (t != nullptr && t->t == 1 && t->str != nullptr) title = t->str;
    else if (t != nullptr && t->t == 2) {
        const ExtJson *eng = extJsonGet(t, "eng");
        if (eng != nullptr && eng->t == 1 && eng->str != nullptr) title = eng->str;
    }
    const ExtJson *disc = extJsonGet(&root, "disc"), *id = disc != nullptr ? extJsonGet(disc, "id") : nullptr;
    if (discId != nullptr && id != nullptr && id->t == 1 && id->str != nullptr) *discId = id->str;
    extJsonFree(&root);
    return title;
}

// "dw3:partner/5" -> "Guilmon" (data/partners/<name>/partner.json of the export), "<mod>:<key>" -> the mod partner's English title.
const std::map<std::string, std::string> &partnerTitles() {
    static std::map<std::string, std::string> titles;
    static bool loaded = false;
    if (loaded) return titles;
    loaded = true;
    std::error_code ec;
    char data[PP_CAP];
    if (portPath(PP_DATA, data, sizeof data))
        for (const fs::directory_entry &e : fs::directory_iterator(fs::path(data) / "partners", ec)) {
            std::string id, title = partnerTitleOf(e.path() / "partner.json", &id);
            if (!id.empty() && !title.empty()) titles[id] = title;
        }
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE) continue;
        for (const fs::directory_entry &e : fs::directory_iterator(fs::path(r->dir) / "partners", ec)) {
            std::string title = partnerTitleOf(e.path() / "partner.json", nullptr);
            if (!title.empty()) titles[std::string(r->name) + ":" + e.path().filename().string()] = title;
        }
    }
    return titles;
}

std::string partnerLabel(const std::string &key) {
    if (key.empty()) return tr("(none)");
    auto it = partnerTitles().find(key);
    if (it != partnerTitles().end()) return it->second;
    if (key.compare(0, 12, "dw3:partner/") == 0) return trf("partner %s", key.c_str() + 12);
    return key;
}

// "dw3:partner/0".."dw3:partner/7" and the partners the enabled mods define (<mod dir>/partners/<key>/partner.json).
std::vector<std::string> partnerChoices() {
    std::vector<std::string> out;
    for (int i = 0; i < 8; i++) out.push_back(partnerKey(i));
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE) continue;
        std::error_code ec;
        std::vector<std::string> keys;
        for (const fs::directory_entry &e : fs::directory_iterator(fs::path(r->dir) / "partners", ec))
            if (e.is_directory(ec) && fs::exists(e.path() / "partner.json", ec)) keys.push_back(std::string(r->name) + ":" + e.path().filename().string());
        std::sort(keys.begin(), keys.end());
        out.insert(out.end(), keys.begin(), keys.end());
    }
    return out;
}

// ---- the digivolution select ------------------------------------------------------------------------------------------------------------

// DIGIMON_DATA's first 52 rows, as the id of the Digimon each one holds (src/engine/game/digimon.c, in table order; rows 0-7 are the partners' first forms,
// in partner order). The evolution lists of the original partners (tables/evolutions.json "digimon") name a form by its row + 1.
const int kFormIds[52] = {383, 385, 384, 3, 145, 366, 373, 31, 386, 387, 388, 5, 259, 367, 374, 20, 6, 260, 234, 389, 390, 391, 12, 26, 254, 368,
                          375, 211, 66, 27, 19, 56, 392, 393, 394, 213, 148, 369, 376, 214, 196, 144, 267, 359, 378, 372, 230, 59, 150, 381, 377, 151};

struct FormChoice {
    std::string key;   // "dw3:digimon/<id>" or "<mod>:<key>": what "form" holds
    std::string title; // "Greymon"
    std::string thumb; // a PNG path of the form's field sprite: only a partner's first form has one
};

bool readJsonFile(const fs::path &path, ExtJson &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    return extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out) == 0;
}

std::string formTitle(const std::string &key) {
    for (const RefEntry &e : digimonEntries())
        if (e.key == key) return e.title.empty() ? key : e.title;
    return key.find(':') != std::string::npos && key.compare(0, 4, "dw3:") != 0 ? key.substr(key.find(':') + 1) : key;
}

// The forms of a partner in the order the game offers them: its first form, then its evolution list (the original 44 entries of tables/evolutions.json for
// partners 0-7, the "evolution" of partner.json for a mod's partner). Cached per partner.
const std::vector<FormChoice> &formChoices(const std::string &partner) {
    static std::map<std::string, std::vector<FormChoice>> cache;
    auto hit = cache.find(partner);
    if (hit != cache.end()) return hit->second;
    std::vector<FormChoice> &out = cache[partner];
    auto add = [&](const std::string &key, const std::string &thumb) {
        for (const FormChoice &c : out)
            if (c.key == key) return;
        out.push_back({key, formTitle(key), thumb});
    };
    if (partner.compare(0, 12, "dw3:partner/") == 0) {
        const int n = std::atoi(partner.c_str() + 12);
        if (n < 0 || n > 7) return out;
        const CharacterEntry *c = findCharacter(catalogue(), 3 + n, ""); // characters 3-10 are the partners' followers
        add("dw3:digimon/" + std::to_string(kFormIds[n]), c != nullptr ? c->thumbPng : "");
        char data[PP_CAP];
        ExtJson j = ExtJson();
        if (portPath(PP_DATA, data, sizeof data) && readJsonFile(fs::path(data) / "tables" / "evolutions.json", j)) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            for (int entry = 0; rows != nullptr && rows->t == 2 && entry < 44; entry++) {
                const ExtJson *row = extJsonGet(rows, std::to_string(n * 100 + entry).c_str());
                const ExtJson *d = row != nullptr ? extJsonGet(row, "digimon") : nullptr;
                const int ref = d != nullptr && d->t == 0 ? static_cast<int>(d->num) : 0;
                if (ref >= 1 && ref <= 52) add("dw3:digimon/" + std::to_string(kFormIds[ref - 1]), "");
            }
            extJsonFree(&j);
        }
        return out;
    }
    const size_t colon = partner.find(':');
    if (colon == std::string::npos) return out;
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE || partner.compare(0, colon, r->name) != 0) continue;
        ExtJson j = ExtJson();
        if (!readJsonFile(fs::path(r->dir) / "partners" / partner.substr(colon + 1) / "partner.json", j)) continue;
        const ExtJson *first = extJsonGet(&j, "firstForm"), *evo = extJsonGet(&j, "evolution");
        if (first != nullptr && first->t == 1 && first->str != nullptr) add(first->str, "");
        for (int k = 0; evo != nullptr && evo->t == 4 && k < evo->n; k++) {
            const ExtJson *d = extJsonGet(&evo->v[k], "digimon");
            if (d != nullptr && d->t == 1 && d->str != nullptr) add(d->str, "");
        }
        extJsonFree(&j);
    }
    return out;
}

// "Digivolution": By level (recommended), Only the first form, then the partner's forms with their names and, for the first form, its field sprite.
// True in the frame a choice is made.
bool digivolutionSelect(ProfilePartner &m, float width) {
    const std::vector<FormChoice> &forms = formChoices(m.partner);
    const float em = ImGui::GetFontSize(), th = em * 1.8f;
    std::string label;
    const FormChoice *current = nullptr;
    for (const FormChoice &f : forms)
        if (f.key == m.form) current = &f;
    if (m.firstOnly) label = tr("Only the first form");
    else if (m.form.empty()) label = tr("By level (recommended)");
    else label = current != nullptr ? current->title : m.form;
    ImGui::SetNextItemWidth(width);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 20, 0), ImVec2(em * 40, em * 30)); // the list is wider than a narrow Inspector
    bool picked = false;
    if (gShotFormOpen > 0 && --gShotFormOpen == 0) ImGui::OpenPopup(ImHashStr("##ComboPopup", 0, ImGui::GetID("##digivolution")));
    if (!ImGui::BeginCombo("##digivolution", label.c_str())) return false;
    auto item = [&](const char *name, const char *about, bool selected, const std::string &thumb, bool hasThumb) {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool hit = ImGui::Selectable((std::string("##") + name).c_str(), selected, 0, ImVec2(0, th));
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float tx = pos.x + (hasThumb ? th + 6 : 4);
        dl->AddText(ImVec2(tx, pos.y + 1), ImGui::GetColorU32(ImGuiCol_Text), name);
        if (about[0] != '\0') dl->AddText(ImVec2(tx, pos.y + 1 + ImGui::GetTextLineHeight()), ImGui::GetColorU32(ImGuiCol_TextDisabled), about);
        if (hasThumb) {
            ImVec2 after = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(pos);
            drawThumbPng(thumb, th);
            ImGui::SetCursorScreenPos(after);
        }
        return hit;
    };
    if (item(tr("By level (recommended)"), tr("The game unlocks the forms this level allows"), !m.firstOnly && m.form.empty(), "", false)) {
        m.form.clear();
        m.firstOnly = false;
        picked = true;
    }
    if (item(tr("Only the first form"), tr("Whatever the level, it stays as it starts"), m.firstOnly, "", false)) {
        m.form.clear();
        m.firstOnly = true;
        picked = true;
    }
    ImGui::Separator();
    for (const FormChoice &f : forms) {
        ImGui::PushID(f.key.c_str());
        if (item(f.title.c_str(), f.key.c_str(), !m.firstOnly && f.key == m.form, f.thumb, !f.thumb.empty())) {
            m.form = f.key;
            m.firstOnly = false;
            picked = true;
        }
        ImGui::PopID();
    }
    if (forms.empty()) ImGui::TextDisabled("%s", tr("This partner's forms are not known."));
    ImGui::EndCombo();
    return picked;
}

// The width left for the first widget of a row that ends with `after` pixels of other widgets (a level field, a count, the "x" button) and `gaps` spaces between.
float restOfRow(float after, int gaps) { return std::max(ImGui::GetFontSize() * 6, ImGui::GetContentRegionAvail().x - after - gaps * ImGui::GetStyle().ItemSpacing.x); }
float removeWidth() { return ImGui::CalcTextSize("x").x + 2 * ImGui::GetStyle().FramePadding.x; }

void textWrappedDisabled(const char *text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

bool partnerCombo(const char *id, const std::string &current, std::string &chosen, float width) {
    bool picked = false;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo(id, partnerLabel(current).c_str())) {
        for (const std::string &k : partnerChoices())
        {
            if (ImGui::Selectable(partnerLabel(k).c_str(), k == current) && k != current) {
                chosen = k;
                picked = true;
            }
            ImGui::SameLine(); // the key is a secondary caption, not the name
            ImGui::TextDisabled("%s", k.c_str());
        }
        ImGui::EndCombo();
    }
    return picked;
}

bool isCounter(StageView &v, const std::string &name) {
    for (const std::string &n : flagNames(v, true))
        if (n == name) return true;
    return false;
}

} // namespace

std::string profileFlagCode(const std::string &text) {
    unsigned g = 0, f = 0;
    char *end = nullptr;
    const size_t colon = text.find(':');
    if (colon != std::string::npos) {
        const std::string gs = text.substr(0, colon), fs = text.substr(colon + 1);
        if (gs.empty() || fs.empty() || gs.size() > 2 || fs.size() > 2) return "";
        g = static_cast<unsigned>(std::strtoul(gs.c_str(), &end, 16));
        if (*end != '\0') return "";
        f = static_cast<unsigned>(std::strtoul(fs.c_str(), &end, 16));
        if (*end != '\0') return "";
    } else {
        if (text.size() < 3 || text.size() > 6 || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return "";
        const unsigned long code = std::strtoul(text.c_str() + 2, &end, 16);
        if (*end != '\0') return "";
        g = static_cast<unsigned>(code >> 8);
        f = static_cast<unsigned>(code & 0xFF);
    }
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%02X%02X", g, f);
    return buf;
}

std::string profileFlagKey(const std::string &code) {
    const std::string c = profileFlagCode(code);
    if (c.empty()) return "";
    const unsigned long v = std::strtoul(c.c_str() + 2, nullptr, 16);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%02lX:%lX", v >> 8, v & 0xFF);
    return buf;
}

namespace {

// The game's flags that start set: one row each, a searchable list of the flags the original stages use (with who sets and reads them); a flag typed as
// "GG:I" or "0xGGII" is accepted too. The game has no flags to add, so there is no "+ new".
void drawFlags(State &st) {
    TestProfile &p = st.edited;
    ImGui::SeparatorText(tr("Game flags that start set"));
    int remove = -1;
    for (int i = 0; i < static_cast<int>(p.flags.size()); i++) {
        ImGui::PushID(i);
        std::string chosen;
        if (uiRefPicker("##gameflag", usageCatalogue(nullptr).flags, profileFlagKey(p.flags[i]), chosen, nullptr, restOfRow(removeWidth(), 1), true)) {
            const std::string code = profileFlagCode(chosen);
            if (!code.empty()) p.flags[i] = code;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) remove = i;
        ImGui::PopID();
    }
    if (remove >= 0) p.flags.erase(p.flags.begin() + remove);
    std::string chosen;
    if (gShotFlagTick >= 0 && ++gShotFlagTick == 3) ImGui::OpenPopup("##pick##addgameflag");
    if (uiRefPicker("##addgameflag", usageCatalogue(nullptr).flags, "", chosen, tr("+ game flag"), 0.0f, true)) {
        const std::string code = profileFlagCode(chosen);
        if (!code.empty() && std::find(p.flags.begin(), p.flags.end(), code) == p.flags.end()) p.flags.push_back(code);
    }
}

void drawParty(State &st, const ProfileWindows &w) {
    TestProfile &p = st.edited;
    ImGui::SeparatorText(tr("Party"));
    int remove = -1;
    for (int i = 0; i < static_cast<int>(p.party.size()); i++) {
        ProfilePartner &m = p.party[i];
        ImGui::PushID(i);
        std::string chosen;
        if (partnerCombo("##partner", m.partner, chosen, restOfRow(ImGui::GetFontSize() * 5 + removeWidth(), 2))) m.partner = chosen;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
        ImGui::InputInt("##level", &m.level, 0, 0);
        m.level = std::max(1, std::min(kLevelMax, m.level));
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Level of the partner. The game's level-sum conditions add the three up."));
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) remove = i;
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", tr("Digivolution"));
        digivolutionSelect(m, -FLT_MIN);
        textWrappedDisabled(m.firstOnly ? tr("It stays in its first form whatever its level.")
                            : m.form.empty() ? tr("The game unlocks the forms this level allows and uses the latest.")
                                             : tr("It is given this form and the ones that lead to it."));
        ImGui::PopID();
    }
    if (remove >= 0) p.party.erase(p.party.begin() + remove);
    if (static_cast<int>(p.party.size()) < kPartyMax && ImGui::SmallButton(trId("+ partner"))) {
        std::set<std::string> used;
        for (const ProfilePartner &m : p.party) used.insert(m.partner);
        std::string pick = partnerKey(0);
        for (int id : kStarterTeam)
            if (used.count(partnerKey(id)) == 0) { pick = partnerKey(id); break; }
        p.party.push_back({pick, "", 10});
    }
    const int sum = profileLevelSum(p);
    if (w.any) {
        textWrappedDisabled((w.lowest == w.highest ? trf("Levels add up to %d (this stage's conditions switch at %d).", sum, w.lowest) : trf("Levels add up to %d (this stage's conditions switch at %d and %d).", sum, w.lowest, w.highest)).c_str());
        int below, inside, above;
        profilePresetSums(w, static_cast<int>(p.party.size()), &below, &inside, &above);
        struct Preset { const char *label; int sum; const char *tip; } presets[3] = {
            {TR_NOOP("Below"), below, TR_NOOP("Levels add up to %d: under the lowest threshold (%d).")},
            {TR_NOOP("Inside"), inside, TR_NOOP("Levels add up to %d: between the lowest threshold (%d) and the highest (%d).")},
            {TR_NOOP("Above"), above, TR_NOOP("Levels add up to %d: the highest threshold (%d) or more.")},
        };
        for (int i = 0; i < 3; i++) {
            if (i > 0) ImGui::SameLine();
            ImGui::BeginDisabled(presets[i].sum < 0);
            if (ImGui::Button((std::string(tr(presets[i].label)) + "###preset" + std::to_string(i)).c_str())) profileSetLevelSum(p, presets[i].sum);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && presets[i].sum >= 0) {
                const int shownThreshold = i == 0 ? w.lowest : i == 1 ? w.lowest : w.highest;
                uiTooltipText(trf(tr(presets[i].tip), presets[i].sum, shownThreshold, w.highest).c_str());
            }
        }
    } else {
        textWrappedDisabled(trf("Levels add up to %d.", sum).c_str());
    }
}

void drawItems(StageView &v, State &st) {
    (void)v;
    TestProfile &p = st.edited;
    ImGui::SeparatorText(tr("Items"));
    int remove = -1;
    for (int i = 0; i < static_cast<int>(p.items.size()); i++) {
        ImGui::PushID(i);
        std::string chosen;
        if (uiRefPicker("##item", itemEntries(), p.items[i].first, chosen, nullptr, restOfRow(ImGui::GetFontSize() * 5 + removeWidth(), 2))) p.items[i].first = chosen;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
        ImGui::InputInt("##count", &p.items[i].second, 0, 0);
        p.items[i].second = std::max(1, std::min(kItemMax, p.items[i].second));
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) remove = i;
        ImGui::PopID();
    }
    if (remove >= 0) p.items.erase(p.items.begin() + remove);
    auto have = [&](const char *key) {
        for (const auto &it : p.items)
            if (it.first == key) return true;
        return false;
    };
    std::string chosen;
    if (uiRefPicker("##additem", itemEntries(), "", chosen, tr("+ item"))) {
        if (!have(chosen.c_str())) p.items.emplace_back(chosen, 1);
    }
    ImGui::BeginDisabled(have(kFishingPole));
    if (ImGui::SmallButton(trId("+ Fishing Pole"))) p.items.emplace_back(kFishingPole, 1);
    ImGui::EndDisabled();
    uiSameLineIfFits(tr("+ Tree Boots"));
    ImGui::BeginDisabled(have(kTreeBoots));
    if (ImGui::SmallButton(trId("+ Tree Boots"))) p.items.emplace_back(kTreeBoots, 1);
    ImGui::EndDisabled();
}

void drawOthers(StageView &v, State &st) {
    TestProfile &p = st.edited;
    ImGui::SeparatorText(tr("Money and story"));
    if (gShotProgressTick >= 0 && gShotProgressTick < 3) ImGui::SetScrollHereY(0.0f); // the screenshot brings the section into view
    if (uiGridBegin("##profilemisc")) {
        uiGridRow(tr("money"));
        ImGui::Checkbox("##hasmoney", &p.hasMoney);
        ImGui::SameLine();
        ImGui::BeginDisabled(!p.hasMoney);
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputInt("##money", &p.money, 0, 0);
        p.money = std::max(0, std::min(kMoneyMax, p.money));
        ImGui::EndDisabled();
        uiGridRow(tr("progress"), tr("The story progress the game starts at (GAME.progress). The game's characters show up in story windows of it (the progress_ranges table): the line below says who is on this map at the chosen value. Unchecked: the test's own."));
        ImGui::Checkbox("##hasprogress", &p.hasProgress);
        ImGui::SameLine();
        ImGui::BeginDisabled(!p.hasProgress);
        std::string chosenStep; // the story steps by name, grouped by chapter and searchable; a number typed in is accepted too
        if (uiRefPicker("##progress", usageCatalogue(nullptr).progress, std::to_string(p.progress), chosenStep, nullptr, -FLT_MIN, true) && !chosenStep.empty()) {
            char *end = nullptr;
            const long n = std::strtol(chosenStep.c_str(), &end, 0);
            if (end != chosenStep.c_str() && *end == '\0') p.progress = static_cast<int>(std::max(0L, std::min(0x1FFL, n)));
        }
        if (gShotProgressTick >= 0 && ++gShotProgressTick == 3) ImGui::OpenPopup("##pick##progress");
        ImGui::EndDisabled();
        uiGridEnd();
    }
    if (p.hasProgress) { // the story step the number is: where the game's code moves the story on to it, when it does
        const std::string step = usageStepTitle(p.progress);
        if (!step.empty()) ImGui::TextDisabled("%s", step.c_str());
    }
    if (p.hasProgress) { // what the chosen progress means on this map: who is there, and where that changes
        const ProgressView pv = profileProgressView(v, p.progress);
        if (pv.tied == 0) {
            textWrappedDisabled(tr("No actor of this stage depends on the story progress."));
        } else {
            std::string who;
            for (size_t i = 0; i < pv.names.size() && i < 6; i++) who += (i ? ", " : "") + pv.names[i];
            if (pv.names.size() > 6) who += trf(" and %d more", static_cast<int>(pv.names.size()) - 6);
            const std::string line = trf("At progress %d, %d of the %d actors tied to the story are on the map", p.progress, pv.shown, pv.tied) + (who.empty() ? "." : ": " + who + ".");
            textWrappedDisabled(line.c_str());
            if (pv.untied > 0) textWrappedDisabled(trf("%d more do not depend on the story.", pv.untied).c_str());
            if (!pv.changes.empty()) {
                ImGui::TextDisabled("%s", tr("Changes at:"));
                for (size_t i = 0; i < pv.changes.size() && i < 12; i++) {
                    char label[16];
                    std::snprintf(label, sizeof label, "%d##chg%d", pv.changes[i], static_cast<int>(i));
                    uiSameLineIfFits(label);
                    if (ImGui::SmallButton(label)) p.progress = pv.changes[i]; // jump to where the map's people change
                }
            }
        }
    }
    ImGui::SeparatorText(tr("Mod variables"));
    int remove = -1;
    for (int i = 0; i < static_cast<int>(p.modVars.size()); i++) {
        ImGui::PushID(i);
        std::string chosen;
        if (uiFlagCombo(v, "##var", p.modVars[i].first, isCounter(v, p.modVars[i].first), chosen, nullptr, restOfRow(ImGui::GetFontSize() * 5 + removeWidth(), 2))) p.modVars[i].first = chosen;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
        ImGui::InputInt("##value", &p.modVars[i].second, 0, 0);
        ImGui::SameLine();
        if (ImGui::SmallButton("x")) remove = i;
        ImGui::PopID();
    }
    if (remove >= 0) p.modVars.erase(p.modVars.begin() + remove);
    std::string chosen;
    auto addVar = [&](const std::string &name) {
        for (const auto &mv : p.modVars)
            if (mv.first == name) return;
        p.modVars.emplace_back(name, 0);
    };
    if (uiFlagCombo(v, "##addflag", "", false, chosen, tr("+ flag"))) addVar(chosen);
    if (!flagNames(v, true).empty()) {
        ImGui::SameLine();
        if (uiFlagCombo(v, "##addcounter", "", true, chosen, tr("+ counter"))) addVar(chosen);
    }
}

} // namespace

namespace {

bool gProfileDialogWant = false, gProfileDialogOpen = false;

// Save and Reset, with what came of them (shared by the summary and the dialog).
void drawProfileButtons(StageView &v, State &st) {
    TestProfile &p = st.edited;
    ImGui::BeginDisabled(st.path.empty());
    if (ImGui::Button(trId("Save profile"))) {
        std::string err;
        if (profileSaveCurrent(v, err)) {
            st.message = tr("Saved.");
            st.messageBad = false;
        } else {
            st.message = trf("The profile could not be saved: %s", err.c_str());
            st.messageBad = true;
        }
    }
    ImGui::EndDisabled();
    uiSameLineIfFits(tr("Reset to suggested"));
    if (ImGui::Button(trId("Reset to suggested"))) {
        p = profileSuggest(v);
        st.message.clear();
    }
    if (!st.message.empty()) {
        if (st.messageBad) ImGui::TextColored(themeError(), "%s", st.message.c_str());
        else textWrappedDisabled(st.message.c_str());
    }
}

} // namespace

// The Inspector keeps a summary of the profile (who is in the party, items, money, story) and "Edit..." opens the whole editor in a dialog.
void drawTestProfileSection(StageView &v, bool open) {
    open = open || gShotFrames > 0; // the screenshots of the profile want it open
    if (open) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    const bool sectionOpen = open ? uiHeaderRow(trId("Test profile")) : uiSection(trId("Test profile"), false);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("What the game starts a test of this stage with: your party, items, money and story progress."));
    if (!sectionOpen) return;
    State &st = ensureState(v);
    TestProfile &p = st.edited;
    if (gShotFrames > 0) {
        gShotFrames--;
        ImGui::SetScrollHereY(0.0f);
        if (gShotFrames == 1) gProfileDialogWant = true;
    }
    const bool dirty = !(st.edited == st.base);
    if (uiGridBegin("##profilesummary")) {
        uiGridRow(tr("party"));
        std::string party;
        for (const ProfilePartner &m : p.party) party += (party.empty() ? "" : ", ") + partnerLabel(m.partner) + " " + trf("Lv %d", m.level);
        uiTextEllipsis(party.empty() ? tr("(none)") : party.c_str());
        uiGridRow(tr("items"));
        ImGui::Text("%d", static_cast<int>(p.items.size()));
        uiGridRow(tr("money"));
        ImGui::TextUnformatted(p.hasMoney ? std::to_string(p.money).c_str() : tr("the test's own"));
        uiGridRow(tr("progress"));
        ImGui::TextUnformatted(p.hasProgress ? std::to_string(p.progress).c_str() : tr("the test's own"));
        uiGridEnd();
    }
    if (dirty) themeLabel(themeWarn(), ICON_CIRCLE_ALERT, tr("Edited, not saved"));
    if (ImGui::Button(trId("Edit profile..."))) gProfileDialogWant = true;
    uiSameLineIfFits(tr("Save profile"));
    drawProfileButtons(v, st);
    if (!profileLastTestNote().empty()) textWrappedDisabled(trf("Last test used %s.", profileLastTestNote().c_str()).c_str());
}

// The editor of the profile: party, items, money and story, mod variables and a note.
void drawTestProfileDialog(StageView &v) {
    if (gProfileDialogWant) {
        gProfileDialogWant = false;
        gProfileDialogOpen = true;
        ImGui::OpenPopup("###profileDialog");
    }
    if (!gProfileDialogOpen) return;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 36, vp->Size.y * 0.8f), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 28, em * 16), ImVec2(vp->Size.x * 0.9f, vp->Size.y * 0.9f));
    const std::string title = std::string(tr("Test profile")) + "###profileDialog";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        gProfileDialogOpen = false; // closed with Escape
        return;
    }
    State &st = ensureState(v);
    TestProfile &p = st.edited;
    textWrappedDisabled(st.fileExists ? tr("Saved with the stage in:") : tr("Suggested from what this stage holds; nothing is saved yet. It will be written to:"));
    uiTextEllipsis(st.path.empty() ? tr("(no folder)") : st.path.c_str());
    if (!(st.edited == st.base)) themeLabel(themeWarn(), ICON_CIRCLE_ALERT, tr("Edited, not saved"));
    ImGui::BeginChild("##profileBody", ImVec2(0, -(ImGui::GetFrameHeightWithSpacing() * 2 + ImGui::GetStyle().ItemSpacing.y)));
    const ProfileWindows w = profileWindows(v);
    drawParty(st, w);
    drawItems(v, st);
    drawFlags(st);
    drawOthers(v, st);
    ImGui::SeparatorText(tr("Note"));
    static std::array<char, 256> about{};
    const ImGuiID id = ImGui::GetID("##profileabout");
    if (ImGui::GetCurrentContext()->ActiveId != id) std::snprintf(about.data(), about.size(), "%s", p.about.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText("##profileabout", about.data(), about.size())) p.about = about.data();
    ImGui::EndChild();
    drawProfileButtons(v, st);
    ImGui::SameLine();
    if (ImGui::Button(trId("Done"))) {
        gProfileDialogOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::vector<std::pair<std::string, std::string>> profileFormsOf(const std::string &partner) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const FormChoice &f : formChoices(partner)) out.emplace_back(f.key, f.title);
    return out;
}
