// The table editor's window; see table_editor.h.
#include "table_editor.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "inspector.h"
#include "stage_browser.h"
#include "documents.h"
#include "partner_editor.h"
#include "partner_model.h"
#include "table_labels.h"
#include "table_model.h"
#include "theme.h"
#include "ui_widgets.h"

namespace {

struct CellBuf {
    std::string text, err;
    bool active = false;
};

// One open table; every function below that says S-> works on the one being drawn (S is set while it is).
struct State {
    std::string id;     // the document's id (documents.h)
    TableDoc doc;
    bool want = true, open = false, pickRow = false; // want: opens the table in the next draw; pickRow: select wantRow
    std::string wantSource, wantTable, wantRow;
    std::string error;    // the table could not be opened
    std::string message;  // the last Save
    bool messageOk = true;
    int sel = -1;
    char search[96] = "";
    char addSearch[96] = "";
    bool onlyChanged = false;
    std::set<int> pinned; // rows added with "Add row..." that have no change yet
    std::map<std::pair<int, int>, CellBuf> cells;
    std::map<int, std::string> addText; // by field: the id typed in a list's "add" box
    std::map<int, std::string> addErr;
};

std::vector<std::unique_ptr<State>> gDocs; // the open tables, in the order they were opened
State *S = nullptr;

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string rowTitle(const TableDoc &d, int r) {
    const std::string l = d.label(r);
    return l.empty() ? trf("Row %s", d.key(r).c_str()) : l;
}

std::string listItemText(const TableDoc &d, int f, long long id) {
    const std::string n = d.itemName(f, id);
    return n.empty() ? std::to_string(id) : std::to_string(id) + " " + n;
}

State *findDoc(const std::string &id);

// The picked row, in the Inspector: what it is and whether this mod changes it (its fields are edited in the table's tab).
void inspectRow(const std::string &id) {
    State *st = findDoc(id);
    if (st == nullptr || !st->doc.isOpen() || st->sel < 0 || st->sel >= st->doc.rows()) return;
    const TableDoc &d = st->doc;
    const int r = st->sel;
    ImGui::TextColored(themeTextMuted(), "%s", trf("Table %s", d.table().c_str()).c_str());
    ImGui::TextUnformatted(d.key(r).c_str());
    if (!d.label(r).empty()) ImGui::TextUnformatted(d.label(r).c_str());
    if (d.rowEdited(r)) ImGui::TextColored(themeWarn(), "%s", tr("This mod changes this row."));
    else ImGui::TextColored(themeTextMuted(), "%s", d.editable() ? tr("This mod keeps this row as it is.") : tr("An original row of the game."));
    ImGui::TextColored(themeTextMuted(), "%s", tr("Its fields are in the table's tab."));
}

void selectRow(int r) {
    S->sel = r;
    S->cells.clear();
    S->addText.clear();
    S->addErr.clear();
    if (r >= 0 && S->doc.isOpen()) {
        const std::string id = S->id;
        inspectorSetSelection(rowTitle(S->doc, r), [id]() { inspectRow(id); }, [id]() { const State *st = findDoc(id); return st != nullptr && st->doc.isOpen() && st->sel >= 0; });
    }
}

bool shown(const TableDoc &d, int r) {
    if (S->onlyChanged && !d.rowEdited(r) && S->pinned.count(r) == 0 && r != S->sel) return false;
    const std::string q = lower(S->search);
    if (q.empty()) return true;
    return lower(d.key(r) + " " + d.label(r)).find(q) != std::string::npos;
}

void drawRows(const TableDoc &d) {
    std::vector<int> list;
    for (int r = 0; r < d.rows(); r++)
        if (shown(d, r)) list.push_back(r);
    if (list.empty()) {
        uiEmptyHint(ICON_GRID_2X2, d.editable() ? tr("No row to show. Use Add row... to start changing one.") : tr("No row matches."));
        return;
    }
    const ImGuiStyle &st = ImGui::GetStyle();
    const float pitch = ImGui::GetTextLineHeight() * 2 + st.ItemInnerSpacing.y + st.ItemSpacing.y;
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(list.size()), pitch);
    while (clip.Step()) {
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            const int r = list[i];
            ImGui::PushID(r);
            const std::string detail = trf("key %s", d.key(r).c_str()) + (d.rowEdited(r) ? ", " + std::string(tr("changed")) : "");
            const ImVec4 colour = d.rowEdited(r) ? themeWarn() : themeTextMuted();
            if (uiTwoLineRow("##row", ICON_GRID_2X2, &colour, rowTitle(d, r), detail, S->sel == r, d.label(r))) selectRow(r);
            ImGui::PopID();
        }
    }
}

// One scalar cell's input and validation.
void drawEditCell(TableDoc &d, int r, int f) {
    CellBuf &cb = S->cells[{r, f}];
    if (!cb.active && cb.err.empty()) cb.text = d.editText(r, f);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s", cb.text.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##edit", tr("original"), buf, sizeof buf, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const bool entered = ImGui::IsItemDeactivatedAfterEdit();
    cb.active = ImGui::IsItemActive();
    if (cb.text != buf) cb.text = buf;
    if (ImGui::IsItemHovered()) uiTooltipText(tr("A number replaces the value. *2 multiplies it, +5 and -5 add to it. =-3 replaces it with a negative number. Empty keeps the original."));
    if (entered) {
        std::string why;
        if (d.setCell(r, f, cb.text, why)) {
            cb.err.clear();
            cb.text = d.editText(r, f);
        } else {
            cb.err = why;
        }
    }
    if (!cb.err.empty()) ImGui::TextColored(themeError(), "%s", cb.err.c_str());
    else {
        const std::string p = d.problem(r, f);
        if (!p.empty()) ImGui::TextColored(themeError(), "%s", p.c_str());
    }
}

void drawScalars(TableDoc &d, int r) {
    bool any = false;
    for (int f = 0; f < d.fields(); f++) any = any || !d.field(f).list;
    if (!any) return;
    const ImGuiTableFlags flags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##cells", 5, flags)) return;
    ImGui::TableSetupColumn(tr("Field"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableSetupColumn(tr("Original value"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
    ImGui::TableSetupColumn(tr("Mod's change"), ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn(tr("Result"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
    ImGui::TableSetupColumn("##revert", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 1.2f);
    ImGui::TableHeadersRow();
    for (int f = 0; f < d.fields(); f++) {
        const TableField &fd = d.field(f);
        if (fd.list) continue;
        ImGui::PushID(f);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(fd.plain.c_str());
        if (ImGui::IsItemHovered()) uiTooltipText((fd.about + "\n\n" + tableNoteText(d.table(), fd.name, fd.note) + "\n(" + fd.name + ")").c_str());
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(themeTextMuted(), "%s", (fd.about + (fd.about.empty() ? "" : "  ") + trf("%lld to %lld", fd.min, fd.max)).c_str());
        ImGui::PopTextWrapPos();
        ImGui::TableSetColumnIndex(1);
        ImGui::AlignTextToFramePadding();
        {
            const std::string n = d.valueName(f, d.original(r, f));
            ImGui::Text("%lld", d.original(r, f));
            if (!n.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(themeTextMuted(), "%s", n.c_str());
            }
        }
        ImGui::TableSetColumnIndex(2);
        if (d.editable()) drawEditCell(d, r, f);
        else ImGui::TextColored(themeTextMuted(), "-");
        ImGui::TableSetColumnIndex(3);
        ImGui::AlignTextToFramePadding();
        const long long res = d.result(r, f);
        const bool differs = res != d.original(r, f);
        ImGui::TextColored(differs ? themeWarn() : themeText(), "%lld", res);
        if (!d.valueName(f, res).empty()) {
            ImGui::SameLine();
            ImGui::TextColored(themeTextMuted(), "%s", d.valueName(f, res).c_str());
        }
        if (differs && ImGui::IsItemHovered()) uiTooltipText(trf("The game uses %lld instead of %lld.", res, d.original(r, f)).c_str());
        ImGui::TableSetColumnIndex(4);
        if (d.editable() && d.edit(r, f).any()) {
            if (ImGui::Button((std::string(ICON_UNDO_2) + "###rv").c_str())) {
                d.revertCell(r, f);
                S->cells.erase({r, f});
            }
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Revert: the mod stops changing this value."));
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void drawListField(TableDoc &d, int r, int f) {
    const TableField &fd = d.field(f);
    ImGui::PushID(1000 + f);
    ImGui::Spacing();
    ImGui::TextUnformatted(fd.plain.c_str());
    if (ImGui::IsItemHovered()) uiTooltipText((fd.about + "\n\n" + tableNoteText(d.table(), fd.name, fd.note) + "\n(" + fd.name + ")").c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", trf("%lld to %lld, up to %d items", fd.min, fd.max, fd.listMax).c_str());
    if (!fd.about.empty()) ImGui::TextColored(themeTextMuted(), "%s", fd.about.c_str());
    std::string orig;
    for (long long id : d.originalList(r, f)) orig += (orig.empty() ? "" : ", ") + listItemText(d, f, id);
    ImGui::TextColored(themeTextMuted(), "%s", tr("Original value"));
    ImGui::SameLine();
    ImGui::TextWrapped("%s", orig.c_str());
    ImGui::TextColored(themeTextMuted(), "%s", tr("Result"));
    const CellEdit &edit = d.edit(r, f);
    const std::vector<long long> res = d.resultList(r, f);
    for (long long id : res) {
        const bool added = std::find(edit.add.begin(), edit.add.end(), id) != edit.add.end() || (edit.listSet && std::find(d.originalList(r, f).begin(), d.originalList(r, f).end(), id) == d.originalList(r, f).end());
        const std::string text = listItemText(d, f, id) + (d.editable() ? std::string("  ") + ICON_X : "");
        const std::string label = text + "##it" + std::to_string(id);
        uiSameLineIfFitsWidth(ImGui::CalcTextSize(text.c_str()).x + ImGui::GetStyle().FramePadding.x * 2);
        if (added) ImGui::PushStyleColor(ImGuiCol_Text, themeOk());
        const bool clicked = ImGui::Button(label.c_str());
        if (added) ImGui::PopStyleColor();
        if (clicked && d.editable()) {
            std::string why;
            if (!d.removeListItem(r, f, id, why)) S->addErr[f] = why;
            else S->addErr.erase(f);
        }
        if (ImGui::IsItemHovered() && d.editable()) uiTooltipText(tr("Click to remove this item from the list."));
    }
    // removed items, struck out, so the change is visible
    for (long long id : edit.remove) {
        uiSameLineIfFits(listItemText(d, f, id).c_str());
        ImGui::TextColored(themeError(), "%s", ("- " + listItemText(d, f, id)).c_str());
    }
    if (d.editable()) {
        std::string &text = S->addText[f];
        char buf[24];
        std::snprintf(buf, sizeof buf, "%s", text.c_str());
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
        const bool enter = ImGui::InputTextWithHint("##add", tr("id"), buf, sizeof buf, ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue);
        text = buf;
        ImGui::SameLine();
        const long long id = std::atoll(buf);
        if (!text.empty() && !d.itemName(f, id).empty()) {
            ImGui::TextColored(themeTextMuted(), "%s", d.itemName(f, id).c_str());
            ImGui::SameLine();
        }
        if ((ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add item") + "###additem").c_str()) || enter) && !text.empty()) {
            std::string why;
            if (d.addListItem(r, f, id, why)) {
                text.clear();
                S->addErr.erase(f);
            } else {
                S->addErr[f] = why;
            }
        }
        if (edit.any()) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_UNDO_2 " ") + tr("Revert list") + "###revlist").c_str())) {
                d.revertCell(r, f);
                S->addErr.erase(f);
            }
        }
        if (S->addErr.count(f)) ImGui::TextColored(themeError(), "%s", S->addErr[f].c_str());
        else {
            const std::string p = d.problem(r, f);
            if (!p.empty()) ImGui::TextColored(themeError(), "%s", p.c_str());
        }
    }
    ImGui::PopID();
}

void drawRowDetail(TableDoc &d) {
    if (S->sel < 0 || S->sel >= d.rows()) {
        uiEmptyHint(ICON_GRID_2X2, tr("Pick a row on the left."));
        return;
    }
    const int r = S->sel;
    ImGui::TextUnformatted(rowTitle(d, r).c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", trf("key %s", d.key(r).c_str()).c_str());
    if (d.editable() && d.rowEdited(r)) {
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_UNDO_2 " ") + tr("Revert row") + "###revrow").c_str())) {
            d.revertRow(r);
            S->cells.clear();
        }
    }
    if (d.table() == "evolutions") { // the partner's own form edits the same rows with names and an order
        const std::string folder = partnerFolderOfId(std::atoi(d.key(r).c_str()) / 100);
        ImGui::BeginDisabled(folder.empty() || d.changed());
        const std::string partner = d.label(r).substr(0, d.label(r).find(','));
        if (ImGui::Button((std::string(ICON_USER "  ") + trf("Edit in %s's form", partner.c_str()) + "###evopartner").c_str())) partnerEditorRequest("", folder, false);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(d.changed() ? tr("Save this table first.") : tr("Opens the partner's form: its 44 entries with forms and stats by name, in the order the game checks them. It saves the same table patch."));
    }
    ImGui::Spacing();
    drawScalars(d, r);
    for (int f = 0; f < d.fields(); f++)
        if (d.field(f).list) drawListField(d, r, f);
}

void drawAddRow(TableDoc &d) {
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add row...") + "###addrow").c_str())) ImGui::OpenPopup("##addrowpop");
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Pick a row of the game's table to start changing it in this mod."));
    if (!ImGui::BeginPopup("##addrowpop")) return;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20);
    ImGui::InputTextWithHint("##addsearch", tr("Search by name or key"), S->addSearch, sizeof S->addSearch);
    ImGui::BeginChild("##addlist", ImVec2(ImGui::GetFontSize() * 20, ImGui::GetTextLineHeightWithSpacing() * 12));
    const std::string q = lower(S->addSearch);
    for (int r = 0; r < d.rows(); r++) {
        if (!q.empty() && lower(d.key(r) + " " + d.label(r)).find(q) == std::string::npos) continue;
        const std::string line = d.key(r) + (d.label(r).empty() ? "" : "  " + d.label(r));
        if (ImGui::Selectable((line + "##a" + std::to_string(r)).c_str())) {
            S->pinned.insert(r);
            S->search[0] = 0;
            selectRow(r);
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}

} // namespace

namespace {

std::string documentId(const std::string &source, const std::string &table) { return "table:" + source + ":" + table; }

State *findDoc(const std::string &id) {
    for (const std::unique_ptr<State> &d : gDocs)
        if (d->id == id) return d.get();
    return nullptr;
}

bool saveDocument(State &st) {
    std::string why;
    st.messageOk = st.doc.save(why);
    st.message = st.messageOk ? trf("Saved %s", st.doc.file().c_str()) : why;
    return st.messageOk;
}

void openTable(State &st, const StageBrowser &b) {
    S = &st;
    st.error.clear();
    st.message.clear();
    st.pinned.clear();
    st.search[0] = 0;
    selectRow(-1);
    std::string why;
    if (!st.doc.open(st.wantSource, st.wantTable, &b.content, why)) st.error = why;
    else {
        st.onlyChanged = st.doc.editable() && st.doc.editedRows() > 0;
        if (!st.wantRow.empty()) selectRow(st.doc.rowOfKey(st.wantRow));
        else if (st.onlyChanged) {
            for (int r = 0; r < st.doc.rows() && st.sel < 0; r++)
                if (st.doc.rowEdited(r)) selectRow(r);
        }
    }
    st.open = true;
}

// Draws one document (S is its state). False when it closed.
bool drawDocument(const StageBrowser &b) {
    State &st = *S;
    TableDoc &d = st.doc;
    const float em = ImGui::GetFontSize();
    DocumentSpec spec;
    spec.workspace = Workspace::Data;
    spec.id = st.id;
    spec.title = d.isOpen() ? std::string(tr("Table")) + ": " + d.table() + (d.editable() ? " - " + d.mod() : " (" + std::string(tr("original game")) + ")") : std::string(tr("Table")) + ": " + st.wantTable;
    spec.dirty = d.isOpen() && d.changed();
    if (d.isOpen() && d.editable()) {
        spec.save = [&st](std::string &) { return saveDocument(st); };
        spec.revert = [&st, &b]() { openTable(st, b); };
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
    documentToolbar(spec, st.message, st.messageOk, d.editable() ? std::function<void()>([&]() {
        if (spec.save) ImGui::SameLine();
        ImGui::BeginDisabled(d.editedRows() == 0 && d.extraRows() == 0);
        if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Revert table") + "###trevert").c_str())) {
            d.revertAll();
            st.cells.clear();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Removes every change of this mod to the table (nothing is written until you Save)."));
        ImGui::EndDisabled();
    })
                                                         : std::function<void()>());
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    if (!d.whenNote().empty()) {
        {
            const std::string shortWhen = tableWhenShort(d.whenNote());
            ImGui::TextWrapped("%s", (shortWhen == d.whenNote() ? d.whenNoteText() : shortWhen).c_str());
        }
        if (!d.keyNote().empty()) {
            ImGui::SameLine();
            uiHelpMarker((d.keyNoteText() + "\n\n" + d.whenNoteText()).c_str());
        }
    } else if (!d.keyNote().empty()) {
        uiHelpMarker(d.keyNoteText().c_str());
    }
    ImGui::PopStyleColor();
    if (!d.editable()) ImGui::TextWrapped("%s", tr("This is the original game's table: read-only. To change it, make a patch of it in a mod (the mod's Tables > New...)."));
    else {
        const std::string others = d.otherMods();
        if (!others.empty()) ImGui::TextColored(themeInfo(), "%s", trf("Also changed by: %s. The result already includes them.", others.c_str()).c_str());
        if (d.extraRows() > 0) ImGui::TextColored(themeTextMuted(), "%s", trf("Rows of this file kept as they are (all rows, new encounters...): %d.", d.extraRows()).c_str());
    }
    ImGui::SetNextItemWidth(em * 14);
    ImGui::InputTextWithHint("##rowsearch", tr("Search by name or key"), st.search, sizeof st.search);
    if (d.editable()) {
        ImGui::SameLine();
        ImGui::Checkbox(trId("Only rows this mod changes"), &st.onlyChanged);
        ImGui::SameLine();
        drawAddRow(d);
    }
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", trf("%d rows, %d changed", d.rows(), d.editedRows()).c_str());
    ImGui::BeginChild("##rowlist", ImVec2(em * 18, 0), ImGuiChildFlags_Borders);
    drawRows(d);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##rowdetail", ImVec2(0, 0));
    drawRowDetail(d);
    ImGui::EndChild();
    documentEnd();
    return true;
}

} // namespace

void tableEditorRequest(const std::string &source, const std::string &table, const std::string &rowKey) {
    const std::string id = documentId(source, table);
    setWorkspace(Workspace::Data);
    documentFocus(id);
    if (State *open = findDoc(id)) { // already open: its tab comes forward (and the row is picked)
        if (!rowKey.empty()) {
            open->wantRow = rowKey;
            open->pickRow = true;
        }
        return;
    }
    std::unique_ptr<State> st(new State());
    st->id = id;
    st->wantSource = source;
    st->wantTable = table;
    st->wantRow = rowKey;
    gDocs.push_back(std::move(st));
}

std::string tableEditorId(const std::string &source, const std::string &table) { return documentId(source, table); }

bool tableEditorIsOpen() { return !gDocs.empty(); }

void drawTableEditor(const StageBrowser &b) {
    S = nullptr;
    for (size_t i = 0; i < gDocs.size();) {
        State &st = *gDocs[i];
        S = &st;
        if (st.want) {
            st.want = false;
            openTable(st, b);
        }
        if (st.pickRow) {
            st.pickRow = false;
            if (st.doc.isOpen()) selectRow(st.doc.rowOfKey(st.wantRow));
        }
        const bool keep = drawDocument(b);
        if (!keep) {
            documentForget(st.id);
            st.doc.close();
            gDocs.erase(gDocs.begin() + static_cast<long>(i));
            continue;
        }
        i++;
    }
    S = nullptr;
}
