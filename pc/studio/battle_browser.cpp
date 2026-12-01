// The Battle browser; see battle_browser.h.
#include "battle_browser.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdlib>
#include <cstring>

#include "battle_stages.h"
#include "content_actions.h"
#include "content_browser.h"
#include "dna_model.h"
extern "C" {
#include "../shim/mods.h"
}
#include "dna_player.h"
#include "effect_edit_ui.h"
#include "effect_models.h"
#include "effects_ui.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "inspector.h"
#include "model_ui.h"
#include "panels.h"
#include "record_editor.h"
#include "theme.h"
#include "ui_widgets.h"
#include "workspaces.h"

extern "C" {
#include "../shim/effect_model_mod.h"
#include "../shim/sprite_fx_mod.h"
}

const char *const kBattleBrowserWindow = TR_NOOP("Battle browser");

namespace {

constexpr int kKinds = 6;

struct Item {
    BattleKind kind = BattleKind::Digimon;
    ContentOrigin origin = ContentOrigin::Original;
    std::string source;   // "" for the game's, else the mod
    std::string key;      // see battleBrowserOpen
    std::string title;
    std::string detail;   // the tooltip's second line
    std::string search;   // lower case
    int id = -1;          // an effect, effect model or stage number, a DNA pair's index; -1 for the rest
};

struct State {
    char search[128] = "";
    ContentFilter filter = ContentFilter::All;
    BattleKind selKind = BattleKind::Digimon;
    std::string selSource, selKey;
    bool selected = false;
    std::vector<Item> items;                       // every item, grouped by kind in the order below
    const void *builtFor = nullptr;
    size_t builtEntries = 0;
    int builtGeneration = -1;
    unsigned builtSfx = 0, builtEmod = 0;
    bool built = false;
    std::vector<Item> recent;                      // newest first
    StageBrowser *browser = nullptr;
    std::vector<DnaScene> scenes;                  // the game's own DNA pairs, read once
    bool scenesRead = false;
};
State G;

const BattleKind kOrder[kKinds] = {BattleKind::Digimon, BattleKind::Technique, BattleKind::SpriteEffect, BattleKind::EffectModel, BattleKind::DnaAnimation, BattleKind::Stage};

const char *kindName(BattleKind k) {
    switch (k) {
    case BattleKind::Digimon: return tr("Digimon");
    case BattleKind::Technique: return tr("Techniques");
    case BattleKind::SpriteEffect: return tr("Sprite effects");
    case BattleKind::EffectModel: return tr("Effect models");
    case BattleKind::DnaAnimation: return tr("DNA animations");
    case BattleKind::Stage: return tr("Battle stages");
    }
    return "";
}

const char *kindIcon(BattleKind k) {
    switch (k) {
    case BattleKind::Digimon: return ICON_BOX;
    case BattleKind::Technique: return ICON_ZAP;
    case BattleKind::SpriteEffect: return ICON_SPARKLES;
    case BattleKind::EffectModel: return ICON_LAYERS;
    case BattleKind::DnaAnimation: return ICON_PLAY;
    case BattleKind::Stage: return ICON_TREES;
    }
    return "";
}

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool endsWith(const std::string &s, const char *tail) {
    const size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

ImVec4 originColour(ContentOrigin o) { return o == ContentOrigin::Original ? themeTextMuted() : o == ContentOrigin::Own ? themeOk() : themeWarn(); }

const char *originWord(ContentOrigin o) { return o == ContentOrigin::Original ? tr("original") : o == ContentOrigin::Own ? tr("own") : tr("changed"); }

std::string formTitle(const StageBrowser &b, const std::string &ref) {
    const ContentEntry *e = contentAt(b.content, ContentType::Digimon, ref.rfind("dw3:", 0) == 0 ? "" : ref.substr(0, ref.find(':')), ref);
    return e != nullptr ? e->title : ref;
}

void add(BattleKind k, ContentOrigin o, const std::string &source, const std::string &key, const std::string &title, const std::string &detail, int id = -1) {
    Item it;
    it.kind = k;
    it.origin = o;
    it.source = source;
    it.key = key;
    it.title = title;
    it.detail = detail;
    it.id = id;
    it.search = lower(title + " " + key + " " + source);
    G.items.push_back(std::move(it));
}

// Every item of every kind, from the data the modules already read; rebuilt when the index or a registry changes.
void rebuild(const StageBrowser &b) {
    G.items.clear();
    // Digimon: the 3D model entries (the game's fighters, a mod's own models and the models it takes by reference)
    for (BattleKind k : kOrder) {
        if (k == BattleKind::Digimon) {
            for (const ContentEntry &e : b.content.entries)
                if (e.type == ContentType::Model) add(k, e.origin, e.source, e.key, e.title, e.detail);
        } else if (k == BattleKind::Technique) {
            for (const ContentEntry &e : b.content.entries)
                if (e.type == ContentType::Tech) add(k, e.origin, e.source, e.key, e.title, e.detail);
        } else if (k == BattleKind::SpriteEffect) {
            for (int i = 0; i < sfxmCount(); i++) {
                const SfxmEffect *fx = sfxmAt(i);
                add(k, fx->replaces >= 0 ? ContentOrigin::Changed : ContentOrigin::Own, fx->mod, fx->name, std::string(fx->mod) + ":" + fx->name, fx->replaces >= 0 ? trf("replaces the game's effect %d", fx->replaces) : std::string(tr("a new effect")), fx->id);
            }
            for (int id : effectsGameIds()) add(k, ContentOrigin::Original, "", std::to_string(id), effectName(id), "", id);
        } else if (k == BattleKind::EffectModel) {
            for (int i = 0; i < emodCount(); i++) {
                const EmodEffect *m = emodAt(i);
                add(k, ContentOrigin::Own, m->mod, m->name, std::string(m->mod) + ":" + m->name, "", m->id);
            }
            for (int id : effectModelIds())
                if (emodFind(id) == nullptr) add(k, ContentOrigin::Original, "", std::to_string(id), trf("Effect model %d", id), "", id); // (the list has the mods' ids too: they are above)
        } else if (k == BattleKind::DnaAnimation) {
            for (int m = 0; m < modsReportCount(); m++) { // the mods' pairs (content/dna.json): the animations of what the partner documents' DNA tabs hold
                const ModsReport *r = modsReportAt(m);
                DnaDoc d;
                std::string why;
                if (r->status != MODS_REP_ACTIVE || !d.open(r->name, why)) continue;
                for (const DnaDoc::Rec &rec : d.records())
                    add(k, ContentOrigin::Own, r->name, rec.key, formTitle(b, rec.a) + " + " + formTitle(b, rec.b), rec.digimon.empty() ? std::string() : trf("makes %s", formTitle(b, rec.digimon).c_str()));
            }
            if (!G.scenesRead) {
                G.scenes = dnaView({}).scenes;
                G.scenesRead = true;
            }
            for (size_t i = 0; i < G.scenes.size(); i++) {
                const DnaScene &s = G.scenes[i];
                add(k, ContentOrigin::Original, "", std::to_string(i), formTitle(b, s.a) + " + " + formTitle(b, s.b), s.result.empty() ? std::string() : trf("makes %s", formTitle(b, s.result).c_str()), static_cast<int>(i));
            }
        } else {
            for (int i = 0; i < battleStageCount(); i++) add(k, ContentOrigin::Original, "", std::to_string(i), battleStageName(i), "", i);
        }
    }
    G.builtFor = &b;
    G.builtEntries = b.content.entries.size();
    G.builtGeneration = b.content.generation;
    G.builtSfx = sfxmGeneration();
    G.builtEmod = emodGeneration();
    G.built = true;
}

void ensure(const StageBrowser &b) {
    if (!G.built || G.builtFor != &b || G.builtEntries != b.content.entries.size() || G.builtGeneration != b.content.generation || G.builtSfx != sfxmGeneration() || G.builtEmod != emodGeneration()) rebuild(b);
}

bool isSelected(const Item &it) { return G.selected && G.selKind == it.kind && G.selSource == it.source && G.selKey == it.key; }

// ---- what a click shows in the Inspector ----

void inspectEffect(const Item &it) {
    const int id = it.id;
    const bool mod = !it.source.empty();
    const std::string source = it.source, name = it.key, detail = it.detail;
    inspectorSetSelection(it.title, [id, mod, source, name, detail]() {
        if (mod) {
            ImGui::TextColored(themeTextMuted(), "%s", detail.c_str());
            ImGui::TextColored(themeTextMuted(), "%s", trf("The game runs it as effect %d.", id).c_str());
            ImGui::TextColored(themeTextMuted(), "%s", trf("Mod: %s", source.c_str()).c_str());
            return;
        }
        const int ticks = effectTicksOf(id);
        if (ticks >= 0) ImGui::TextColored(themeTextMuted(), "%s", trf("%d ticks (%.1f s)", ticks, ticks / 60.0).c_str());
        ImGui::TextColored(themeTextMuted(), "%s", tr("An original sprite effect of the game. Double-click it to play it."));
    });
}

void inspectEffectModel(const Item &it) {
    const int id = it.id;
    const bool mod = !it.source.empty();
    inspectorSetSelection(it.title, [id, mod]() {
        const int ticks = effectModelTicksOf(id);
        if (ticks >= kEffectModelForever) ImGui::TextColored(themeTextMuted(), "%s", tr("Its motion loops: it stays until the script ends."));
        else if (ticks >= 0) ImGui::TextColored(themeTextMuted(), "%s", trf("Its motion lasts %d ticks (%.1f s)", ticks, ticks / 60.0).c_str());
        ImGui::TextColored(themeTextMuted(), "%s", mod ? tr("An effect model of a mod. Double-click it to open it.") : tr("An original effect model of the game. Double-click it to open it."));
    });
}

void inspectDna(const StageBrowser &b, const Item &it) {
    std::string a, c, tech, result;
    if (it.source.empty() && it.id >= 0 && static_cast<size_t>(it.id) < G.scenes.size()) {
        const DnaScene &s = G.scenes[static_cast<size_t>(it.id)];
        a = formTitle(b, s.a);
        c = formTitle(b, s.b);
        tech = "dw3:tech/" + std::to_string(s.tech);
        result = s.result.empty() ? std::string() : formTitle(b, s.result);
    } else {
        DnaDoc d;
        std::string why;
        if (d.open(it.source, why))
            for (const DnaDoc::Rec &r : d.records())
                if (r.key == it.key) {
                    a = formTitle(b, r.a);
                    c = formTitle(b, r.b);
                    tech = r.tech;
                    result = r.digimon.empty() ? std::string() : formTitle(b, r.digimon);
                }
    }
    inspectorSetSelection(it.title, [a, c, tech, result]() {
        ImGui::TextColored(themeTextMuted(), "%s", trf("Forms: %s and %s", a.c_str(), c.c_str()).c_str());
        ImGui::TextColored(themeTextMuted(), "%s", trf("Technique: %s", tech.c_str()).c_str());
        if (!result.empty()) ImGui::TextColored(themeTextMuted(), "%s", trf("Comes out: %s", result.c_str()).c_str());
        ImGui::TextColored(themeTextMuted(), "%s", tr("Double-click it to play the animation."));
    });
}

void select(StageBrowser &b, const Item &it) {
    G.selected = true;
    G.selKind = it.kind;
    G.selSource = it.source;
    G.selKey = it.key;
    if (it.kind == BattleKind::Digimon || it.kind == BattleKind::Technique) { // the Inspector's own summary of a content entry
        b.sel.active = true;
        b.sel.type = it.kind == BattleKind::Digimon ? ContentType::Model : ContentType::Tech;
        b.sel.source = it.source;
        b.sel.key = it.key;
        return;
    }
    b.sel.active = false;
    switch (it.kind) {
    case BattleKind::SpriteEffect: inspectEffect(it); break;
    case BattleKind::EffectModel: inspectEffectModel(it); break;
    case BattleKind::DnaAnimation: inspectDna(b, it); break;
    case BattleKind::Stage: inspectBattleStage(it.id); break;
    default: break;
    }
}

// ---- what a double-click opens ----

int firstOriginalFighter(const StageBrowser &b) {
    for (const ContentEntry &e : b.content.entries)
        if (e.type == ContentType::Model && e.source.empty()) return std::atoi(e.key.c_str() + e.key.rfind('/') + 1);
    return 1;
}

void remember(const Item &it) {
    G.recent.erase(std::remove_if(G.recent.begin(), G.recent.end(), [&](const Item &r) { return r.kind == it.kind && r.source == it.source && r.key == it.key; }), G.recent.end());
    G.recent.insert(G.recent.begin(), it);
    if (G.recent.size() > 8) G.recent.resize(8);
}

void open(StageBrowser &b, const Item &it) {
    select(b, it);
    switch (it.kind) {
    case BattleKind::Digimon:
        if (it.source.empty()) modelEditorViewOriginal(std::atoi(it.key.c_str() + it.key.rfind('/') + 1));
        else modelEditorOpen(it.source, it.key.rfind(kModelRefPrefix, 0) == 0 ? it.key.substr(std::strlen(kModelRefPrefix)) : it.key);
        break;
    case BattleKind::Technique: // the technique document (tech_doc.h)
        recordEditorRequest(it.source, ContentType::Tech, it.key);
        break;
    case BattleKind::SpriteEffect: {
        std::string why;
        if (it.source.empty()) effectsViewerOpen(it.id);
        else if (!effectsViewerOpenMod(it.source, it.key, why)) b.notice = why;
        break;
    }
    case BattleKind::EffectModel: effectsViewerOpenModel(it.source.empty() ? "dw3:" + std::to_string(it.id) : it.source + ":" + it.key); break;
    case BattleKind::DnaAnimation:
        if (it.source.empty() && it.id >= 0 && static_cast<size_t>(it.id) < G.scenes.size()) {
            const DnaScene &s = G.scenes[static_cast<size_t>(it.id)];
            dnaPlayerOpen(s.a, s.b, "dw3:tech/" + std::to_string(s.tech));
        } else {
            DnaDoc d;
            std::string why;
            if (d.open(it.source, why))
                for (const DnaDoc::Rec &r : d.records())
                    if (r.key == it.key) dnaPlayerOpen(r.a, r.b, r.tech);
        }
        break;
    case BattleKind::Stage: modelEditorShowStage(it.id, firstOriginalFighter(b)); break;
    }
    remember(it);
}

// What a row stands for in the shared verb set (content_actions.h).
RowTarget targetOf(const StageBrowser &b, const Item &it) {
    const ContentEntry *e = nullptr;
    switch (it.kind) {
    case BattleKind::Digimon: e = contentAt(b.content, ContentType::Model, it.source, it.key); break;
    case BattleKind::Technique: e = contentAt(b.content, ContentType::Tech, it.source, it.key); break;
    case BattleKind::DnaAnimation:
        if (!it.source.empty()) e = contentAt(b.content, ContentType::Partner, it.source, it.source + ":" + it.key);
        break;
    default: break;
    }
    if (e != nullptr) return rowTargetOf(*e);
    switch (it.kind) {
    case BattleKind::SpriteEffect: return rowTargetOfEffect(RowKind::SpriteEffect, it.source, it.key, it.title, it.origin, it.id);
    case BattleKind::EffectModel: return rowTargetOfEffect(RowKind::EffectModel, it.source, it.key, it.title, it.origin, it.id);
    case BattleKind::Stage: return rowTargetOfEffect(RowKind::BattleStage, it.source, it.key, it.title, it.origin, it.id);
    default: return rowTargetOfEffect(RowKind::GameDna, it.source, it.key, it.title, it.origin, it.id);
    }
}

std::string tip(const Item &it) { return it.key + "\n" + originWord(it.origin) + (it.source.empty() ? "" : ", " + it.source) + (it.detail.empty() ? "" : "\n" + it.detail); }

} // namespace

BattleCounts battleBrowserCounts(const StageBrowser &b) {
    ensure(b);
    BattleCounts c;
    for (const Item &it : G.items) {
        switch (it.kind) {
        case BattleKind::Digimon: c.digimon++; break;
        case BattleKind::Technique: c.techniques++; break;
        case BattleKind::SpriteEffect: c.spriteEffects++; break;
        case BattleKind::EffectModel: c.effectModels++; break;
        case BattleKind::DnaAnimation: c.dnaAnimations++; break;
        case BattleKind::Stage: c.stages++; break;
        }
    }
    return c;
}

bool battleBrowserOpen(StageBrowser &b, BattleKind kind, const std::string &source, const std::string &key) {
    ensure(b);
    for (const Item &it : G.items)
        if (it.kind == kind && it.source == source && it.key == key) {
            open(b, it);
            return true;
        }
    return false;
}

void drawBattleBrowser(StageBrowser &b) {
    G.browser = &b;
    if (!workspaceShows(PANEL_BATTLE) || !panelOpen(PANEL_BATTLE)) return;
    ImGui::Begin(trId(kBattleBrowserWindow), &panelOpen(PANEL_BATTLE));
    ensure(b);
    drawNewMenuButton(b, Workspace::Battle);
    ImGui::SameLine();
    drawContentFilterBar(G.search, sizeof G.search, G.filter, tr("Search Battle content..."));
    ImGui::Dummy(ImVec2(0, themeSpace(1)));
    // the words of the search, lower case
    std::vector<std::string> words;
    for (const char *p = G.search; *p != '\0';) {
        while (*p == ' ') p++;
        const char *e = p;
        while (*e != '\0' && *e != ' ') e++;
        if (e > p) words.push_back(lower(std::string(p, static_cast<size_t>(e - p))));
        p = e;
    }
    const bool searching = !words.empty();
    const float pitch = ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y;
    StageBrowser *keep = &b;
    for (BattleKind k : kOrder) {
        std::vector<const Item *> shown;
        size_t all = 0;
        for (const Item &it : G.items) {
            if (it.kind != k) continue;
            all++;
            if (!contentOriginPasses(it.origin, G.filter)) continue;
            bool ok = true;
            for (const std::string &w : words) ok = ok && it.search.find(w) != std::string::npos;
            if (ok) shown.push_back(&it);
        }
        if (shown.empty() && (searching || G.filter != ContentFilter::All || all == 0)) continue;
        std::stable_sort(shown.begin(), shown.end(), [](const Item *x, const Item *y) { return (x->origin == ContentOrigin::Original) < (y->origin == ContentOrigin::Original); }); // the mods' own first
        ImGui::PushID(static_cast<int>(k));
        ImGui::SetNextItemOpen(searching, searching ? ImGuiCond_Always : ImGuiCond_Appearing); // every kind starts closed so all six are in view; a search opens the ones that match
        const std::string head = std::string(kindName(k)) + "  (" + std::to_string(shown.size()) + (shown.size() != all ? "/" + std::to_string(all) : std::string()) + ")###kind";
        if (uiHeaderRow(head.c_str())) {
            ImGuiListClipper clip;
            clip.Begin(static_cast<int>(shown.size()), pitch);
            const Item *pendingOpen = nullptr, *pendingSelect = nullptr, *pendingVerb = nullptr;
            int verb = -1;
            while (clip.Step())
                for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                    const Item &it = *shown[static_cast<size_t>(i)];
                    RowSpec row;
                    row.id = it.key + "\n" + it.source;
                    row.title = it.title;
                    row.tooltip = tip(it);
                    row.icon = kindIcon(k);
                    row.iconColour = originColour(it.origin);
                    row.selected = isSelected(it);
                    const RowResult r = drawBrowserRow(row, b, targetOf(b, it));
                    if (r.event == RowEvent::Open) pendingOpen = &it;
                    else if (r.event == RowEvent::Select) pendingSelect = &it;
                    if (r.verb >= 0) {
                        pendingVerb = &it;
                        verb = r.verb;
                    }
                }
            if (pendingOpen != nullptr) open(*keep, *pendingOpen);
            else if (pendingSelect != nullptr) select(*keep, *pendingSelect);
            if (pendingVerb != nullptr) rowRun(*keep, targetOf(*keep, *pendingVerb), static_cast<RowVerb>(verb));
        }
        ImGui::PopID();
    }
    if (!b.notice.empty()) ImGui::TextWrapped("%s", b.notice.c_str());
    ImGui::End();
}

void battleDrawStartList(float wrap) {
    ImGui::Dummy(ImVec2(0, themeSpace(3)));
    const float left = std::max(0.0f, (ImGui::GetWindowWidth() - wrap) * 0.5f);
    ImGui::SetCursorPosX(left);
    ImGui::TextColored(themeTextMuted(), "%s", G.recent.empty() ? tr("Nothing opened yet in this session.") : tr("Recently opened"));
    const std::vector<Item> recent = G.recent; // opening one reorders the list
    for (const Item &it : recent) {
        ImGui::SetCursorPosX(left);
        ImGui::PushID((it.key + "\n" + it.source + std::to_string(static_cast<int>(it.kind))).c_str());
        if (ImGui::Selectable((std::string(kindIcon(it.kind)) + "  " + it.title + "###recent").c_str(), false, 0, ImVec2(wrap, 0)) && G.browser != nullptr) open(*G.browser, it);
        if (ImGui::IsItemHovered()) uiTooltipText((std::string(kindName(it.kind)) + "\n" + tip(it)).c_str());
        ImGui::PopID();
    }
}
