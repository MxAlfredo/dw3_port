// The item and technique forms' windows; see record_editor.h.
#include "record_editor.h"
#include "tech_doc.h"
#include "tech_fit_ui.h"
#include "card_steps.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <sstream>

#include "content_delete.h"
#include "documents.h"
#include "inspector.h"
#include "file_dialog.h"
#include "card_face.h"
#include "i18n.h"
#include "lab_view.h"
#include "icons.h"
#include "item_groups.h"
#include "mechanics.h"
#include "imgui.h"
#include "model_ui.h"
#include "previews.h"
#include "records_model.h"
#include "stage_browser.h"
#include "table_editor.h"
#include "theme.h"
#include "thumbs.h"
#include "ui_widgets.h"

namespace {

struct CellBuf {
    std::string text, err;
    bool active = false;
};

// One open document: a record of an item, technique, card or Digimon. Every function below that says S-> works on the document being drawn (S is set while it is).
struct State {
    std::string id;     // the document's id (documents.h)
    RecordDoc doc;
    bool want = true, open = false, forceClose = false; // want: opens `doc` in the next draw. forceClose (W36a): what it edits was deleted
    std::string wantSource, wantKey;
    ContentType wantType = ContentType::Item;
    std::string error, message;
    bool messageOk = true;
    std::map<int, CellBuf> cells;
    char baseSearch[96] = "";
    // the card face import
    std::string facePath, faceError, faceMessage;
    bool faceMessageOk = true;
    FaceSource faceSrc;
    CardFace faceReduced;
    bool faceHave = false;
    unsigned srcTex = 0, redTex = 0, modTex = 0;
    std::string modTexStamp;
    int faceRev = 0; // counts the face.png writes, so the mod's picture is read again
    std::string preloadFace; // a picture to load into the import area once the form is open (the screenshots)
    std::string jumpTable, jumpRow; // "Edit in table": close the form, then open this table
    std::string jumpSource;         // the mod whose table that is ("" = the game's), when it is not the form's own
};

// The "New ..." dialog (a small wizard: it stays modal).
struct NewState {
    bool newWant = false, newOpen = false, newKeyEdited = false;
    std::string newMod;
    ContentType newType = ContentType::Item;
    int newBase = 0;
    char newSearch[96] = "";
    char newKey[64] = "";
    std::string newErr;
    RecordNewPick pick;
    bool pickReady = false;
};

NewState N;
std::vector<std::unique_ptr<State>> gDocs; // the open documents, in the order they were opened
State *S = nullptr;

// The searchable list of the originals with their names; true when one was clicked (its number in `picked`).
// W31a: a list row says the name first; the number shows only when two rows of the list would otherwise read the same (the search still finds numbers).
std::string baseLine(const RecordBase &b, const std::vector<RecordBase> &list) {
    int same = 0;
    for (const RecordBase &o : list) same += o.title == b.title ? 1 : 0;
    return b.title + (b.detail.empty() ? "" : "  (" + b.detail + ")") + (same > 1 ? "  [" + std::to_string(b.id) + "]" : "");
}

bool drawBaseList(const ContentIndex &ix, ContentType type, char *search, size_t searchCap, int selected, int &picked, float height) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##basesearch", (std::string(ICON_SEARCH "  ") + tr("Search by name or number")).c_str(), search, searchCap);
    const std::vector<RecordBase> list = recordBaseChoices(ix, type, search);
    bool clicked = false;
    ImGui::BeginChild("##baselist", ImVec2(0, height), ImGuiChildFlags_Borders);
    if (list.empty()) uiEmptyHint(ICON_SEARCH, tr("Nothing matches. Try another word."));
    auto row = [&](const RecordBase &b) {
        const std::string line = baseLine(b, list);
        if (ImGui::Selectable((line + "##b" + std::to_string(b.id)).c_str(), b.id == selected)) {
            picked = b.id;
            clicked = true;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(trf("Number %d", b.id).c_str());
    };
    if (type == ContentType::Item) { // W14a: the game's own groups, collapsible, with the type under each (a search opens the groups that match)
        const bool searching = search[0] != '\0';
        for (int top = 0; top < kItemTops; top++) {
            std::map<int, std::vector<const RecordBase *>> byType;
            size_t n = 0;
            for (const RecordBase &b : list)
                if (b.top == top) {
                    byType[itemTopHasTypes(top) ? b.type : 0].push_back(&b);
                    n++;
                }
            if (n == 0) continue;
            ImGui::PushID(top);
            if (searching) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            if (uiHeaderRow((std::string(itemTopLabel(top)) + "  (" + std::to_string(n) + ")###top").c_str())) {
                for (const auto &kv : byType) {
                    if (itemTopHasTypes(top)) {
                        ImGui::PushID(kv.first);
                        if (searching) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                        if (ImGui::TreeNodeEx((itemTypeLabel(top, kv.first) + "  (" + std::to_string(kv.second.size()) + ")###type").c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
                            for (const RecordBase *b : kv.second) row(*b);
                            ImGui::TreePop();
                        }
                        ImGui::PopID();
                    } else {
                        for (const RecordBase *b : kv.second) row(*b);
                    }
                }
            }
            ImGui::PopID();
        }
    } else if (type == ContentType::Tech) { // S19: the techniques, then the attacks the game names "a" (its battle menu's Attack)
        const bool searching = search[0] != '\0';
        for (int attack = 0; attack < 2; attack++) {
            size_t n = 0;
            for (const RecordBase &b : list) n += b.attack == (attack != 0);
            if (n == 0) continue;
            ImGui::PushID(attack);
            if (searching || attack == 0) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            if (searching) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            if (uiHeaderRow(((attack != 0 ? std::string(tr("Attacks")) : std::string(tr("Techniques"))) + "  (" + std::to_string(n) + ")###techpart").c_str()))
                for (const RecordBase &b : list)
                    if (b.attack == (attack != 0)) row(b);
            ImGui::PopID();
        }
    } else {
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(list.size()), ImGui::GetTextLineHeightWithSpacing());
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) row(list[static_cast<size_t>(i)]);
    }
    ImGui::EndChild();
    return clicked;
}

const char *typeNoun(ContentType t) { return t == ContentType::Item ? tr("item") : t == ContentType::Tech ? tr("technique") : t == ContentType::Digimon ? tr("Digimon") : tr("card"); }

// ---- the editor ----

// A field's value in words when the field has names ("Fire"), else the number.
std::string valueText(const RecordDoc &d, int f, long v) {
    const std::string name = recordValueName(d.type(), d.field(f).name, v);
    return name.empty() ? std::to_string(v) : name;
}

// A field whose values have names: a list of the allowed ones by name (the original's kept when none is picked).
void drawNamedCell(RecordDoc &d, int f) {
    const RecordField &fd = d.field(f);
    const std::string current = d.editText(f);
    const std::string shown = current.empty() ? std::string(tr("original")) : valueText(d, f, std::atol(current.c_str()));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##named", shown.c_str())) {
        if (ImGui::Selectable((std::string(tr("original")) + "##orig").c_str(), current.empty())) {
            std::string why;
            d.setField(f, "", why);
        }
        for (long v : fd.allowed) {
            if (ImGui::Selectable((valueText(d, f, v) + "##v" + std::to_string(v)).c_str(), !current.empty() && std::atol(current.c_str()) == v)) {
                std::string why;
                if (!d.setField(f, std::to_string(v), why)) S->error = why;
            }
        }
        ImGui::EndCombo();
    }
}

void drawEditCell(RecordDoc &d, int f) {
    if (d.field(f).fromOriginals && recordFieldHasNames(d.type(), d.field(f).name)) {
        drawNamedCell(d, f);
        return;
    }
    CellBuf &cb = S->cells[f];
    if (!cb.active && cb.err.empty()) cb.text = d.editText(f);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%s", cb.text.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##edit", tr("original"), buf, sizeof buf, ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const bool entered = ImGui::IsItemDeactivatedAfterEdit();
    cb.active = ImGui::IsItemActive();
    if (cb.text != buf) cb.text = buf;
    if (ImGui::IsItemHovered()) {
        const RecordField &fd = d.field(f);
        std::string tip = tr("A whole number replaces the value. Empty keeps the original.");
        if (fd.fromOriginals) {
            tip += "\n" + std::string(tr("Allowed values:")) + " ";
            for (size_t i = 0; i < fd.allowed.size(); i++) tip += (i ? ", " : "") + std::to_string(fd.allowed[i]);
        }
        uiTooltipText(tip.c_str());
    }
    if (entered) {
        std::string why;
        if (d.setField(f, cb.text, why)) {
            cb.err.clear();
            cb.text = d.editText(f);
        } else {
            cb.err = why;
        }
    }
    if (!cb.err.empty()) ImGui::TextColored(themeError(), "%s", cb.err.c_str());
}

void drawValues(RecordDoc &d) {
    if (d.fields() == 0) return;
    const ImGuiTableFlags flags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##values", 5, flags)) return;
    ImGui::TableSetupColumn(tr("Field"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableSetupColumn(d.editable() ? tr("Original (the base's)") : tr("Value"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
    ImGui::TableSetupColumn(tr("Mod's value"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn(tr("Result"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
    ImGui::TableSetupColumn("##revert", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 1.2f);
    ImGui::TableHeadersRow();
    for (int f = 0; f < d.fields(); f++) {
        const RecordField &fd = d.field(f);
        ImGui::PushID(f);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(fd.plain.c_str());
        if (ImGui::IsItemHovered()) uiTooltipText((fd.note + "\n(" + fd.name + ")").c_str());
        ImGui::SameLine();
        if (recordFieldHasNames(d.type(), fd.name)) {
            // picked by name: nothing to say beside the field
        } else if (fd.fromOriginals) ImGui::TextColored(themeTextMuted(), "%s", tr("(from a list)"));
        else ImGui::TextColored(themeTextMuted(), "%s", trf("%ld to %ld", fd.lo, fd.hi).c_str());
        ImGui::TableSetColumnIndex(1);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(valueText(d, f, d.original(f)).c_str());
        ImGui::TableSetColumnIndex(2);
        if (d.editable()) drawEditCell(d, f);
        else ImGui::TextColored(themeTextMuted(), "-");
        ImGui::TableSetColumnIndex(3);
        ImGui::AlignTextToFramePadding();
        const long res = d.result(f);
        const bool differs = res != d.original(f);
        ImGui::TextColored(differs ? themeWarn() : themeText(), "%s", valueText(d, f, res).c_str());
        if (differs && ImGui::IsItemHovered()) uiTooltipText(trf("The game uses %s instead of %s.", valueText(d, f, res).c_str(), valueText(d, f, d.original(f)).c_str()).c_str());
        ImGui::TableSetColumnIndex(4);
        if (d.editable() && d.hasChange(f)) {
            if (ImGui::Button((std::string(ICON_UNDO_2) + "###rv").c_str())) {
                d.revertField(f);
                S->cells.erase(f);
            }
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Revert: the mod stops changing this value."));
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void drawLanguage(RecordDoc &d, int lang) {
    ImGui::PushID(lang);
    ImGui::TextUnformatted(recordLangLabel(lang).c_str());
    if (lang == 0 && d.editable()) {
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", tr("(required)"));
    }
    const float labelW = ImGui::GetFontSize() * 7;
    for (int kind = 0; kind < 2; kind++) {
        ImGui::PushID(kind);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(themeTextMuted(), "%s", kind == 0 ? tr("Name") : tr("Description"));
        ImGui::SameLine(labelW);
        char buf[512];
        std::snprintf(buf, sizeof buf, "%s", d.text(kind, lang).c_str());
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGuiInputTextFlags fl = d.editable() ? 0 : ImGuiInputTextFlags_ReadOnly;
        if (ImGui::InputTextWithHint("##text", d.editable() && lang != 0 ? tr("empty: the game uses the language before it (es-419, then spa, then eng)") : "", buf, sizeof buf, fl)) d.setText(kind, lang, buf);
        if (kind == 0 && d.type() == ContentType::Tech && ImGui::IsItemHovered()) uiTooltipText(tr("A technique's name stays in English in every language, like the original techniques' names; leave the other languages empty."));
        const std::string orig = d.editable() ? d.originalText(kind, lang) : "";
        if (!orig.empty() && orig.size() >= 2) {
            ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("Original (the base's):")) + " " + orig).c_str());
        }
        if (kind == 0 && d.isDigimon() && !d.text(0, lang).empty()) {
            const int px = d.nameWidthPx(lang);
            if (px >= 0) ImGui::TextColored(themeTextMuted(), "%s", trf("%d px wide. The game's name file for Digimon is not reflowed and no box width is proven for it.", px).c_str());
            else ImGui::TextColored(themeWarn(), "%s", tr("This text has a character the game's font does not have."));
        }
        if (kind == 1 && !d.isDigimon() && !d.text(1, lang).empty()) {
            const RecordFit fit = d.fit(lang);
            if (fit.checked && fit.px >= 0) {
                const float frac = fit.budget > 0 ? static_cast<float>(fit.px) / static_cast<float>(fit.budget) : 0;
                char overlay[48];
                std::snprintf(overlay, sizeof overlay, "%d / %d px", fit.px, fit.budget);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, fit.fits ? themeOk() : themeError());
                ImGui::ProgressBar(std::min(frac, 1.0f), ImVec2(ImGui::GetFontSize() * 12, 0), overlay);
                ImGui::PopStyleColor();
                ImGui::SameLine();
                if (fit.fits) ImGui::TextColored(themeOk(), "%s", tr("fits the box"));
                else ImGui::TextColored(themeError(), "%s", tr("wider than the box"));
                if (ImGui::IsItemHovered()) uiTooltipText(tr("The description box is one line and cannot be split: the game cuts a longer text at a word and adds ... .\nShorten the text to see it whole."));
                if (!fit.fits) ImGui::TextColored(themeWarn(), "%s", (std::string(tr("The game shows:")) + " " + fit.shown).c_str());
            } else if (fit.px < 0) {
                ImGui::TextColored(themeWarn(), "%s", tr("This text has a character the game's font does not have."));
            }
        }
        ImGui::PopID();
    }
    ImGui::Spacing();
    ImGui::PopID();
}

void drawTexts(RecordDoc &d) {
    for (int lang = 0; lang < 3; lang++) drawLanguage(d, lang);
    bool otherHas = false;
    for (int lang = 3; lang < kRecordLangs; lang++) otherHas = otherHas || !d.text(0, lang).empty() || !d.text(1, lang).empty();
    if (otherHas) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    if (uiHeaderRow((std::string(tr("Other languages")) + " (fra, ita, ger)###otherlangs").c_str()))
        for (int lang = 3; lang < kRecordLangs; lang++) drawLanguage(d, lang);
}

// L162: every field below is editable; where the unchanged ones come from is a note, and changing it is a small button with a warning.
void drawBasePicker(RecordDoc &d, const StageBrowser &b) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", trf("Based on: %s", d.baseName().c_str()).c_str());
    if (ImGui::IsItemHovered()) uiTooltipText(trf("The values you have not changed come from this original (number %d).", d.baseId()).c_str());
    if (!d.editable() || d.changesOriginal()) return;
    ImGui::SameLine();
    if (ImGui::SmallButton((std::string(tr("Change base...")) + "###basebtn").c_str())) ImGui::OpenPopup("##basepop");
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The original this one started as: it supplies its type, its menus and every value you have not changed."));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX)); // the list inside fills the popup's width: without a minimum the first frame opens it narrow
    if (ImGui::BeginPopup("##basepop")) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26);
        ImGui::TextColored(themeWarn(), "%s", tr("The values you have not changed will take the new origin's. The ones you changed stay as they are."));
        ImGui::PopTextWrapPos();
        int picked = 0;
        ImGui::PushItemWidth(ImGui::GetFontSize() * 26);
        if (drawBaseList(b.content, d.type(), S->baseSearch, sizeof S->baseSearch, d.baseId(), picked, ImGui::GetTextLineHeightWithSpacing() * 14)) {
            std::string why;
            if (d.setBase(picked, why)) {
                S->cells.clear();
                ImGui::CloseCurrentPopup();
            } else {
                S->error = why;
            }
        }
        ImGui::PopItemWidth();
        ImGui::EndPopup();
    }
}

void drawVerdict(const RecordDoc &d) {
    if (!d.editable()) return;
    if (d.checked()) {
        if (d.loaded() && d.problems().empty()) ImGui::TextColored(themeOk(), "%s", tr("The game's own loader accepted this record."));
        else if (d.loaded()) ImGui::TextColored(themeWarn(), "%s", tr("The game loaded this record, but its loader logged:"));
        else ImGui::TextColored(themeError(), "%s", tr("The game's loader did not take this record:"));
    }
    if (d.isDigimon() && d.checked() && !d.discNote().empty()) ImGui::TextColored(themeWarn(), "%s", d.discNote().c_str());
    for (const std::string &p : d.problems()) ImGui::TextColored(themeError(), "%s", p.c_str());
    for (const std::string &p : d.textProblems()) ImGui::TextColored(themeWarn(), "%s", p.c_str());
}

// ---- cards: the effect, the face and the table rows ----

void drawCardEffect(RecordDoc &d) {
    ImGui::TextColored(themeTextMuted(), "%s", tr("An option card's effect also has a copy-from card and a script (steps of the game's card battle). Digimon cards have none."));
    const float labelW = ImGui::GetFontSize() * 11;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Effect copied from card"));
    if (ImGui::IsItemHovered()) uiTooltipText(tr("An original option card (1 to 60) whose whole effect this card starts with; the effect fields above and the script then override it."));
    ImGui::SameLine(labelW * 1.4f);
    static std::string likeText, likeErr;
    static std::string likeFor;
    if (likeFor != d.key()) {
        likeFor = d.key();
        likeText = d.like() > 0 ? std::to_string(d.like()) : "";
        likeErr.clear();
    }
    char buf[16];
    std::snprintf(buf, sizeof buf, "%s", likeText.c_str());
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
    ImGui::BeginDisabled(!d.editable());
    if (ImGui::InputTextWithHint("##like", tr("none"), buf, sizeof buf, ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
        likeText = buf;
        std::string why;
        if (d.setLike(likeText, why)) likeErr.clear();
        else likeErr = why;
    } else {
        likeText = buf;
    }
    ImGui::EndDisabled();
    if (!likeErr.empty()) ImGui::TextColored(themeError(), "%s", likeErr.c_str());
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Effect script (steps)"));
    ImGui::SameLine(labelW * 1.4f);
    static std::string scriptText, scriptErr, scriptFor;
    if (scriptFor != d.key()) {
        scriptFor = d.key();
        scriptText = d.scriptText();
        scriptErr.clear();
    }
    char sb[256];
    std::snprintf(sb, sizeof sb, "%s", scriptText.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::BeginDisabled(!d.editable());
    if (ImGui::InputTextWithHint("##script", d.originalScriptText().empty() ? tr("none") : d.originalScriptText().c_str(), sb, sizeof sb, ImGuiInputTextFlags_EnterReturnsTrue)) {
        scriptText = sb;
        std::string why;
        if (d.setScript(scriptText, why)) scriptErr.clear();
        else scriptErr = why;
    } else {
        scriptText = sb;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Numbers 1 to 174, at most 39, separated by commas. Empty keeps the base's script (shown grey). Press Enter."));
    if (!scriptErr.empty()) ImGui::TextColored(themeError(), "%s", scriptErr.c_str());
    ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("The game uses:")) + " " + (d.resultScriptText().empty() ? std::string(tr("no script")) : d.resultScriptText())).c_str());
    if (!d.resultScriptText().empty()) { // each step by name (card_steps.h); the colours the steps use stay numbers: the game's code names none
        const std::string names = cardScriptNames(d.resultScriptText());
        ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
        ImGui::TextUnformatted(names.c_str());
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Each step of the script and what the game's card battle does for it. The colours some steps use are shown as \"colour N\": nothing in the game's code names them, so the Studio does not guess."));
    }
}

void freeFace() {
    cardFaceFreeTexture(S->srcTex);
    cardFaceFreeTexture(S->redTex);
    cardFaceFreeTexture(S->modTex);
    S->modTexStamp.clear();
    S->faceHave = false;
    S->facePath.clear();
    S->faceError.clear();
    S->faceMessage.clear();
}

void loadFaceFile(const std::string &path) {
    S->facePath = path;
    S->faceMessage.clear();
    S->faceHave = false;
    if (!cardFaceLoadFile(S->facePath, S->faceSrc, S->faceError)) return;
    if (!cardFaceReduce(S->faceSrc, S->faceReduced, S->faceError)) return;
    S->faceError.clear();
    S->faceHave = true;
    S->srcTex = cardFaceTexture(S->srcTex, S->faceSrc.rgba.data(), S->faceSrc.w, S->faceSrc.h);
    const std::vector<uint8_t> rgba = cardFaceRgba(S->faceReduced);
    S->redTex = cardFaceTexture(S->redTex, rgba.data(), kCardFaceSize, kCardFaceSize);
}

void pickFace() {
    FileDialogRequest req;
    req.title = tr("Choose a picture for the card");
    req.patterns = {"*.png"};
    req.description = tr("PNG picture (.png)");
    fileDialogOpen(req, [](const std::string &path) { loadFaceFile(path); });
}

void drawFacePic(const char *caption, unsigned tex, int w, int h, float box) {
    ImGui::BeginGroup();
    ImGui::TextColored(themeTextMuted(), "%s", caption);
    const float k = std::min(box / static_cast<float>(std::max(w, 1)), box / static_cast<float>(std::max(h, 1)));
    const ImVec2 size(static_cast<float>(w) * k, static_cast<float>(h) * k);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + box, at.y + box), ImGui::GetColorU32(ImGuiCol_FrameBg));
    if (tex != 0) {
        ImGui::SetCursorScreenPos(ImVec2(at.x + (box - size.x) * 0.5f, at.y + (box - size.y) * 0.5f));
        ImGui::Image(static_cast<ImTextureID>(tex), size);
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + box + ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(box, 0));
    ImGui::EndGroup();
}

void drawFace(RecordDoc &d) {
    const float box = ImGui::GetFontSize() * 9;
    // the base's picture (a file of the exported data) and the mod's own, when it has one (reloaded when the file changes)
    const Thumb *orig = thumbGet(d.originalFacePath());
    const std::string stamp = d.hasFace() ? d.facePath() + "|" + std::to_string(S->faceRev) : "";
    if (stamp != S->modTexStamp) {
        S->modTexStamp = stamp;
        FaceSource fs;
        std::string why;
        if (!stamp.empty() && cardFaceLoadFile(d.facePath(), fs, why)) S->modTex = cardFaceTexture(S->modTex, fs.rgba.data(), fs.w, fs.h);
        else cardFaceFreeTexture(S->modTex);
    }
    drawFacePic(d.editable() ? tr("Original (the base's)") : tr("Original"), orig != nullptr ? orig->tex : 0, 32, 32, box);
    if (d.editable()) {
        ImGui::SameLine();
        drawFacePic(d.hasFace() ? tr("This card's face (in the mod)") : tr("This card's face: the base's"), S->modTex, 32, 32, box);
        ImGui::SameLine();
        drawFacePic(tr("Picture to import"), S->srcTex, std::max(S->faceSrc.w, 1), std::max(S->faceSrc.h, 1), box);
        ImGui::SameLine();
        drawFacePic(tr("Reduced: what the game will use"), S->redTex, 32, 32, box);
    }
    if (!d.editable()) return;
    if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + tr("Choose a picture...") + "###facepick").c_str())) pickFace();
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Any PNG. The Studio cuts it to a centred square, shrinks it to 32x32 and keeps at most 256 colours of the 15-bit palette the game has."));
    if (S->faceHave) {
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Use this face") + "###faceuse").c_str())) {
            std::string why;
            S->faceMessageOk = d.saveFace(S->faceReduced, why);
            S->faceRev++;
            S->faceMessage = S->faceMessageOk ? (d.faceAccepted() ? tr("Saved face.png; the game's loader read this picture.") : tr("Saved face.png, but the loader did not take it (see below).")) : why;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Writes the reduced picture as cards/<key>/face.png and runs the game's loader on it."));
        const CardFace &f = S->faceReduced;
        std::string line = trf("%dx%d", f.srcW, f.srcH);
        if (f.cropped) line += ", " + std::string(tr("cut to a square"));
        if (f.resized) line += ", " + std::string(tr("resized to 32x32"));
        line += ", " + trf("%d colours", f.colors);
        if (f.sourceColors > kCardFaceColors) line += " " + trf("(cut from %d)", f.sourceColors);
        if (f.transparent) line += ", " + std::string(tr("with transparency"));
        ImGui::TextColored(themeTextMuted(), "%s", line.c_str());
    }
    if (!S->faceError.empty()) ImGui::TextColored(themeError(), "%s", S->faceError.c_str());
    if (!S->faceMessage.empty()) ImGui::TextColored(S->faceMessageOk && d.faceAccepted() ? themeOk() : themeWarn(), "%s", S->faceMessage.c_str());
    else if (d.hasFace() && d.checked()) ImGui::TextColored(d.faceAccepted() ? themeOk() : themeWarn(), "%s", d.faceAccepted() ? tr("The game's loader read this card's face.png.") : tr("The loader did not take this card's face.png."));
}

void drawCardTables(RecordDoc &d) {
    ImGui::TextWrapped("%s", tr("What this card costs is its price above. Where it is sold and drawn lives in the game's tables; the rows of this mod that name this card are listed here (edit them in the table)."));
    const std::vector<RecordDoc::TableRef> refs = d.tableRefs();
    if (refs.empty()) ImGui::TextColored(themeTextMuted(), "%s", tr("No table row of this mod names this card yet: it is not sold in a shop or put in a pack."));
    for (size_t i = 0; i < refs.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::AlignTextToFramePadding();
        ImGui::BulletText("%s", trf("%s, row %s", refs[i].table.c_str(), refs[i].row.c_str()).c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(d.changed());
        if (ImGui::Button((std::string(ICON_GRID_2X2 "  ") + tr("Edit in table") + "###intable").c_str())) {
            S->jumpTable = refs[i].table;
            S->jumpRow = refs[i].row;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) uiTooltipText(d.changed() ? tr("Save this card first.") : tr("Opens the table at this row."));
        ImGui::PopID();
    }
    for (const char *t : {"card_shop_stock", "card_pack_slots"}) {
        ImGui::PushID(t);
        if (ImGui::SmallButton((std::string(ICON_GRID_2X2 "  ") + trf("Open %s", t) + "###opentable").c_str())) S->jumpTable = t;
        ImGui::PopID();
        ImGui::SameLine();
    }
    ImGui::NewLine();
}

// ---- Digimon: techniques and item, the model by reference, where it appears ----

// The name of a technique or item reference as the form shows it ("Fire Blast"), the reference itself when nothing names it.
std::string refTitle(const ContentIndex &ix, bool tech, const std::string &text) {
    if (text.empty()) return tr("none");
    if (text == "0") return tr("none");
    const ContentType t = tech ? ContentType::Tech : ContentType::Item;
    std::string key = text;
    std::string source;
    bool numeric = !text.empty();
    for (char ch : text) numeric = numeric && std::isdigit(static_cast<unsigned char>(ch));
    if (numeric) key = std::string("dw3:") + (tech ? "tech/" : "item/") + text;
    else if (text.rfind("dw3:", 0) != 0) source = text.substr(0, text.find(':'));
    const ContentEntry *e = contentAt(ix, t, source, key);
    if (e != nullptr) return e->title; // the name only: the reference is for the tooltip (refTooltip)
    return text;
}

// A searchable list of the game's techniques or items and the mods' own; true when one was clicked (`picked` is its reference text).
// With `doc` (a Digimon form), a technique list holds only what its model can animate (RecordDoc::techOffered), and a partner form's hides the normal attacks of
// enemies unless the box is ticked; a line says how many were left out and why.
bool drawRefList(const ContentIndex &ix, bool tech, bool optional, char *search, size_t cap, std::string &picked, const RecordDoc *doc = nullptr) {
    static bool showNormal = false;
    const bool filter = tech && doc != nullptr;
    if (filter && doc->partnerFacet()) ImGui::Checkbox(tr("Show the normal attacks of enemies"), &showNormal);
    if (filter && doc->partnerFacet() && ImGui::IsItemHovered())
        uiTooltipText(tr("An enemy's first technique is its normal attack: the game says \"Attack!\" and never shows its name. It plays the attack animation of whoever uses it."));
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##refsearch", (std::string(ICON_SEARCH "  ") + tr("Search by name or number")).c_str(), search, cap);
    std::string q = search;
    for (char &ch : q) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    bool clicked = false;
    ImGui::BeginChild("##reflist", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 14), ImGuiChildFlags_Borders);
    if (optional && q.empty() && ImGui::Selectable((std::string(tr("none")) + "##none").c_str())) {
        picked = "0";
        clicked = true;
    }
    const ContentType t = tech ? ContentType::Tech : ContentType::Item;
    std::vector<const ContentEntry *> all;
    for (const ContentEntry &e : ix.entries)
        if (e.type == t) all.push_back(&e);
    int shown = 0, hidden = 0;
    std::vector<const ContentEntry *> parts[2]; // S19: techniques first, then the attacks the game names "a"
    for (const ContentEntry *e : all) {
        if (filter && !doc->techOffered(e->key, showNormal)) {
            hidden++;
            continue;
        }
        std::string hay = e->title + " " + e->key + " " + e->detail;
        for (char &ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        bool every = true;
        std::istringstream in(q);
        for (std::string w; in >> w;) every = every && hay.find(w) != std::string::npos;
        if (!every || shown++ > 400) continue;
        parts[tech && e->attack ? 1 : 0].push_back(e);
    }
    for (int part = 0; part < 2; part++) {
        if (parts[part].empty()) continue;
        ImGui::PushID(part);
        const bool headed = tech && !parts[1].empty();
        bool open = !headed;
        if (headed) {
            if (part == 0 || !q.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            open = uiHeaderRow(((part != 0 ? std::string(tr("Attacks")) : std::string(tr("Techniques"))) + "  (" + std::to_string(parts[part].size()) + ")###refpart").c_str());
        }
        if (open)
            for (const ContentEntry *e : parts[part])
                if (ImGui::Selectable((e->title + (e->source.empty() ? std::string() : "  \xC2\xB7  " + e->source) + "##r" + e->source + e->key).c_str())) {
                    picked = e->key;
                    clicked = true;
                }
                else if (ImGui::IsItemHovered()) uiTooltipText(e->key.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (filter && hidden > 0)
        ImGui::TextColored(themeTextMuted(), "%s", trf("%d techniques hidden: %s cannot animate them%s.", hidden, recordDigimonName(doc->animModel()).c_str(), doc->partnerFacet() && !showNormal ? tr(", or they are normal attacks of enemies") : "").c_str());
    return clicked;
}

// The technique slot picked in a table of slots is the Inspector's selection: what the slot plays, and the button that opens that technique. The snapshot is refreshed by the
// table every frame it is drawn, so a slot changed in the table shows its new technique, and the selection goes when the table is not drawn any more (the document closed).
struct SlotSelection {
    const RecordDoc *doc = nullptr;
    int ref = -1;
    std::string slot, title, result;
    int frame = -1000;
} gSlotSel;
int gSlotWant = -1; // the proof's click on a slot: the next table that has it makes it the selection

void drawSlotInspector() {
    ImGui::TextColored(themeTextMuted(), "%s", gSlotSel.slot.c_str());
    ImGui::TextWrapped("%s", gSlotSel.title.c_str());
    const bool openable = !gSlotSel.result.empty() && gSlotSel.result != "0" && gSlotSel.result.find(':') != std::string::npos;
    ImGui::BeginDisabled(!openable);
    if (ImGui::Button((std::string(ICON_ARROW_UP_RIGHT "  ") + tr("Open the technique") + "###slotopen").c_str())) recordEditorOpenTech(gSlotSel.result);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Opens this technique: its stats, script, player and who can play it."));
}

// `error` is where a refused pick says why (the document's own error line, or the caller's).
void drawDigimonRefs(RecordDoc &d, const StageBrowser &b, std::string &error, const std::function<void(int ref)> &note) {
    if (d.refs() == 0) return;
    ImGui::TextColored(themeTextMuted(), "%s", d.partnerFacet() ? tr("The techniques a partner form learns, each with its level above (Skill slot N: level). Pick them by name.") : tr("The techniques an enemy uses and the item it may drop. The first technique cannot be empty.")); 
    if (!ImGui::BeginTable("##refs", note ? 5 : 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn(tr("Slot"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn(d.editable() ? tr("Original (the base's)") : tr("Value"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn(tr("Mod's value"), ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("##revert", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 2.6f);
    if (note) ImGui::TableSetupColumn(tr("Plays here"), ImGuiTableColumnFlags_WidthStretch, 1.1f);
    ImGui::TableHeadersRow();
    for (int r = 0; r < d.refs(); r++) {
        const RecordDoc::Ref &ref = d.ref(r);
        ImGui::PushID(r);
        ImGui::TableNextRow();
        const std::string effective = ref.tech ? d.refResult(r) : std::string();
        const std::string playing = refTitle(b.content, ref.tech, effective.empty() ? ref.original : effective);
        const bool picked = gSlotSel.doc == &d && gSlotSel.ref == r;
        const bool asked = gSlotWant == r; // (the proof)
        if (picked) { // the Inspector's snapshot follows the table
            gSlotSel.slot = ref.plain;
            gSlotSel.title = playing;
            gSlotSel.result = effective;
            gSlotSel.frame = ImGui::GetFrameCount();
        }
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        if (ImGui::Selectable((ref.plain + "###slot").c_str(), picked, ImGuiSelectableFlags_AllowDoubleClick) || asked) {
            gSlotWant = -1;
            gSlotSel.doc = &d;
            gSlotSel.ref = r;
            gSlotSel.slot = ref.plain;
            gSlotSel.title = playing;
            gSlotSel.result = effective;
            gSlotSel.frame = ImGui::GetFrameCount();
            inspectorSetSelection(ref.plain, drawSlotInspector, []() { return ImGui::GetFrameCount() - gSlotSel.frame <= 2; });
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !effective.empty() && effective != "0" && effective.find(':') != std::string::npos) recordEditorOpenTech(effective);
        }
        ImGui::TableSetColumnIndex(1);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(refTitle(b.content, ref.tech, ref.original).c_str());
        if (!ref.original.empty() && ref.original != "0" && ImGui::IsItemHovered()) uiTooltipText(ref.original.c_str());
        ImGui::TableSetColumnIndex(2);
        if (d.editable()) {
            const std::string shown = ref.value.empty() ? std::string(tr("original")) : refTitle(b.content, ref.tech, ref.value);
            if (ImGui::Button((shown + "  " ICON_CHEVRON_DOWN "###pick").c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##refpop");
            if (!ref.value.empty() && ImGui::IsItemHovered()) uiTooltipText(ref.value.c_str());
            ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX)); // the list inside fills the popup's width: without a minimum the first frame opens it narrow
            if (ImGui::BeginPopup("##refpop")) {
                static char search[96] = "";
                std::string picked;
                ImGui::PushItemWidth(ImGui::GetFontSize() * 26);
                if (drawRefList(b.content, ref.tech, ref.optional, search, sizeof search, picked, &d)) {
                    std::string why;
                    if (d.setRef(r, picked, why)) error.clear();
                    else error = why;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopItemWidth();
                ImGui::EndPopup();
            }
        } else {
            ImGui::TextColored(themeTextMuted(), "-");
        }
        ImGui::TableSetColumnIndex(3);
        if (d.editable() && !ref.value.empty() && ImGui::Button((std::string(ICON_UNDO_2) + "###rv").c_str())) d.revertRef(r);
        if (note) {
            ImGui::TableSetColumnIndex(4);
            ImGui::AlignTextToFramePadding();
            note(r);
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

} // namespace

void recordEditorRefsTable(RecordDoc &d, const StageBrowser &b, std::string &error, const std::function<void(int ref)> &note) {
    drawDigimonRefs(d, b, error, note);
}

// The searchable list of original fighters (by name or number) behind a button that shows the current one; shared by the Digimon form's donors and the model
// editor's template and effects. kind: -1 any fighter, 0 enemies, 1 partner forms (only fighters of one kind share a layout). True when one was picked
// (`picked` is its number as text, "" for none).
bool recordFighterPicker(const char *id, const ContentIndex &ix, int kind, const std::string &currentId, bool allowNone, const char *noneLabel, float width, std::string &picked) {
    bool done = false;
    ImGui::PushID(id);
    std::string shown = noneLabel != nullptr ? noneLabel : tr("none");
    if (!currentId.empty()) {
        bool digits = true;
        for (char ch : currentId) digits = digits && std::isdigit(static_cast<unsigned char>(ch));
        const ContentEntry *e = contentAt(ix, ContentType::Digimon, "", digits ? "dw3:digimon/" + currentId : currentId);
        shown = e != nullptr ? e->title : currentId;
    }
    if (ImGui::Button((shown + "  " ICON_CHEVRON_DOWN "###donor").c_str(), ImVec2(width, 0))) ImGui::OpenPopup("##donorpop");
    if (!currentId.empty() && ImGui::IsItemHovered()) uiTooltipText(trf("Number %s", currentId.c_str()).c_str());
    ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 28, 0), ImVec2(FLT_MAX, FLT_MAX)); // the list inside fills the popup's width: without a minimum the first frame opens it narrow
    if (ImGui::BeginPopup("##donorpop")) {
        static char search[96] = "";
        int pick = 0;
        ImGui::PushItemWidth(ImGui::GetFontSize() * 26);
        if (allowNone && ImGui::Selectable(((noneLabel != nullptr ? std::string(noneLabel) : std::string(tr("none"))) + "##donornone").c_str())) {
            picked.clear();
            done = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##donorsearch", (std::string(ICON_SEARCH "  ") + tr("Search by name or number")).c_str(), search, sizeof search);
        ImGui::BeginChild("##donorlist", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 14), ImGuiChildFlags_Borders);
        const std::vector<RecordBase> fighters = recordBaseChoices(ix, ContentType::Digimon, search);
        for (const RecordBase &c : fighters) {
            if (kind >= 0 && (recordDigimonKind(c.id) == 1) != (kind == 1)) continue;
            if (ImGui::Selectable((baseLine(c, fighters) + "##dn" + std::to_string(c.id)).c_str())) pick = c.id;
            if (ImGui::IsItemHovered()) uiTooltipText(trf("Number %d", c.id).c_str());
        }
        ImGui::EndChild();
        if (pick > 0) {
            picked = std::to_string(pick);
            done = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopItemWidth();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return done;
}

namespace {

void drawDonors(RecordDoc &d, const StageBrowser &b) {
    ImGui::TextWrapped("%s", tr("The model, motions and effects come from original fighters of the same kind (by reference: nothing of the disc is copied). Leave them empty to use the model/ folder of this Digimon's own folder. The game's own warnings about the motions show below after you Save."));
    for (int i = 0; i < RecordDoc::kDonors; i++) {
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(d.donorPlain(i).c_str());
        ImGui::SameLine(ImGui::GetFontSize() * 17);
        std::string picked;
        if (recordFighterPicker("donor", b.content, d.partnerFacet() ? 1 : 0, d.donor(i), true, nullptr, ImGui::GetFontSize() * 18, picked)) {
            std::string why;
            if (d.setDonor(i, picked, why)) S->error.clear();
            else S->error = why;
        }
        ImGui::PopID();
    }
    {   // W7: the model's own editor (glTF, motion map, 3D view) when this Digimon brings a model of its own (digimon/<key>/model/)
        const size_t colon = d.key().find(':');
        const std::string name = colon == std::string::npos ? d.key() : d.key().substr(colon + 1);
        const ModelSource src = modelEditorSourceOf(d.mod(), name);
        const char *label = src == ModelSource::ByReference ? tr("View model") : src == ModelSource::Own ? tr("3D model...") : tr("Create model");
        if (ImGui::Button((std::string(ICON_BOX "  ") + label + "###opendmodel").c_str())) {
            if (src == ModelSource::ByReference) modelEditorViewByReference(d.mod(), name);
            else modelEditorRequest(d.mod(), name);
        }
        if (ImGui::IsItemHovered())
            uiTooltipText(src == ModelSource::ByReference ? tr("This Digimon takes its model and motions from original fighters (the donors above): opens the model in the 3D view, read-only.")
                          : src == ModelSource::Own    ? tr("Opens this Digimon's own model/ folder: the donors, the motion map and a 3D view of the baked result.")
                                                       : tr("This Digimon has no model of its own yet: starts a model/ folder from an original fighter's model."));
    }
    // the loader's lines about the model and its motions, right here
    bool any = false;
    for (const std::string &p : d.problems()) {
        if (p.find("motion") == std::string::npos && p.find("slot") == std::string::npos && p.find("model") == std::string::npos) continue;
        ImGui::TextColored(themeWarn(), "%s", p.c_str());
        any = true;
    }
    if (!any && d.checked()) ImGui::TextColored(d.hasDisc() ? themeOk() : themeTextMuted(), "%s", d.hasDisc() ? tr("The game had no warning about this model.") : tr("Not checked: no disc."));
}

void drawAppearances(RecordDoc &d) {
    if (d.partnerFacet()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("A partner form is not placed in encounters. It appears through the partner list and the evolution tables."));
        return;
    }
    const std::vector<RecordDoc::Appearance> list = d.appearances();
    if (list.empty()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("No encounter uses this enemy yet. Put it in one with the field_enemies and field_encounters tables, or the Inspector's encounter picker."));
        return;
    }
    for (size_t i = 0; i < list.size(); i++) {
        const RecordDoc::Appearance &a = list[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::AlignTextToFramePadding();
        ImGui::BulletText("%s", trf("%s, encounter %s, %s", a.source.empty() ? tr("the game") : a.source.c_str(), a.encounter.c_str(), a.slot.c_str()).c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(d.changed());
        if (ImGui::SmallButton((std::string(ICON_GRID_2X2 "  ") + tr("Open in table") + "###jump").c_str())) {
            S->jumpSource = a.source;
            S->jumpTable = "field_encounters";
            S->jumpRow = a.encounter;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(d.changed() ? tr("Save this Digimon first.") : tr("Opens the encounters table at this row, in its own tab."));
        ImGui::TextColored(themeTextMuted(), "    %s", (a.stages.empty() ? std::string(tr("no stage battle uses it")) : trf("stages: %s", a.stages.c_str())).c_str());
        ImGui::PopID();
    }
}

// ---- the New dialog ----

void drawNewDialog(const StageBrowser &b) {
    if (N.newWant) {
        N.newWant = false;
        N.newOpen = true;
        N.newBase = 0;
        N.newSearch[0] = 0;
        N.newKey[0] = 0;
        N.newKeyEdited = false;
        N.newErr.clear();
        ImGui::OpenPopup("###newrecord");
    }
    if (!N.newOpen) return;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 34, em * 30), ImGuiCond_Appearing);
    const std::string title = trf("New %s in %s", typeNoun(N.newType), N.newMod.c_str()) + "###newrecord";
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        N.newOpen = false;
        return;
    }
    ImGui::TextWrapped("%s", tr("Start from... one of the game's originals: it supplies its type, menus and values, and you change what you want afterwards. Every field stays editable."));
    int picked = 0;
    if (drawBaseList(b.content, N.newType, N.newSearch, sizeof N.newSearch, N.newBase, picked, ImGui::GetTextLineHeightWithSpacing() * 12)) {
        N.newBase = picked;
        N.newErr.clear();
        if (!N.newKeyEdited) {
            std::string name;
            for (const RecordBase &r : recordBaseChoices(b.content, N.newType, std::to_string(picked)))
                if (r.id == picked) name = r.title;
            std::snprintf(N.newKey, sizeof N.newKey, "%s", recordSuggestKey(N.newMod, N.newType, name, picked).c_str());
        }
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Key"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    const char *keyHint = N.newType == ContentType::Item ? tr("e.g. my-item") : N.newType == ContentType::Tech ? tr("e.g. my-technique") : N.newType == ContentType::Digimon ? tr("e.g. my-digimon") : tr("e.g. my-card");
    if (ImGui::InputTextWithHint("##newkey", keyHint, N.newKey, sizeof N.newKey)) {
        N.newKeyEdited = true;
        N.newErr.clear();
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Its name inside the mod: lower case letters, digits, - and _. The full name is <mod>:<key>; the game stores that name, never a number."));
    if (!N.newErr.empty()) ImGui::TextColored(themeError(), "%s", N.newErr.c_str());
    ImGui::Separator();
    ImGui::BeginDisabled(N.newBase == 0 || N.newKey[0] == 0);
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Create and edit") + "###newcreate").c_str())) {
        N.pick.mod = N.newMod;
        N.pick.type = N.newType;
        N.pick.baseId = N.newBase;
        N.pick.key = N.newKey;
        N.pickReady = true;
        N.newOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(trId("Cancel"))) {
        N.newOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace

std::string recordRefTitle(const ContentIndex &ix, bool tech, const std::string &text) { return refTitle(ix, tech, text); }
bool recordRefList(const ContentIndex &ix, bool tech, bool optional, char *search, size_t cap, std::string &picked) { return drawRefList(ix, tech, optional, search, cap, picked); }

namespace {

Workspace recordWorkspace(ContentType type) { return type == ContentType::Digimon ? Workspace::Characters : type == ContentType::Tech ? Workspace::Battle : Workspace::Data; }

std::string documentId(const std::string &source, ContentType type, const std::string &key) { return "record:" + source + ":" + std::to_string(static_cast<int>(type)) + ":" + key; }

State *findDoc(const std::string &id) {
    for (const std::unique_ptr<State> &d : gDocs)
        if (d->id == id) return d.get();
    return nullptr;
}

// Writes the document the way its Save does and keeps the message the toolbar shows.
bool saveDocument(State &st) {
    std::string why;
    st.messageOk = st.doc.save(why);
    st.message = st.messageOk ? trf("Saved %s", st.doc.file().c_str()) : why;
    return st.messageOk;
}

// Opens (or opens again) the record of `st` from what it was asked for.
void openRecord(State &st, const StageBrowser &b) {
    S = &st;
    st.error.clear();
    st.message.clear();
    st.cells.clear();
    st.baseSearch[0] = 0;
    freeFace();
    std::string why;
    if (!st.doc.open(st.wantSource, st.wantType, st.wantKey, &b.content, why)) st.error = why;
    st.open = true;
}

// The tab title: "<kind>: <name>" (an original says so).
std::string documentTitle(const RecordDoc &d) {
    const std::string kind = d.isItem() ? tr("Item") : d.isCard() ? tr("Card") : d.isDigimon() ? tr("Digimon") : tr("Technique");
    return kind + ": " + d.title() + (d.editable() ? "" : " (" + std::string(tr("original game")) + ")");
}

// Draws one document (S is its state). False when it closed.
bool drawDocument(const StageBrowser &b) {
    State &st = *S;
    RecordDoc &d = st.doc;
    DocumentSpec spec;
    spec.workspace = recordWorkspace(d.isOpen() ? d.type() : st.wantType);
    spec.id = st.id;
    spec.title = d.isOpen() ? documentTitle(d) : std::string(tr("Item, technique or card")) + ": " + st.wantKey;
    const bool tech = d.isOpen() && d.type() == ContentType::Tech;
    spec.dirty = d.isOpen() && (d.changed() || (tech && techDocScriptDirty(st.id))); // a technique's script is part of its document
    if (d.isOpen() && d.editable()) {
        spec.save = [&st, tech](std::string &why) {
            if (tech && !techDocSaveScript(st.id, why)) return false;
            return !st.doc.changed() || saveDocument(st);
        };
        spec.revert = [&st, &b, tech]() {
            if (tech) techDocRevertScript(st.id);
            openRecord(st, b);
        };
    }
    const DocumentFrame frame = documentBegin(spec);
    if (frame == DocumentFrame::Closed) return false;
    if (frame != DocumentFrame::Shown) return true;
    S = &st; // (a nested editor request may have moved it)
    if (!st.preloadFace.empty() && d.isOpen() && d.editable() && d.isCard()) {
        loadFaceFile(st.preloadFace);
        st.preloadFace.clear();
    }
    if (!d.isOpen()) {
        ImGui::TextColored(themeError(), "%s", st.error.c_str());
        documentEnd();
        return true;
    }
    documentToolbar(spec, st.message, st.messageOk);

    const std::function<void()> body = [&]() {
    const ImVec4 colour = contentTypeColour(d.type());
    uiBadge(contentTypeNoun(d.type()), colour);
    ImGui::SameLine();
    ImGui::TextUnformatted(d.title().c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", d.key().c_str());
    if (d.editable()) drawBasePicker(d, b);
    else ImGui::TextWrapped("%s", tr("This is an original of the game: read-only. To change it, make a new one based on it in a mod (the mod's Items or Techniques > New...), or patch its price with the item_prices table."));
    if (!st.error.empty()) ImGui::TextColored(themeError(), "%s", st.error.c_str());
    if (d.isCard() && uiHeaderRow((std::string(tr("Face")) + "###recface").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawFace(d); // first: the picture is what a card is
    if (!d.isDigimon() && uiHeaderRow((std::string(tr("Values")) + "###recvalues").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawValues(d);
    if (d.isDigimon()) {
        if (d.editable() && !d.changesOriginal() && uiHeaderRow((std::string(tr("3D view")) + "###rec3d").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            const size_t colon = d.key().find(':');
            modelInlineView(d.mod(), colon == std::string::npos ? d.key() : d.key().substr(colon + 1), d.partnerFacet(), b);
        } else if (uiHeaderRow((std::string(tr("3D view")) + "###rec3d").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            // W28: an original (read-only) or a Digimon that changes an original: the model the game builds it from, turning, with the motions it has
            previewLive(d.key(), d.mod(), d.partnerFacet(), ImGui::GetFontSize() * 15);
        }
        { // W14d: the stats and resistances at a glance, the result against the original, and the family
            const MechSummary summary = mechSummary(d);
            if (summary.ok() && uiHeaderRow((std::string(tr("Stats and resistances")) + "###recmech").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawMechanicsSummary(summary, d.editable());
        }
        if (d.partnerFacet() && d.editable() && !d.changesOriginal() && uiHeaderRow((std::string(tr("Digimon Lab picture")) + "###reclabpic").c_str(), 0)) { // W34j
            const size_t colon = d.key().find(':');
            labPictureSlot(d.mod(), colon == std::string::npos ? d.key() : d.key().substr(colon + 1));
        }
        if (d.refs() > 0 && uiHeaderRow((std::string(d.partnerFacet() ? tr("Techniques") : tr("Techniques and item")) + "###recrefs").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawDigimonRefs(d, b, S->error, d.editable() && d.partnerFacet() ? std::function<void(int)>([&](int r) { drawTechSlotNote(d.mod(), d.key(), d.ref(r).tech ? d.refResult(r) : std::string(), b.content); }) : std::function<void(int)>());
        if (d.editable() && !d.changesOriginal() && uiHeaderRow((std::string(tr("Model by reference")) + "###recmodel").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawDonors(d, b);
        if (uiHeaderRow((std::string(tr("Where it appears")) + "###recwhere").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawAppearances(d);
        if (uiHeaderRow((std::string(tr("Texts")) + "###rectexts").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawTexts(d);
        if (uiHeaderRow((std::string(tr("Values")) + "###recvalues").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawValues(d); // 49 rows: last, so the references and the model come first
    }
    if (d.isCard()) {
        if (uiHeaderRow((std::string(tr("Effect")) + "###receffect").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawCardEffect(d);
        if (d.editable() && uiHeaderRow((std::string(tr("Shop and packs")) + "###rectables").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawCardTables(d);
    }
    if (!d.isDigimon() && uiHeaderRow((std::string(tr("Texts")) + "###rectexts").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) drawTexts(d);
    drawVerdict(d);
    };
    if (d.type() == ContentType::Tech) {
        techDocDraw(st.id, d.mod(), d.key(), b, body); // a technique is one document: stats, script, player, fit and users
    } else {
        ImGui::BeginChild("##recbody", ImVec2(0, 0));
        body();
        ImGui::EndChild();
    }
    documentEnd();
    if (!st.jumpTable.empty()) { // "Open in table": the table opens as another document (this one has nothing unsaved: the button needs a saved record)
        const std::string src = st.jumpSource.empty() && !d.isDigimon() ? d.mod() : st.jumpSource, table = st.jumpTable, row = st.jumpRow;
        st.jumpTable.clear();
        st.jumpRow.clear();
        st.jumpSource.clear();
        tableEditorRequest(src, table, row);
    }
    return true;
}

} // namespace

void recordEditorRequest(const std::string &source, ContentType type, const std::string &key) {
    const std::string id = documentId(source, type, key);
    setWorkspace(recordWorkspace(type));
    documentFocus(id);
    if (findDoc(id) != nullptr) return; // already open: its tab comes forward
    std::unique_ptr<State> st(new State());
    st->id = id;
    st->wantSource = source;
    st->wantType = type;
    st->wantKey = key;
    gDocs.push_back(std::move(st));
}

void recordEditorSelectSlot(int ref) { gSlotWant = ref; }

bool recordEditorSlotSelected(std::string &slot, std::string &title) {
    if (!inspectorHasSelection() || ImGui::GetFrameCount() - gSlotSel.frame > 2) return false;
    slot = gSlotSel.slot;
    title = gSlotSel.title;
    return true;
}

void recordEditorOpenTech(const std::string &ref) {
    const size_t colon = ref.find(':');
    recordEditorRequest(colon == std::string::npos || ref.compare(0, colon, "dw3") == 0 ? std::string() : ref.substr(0, colon), ContentType::Tech, ref);
}

void recordEditorCloseFor(const std::string &mod, const std::string &key) {
    for (const std::unique_ptr<State> &d : gDocs)
        if (d->doc.isOpen() && d->doc.mod() == mod && d->doc.key() == key) d->forceClose = true;
}

void recordEditorLoadFace(const std::string &path) {
    if (!gDocs.empty()) gDocs.back()->preloadFace = path;
}

bool recordEditorTestEdit(const std::string &id) {
    State *st = findDoc(id);
    if (st == nullptr || !st->doc.isOpen() || !st->doc.editable()) return false;
    for (int f = 0; f < st->doc.fields(); f++) {
        std::string why;
        if (st->doc.setField(f, std::to_string(st->doc.result(f) + 1), why)) return true;
    }
    return false;
}

bool recordEditorIsOpen() { return !gDocs.empty() || N.newOpen; }

std::string recordEditorId(const std::string &source, ContentType type, const std::string &key) { return documentId(source, type, key); }

void recordNewRequest(const std::string &mod, ContentType type) {
    N.newWant = true;
    N.newMod = mod;
    N.newType = type;
}

bool recordNewTake(RecordNewPick &out) {
    if (!N.pickReady) return false;
    N.pickReady = false;
    out = N.pick;
    return true;
}

void drawRecordEditor(const StageBrowser &b) {
    S = nullptr;
    drawNewDialog(b);
    for (size_t i = 0; i < gDocs.size();) {
        State &st = *gDocs[i];
        S = &st;
        if (st.want) {
            st.want = false;
            openRecord(st, b);
        }
        const bool keep = !st.forceClose && drawDocument(b);
        S = &st;
        if (!keep) {
            documentForget(st.id);
            techDocClose(st.id);
            freeFace();
            st.doc.close();
            gDocs.erase(gDocs.begin() + static_cast<long>(i));
            continue;
        }
        i++;
    }
    S = nullptr;
}
