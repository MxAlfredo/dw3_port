// The Flags panel; see flags_panel.h.
#include "flags_panel.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include <cfloat>

#include "imgui.h"
#include "behaviour.h"
#include "icons.h"
#include "theme.h"
#include "ui_widgets.h"
#include "imgui_internal.h"
#include "mod_texts.h"
#include "panels.h"
#include "i18n.h"

extern "C" {
#include "../core/json.h"
}

namespace fs = std::filesystem;

const char *const kFlagsWindow = TR_NOOP("Flags");

namespace {

struct Ctx {
    std::string stage;
    ItemKind kind = ItemKind::None;
    int index = -1;
    std::string id;
    int talk = -1;
    std::string words; // the first words of that talk, when its text is the mod's own
    bool openable = false;
};

std::string whereText(const Ctx &c, bool write) {
    std::string w = c.id.empty() ? std::string(kindLabel(c.kind)) : std::string(kindLabel(c.kind)) + " " + c.id;
    if (c.talk >= 0 && !c.words.empty()) w += write ? trf(", \"%s\", actions", c.words.c_str()) : trf(", \"%s\", conditions", c.words.c_str());
    else if (c.talk >= 0) w += write ? trf(", talk %d, actions", c.talk + 1) : trf(", talk %d, conditions", c.talk + 1);
    else w += c.kind == ItemKind::Actor ? tr(", appears when") : c.kind == ItemKind::Slot ? tr(", opens when") : tr(", conditions");
    return c.stage.empty() ? w : c.stage + ": " + w;
}

struct Builder {
    std::string mod;
    const ModTexts *texts = nullptr; // the mod's own texts: a talk "<mod>:<name>" is named by its first words
    const StageView *viewForWords = nullptr;
    std::map<std::string, FlagInfo> byName;

    void add(const std::string &name, bool counter, bool write, const Ctx &c) {
        FlagInfo &f = byName[name];
        f.name = name;
        f.counter = f.counter || counter;
        f.ownMod = name.compare(0, mod.size() + 1, mod + ":") == 0;
        FlagUse u;
        u.stage = c.stage;
        u.kind = c.kind;
        u.index = c.index;
        u.talk = c.talk;
        u.openable = c.openable;
        u.where = whereText(c, write);
        (write ? f.writes : f.reads).push_back(u);
    }

    // rows of a "conditions" (write = false) or "actions" list
    void rows(const ExtJson &list, bool write, const Ctx &c) {
        if (list.t != 4) return;
        for (int i = 0; i < list.n; i++) {
            const ExtJson &r = list.v[i];
            if (r.t != 4 || r.n < 2 || r.v[0].t != 1 || r.v[1].t != 1 || r.v[0].str == nullptr || r.v[1].str == nullptr) continue;
            std::string kind = r.v[0].str, name = r.v[1].str;
            if (name.compare(0, 4, "dw3:") == 0) continue; // the engine's own (dw3:battle-won/...): not the mod's to write
            if (!write && kind == "mod-flag") add(name, false, false, c);
            else if (!write && kind == "mod-var") add(name, true, false, c);
            else if (write && kind == "mod-flag") add(name, false, true, c);
            else if (write && (kind == "set-var" || kind == "ask")) add(name, true, true, c);
        }
    }

    void item(const ExtJson &o, Ctx c) {
        if (o.t == 4) {
            for (int i = 0; i < o.n; i++) item(o.v[i], c);
            return;
        }
        if (o.t != 2) return;
        for (int k = 0; k < o.n; k++) {
            std::string key = o.keys[k];
            if (key == "conditions") rows(o.v[k], false, c);
            else if (key == "actions") rows(o.v[k], true, c);
            else if (key == "talks" && o.v[k].t == 4) {
                for (int t = 0; t < o.v[k].n; t++) {
                    Ctx tc = c;
                    tc.talk = t;
                    const ExtJson *text = o.v[k].v[t].t == 2 ? extJsonGet(&o.v[k].v[t], "text") : nullptr;
                    if (texts != nullptr && text != nullptr && text->t == 1 && text->str != nullptr) {
                        Talk probe;
                        probe.text = text->str;
                        tc.words = talkWordsOf(*viewForWords, probe, 30);
                    }
                    item(o.v[k].v[t], tc);
                }
            } else if (o.v[k].t == 2 || o.v[k].t == 4) item(o.v[k], c);
        }
    }
};

const struct { const char *key; ItemKind kind; } kLists[] = {
    {"spawns", ItemKind::Spawn}, {"slots", ItemKind::Slot}, {"actors", ItemKind::Actor}, {"events", ItemKind::Event}, {"battles", ItemKind::Battle}, {"objects", ItemKind::Object}};

// A stage file read from disk (stage-v2: lists of items; a patch: {"add": [...], "patch": [...]} in the same keys).
void scanFile(Builder &b, const std::string &stage, const fs::path &file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string text = ss.str();
    ExtJson root = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) return;
    const ExtJson *fmt = extJsonGet(&root, "format");
    bool v2 = fmt != nullptr && fmt->t == 1 && fmt->str != nullptr && std::string(fmt->str) == "stage-v2";
    for (const auto &l : kLists) {
        const ExtJson *list = extJsonGet(&root, l.key);
        if (list == nullptr) continue;
        if (list->t == 4 && v2) {
            for (int i = 0; i < list->n; i++) {
                Ctx c;
                c.stage = stage;
                c.kind = l.kind;
                c.index = i;
                c.openable = true;
                const ExtJson *id = extJsonGet(&list->v[i], "id");
                if (id != nullptr && id->t == 1 && id->str != nullptr) c.id = id->str;
                b.item(list->v[i], c);
            }
        } else {
            Ctx c;
            c.stage = stage;
            c.kind = l.kind;
            b.item(*list, c);
        }
    }
    extJsonFree(&root);
}

void scanLive(Builder &b, const StageView &v) {
    const CoreItemList *lists[] = {&v.stage.spawns, &v.stage.slots, &v.stage.actors, &v.stage.events, &v.stage.battles, &v.stage.objects};
    for (size_t k = 0; k < 6; k++) {
        for (int i = 0; i < lists[k]->n; i++) {
            Ctx c;
            c.stage = v.name;
            c.kind = kLists[k].kind;
            c.index = i;
            c.openable = true;
            c.id = lists[k]->v[i].id != nullptr ? lists[k]->v[i].id : "";
            b.item(lists[k]->v[i].rest, c);
        }
    }
}

struct Cache {
    const StageView *view = nullptr;
    int serial = -1;
    FlagIndex index;
    std::vector<std::pair<std::string, bool>> reserved; // "<mod>:<name>", counter
    std::string reservedMod;
};
Cache gCache;

void build(const StageView &v) {
    Builder b;
    b.mod = v.mod;
    b.texts = &v.texts;
    b.viewForWords = &v;
    std::string modDir = modDirOfStage(v);
    std::error_code ec;
    for (const auto &d : fs::directory_iterator(fs::path(modDir) / "stages", ec)) {
        if (!d.is_directory() || d.path().filename().string() == v.name) continue;
        scanFile(b, d.path().filename().string(), d.path() / "stage.json");
    }
    scanLive(b, v);
    if (gCache.reservedMod != v.mod) {
        gCache.reserved.clear();
        gCache.reservedMod = v.mod;
    }
    for (const auto &r : gCache.reserved) {
        FlagInfo &f = b.byName[r.first];
        if (f.name.empty()) {
            f.name = r.first;
            f.counter = r.second;
            f.ownMod = true;
            f.reserved = true;
        }
    }
    gCache.index.mod = v.mod;
    gCache.index.flags.clear();
    for (auto &kv : b.byName) gCache.index.flags.push_back(kv.second);
    gCache.view = &v;
    gCache.serial = v.history.serial();
}

} // namespace

const FlagIndex &flagIndex(const StageView &v) {
    if (gCache.view != &v || gCache.serial != v.history.serial()) build(v);
    return gCache.index;
}

std::vector<std::string> flagNames(const StageView &v, bool counter) {
    std::vector<std::string> out;
    for (const FlagInfo &f : flagIndex(v).flags)
        if (f.counter == counter || (counter && f.counter)) out.push_back(f.name);
    return out;
}

bool flagReserve(const StageView &v, const std::string &name, bool counter, std::string &why) {
    bool ok = !name.empty() && name.size() <= 100;
    for (char c : name) ok = ok && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '/');
    if (!ok) {
        why = tr("a name is 1 to 100 characters of a-z, 0-9, _ - and /");
        return false;
    }
    std::string full = v.mod + ":" + name;
    for (const FlagInfo &f : flagIndex(v).flags)
        if (f.name == full) {
            why = trf("%s exists already", full.c_str());
            return false;
        }
    gCache.reserved.emplace_back(full, counter);
    gCache.reservedMod = v.mod;
    gCache.view = nullptr; // rebuild
    return true;
}

std::string flagWarning(const FlagInfo &f) {
    if (!f.ownMod || f.reserved) return "";
    if (!f.reads.empty() && f.writes.empty()) return tr("read but never written: it never changes (always off)");
    if (f.reads.empty() && !f.writes.empty()) return tr("written but never read: it changes nothing");
    return "";
}

static bool gShowTab = false;
void flagsPanelShowTab(bool on) { gShowTab = on; }

void drawFlagsPanel(StageView *v, FlagsRequest &request) {
    if (!panelOpen(PANEL_FLAGS)) return;
    if (gShowTab) ImGui::SetNextWindowFocus();
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 18, ImGui::GetFontSize() * 6), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::Begin(trId(kFlagsWindow));
    if (v == nullptr || v->readOnly) {
        uiEmptyHint(ICON_FLAG, tr("Open a mod stage to see its flags."));
        ImGui::End();
        return;
    }
    static char nameBuf[96] = "";
    static int newType = 0;
    static std::string newError;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    ImGui::InputTextWithHint("##newflag", tr("new name, e.g. met-fisher"), nameBuf, sizeof nameBuf);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
    {
        const std::string types = std::string(tr("flag")) + '\0' + tr("counter") + '\0';
        ImGui::Combo("##newtype", &newType, types.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button(trId("+ new flag"))) {
        if (flagReserve(*v, nameBuf, newType == 1, newError)) {
            newError.clear();
            nameBuf[0] = '\0';
        }
    }
    ImGui::SameLine();
    uiHelpMarker((trf("Flags and counters of %s. A flag is on or off (mod-flag); a counter holds a number (mod-var, set-var, ask). Click a place to open it.", v->mod.c_str()) + "\n\n" + tr("A new name is offered in the pickers; it is saved once a condition or action uses it.")).c_str());
    if (!newError.empty()) ImGui::TextColored(themeError(), "%s", newError.c_str());
    ImGui::Separator();

    const FlagIndex &fresh = flagIndex(*v); // a reserved name changes the index
    if (fresh.flags.empty()) uiEmptyHint(ICON_FLAG, tr("No flag is used yet."));
    for (const FlagInfo &f : fresh.flags) {
        std::string warn = flagWarning(f);
        ImGui::PushID(f.name.c_str());
        std::string head = f.name + "  " + (f.counter ? tr("(counter)") : tr("(flag)")) + "  " + trf("read %d, written %d", static_cast<int>(f.reads.size()), static_cast<int>(f.writes.size()));
        if (!f.ownMod) head += std::string("  ") + tr("[another mod]");
        if (f.reserved) head += std::string("  ") + tr("[not used yet]");
        if (!warn.empty()) ImGui::PushStyleColor(ImGuiCol_Text, themeWarn());
        bool open = ImGui::TreeNodeEx("##flag", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", head.c_str());
        if (!warn.empty()) ImGui::PopStyleColor();
        if (open) {
            if (!warn.empty()) ImGui::TextColored(themeWarn(), tr("Warning: %s"), warn.c_str());
            for (int pass = 0; pass < 2; pass++) {
                const std::vector<FlagUse> &uses = pass == 0 ? f.reads : f.writes;
                if (uses.empty()) continue;
                ImGui::TextDisabled("%s", pass == 0 ? tr("Read in (conditions)") : tr("Written in (actions)"));
                for (size_t i = 0; i < uses.size(); i++) {
                    ImGui::PushID(static_cast<int>(pass * 1000 + i));
                    bool clickable = uses[i].openable;
                    if (ImGui::Selectable(uses[i].where.c_str(), false, clickable ? 0 : ImGuiSelectableFlags_Disabled) && clickable) {
                        request.open = true;
                        request.stage = uses[i].stage;
                        request.item = ItemRef{uses[i].kind, uses[i].index};
                        request.talk = uses[i].talk;
                    }
                    ImGui::PopID();
                }
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    ImGui::End();
}
