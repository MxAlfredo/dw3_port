// The Effects panel; see effects_ui.h.
#include "effects_ui.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

#include "card_face.h"
#include "effect_edit_ui.h"
#include "i18n.h"
#include "imgui.h"
#include "inspector.h"
#include "panels.h"
#include "records_model.h"
#include "stage_browser.h"
#include "theme.h"
#include "ui_widgets.h"
#include "workspaces.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/digimon_ext.h"
#include "../shim/sprite_fx.h"
#include "../shim/sprite_fx_mod.h"
}

const char *const kEffectsWindow = TR_NOOP("Effects");

namespace {

constexpr int kCanvasW = 320, kCanvasH = 240; // the game's screen, centred on (0, 0)

unsigned char *readDisc(void *, int file, size_t *len) { return digimonExtDiscFile(file, len); }

const SfxIo kIo = {readDisc, nullptr};


// The game's files come through the loader's disc reader, which the Studio sets up when it first asks the loader for something (records_model.h hasDisc).
bool discReady() {
    static int ready = -1;
    if (ready < 0) {
        RecordDoc probe;
        ready = probe.hasDisc() ? 1 : 0;
    }
    return ready == 1;
}

// The game's tables with the mods' effects added, and the I/O that serves them (W37f): rebuilt for each ask, since a save changes them.
const SfxTables *tables() { return discReady() ? sfxmTables(sfxGameTables()) : nullptr; }
const SfxIo *io() { return sfxmIo(&kIo); }

struct State {
    int id = -1;        // the effect the panel shows, -1 none
    SfxFx *fx = nullptr;
    std::string why;    // when it could not be opened
    double acc = 0;
    bool playing = true;
    int want = -1;      // a request waiting for the next frame
    int wantTick = -2;  // -2: none, -1: halfway
    int focus = 0;
    unsigned tex = 0;
    int lastTick = -2;
    std::vector<int> ids;
    std::vector<uint8_t> rgba = std::vector<uint8_t>(static_cast<size_t>(kCanvasW) * kCanvasH * 4);
    std::map<int, int> ticks; // effectTicksOf's cache
};
State S;

void closeEffect() {
    sfxClose(S.fx);
    S.fx = nullptr;
    S.lastTick = -2;
    S.why.clear();
}

void openEffect(int id) {
    closeEffect();
    S.id = id;
    S.acc = 0;
    char why[240] = "";
    const SfxTables *t = tables();
    if (t == nullptr || sfxOpen(t, io(), id, &S.fx, why, sizeof why) != 0) {
        S.fx = nullptr;
        S.why = why[0] != '\0' ? why : tr("The effects of the game could not be read.");
    }
}

void listIds() {
    if (!S.ids.empty() || !discReady()) return;
    const SfxTables *t = sfxGameTables();
    if (t == nullptr) return;
    S.ids.resize(512);
    const int n = sfxEffectIds(t, S.ids.data(), static_cast<int>(S.ids.size()));
    S.ids.resize(static_cast<size_t>(n < 512 ? n : 512));
}

std::string approxText(int a) {
    std::string out;
    auto add = [&](int bit, const char *text) {
        if (a & bit) out += (out.empty() ? "" : "\n") + std::string(text);
    };
    add(SFX_APPROX_ORDER, tr("Overlapping parts are drawn in the order the game's ordering table should give them."));
    add(SFX_APPROX_BLEND, tr("A semi-transparent frame is shown with an alpha: the game blends it with the battle behind it."));
    add(SFX_APPROX_ROT, tr("A rotated frame: the rotation is computed to within a rounding of the game's table."));
    add(SFX_APPROX_MODE1, tr("A part with an 8-bit texture is not drawn."));
    add(SFX_APPROX_BOUNDS, tr("Something reads past the end of its data in the disc's file: zeros are used."));
    return out;
}

// The Inspector's body for the selected effect: what the effect is and how it plays (the centre tab keeps the picture and the list).
void drawEffectInspector() {
    if (S.id < 0) return;
    ImGui::TextUnformatted(effectName(S.id).c_str());
    if (S.fx == nullptr) {
        ImGui::TextColored(themeWarn(), "%s", S.why.c_str());
        return;
    }
    const int ticks = sfxTicks(S.fx);
    ImGui::TextColored(themeTextMuted(), "%s", trf("%d ticks (%.1f s), %d animations", ticks, ticks / 60.0, sfxAnimCount(S.fx)).c_str());
    ImGui::TextColored(themeTextMuted(), "%s", trf("%d frames in its sheet", sfxSheetFrames(S.fx)).c_str());
    for (int a = 0; a < sfxAnimCount(S.fx); a++) ImGui::BulletText("%s", trf("animation %d: %d ticks", a + 1, sfxAnimTicks(S.fx, a)).c_str());
    const std::string approx = approxText(sfxApprox(S.fx));
    if (!approx.empty()) {
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
        ImGui::TextWrapped("%s", approx.c_str());
        ImGui::PopStyleColor();
    }
}

void selectEffect(int id) {
    openEffect(id);
    inspectorSetSelection(trf("Effect %d", id), drawEffectInspector, []() { return S.id >= 0; });
}

} // namespace

std::string effectName(int id) {
    if (id == 0) return trf("Effect %d", 0); // recordScriptValueName calls a scriptEffect of 0 "None": here it is the effect the game numbers 0
    return recordScriptValueName("scriptEffect", id);
}

int effectTicksOf(int id) {
    static unsigned generation = 0;
    if (generation != sfxmGeneration()) { // a mod's effects were read again: their lengths may have changed
        S.ticks.clear();
        generation = sfxmGeneration();
    }
    const auto it = S.ticks.find(id);
    if (it != S.ticks.end()) return it->second;
    int ticks = -1;
    SfxFx *fx = nullptr;
    char why[160];
    const SfxTables *t = tables();
    if (t != nullptr && sfxOpen(t, io(), id, &fx, why, sizeof why) == 0) {
        ticks = sfxTicks(fx);
        sfxClose(fx);
    }
    S.ticks[id] = ticks;
    return ticks;
}

void effectsViewerOpen(int id) {
    S.want = id;
    S.wantTick = -2;
    S.focus = 30;
    panelOpen(PANEL_EFFECTS) = true;
    workspaceOpenBattleDocument();
}

bool effectsViewerOpenMod(const std::string &mod, const std::string &name, std::string &why) {
    S.want = -1;
    S.focus = 30;
    panelOpen(PANEL_EFFECTS) = true;
    workspaceOpenBattleDocument();
    return effectEditorOpen(mod, name, why);
}

void effectsViewerOpenModel(const std::string &sel) {
    S.want = -1;
    S.focus = 30;
    panelOpen(PANEL_EFFECTS) = true;
    workspaceOpenBattleDocument();
    effectEditorShowModel(sel);
}

void effectsViewerAskNew(bool model) {
    S.want = -1;
    S.focus = 30;
    panelOpen(PANEL_EFFECTS) = true;
    workspaceOpenBattleDocument();
    effectEditorAskNew(model);
}

const std::vector<int> &effectsGameIds() {
    listIds();
    return S.ids;
}

void effectsViewerShow(int id, int tick) {
    effectsViewerOpen(id);
    S.wantTick = tick;
    S.playing = false;
}

void drawEffectsViewer(const StageBrowser &) {
    if (!workspaceShows(PANEL_EFFECTS)) return; // another workspace shows: the viewer stays open, undrawn
    if (!panelOpen(PANEL_EFFECTS)) {
        effectEditorFree();
        if (S.fx != nullptr || S.tex != 0) {
            closeEffect();
            cardFaceFreeTexture(S.tex);
            S.tex = 0;
            S.id = -1;
        }
        return;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 42, em * 28), ImGuiCond_FirstUseEver);
    if (S.focus > 0) {
        ImGui::SetWindowFocus(winId(kEffectsWindow));
        S.focus--;
    }
    if (!ImGui::Begin(trId(kEffectsWindow), &panelOpen(PANEL_EFFECTS))) {
        ImGui::End();
        return;
    }
    listIds();
    if (S.want >= 0) {
        effectEditorLeave(); // a game effect asked for: the mod effect or model the tab was on lets go
        selectEffect(S.want);
        if (S.wantTick != -2 && S.fx != nullptr) S.acc = S.wantTick >= 0 ? S.wantTick : sfxTicks(S.fx) / 2;
        S.want = -1;
        S.wantTick = -2;
    }
    if (S.ids.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("The game's effects need your disc: start the Studio with it (boot \"<your disc>.bin\" --studio)."));
        ImGui::End();
        return;
    }
    if (ImGui::BeginChild("##efflist", ImVec2(em * 15, 0), ImGuiChildFlags_Borders)) {
        effectEditorList();
        ImGui::Separator();
        ImGui::TextColored(themeTextMuted(), "%s", tr("The game's effects"));
        for (int id : S.ids) {
            if (ImGui::Selectable((effectName(id) + "###eff" + std::to_string(id)).c_str(), S.id == id && !effectEditorActive())) {
                effectEditorLeave();
                selectEffect(id);
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (effectEditorActive()) {
        effectEditorMain();
    } else if (S.id < 0) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Pick an effect on the left to see it play."));
    } else if (S.fx == nullptr) {
        ImGui::TextColored(themeWarn(), "%s", S.why.c_str());
    } else {
        const int ticks = sfxTicks(S.fx);
        if (S.playing) S.acc += static_cast<double>(ImGui::GetIO().DeltaTime) * 60.0;
        if (ticks > 0 && S.acc >= ticks + 20) S.acc = 0; // a short rest, then again
        int tick = static_cast<int>(S.acc);
        if (tick >= ticks) tick = ticks - 1;
        if (tick < 0) tick = 0;
        if (tick != S.lastTick) {
            sfxRender(S.fx, tick, kCanvasW, kCanvasH, kCanvasW / 2, kCanvasH / 2, S.rgba.data());
            S.tex = cardFaceTexture(S.tex, S.rgba.data(), kCanvasW, kCanvasH);
            S.lastTick = tick;
        }
        ImGui::TextUnformatted(effectName(S.id).c_str());
        ImGui::TextColored(themeTextMuted(), "%s", trf("%d ticks (%.1f s), tick %d", ticks, ticks / 60.0, tick).c_str());
        const ImVec2 room = ImGui::GetContentRegionAvail(); // the picture takes the room the tab has (the document is the big view), at least as big as before
        const float scale = std::clamp(std::min(room.x / kCanvasW, (room.y - ImGui::GetFrameHeightWithSpacing() * 2) / kCanvasH), 1.5f, 6.0f);
        const ImVec2 size(kCanvasW * scale, kCanvasH * scale), p0 = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(32, 36, 48, 255)); // the game's screen is dark in battle
        if (S.tex != 0) dl->AddImage(static_cast<ImTextureID>(S.tex), p0, ImVec2(p0.x + size.x, p0.y + size.y));
        ImGui::Dummy(size);
        if (ImGui::Button((S.playing ? tr("Pause") : tr("Play")))) S.playing = !S.playing;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em * 18);
        int t = tick;
        if (ImGui::SliderInt("##scrub", &t, 0, ticks > 0 ? ticks - 1 : 0)) {
            S.acc = t;
            S.playing = false;
        }
    }
    ImGui::EndGroup();
    ImGui::End();
}
