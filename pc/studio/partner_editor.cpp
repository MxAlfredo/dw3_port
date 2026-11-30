// The partner and team form's window and the wizards; see partner_editor.h.
#include "partner_editor.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
extern "C" {
#include "../shim/mods.h"
}
#include "mechanics.h"
#include "partner_model.h"
#include "pickers.h"
#include "record_editor.h"
#include "stage_browser.h"
#include "theme.h"
#include "ui_widgets.h"

namespace fs = std::filesystem;

namespace {

struct CellBuf {
    std::string text, err;
    bool active = false;
};

struct State {
    PartnerDoc doc;
    bool want = false, open = false, confirmClose = false, wantTeam = false;
    std::string wantSource, wantKey, error, message;
    bool messageOk = true;
    std::map<std::string, CellBuf> cells;
    // the wizards
    bool wizWant = false, wizOpen = false, wizMade = false, wizKeyEdited = false, wizTeam = true, wizQuest = true, wizModel = true;
    int wizKind = 0, wizForms = 3, wizEnemyBase = 0;
    std::string wizMod, wizBase, wizErr, wizPartner, wizTeamKey, wizEnemyKey;
    char wizName[64] = "";
    char wizKey[64] = "";
    char wizSearch[96] = "";
    std::vector<PackStep> steps;
    PartnerChange change;
    bool changeReady = false;
    bool wizShow = false; // partnerWizardShow: open on what exists
};

State S;

// ---- small widgets ----

// A button with the name of the current choice that opens a searchable list of named choices; true in the frame one was picked (its reference in `picked`).
bool choiceButton(const char *id, const std::string &shown, float width, const std::function<std::vector<PartnerChoice>(const std::string &)> &list, std::string &picked, bool allowNone = false) {
    ImGui::PushID(id);
    bool done = false;
    if (ImGui::Button((shown + "  " ICON_CHEVRON_DOWN "###pick").c_str(), ImVec2(width, 0))) ImGui::OpenPopup("##choicepop");
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX)); // the list inside fills the popup's width: without a minimum the first frame opens it narrow
    if (ImGui::BeginPopup("##choicepop")) {
        static char search[96] = "";
        ImGui::PushItemWidth(ImGui::GetFontSize() * 26);
        if (allowNone && ImGui::Selectable((std::string(tr("none")) + "##none").c_str())) {
            picked.clear();
            done = true;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##search", (std::string(ICON_SEARCH "  ") + tr("Search by name")).c_str(), search, sizeof search);
        ImGui::BeginChild("##list", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 12), ImGuiChildFlags_Borders);
        for (const PartnerChoice &c : list(search))
            if (ImGui::Selectable((c.title + (c.detail.empty() ? "" : "  (" + c.detail + ")") + "##" + c.ref).c_str())) {
                picked = c.ref;
                done = true;
            }
        ImGui::EndChild();
        ImGui::PopItemWidth();
        if (done) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return done;
}

// A whole number the user types; true when Enter or the end of the edit gave `out`. The caller checks it and reports through cellError.
bool numberCell(const std::string &id, const std::string &current, float width, std::string &out) {
    CellBuf &cb = S.cells[id];
    if (!cb.active && cb.err.empty()) cb.text = current;
    char buf[16];
    std::snprintf(buf, sizeof buf, "%s", cb.text.c_str());
    ImGui::SetNextItemWidth(width);
    ImGui::InputText(("##" + id).c_str(), buf, sizeof buf, ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const bool entered = ImGui::IsItemDeactivatedAfterEdit();
    cb.active = ImGui::IsItemActive();
    if (cb.text != buf) cb.text = buf;
    if (entered) out = cb.text;
    return entered;
}

void cellResult(const std::string &id, bool ok, const std::string &why) {
    CellBuf &cb = S.cells[id];
    cb.err = ok ? "" : why;
    if (ok) cb.text.clear();
}

void cellError(const std::string &id) {
    const auto it = S.cells.find(id);
    if (it != S.cells.end() && !it->second.err.empty()) ImGui::TextColored(themeError(), "%s", it->second.err.c_str());
}

std::string itemWord(const ContentIndex &ix, const std::string &ref) { return recordRefTitle(ix, false, ref); }

std::string statShown(const std::string &stat) { return partnerStatWord(stat); }

// ---- the evolution tree ----

void drawTree(const PartnerDoc &d) {
    const std::vector<PartnerDoc::TreeNode> nodes = d.treeNodes();
    if (nodes.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", d.isTeam() ? "" : tr("No forms to draw yet: pick the form it starts as."));
        return;
    }
    const std::vector<PartnerDoc::TreeEdge> edges = d.treeEdges();
    const float em = ImGui::GetFontSize();
    const float nodeW = em * 9.5f, nodeH = em * 2.2f, gapX = em * 10.0f, gapY = em * 1.0f;
    int maxDepth = 0;
    std::map<int, int> perDepth;
    std::vector<int> row(nodes.size(), 0);
    for (size_t i = 0; i < nodes.size(); i++) {
        maxDepth = std::max(maxDepth, nodes[i].depth);
        row[i] = perDepth[nodes[i].depth]++;
    }
    int rows = 1;
    for (const auto &kv : perDepth) rows = std::max(rows, kv.second);
    const float width = (maxDepth + 1) * nodeW + maxDepth * gapX + em, height = rows * (nodeH + gapY) + em * 0.5f;
    ImGui::BeginChild("##tree", ImVec2(0, std::min(height + em * 1.6f, em * 20)), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const auto rect = [&](size_t i) {
        const ImVec2 a(origin.x + em * 0.4f + nodes[i].depth * (nodeW + gapX), origin.y + em * 0.3f + row[i] * (nodeH + gapY));
        return ImVec4(a.x, a.y, a.x + nodeW, a.y + nodeH);
    };
    const ImU32 lineCol = ImGui::GetColorU32(themeTextMuted());
    const ImVec2 mouse = ImGui::GetMousePos();
    std::string hover;
    for (const PartnerDoc::TreeEdge &e : edges) {
        const ImVec4 a = rect(static_cast<size_t>(e.from)), b = rect(static_cast<size_t>(e.to));
        const ImVec2 p0(a.z, (a.y + a.w) * 0.5f), p1(b.x, (b.y + b.w) * 0.5f);
        dl->AddBezierCubic(p0, ImVec2(p0.x + gapX * 0.5f, p0.y), ImVec2(p1.x - gapX * 0.5f, p1.y), p1, lineCol, 1.5f);
        dl->AddTriangleFilled(p1, ImVec2(p1.x - em * 0.5f, p1.y - em * 0.3f), ImVec2(p1.x - em * 0.5f, p1.y + em * 0.3f), lineCol);
        const float room = gapX - em * 0.4f;
        const auto fit = [&](const std::string &s) {
            std::string cut = s;
            while (cut.size() > 3 && ImGui::CalcTextSize(cut.c_str()).x > room) cut.pop_back();
            return cut.size() != s.size() ? cut + ".." : cut;
        };
        const float midY = (p0.y + p1.y) * 0.5f, midX = (p0.x + p1.x) * 0.5f;
        const std::string up = fit(e.requirement), down = fit(e.needs);
        dl->AddText(ImVec2(midX - ImGui::CalcTextSize(up.c_str()).x * 0.5f, midY - em * 1.25f), ImGui::GetColorU32(themeText()), up.c_str());
        dl->AddText(ImVec2(midX - ImGui::CalcTextSize(down.c_str()).x * 0.5f, midY + em * 0.3f), ImGui::GetColorU32(themeTextMuted()), down.c_str());
        if (mouse.x > p0.x && mouse.x < p1.x && std::abs(mouse.y - midY) < em * 1.5f && ImGui::IsWindowHovered()) hover = e.requirement + (e.needs.empty() ? "" : "\n" + e.needs);
    }
    for (size_t i = 0; i < nodes.size(); i++) {
        const ImVec4 r = rect(i);
        const ImVec4 col = nodes[i].own ? themeFamilyColour(ColourFamily::Character) : themeTextMuted();
        dl->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.z, r.w), ImGui::GetColorU32(ImVec4(col.x, col.y, col.z, 0.22f)), 6.0f);
        dl->AddRect(ImVec2(r.x, r.y), ImVec2(r.z, r.w), ImGui::GetColorU32(col), 6.0f, 0, i == 0 ? 2.5f : 1.2f);
        std::string t = nodes[i].title;
        while (t.size() > 3 && ImGui::CalcTextSize(t.c_str()).x > nodeW - em) t.pop_back();
        dl->AddText(ImVec2(r.x + em * 0.5f, r.y + (nodeH - em) * 0.5f), ImGui::GetColorU32(themeText()), t.c_str());
        if (mouse.x > r.x && mouse.x < r.z && mouse.y > r.y && mouse.y < r.w && ImGui::IsWindowHovered())
            hover = nodes[i].title + "  " + nodes[i].form + (i == 0 ? std::string("\n") + tr("The form the partner starts as.") : "");
    }
    ImGui::Dummy(ImVec2(width, height));
    ImGui::EndChild();
    if (!hover.empty()) uiTooltipText(hover.c_str());
}

// ---- the partner form ----

void drawFormPicker(PartnerDoc &d, const ContentIndex &ix, const char *id, const std::string &current, const std::function<bool(const std::string &, std::string &)> &set) {
    std::string picked;
    if (choiceButton(id, partnerFormTitle(ix, current), ImGui::GetFontSize() * 14, [&](const std::string &q) { return partnerFormChoices(ix, q); }, picked)) {
        std::string why;
        if (set(picked, why)) S.error.clear();
        else S.error = why;
    }
    (void)d;
}

void drawEvolution(PartnerDoc &d, const ContentIndex &ix) {
    ImGui::TextWrapped("%s", tr("What the partner can learn after a battle in which it earned experience: one form per report. A link needs a stat to reach a value (for example Level 10) and, optionally, up to 2 earlier forms at a level."));
    ImGui::BeginDisabled(!d.editable());
    const float em = ImGui::GetFontSize();
    for (int i = 0; i < static_cast<int>(d.evolutions().size()); i++) {
        const PartnerDoc::Evo &e = d.evolutions()[static_cast<size_t>(i)];
        ImGui::PushID(i);
        ImGui::BeginChild("##evo", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Learns"));
        ImGui::SameLine(em * 6);
        drawFormPicker(d, ix, "form", e.digimon, [&](const std::string &r, std::string &w) { return d.setEvoForm(i, r, w); });
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove link") + "###rmevo").c_str())) {
            d.removeEvolution(i);
            S.cells.clear();
            ImGui::EndChild();
            ImGui::PopID();
            break;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("When"));
        ImGui::SameLine(em * 6);
        if (ImGui::BeginCombo("##stat", statShown(e.stat).c_str(), ImGuiComboFlags_WidthFitPreview)) {
            for (const char *s : {"level", "strength", "defense", "spirit", "wisdom", "speed", "charisma"}) {
                std::string why;
                if (ImGui::Selectable(partnerStatWord(s).c_str(), e.stat == s) && !d.setEvoStat(i, s, why)) S.error = why;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(">=");
        ImGui::SameLine();
        std::string out;
        const std::string vid = "value" + std::to_string(i);
        if (numberCell(vid, std::to_string(e.value), em * 6, out)) {
            std::string why;
            const bool ok = d.setEvoValue(i, out, why);
            cellResult(vid, ok, why);
        }
        cellError(vid);
        for (int n = 0; n < static_cast<int>(e.needs.size()); n++) {
            ImGui::PushID(n);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(themeTextMuted(), "%s", tr("Needs"));
            ImGui::SameLine(em * 6);
            drawFormPicker(d, ix, "needform", e.needs[static_cast<size_t>(n)].digimon, [&](const std::string &r, std::string &w) { return d.setNeedForm(i, n, r, w); });
            ImGui::SameLine();
            ImGui::TextUnformatted(tr("at level"));
            ImGui::SameLine();
            const std::string lid = "need" + std::to_string(i) + "_" + std::to_string(n);
            if (numberCell(lid, std::to_string(e.needs[static_cast<size_t>(n)].level), em * 4, out)) {
                std::string why;
                const bool ok = d.setNeedLevel(i, n, out, why);
                cellResult(lid, ok, why);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton((std::string(ICON_X) + "###rmneed").c_str())) {
                d.removeNeed(i, n);
                S.cells.clear();
                ImGui::PopID();
                break;
            }
            cellError(lid);
            ImGui::PopID();
        }
        if (e.needs.size() < 2) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + em * 6);
            std::string picked;
            if (choiceButton("addneed", std::string(ICON_PLUS "  ") + tr("Needs an earlier form"), em * 14, [&](const std::string &q) { return partnerFormChoices(ix, q); }, picked)) {
                std::string why;
                if (!d.addNeed(i, picked, 1, why)) S.error = why;
            }
        }
        ImGui::EndChild();
        ImGui::PopID();
    }
    std::string picked;
    if (choiceButton("addevo", std::string(ICON_PLUS "  ") + tr("Add a link: a form it learns"), em * 18, [&](const std::string &q) { return partnerFormChoices(ix, q); }, picked)) {
        std::string why;
        if (d.addEvolution(picked, why)) S.error.clear();
        else S.error = why;
    }
    ImGui::EndDisabled();
}

// An original partner's 44 evolution entries (tables/evolutions.json): the same rows and the same patch as the table editor, with the forms and stats by name.
std::vector<PartnerChoice> tableFormChoices(const std::string &query) {
    std::vector<PartnerChoice> out;
    std::string q = query;
    for (char &ch : q) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    for (int n = 1; n <= 52; n++) {
        const std::string name = mechFormName(n);
        if (name.empty()) continue;
        std::string low = name;
        for (char &ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (q.empty() || low.find(q) != std::string::npos) out.push_back({std::to_string(n), name, ""});
    }
    return out;
}

void drawEvoTable(PartnerDoc &d, int selectedMod) {
    const float em = ImGui::GetFontSize();
    ImGui::TextWrapped("%s", tr("What the partner learns after a battle: its entries are checked from the first to the last and the first one it qualifies for (and has not learned yet) wins, one per report. The order is part of the data: move an entry up to make it win. An unused entry can be filled with a form."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Save the changes in"));
    ImGui::SameLine();
    const std::string shownMod = d.evoTableMod().empty() ? std::string(tr("(pick a mod to edit)")) : d.evoTableMod();
    ImGui::BeginDisabled(d.evoTableChanged());
    if (ImGui::BeginCombo("##evomod", shownMod.c_str(), ImGuiComboFlags_WidthFitPreview)) {
        for (int i = 0; i < modsReportCount(); i++) {
            const ModsReport *m = modsReportAt(i);
            if (m == nullptr || m->status != MODS_REP_ACTIVE) continue;
            std::string why;
            if (ImGui::Selectable(m->name, d.evoTableMod() == m->name) && !d.openEvoTable(m->name, why)) S.error = why;
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (selectedMod >= 0 && d.evoTableMod().empty() && !d.evoTableChanged()) {
        const ModsReport *m = modsReportAt(selectedMod);
        std::string why;
        if (m != nullptr && m->status == MODS_REP_ACTIVE) d.openEvoTable(m->name, why);
    }
    if (d.evoTableEditable()) {
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", d.evoTableFile().c_str());
    }
    const bool edit = d.evoTableEditable();
    ImGui::BeginDisabled(!edit);
    for (int i = 0; i < PartnerDoc::kSlots; i++) {
        PartnerDoc::Slot s = d.evoSlot(i);
        ImGui::PushID(i);
        ImGui::BeginChild("##slot", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        const auto apply = [&](const PartnerDoc::Slot &n) {
            std::string why;
            if (d.setEvoSlot(i, n, why)) S.error.clear();
            else S.error = why;
        };
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(d.evoSlotEdited(i) ? themeWarn() : themeTextMuted(), "%s", trf("Entry %d", i + 1).c_str());
        ImGui::SameLine(em * 6);
        std::string picked;
        const std::string formName = s.form > 0 ? mechFormName(s.form) : std::string(tr("(unused)"));
        if (choiceButton("form", formName.empty() ? std::to_string(s.form) : formName, em * 14, tableFormChoices, picked, true)) {
            PartnerDoc::Slot n = s;
            n.form = picked.empty() ? 0 : std::atoi(picked.c_str());
            apply(n);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!edit || i == 0);
        if (ImGui::SmallButton((std::string(ICON_ARROW_UP) + "###up").c_str())) {
            std::string why;
            if (!d.swapEvoSlots(i, i - 1, why)) S.error = why;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Move up: checked earlier, so it wins over the ones below"));
        ImGui::SameLine();
        ImGui::BeginDisabled(!edit || i == PartnerDoc::kSlots - 1);
        if (ImGui::SmallButton((std::string(ICON_ARROW_DOWN) + "###down").c_str())) {
            std::string why;
            if (!d.swapEvoSlots(i, i + 1, why)) S.error = why;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Move down: checked later"));
        ImGui::SameLine();
        ImGui::BeginDisabled(!edit || !d.evoSlotEdited(i));
        if (ImGui::SmallButton((std::string(ICON_UNDO_2) + "###rv").c_str())) d.revertEvoSlot(i);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Back to the game's own entry"));
        if (s.form > 0) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(themeTextMuted(), "%s", tr("When"));
            ImGui::SameLine(em * 6);
            const std::string statName = s.stat == 0 ? std::string(tr("none")) : mechStatByNumber(s.stat);
            if (ImGui::BeginCombo("##stat", statName.c_str(), ImGuiComboFlags_WidthFitPreview)) {
                for (int st : {0, 7, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14}) {
                    const std::string name = st == 0 ? std::string(tr("none")) : mechStatByNumber(st);
                    if (ImGui::Selectable(name.c_str(), s.stat == st)) {
                        PartnerDoc::Slot n = s;
                        n.stat = st;
                        apply(n);
                    }
                }
                ImGui::EndCombo();
            }
            if (s.stat != 0) {
                ImGui::SameLine();
                ImGui::TextUnformatted(">=");
                ImGui::SameLine();
                std::string out;
                const std::string vid = "tv" + std::to_string(i);
                if (numberCell(vid, std::to_string(s.value), em * 6, out)) {
                    PartnerDoc::Slot n = s;
                    n.value = std::atoi(out.c_str());
                    apply(n);
                }
            }
            for (int q = 0; q < 2; q++) {
                int &need = q == 0 ? s.need1 : s.need2;
                int &lvl = q == 0 ? s.need1Level : s.need2Level;
                if (q == 1 && s.need1 == 0) break;
                ImGui::PushID(q);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(themeTextMuted(), "%s", tr("Needs"));
                ImGui::SameLine(em * 6);
                const std::string nn = need > 0 ? mechFormName(need) : std::string(tr("(no earlier form)"));
                if (choiceButton("need", nn, em * 14, tableFormChoices, picked, true)) {
                    PartnerDoc::Slot n = s;
                    (q == 0 ? n.need1 : n.need2) = picked.empty() ? 0 : std::atoi(picked.c_str());
                    (q == 0 ? n.need1Level : n.need2Level) = 1;
                    apply(n);
                }
                if (need > 0) {
                    ImGui::SameLine();
                    ImGui::TextUnformatted(tr("at level"));
                    ImGui::SameLine();
                    std::string out;
                    const std::string lid = "tl" + std::to_string(i) + "_" + std::to_string(q);
                    if (numberCell(lid, std::to_string(lvl), em * 4, out)) {
                        PartnerDoc::Slot n = s;
                        (q == 0 ? n.need1Level : n.need2Level) = std::atoi(out.c_str());
                        apply(n);
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopID();
    }
    ImGui::EndDisabled();
}

void drawEquipItems(PartnerDoc &d, const ContentIndex &ix, bool allow) {
    const std::vector<std::string> &list = allow ? d.allow() : d.deny();
    ImGui::PushID(allow ? "allow" : "deny");
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", allow ? tr("Can wear (always)") : tr("Cannot wear (wins over the rest)"));
    for (int i = 0; i < static_cast<int>(list.size()); i++) {
        ImGui::PushID(i);
        ImGui::Bullet();
        ImGui::TextUnformatted(itemWord(ix, list[static_cast<size_t>(i)]).c_str());
        if (d.editable()) {
            ImGui::SameLine();
            if (ImGui::SmallButton((std::string(ICON_X) + "###rm").c_str())) {
                d.removeEquip(allow, i);
                ImGui::PopID();
                break;
            }
        }
        ImGui::PopID();
    }
    if (d.editable()) {
        static char search[96] = "";
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add an item") + "###additem").c_str())) ImGui::OpenPopup("##itempop");
        ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX)); // the list inside fills the popup's width: without a minimum the first frame opens it narrow
        if (ImGui::BeginPopup("##itempop")) {
            std::string picked;
            ImGui::PushItemWidth(ImGui::GetFontSize() * 26);
            if (recordRefList(ix, false, false, search, sizeof search, picked)) {
                std::string why;
                if (d.addEquip(allow, picked, why)) S.error.clear();
                else S.error = why;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopItemWidth();
            ImGui::EndPopup();
        }
    }
    ImGui::PopID();
}

void drawEquipment(PartnerDoc &d, const ContentIndex &ix) {
    const float em = ImGui::GetFontSize();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Equips like"));
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The original partner whose bit of every item's partners mask decides what this partner can wear. Empty: its base's."));
    ImGui::SameLine(em * 10);
    ImGui::BeginDisabled(!d.editable());
    std::string picked;
    const std::string shown = d.equipLike().empty() ? std::string(tr("its base's")) : partnerChoiceTitle(ix, d.equipLike());
    if (choiceButton("like", shown, em * 14, [&](const std::string &) { return partnerOriginalChoices(); }, picked, true)) {
        std::string why;
        if (!d.setEquipLike(picked, why)) S.error = why;
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!d.editable());
    drawEquipItems(d, ix, true);
    drawEquipItems(d, ix, false);
    ImGui::EndDisabled();
    ImGui::Spacing();
    bool has = d.hasSet();
    ImGui::BeginDisabled(!d.editable());
    if (ImGui::Checkbox(tr("Has an equipment set"), &has)) d.setHasSet(has);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Four items worn together and the six stat bonuses that wearing them adds."));
    if (d.hasSet()) {
        for (int i = 0; i < 4; i++) {
            ImGui::PushID(i);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(themeTextMuted(), "%s", trf("Piece %d", i + 1).c_str());
            ImGui::SameLine(em * 10);
            static char search[96] = "";
            if (ImGui::Button((itemWord(ix, d.setItem(i)) + "  " ICON_CHEVRON_DOWN "###setitem").c_str(), ImVec2(em * 18, 0))) ImGui::OpenPopup("##setpop");
            ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX)); // the list inside fills the popup's width: without a minimum the first frame opens it narrow
            if (ImGui::BeginPopup("##setpop")) {
                std::string it;
                ImGui::PushItemWidth(ImGui::GetFontSize() * 26);
                if (recordRefList(ix, false, false, search, sizeof search, it)) {
                    std::string why;
                    if (!d.setSetItem(i, it, why)) S.error = why;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopItemWidth();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        const char *const names[6] = {"strength", "defense", "spirit", "wisdom", "speed", "charisma"};
        ImGui::TextColored(themeTextMuted(), "%s", tr("Bonuses worn as a set (-999 to 999):"));
        for (int i = 0; i < 6; i++) {
            if (i > 0) ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextColored(themeTextMuted(), "%s", partnerStatWord(names[i]).c_str());
            std::string out;
            const std::string id = "bonus" + std::to_string(i);
            if (numberCell(id, std::to_string(d.setBonus(i)), em * 4.5f, out)) {
                std::string why;
                cellResult(id, d.setSetBonus(i, out, why), why);
            }
            ImGui::EndGroup();
        }
        for (int i = 0; i < 6; i++) cellError("bonus" + std::to_string(i));
    }
    ImGui::EndDisabled();
}

void drawTexts(PartnerDoc &d) {
    const float labelW = ImGui::GetFontSize() * 7;
    const auto language = [&](int lang) {
        ImGui::PushID(lang);
        ImGui::TextUnformatted(recordLangLabel(lang).c_str());
        if (lang == 0 && d.editable()) {
            ImGui::SameLine();
            ImGui::TextColored(themeTextMuted(), "%s", tr("(required)"));
        }
        for (int kind = 0; kind < 2; kind++) {
            ImGui::PushID(kind);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(themeTextMuted(), "%s", kind == 0 ? tr("Name") : tr("Description"));
            ImGui::SameLine(labelW);
            char buf[512];
            std::snprintf(buf, sizeof buf, "%s", d.text(kind, lang).c_str());
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputTextWithHint("##text", d.editable() && lang != 0 ? tr("empty: the game uses the language before it (es-419, then spa, then eng)") : "", buf, sizeof buf, d.editable() ? 0 : ImGuiInputTextFlags_ReadOnly)) d.setText(kind, lang, buf);
            if (kind == 0 && !d.text(0, lang).empty()) {
                const int px = d.nameWidthPx(lang), widest = PartnerDoc::widestOriginalNamePx();
                if (px < 0) ImGui::TextColored(themeWarn(), "%s", tr("This text has a character the game's font does not have."));
                else if (widest > 0) {
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, px <= widest ? themeOk() : themeWarn());
                    char overlay[48];
                    std::snprintf(overlay, sizeof overlay, "%d / %d px", px, widest);
                    ImGui::ProgressBar(std::min(1.0f, static_cast<float>(px) / static_cast<float>(widest)), ImVec2(ImGui::GetFontSize() * 12, 0), overlay);
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    ImGui::TextColored(px <= widest ? themeOk() : themeWarn(), "%s", px <= widest ? tr("no wider than the widest original name") : tr("wider than every original name"));
                    if (ImGui::IsItemHovered()) uiTooltipText(tr("The widest of the eight original partner names, as the game's text layer measures it. The starter screen's own box width is not proven, so this is a reference, not a limit."));
                }
            }
            ImGui::PopID();
        }
        ImGui::Spacing();
        ImGui::PopID();
    };
    for (int lang = 0; lang < 3; lang++) language(lang);
    bool otherHas = false;
    for (int lang = 3; lang < kRecordLangs; lang++) otherHas = otherHas || !d.text(0, lang).empty() || !d.text(1, lang).empty();
    if (otherHas) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    if (uiHeaderRow((std::string(tr("Other languages")) + " (fra, ita, ger)###otherlangs").c_str()))
        for (int lang = 3; lang < kRecordLangs; lang++) language(lang);
}

void drawTeam(PartnerDoc &d, const ContentIndex &ix) {
    ImGui::TextWrapped("%s", tr("A starter team is exactly three different partners: originals or partners of mods. It shows up as one more row of the choice screen."));
    ImGui::BeginDisabled(!d.editable());
    for (int i = 0; i < 3; i++) {
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", trf("Partner %d", i + 1).c_str());
        ImGui::SameLine(ImGui::GetFontSize() * 8);
        std::string picked;
        if (choiceButton("member", partnerChoiceTitle(ix, d.member(i)), ImGui::GetFontSize() * 16, [&](const std::string &q) {
                std::vector<PartnerChoice> all = partnerMemberChoices(ix), out;
                for (const PartnerChoice &c : all) {
                    std::string hay = c.title + " " + c.ref, w = q;
                    for (char &ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    for (char &ch : w) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (hay.find(w) != std::string::npos) out.push_back(c);
                }
                return out;
            }, picked)) {
            std::string why;
            if (d.setMember(i, picked, why)) S.error.clear();
            else S.error = why;
        }
        ImGui::PopID();
    }
    ImGui::EndDisabled();
}

void drawVerdict(const PartnerDoc &d) {
    if (!d.editable()) return;
    if (d.checked()) {
        if (d.loaded() && d.problems().empty()) ImGui::TextColored(themeOk(), "%s", tr("The game's own loader accepted this record."));
        else if (d.loaded()) ImGui::TextColored(themeWarn(), "%s", tr("The game loaded this record, but its loader logged:"));
        else ImGui::TextColored(themeError(), "%s", tr("The game's loader did not take this record:"));
    }
    for (const std::string &p : d.problems()) ImGui::TextColored(themeError(), "%s", p.c_str());
    for (const std::string &p : d.textProblems()) ImGui::TextColored(themeWarn(), "%s", p.c_str());
}

// ---- the wizards' checklist ----

void drawSteps(const std::vector<PackStep> &steps) {
    for (size_t i = 0; i < steps.size(); i++) {
        const PackStep &s = steps[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec4 col = s.state == PackStep::Done ? themeOk() : s.state == PackStep::Pending ? themeWarn() : themeTextMuted();
        ImGui::TextColored(col, "%s", s.state == PackStep::Done ? ICON_CHECK : s.state == PackStep::Pending ? ICON_CIRCLE_ALERT : ICON_CHEVRON_RIGHT);
        ImGui::SameLine();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(s.label.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Indent(ImGui::GetFontSize() * 1.6f);
        ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(s.detail.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (s.state == PackStep::Manual && (s.detail.find("--validate-mod") != std::string::npos || s.detail.rfind("python3", 0) == 0)) {
            ImGui::SameLine();
            if (ImGui::SmallButton((std::string(ICON_COPY) + "###copy").c_str())) ImGui::SetClipboardText(s.detail.c_str());
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Copy the command"));
        }
        ImGui::Unindent(ImGui::GetFontSize() * 1.6f);
        ImGui::PopID();
    }
    int done = 0, auto_ = 0;
    for (const PackStep &s : steps) {
        done += s.state == PackStep::Done ? 1 : 0;
        auto_ += s.state == PackStep::Manual ? 0 : 1;
    }
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", trf("%d of %d checks the game's loaders can answer are done.", done, auto_).c_str());
}

// ---- the wizards ----

std::string firstPartnerForm(const std::string &baseRef) {
    for (const PartnerChoice &c : partnerOriginalChoices())
        if (c.ref == baseRef) return c.detail;
    return "";
}

bool makePack(const ContentIndex &ix, std::string &why) {
    PackRequest r;
    r.mod = S.wizMod;
    r.key = S.wizKey;
    r.name = S.wizName;
    r.base = S.wizBase;
    r.forms = S.wizForms;
    r.team = S.wizTeam;
    r.quest = S.wizQuest;
    r.model = S.wizModel;
    PackResult out;
    const bool ok = partnerMakePack(r, ix, out, why);
    S.wizPartner = out.partner;
    S.wizTeamKey = out.team;
    S.steps = out.steps;
    return ok;
}

bool makeEnemy(const ContentIndex &ix, std::string &why) {
    EnemyRequest r;
    r.mod = S.wizMod;
    r.key = S.wizKey;
    r.name = S.wizName;
    r.base = S.wizEnemyBase;
    r.model = S.wizModel;
    std::vector<PackStep> steps;
    const bool ok = enemyMake(r, ix, steps, why);
    S.wizEnemyKey = r.key;
    S.steps = steps;
    return ok;
}

void drawWizard(const StageBrowser &b) {
    if (S.wizWant) {
        S.wizWant = false;
        S.wizOpen = true;
        if (!S.wizShow) {
            S.wizMade = false;
            S.wizErr.clear();
            S.steps.clear();
            S.wizName[0] = S.wizKey[0] = S.wizSearch[0] = 0;
            S.wizKeyEdited = false;
            S.wizBase.clear();
            S.wizEnemyBase = 0;
        }
        if (S.wizShow) S.steps = S.wizKind == 0 ? partnerPackSteps(S.wizMod, S.wizPartner, S.wizTeamKey) : enemySteps(S.wizMod, S.wizEnemyKey, &b.content);
        S.wizShow = false;
        ImGui::OpenPopup("###partnerwizard");
    }
    if (!S.wizOpen) return;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 46, vp->Size.y * 0.85f), ImGuiCond_Appearing);
    const std::string title = (S.wizKind == 0 ? trf("New partner pack in %s", S.wizMod.c_str()) : trf("New enemy in %s", S.wizMod.c_str())) + "###partnerwizard";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        S.wizOpen = false;
        return;
    }
    bool close = false;
    if (!S.wizMade) {
        ImGui::TextWrapped("%s", S.wizKind == 0 ? tr("Makes the whole pack the README describes: the forms, the partner that learns them, a starter team and the rows of an unlock quest. Then it shows the checklist, ticked by the game's own loaders; what is left you finish in the forms.")
                                                 : tr("Makes a new enemy from an original one, with its model by reference, and shows what is left to do before the game can use it."));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Name"));
        ImGui::SameLine(em * 7);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##wizname", S.wizName, sizeof S.wizName) && !S.wizKeyEdited) {
            const std::string k = S.wizKind == 0 ? partnerSuggestKey(S.wizMod, S.wizName) : recordSuggestKey(S.wizMod, ContentType::Digimon, S.wizName, S.wizEnemyBase);
            std::snprintf(S.wizKey, sizeof S.wizKey, "%s", k.c_str());
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Key"));
        ImGui::SameLine(em * 7);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##wizkey", S.wizKey, sizeof S.wizKey)) S.wizKeyEdited = true;
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Its name inside the mod: lower case letters, digits, - and _. The full name is <mod>:<key>; the game stores that name, never a number."));
        ImGui::Spacing();
        if (S.wizKind == 0) {
            ImGui::TextUnformatted(tr("Start from... (the original partner whose art and equipment it borrows)"));
            ImGui::BeginChild("##wizbase", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 8.5f), ImGuiChildFlags_Borders);
            for (const PartnerChoice &c : partnerOriginalChoices())
                if (ImGui::Selectable((c.title + "##" + c.ref).c_str(), S.wizBase == c.ref, ImGuiSelectableFlags_NoAutoClosePopups)) S.wizBase = c.ref;
            ImGui::EndChild();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tr("Forms"));
            ImGui::SameLine(em * 7);
            ImGui::SetNextItemWidth(em * 10);
            ImGui::SliderInt("##wizforms", &S.wizForms, 1, 3);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("How many forms to make: the first one it starts as and up to two it learns (Level 10, then Level 30 after the second at level 20, like the example pack)."));
            ImGui::Checkbox(tr("A starter team with it and two originals"), &S.wizTeam);
            ImGui::Checkbox(tr("The rows of an unlock quest (tables/special_conditions.json)"), &S.wizQuest);
        } else {
            ImGui::TextUnformatted(tr("Start from... (an original enemy)"));
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##wizsearch", (std::string(ICON_SEARCH "  ") + tr("Search by name or number")).c_str(), S.wizSearch, sizeof S.wizSearch);
            ImGui::BeginChild("##wizenemy", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 10), ImGuiChildFlags_Borders);
            int shown = 0;
            for (const RecordBase &r : recordBaseChoices(b.content, ContentType::Digimon, S.wizSearch)) {
                if (recordDigimonKind(r.id) != 2 || shown++ > 300) continue;
                if (ImGui::Selectable((std::to_string(r.id) + "  " + r.title + "##e" + std::to_string(r.id)).c_str(), S.wizEnemyBase == r.id, ImGuiSelectableFlags_NoAutoClosePopups)) {
                    S.wizEnemyBase = r.id;
                    if (!S.wizKeyEdited) {
                        const std::string k = recordSuggestKey(S.wizMod, ContentType::Digimon, S.wizName[0] != 0 ? S.wizName : r.title, r.id);
                        std::snprintf(S.wizKey, sizeof S.wizKey, "%s", k.c_str());
                    }
                }
            }
            ImGui::EndChild();
        }
        ImGui::Checkbox(S.wizKind == 0 ? tr("Models by reference (the same original form's model, motions and effects)") : tr("Model by reference (the original enemy's model, motions and effects)"), &S.wizModel);
        if (!S.wizErr.empty()) ImGui::TextColored(themeError(), "%s", S.wizErr.c_str());
        ImGui::Separator();
        ImGui::BeginDisabled(S.wizKey[0] == 0 || (S.wizKind == 0 ? S.wizBase.empty() : S.wizEnemyBase == 0));
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Create") + "###wizcreate").c_str())) {
            std::string why;
            const bool ok = S.wizKind == 0 ? makePack(b.content, why) : makeEnemy(b.content, why);
            S.wizErr = ok ? "" : why;
            S.wizMade = ok;
            S.change.mod = S.wizMod;
            S.change.key = S.wizKey;
            S.change.open = 0;
            S.changeReady = true; // something may be on disk even when a late step failed
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel"))) close = true;
    } else {
        ImGui::TextColored(themeOk(), "%s", S.wizKind == 0 ? trf("Made %s in %s.", S.wizPartner.c_str(), S.wizMod.c_str()).c_str() : trf("Made %s in %s.", S.wizEnemyKey.c_str(), S.wizMod.c_str()).c_str());
        ImGui::TextWrapped("%s", tr("The checklist below follows the README (\"Making a partner pack\"). A check is ticked when the game's own loader or the files say it is done; the arrows are steps only you can do."));
        ImGui::Separator();
        ImGui::BeginChild("##wizsteps", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2));
        drawSteps(S.steps);
        ImGui::EndChild();
        ImGui::Separator();
        if (ImGui::Button((std::string(ICON_REDO_2 "  ") + tr("Check again") + "###wizcheck").c_str()))
            S.steps = S.wizKind == 0 ? partnerPackSteps(S.wizMod, S.wizPartner, S.wizTeamKey) : enemySteps(S.wizMod, S.wizEnemyKey, &b.content);
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_PENCIL "  ") + (S.wizKind == 0 ? tr("Edit the partner") : tr("Edit the Digimon")) + "###wizedit").c_str())) {
            S.change.mod = S.wizMod;
            S.change.key = S.wizKind == 0 ? S.wizPartner : S.wizEnemyKey;
            S.change.open = S.wizKind == 0 ? 1 : 3;
            S.changeReady = true;
            close = true;
        }
        if (S.wizKind == 0 && !S.wizTeamKey.empty()) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_USER "  ") + tr("Edit the team") + "###wizteam").c_str())) {
                S.change.mod = S.wizMod;
                S.change.key = S.wizTeamKey;
                S.change.open = 2;
                S.changeReady = true;
                close = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Close"))) close = true;
    }
    if (close) {
        S.wizOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace

void partnerEditorRequest(const std::string &source, const std::string &key, bool team) {
    S.want = true;
    S.wantSource = source;
    S.wantKey = key;
    S.wantTeam = team;
}

bool partnerEditorIsOpen() { return S.open || S.wizOpen; }

void partnerWizardRequest(const std::string &mod, int kind) {
    S.wizWant = true;
    S.wizMod = mod;
    S.wizKind = kind;
    S.wizShow = false;
}

void partnerWizardShow(const std::string &mod, int kind, const std::string &key, const std::string &team) {
    S.wizWant = true;
    S.wizShow = true;
    S.wizMod = mod;
    S.wizKind = kind;
    S.wizMade = true;
    S.wizPartner = key;
    S.wizEnemyKey = key;
    S.wizTeamKey = team;
}

bool partnerEditorTakeChange(PartnerChange &out) {
    if (!S.changeReady) return false;
    S.changeReady = false;
    out = S.change;
    return true;
}

void drawPartnerEditor(const StageBrowser &b) {
    drawWizard(b);
    if (S.want) {
        S.want = false;
        S.error.clear();
        S.message.clear();
        S.cells.clear();
        S.confirmClose = false;
        std::string why;
        if (!S.doc.open(S.wantSource, S.wantKey, S.wantTeam, &b.content, why)) S.error = why;
        S.open = true;
        ImGui::OpenPopup("###partnerEditor");
    }
    if (!S.open) return;
    PartnerDoc &d = S.doc;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 58, vp->Size.y * 0.88f), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 40, em * 18), ImVec2(vp->Size.x * 0.95f, vp->Size.y * 0.95f));
    std::string title = d.isOpen() ? std::string(d.isTeam() ? tr("Team") : tr("Partner")) + " " + d.title() + (d.editable() ? " - " + d.mod() : " - " + std::string(tr("original game"))) : std::string(tr("Partner"));
    title += "###partnerEditor";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        if (d.isOpen() && d.changed()) {
            S.confirmClose = true;
            ImGui::OpenPopup("###partnerEditor");
        } else {
            S.open = false;
            d.close();
        }
        return;
    }
    bool close = false;
    if (!d.isOpen()) {
        ImGui::TextColored(themeError(), "%s", S.error.c_str());
        close = ImGui::Button(trId("Close"));
    } else {
        uiBadge(d.isTeam() ? tr("team") : tr("partner"), contentTypeColour(ContentType::Partner));
        ImGui::SameLine();
        ImGui::TextUnformatted(d.title().c_str());
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", d.key().c_str());
        if (!d.editable()) ImGui::TextWrapped("%s", d.originalNote().c_str());
        if (!S.error.empty()) ImGui::TextColored(themeError(), "%s", S.error.c_str());
        const float footer = ImGui::GetFrameHeightWithSpacing() * 2 + ImGui::GetStyle().ItemSpacing.y;
        ImGui::BeginChild("##partbody", ImVec2(0, -footer));
        if (d.isTeam()) {
            if (uiHeaderRow((std::string(tr("Members")) + "###partmembers").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawTeam(d, b.content);
        } else {
            if (uiHeaderRow((std::string(tr("Forms and evolution")) + "###partevo").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(themeTextMuted(), "%s", trf("Unchanged values come from %s", partnerChoiceTitle(b.content, d.base()).c_str()).c_str());
                if (d.editable()) {
                    ImGui::SameLine();
                    std::string picked;
                    if (choiceButton("base", tr("Change where they come from..."), em * 16, [&](const std::string &) { return partnerOriginalChoices(); }, picked)) {
                        std::string why;
                        if (!d.setBase(picked, why)) S.error = why;
                    }
                    if (ImGui::IsItemHovered()) uiTooltipText(tr("An original partner: its art and its equipment bit stand in until this partner has its own. Changing it makes everything you have not set take the new one's."));
                }
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(themeTextMuted(), "%s", tr("Starts as"));
                ImGui::SameLine(em * 10);
                ImGui::BeginDisabled(!d.editable());
                drawFormPicker(d, b.content, "first", d.firstForm(), [&](const std::string &r, std::string &w) { return d.setFirstForm(r, w); });
                ImGui::EndDisabled();
                if (d.editable()) {
                    const std::string orig = firstPartnerForm(d.base());
                    if (!orig.empty()) {
                        ImGui::SameLine();
                        ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("Original (the base's):")) + " " + partnerFormTitle(b.content, orig)).c_str());
                    }
                }
                ImGui::Spacing();
                if (d.hasEvoTable()) {
                    drawEvoTable(d, b.selectedMod);
                } else {
                    drawTree(d);
                    if (d.editable()) {
                        ImGui::Spacing();
                        drawEvolution(d, b.content);
                    }
                }
            }
            if (uiHeaderRow((std::string(tr("Equipment")) + "###partequip").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawEquipment(d, b.content);
        }
        if (uiHeaderRow((std::string(tr("Texts")) + "###parttexts").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawTexts(d);
        drawVerdict(d);
        ImGui::EndChild();
        ImGui::Separator();
        if (d.savable()) {
            ImGui::BeginDisabled(!d.changed());
            if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save") + "###partsave").c_str())) {
                std::string why;
                S.messageOk = d.save(why);
                S.message = S.messageOk ? trf("Saved %s", d.file().c_str()) : why;
                S.cells.clear();
                if (S.messageOk) { // the index shows the new name
                    S.change.mod = d.mod();
                    S.change.key = d.key();
                    S.change.open = 0;
                    S.changeReady = true;
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        if (ImGui::Button(trId("Close"))) {
            if (d.changed()) S.confirmClose = true;
            else close = true;
        }
        if (!S.message.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(S.messageOk ? themeOk() : themeError(), "%s", S.message.c_str());
        } else if (d.changed()) {
            ImGui::SameLine();
            ImGui::TextColored(themeWarn(), "%s", tr("Edited, not saved"));
        }
    }
    if (S.confirmClose) ImGui::OpenPopup("##partcloseconfirm");
    if (ImGui::BeginPopupModal("##partcloseconfirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        S.confirmClose = false;
        ImGui::TextUnformatted(tr("This record has changes that are not saved."));
        if (ImGui::Button(trId("Save and close"))) {
            std::string why;
            if (d.save(why)) close = true;
            else {
                S.message = why;
                S.messageOk = false;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Discard changes"))) {
            close = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Keep editing"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (close) {
        S.open = false;
        d.close();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
