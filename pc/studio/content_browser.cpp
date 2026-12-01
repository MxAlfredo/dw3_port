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

bool gShotPlus = false; // the screenshot of the "+" menu
int gShotVerb = -1;     // the screenshot of a disabled item's tooltip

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



// "Copy to my mod as a base" (W27): asked by a button in the Inspector, done after the rows are drawn (finishContentActions) because it changes the lists they walk.
struct PendingCopy {
    bool partner = false;
    std::string name, mod;
};
PendingCopy gPendingCopy;

struct PendingBase {
    bool ready = false;
    std::string mod, title;
    ContentType type = ContentType::Item;
    int baseId = 0;
};
PendingBase gPendingBase;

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

// One entry as a two-line row of the shared row model (drawBrowserRow). `flatList`: the detail also says the kind and the source (the search results are mixed).
// A click selects (a stage too: its summary shows in the Inspector); a double-click, Enter or the menu's Open opens the editor in its workspace.
void drawEntryRow(StageBrowser &b, const ContentEntry &e, const StageView *open, bool flatList) {
    const bool isStage = e.type == ContentType::Stage;
    const int modIndex = modIndexOf(e.source);
    bool selected = b.sel.active && b.sel.type == e.type && b.sel.source == e.source && b.sel.key == e.key;
    if (isStage && !b.sel.active) selected = open != nullptr && (e.source.empty() ? open->readOnly && open->name == e.key : open->mod == e.source && open->name == e.key);
    std::string detail = e.detail;
    if (flatList) {
        detail = std::string(contentTypeName(e.type)) + ", " + (e.source.empty() ? std::string(tr("original game")) : e.source) + (e.detail.empty() ? "" : ", " + e.detail);
    }
    if (!isStage && titleIsShared(b, e)) detail = detail.empty() ? e.key : e.key + ", " + detail; // two entries with one name: the key tells them apart
    if (detail.empty()) detail = " ";
    RowSpec row;
    row.id = e.key;
    row.title = e.title;
    row.detail = detail;
    row.tooltip = e.key + "\n" + originWord(e.origin) + (e.source.empty() ? "" : ", " + e.source);
    row.icon = contentTypeIcon(e.type);
    row.iconColour = contentTypeColour(e.type);
    row.selected = selected;
    row.dim = e.source.empty() && e.origin == ContentOrigin::Original;
    row.thumb = e.thumb.empty() ? nullptr : thumbGet(e.thumb);
    row.thumbSlot = e.type == ContentType::Art;
    const std::string menuKey = e.source + ":" + e.key;
    row.openMenu = !b.openMenuOf.empty() && b.openMenuOf == menuKey; // the screenshot shows this row's menu
    if (row.openMenu) b.openMenuOf.clear();
    const RowTarget target = rowTargetOf(e);
    const RowResult r = drawBrowserRow(row, b, target);
    if (r.event == RowEvent::None && r.verb < 0) return;
    if (modIndex >= 0) { // clicking a row of the original game keeps the mod picked: it is where the "+" menu makes things
        b.selectedMod = modIndex;
    }
    if (r.event == RowEvent::Select || r.event == RowEvent::Open) {
        b.sel.active = true;
        b.sel.type = e.type;
        b.sel.source = e.source;
        b.sel.key = e.key;
    }
    if (r.event == RowEvent::Open) rowRun(b, target, RowVerb::Open);
    if (r.verb >= 0) rowRun(b, target, static_cast<RowVerb>(r.verb));
}

void drawRows(StageBrowser &b, const std::vector<int> &shown, const StageView *open, bool flatList) {
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(shown.size()), rowPitch());
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) drawEntryRow(b, b.content.entries[shown[i]], open, flatList);
}

// W14a: the items under collapsible headers of the game's own groups (item_groups.h): "Weapons (124)" and, below it, the type. A mod's groups start open, the game's closed.
void drawItemGroups(StageBrowser &b, const std::vector<int> &shown, const StageView *open, bool fromMod) {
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
                        drawRows(b, kv.second, open, false);
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                } else {
                    drawRows(b, kv.second, open, false);
                }
            }
        }
        ImGui::PopID();
    }
}

// S19: the game's techniques and its attacks apart, as its battle menu has them (Tech and Attack): "Techniques (199)" and "Attacks (244)".
void drawTechGroups(StageBrowser &b, const std::vector<int> &shown, const StageView *open) {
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
            drawRows(b, part, open, false);
        }
        ImGui::PopID();
    }
}

} // namespace

bool contentOriginPasses(ContentOrigin origin, ContentFilter f) {
    switch (f) {
    case ContentFilter::All: return true;
    case ContentFilter::Own: return origin == ContentOrigin::Own;
    case ContentFilter::Original: return origin == ContentOrigin::Original;
    case ContentFilter::Changed: return origin == ContentOrigin::Changed;
    }
    return true;
}

int drawRowVerbItems(const StageBrowser &b, const RowTarget &target) {
    int picked = -1;
    const RowVerbs verbs = rowVerbs(b, target);
    static const char *const kKeys[kRowVerbCount] = {"Enter", nullptr, "Ctrl+D", "F2", "Del", nullptr, nullptr, nullptr};
    for (int i = 0; i < kRowVerbCount; i++) {
        if (i == static_cast<int>(RowVerb::Delete) || i == static_cast<int>(RowVerb::ShowUsages)) ImGui::Separator();
        const VerbState &st = verbs[static_cast<size_t>(i)];
        const std::string text = rowVerbText(static_cast<RowVerb>(i), target) + "###v" + std::to_string(i);
        if (ImGui::MenuItem(text.c_str(), kKeys[i], false, st.enabled)) picked = i;
        if (!st.enabled && !st.reason.empty() && (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || gShotVerb == i)) uiTooltipText(st.reason.c_str());
    }
    return picked;
}

RowResult drawBrowserRow(const RowSpec &row, const StageBrowser &b, const RowTarget &target) {
    RowResult out;
    ImGui::PushID(row.id.c_str());
    bool right = false, opened = false;
    if (row.dim) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.6f);
    const bool clicked = uiTwoLineRow("##row", row.icon, &row.iconColour, row.title, row.detail, row.selected, row.tooltip, &right, row.thumb, row.thumbSlot, &opened);
    if (row.dim) ImGui::PopStyleVar();
    if (right || row.openMenu) ImGui::OpenPopup("rowctx");
    // The keys act on the selected row while its browser has the focus (and no text box is being typed in).
    RowVerb key = RowVerb::Open;
    bool keyed = false;
    if (row.selected && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) key = RowVerb::Rename, keyed = true;
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) key = RowVerb::Delete, keyed = true;
        else if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) key = RowVerb::Duplicate, keyed = true;
        else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) opened = true;
    }
    if (ImGui::BeginPopup("rowctx")) {
        out.verb = drawRowVerbItems(b, target);
        ImGui::EndPopup();
    }
    if (keyed && out.verb < 0 && rowVerbs(b, target)[static_cast<size_t>(key)].enabled) out.verb = static_cast<int>(key);
    if (out.verb == static_cast<int>(RowVerb::Open)) {
        out.verb = -1;
        opened = true;
    }
    out.event = opened ? RowEvent::Open : clicked || right || out.verb >= 0 ? RowEvent::Select : RowEvent::None;
    ImGui::PopID();
    return out;
}

void contentBrowserShotPlus() { gShotPlus = true; }
void contentBrowserShotVerb(int verb) { gShotVerb = verb; }

void drawNewMenuButton(StageBrowser &b, Workspace w) {
    const std::vector<NewKind> kinds = newKindsFor(w);
    const std::string mod = newTargetMod(b);
    if (ImGui::Button(ICON_PLUS "###newmenu") || gShotPlus) ImGui::OpenPopup("newmenu");
    gShotPlus = false;
    if (ImGui::IsItemHovered()) uiTooltipText(mod.empty() ? tr("Makes something new in a mod: pick the mod in the Mods browser first.") : trf("Makes something new in %s.", mod.c_str()).c_str());
    if (!ImGui::BeginPopup("newmenu")) return;
    if (ImGui::MenuItem((std::string(ICON_PACKAGE "  ") + tr("New mod...") + "###newmod").c_str())) { // (the Mods browser's one way to start a mod; Install mod... is File's)
        b.action = BrowserAction();
        b.action.act = BrowserAct::NewMod;
    }
    if (!kinds.empty()) ImGui::Separator();
    for (NewKind k : kinds) {
        const std::string why = newKindReason(b, k);
        const std::string text = std::string(newKindIcon(k)) + "  " + tr(newKindLabel(k)) + "###n" + std::to_string(static_cast<int>(k));
        if (ImGui::MenuItem(text.c_str(), nullptr, false, why.empty())) newKindRun(b, k, mod);
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(why.c_str());
    }
    ImGui::EndPopup();
}

void drawNewTablePopup(StageBrowser &b) {
    if (b.wantNewTable) {
        ImGui::OpenPopup("newtable");
        b.wantNewTable = false;
    }
    if (!ImGui::BeginPopup("newtable")) return;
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

void drawContentBar(StageBrowser &b) {
    drawContentFilterBar(b.search, sizeof b.search, b.filter, tr("Search all content..."));
    if (!b.notice.empty()) ImGui::TextWrapped("%s", b.notice.c_str());
    ImGui::Dummy(ImVec2(0, themeSpace(1)));
}

void drawContentFilterBar(char *search, size_t cap, ContentFilter &filter, const char *hint) {
    struct Chip { ContentFilter f; const char *label, *tip; };
    const Chip chips[] = {
        {ContentFilter::All, TR_NOOP("Everything"), TR_NOOP("Everything: the mods' content and the game's.")},
        {ContentFilter::Own, TR_NOOP("Own"), TR_NOOP("Own: what the mods add (new stages, items, partners...).")},
        {ContentFilter::Original, TR_NOOP("Original"), TR_NOOP("Original: the game's own content.")},
        {ContentFilter::Changed, TR_NOOP("Changed"), TR_NOOP("Changed: what a mod replaces or patches of the original game (a table, an original stage...).")},
    };
    // One line: the search box and a compact filter list (four chips wrapped onto a second line in a narrow dock).
    const float comboW = ImGui::CalcTextSize(tr("Everything")).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetFrameHeight() + ImGui::GetFontSize();
    ImGui::SetNextItemWidth(std::max(ImGui::GetFontSize() * 6, ImGui::GetContentRegionAvail().x - comboW - ImGui::GetStyle().ItemSpacing.x));
    ImGui::InputTextWithHint("##contentsearch", (std::string(ICON_SEARCH "  ") + hint).c_str(), search, cap);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(comboW);
    const Chip *current = &chips[0];
    for (const Chip &c : chips)
        if (c.f == filter) current = &c;
    if (ImGui::BeginCombo("##contentfilter", tr(current->label))) {
        for (const Chip &c : chips) {
            if (ImGui::Selectable(trId(c.label), c.f == filter)) filter = c.f;
            if (ImGui::IsItemHovered()) uiTooltipText(tr(c.tip));
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr(current->tip));
}

namespace {

// One kind's node with its rows. `name`/`icon` label it (a kind can have two nodes: the partners and the teams); `key` keeps the ImGui ids apart.
void drawTypeNode(StageBrowser &b, const std::string &source, int modIndex, ContentType t, const std::vector<int> &shown, const char *name, const char *icon, int key, const StageView *open) {
    if (shown.empty()) return;
    ImGui::PushID(key);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (t == ContentType::Stage && modIndex >= 0) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    const std::string nodeKey = source + "\n" + std::to_string(static_cast<int>(t));
    const bool menuHere = t == ContentType::Stage && !b.openMenuOf.empty() && b.openMenuOf.rfind(source + ":", 0) == 0;
    if (b.openNodeOf == nodeKey || menuHere) ImGui::SetNextItemOpen(true);
    const std::string label = std::string(icon) + "  " + name + "  (" + std::to_string(shown.size()) + ")###type";
    const bool openNode = ImGui::TreeNodeEx(label.c_str(), flags);
    if (b.recordNodes) b.drawnNodes.push_back(source + "|" + name);
    if (openNode) {
        if (t == ContentType::Item) drawItemGroups(b, shown, open, modIndex >= 0);
        else if (t == ContentType::Tech) drawTechGroups(b, shown, open);
        else drawRows(b, shown, open, false);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

} // namespace

// A team is three partners, so it belongs to none of them: the teams are their own node next to the partners, and no row of the Partners node is a team.
void drawContentType(StageBrowser &b, const std::string &source, int modIndex, ContentType t, const StageView *open) {
    if (t == ContentType::Model) return; // a Digimon's model is a section of the Digimon (its form's 3D view); Battle opens it from its own browser's Digimon list
    std::vector<int> shown;
    for (int i : contentGroup(b.content, source, t))
        if (contentPasses(b.content.entries[i], b.filter)) shown.push_back(i);
    if (t != ContentType::Partner) {
        drawTypeNode(b, source, modIndex, t, shown, contentTypeName(t), contentTypeIcon(t), static_cast<int>(t), open);
        return;
    }
    std::vector<int> partners, teams;
    for (int i : shown) (contentIsTeam(b.content.entries[static_cast<size_t>(i)]) ? teams : partners).push_back(i);
    drawTypeNode(b, source, modIndex, t, partners, contentTypeName(t), contentTypeIcon(t), static_cast<int>(t), open);
    drawTypeNode(b, source, modIndex, t, teams, tr("Teams"), ICON_USER, 100 + static_cast<int>(t), open);
}

void drawContentSearch(StageBrowser &b, const StageView *open) {
    std::vector<int> found = contentFind(b.content, b.search, b.filter);
    found.erase(std::remove_if(found.begin(), found.end(), [&](int i) { return b.content.entries[static_cast<size_t>(i)].type == ContentType::Model; }), found.end()); // (the models are sections of the Digimon, see drawContentType)
    if (found.empty()) {
        uiEmptyHint(ICON_SEARCH, tr("Nothing matches. Try another word or another filter."));
        return;
    }
    ImGui::TextDisabled("%s", trf("%d results", static_cast<int>(found.size())).c_str());
    drawRows(b, found, open, true);
}

void contentBrowserCopyOriginal(bool partner, const std::string &name, const std::string &mod) {
    gPendingCopy.partner = partner;
    gPendingCopy.name = name;
    gPendingCopy.mod = mod;
}

void contentBrowserCreateFromBase(const std::string &mod, ContentType type, int baseId, const std::string &title) {
    gPendingBase.ready = true;
    gPendingBase.mod = mod;
    gPendingBase.type = type;
    gPendingBase.baseId = baseId;
    gPendingBase.title = title;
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
    bool picked = recordNewTake(pick);
    if (!picked && gPendingBase.ready) { // "Copy to my mod" on an original item, technique or card: a new one based on it, named after it
        picked = true;
        pick.mod = gPendingBase.mod;
        pick.type = gPendingBase.type;
        pick.baseId = gPendingBase.baseId;
        pick.key = recordSuggestKey(pick.mod, pick.type, gPendingBase.title, pick.baseId);
    }
    gPendingBase = PendingBase();
    if (picked) { // W2a: "New item..." / "New technique..."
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

void drawContentSummary(const ContentEntry &e, const ContentIndex *ix, StageBrowser *b) {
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
    if (b != nullptr && e.type != ContentType::Stage) { // the row's Open (double-click does the same): the only button, so there is one way to open anything
        if (ImGui::SmallButton((std::string(ICON_ARROW_UP_RIGHT "  ") + tr("Open") + "###openentry").c_str())) rowRun(*b, rowTargetOf(e), RowVerb::Open);
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens its editor (double-click the row or press Enter does the same). Right-click the row for Duplicate, Rename, Delete and more."));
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
    const std::string note = contentEditNote(e.type);
    if (!note.empty()) ImGui::TextWrapped("%s", note.c_str());
    ImGui::Spacing();
}
