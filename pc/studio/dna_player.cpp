// The DNA animation player; see dna_player.h.
#include "dna_player.h"

#include <cstdio>
#include <cstdlib>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "model_techs.h"
#include "panels.h"
#include "records_model.h"
#include "tech_player.h"
#include "tech_script.h"
#include "theme.h"
#include "ui_widgets.h"
#include "workspaces.h"

extern "C" {
#include "../shim/model_view.h"
}

const char *const kDnaPlayerWindow = TR_NOOP("DNA animation");

namespace {

struct State {
    bool want = false;
    std::string a, b, tech, title, why;
    TechPlayer player;
    TechCaster caster;
    bool haveCaster = false;
    int ticks = -1;
    int focus = 0;
};
State S;

bool originalId(const std::string &ref, int &id) {
    if (ref.rfind("dw3:digimon/", 0) != 0) return false;
    id = std::atoi(ref.c_str() + 12);
    return true;
}

void release() {
    S.player.stop();
    if (S.haveCaster && S.caster.hasView) modelViewFree(&S.caster.view);
    S.caster = TechCaster();
    S.haveCaster = false;
}

// Builds the row, the caster and the script of the request, and starts the player.
void start(const StageBrowser &b) {
    release();
    S.ticks = -1;
    S.why.clear();
    int fighterA = -1, fighterB = -1;
    const bool origA = originalId(S.a, fighterA), origB = originalId(S.b, fighterB);
    TechRow row;
    bool partner = true;
    std::string modA, keyA;
    if (origA) {
        row = techRowOriginal(fighterA, S.tech, b.content, true);
        if (!techPlayOriginalCaster(fighterA, S.caster, S.why)) S.caster = TechCaster();
        else S.haveCaster = true;
    } else {
        const size_t c = S.a.find(':');
        if (c == std::string::npos) {
            S.why = tr("This pair has no form to play.");
            return;
        }
        modA = S.a.substr(0, c);
        keyA = S.a.substr(c + 1);
        if (!techRowFor(modA, keyA, S.tech, b.content, row, partner, S.why)) return;
        if (!techPlayModCaster(modA, keyA, partner, S.caster, S.why)) S.caster = TechCaster();
        else S.haveCaster = true;
    }
    row.script = 12; // the pair animation, whatever the record of the technique says
    TechScript script;
    if (!techScriptDecode(row, !partner, S.haveCaster && S.caster.hasView ? &S.caster.view : nullptr, script)) {
        S.why = script.why.empty() ? std::string(tr("This pair's animation could not be read.")) : script.why;
        return;
    }
    TechPlayHost h;
    h.caster = S.haveCaster ? S.caster.scene : nullptr;
    h.casterTex = S.haveCaster ? S.caster.tex : 0;
    if (S.haveCaster) h.hold = S.caster.hold;
    h.row = row;
    h.script = script;
    h.partner = partner;
    h.cameraFighter = origA ? fighterA : modelCameraFighter(recordModDir(modA), keyA);
    if (!origA) {
        h.modDir = recordModDir(modA);
        h.key = keyA;
    }
    if (origB) {
        h.targetFighter = fighterB;
    } else if (const size_t c = S.b.find(':'); c != std::string::npos) {
        h.targetMod = S.b.substr(0, c);
        h.targetKey = S.b.substr(c + 1);
    }
    h.title = S.title;
    if (!S.player.start(h, S.why)) return;
    S.ticks = script.total;
    std::printf("studio: dna player: %s with %s, %d ticks\n", S.title.c_str(), S.tech.c_str(), S.ticks);
}

} // namespace

void dnaPlayerOpen(const std::string &a, const std::string &b, const std::string &tech) {
    S.a = a;
    S.b = b;
    S.tech = tech;
    S.title = a + " + " + b;
    S.want = true;
    S.focus = 30;
    panelOpen(PANEL_DNA) = true;
    workspaceOpenBattleDocument();
}

bool dnaPlayerPlaying(int *ticks, std::string *why) {
    if (ticks != nullptr) *ticks = S.ticks;
    if (why != nullptr) *why = S.why;
    return S.player.active();
}

void drawDnaPlayer(const StageBrowser &b) {
    if (!workspaceShows(PANEL_DNA)) return; // another workspace shows: the animation stays open, undrawn
    if (!panelOpen(PANEL_DNA)) {
        if (S.player.active() || S.haveCaster) release();
        return;
    }
    if (S.want) {
        S.want = false;
        start(b);
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 44, em * 30), ImGuiCond_FirstUseEver);
    if (S.focus > 0) {
        ImGui::SetWindowFocus(winId(kDnaPlayerWindow));
        S.focus--;
    }
    if (!ImGui::Begin(trId(kDnaPlayerWindow), &panelOpen(PANEL_DNA))) {
        ImGui::End();
        return;
    }
    if (S.title.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Open a DNA pair's \"Play in the Studio\" to see its animation here."));
    } else {
        ImGui::TextColored(themeTextMuted(), "%s", trf("%s with the technique %s", S.title.c_str(), S.tech.c_str()).c_str());
        if (!S.why.empty()) ImGui::TextColored(themeError(), "%s", S.why.c_str());
        if (S.player.active()) S.player.draw(ImGui::GetContentRegionAvail());
    }
    ImGui::End();
}
