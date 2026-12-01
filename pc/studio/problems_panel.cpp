// The Problems panel; see problems_panel.h.
#include "problems_panel.h"

#include "imgui.h"
#include "icons.h"
#include "theme.h"
#include "panels.h"
#include "i18n.h"

#include <cstring>
#include <string>

extern "C" {
#include "../shim/mods.h"
}

const char *const kProblemsWindow = TR_NOOP("Problems");

namespace {

bool startsWith(const std::string &s, const char *p) { return s.rfind(p, 0) == 0; }

// The text between `from` and `to` in s ("" when absent).
std::string between(const std::string &s, const char *from, const char *to) {
    const size_t a = s.find(from);
    if (a == std::string::npos) return "";
    const size_t b = to == nullptr ? std::string::npos : s.find(to, a + std::strlen(from));
    if (b == std::string::npos) return s.substr(a + std::strlen(from));
    return s.substr(a + std::strlen(from), b - a - std::strlen(from));
}

} // namespace

std::string modReportText(const ModsReport &r) {
    const std::string why = r.reason;
    if (why.empty()) return "";
    if (r.status == MODS_REP_DISABLED && r.byUser) return tr("The mod is turned off.");
    if (startsWith(why, "requires ")) {
        if (why.find(", not installed or not active") != std::string::npos) return trf("Needs %s, which is not installed or not active.", between(why, "requires ", ", not").c_str());
        if (why.find(", which is disabled") != std::string::npos) return trf("Needs %s, which is turned off.", between(why, "requires ", ", which").c_str());
        if (why.find(", found ") != std::string::npos) return trf("Needs %s, but version %s is installed.", between(why, "requires ", ", found").c_str(), between(why, ", found ", nullptr).c_str());
    }
    if (startsWith(why, "needs port ")) return trf("Needs game version %s; this one is %s.", between(why, "needs port ", ", this is").c_str(), between(why, ", this is ", nullptr).c_str());
    if (why == "in a dependency cycle") return tr("It needs a mod that needs it back; none of them can load.");
    if (startsWith(why, "not in the [mods] order")) return tr("The mod is not in the load order yet. Turn it on to add it.");
    if (startsWith(why, "listed in the [mods] order but not installed")) return tr("The load order names this mod but it is not installed.");
    if (why == "no readable mod.json") return tr("The mod has no readable description file (mod.json).");
    if (why == "more than the most mods one run holds") return tr("There are more mods than one run can load.");
    if (startsWith(why, "mod.json")) return trf("The mod's description file is not valid: %s", why.c_str());
    return why;
}

namespace {

void selectAndCentre(StageView &v, ItemRef r) {
    v.selected = r;
    if (itemCentre(v, r, &v.centreX, &v.centreY)) v.centrePending = true;
}

void drawStageProblems(StageView &v) {
    ImGui::SeparatorText(tr("Stage"));
    if (v.problems.n == 0) {
        themeLabel(themeOk(), ICON_CHECK, trf("%s:%s has no problems.", v.mod.c_str(), v.name.c_str()).c_str());
        return;
    }
    for (int i = 0; i < v.problems.n; i++) {
        const CoreProblem &p = v.problems.v[i];
        ItemRef r = itemFromPath(p.path);
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Text, p.warning ? themeWarn() : themeError());
        ImGui::TextUnformatted(p.warning ? ICON_TRIANGLE_ALERT : ICON_CIRCLE_ALERT);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.warning ? tr("warning") : tr("error"));
        ImGui::PopStyleColor();
        ImGui::SameLine();
        // A row that names an item can be clicked; the others are only text.
        // An item is named for what it is ("Leomon (actor-3)"); the path is in the tooltip.
        const std::string label = r.kind == ItemKind::None ? std::string(p.path) : itemTitle(v, r) + "##path";
        if (ImGui::Selectable(label.c_str(), false, r.kind == ItemKind::None ? ImGuiSelectableFlags_Disabled : ImGuiSelectableFlags_None))
            selectAndCentre(v, r);
        if (r.kind != ItemKind::None && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.path);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", p.message);
        ImGui::PopID();
    }
}

} // namespace

void drawProblems(StageView *view, const char *loadError) {
    if (!panelOpen(PANEL_PROBLEMS)) return;
    ImGui::Begin(trId(kProblemsWindow));
    int shown = 0;
    if (loadError != nullptr && loadError[0] != '\0') {
        ImGui::TextColored(themeError(), tr("Could not open the stage: %s"), loadError);
        shown++;
    }
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->reason[0] == '\0') continue;
        ImGui::Bullet();
        ImGui::TextWrapped("%s: %s", r->name, modReportText(*r).c_str());
        shown++;
    }
    if (view != nullptr) {
        drawStageProblems(*view);
        shown++;
    }
    if (shown == 0) themeLabel(themeOk(), ICON_CHECK, tr("No problems."));
    ImGui::End();
}
