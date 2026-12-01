// The Scene tree; see scene_tree.h.
#include "scene_tree.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "i18n.h"
#include "icons.h"
#include "edit_commands.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "layer_colors.h"
#include "modes.h"
#include "panels.h"
#include "pieces.h"
#include "places.h"
#include "theme.h"
#include "ui_scale.h"
#include "tool_input.h"
#include "ui_widgets.h"

const char *const kSceneWindow = TR_NOOP("Scene");

// ---- the model: what the tree lists (no ImGui) ------------------------------------------------------------------------------------

const char *sceneGroupName(SceneGroupId id) {
    switch (id) {
    case SceneGroupId::Spawns: return tr("Spawn points");
    case SceneGroupId::Actors: return tr("Actors");
    case SceneGroupId::Exits: return tr("Exits");
    case SceneGroupId::Events: return tr("Events");
    case SceneGroupId::Battles: return tr("Battle zones");
    case SceneGroupId::Objects: return tr("Map elements");
    case SceneGroupId::HiddenSpots: return tr("Kick trees");
    case SceneGroupId::Pieces: return tr("Pieces");
    }
    return "";
}

ItemKind sceneGroupKind(SceneGroupId id) {
    switch (id) {
    case SceneGroupId::Spawns: return ItemKind::Spawn;
    case SceneGroupId::Actors: return ItemKind::Actor;
    case SceneGroupId::Exits: return ItemKind::Slot;
    case SceneGroupId::Events: return ItemKind::Event;
    case SceneGroupId::Battles: return ItemKind::Battle;
    case SceneGroupId::HiddenSpots: return ItemKind::HiddenSpot;
    default: return ItemKind::Object;
    }
}

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// True when the item's id, its short name or its kind's name has `needle` (already lower case); an empty needle matches everything.
bool itemMatches(const StageView &v, ItemRef r, const std::string &needle) {
    if (needle.empty()) return true;
    const CoreItem *it = itemOf(v, r);
    if (it == nullptr) return false;
    std::string hay = std::string(it->id != nullptr ? it->id : "") + " " + itemName(v, r, false) + " " + itemKindLabel(v, r);
    return lower(hay).find(needle) != std::string::npos;
}

} // namespace

std::vector<SceneGroup> sceneTreeBuild(const StageView &v, const std::string &search) {
    const std::string needle = lower(search);
    std::vector<SceneGroup> out;
    auto addList = [&](SceneGroupId id, ItemKind kind, const CoreItemList &list, bool kickTrees, bool keepAll) {
        SceneGroup &g = out.back();
        for (int i = 0; i < list.n; i++) {
            if (!keepAll && isKickTreeObject(list.v[i]) != kickTrees) continue;
            g.total++;
            SceneEntry e;
            e.ref = ItemRef{kind, i};
            if (itemMatches(v, e.ref, needle)) g.entries.push_back(e);
        }
        (void)id;
    };
    const SceneGroupId order[] = {SceneGroupId::Spawns, SceneGroupId::Actors, SceneGroupId::Exits, SceneGroupId::Events, SceneGroupId::Battles, SceneGroupId::Objects, SceneGroupId::Pieces, SceneGroupId::HiddenSpots};
    for (SceneGroupId id : order) {
        out.emplace_back();
        out.back().id = id;
        switch (id) {
        case SceneGroupId::Spawns: addList(id, ItemKind::Spawn, v.stage.spawns, false, true); break;
        case SceneGroupId::Actors: addList(id, ItemKind::Actor, v.stage.actors, false, true); break;
        case SceneGroupId::Exits: addList(id, ItemKind::Slot, v.stage.slots, false, true); break;
        case SceneGroupId::Events: addList(id, ItemKind::Event, v.stage.events, false, true); break;
        case SceneGroupId::Battles: addList(id, ItemKind::Battle, v.stage.battles, false, true); break;
        case SceneGroupId::Objects: addList(id, ItemKind::Object, v.stage.objects, false, false); break; // the kick trees an original stage has as objects are hidden spots
        case SceneGroupId::HiddenSpots:
            addList(id, ItemKind::HiddenSpot, v.stage.hiddenSpots, false, true);
            addList(id, ItemKind::Object, v.stage.objects, true, false);
            break;
        case SceneGroupId::Pieces: {
            for (const PieceRecord &r : pieceRecords(v)) {
                SceneEntry e;
                e.piece = true;
                e.recordId = r.id;
                e.px = r.bounds.x;
                e.py = r.bounds.y;
                e.pw = r.bounds.w;
                e.ph = r.bounds.h;
                out.back().total++;
                if (needle.empty() || lower(sceneEntryTitle(v, e) + " " + r.id + " " + tr("Piece")).find(needle) != std::string::npos) out.back().entries.push_back(e);
            }
            break;
        }
        }
    }
    return out;
}

bool sceneShowAll() { return uiPrefShowAll(); }
void sceneSetShowAll(bool on) { uiPrefSetShowAll(on); }

namespace {

// The groups the mode owns, in tree order; null for a mode that owns nothing of the stage (it lists everything).
const std::vector<SceneGroupId> *groupsOf(Mode m) {
    static const std::vector<SceneGroupId> terrain, objects = {SceneGroupId::Objects, SceneGroupId::Pieces, SceneGroupId::HiddenSpots},
                                           events = {SceneGroupId::Spawns, SceneGroupId::Actors, SceneGroupId::Exits, SceneGroupId::Events, SceneGroupId::Battles};
    switch (m) {
    case Mode::Terrain: return &terrain;
    case Mode::Objects: return &objects;
    case Mode::Events: return &events;
    default: return nullptr;
    }
}

} // namespace

bool sceneLayersShownIn(Mode m, bool showAll) { return showAll || m == Mode::Terrain || groupsOf(m) == nullptr; }

std::vector<SceneGroup> sceneTreeBuildFor(const StageView &v, const std::string &search, Mode m, bool showAll) {
    std::vector<SceneGroup> all = sceneTreeBuild(v, search);
    const std::vector<SceneGroupId> *own = groupsOf(m);
    if (showAll || own == nullptr) return all;
    std::vector<SceneGroup> out;
    for (SceneGroup &g : all)
        if (std::find(own->begin(), own->end(), g.id) != own->end()) out.push_back(std::move(g));
    return out;
}

bool sceneKindShown(ItemKind kind) {
    if (sceneShowAll()) return true;
    const std::vector<SceneGroupId> *own = groupsOf(currentMode());
    if (own == nullptr) return true;
    for (SceneGroupId id : *own)
        if (sceneGroupKind(id) == kind) return true;
    return false;
}

std::string sceneEntryTitle(const StageView &v, const SceneEntry &e) {
    if (e.piece) {
        const PieceRecord *r = nullptr;
        const std::vector<PieceRecord> list = pieceRecords(v);
        r = pieceRecordFind(list, e.recordId);
        return r != nullptr ? pieceRecordTitle(*r) + " (" + r->id + ")" : std::string(tr("Piece"));
    }
    const CoreItem *it = itemOf(v, e.ref);
    if (it == nullptr) return "";
    if (e.ref.kind == ItemKind::HiddenSpot) return trf("Kick tree %d", e.ref.index + 1);
    const std::string name = itemName(v, e.ref);
    if (!name.empty()) return it->id != nullptr ? name + " (" + it->id + ")" : name;
    if (e.ref.kind == ItemKind::Object) return trf("Map element %d", e.ref.index + 1); // W31a: the generated id (deco-1) is a file name; the id stays searchable and shows in the Inspector
    if (it->id != nullptr) return it->id;
    return "#" + std::to_string(e.ref.index);
}

bool sceneEntrySelected(const StageView &v, const SceneEntry &e) {
    if (e.piece) return v.pieceSelected && v.selected.kind == ItemKind::None && v.pieceSelId == e.recordId;
    return v.selected == e.ref;
}

void sceneSelect(StageView &v, const SceneEntry &e) {
    if (e.piece) {
        pieceSelectRecord(v, e.recordId);
        return;
    }
    v.selected = e.ref;
    v.pieceSelected = false;
}

bool sceneCentre(StageView &v, const SceneEntry &e) {
    float x = 0, y = 0;
    if (e.piece) {
        x = static_cast<float>(e.px) + static_cast<float>(e.pw) * 0.5f;
        y = static_cast<float>(e.py) + static_cast<float>(e.ph) * 0.5f;
    } else if (!itemCentre(v, e.ref, &x, &y)) {
        return false;
    }
    v.centreX = x;
    v.centreY = y;
    v.centrePending = true;
    return true;
}

bool sceneDelete(StageView &v, const SceneEntry &e) {
    if (e.piece) {
        std::string why;
        if (v.readOnly || v.patch) return false;
        std::unique_ptr<EditCommand> cmd = makeRemovePieceCommand(v, e.recordId, why);
        if (cmd == nullptr) return false;
        v.history.run(v, std::move(cmd));
        v.pieceSelected = false;
        return true;
    }
    if (itemOf(v, e.ref) == nullptr || !itemDeletable(v, e.ref)) return false;
    requestDeleteItem(v, e.ref); // asks first when other items mention the id
    return true;
}

void sceneSetLayerVisible(StageView &v, LayerId id, bool visible) { v.layers[id].visible = visible; }

// ---- the panel -----------------------------------------------------------------------------------------------------------------------

namespace {

char gSearch[96] = "";

// The width of one of the small controls at the right edge of a row (eye, lock, options).
float slotWidth() { return ImGui::GetFontSize() * 1.45f; }

// Where the control `slot` (0 = the rightmost) starts, in window coordinates.
float slotX(int slot) { return ImGui::GetWindowContentRegionMax().x - slotWidth() * static_cast<float>(slot + 1); }

// A flat icon button at the right edge of the row that starts at window y `rowY`; `on` colours it with the accent. True when clicked.
bool rowIcon(const char *id, const char *icon, int slot, float rowY, bool on, const char *tip) {
    ImGui::SetCursorPos(ImVec2(slotX(slot), rowY));
    const bool hit = ImGui::InvisibleButton(id, ImVec2(slotWidth(), ImGui::GetFrameHeight()));
    const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    ImVec4 col = on ? themeAccent() : themeTextMuted();
    if (!on) col.w = 0.55f;
    if (ImGui::IsItemHovered()) {
        col = themeText();
        if (tip != nullptr) ImGui::SetTooltip("%s", tip);
    }
    const ImVec2 sz = ImGui::CalcTextSize(icon);
    ImGui::GetWindowDrawList()->AddText(ImVec2(lo.x + (hi.x - lo.x - sz.x) * 0.5f, lo.y + (hi.y - lo.y - sz.y) * 0.5f), ImGui::GetColorU32(col), icon);
    return hit;
}

// The eye: open when the thing shows, crossed out when hidden.
bool rowEye(const char *id, int slot, float rowY, bool shown, const char *tipHide, const char *tipShow) {
    return rowIcon(id, shown ? ICON_EYE : ICON_EYE_OFF, slot, rowY, shown, shown ? tipHide : tipShow);
}

// An icon in the colour of its family, then the text, inside the row [lo, hi) (the text is cut where the row's controls start).
void rowLabel(ImVec2 lo, float height, float rightLimit, const char *icon, const ImVec4 &colour, const std::string &text, bool dim) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float em = ImGui::GetFontSize();
    const float y = lo.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
    float x = lo.x;
    if (icon != nullptr && icon[0] != '\0') {
        dl->AddText(ImVec2(x, y), themeU32(colour), icon);
        x += em * 1.45f;
    }
    // cut with "..." where the row's controls start, so a narrow panel still says what the row is
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(dim ? ImGuiCol_TextDisabled : ImGuiCol_Text));
    ImGui::RenderTextEllipsis(dl, ImVec2(x, y), ImVec2(rightLimit - em * 0.25f, y + ImGui::GetTextLineHeight()), rightLimit - em * 0.25f, text.c_str(), nullptr, nullptr);
    ImGui::PopStyleColor();
}

// What a value of a layer does in the game, in words (the legend's tooltip).
std::string valueAbout(LayerId id, int value) {
    if (id == LAYER_FLOOR || id == LAYER_FLOOR1) {
        if (value == 0) return tr("Closed: blocks walking (walls, water, trees).");
        if (value == 1) return tr("Flat: normal ground.");
        if (value >= 2 && value <= 7) return tr("Ramp: the player walks diagonally, like on stairs or ramps (draw the stairs under it). It does not block. Rises going east.");
        if (value >= 16 && value <= 23) return tr("Mirrored ramp: the player walks diagonally, like on stairs or ramps (draw the stairs under it). It does not block. Rises going west.");
        return tr("A value the game has no meaning for.");
    }
    if (id == LAYER_AREAS) return tr("Battle zone: the battles here use the battle entry that names this number.");
    if (id == LAYER_TRIGGERS) return trf("Stepping on or pressing here runs exit %d.", value & 31);
    return "";
}

// One swatch and its label on a line that wraps when the window is narrow.
void legendEntry(Rgba c, const char *label, bool &first, const std::string &about) {
    float need = ImGui::GetTextLineHeight() + ImGui::CalcTextSize(label).x + ImGui::GetStyle().ItemSpacing.x * 2;
    float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (!first && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + need <= right) ImGui::SameLine();
    first = false;
    ImGui::ColorButton(label, ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker | ImGuiColorEditFlags_NoAlpha,
                       ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
    ImGui::SameLine();
    ImGui::TextUnformatted(label);
    if (!about.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", about.c_str());
}

// The values a layer holds, as the legend of its popup.
void drawLegend(LayerId id, const LayerTexture &l) {
    bool first = true;
    for (int value : l.present) {
        if (id != LAYER_FLOOR && id != LAYER_FLOOR1 && value == 0) continue; // 0 is "nothing" in areas and triggers
        char label[48];
        layerValueLabel(id, value, label, sizeof label);
        legendEntry(layerColor(id, value), label, first, valueAbout(id, value));
    }
    if (first) ImGui::TextDisabled("%s", tr("empty"));
}

// The legend on hover: one value a line, no wrapping (a tooltip has no width to wrap to).
void tooltipLegend(LayerId id, const LayerTexture &l) {
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(layerName(id));
    ImGui::TextDisabled("%s %d%%", tr("Opacity"), static_cast<int>(l.opacity * 100.0f + 0.5f));
    bool any = false;
    for (int value : l.present) {
        if (id != LAYER_FLOOR && id != LAYER_FLOOR1 && value == 0) continue;
        char label[48];
        layerValueLabel(id, value, label, sizeof label);
        const Rgba c = layerColor(id, value);
        ImGui::ColorButton(label, ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker | ImGuiColorEditFlags_NoAlpha,
                           ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
        ImGui::SameLine();
        ImGui::TextUnformatted(label);
        any = true;
    }
    if (!any && id != LAYER_BACKGROUND) ImGui::TextDisabled("%s", tr("empty"));
    ImGui::EndTooltip();
}

// One marker of the legend: its chip (the icon and colour it has on the map) and its name, wrapping to the next line when the window is narrow.
void markerEntry(const char *icon, const ImVec4 &colour, const char *name, bool &first) {
    const float side = ImGui::GetTextLineHeight() * 1.5f;
    const float need = side + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize(name).x + ImGui::GetStyle().ItemSpacing.x * 2;
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (!first && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + need <= right) ImGui::SameLine();
    first = false;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(side, side));
    uiIconChip(ImGui::GetWindowDrawList(), ImVec2(p.x + side * 0.5f, p.y + side * 0.5f), icon, themeU32(colour), side * 0.5f);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
}

// What every marker of the map means: by family, the places of the stage's slots and the other kinds.
void drawMarkerLegend() {
    const ColourFamily families[] = {ColourFamily::Movement, ColourFamily::Character, ColourFamily::Combat, ColourFamily::Resource, ColourFamily::Script, ColourFamily::Object, ColourFamily::Neutral};
    const ItemKind kinds[] = {ItemKind::Spawn, ItemKind::Actor, ItemKind::Battle, ItemKind::HiddenSpot, ItemKind::Event, ItemKind::Object};
    for (ColourFamily f : families) {
        bool first = true;
        auto header = [&] {
            if (!first) return;
            themePushCaption();
            ImGui::TextColored(themeFamilyColour(f), "%s", themeFamilyName(f));
            themePopText();
        };
        bool any = false;
        for (PlaceKind pk : allPlaceKinds()) {
            const PlaceInfo pi = placeInfo(pk);
            if (pi.family != f) continue;
            if (!any) header();
            any = true;
            markerEntry(pi.icon, pi.colourF, pi.label, first);
        }
        for (ItemKind k : kinds) {
            if (themeKindFamily(k) != f) continue;
            if (!any) header();
            any = true;
            markerEntry(themeKindIcon(k), themeKindColour(k), kindPlural(k), first);
        }
    }
}

// The View popup (the gear): how the ids are shown beside the items and what every marker means.
void drawViewPopup(StageView &v) {
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 22, 0));
    if (!ImGui::BeginPopup("##sceneview")) return;
    const char *const kLabelModes[] = {tr("Auto"), tr("All"), tr("None")};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::Combo(trId("Labels"), &v.labelMode, kLabelModes, 3);
    ImGui::SameLine();
    uiHelpMarker(tr("The ids beside the items. Auto: the selected and hovered items, and all of them from zoom 100%."));
    ImGui::SeparatorText(tr("Markers"));
    drawMarkerLegend();
    ImGui::EndPopup();
}

// One layer: the name (the legend on hover) and, at the right, the options (opacity), the lock and the eye.
void drawLayerRow(StageView &v, LayerId id) {
    LayerTexture &l = v.layers[id];
    const bool absent = l.tiles.empty();
    if (id == LAYER_FLOOR1 && absent) return; // most stages have no second floor
    ImGui::PushID(static_cast<int>(id));
    const float rowY = ImGui::GetCursorPosY(), h = ImGui::GetFrameHeight();
    const float childX = ImGui::GetCursorScreenPos().x + std::max(0.0f, ImGui::GetTreeNodeToLabelSpacing() - ImGui::GetStyle().IndentSpacing); // the tree's indent: under the group's icon, past its arrow (the Selectable's rect starts at the window's edge)
    ImGui::Selectable("##row", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, h));
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const ImVec2 lo = ImGui::GetItemRectMin();
    const bool paintable = (id == LAYER_FLOOR || id == LAYER_AREAS) && !v.readOnly && !v.patch; // the two planes the brushes paint, on a stage that can be painted
    rowLabel(ImVec2(childX, lo.y), h, ImGui::GetWindowPos().x + slotX(2), ICON_LAYERS, themeTextMuted(), layerName(id), absent || !l.visible);
    ImGui::BeginDisabled(absent);
    if (rowIcon("##opt", ICON_ELLIPSIS, 2, rowY, false, tr("Opacity and legend"))) ImGui::OpenPopup("##opacity");
    if (paintable && rowIcon("##lock", ICON_LOCK, 1, rowY, l.locked, l.locked ? tr("Unlock this layer: the brush paints it again") : tr("Lock this layer: the brush does not paint it"))) l.locked = !l.locked;
    if (rowEye("##eye", 0, rowY, l.visible && !absent, tr("Hide this layer"), tr("Show this layer"))) l.visible = !l.visible;
    ImGui::EndDisabled();
    if (hovered && !absent && !ImGui::IsPopupOpen("##opacity")) tooltipLegend(id, l);
    else if (hovered && absent) ImGui::SetTooltip("%s", tr("not in this stage"));
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 18, 0));
    if (ImGui::BeginPopup("##opacity")) {
        ImGui::TextUnformatted(layerName(id));
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::SliderFloat("##opacity", &l.opacity, 0.0f, 1.0f, tr("Opacity %.0f%%"), ImGuiSliderFlags_NoInput);
        if (id != LAYER_BACKGROUND) {
            ImGui::Separator();
            drawLegend(id, l);
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

// The tool that places an item of a kind: the mode that has it is the mode the item belongs to.
Tool toolOfKind(ItemKind kind) {
    switch (kind) {
    case ItemKind::Spawn: return Tool::Spawn;
    case ItemKind::Slot: return Tool::Exit;
    case ItemKind::Actor:
    case ItemKind::Event: return Tool::Actor;
    case ItemKind::Battle: return Tool::AreaBrush;
    case ItemKind::HiddenSpot: return Tool::HiddenSpot;
    case ItemKind::Object: return Tool::Piece;
    default: return Tool::Select;
    }
}

// A click on a row selects it and, when the row belongs to another mode (the tree shows every kind with "Show all"), switches to that mode, so its tools
// and Inspector are the ones that edit it.
void selectRow(StageView &v, const SceneEntry &e) {
    sceneSelect(v, e);
    const Tool t = e.piece ? Tool::Piece : toolOfKind(e.ref.kind);
    if (t != Tool::Select && !modeHasTool(currentMode(), t)) setMode(modeFor(t));
}

// One item or piece: its icon and text; a click selects, a double click centres, the right-click menu has Centre and Delete.
void drawEntryRow(StageView &v, const SceneEntry &e, int index) {
    ImGui::PushID(index);
    const float h = ImGui::GetFrameHeight();
    const bool selected = sceneEntrySelected(v, e);
    const float childX = ImGui::GetCursorScreenPos().x + std::max(0.0f, ImGui::GetTreeNodeToLabelSpacing() - ImGui::GetStyle().IndentSpacing); // the tree's indent: under the group's icon, past its arrow (the Selectable's rect starts at the window's edge)
    ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, h));
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        selectRow(v, e);
        sceneCentre(v, e);
    } else if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        selectRow(v, e);
    }
    const ImVec2 lo = ImGui::GetItemRectMin();
    const ItemKind kind = e.piece ? ItemKind::Object : e.ref.kind;
    const char *icon = e.piece ? ICON_PACKAGE : themeKindIcon(kind);
    const ImVec4 colour = e.piece ? themeFamilyColour(ColourFamily::Object) : themeKindColour(kind);
    const bool locked = !e.piece && itemLocked(v, e.ref);
    rowLabel(ImVec2(childX, lo.y), h, ImGui::GetItemRectMax().x, icon, colour, sceneEntryTitle(v, e), locked);
    if (ImGui::BeginPopupContextItem("##ctx")) {
        if (ImGui::MenuItem(trId("Centre on the map"))) sceneCentre(v, e);
        const bool canDelete = e.piece ? !v.readOnly && !v.patch : itemDeletable(v, e.ref);
        if (ImGui::MenuItem(trId("Delete"), "Del", false, canDelete)) sceneDelete(v, e);
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

// One group: the arrow, the kind's icon and name with its count, the eye at the right; its rows under it.
void drawGroup(StageView &v, const SceneGroup &g, bool searching) {
    if (searching && g.entries.empty()) return;
    const ItemKind kind = sceneGroupKind(g.id);
    const bool hasEye = g.id != SceneGroupId::Pieces;
    ImGui::PushID(static_cast<int>(g.id));
    const float rowY = ImGui::GetCursorPosY(), h = ImGui::GetFrameHeight();
    std::string count = searching ? std::to_string(g.entries.size()) + "/" + std::to_string(g.total) : std::to_string(g.total);
    if (searching) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    ImGui::AlignTextToFramePadding();
    const bool open = ImGui::TreeNodeEx("##group", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_DefaultOpen, "%s", "");
    const ImVec2 lo = ImGui::GetItemRectMin();
    const float labelX = lo.x + ImGui::GetTreeNodeToLabelSpacing();
    const ImVec4 colour = g.id == SceneGroupId::Pieces ? themeFamilyColour(ColourFamily::Object) : themeKindColour(kind);
    rowLabel(ImVec2(labelX, lo.y), h, ImGui::GetWindowPos().x + slotX(0), g.id == SceneGroupId::Pieces ? ICON_PACKAGE : themeKindIcon(kind), colour, std::string(sceneGroupName(g.id)) + "  " + count, g.total == 0);
    if (hasEye) {
        bool &shown = v.showOverlay[static_cast<int>(kind)];
        if (rowEye("##eye", 0, rowY, shown, tr("Hide these on the map"), tr("Show these on the map"))) shown = !shown;
    }
    if (open) {
        for (size_t i = 0; i < g.entries.size(); i++) drawEntryRow(v, g.entries[i], static_cast<int>(i));
        if (g.entries.empty() && !searching) {
            ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
            ImGui::TextUnformatted(g.total == 0 ? tr("none") : "");
            ImGui::PopStyleColor();
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

} // namespace

void drawScenePanel(StageView *v) {
    if (!panelOpen(PANEL_SCENE)) return;
    ImGui::Begin(trId(kSceneWindow));
    if (v == nullptr) {
        uiEmptyHint(ICON_LAYERS, tr("Open a stage to see its scene."));
        ImGui::End();
        return;
    }
    static std::string lastStage;
    const std::string key = v->mod + ":" + v->name;
    if (key != lastStage) { // another stage: the search starts empty
        lastStage = key;
        gSearch[0] = '\0';
    }
    // The stage and the view options (the gear).
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    const float gear = ImGui::GetFrameHeight();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", ICON_MAP_PIN);
    ImGui::SameLine();
    window->ContentRegionRect.Max.x -= gear + ImGui::GetStyle().ItemSpacing.x; // the name never runs under the gear
    uiTextEllipsis(key.c_str());
    window->ContentRegionRect.Max.x += gear + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine();
    if (ImGui::Button(ICON_SETTINGS "##view", ImVec2(gear, gear))) ImGui::OpenPopup("##sceneview");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("View options: the ids beside the items and the markers' legend"));
    drawViewPopup(*v);
    {   // the search and, beside it, "Show all": by default the tree lists only what belongs to the mode
        const float showW = ImGui::CalcTextSize(tr("Show all")).x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x * 2;
        ImGui::SetNextItemWidth(-(showW + ImGui::GetStyle().ItemSpacing.x));
        ImGui::InputTextWithHint("##scenesearch", tr("Search the scene..."), gSearch, sizeof gSearch);
        ImGui::SameLine();
        bool all = sceneShowAll();
        if (ImGui::Checkbox(trId("Show all"), &all)) sceneSetShowAll(all);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Off: the tree and the map show only what belongs to this tab. On: every layer and every kind, in every tab."));
    }
    const bool searching = gSearch[0] != '\0';

    ImGui::BeginChild("##scenetree", ImVec2(0, 0));
    const bool showAll = sceneShowAll();
    const std::vector<SceneGroup> groups = sceneTreeBuildFor(*v, gSearch, currentMode(), showAll);
    if (!searching && sceneLayersShownIn(currentMode(), showAll)) {
        int layers = 0;
        for (int i = 0; i < LAYER_COUNT; i++) layers += !(i == LAYER_FLOOR1 && v->layers[i].tiles.empty());
        ImGui::PushID("##layers");
        const float h = ImGui::GetFrameHeight();
        ImGui::AlignTextToFramePadding();
        const bool open = ImGui::TreeNodeEx("##group", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_DefaultOpen, "%s", "");
        const ImVec2 lo = ImGui::GetItemRectMin();
        rowLabel(ImVec2(lo.x + ImGui::GetTreeNodeToLabelSpacing(), lo.y), h, ImGui::GetWindowPos().x + slotX(0), ICON_LAYERS, themeTextMuted(), std::string(tr("Layers")) + "  " + std::to_string(layers), false);
        if (open) {
            for (int i = 0; i < LAYER_COUNT; i++) drawLayerRow(*v, static_cast<LayerId>(i));
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    for (const SceneGroup &g : groups) drawGroup(*v, g, searching);
    if (searching) {
        int rows = 0;
        for (const SceneGroup &g : groups) rows += static_cast<int>(g.entries.size());
        if (rows == 0) ImGui::TextDisabled("%s", tr("Nothing matches."));
    }
    // Delete removes the selected row, like the map's Delete key.
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        bool done = false;
        for (const SceneGroup &g : groups)
            for (const SceneEntry &e : g.entries)
                if (!done && sceneEntrySelected(*v, e)) {
                    sceneDelete(*v, e);
                    done = true;
                }
    }
    ImGui::EndChild();
    ImGui::End();
}
