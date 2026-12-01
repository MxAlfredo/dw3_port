// The content browser's drawing; see content_browser.h.
#include "content_browser.h"
#include "character_section.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <map>

#include "i18n.h"
#include "icons.h"
#include "item_groups.h"
#include "imgui.h"
#include "table_editor.h"
#include "process_launch.h"
#include <filesystem>

#include "art_ui.h"
#include "game_texts.h"
#include "media_ui.h"
#include "model_ui.h"
#include "partner_editor.h"
#include "dna_ui.h"
#include "original_copy.h"
#include "previews.h"
#include "thumbs.h"
#include "record_editor.h"
#include "records_model.h"
#include "theme.h"
#include "ui_widgets.h"

extern "C" {
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace {

std::string gOpenError; // the last "Open file" that failed

const char *originWord(ContentOrigin o) {
    switch (o) {
    case ContentOrigin::Original: return tr("original");
    case ContentOrigin::Own: return tr("own");
    case ContentOrigin::Changed: return tr("changed");
    }
    return "";
}

int modIndexOf(const std::string &source) {
    for (int i = 0; i < modsReportCount(); i++)
        if (source == modsReportAt(i)->name) return i;
    return -1;
}

float rowPitch() {
    const ImGuiStyle &st = ImGui::GetStyle();
    return ImGui::GetTextLineHeight() * 2 + st.ItemInnerSpacing.y + st.ItemSpacing.y;
}

int gLastModIndex = -1; // the mod last picked in the panel: where the texts and sounds of an original entry are written

// "Copy to my mod as a base" (W27): asked by a button in the Inspector, done after the rows are drawn (finishContentActions) because it changes the lists they walk.
struct PendingCopy {
    bool partner = false;
    std::string name, mod;
};
PendingCopy gPendingCopy;

std::string dataDirOfGame() {
    char data[PP_CAP];
    return portPath(PP_DATA, data, sizeof data) ? std::string(data) : std::string();
}

// How many entries of each kind carry the same title, counted once per frame: a row whose title is not unique shows its key in the subtitle so two "MegaSeadramon" can be told apart.
bool titleIsShared(const StageBrowser &b, const ContentEntry &e) {
    static std::map<std::string, int> count;
    static int frame = -1;
    static const void *from = nullptr;
    if (frame != ImGui::GetFrameCount() || from != &b) {
        frame = ImGui::GetFrameCount();
        from = &b;
        count.clear();
        for (const ContentEntry &x : b.content.entries) count[std::to_string(static_cast<int>(x.type)) + "\n" + x.title]++;
    }
    const auto it = count.find(std::to_string(static_cast<int>(e.type)) + "\n" + e.title);
    return it != count.end() && it->second > 1;
}

// One entry as a two-line row. `flatList`: the detail also says the kind and the source (the search results are mixed). True when a stage was clicked.
bool drawEntryRow(StageBrowser &b, const ContentEntry &e, const StageView *open, std::string &mod, std::string &name, bool flatList) {
    const bool isStage = e.type == ContentType::Stage;
    const int modIndex = modIndexOf(e.source);
    bool selected;
    if (isStage) selected = open != nullptr && (e.source.empty() ? open->readOnly && open->name == e.key : open->mod == e.source && open->name == e.key);
    else selected = b.sel.active && b.sel.type == e.type && b.sel.source == e.source && b.sel.key == e.key;
    std::string detail = e.detail;
    if (flatList) {
        detail = std::string(contentTypeName(e.type)) + ", " + (e.source.empty() ? std::string(tr("original game")) : e.source) + (e.detail.empty() ? "" : ", " + e.detail);
    }
    if (!isStage && titleIsShared(b, e)) detail = detail.empty() ? e.key : e.key + ", " + detail; // two entries with one name: the key tells them apart
    if (detail.empty()) detail = " ";
    const ImVec4 colour = contentTypeColour(e.type);
    ImGui::PushID(e.key.c_str());
    bool right = false;
    const std::string tip = e.key + "\n" + originWord(e.origin) + (e.source.empty() ? "" : ", " + e.source);
    const Thumb *thumb = e.thumb.empty() ? nullptr : thumbGet(e.thumb);
    const bool hasMenu = isStage && modIndex >= 0;
    const ImVec2 rowStart = ImGui::GetCursorScreenPos();
    const float rowWidth = ImGui::GetContentRegionAvail().x;
    if (hasMenu) ImGui::SetNextItemAllowOverlap(); // the "..." button sits on the row
    bool clicked = uiTwoLineRow("##row", contentTypeIcon(e.type), &colour, e.title, detail, selected, tip, &right, thumb, e.type == ContentType::Art);
    if (hasMenu) { // a visible way to the right-click menu
        const ImVec2 after = ImGui::GetCursorScreenPos();
        const float w = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SetCursorScreenPos(ImVec2(rowStart.x + rowWidth - w, rowStart.y));
        if (ImGui::SmallButton("...##more")) {
            b.openMenuOf = e.source + ":" + e.key;
            clicked = false;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Rename, duplicate or delete this stage"));
        // Back to where the row ended, with no item of its own: the clipper of drawRows assumes every row is exactly rowPitch() tall,
        // so an extra item here (and its spacing) would push each row down and the next header would be drawn over the last rows.
        ImGui::SetCursorScreenPos(after);
    }
    if (hasMenu) drawStageContextMenu(b, e.source, e.key, e.origin == ContentOrigin::Changed, right);
    ImGui::PopID();
    if (!clicked) return false;
    b.selectedMod = modIndex;
    if (modIndex >= 0) gLastModIndex = modIndex;
    if (isStage) {
        b.sel.active = false;
        mod = e.source.empty() ? kOriginalMod : e.source;
        name = e.key;
        return true;
    }
    b.sel.active = true;
    b.sel.type = e.type;
    b.sel.source = e.source;
    b.sel.key = e.key;
    return false;
}

// "+ New <kind>...": a button that works, or one that is off and says why.
void drawNewRow(StageBrowser &b, const std::string &source, ContentType t) {
    std::string reason = contentNewReason(t);
    const int sourceIndex = modIndexOf(source);
    if (reason.empty() && (t == ContentType::Item || t == ContentType::Tech || t == ContentType::Card || t == ContentType::Digimon || t == ContentType::Partner || t == ContentType::Model) && sourceIndex >= 0 && std::string(modsReportAt(sourceIndex)->kind) != "content")
        reason = tr("This mod is not a content mod. Set \"kind\": \"content\" in its mod.json to add items, techniques, cards, Digimon or partners.");
    const std::string label = std::string(ICON_PLUS "  ") + trf("New %s...", contentTypeNoun(t)) + "###new";
    ImGui::BeginDisabled(!reason.empty());
    if (ImGui::Button(label.c_str())) {
        if (t == ContentType::Stage) {
            b.action = BrowserAction();
            b.action.act = BrowserAct::NewStage;
            b.action.mod = source;
        } else if (t == ContentType::Table) {
            b.newTableMod = source;
            ImGui::OpenPopup("newtable");
        } else if (t == ContentType::Partner) {
            partnerWizardRequest(source, 0);
        } else if (t == ContentType::Digimon) {
            partnerWizardRequest(source, 2); // W29: one entry, whose first step asks what kind of Digimon
        } else if (t == ContentType::Item || t == ContentType::Tech || t == ContentType::Card) {
            recordNewRequest(source, t);
        } else if (t == ContentType::Art) {
            artEditorRequest(source, ArtTab::Import);
        } else if (t == ContentType::Text) {
            mediaEditorRequest(source, MediaTab::Texts);
        } else if (t == ContentType::Audio) {
            mediaEditorRequest(source, MediaTab::Audio);
        } else if (t == ContentType::Model) {
            modelEditorRequest(source, "");
        }
    }
    ImGui::EndDisabled();
    if (t == ContentType::Audio) { // W6: movies are replaced the same way
        ImGui::SameLine();
        ImGui::BeginDisabled(!reason.empty());
        if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("New movie...") + "###newmovie").c_str())) mediaEditorRequest(source, MediaTab::Movies);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(!reason.empty() ? reason.c_str() : tr("Replaces one of the game's 14 movies with an AVI of yours, checked by the loader's own rules."));
        ImGui::NewLine();
    }
    if (t == ContentType::Digimon) { // W4: a new enemy with its checklist, on top of the Digimon form
        ImGui::SameLine();
        ImGui::BeginDisabled(!reason.empty());
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("New enemy...") + "###newenemy").c_str())) partnerWizardRequest(source, 1);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(!reason.empty() ? reason.c_str() : tr("Makes a new enemy from an original one, with its model by reference, and shows a checklist of what is left before the game can use it."));
        ImGui::NewLine();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (!reason.empty()) uiTooltipText(reason.c_str());
        else if (t == ContentType::Stage) uiTooltipText(tr("Makes a new stage in this mod: blank, with the size and ground you pick, or a copy of the original stage you have open."));
        else if (t == ContentType::Item) uiTooltipText(tr("Starts a new item as a copy of one of the game's items (pick it by name), then opens its form."));
        else if (t == ContentType::Tech) uiTooltipText(tr("Starts a new technique as a copy of one of the game's techniques (pick it by name), then opens its form."));
        else if (t == ContentType::Card) uiTooltipText(tr("Starts a new card as a copy of one of the game's cards (pick it by name), then opens its form."));
        else if (t == ContentType::Partner) uiTooltipText(tr("Makes a partner pack: the forms, the partner that learns them, a starter team and the rows of an unlock quest, with a checklist that follows the README."));
        else if (t == ContentType::Art) uiTooltipText(tr("Imports a picture of yours for this mod: pick the kind (portrait, icon, field sprite, training, card face, object piece, menu piece, stage background), see it checked against the loader's rule and reduced, and write it where the game reads it."));
        else if (t == ContentType::Text) uiTooltipText(tr("Opens the game's texts: pick a file and a line, read the original beside yours in the language you choose, and write it into this mod."));
        else if (t == ContentType::Model) uiTooltipText(tr("Makes a 3D model for this mod that starts from the model of an original fighter (by reference), then opens its editor: donors, motion map, the baker's lines and a 3D view."));
        else if (t == ContentType::Audio) uiTooltipText(tr("Replaces a sound effect or a song of the game with a WAV of yours, checked by the loader's own rules, and plays what the game would play."));
        else if (t == ContentType::Digimon) uiTooltipText(tr("Makes a new Digimon, an enemy or a partner pack, with its model, techniques, art and evolutions checked by the game's loaders (the first step asks which)."));
        else uiTooltipText(tr("Starts a patch of one of the game's tables in this mod."));
    }
    if (t == ContentType::Table && ImGui::BeginPopup("newtable")) {
        ImGui::TextUnformatted(tr("Which table do you want to change?"));
        ImGui::Separator();
        ImGui::BeginChild("##tablelist", ImVec2(ImGui::GetFontSize() * 18, ImGui::GetTextLineHeightWithSpacing() * 10));
        for (const std::string &table : contentFreeTables(b.content, b.newTableMod))
            if (ImGui::Selectable(table.c_str())) {
                b.pendingTableMod = b.newTableMod;
                b.pendingTable = table;
                ImGui::CloseCurrentPopup();
            }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
}

void drawRows(StageBrowser &b, const std::vector<int> &shown, const StageView *open, std::string &mod, std::string &name, bool flatList, bool &asked) {
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(shown.size()), rowPitch());
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++)
            if (drawEntryRow(b, b.content.entries[shown[i]], open, mod, name, flatList)) asked = true;
}

// W14a: the items under collapsible headers of the game's own groups (item_groups.h): "Weapons (124)" and, below it, the type. A mod's groups start open, the game's closed.
void drawItemGroups(StageBrowser &b, const std::vector<int> &shown, const StageView *open, std::string &mod, std::string &name, bool fromMod, bool &asked) {
    for (int top = 0; top <= kItemTops; top++) { // kItemTops: the items whose group is unknown (a base that is not an original)
        std::map<int, std::vector<int>> byType;
        size_t n = 0;
        for (int i : shown) {
            const ContentEntry &e = b.content.entries[static_cast<size_t>(i)];
            if ((e.itemTop < 0 ? kItemTops : e.itemTop) != top) continue;
            byType[top < kItemTops && itemTopHasTypes(top) ? e.itemType : 0].push_back(i);
            n++;
        }
        if (n == 0) continue;
        ImGui::PushID(top);
        ImGui::SetNextItemOpen(fromMod, ImGuiCond_Once);
        const std::string label = std::string(itemTopLabel(top < kItemTops ? top : -1)) + "  (" + std::to_string(n) + ")###top";
        if (uiHeaderRow(label.c_str())) {
            for (const auto &kv : byType) {
                if (top < kItemTops && itemTopHasTypes(top)) {
                    ImGui::PushID(kv.first);
                    ImGui::SetNextItemOpen(fromMod, ImGuiCond_Once);
                    const std::string sub = itemTypeLabel(top, kv.first) + "  (" + std::to_string(kv.second.size()) + ")###type";
                    if (ImGui::TreeNodeEx(sub.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
                        drawRows(b, kv.second, open, mod, name, false, asked);
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                } else {
                    drawRows(b, kv.second, open, mod, name, false, asked);
                }
            }
        }
        ImGui::PopID();
    }
}

// S19: the game's techniques and its attacks apart, as its battle menu has them (Tech and Attack): "Techniques (199)" and "Attacks (244)".
void drawTechGroups(StageBrowser &b, const std::vector<int> &shown, const StageView *open, std::string &mod, std::string &name, bool &asked) {
    for (int attack = 0; attack < 2; attack++) {
        std::vector<int> part;
        for (int i : shown)
            if (b.content.entries[static_cast<size_t>(i)].attack == (attack != 0)) part.push_back(i);
        if (part.empty()) continue;
        ImGui::PushID(attack);
        bool selectedHere = false; // a picked attack opens its list
        for (int i : part) selectedHere = selectedHere || (b.sel.active && b.sel.type == ContentType::Tech && b.sel.source == b.content.entries[static_cast<size_t>(i)].source && b.sel.key == b.content.entries[static_cast<size_t>(i)].key);
        ImGui::SetNextItemOpen(attack == 0 || selectedHere, ImGuiCond_Once);
        const std::string label = std::string(attack != 0 ? tr("Attacks") : tr("Techniques")) + "  (" + std::to_string(part.size()) + ")###techpart";
        if (uiHeaderRow(label.c_str())) {
            if (attack != 0) ImGui::TextColored(themeTextMuted(), "%s", tr("The game names these \"a\": its battle menu's Attack, shown here by who uses them."));
            drawRows(b, part, open, mod, name, false, asked);
        }
        ImGui::PopID();
    }
}

} // namespace

void drawContentBar(StageBrowser &b) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##contentsearch", (std::string(ICON_SEARCH "  ") + tr("Search all content...")).c_str(), b.search, sizeof b.search);
    struct Chip { ContentFilter f; const char *label, *tip; };
    const Chip chips[] = {
        {ContentFilter::All, TR_NOOP("Everything"), TR_NOOP("Everything: the mods' content and the game's.")},
        {ContentFilter::Own, TR_NOOP("Own"), TR_NOOP("Own: what the mods add (new stages, items, partners...).")},
        {ContentFilter::Original, TR_NOOP("Original"), TR_NOOP("Original: the game's own content.")},
        {ContentFilter::Changed, TR_NOOP("Changed"), TR_NOOP("Changed: what a mod replaces or patches of the original game (a table, an original stage...).")},
    };
    for (size_t i = 0; i < 4; i++) {
        if (i > 0) uiSameLineIfFits(tr(chips[i].label));
        const bool on = b.filter == chips[i].f;
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, themeAccent());
            ImGui::PushStyleColor(ImGuiCol_Text, themeBackground());
        }
        if (ImGui::SmallButton(trId(chips[i].label))) b.filter = chips[i].f;
        if (on) ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) uiTooltipText(tr(chips[i].tip));
    }
    if (!b.notice.empty()) ImGui::TextWrapped("%s", b.notice.c_str());
    ImGui::Dummy(ImVec2(0, themeSpace(1)));
}

bool drawContentType(StageBrowser &b, const std::string &source, int modIndex, ContentType t, const StageView *open, std::string &mod, std::string &name) {
    std::vector<int> shown;
    for (int i : contentGroup(b.content, source, t))
        if (contentPasses(b.content.entries[i], b.filter)) shown.push_back(i);
    const bool canNew = modIndex >= 0 && t != ContentType::Character && (b.filter == ContentFilter::All || b.filter == ContentFilter::Own);
    if (shown.empty() && !canNew) return false;
    bool asked = false;
    ImGui::PushID(static_cast<int>(t));
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (t == ContentType::Stage && modIndex >= 0) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    const std::string nodeKey = source + "\n" + std::to_string(static_cast<int>(t));
    const bool menuHere = t == ContentType::Stage && !b.openMenuOf.empty() && b.openMenuOf.rfind(source + ":", 0) == 0;
    if (b.openNodeOf == nodeKey || menuHere) ImGui::SetNextItemOpen(true);
    const std::string label = std::string(contentTypeIcon(t)) + "  " + contentTypeName(t) + "  (" + std::to_string(shown.size()) + ")###type";
    ImGui::PushStyleColor(ImGuiCol_Text, shown.empty() ? themeTextMuted() : themeText());
    const bool openNode = ImGui::TreeNodeEx(label.c_str(), flags);
    ImGui::PopStyleColor();
    if (openNode) {
        if (canNew) drawNewRow(b, source, t);
        if (t == ContentType::Item) drawItemGroups(b, shown, open, mod, name, modIndex >= 0, asked);
        else if (t == ContentType::Tech) drawTechGroups(b, shown, open, mod, name, asked);
        else drawRows(b, shown, open, mod, name, false, asked);
        ImGui::TreePop();
    }
    ImGui::PopID();
    return asked;
}

bool drawContentSearch(StageBrowser &b, const StageView *open, std::string &mod, std::string &name) {
    const std::vector<int> found = contentFind(b.content, b.search, b.filter);
    bool asked = false;
    if (found.empty()) {
        uiEmptyHint(ICON_SEARCH, tr("Nothing matches. Try another word or another filter."));
        return false;
    }
    ImGui::TextDisabled("%s", trf("%d results", static_cast<int>(found.size())).c_str());
    drawRows(b, found, open, mod, name, true, asked);
    return asked;
}

void finishContentActions(StageBrowser &b) {
    if (!gPendingCopy.name.empty()) { // W27: copy an original sprite or partner's art into the mod as a base
        const PendingCopy c = gPendingCopy;
        gPendingCopy = PendingCopy();
        const int mi = modIndexOf(c.mod);
        std::string why;
        const std::string modDir = mi >= 0 ? modsReportAt(mi)->dir : "";
        const bool ok = c.partner ? copyOriginalPartnerArt(dataDirOfGame(), c.name, modDir, why) : copyOriginalSprite(dataDirOfGame(), c.name, modDir, why);
        if (!ok) {
            b.notice = why;
        } else {
            scanStages(b);
            b.notice = c.partner ? trf("Copied the art of partner %s into partners/%s/ of %s. Edit the copies there.", c.name.c_str(), c.name.c_str(), c.mod.c_str())
                                 : trf("Copied sprites/%s/ into %s. It is your copy now: recolour it or edit its animations.", c.name.c_str(), c.mod.c_str());
            b.sel.active = true;
            b.sel.type = c.partner ? ContentType::Partner : ContentType::Art;
            b.sel.source = c.mod;
            b.sel.key = c.partner ? c.mod + ":" + c.name : c.name;
            b.selectedMod = mi;
            b.openNodeOf = c.mod + "\n" + std::to_string(static_cast<int>(b.sel.type));
        }
    }
    RecordNewPick pick;
    if (recordNewTake(pick)) { // W2a: "New item..." / "New technique..."
        std::string why;
        if (!recordCreate(pick.mod, pick.type, pick.baseId, pick.key, why)) {
            b.notice = why;
        } else {
            scanStages(b);
            const std::string full = pick.mod + ":" + pick.key;
            b.notice = trf("Made %s in %s. Edit its values and texts in the form.", full.c_str(), pick.type == ContentType::Item ? "content/items.json" : pick.type == ContentType::Tech ? "content/techs.json" : pick.type == ContentType::Digimon ? ("digimon/" + pick.key + "/digimon.json").c_str() : ("cards/" + pick.key + "/card.json").c_str());
            b.sel.active = true;
            b.sel.type = pick.type;
            b.sel.source = pick.mod;
            b.sel.key = full;
            b.selectedMod = modIndexOf(pick.mod);
            b.openNodeOf = pick.mod + "\n" + std::to_string(static_cast<int>(pick.type));
            recordEditorRequest(pick.mod, pick.type, full);
        }
    }
    PartnerChange pc;
    if (partnerEditorTakeChange(pc)) { // W4: a partner, team or wizard wrote files: show them and open the form asked for
        scanStages(b);
        if (pc.open != 0) {
            const ContentType type = pc.open == 3 ? ContentType::Digimon : ContentType::Partner;
            const std::string full = pc.key.find(':') != std::string::npos ? pc.key : pc.mod + ":" + pc.key;
            b.sel.active = true;
            b.sel.type = type;
            b.sel.source = pc.mod;
            b.sel.key = full;
            b.selectedMod = modIndexOf(pc.mod);
            b.openNodeOf = pc.mod + "\n" + std::to_string(static_cast<int>(type));
            if (pc.open == 3) recordEditorRequest(pc.mod, ContentType::Digimon, full);
            else partnerEditorRequest(pc.mod, full, pc.open == 2);
        }
    }
    if (b.pendingTable.empty()) return;
    std::string why;
    const std::string mod = b.pendingTableMod, table = b.pendingTable;
    b.pendingTable.clear();
    b.pendingTableMod.clear();
    if (!contentCreateTable(mod, table, why)) {
        b.notice = why;
        return;
    }
    scanStages(b);
    b.notice = trf("Made tables/%s.json in %s. It changes nothing until you add rows to it.", table.c_str(), mod.c_str());
    b.sel.active = true;
    b.sel.type = ContentType::Table;
    b.sel.source = mod;
    b.sel.key = table;
    b.selectedMod = modIndexOf(mod);
}

namespace {

// W28: a small picture where the Inspector had only text. A partner shows its portrait, icon and field frame (its own files or its base's); a Digimon and a 3D model show
// their model at rest as a static snapshot (the live view is in the forms, and only one runs at a time).
void drawEntryPreview(const ContentEntry &e) {
    const float em = ImGui::GetFontSize();
    if (e.type == ContentType::Partner && !(e.file.size() >= 10 && e.file.compare(e.file.size() - 10, 10, "teams.json") == 0) && e.isFolder && !e.path.empty()) {
        const bool mine = !e.source.empty();
        const std::string name = std::filesystem::path(e.path).filename().string();
        const std::string dir = mine ? std::filesystem::path(e.path).parent_path().parent_path().string() : std::string();
        const std::string base = !mine ? name : (previewBaseFolder(previewPartnerBase(dir, name)).empty() ? name : previewBaseFolder(previewPartnerBase(dir, name)));
        previewPartnerPictures(previewPartnerArt(dir, name, base), em * 4);
        ImGui::Spacing();
    } else if (e.type == ContentType::Digimon) {
        previewStatic(e.key, e.source, false, em * 9);
        ImGui::TextColored(themeTextMuted(), "%s", tr("The model at rest. Open the form to see it turn and move."));
    } else if (e.type == ContentType::Model) {
        std::string ref;
        if (e.source.empty()) ref = "dw3:digimon/" + e.key.substr(e.key.rfind('/') + 1);
        else ref = e.source + ":" + (e.key.rfind(kModelRefPrefix, 0) == 0 ? e.key.substr(std::strlen(kModelRefPrefix)) : e.key);
        previewStatic(ref, e.source, false, em * 9);
        ImGui::TextColored(themeTextMuted(), "%s", tr("The model at rest. Open it to see it turn and move."));
    }
}

} // namespace

void drawContentSummary(const ContentEntry &e, const ContentIndex *ix) {
    if (e.type == ContentType::Character) { // W12: the main character's parts have their own view
        drawCharacterPart(e);
        return;
    }
    ImGui::AlignTextToFramePadding(); // the chips and the name share one line height
    uiBadge(contentTypeName(e.type), contentTypeColour(e.type));
    ImGui::SameLine();
    uiBadge(originWord(e.origin), e.origin == ContentOrigin::Original ? themeTextMuted() : e.origin == ContentOrigin::Own ? themeOk() : themeWarn());
    ImGui::SameLine();
    uiTextEllipsis(e.title.c_str());
    if (!e.thumb.empty()) { // the picture of the entry, bigger than the row's
        const Thumb *t = thumbGet(e.thumb);
        if (t != nullptr && t->tex != 0 && t->w > 0 && t->h > 0) {
            const float box = ImGui::GetFontSize() * 9, k = std::min(box / static_cast<float>(t->w), box / static_cast<float>(t->h));
            ImGui::Image(static_cast<ImTextureID>(t->tex), ImVec2(static_cast<float>(t->w) * k, static_cast<float>(t->h) * k));
        }
    }
    drawEntryPreview(e); // W28: the partner's pictures, the model of a Digimon or a 3D model entry
    if (uiGridBegin("##content")) {
        uiGridRow(tr("key"));
        uiTextEllipsis(e.key.c_str());
        for (const auto &row : contentSummary(e, ix)) {
            uiGridRow(row.first.c_str());
            uiTextEllipsis(row.second.c_str(), nullptr, row.second.c_str());
        }
        uiGridEnd();
    }
    ImGui::Spacing();
    if (e.type == ContentType::Table) { // W1b: the table editor
        const bool mine = !e.source.empty();
        if (ImGui::Button((std::string(ICON_GRID_2X2 "  ") + (mine ? tr("Edit table...") : tr("View table...")) + "###edittable").c_str())) tableEditorRequest(e.source, e.key);
        if (ImGui::IsItemHovered()) uiTooltipText(mine ? tr("Opens the table with the original values, your changes and the result the game will use.") : tr("Opens the original table to read; a mod's patch of it is edited from the mod."));
        ImGui::Spacing();
    }
    // W2a: the item and technique forms; W2b: the card form (a mod's c<nnn> folder only replaces a picture: no form)
    if (e.type == ContentType::Partner && e.file.size() >= 8 && e.file.compare(e.file.size() - 8, 8, "dna.json") == 0) { // W33b: a DNA pair opens the mod's DNA window
        if (ImGui::Button((std::string(ICON_PENCIL "  ") + tr("Edit DNA pairs...") + "###editdna").c_str())) dnaWindowRequest(e.source, e.member);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the mod's DNA pairs: the two partner forms, the technique and the Digimon that comes out, with a preview and a button that plays the animation in the game."));
        ImGui::Spacing();
    } else if (e.type == ContentType::Partner && !(e.source.empty() == false && e.file.empty())) { // W4: the partner and team forms (a mod's folder with art only replaces pictures: no form)
        const bool mine = !e.source.empty();
        const bool team = e.file.size() >= 10 && e.file.compare(e.file.size() - 10, 10, "teams.json") == 0;
        const char *label = team ? (mine ? tr("Edit team...") : tr("View team...")) : (mine ? tr("Edit partner...") : tr("View partner..."));
        if (ImGui::Button((std::string(contentTypeIcon(e.type)) + "  " + label + "###editpartner").c_str())) partnerEditorRequest(e.source, e.key, team);
        if (ImGui::IsItemHovered()) uiTooltipText(mine ? tr("Opens the form: its forms and the evolution tree with the requirements, the equipment, the texts in every language and the game's own checks.") : tr("Opens the original partner to read; to change one make a new partner in a mod (Partners > New...)."));
        if (mine && !team) { // W5: the gym training timeline
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Gym training...") + "###parttrain").c_str())) artEditorRequest(e.source, ArtTab::Training);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the mod's gym trainings: a timeline of each animation with a live preview."));
        }
        ImGui::Spacing();
    }
    const bool picOnly = e.type == ContentType::Card && !e.source.empty() && e.key.rfind(e.source + ":c", 0) == 0 && e.key.size() == e.source.size() + 5;
    if ((e.type == ContentType::Item || e.type == ContentType::Tech || e.type == ContentType::Card || e.type == ContentType::Digimon) && !picOnly) {
        const bool mine = !e.source.empty();
        const char *label = e.type == ContentType::Item ? (mine ? tr("Edit item...") : tr("View item...")) : e.type == ContentType::Tech ? (mine ? tr("Edit technique...") : tr("View technique...")) : e.type == ContentType::Digimon ? (mine ? tr("Edit Digimon...") : tr("View Digimon...")) : (mine ? tr("Edit card...") : tr("View card..."));
        if (ImGui::Button((std::string(contentTypeIcon(e.type)) + "  " + label + "###editrecord").c_str())) recordEditorRequest(e.source, e.type, e.key);
        if (ImGui::IsItemHovered()) uiTooltipText(mine ? tr("Opens the form: the base's values beside yours, the texts in every language and the game's own checks.") : tr("Opens the original to read; to change it make a new one based on it in a mod (Items, Techniques, Cards or Digimon > New...)."));
        ImGui::Spacing();
    }
    if (e.source.empty() && e.isFolder && !e.path.empty()) { // W27: the game's own sprites and partner art: view the animations, copy them to a mod as a base
        const bool haveMod = gLastModIndex >= 0 && gLastModIndex < modsReportCount();
        const std::string mod = haveMod ? modsReportAt(gLastModIndex)->name : std::string();
        const std::string modDir = haveMod ? modsReportAt(gLastModIndex)->dir : std::string();
        std::error_code ec;
        const bool sprite = e.type == ContentType::Art && e.key.find('/') == std::string::npos && std::filesystem::exists(std::filesystem::path(e.path) / "sprite.json", ec);
        const bool partner = e.type == ContentType::Partner && e.key.find(':') == std::string::npos && e.file.empty();
        if (sprite) {
            if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("View animation...") + "###viewanim").c_str())) artEditorViewOriginalSprite(e.key);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the game's own sprite read-only: its frames, animations and a live preview. Nothing can be saved here."));
            ImGui::SameLine();
        }
        if (sprite || partner) {
            std::string reason;
            if (!haveMod) reason = tr("Pick a mod in the Mods panel first: the copy is made into it.");
            else if (partner && !modHasPartnerFolder(modDir, e.key)) reason = trf("%s has no partners/%s/ folder, so there is nowhere to put the art. Make the partner in that mod first (Partners > New...).", mod.c_str(), e.key.c_str());
            ImGui::BeginDisabled(!reason.empty());
            if (ImGui::Button((std::string(ICON_COPY "  ") + (partner ? tr("Copy art to my mod as a base") : tr("Copy to my mod as a base")) + "###copyorig").c_str())) {
                gPendingCopy.partner = partner;
                gPendingCopy.name = e.key;
                gPendingCopy.mod = mod;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                uiTooltipText(!reason.empty() ? reason.c_str()
                              : partner ? trf("Copies the portrait, icon, field sprite and training art of this partner into %s/partners/%s/. It never overwrites: it refuses if any of those files is already there.", mod.c_str(), e.key.c_str()).c_str()
                                        : trf("Copies the sprite's frames and animations into %s/sprites/%s/, where the game reads a recolour or replacement of it. It never overwrites: it refuses if that folder exists.", mod.c_str(), e.key.c_str()).c_str());
        }
        if (sprite || partner) ImGui::Spacing();
    }
    if (e.type == ContentType::Art && !e.source.empty()) { // W5: import a picture, edit a sprite's animation
        if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Import image...") + "###artimport").c_str())) artEditorRequest(e.source, ArtTab::Import);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Imports a picture of yours into this mod, checked against the loader's rule and reduced to its palette."));
        std::error_code ec;
        if (e.isFolder && std::filesystem::exists(std::filesystem::path(e.path) / "sprite.json", ec) && e.key.find('/') == std::string::npos) {
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Edit animation...") + "###artsprite").c_str())) artEditorShowAnim(e.source, ArtTab::Sprite, e.key);
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the sprite's frames and animations with a live preview."));
        }
        ImGui::Spacing();
    }
    if ((e.type == ContentType::Text || e.type == ContentType::Audio) && (e.source.empty() ? gLastModIndex >= 0 && gLastModIndex < modsReportCount() : true)) { // W6: the texts and sounds window
        const std::string mod = e.source.empty() ? modsReportAt(gLastModIndex)->name : e.source;
        const bool game = e.type == ContentType::Text && gameTextFileOf(e.key.size() > 2 ? e.key.substr(2) : "") >= 0;
        if (e.type == ContentType::Audio || game) {
            const bool text = e.type == ContentType::Text;
            if (ImGui::Button((std::string(contentTypeIcon(e.type)) + "  " + (text ? tr("Edit texts...") : tr("Replace sounds...")) + "###editmedia").c_str())) {
                if (text) mediaEditorShowText(mod, -1, e.key.substr(2), -1);
                else mediaEditorShowAudio(mod, e.key, "");
            }
            if (ImGui::IsItemHovered()) uiTooltipText(text ? tr("Opens this text file: the original lines beside your own, with the check of the box.") : tr("Opens this sound bank: pick a sound, choose a WAV and write it into the mod."));
            ImGui::Spacing();
        }
    }
    if (e.type == ContentType::Model) { // W7: the model.json form and the 3D view (an original opens read-only)
        const bool mine = !e.source.empty();
        const bool byRef = mine && e.key.rfind(kModelRefPrefix, 0) == 0;
        if (ImGui::Button((std::string(ICON_BOX "  ") + (mine && !byRef ? tr("Edit model...") : tr("View model...")) + "###editmodel").c_str())) {
            if (byRef) modelEditorViewByReference(e.source, e.key.substr(std::strlen(kModelRefPrefix)));
            else if (mine) modelEditorRequest(e.source, e.key);
            else modelEditorViewOriginal(std::atoi(e.key.c_str() + e.key.rfind('/') + 1));
        }
        if (ImGui::IsItemHovered()) uiTooltipText(byRef ? tr("This Digimon takes the model of an original fighter by reference: opens it in the 3D view, read-only.") : mine ? tr("Opens the model: the template and effects donors, the motion map and the fill beside the original's, the game's baker lines and a 3D view of the result.") : tr("Opens the original model in the 3D view; to use it in a mod make a model that starts from it (3D models > New model...)."));
        ImGui::Spacing();
    }
    const std::string note = contentEditNote(e.type);
    if (!note.empty()) ImGui::TextWrapped("%s", note.c_str());
    ImGui::Spacing();
    if (!e.path.empty()) {
        if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + (e.isFolder ? tr("Open folder") : tr("Open file")) + "###openentry").c_str())) {
            std::string err;
            gOpenError = openInFileManager(e.path, err) ? "" : err;
        }
        if (ImGui::IsItemHovered()) uiTooltipText(e.path.c_str());
        if (!gOpenError.empty()) ImGui::TextDisabled("%s", gOpenError.c_str());
    }
}
