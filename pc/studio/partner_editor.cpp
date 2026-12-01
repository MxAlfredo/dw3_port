// The partner and team form's window and the wizards; see partner_editor.h.
#include "partner_editor.h"
#include "inspector.h"
#include "tech_fit_ui.h"
#include "dna_ui.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>

#include "content_delete.h"
#include "documents.h"
#include "i18n.h"
#include "art_ui.h"
#include "lab_view.h"
#include "model_ui.h"
#include "icons.h"
#include "imgui.h"
extern "C" {
#include "../shim/mods.h"
}
#include "mechanics.h"
#include "new_digimon.h"
#include "partner_model.h"
#include "pickers.h"
#include "previews.h"
#include "process_launch.h"
#include "studio.h"
#include "record_editor.h"
#include "records_model.h"
#include "stage_browser.h"
#include "theme.h"
#include "ui_widgets.h"

namespace fs = std::filesystem;

extern "C" int dpToolDisc(const char *arg, char *bin, int cap); // shim/disc_picker.c: the disc the command line names, else the one the game remembers

namespace {

struct CellBuf {
    std::string text, err;
    bool active = false;
};

// The state of one open document (a partner or a team) or of the wizards (the shared one, gShared). Every function below that says S-> works on the one being drawn (S is set while it is).
struct State {
    std::string id;     // the document's id (documents.h)
    PartnerDoc doc;
    bool want = false, open = false, wantTeam = false, forceClose = false; // forceClose (W36a): what it edits was deleted
    std::string wantSource, wantKey, error, message;
    bool messageOk = true;
    std::map<std::string, CellBuf> cells;
    // the wizards
    bool wizWant = false, wizOpen = false, wizMade = false, wizKeyEdited = false, wizTeam = true, wizQuest = true, wizModel = true;
    int wizKind = 0, wizForms = 3, wizEnemyBase = 0; // wizKind: 0 partner pack, 1 enemy, 2 not chosen yet (the first step of "New Digimon...")
    bool wizOwnModel = false, wizFill = true, wizCopyArt = true, wizPlace = false; // W29
    bool wizScroll = false; // the screenshot of the form scrolls to the end once
    std::string presetBase, presetName; // partnerWizardPreset: applied when the wizard opens, for the screenshots
    int wizEvo[2] = {5, 20}, wizEncounter = 34, wizSlot = 1, wizLevel = 5, wizNeed = 20; // W36b: the levels the originals' own links ask (5, 20), DV Lv. 20 of the earlier form
    char wizFormName[3][64] = {"", "", ""}; // W36b: each form's name ("" = the partner's)
    std::string wizFrom[3], wizTeamPick[2]; // each form's original ("" = the base's own line); the two originals of the starter team ("" = automatic)
    std::string wizModelFrom, wizFixMsg;
    bool wizFixOk = true, wizAdvanced = false;
    std::string wizMod, wizBase, wizErr, wizPartner, wizTeamKey, wizEnemyKey;
    char wizName[64] = "";
    char wizKey[64] = "";
    char wizSearch[96] = "";
    std::vector<PackStep> steps;
    ChildProcess validator; // W31a: "Validate the mod" runs the game's own validator in a child process; its output is read as the window draws
    std::string validatorOut, validatorMsg;
    bool validatorOk = true;
    PartnerChange change;
    bool changeReady = false;
    bool wizShow = false; // partnerWizardShow: open on what exists
    // W34k: the tabs of the partner window
    int tab = 0, wantTab = -1, selLink = -1, group = 0;
    char filter[96] = "";
    bool sumDirty = true, sumFixOk = true;
    int sumRefresh = 0; // frames the summary reads again after a fix wrote a team or quest rows (the content index is rebuilt a frame later)
    std::vector<PackStep> sumSteps;
    std::string sumTeam, sumFixMsg;
    // W35d: the Digimon record of each own form whose technique slots are edited in the Techniques tab, kept open until the window closes or the partner changes
    std::map<std::string, std::unique_ptr<RecordDoc>> forms;
    std::string formsError;
};

State gShared;                             // the wizards, and what the proofs edit without a document
std::vector<std::unique_ptr<State>> gDocs; // the open documents, in the order they were opened
State *S = &gShared;

// ---- the forms' records edited inside the partner window (W35d) ----

// The open record of an own form (digimon/<key>/digimon.json of the mod), opened the first time it is asked for; nullptr with the reason when it cannot be opened.
RecordDoc *formRecord(const std::string &mod, const std::string &form, const ContentIndex &ix, std::string &why) {
    std::unique_ptr<RecordDoc> &slot = S->forms[form];
    if (!slot) slot.reset(new RecordDoc());
    if (!slot->isOpen() && !slot->open(mod, ContentType::Digimon, form, &ix, why)) return nullptr;
    return slot.get();
}

bool formRecordsChanged() {
    for (const auto &kv : S->forms)
        if (kv.second && kv.second->isOpen() && kv.second->changed()) return true;
    return false;
}

// Writes every edited form record (the same Save button of the window as the partner's own file); false with the first reason.
bool saveFormRecords(std::string &why) {
    for (const auto &kv : S->forms)
        if (kv.second && kv.second->isOpen() && kv.second->changed() && !kv.second->save(why)) return false;
    return true;
}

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
    CellBuf &cb = S->cells[id];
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
    CellBuf &cb = S->cells[id];
    cb.err = ok ? "" : why;
    if (ok) cb.text.clear();
}

void cellError(const std::string &id) {
    const auto it = S->cells.find(id);
    if (it != S->cells.end() && !it->second.err.empty()) ImGui::TextColored(themeError(), "%s", it->second.err.c_str());
}

std::string itemWord(const ContentIndex &ix, const std::string &ref) { return recordRefTitle(ix, false, ref); }

// W34b: the requirement on the partner as named controls (kind: nothing / base level / attribute; which attribute; the value). Returns 0 when nothing changed, 1 when the
// stat did (the new stat number is in `stat`), 2 when the value was typed (the text is in `out`). `allowNothing` false hides "nothing" unless the row already has it.
int drawRequirementControls(int &stat, int value, bool allowNothing, const std::string &vid, std::string &out) {
    const float em = ImGui::GetFontSize();
    int changed = 0;
    const char *const kindWord[3] = {tr("Nothing on the partner"), tr("Base level (Lv.)"), tr("An attribute")};
    const int kind = evoKindOfStat(stat);
    if (ImGui::BeginCombo("##kind", kindWord[kind], ImGuiComboFlags_WidthFitPreview)) {
        for (int k = 0; k < 3; k++) {
            if (k == kEvoNothing && !allowNothing && kind != kEvoNothing) continue;
            if (ImGui::Selectable(kindWord[k], kind == k) && kind != k) {
                stat = evoStatForKind(k, stat);
                changed = 1;
            }
        }
        ImGui::EndCombo();
    }
    if (evoKindOfStat(stat) == kEvoAttribute) {
        ImGui::SameLine();
        if (ImGui::BeginCombo("##attr", evoAttributeName(stat).c_str(), ImGuiComboFlags_WidthFitPreview)) {
            for (int a : {1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14})
                if (ImGui::Selectable(evoAttributeName(a).c_str(), stat == a) && stat != a) {
                    stat = a;
                    changed = 1;
                }
            ImGui::EndCombo();
        }
    }
    if (evoKindOfStat(stat) != kEvoNothing) {
        ImGui::SameLine();
        ImGui::TextUnformatted(">=");
        ImGui::SameLine();
        if (numberCell(vid, std::to_string(value), em * 6, out) && changed == 0) changed = 2;
    }
    return changed;
}

// The row as the guide would say it, with the tier the base level gives it (Champion / Ultimate / Mega).
void drawEvoSentence(const std::string &partner, int stat, int value, const std::vector<EvoNeedWord> &needs) {
    std::string line = evoSentence(partner, stat, value, needs);
    const std::string tier = evoTierWord(stat, value, !needs.empty());
    if (!tier.empty()) line += "  [" + tier + "]";
    ImGui::TextWrapped("%s", line.c_str());
}

void drawEvoHelp() {
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextWrapped("%s", evoHelpText());
    ImGui::PopStyleColor();
}

// ---- the evolution tree ----

std::string firstPartnerForm(const std::string &baseRef);

// W35c: one button for every picture the partner has, each opening the Art window's import on the right kind and target of the open mod: the portrait, the
// memory card icon, a field sprite frame, a gym training sprite and the lab picture of each own form (and its model).
void drawPictureUploads(const PartnerDoc &d, const std::string &name, const ContentIndex &ix) {
    ImGui::SeparatorText(tr("Replace a picture"));
    if (!d.editable()) {
        ImGui::TextWrapped("%s", tr("An original partner's pictures are replaced from a mod: open the mod, then Import image... in the Art window, pick the kind and this partner's folder."));
        return;
    }
    ImGui::TextWrapped("%s", tr("Each button opens the Art window on that picture of this partner: choose any picture, it is cut, scaled and reduced to what the game reads, with a preview, and written into the mod."));
    const std::string mod = d.mod();
    ImGui::PushID("uploads");
    if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Portrait...") + "###upportrait").c_str())) artEditorShowImport(mod, ArtKind::Portrait, "", name);
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Memory card icon...") + "###upicon").c_str())) artEditorShowImport(mod, ArtKind::Icon, "", name);
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Field sprite frame...") + "###upfield").c_str())) artEditorShowImport(mod, ArtKind::PartnerField, "", name);
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Gym training sprite...") + "###uptrain").c_str())) artEditorShowImport(mod, ArtKind::Training, "", name);
    std::vector<std::string> forms;
    for (const PartnerDoc::TreeNode &n : d.treeNodes())
        if (std::find(forms.begin(), forms.end(), n.form) == forms.end()) forms.push_back(n.form);
    if (forms.empty() && !d.firstForm().empty()) forms.push_back(d.firstForm());
    const std::string prefix = mod + ":";
    bool header = false;
    for (const std::string &f : forms) {
        if (f.rfind(prefix, 0) != 0) continue;
        if (!header) {
            ImGui::Spacing();
            ImGui::TextColored(themeTextMuted(), "%s", tr("Forms of this mod: their Digimon Lab picture and model."));
            header = true;
        }
        const std::string key = f.substr(prefix.size());
        ImGui::PushID(f.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(partnerFormTitle(ix, f).c_str()); // the form's own name; its key stays in the tooltip
        if (ImGui::IsItemHovered()) uiTooltipText(f.c_str());
        ImGui::SameLine(ImGui::GetFontSize() * 14);
        if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Lab picture...") + "###uplab").c_str())) artEditorShowImport(mod, ArtKind::LabPicture, "", key);
        if (modelEditorSourceOf(mod, key) != ModelSource::None) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_BOX "  ") + tr("Model, texture and glTF...") + "###upmodel").c_str())) modelEditorRequest(mod, key);
        }
        ImGui::PopID();
    }
    ImGui::PopID();
    ImGui::Spacing();
}

// W28: what the partner looks like: the portrait, icon and first field frame (its own files or, where it has none, its base's: the loader falls back file by file)
// and the 3D model of the form it starts as.
void drawPictures(const PartnerDoc &d, const ContentIndex &ix) {
    const std::string name = d.key().find(':') == std::string::npos ? d.key() : d.key().substr(d.key().find(':') + 1);
    const std::string dir = d.editable() ? recordModDir(d.mod()) : std::string();
    const std::string base = d.editable() ? previewBaseFolder(d.base()) : name; // an original partner is its own base
    const PreviewPartnerArt art = previewPartnerArt(dir, name, base);
    const float em = ImGui::GetFontSize();
    previewPartnerPictures(art, em * 5);
    ImGui::Spacing();
    drawPictureUploads(d, name, ix);
    std::string form = d.firstForm();
    if (form.empty()) form = firstPartnerForm(d.base()); // no first form of its own: the base's
    if (form.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("It has no first form yet, so there is no model to show."));
        return;
    }
    ImGui::TextColored(themeTextMuted(), "%s", trf("First form: %s", partnerFormTitle(ix, form).c_str()).c_str());
    previewLive(form, d.mod(), true, em * 15);
}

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

// The Digimon Lab's "Digivolve Chart" for the partner as the game will show it (shim/lab_chart.h): the recipes in four rows, each a line of forms
void drawLabChart(const PartnerDoc &d, const ContentIndex &ix) {
    int dropped = 0;
    const std::vector<PartnerDoc::LabRecipe> chart = d.labChart(dropped);
    ImGui::TextWrapped("%s", tr("The Digimon Lab's third screen (Digivolve Chart) shows these lines of forms, four to a row, as the partner collects them. A recipe appears once the partner has its first form; the rest are shown as soon as it has them. An original partner's chart is the game's own; a partner of a mod takes the chart of its base original partner with the forms its list lacks left out and its own forms first."));
    if (d.isTeam() || chart.empty()) return;
    { // W34j: the chart as the game's third screen draws it, four lines a page
        std::vector<LabViewRecipe> view(chart.size());
        for (size_t i = 0; i < chart.size(); i++) {
            view[i].needed = chart[i].needed;
            for (int c = 0; c < 5; c++) view[i].forms[c] = chart[i].forms[static_cast<size_t>(c)];
        }
        const std::string name = d.key().find(':') == std::string::npos ? d.key() : d.key().substr(d.key().find(':') + 1);
        const PreviewPartnerArt art = previewPartnerArt(d.editable() ? recordModDir(d.mod()) : std::string(), name, d.editable() ? previewBaseFolder(d.base()) : name);
        std::string first = d.firstForm();
        if (first.empty()) first = firstPartnerForm(d.base());
        labChartView(d.title(), view, first, art.portrait.path, [&](const std::string &ref) { return partnerFormTitle(ix, ref); }, d.editable() ? d.mod() : std::string());
        ImGui::Spacing();
    }
    if (dropped > 0) ImGui::TextColored(themeWarn(), "%s", trf("%d form(s) of the list do not fit in the lab's 16 recipes of 5 and will not show.", dropped).c_str());
    const float em = ImGui::GetFontSize();
    const float cellW = em * 8.5f, cellH = em * 1.7f, gap = em * 0.4f;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    for (int row = 0; row < 4; row++) {
        ImGui::TextColored(themeTextMuted(), "%s", trf("Row %d", row + 1).c_str());
        bool any = false;
        for (int col = 0; col < 4; col++) {
            const PartnerDoc::LabRecipe &r = chart[static_cast<size_t>(row * 4 + col)];
            int count = 0;
            for (const std::string &f : r.forms) count += f.empty() ? 0 : 1;
            if (count == 0) continue;
            any = true;
            const ImVec2 o = ImGui::GetCursorScreenPos();
            for (int c = 0; c < 5; c++) {
                const ImVec2 a(o.x + c * (cellW + gap), o.y), b(a.x + cellW, a.y + cellH);
                if (r.forms[static_cast<size_t>(c)].empty()) continue;
                const std::string &form = r.forms[static_cast<size_t>(c)];
                const bool own = form.rfind("dw3:", 0) != 0;
                const ImVec4 colour = own ? themeFamilyColour(ColourFamily::Character) : themeTextMuted();
                dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(colour.x, colour.y, colour.z, 0.22f)), 4.0f);
                dl->AddRect(a, b, ImGui::GetColorU32(colour), 4.0f, 0, 1.2f);
                std::string t = partnerFormTitle(ix, form);
                while (t.size() > 3 && ImGui::CalcTextSize(t.c_str()).x > cellW - em) t.pop_back();
                dl->AddText(ImVec2(a.x + em * 0.4f, a.y + (cellH - em) * 0.5f), ImGui::GetColorU32(themeText()), t.c_str());
            }
            ImGui::Dummy(ImVec2(5 * (cellW + gap), cellH + gap));
        }
        if (!any) ImGui::TextColored(themeTextMuted(), "%s", tr("(empty)"));
    }
    ImGui::TextColored(themeTextMuted(), "%s", tr("A form a mod adds has a \"?\" in the lab until it has a lab picture (the form's \"Digimon Lab picture\" slot)."));
}

// ---- the partner form ----

void drawFormPicker(PartnerDoc &d, const ContentIndex &ix, const char *id, const std::string &current, const std::function<bool(const std::string &, std::string &)> &set) {
    std::string picked;
    if (choiceButton(id, partnerFormTitle(ix, current), ImGui::GetFontSize() * 14, [&](const std::string &q) { return partnerFormChoices(ix, q); }, picked)) {
        std::string why;
        if (set(picked, why)) S->error.clear();
        else S->error = why;
    }
    (void)d;
}

// W34k: the editor of ONE link (the one picked in the list of the "Forms and evolution" tab); true when the link was removed in this frame.
bool drawEvoRow(PartnerDoc &d, const ContentIndex &ix, int i) {
    const float em = ImGui::GetFontSize();
    {
        const PartnerDoc::Evo &e = d.evolutions()[static_cast<size_t>(i)];
        ImGui::PushID(i);
        ImGui::BeginChild("##evo", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        {
            std::vector<EvoNeedWord> words;
            for (const PartnerDoc::Need &nd : e.needs) words.push_back({partnerFormTitle(ix, nd.digimon), nd.level});
            drawEvoSentence(d.title(), partnerStatNumber(e.stat), e.value, words);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("Learns"));
        ImGui::SameLine(em * 6);
        drawFormPicker(d, ix, "form", e.digimon, [&](const std::string &r, std::string &w) { return d.setEvoForm(i, r, w); });
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove link") + "###rmevo").c_str())) {
            d.removeEvolution(i);
            S->cells.clear();
            ImGui::EndChild();
            ImGui::PopID();
            return true;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", tr("When"));
        ImGui::SameLine(em * 6);
        {
            int stat = partnerStatNumber(e.stat);
            std::string out;
            const std::string vid = "value" + std::to_string(i);
            const int ch = drawRequirementControls(stat, e.value, false, vid, out);
            std::string why;
            if (ch == 1) {
                if (!d.setEvoStat(i, partnerStatName(stat), why)) S->error = why;
            } else if (ch == 2) {
                const bool ok = d.setEvoValue(i, out, why);
                cellResult(vid, ok, why);
            }
            cellError(vid);
        }
        std::string out;
        for (int n = 0; n < static_cast<int>(e.needs.size()); n++) {
            ImGui::PushID(n);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(themeTextMuted(), "%s", tr("Needs"));
            ImGui::SameLine(em * 6);
            drawFormPicker(d, ix, "needform", e.needs[static_cast<size_t>(n)].digimon, [&](const std::string &r, std::string &w) { return d.setNeedForm(i, n, r, w); });
            ImGui::SameLine();
            ImGui::TextUnformatted(tr("at DV Lv."));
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
                S->cells.clear();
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
                if (!d.addNeed(i, picked, 1, why)) S->error = why;
            }
        }
        ImGui::EndChild();
        ImGui::PopID();
    }
    return false;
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
    drawEvoHelp();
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
            if (ImGui::Selectable(m->name, d.evoTableMod() == m->name) && !d.openEvoTable(m->name, why)) S->error = why;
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
            if (d.setEvoSlot(i, n, why)) S->error.clear();
            else S->error = why;
        };
        if (s.form > 0) {
            std::vector<EvoNeedWord> words;
            if (s.need1 > 0) words.push_back({mechFormName(s.need1), s.need1Level});
            if (s.need2 > 0) words.push_back({mechFormName(s.need2), s.need2Level});
            drawEvoSentence(d.title(), s.stat, s.value, words);
        }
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
            if (!d.swapEvoSlots(i, i - 1, why)) S->error = why;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Move up: checked earlier, so it wins over the ones below"));
        ImGui::SameLine();
        ImGui::BeginDisabled(!edit || i == PartnerDoc::kSlots - 1);
        if (ImGui::SmallButton((std::string(ICON_ARROW_DOWN) + "###down").c_str())) {
            std::string why;
            if (!d.swapEvoSlots(i, i + 1, why)) S->error = why;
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
            {
                int stat = s.stat;
                std::string out;
                const int ch = drawRequirementControls(stat, s.value, true, "tv" + std::to_string(i), out);
                if (ch != 0) {
                    PartnerDoc::Slot n = s;
                    n.stat = stat;
                    if (ch == 2) n.value = std::atoi(out.c_str());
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
                    ImGui::TextUnformatted(tr("at DV Lv."));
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
                if (d.addEquip(allow, picked, why)) S->error.clear();
                else S->error = why;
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
        if (!d.setEquipLike(picked, why)) S->error = why;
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
                    if (!d.setSetItem(i, it, why)) S->error = why;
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
            if (d.setMember(i, picked, why)) S->error.clear();
            else S->error = why;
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

// ---- "Validate the mod" (W31a) ----

void startValidator(const std::string &mod, const std::string &team) {
    char bin[1024] = "";
    std::string err;
    S->validatorOut.clear();
    S->validatorOk = true;
    if (S->validator.running()) return;
    if (!dpToolDisc(studioDiscArg(), bin, sizeof bin)) {
        S->validatorMsg = tr("The validator needs the game's disc.");
        S->validatorOk = false;
        return;
    }
    std::vector<std::pair<std::string, std::string>> env;
    if (!team.empty()) env.push_back({"DW3_STARTER_SET", mod + ":" + team});
    if (!S->validator.start({currentExecutable(), bin, "--validate-mod", mod}, env, err)) {
        S->validatorMsg = trf("The validator could not be started: %s", err.c_str());
        S->validatorOk = false;
        return;
    }
    S->validatorMsg = tr("Validating the mod...");
}

// The last lines of the validator's output: what it rejected.
std::string tailLines(const std::string &text, int count) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        if (end > start) lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    std::string out;
    for (size_t i = lines.size() > static_cast<size_t>(count) ? lines.size() - static_cast<size_t>(count) : 0; i < lines.size(); i++) out += lines[i] + "\n";
    return out;
}

void pollValidator() {
    if (!S->validator.running()) return;
    std::string more;
    const bool going = S->validator.poll(more);
    S->validatorOut += more;
    if (going) return;
    S->validatorOk = S->validator.exitCode() == 0;
    S->validatorMsg = S->validatorOk ? tr("The validator rejected nothing in this mod.") : tr("The validator found problems; the last lines it wrote:");
    S->validatorOut = tailLines(S->validatorOut, 20);
}

// ---- the wizards' checklist ----

// Returns the index of the step whose fix button was pressed, or -1.
int drawSteps(const std::vector<PackStep> &steps) {
    int fixed = -1;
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
        if (s.fix != FixNone && s.state != PackStep::Done) {
            static const char *const tabNames[] = {TR_NOOP("Summary"), TR_NOOP("Forms and evolution"), TR_NOOP("Pair / DNA"), TR_NOOP("Digimon Lab"), TR_NOOP("Techniques"), TR_NOOP("Compatible equipment"), TR_NOOP("Pictures and model"), TR_NOOP("Texts")};
            const std::string label = s.fix == FixFill ? tr("Fill the empty slots") : s.fix == FixKeepBaseTech ? tr("Keep the base's technique") : s.fix == FixCopyArt ? tr("Copy the base's art") : s.fix == FixValidate ? tr("Validate the mod")
                                      : s.fix == FixMakeTeam ? tr("Make the starter team") : s.fix == FixAddQuest ? tr("Add the quest rows") : s.fix == FixOpenForm ? tr("Open the form")
                                      : s.fix == FixOpenTab ? trf("Open: %s", tr(tabNames[std::max(0, std::min(7, s.fixArg))])) : tr("Add to the encounter");
            if (ImGui::SmallButton((label + "###fix").c_str())) fixed = static_cast<int>(i);
            if (ImGui::IsItemHovered()) {
                uiTooltipText(s.fix == FixFill ? tr("Sets the model's \"fill\": every empty motion slot plays a slot the motions donor has.")
                              : s.fix == FixKeepBaseTech ? tr("Takes your technique out of this slot, so the form keeps the technique of the Digimon it is based on.")
                              : s.fix == FixCopyArt ? tr("Copies the base partner's portrait, icon, field and training art into the partner's folder, only the files it lacks. They are yours to edit.")
                              : s.fix == FixValidate ? tr("Runs the game's own validator over the whole mod (the same check as starting the game with --validate-mod) and shows what it rejects.")
                              : s.fix == FixMakeTeam ? tr("Makes the starter team of this partner: the partner between the first two original partners that are not its base. You change the members in the team's form.")
                              : s.fix == FixAddQuest ? tr("Adds the two rows of tables/special_conditions.json that unlock this partner with a mission; a row that is there is kept.")
                              : s.fix == FixOpenForm ? tr("Opens the form's record, where this is done.")
                              : s.fix == FixOpenTab ? tr("Opens the tab of the partner's window where this is done.")
                                                    : tr("Writes the enemy into content/encounters.json at the encounter and slot chosen below."));
            }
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
    return fixed;
}

void drawPlaceInputs(float em) {
    ImGui::SetNextItemWidth(em * 6);
    ImGui::InputInt("##wizenc", &S->wizEncounter, 0, 0);
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("encounter"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 4);
    ImGui::InputInt("##wizslot", &S->wizSlot, 0, 0);
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("slot"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 4);
    ImGui::InputInt("##wizlevel", &S->wizLevel, 0, 0);
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("level"));
    S->wizEncounter = std::max(1, std::min(334, S->wizEncounter));
    S->wizSlot = std::max(1, std::min(3, S->wizSlot));
    S->wizLevel = std::max(1, std::min(99, S->wizLevel));
}

// ---- the wizards ----

std::string firstPartnerForm(const std::string &baseRef) {
    for (const PartnerChoice &c : partnerOriginalChoices())
        if (c.ref == baseRef) return c.detail;
    return "";
}

// W36b: the original a form starts as: the row's own pick, else the base partner's own line (empty when the game's tables do not say).
std::string wizardFormOriginal(int i) {
    if (!S->wizFrom[static_cast<size_t>(i)].empty()) return "dw3:digimon/" + S->wizFrom[static_cast<size_t>(i)];
    return partnerOriginalLine(S->wizBase)[static_cast<size_t>(i)].ref;
}

bool wizardFormsReady() {
    for (int i = 0; i < std::max(1, std::min(3, S->wizForms)); i++)
        if (wizardFormOriginal(i).empty()) return false;
    return true;
}

// One row per form: its name (the partner's when left empty, written for every language) and the original partner form it starts as, in a searchable list.
void drawWizardForms(const StageBrowser &b) {
    const float em = ImGui::GetFontSize();
    const std::vector<PartnerLineForm> line = partnerOriginalLine(S->wizBase);
    for (int i = 0; i < std::max(1, std::min(3, S->wizForms)); i++) {
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", trf("Form %d", i + 1).c_str());
        ImGui::SameLine(em * 7);
        ImGui::SetNextItemWidth(em * 12);
        ImGui::InputTextWithHint("##formname", S->wizName[0] != 0 ? S->wizName : tr("name"), S->wizFormName[i], sizeof S->wizFormName[i]);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("This form's name. Left empty it takes the partner's name. It is written for every language of the game; you change each language later in the Texts tab."));
        ImGui::SameLine();
        const std::string own = line[static_cast<size_t>(i)].ref.empty() ? std::string(tr("pick one")) : trf("%s (its own line)", line[static_cast<size_t>(i)].title.c_str());
        std::string picked;
        if (recordFighterPicker("wizformfrom", b.content, 1, S->wizFrom[static_cast<size_t>(i)], true, own.c_str(), em * 20, picked)) S->wizFrom[static_cast<size_t>(i)] = picked;
        if (ImGui::IsItemHovered()) uiTooltipText(tr("The original partner form this form starts as: its stats, techniques and look. Each form picks its own."));
        if (!S->wizBase.empty() && S->wizFrom[static_cast<size_t>(i)].empty() && line[static_cast<size_t>(i)].ref.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(themeError(), "%s", tr("The game's tables do not say: pick one."));
        }
        ImGui::PopID();
    }
}

bool makePack(const ContentIndex &ix, std::string &why) {
    PackRequest r;
    r.mod = S->wizMod;
    r.key = S->wizKey;
    r.name = S->wizName;
    r.base = S->wizBase;
    r.forms = S->wizForms;
    r.team = S->wizTeam;
    r.quest = S->wizQuest;
    r.model = S->wizModel;
    r.ownModel = S->wizOwnModel;
    r.fill = S->wizFill;
    r.copyArt = S->wizCopyArt;
    r.modelFrom = std::atoi(S->wizModelFrom.c_str());
    r.evoLevel[0] = S->wizEvo[0];
    r.evoLevel[1] = S->wizEvo[1];
    r.needLevel = S->wizNeed;
    for (int i = 0; i < 3; i++) {
        r.form[i].name = S->wizFormName[i];
        r.form[i].from = S->wizFrom[i].empty() ? "" : "dw3:digimon/" + S->wizFrom[i];
    }
    r.teamMembers[0] = S->wizTeamPick[0];
    r.teamMembers[1] = S->wizTeamPick[1];
    PackResult out;
    const bool ok = partnerMakePack(r, ix, out, why);
    S->wizPartner = out.partner;
    S->wizTeamKey = out.team;
    S->steps = out.steps;
    return ok;
}

bool makeEnemy(const ContentIndex &ix, std::string &why) {
    EnemyRequest r;
    r.mod = S->wizMod;
    r.key = S->wizKey;
    r.name = S->wizName;
    r.base = S->wizEnemyBase;
    r.model = S->wizModel;
    r.ownModel = S->wizOwnModel;
    r.fill = S->wizFill;
    r.modelFrom = std::atoi(S->wizModelFrom.c_str());
    if (S->wizPlace) {
        r.encounter = S->wizEncounter;
        r.slot = S->wizSlot;
        r.level = S->wizLevel;
    }
    std::vector<PackStep> steps;
    const bool ok = enemyMake(r, ix, steps, why);
    S->wizEnemyKey = r.key;
    S->steps = steps;
    return ok;
}

void drawWizard(const StageBrowser &b) {
    if (S->wizWant) {
        S->wizWant = false;
        S->wizOpen = true;
        if (!S->wizShow) {
            S->wizMade = false;
            S->wizErr.clear();
            S->steps.clear();
            S->wizName[0] = S->wizKey[0] = S->wizSearch[0] = 0;
            S->wizKeyEdited = false;
            S->wizBase.clear();
            S->wizEnemyBase = 0;
            S->wizOwnModel = false;
            S->wizFill = S->wizCopyArt = true;
            S->wizPlace = S->wizAdvanced = false;
            S->wizEvo[0] = 5;
            S->wizEvo[1] = 20;
            S->wizNeed = 20;
            for (int i = 0; i < 3; i++) {
                S->wizFormName[i][0] = 0;
                S->wizFrom[i].clear();
            }
            S->wizTeamPick[0].clear();
            S->wizTeamPick[1].clear();
            S->wizModelFrom.clear();
            S->wizFixMsg.clear();
        }
        if (!S->presetBase.empty()) {
            S->wizBase = S->presetBase;
            std::snprintf(S->wizName, sizeof S->wizName, "%s", S->presetName.c_str());
            std::snprintf(S->wizKey, sizeof S->wizKey, "%s", partnerSuggestKey(S->wizMod, S->presetName).c_str());
            S->wizScroll = true;
            S->presetBase.clear();
        }
        if (S->wizShow) S->steps = newDigimonSteps(S->wizKind == 0, S->wizMod, S->wizKind == 0 ? S->wizPartner : S->wizEnemyKey, S->wizTeamKey, b.content);
        S->wizShow = false;
        ImGui::OpenPopup("###partnerwizard");
    }
    if (!S->wizOpen) return;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 46, vp->Size.y * 0.85f), ImGuiCond_Appearing);
    const std::string title = trf("New Digimon in %s", S->wizMod.c_str()) + "###partnerwizard";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        S->wizOpen = false;
        return;
    }
    bool close = false;
    if (!S->wizMade && S->wizKind == 2) { // the first step: what kind of Digimon
        ImGui::TextWrapped("%s", tr("A new Digimon needs more than its record: a model, techniques that model can play, 2D art and, for a partner, evolutions. This makes all of it with safe defaults and checks each piece with the game's own loaders. What do you want to make?"));
        ImGui::Spacing();
        const float w = em * 20;
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("An enemy") + "###kindenemy").c_str(), ImVec2(w, 0))) S->wizKind = 1;
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("fights in encounters; starts from an original enemy"));
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("A partner pack (1 to 3 forms)") + "###kindpartner").c_str(), ImVec2(w, 0))) S->wizKind = 0;
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("a partner with its forms, evolutions, team and art"));
        if (ImGui::Button((std::string(ICON_PENCIL "  ") + tr("Just a record (advanced)") + "###kindrecord").c_str(), ImVec2(w, 0))) S->wizAdvanced = true;
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("the bare Digimon record from any original, nothing else"));
        ImGui::Separator();
        if (ImGui::Button(trId("Cancel"))) S->wizOpen = false;
        if (S->wizAdvanced) {
            S->wizAdvanced = false;
            S->wizOpen = false;
            recordNewRequest(S->wizMod, ContentType::Digimon);
        }
        if (!S->wizOpen) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    if (!S->wizMade) {
        ImGui::TextWrapped("%s", S->wizKind == 0 ? tr("Makes the whole pack the README describes: the forms, the partner that learns them, a starter team and the rows of an unlock quest. Then it shows the checklist, ticked by the game's own loaders; what is left you finish in the forms.")
                                                 : tr("Makes a new enemy from an original one, with its model by reference, and shows what is left to do before the game can use it."));
        {
            int kind = S->wizKind;
            ImGui::RadioButton(tr("An enemy"), &kind, 1);
            ImGui::SameLine();
            ImGui::RadioButton(tr("A partner pack (1 to 3 forms)"), &kind, 0);
            if (kind != S->wizKind) {
                S->wizKind = kind;
                S->wizBase.clear();
                S->wizEnemyBase = 0;
                S->wizKeyEdited = false;
                S->wizKey[0] = 0;
                S->wizModelFrom.clear();
                S->wizErr.clear();
            }
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Name"));
        ImGui::SameLine(em * 7);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##wizname", S->wizName, sizeof S->wizName) && !S->wizKeyEdited) {
            const std::string k = S->wizKind == 0 ? partnerSuggestKey(S->wizMod, S->wizName) : recordSuggestKey(S->wizMod, ContentType::Digimon, S->wizName, S->wizEnemyBase);
            std::snprintf(S->wizKey, sizeof S->wizKey, "%s", k.c_str());
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Key"));
        ImGui::SameLine(em * 7);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##wizkey", S->wizKind == 0 ? tr("e.g. my-partner") : tr("e.g. my-enemy"), S->wizKey, sizeof S->wizKey)) S->wizKeyEdited = true;
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Its name inside the mod: lower case letters, digits, - and _. The full name is <mod>:<key>; the game stores that name, never a number."));
        ImGui::Spacing();
        if (S->wizKind == 0) {
            ImGui::TextUnformatted(tr("Start from... (the original partner whose art and equipment it borrows)"));
            ImGui::BeginChild("##wizbase", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 8.5f), ImGuiChildFlags_Borders);
            for (const PartnerChoice &c : partnerOriginalChoices())
                if (ImGui::Selectable((c.title + "##" + c.ref).c_str(), S->wizBase == c.ref, ImGuiSelectableFlags_NoAutoClosePopups)) {
                    S->wizBase = c.ref;
                    for (std::string &f : S->wizFrom) f.clear(); // the default of each form is the new base's own line
                }
            ImGui::EndChild();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tr("Forms"));
            ImGui::SameLine(em * 7);
            ImGui::SetNextItemWidth(em * 10);
            ImGui::SliderInt("##wizforms", &S->wizForms, 1, 3);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("How many forms to make: the first one it starts as and up to two it learns. Each one starts from its own original partner form, which you can change below."));
            drawWizardForms(b);
            ImGui::Checkbox(tr("A starter team: this partner and two originals"), &S->wizTeam);
            if (S->wizTeam) {
                const std::vector<PartnerChoice> originals = partnerOriginalChoices();
                for (int i = 0; i < 2; i++) {
                    ImGui::PushID(i);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(i == 0 ? tr("Team: first original") : tr("Team: second original"));
                    ImGui::SameLine(em * 14);
                    std::string picked;
                    std::string shown = tr("the first originals that are not the base");
                    for (const PartnerChoice &c : originals)
                        if (c.ref == S->wizTeamPick[i]) shown = c.title;
                    if (choiceButton("teampick", shown, em * 22, [&](const std::string &) { return originals; }, picked, true)) S->wizTeamPick[i] = picked;
                    ImGui::PopID();
                }
            }
            ImGui::Checkbox(tr("The rows of an unlock quest (tables/special_conditions.json)"), &S->wizQuest);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Two rows: <key>-free (primitive 1, op 6) and give-<key> (primitive 1, op 3), both naming the partner. The README (\"Unlocking a partner with a mission\") shows how a stage uses them."));
        } else {
            ImGui::TextUnformatted(tr("Start from... (an original enemy)"));
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##wizsearch", (std::string(ICON_SEARCH "  ") + tr("Search by name or number")).c_str(), S->wizSearch, sizeof S->wizSearch);
            ImGui::BeginChild("##wizenemy", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 10), ImGuiChildFlags_Borders);
            int shown = 0;
            for (const RecordBase &r : recordBaseChoices(b.content, ContentType::Digimon, S->wizSearch)) {
                if (recordDigimonKind(r.id) != 2 || shown++ > 300) continue;
                if (ImGui::Selectable((std::to_string(r.id) + "  " + r.title + "##e" + std::to_string(r.id)).c_str(), S->wizEnemyBase == r.id, ImGuiSelectableFlags_NoAutoClosePopups)) {
                    S->wizEnemyBase = r.id;
                    if (!S->wizKeyEdited) {
                        const std::string k = recordSuggestKey(S->wizMod, ContentType::Digimon, S->wizName[0] != 0 ? S->wizName : r.title, r.id);
                        std::snprintf(S->wizKey, sizeof S->wizKey, "%s", k.c_str());
                    }
                }
            }
            ImGui::EndChild();
        }
        ImGui::Spacing();
        ImGui::TextUnformatted(tr("Model"));
        int modelMode = S->wizOwnModel ? 1 : S->wizModel ? 0 : 2;
        ImGui::RadioButton(S->wizKind == 0 ? tr("Reuse the base's model by reference (recommended: nothing is copied from the disc)") : tr("Reuse the original enemy's model by reference (recommended: nothing is copied from the disc)"), &modelMode, 0);
        ImGui::RadioButton(tr("Start my own model from an original (a model/ folder you can replace with your own glTF)"), &modelMode, 1);
        ImGui::RadioButton(tr("Keep the base's model with no reference (the Digimon it is based on)"), &modelMode, 2);
        S->wizOwnModel = modelMode == 1;
        S->wizModel = modelMode != 2;
        if (modelMode != 2) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tr("Model from"));
            ImGui::SameLine(em * 7);
            std::string pickedFrom;
            if (recordFighterPicker("wizmodelfrom", b.content, S->wizKind == 0 ? 1 : 0, S->wizModelFrom, true, S->wizKind == 0 ? tr("the form's own original") : tr("the same original as the base"), em * 24, pickedFrom)) S->wizModelFrom = pickedFrom;
            if (ImGui::IsItemHovered()) uiTooltipText(tr("The original whose look (and, by reference, motions) the new Digimon takes. The techniques and effects stay the base's, so its techniques keep playing."));
        }
        if (modelMode == 0) {
            ImGui::Checkbox(tr("Fill the empty motion slots (recommended)"), &S->wizFill);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("A borrowed model can leave motion slots empty, and a battle that plays one reads garbage. With this on, every empty slot plays one the model has (the generic attack when it can)."));
        }
        if (S->wizKind == 0) {
            ImGui::Checkbox(tr("Copy the base's 2D art as a starting point (portrait, icon, field and training)"), &S->wizCopyArt);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Without it the game uses the base's art file by file until you add your own. The copies are yours to edit."));
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tr("Evolution levels"));
            for (int e = 0; e < 2 && e < std::max(1, S->wizForms) - 1; e++) {
                const EvoRange rg = newDigimonOriginalEvoRange(e > 0);
                ImGui::SameLine(em * 7 + em * 14 * static_cast<float>(e));
                ImGui::SetNextItemWidth(em * 5);
                ImGui::InputInt((std::string("##evo") + std::to_string(e)).c_str(), &S->wizEvo[e], 0, 0);
                S->wizEvo[e] = std::max(1, std::min(99, S->wizEvo[e]));
                ImGui::SameLine();
                ImGui::TextDisabled("%s", rg.known ? trf("originals: %d-%d", rg.lo, rg.hi).c_str() : tr("originals: unknown"));
            }
            if (S->wizForms >= 3) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(tr("Third form needs"));
                ImGui::SameLine(em * 9);
                ImGui::SetNextItemWidth(em * 5);
                ImGui::InputInt("##wizneed", &S->wizNeed, 0, 0);
                S->wizNeed = std::max(1, std::min(99, S->wizNeed));
                ImGui::SameLine();
                ImGui::TextDisabled("%s", tr("DV Lv. of the second form"));
                if (ImGui::IsItemHovered()) uiTooltipText(evoHelpText());
            }
        } else {
            ImGui::Checkbox(tr("Place it in an encounter now"), &S->wizPlace);
            if (S->wizPlace) {
                ImGui::SameLine();
                drawPlaceInputs(em);
            }
        }
        if (!S->wizErr.empty()) ImGui::TextColored(themeError(), "%s", S->wizErr.c_str());
        if (S->wizScroll) {
            S->wizScroll = false;
            ImGui::SetScrollHereY(1.0f);
        }
        ImGui::Separator();
        ImGui::BeginDisabled(S->wizKey[0] == 0 || (S->wizKind == 0 ? S->wizBase.empty() || !wizardFormsReady() : S->wizEnemyBase == 0));
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Create") + "###wizcreate").c_str())) {
            std::string why;
            const bool ok = S->wizKind == 0 ? makePack(b.content, why) : makeEnemy(b.content, why);
            S->wizErr = ok ? "" : why;
            S->wizMade = ok;
            S->change.mod = S->wizMod;
            S->change.key = S->wizKey;
            S->change.open = 0;
            S->changeReady = true; // something may be on disk even when a late step failed
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel"))) close = true;
    } else {
        ImGui::TextColored(themeOk(), "%s", S->wizKind == 0 ? trf("Made %s in %s.", S->wizPartner.c_str(), S->wizMod.c_str()).c_str() : trf("Made %s in %s.", S->wizEnemyKey.c_str(), S->wizMod.c_str()).c_str());
        ImGui::TextWrapped("%s", tr("The checklist below follows the README (\"Making a partner pack\"). A check is ticked when the game's own loader or the files say it is done; the arrows are steps only you can do."));
        for (const PackStep &st : S->steps)
            if (st.noDisc) { // once for the whole list, not in every step
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(themeWarn(), "%s", recordDiscMissingNote().c_str());
                ImGui::PopTextWrapPos();
                break;
            }
        ImGui::Separator();
        if (S->wizKind == 1) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(tr("Place in:"));
            ImGui::SameLine();
            drawPlaceInputs(em);
        }
        ImGui::BeginChild("##wizsteps", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2));
        const int fixed = drawSteps(S->steps);
        ImGui::EndChild();
        pollValidator();
        if (fixed >= 0 && S->steps[static_cast<size_t>(fixed)].fix == FixValidate) {
            startValidator(S->wizMod, S->wizKind == 0 ? S->wizTeamKey : std::string());
        } else if (fixed >= 0 && (S->steps[static_cast<size_t>(fixed)].fix == FixOpenTab || S->steps[static_cast<size_t>(fixed)].fix == FixOpenForm)) {
            const PackStep &st = S->steps[static_cast<size_t>(fixed)]; // the exact place: the partner's window on that tab, or the form's record
            S->change.mod = S->wizMod;
            if (st.fix == FixOpenTab) {
                S->change.key = S->wizKind == 0 ? S->wizPartner : S->wizEnemyKey;
                S->change.open = S->wizKind == 0 ? 1 : 3;
                partnerEditorShowTab(st.fixArg);
            } else {
                S->change.key = st.fixKey;
                S->change.open = 3;
            }
            S->changeReady = true;
            close = true;
        } else if (fixed >= 0) {
            NewPlace place;
            place.encounter = S->wizEncounter;
            place.slot = S->wizSlot;
            place.level = S->wizLevel;
            std::string why;
            const PackFix kindOfFix = S->steps[static_cast<size_t>(fixed)].fix;
            S->wizFixOk = newDigimonFix(S->steps[static_cast<size_t>(fixed)], S->wizMod, b.content, place, why);
            if (S->wizFixOk && kindOfFix == FixMakeTeam) S->wizTeamKey = S->wizPartner + "-team";
            if (S->wizFixOk && (kindOfFix == FixMakeTeam || kindOfFix == FixAddQuest)) { // new files: the content index shows them
                S->change.mod = S->wizMod;
                S->change.key = S->wizPartner;
                S->change.open = 0;
                S->changeReady = true;
            }
            S->wizFixMsg = S->wizFixOk ? tr("Done. The checklist was read again.") : why;
            S->steps = newDigimonSteps(S->wizKind == 0, S->wizMod, S->wizKind == 0 ? S->wizPartner : S->wizEnemyKey, S->wizTeamKey, b.content);
        }
        if (!S->wizFixMsg.empty()) ImGui::TextColored(S->wizFixOk ? themeOk() : themeError(), "%s", S->wizFixMsg.c_str());
        if (!S->validatorMsg.empty()) {
            ImGui::TextColored(S->validator.running() ? themeTextMuted() : S->validatorOk ? themeOk() : themeError(), "%s", S->validatorMsg.c_str());
            if (!S->validator.running() && !S->validatorOk && !S->validatorOut.empty()) {
                ImGui::BeginChild("##validatorout", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 6), true);
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextUnformatted(S->validatorOut.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndChild();
            }
        }
        ImGui::Separator();
        if (ImGui::Button((std::string(ICON_REDO_2 "  ") + tr("Check again") + "###wizcheck").c_str()))
            S->steps = newDigimonSteps(S->wizKind == 0, S->wizMod, S->wizKind == 0 ? S->wizPartner : S->wizEnemyKey, S->wizTeamKey, b.content);
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_PENCIL "  ") + (S->wizKind == 0 ? tr("Edit the partner") : tr("Edit the Digimon")) + "###wizedit").c_str())) {
            S->change.mod = S->wizMod;
            S->change.key = S->wizKind == 0 ? S->wizPartner : S->wizEnemyKey;
            S->change.open = S->wizKind == 0 ? 1 : 3;
            S->changeReady = true;
            close = true;
        }
        if (S->wizKind == 0 && !S->wizTeamKey.empty()) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_USER "  ") + tr("Edit the team") + "###wizteam").c_str())) {
                S->change.mod = S->wizMod;
                S->change.key = S->wizTeamKey;
                S->change.open = 2;
                S->changeReady = true;
                close = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Undo: delete what was just created...") + "###wizundo").c_str())) { // W36a: the same delete as everywhere (it shows its list first)
            contentDeleteRequest(S->wizKind == 0 ? DeleteWhat::Partner : DeleteWhat::Digimon, S->wizMod, S->wizKind == 0 ? S->wizPartner : S->wizEnemyKey);
            close = true;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Moves what the wizard made (the forms, the partner, its team and quest rows, its art) to the trash and cleans the references. You see the exact list first."));
        ImGui::SameLine();
        if (ImGui::Button(trId("Close"))) close = true;
    }
    if (close) {
        S->wizOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---- W34k: the partner's window as tabs ----

std::string lowered(std::string s) {
    for (char &ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// The starter team of `mod` that holds this partner ("" when none): the checklist asks the loaders about it.
std::string teamHolding(const ContentIndex &ix, const std::string &mod, const std::string &partnerFull) {
    for (const ContentEntry &e : ix.entries) {
        if (e.type != ContentType::Partner || e.source != mod || e.file.size() < 10 || e.file.compare(e.file.size() - 10, 10, "teams.json") != 0) continue;
        PartnerDoc t;
        std::string why;
        if (!t.open(mod, e.key, true, &ix, why)) continue;
        for (int i = 0; i < 3; i++)
            if (t.member(i) == partnerFull) return e.key.substr(e.key.find(':') + 1);
    }
    return "";
}

// "Summary": what the partner is, and the checklist of what the game still needs (the New Digimon wizard's, read from the saved files and the game's loaders).
void drawSummary(PartnerDoc &d, const StageBrowser &b) {
    const float em = ImGui::GetFontSize();
    if (!d.editable()) {
        ImGui::TextWrapped("%s", tr("An original partner: its evolution list, DNA pairs, lab chart, pictures and equipment are the game's own. Open a tab to read them; to change a partner make a new one in a mod (Partners > New...)."));
        return;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", trf("Based on: %s", partnerChoiceTitle(b.content, d.base()).c_str()).c_str());
    ImGui::SameLine();
    std::string picked;
    if (choiceButton("base", tr("Change base..."), em * 16, [&](const std::string &) { return partnerOriginalChoices(); }, picked)) {
        std::string why;
        if (!d.setBase(picked, why)) S->error = why;
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("An original partner: its art and its equipment bit stand in until this partner has its own. Changing it makes everything you have not set take the new one's."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Starts as"));
    ImGui::SameLine(em * 10);
    drawFormPicker(d, b.content, "first", d.firstForm(), [&](const std::string &r, std::string &w) { return d.setFirstForm(r, w); });
    const std::string orig = firstPartnerForm(d.base());
    if (!orig.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("Original (the base's):")) + " " + partnerFormTitle(b.content, orig)).c_str());
    }
    const std::string full = d.mod() + ":" + (d.key().find(':') == std::string::npos ? d.key() : d.key().substr(d.key().find(':') + 1));
    if (S->sumRefresh > 0) {
        S->sumRefresh--;
        S->sumDirty = true;
    }
    if (S->sumDirty) {
        S->sumTeam = teamHolding(b.content, d.mod(), full);
        S->sumSteps = newDigimonSteps(true, d.mod(), d.key().substr(d.key().find(':') + 1), S->sumTeam, b.content);
        S->sumDirty = false;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Starter team"));
    ImGui::SameLine(em * 10);
    ImGui::TextUnformatted(S->sumTeam.empty() ? tr("none (optional: a quest can unlock the partner instead)") : S->sumTeam.c_str());
    std::vector<std::string> forms;
    for (const PartnerDoc::TreeNode &n : d.treeNodes())
        if (std::find(forms.begin(), forms.end(), n.form) == forms.end()) forms.push_back(n.form);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Contents"));
    ImGui::SameLine(em * 10);
    ImGui::TextUnformatted(trf("%d forms, %d evolution links, %d items it can always wear", static_cast<int>(forms.size()), static_cast<int>(d.evolutions().size()), static_cast<int>(d.allow().size())).c_str());
    ImGui::Spacing();
    ImGui::SeparatorText(tr("What the game still needs"));
    ImGui::TextWrapped("%s", tr("Read from the saved files and the game's own loaders: save your changes, then check again. A ticked line is done; an arrow is a step only you can do."));
    for (const PackStep &st : S->sumSteps)
        if (st.noDisc) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(themeWarn(), "%s", recordDiscMissingNote().c_str());
            ImGui::PopTextWrapPos();
            break;
        }
    const int fixed = drawSteps(S->sumSteps);
    if (fixed >= 0 && S->sumSteps[static_cast<size_t>(fixed)].fix == FixOpenTab) {
        S->wantTab = S->sumSteps[static_cast<size_t>(fixed)].fixArg; // the exact place: the tab where the step is done
    } else if (fixed >= 0 && S->sumSteps[static_cast<size_t>(fixed)].fix == FixOpenForm) {
        recordEditorRequest(d.mod(), ContentType::Digimon, d.mod() + ":" + S->sumSteps[static_cast<size_t>(fixed)].fixKey);
    } else if (fixed >= 0 && S->sumSteps[static_cast<size_t>(fixed)].fix != FixValidate && S->sumSteps[static_cast<size_t>(fixed)].fix != FixPlace) {
        NewPlace place;
        std::string why;
        const PackFix kindOfFix = S->sumSteps[static_cast<size_t>(fixed)].fix;
        S->sumFixOk = newDigimonFix(S->sumSteps[static_cast<size_t>(fixed)], d.mod(), b.content, place, why);
        S->sumFixMsg = S->sumFixOk ? tr("Done. The checklist was read again.") : why;
        if (S->sumFixOk && (kindOfFix == FixMakeTeam || kindOfFix == FixAddQuest)) { // new files: the content index shows them
            S->change.mod = d.mod();
            S->change.key = d.key();
            S->change.open = 0;
            S->changeReady = true;
            S->sumRefresh = 3;
        }
        S->sumDirty = true;
    } else if (fixed >= 0 && S->sumSteps[static_cast<size_t>(fixed)].fix == FixValidate) {
        startValidator(d.mod(), S->sumTeam);
    }
    pollValidator();
    if (!S->validatorMsg.empty()) {
        ImGui::TextColored(S->validator.running() ? themeTextMuted() : S->validatorOk ? themeOk() : themeError(), "%s", S->validatorMsg.c_str());
        if (!S->validator.running() && !S->validatorOk && !S->validatorOut.empty()) {
            ImGui::BeginChild("##validatorout", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 6), true);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(S->validatorOut.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
        }
    }
    if (!S->sumFixMsg.empty()) ImGui::TextColored(S->sumFixOk ? themeOk() : themeError(), "%s", S->sumFixMsg.c_str());
    if (ImGui::Button((std::string(ICON_REDO_2 "  ") + tr("Check again") + "###partcheck").c_str())) S->sumDirty = true;
}

State *findDoc(const std::string &id);

// The selected link is the Inspector's selection (Unity-like): its editor is drawn there, against the document it belongs to (found again by id every frame, so a closed document leaves nothing behind).
void inspectLink(const std::string &docId, const ContentIndex *ix, const std::string &title) {
    inspectorSetSelection(title, [docId, ix]() {
        State *st = findDoc(docId);
        if (st == nullptr || !st->doc.isOpen() || st->selLink < 0 || st->selLink >= static_cast<int>(st->doc.evolutions().size())) return;
        State *prev = S;
        S = st;
        ImGui::BeginDisabled(!st->doc.editable());
        if (drawEvoRow(st->doc, *ix, st->selLink)) st->selLink = -1;
        ImGui::EndDisabled();
        S = prev;
    }, [docId]() {
        const State *st = findDoc(docId);
        return st != nullptr && st->doc.isOpen() && st->selLink >= 0 && st->selLink < static_cast<int>(st->doc.evolutions().size());
    });
}

// "Forms and evolution" of a partner of a mod: the links grouped by the earlier form they grow from (or by tier), a filter, and the editor of the one picked.
void drawFormsTab(PartnerDoc &d, const StageBrowser &b) {
    const float em = ImGui::GetFontSize();
    const ContentIndex &ix = b.content;
    if (d.hasEvoTable()) {
        drawEvoTable(d, b.selectedMod);
        return;
    }
    ImGui::TextWrapped("%s", tr("What the partner can learn after a battle in which it earned experience: one form per report. A link asks for the partner's base level or an attribute and, optionally, up to 2 forms at a DV level."));
    if (ImGui::TreeNodeEx((std::string(tr("What do Lv. and DV Lv. mean?")) + "###evohelp").c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
        drawEvoHelp();
        ImGui::TreePop();
    }
    ImGui::Spacing();
    const int count = static_cast<int>(d.evolutions().size());
    if (S->selLink >= count) S->selLink = count - 1;
    if (S->selLink < 0 && count > 0) S->selLink = 0;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", trf("%d links", count).c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 14);
    ImGui::InputTextWithHint("##evofilter", tr("Search a form..."), S->filter, sizeof S->filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 14);
    const char *groups[2] = {tr("Group by earlier form"), tr("Group by tier")};
    if (ImGui::BeginCombo("##evogroup", groups[S->group])) {
        for (int g = 0; g < 2; g++)
            if (ImGui::Selectable(groups[g], S->group == g)) S->group = g;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!d.editable());
    std::string picked;
    if (choiceButton("addevo", std::string(ICON_PLUS "  ") + tr("Add a link: a form it learns"), em * 18, [&](const std::string &q) { return partnerFormChoices(ix, q); }, picked)) {
        std::string why;
        if (d.addEvolution(picked, why)) {
            S->error.clear();
            S->selLink = static_cast<int>(d.evolutions().size()) - 1;
        } else S->error = why;
    }
    ImGui::EndDisabled();
    // the links by group
    std::vector<std::string> groupNames;
    std::vector<std::vector<int>> members;
    const std::string needle = lowered(S->filter);
    for (int i = 0; i < count; i++) {
        const PartnerDoc::Evo &e = d.evolutions()[static_cast<size_t>(i)];
        std::vector<EvoNeedWord> words;
        for (const PartnerDoc::Need &nd : e.needs) words.push_back({partnerFormTitle(ix, nd.digimon), nd.level});
        const std::string title = partnerFormTitle(ix, e.digimon);
        if (!needle.empty() && lowered(title + " " + evoSentence(d.title(), partnerStatNumber(e.stat), e.value, words)).find(needle) == std::string::npos) continue;
        std::string g;
        if (S->group == 0) g = e.needs.empty() ? std::string(tr("From the start")) : trf("After %s", words[0].name.c_str());
        else {
            g = evoTierWord(partnerStatNumber(e.stat), e.value, !e.needs.empty());
            if (g.empty()) g = tr("Other links");
        }
        size_t at = 0;
        while (at < groupNames.size() && groupNames[at] != g) at++;
        if (at == groupNames.size()) {
            groupNames.push_back(g);
            members.emplace_back();
        }
        members[at].push_back(i);
    }
    const float listW = em * 24, height = std::max(em * 14, ImGui::GetContentRegionAvail().y - em * 4.5f);
    ImGui::BeginChild("##evolist", ImVec2(listW, height), ImGuiChildFlags_Borders);
    if (groupNames.empty()) ImGui::TextColored(themeTextMuted(), "%s", count == 0 ? tr("No links yet: add a form it learns.") : tr("No link matches the search."));
    for (size_t g = 0; g < groupNames.size(); g++) {
        if (!needle.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        else if (g == 0) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (!ImGui::CollapsingHeader((groupNames[g] + " (" + std::to_string(members[g].size()) + ")###evog" + std::to_string(g)).c_str())) continue;
        for (const int i : members[g]) {
            const PartnerDoc::Evo &e = d.evolutions()[static_cast<size_t>(i)];
            std::string label = partnerFormTitle(ix, e.digimon) + "   " + evoRequirementShort(partnerStatNumber(e.stat), e.value);
            for (const PartnerDoc::Need &nd : e.needs) label += "  + " + evoNeedShort(partnerFormTitle(ix, nd.digimon), nd.level);
            if (ImGui::Selectable((label + "###evl" + std::to_string(i)).c_str(), S->selLink == i)) {
                S->selLink = i;
                inspectLink(S->id, &ix, trf("Link: %s", partnerFormTitle(ix, e.digimon).c_str())); // its editor is the Inspector's
            }
            if (ImGui::IsItemHovered()) {
                std::vector<EvoNeedWord> words;
                for (const PartnerDoc::Need &nd : e.needs) words.push_back({partnerFormTitle(ix, nd.digimon), nd.level});
                uiTooltipText(evoSentence(d.title(), partnerStatNumber(e.stat), e.value, words).c_str());
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##evoone", ImVec2(0, height));
    ImGui::TextColored(themeTextMuted(), "%s", S->selLink < 0 || S->selLink >= count ? tr("Pick a link in the list: its editor is in the Inspector.") : tr("The picked link is edited in the Inspector."));
    ImGui::EndChild();
    ImGui::Spacing();
    const bool small = d.treeNodes().size() <= 12;
    if (!small) ImGui::SetNextItemOpen(false, ImGuiCond_Once);
    if (uiHeaderRow((std::string(tr("Diagram")) + "###partdiagram").c_str(), small ? ImGuiTreeNodeFlags_DefaultOpen : 0)) drawTree(d);
}

// The form picked in the Techniques tab is the Inspector's selection: its title and the buttons that open its editor and its own techniques' editors. The tab refreshes the
// snapshot every frame it draws the form, and the selection goes when it does not (the tab or the document closed).
struct FormSelection {
    const PartnerDoc *doc = nullptr;
    std::string mod, form, title;
    std::vector<std::pair<std::string, std::string>> techs; // (key, shown name) of the mod's own techniques the form uses
    int frame = -1000;
} gFormSel;
int gFormWant = -1; // the proof's click on a form of the Techniques tab

void drawFormInspector() {
    ImGui::TextColored(themeTextMuted(), "%s", gFormSel.form.c_str());
    if (ImGui::Button((std::string(ICON_PENCIL "  ") + tr("Open the form") + "###edform").c_str())) recordEditorRequest(gFormSel.mod, ContentType::Digimon, gFormSel.form);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The form's own document: its model, stats, techniques and texts."));
    for (const auto &t : gFormSel.techs) {
        if (ImGui::Button((std::string(ICON_PENCIL "  ") + trf("Open the technique %s", t.second.c_str()) + "###edtech" + t.first).c_str())) recordEditorOpenTech(t.first);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("This technique is the mod's own: its name, MP, power and the rest are in its own document."));
    }
}

// "Techniques": the techniques each form of this mod has (its digimon.json), with a button to edit the form; the pair's techniques are in the DNA tab.
void drawTechniques(PartnerDoc &d, const StageBrowser &b) {
    const ContentIndex &ix = b.content;
    ImGui::TextWrapped("%s", tr("The techniques of each form the partner has in this mod. Pick a technique by name in a slot to change it; the window's Save writes it into the form. A form keeps the technique of the Digimon it is based on in every slot you do not set. A form of the original game has its own techniques from the disc. The pair technique of each form is in the DNA tab."));
    ImGui::Spacing();
    std::vector<std::string> forms;
    for (const PartnerDoc::TreeNode &n : d.treeNodes())
        if (std::find(forms.begin(), forms.end(), n.form) == forms.end()) forms.push_back(n.form);
    if (forms.empty() && !d.firstForm().empty()) forms.push_back(d.firstForm());
    const std::string prefix = d.mod() + ":";
    int own = 0;
    for (const std::string &f : forms) {
        if (!d.editable() || f.rfind(prefix, 0) != 0) continue;
        own++;
        std::string why;
        ImGui::PushID(f.c_str());
        const std::string formTitle = partnerFormTitle(ix, f);
        const bool picked = gFormSel.doc == &d && gFormSel.form == f;
        const bool asked = gFormWant == static_cast<int>(&f - &forms[0]); // (the proof)
        if (ImGui::Selectable((formTitle + "###formhead").c_str(), picked, ImGuiSelectableFlags_SpanAllColumns) || asked) {
            gFormWant = -1;
            gFormSel.doc = &d;
            gFormSel.mod = d.mod();
            gFormSel.form = f;
            gFormSel.frame = ImGui::GetFrameCount();
            inspectorSetSelection(formTitle, drawFormInspector, []() { return ImGui::GetFrameCount() - gFormSel.frame <= 2; });
        }
        ImGui::Separator();
        RecordDoc *form = formRecord(d.mod(), f, ix, why);
        if (form == nullptr) {
            ImGui::TextColored(themeError(), "%s", why.c_str());
        } else {
            if (form->changed()) ImGui::TextColored(themeWarn(), "%s", tr("This form's techniques are edited and not saved: the window's Save writes them."));
            recordEditorRefsTable(*form, b, S->formsError, [&](int r) { // W37d: next to each slot, whether the technique plays on this form
                drawTechSlotNote(d.mod(), f, form->ref(r).tech ? form->refResult(r) : std::string(), ix);
            });
            if (form->refs() == 0) ImGui::TextColored(themeTextMuted(), "%s", tr("This form has no technique slots of its own."));
            // the mod's own techniques this form uses: open each one's own editor (name, MP, power...)
            const std::string prefix2 = d.mod() + ":";
            std::vector<std::string> own2;
            for (int r = 0; r < form->refs(); r++) {
                const std::string res = form->refResult(r);
                if (form->ref(r).tech && res.rfind(prefix2, 0) == 0 && std::find(own2.begin(), own2.end(), res) == own2.end()) own2.push_back(res);
            }
            if (picked) { // the Inspector's snapshot follows the tab
                gFormSel.title = formTitle;
                gFormSel.techs.clear();
                for (const std::string &t : own2) gFormSel.techs.emplace_back(t, recordRefTitle(ix, true, t));
                gFormSel.frame = ImGui::GetFrameCount();
            }
        }
        ImGui::PopID();
    }
    if (!S->formsError.empty()) ImGui::TextColored(themeError(), "%s", S->formsError.c_str());
    if (own == 0) ImGui::TextColored(themeTextMuted(), "%s", tr("No form of this mod yet: the forms of the original game keep their own techniques."));
}

std::vector<std::string> gTabsDrawn; // the tabs of the last partner document drawn (the proof)

// The id of the partner's DNA panel (dna_ui.h): its framings are the document's unsaved changes.
std::string dnaPanelId(const PartnerDoc &d) { return "partner:" + d.mod() + ":" + d.key(); }

// The tab bar of a partner (a team keeps its short single list).
void drawPartnerTabs(PartnerDoc &d, const StageBrowser &b) {
    if (!ImGui::BeginTabBar("##parttabs", ImGuiTabBarFlags_FittingPolicyScroll)) return;
    struct Tab {
        const char *label;
        std::function<void()> body;
    };
    const std::vector<Tab> tabs = {
        {tr("Summary"), [&] { drawSummary(d, b); }},
        {tr("Forms and evolution"), [&] { drawFormsTab(d, b); }},
        {tr("Pair / DNA"), [&] {
             std::vector<std::string> forms;
             for (const PartnerDoc::TreeNode &n : d.treeNodes())
                 if (std::find(forms.begin(), forms.end(), n.form) == forms.end()) forms.push_back(n.form);
             if (forms.empty() && !d.firstForm().empty()) forms.push_back(d.firstForm());
             drawDnaPanel(dnaPanelId(d).c_str(), d.editable() ? d.mod() : std::string(), forms, b.content);
         }},
        {tr("Digimon Lab"), [&] {
             drawLabChart(d, b.content);
             std::string form = d.firstForm();
             const size_t colon = form.find(':');
             if (d.editable() && colon != std::string::npos && form.compare(0, colon, d.mod()) == 0) { // W34j: the lab picture of the first form (also the chart's big picture)
                 ImGui::Spacing();
                 if (uiHeaderRow((std::string(tr("Digimon Lab picture")) + "###partlabpic").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) labPictureSlot(d.mod(), form.substr(colon + 1));
             }
         }},
        {tr("Techniques"), [&] { drawTechniques(d, b); }},
        {tr("Compatible equipment"), [&] { drawEquipment(d, b.content); }},
        {tr("Pictures and model"), [&] { drawPictures(d, b.content); }},
        {tr("Texts"), [&] { drawTexts(d); }},
    };
    gTabsDrawn.clear();
    for (int i = 0; i < static_cast<int>(tabs.size()); i++) {
        gTabsDrawn.push_back(tabs[static_cast<size_t>(i)].label);
        const std::string id = std::string(tabs[static_cast<size_t>(i)].label) + "###parttab" + std::to_string(i);
        if (ImGui::BeginTabItem(id.c_str(), nullptr, S->wantTab == i ? ImGuiTabItemFlags_SetSelected : 0)) {
            S->tab = i;
            ImGui::Spacing();
            tabs[static_cast<size_t>(i)].body();
            ImGui::EndTabItem();
        }
    }
    S->wantTab = -1;
    ImGui::EndTabBar();
}

} // namespace

namespace {

std::string documentId(const std::string &source, const std::string &key, bool team) { return std::string(team ? "team:" : "partner:") + source + ":" + key; }

State *findDoc(const std::string &id) {
    for (const std::unique_ptr<State> &d : gDocs)
        if (d->id == id) return d.get();
    return nullptr;
}

bool unsaved(State &st) { return st.doc.isOpen() && (st.doc.changed() || (S = &st, formRecordsChanged()) || dnaPanelUnsaved(dnaPanelId(st.doc))); }

// Writes the partner and the forms' techniques edited in their tab, as the toolbar's Save does.
bool saveDocument(State &st) {
    S = &st;
    PartnerDoc &d = st.doc;
    std::string why;
    st.messageOk = !d.changed() || d.save(why);
    if (st.messageOk) st.messageOk = saveFormRecords(why); // the forms' techniques edited in their tab go with it
    if (st.messageOk) st.messageOk = dnaPanelSave(dnaPanelId(d), why); // and the framings of its DNA pairs
    st.message = st.messageOk ? trf("Saved %s", d.file().c_str()) : why;
    st.formsError.clear();
    st.cells.clear();
    st.sumDirty = true;
    if (st.messageOk) { // the index shows the new name
        st.change.mod = d.mod();
        st.change.key = d.key();
        st.change.open = 0;
        st.changeReady = true;
    }
    return st.messageOk;
}

void openPartner(State &st, const StageBrowser &b) {
    S = &st;
    if (st.doc.isOpen()) dnaPanelDrop(dnaPanelId(st.doc)); // Revert: the framings go back to the file's
    st.error.clear();
    st.message.clear();
    st.cells.clear();
    st.sumDirty = true;
    st.sumFixMsg.clear();
    st.selLink = -1;
    st.filter[0] = 0;
    std::string why;
    st.forms.clear();
    st.formsError.clear();
    if (!st.doc.open(st.wantSource, st.wantKey, st.wantTeam, &b.content, why)) st.error = why;
    st.open = true;
}

// Draws one document (S is its state). False when it closed.
bool drawDocument(const StageBrowser &b) {
    State &st = *S;
    PartnerDoc &d = st.doc;
    DocumentSpec spec;
    spec.workspace = Workspace::Characters;
    spec.id = st.id;
    spec.title = d.isOpen() ? std::string(d.isTeam() ? tr("Team") : tr("Partner")) + ": " + d.title() + (d.editable() ? "" : " (" + std::string(tr("original game")) + ")") : std::string(tr("Partner")) + ": " + st.wantKey;
    spec.dirty = unsaved(st);
    S = &st;
    if (d.isOpen() && d.savable()) {
        spec.save = [&st](std::string &) { return saveDocument(st); };
        spec.revert = [&st, &b]() { openPartner(st, b); };
    }
    const DocumentFrame frame = documentBegin(spec);
    if (frame == DocumentFrame::Closed) return false;
    if (frame != DocumentFrame::Shown) return true;
    S = &st;
    if (!d.isOpen()) {
        ImGui::TextColored(themeError(), "%s", st.error.c_str());
        documentEnd();
        return true;
    }
    documentToolbar(spec, st.message, st.messageOk);

    uiBadge(d.isTeam() ? tr("team") : tr("partner"), contentTypeColour(ContentType::Partner));
    ImGui::SameLine();
    ImGui::TextUnformatted(d.title().c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", d.key().c_str());
    if (!d.editable()) ImGui::TextWrapped("%s", d.originalNote().c_str());
    if (!st.error.empty()) ImGui::TextColored(themeError(), "%s", st.error.c_str());
    ImGui::BeginChild("##partbody", ImVec2(0, 0));
    if (d.isTeam()) {
        if (uiHeaderRow((std::string(tr("Members")) + "###partmembers").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawTeam(d, b.content);
    } else {
        drawPartnerTabs(d, b);
    }
    if (d.isTeam() && uiHeaderRow((std::string(tr("Texts")) + "###parttexts").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawTexts(d);
    drawVerdict(d);
    ImGui::EndChild();
    documentEnd();
    return true;
}

} // namespace

void partnerEditorRequest(const std::string &source, const std::string &key, bool team) {
    const std::string id = documentId(source, key, team);
    setWorkspace(Workspace::Characters);
    documentFocus(id);
    if (findDoc(id) != nullptr) return; // already open: its tab comes forward
    std::unique_ptr<State> st(new State());
    st->id = id;
    st->want = true;
    st->wantSource = source;
    st->wantKey = key;
    st->wantTeam = team;
    gDocs.push_back(std::move(st));
}

std::string partnerEditorId(const std::string &source, const std::string &key, bool team) { return documentId(source, key, team); }

bool partnerEditorFormSetTech(const std::string &mod, const std::string &form, int slot, const std::string &tech, const ContentIndex &ix, std::string &why) {
    S = &gShared;
    RecordDoc *r = formRecord(mod, form, ix, why);
    if (r == nullptr) return false;
    if (slot < 0 || slot >= r->refs()) {
        why = "the form has no such technique slot";
        return false;
    }
    return r->setRef(slot, tech, why);
}

bool partnerEditorFormsChanged() {
    S = &gShared;
    return formRecordsChanged();
}

bool partnerEditorSaveForms(std::string &why) {
    S = &gShared;
    return saveFormRecords(why);
}

bool partnerEditorIsOpen() { return !gDocs.empty() || gShared.wizOpen; }

std::vector<std::string> partnerEditorTabs() { return gTabsDrawn; }

void partnerEditorSelectForm(int index) { gFormWant = index; }

bool partnerEditorFormSelected(std::string &form) {
    if (!inspectorHasSelection() || ImGui::GetFrameCount() - gFormSel.frame > 2) return false;
    form = gFormSel.form;
    return true;
}

bool partnerEditorSelectLink(int index, const StageBrowser &b) {
    if (gDocs.empty() || !gDocs.back()->doc.isOpen() || index < 0 || index >= static_cast<int>(gDocs.back()->doc.evolutions().size())) return false;
    State &st = *gDocs.back();
    st.selLink = index;
    inspectLink(st.id, &b.content, trf("Link: %s", partnerFormTitle(b.content, st.doc.evolutions()[static_cast<size_t>(index)].digimon).c_str()));
    return true;
}

void partnerEditorShowTab(int tab) {
    if (!gDocs.empty()) gDocs.back()->wantTab = tab;
}

void partnerWizardPreset(const std::string &base, const std::string &name) {
    gShared.presetBase = base;
    gShared.presetName = name;
}

void partnerWizardRequest(const std::string &mod, int kind) {
    gShared.wizWant = true;
    gShared.wizMod = mod;
    gShared.wizKind = kind;
    gShared.wizShow = false;
}

void partnerWizardShow(const std::string &mod, int kind, const std::string &key, const std::string &team) {
    State &w = gShared;
    w.wizWant = true;
    w.wizShow = true;
    w.wizMod = mod;
    w.wizKind = kind;
    w.wizMade = true;
    w.wizPartner = key;
    w.wizEnemyKey = key;
    w.wizTeamKey = team;
}

void partnerEditorCloseFor(const std::string &mod, const std::string &key) {
    for (const std::unique_ptr<State> &d : gDocs)
        if (d->doc.isOpen() && d->doc.mod() == mod && d->doc.key() == key) d->forceClose = true;
}

bool partnerEditorTakeChange(PartnerChange &out) {
    if (gShared.changeReady) {
        gShared.changeReady = false;
        out = gShared.change;
        return true;
    }
    for (const std::unique_ptr<State> &d : gDocs)
        if (d->changeReady) {
            d->changeReady = false;
            out = d->change;
            return true;
        }
    return false;
}

void drawPartnerEditor(const StageBrowser &b) {
    S = &gShared;
    drawWizard(b);
    for (size_t i = 0; i < gDocs.size();) {
        State &st = *gDocs[i];
        S = &st;
        if (st.want) {
            st.want = false;
            openPartner(st, b);
        }
        const bool keep = !st.forceClose && drawDocument(b);
        S = &st;
        if (!keep) {
            documentForget(st.id);
            dnaPanelDrop(dnaPanelId(st.doc));
            st.doc.close();
            st.forms.clear();
            gDocs.erase(gDocs.begin() + static_cast<long>(i));
            continue;
        }
        i++;
    }
    S = &gShared;
}
