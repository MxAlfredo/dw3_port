// The Problems panel; see problems_panel.h.
#include "problems_panel.h"

#include "imgui.h"
#include "icons.h"
#include "theme.h"
#include "panels.h"
#include "i18n.h"

extern "C" {
#include "../shim/mods.h"
}

const char *const kProblemsWindow = TR_NOOP("Problems");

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
        ImGui::BulletText("%s: %s", r->name, r->reason);
        shown++;
    }
    if (view != nullptr) {
        drawStageProblems(*view);
        shown++;
    }
    if (shown == 0) themeLabel(themeOk(), ICON_CHECK, tr("No problems."));
    ImGui::End();
}
