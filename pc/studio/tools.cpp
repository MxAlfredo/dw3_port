// The tool table, the tool strip and the options bar; see tools.h.
#include "tools.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "edit_commands.h"
#include "i18n.h"
#include "icons.h"
#include "layer_colors.h"
#include "modes.h"
#include "theme.h"
#include "places.h"
#include "pieces_ui.h"
#include "tool_input.h"
#include "tool_texture.h"
#include "ui_widgets.h"

namespace {

const ToolInfo kTools[static_cast<int>(Tool::Count)] = {
    {TR_NOOP("Select / Move"), "V", ICON_MOUSE_POINTER_2, ImGuiKey_V, 0, true, TR_NOOP("Drag moves, arrows nudge (Shift: 8 px), Del removes.")},
    {TR_NOOP("Floor brush"), "B", ICON_BRUSH, ImGuiKey_B, OPT_FLOOR_VALUE | OPT_BRUSH_SIZE | OPT_PIXEL, true, ""},
    {TR_NOOP("Battle zone brush"), "A", ICON_GRID_2X2, ImGuiKey_A, OPT_AREA_VALUE | OPT_BRUSH_SIZE | OPT_PIXEL, true, ""},
    {TR_NOOP("Spawn point"), "S", ICON_MAP_PIN, ImGuiKey_S, 0, true, TR_NOOP("Click to place a spawn point.")},
    {TR_NOOP("Actor"), "C", ICON_USER, ImGuiKey_C, 0, true, TR_NOOP("Click to place an actor.")},
    {TR_NOOP("Exit"), "P", ICON_LOG_OUT, ImGuiKey_P, 0, true, TR_NOOP("Drag a rectangle to place a spot of the kind chosen here; its destination and requirement are set in the Inspector.")},
    {TR_NOOP("Kick tree"), "H", ICON_TREES, ImGuiKey_H, 0, true, TR_NOOP("Click to place a kick tree; the prizes are set in the Inspector.")},
    {TR_NOOP("Pieces"), "L", ICON_PACKAGE, ImGuiKey_L, 0, true, ""},
    {TR_NOOP("Texture brush"), "T", ICON_LAYERS, ImGuiKey_T, 0, true, ""},
};

ToolState gState;
bool gReadOnly = false, gPatch = false;
int gShotOpenKindCombo = 0; // --studio-shot-place: the combo opens in the first frames

// What a tool does with the mouse, in one line (the tool's tooltip and, for the active tool, the status bar). The brushes' line is the same for both.
const char *toolHintFor(Tool t) {
    const ToolInfo &info = kTools[static_cast<int>(t)];
    if (info.hint[0] != '\0') return tr(info.hint);
    if (info.options & (OPT_FLOOR_VALUE | OPT_AREA_VALUE)) return tr("Drag paints, Shift+drag a rectangle, Alt+click (or right click) picks the value under the cursor.");
    return "";
}

// Why a tool is off in a patch and what to do instead (S8): a patch only adds to the original, and these tools would change what the original owns.
const char *toolPatchWhy(Tool t) {
    switch (t) {
    case Tool::FloorBrush: return tr("A patch keeps the original's floor: where the player can walk is part of the stage's picture. To reshape the ground, use File > Copy as new stage... on the original.");
    case Tool::AreaBrush: return tr("A patch keeps the original's map of battle zones. Select a zone to change its rate and fights; to paint other zones, use File > Copy as new stage... on the original.");
    case Tool::Spawn: return tr("The place where the player arrives belongs to the exit that leads there (its target x / y), so a stage of the game has no spawn points to add. Set the arrival in that exit.");
    case Tool::Piece: return tr("Pieces draw over the stage's picture and change its floor, and a patch changes neither. A patch can add an object (a frame of its stage's sheet, with no collision): drag it from Assets > Objects. To add pieces, use File > Copy as new stage... on the original.");
    case Tool::Texture: return tr("Textures repaint the stage's picture and its floor, and a patch changes neither. To repaint it, use File > Copy as new stage... on the original.");
    default: return "";
    }
}

// An original stage allows only Select; a patch has no planes of its own and no spawns, so the brushes and the Spawn tool are off.
bool toolLocked(Tool t) {
    if (t == Tool::Piece) return gPatch; // on an original stage the tool saves a region as a piece; a patch has no background of its own
    if (gReadOnly) return t != Tool::Select;
    return gPatch && (t == Tool::FloorBrush || t == Tool::AreaBrush || t == Tool::Spawn || t == Tool::Texture);
}

// ---- the paint palettes ---------------------------------------------------------------------------------------------------------
// A brush paints a number of a plane. The palette shows each number as a big swatch with its name and, in words, what it does in the game; the
// raw value is only the caption. The floor values are the ones a modder can paint (docs/stages.md section 13, docs/modding/map-rules.md): closed,
// flat, the slopes (they rise going east) and the mirrored slopes (they rise going west).

struct PaletteCard {
    int value = 0;
    std::string name, caption, about;
    Rgba colour = {0, 0, 0, 255};
    const char *icon = ""; // drawn on the swatch
};

const int kFloorValues[] = {0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22, 23};

PaletteCard floorCard(int v) {
    PaletteCard c;
    c.value = v;
    c.colour = layerColor(LAYER_FLOOR, v);
    c.colour.a = 255;
    c.caption = std::to_string(v);
    if (v == 0) {
        c.name = tr("Closed");
        c.icon = ICON_LOCK;
        c.about = tr("Closed: blocks walking (walls, water, trees).");
    } else if (v == 1) {
        c.name = tr("Flat");
        c.about = tr("Flat: normal ground.");
    } else if (v >= 2 && v <= 7) {
        c.name = tr("Ramp");
        c.icon = ICON_ARROW_UP_RIGHT;
        c.about = tr("Ramp: the player walks diagonally, like on stairs or ramps (draw the stairs under it). It does not block. Rises going east.");
    } else if (v >= 16 && v <= 23) {
        c.name = tr("Ramp"); // the row's title, the arrow and the tooltip say it is mirrored
        c.icon = ICON_ARROW_UP_LEFT;
        c.about = tr("Mirrored ramp: the player walks diagonally, like on stairs or ramps (draw the stairs under it). It does not block. Rises going west.");
    } else {
        c.name = trf("Value %d", v);
        c.about = tr("A value the game has no meaning for.");
    }
    return c;
}

// The zone a number names: the battle entry whose "area" is that number.
const CoreItem *battleOfArea(const StageView &view, int n) {
    for (int i = 0; i < view.stage.battles.n; i++)
        if (battleAreaNumber(view.stage.battles.v[i]) == n) return &view.stage.battles.v[i];
    return nullptr;
}

PaletteCard areaCard(const StageView &view, int v) {
    PaletteCard c;
    c.value = v;
    c.colour = layerColor(LAYER_AREAS, v);
    c.colour.a = 255;
    if (v == 0) {
        c.name = tr("No zone");
        c.colour = {60, 64, 76, 255};
        c.icon = ICON_X;
        c.caption = "0";
        c.about = tr("No zone: no battles here (erases a zone).");
        return c;
    }
    c.name = trf("Zone %d", v);
    c.icon = ICON_SWORDS;
    const CoreItem *b = battleOfArea(view, v);
    if (b != nullptr) {
        c.caption = b->id != nullptr ? b->id : "?";
        c.about = trf("Zone %d: battles in this zone use \"%s\".", v, c.caption.c_str());
    } else {
        c.caption = tr("new");
        c.about = trf("Zone %d is new: the first stroke also adds its battle entry (edit it in the Inspector).", v);
    }
    return c;
}

// A big swatch: the colour with its icon, the name under it and the raw value as a caption. The picked one gets the accent frame.
bool paletteCard(const char *id, const PaletteCard &c, bool picked, ImVec2 size) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float r = themeSpace(2);
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(hovered ? themeElevated() : ImVec4(0, 0, 0, 0)), r);
    const float pad = themeSpace(1);
    const ImVec2 sw0(p.x + pad, p.y + pad), sw1(p.x + size.x - pad, p.y + pad + size.y * 0.46f);
    dl->AddRectFilled(sw0, sw1, IM_COL32(c.colour.r, c.colour.g, c.colour.b, 255), r);
    if (c.icon[0] != '\0') {
        ImFont *font = ImGui::GetFont();
        const float fs = (sw1.y - sw0.y) * 0.62f;
        const ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, c.icon);
        const ImVec2 at((sw0.x + sw1.x - sz.x) * 0.5f, (sw0.y + sw1.y - sz.y) * 0.5f);
        dl->AddText(font, fs, ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 150), c.icon);
        dl->AddText(font, fs, at, IM_COL32(255, 255, 255, 240), c.icon);
    }
    const float lh = ImGui::GetTextLineHeight();
    dl->PushClipRect(ImVec2(p.x + pad, sw1.y), ImVec2(p.x + size.x - pad, p.y + size.y), true);
    dl->AddText(ImVec2(sw0.x, sw1.y + pad), ImGui::GetColorU32(ImGuiCol_Text), c.name.c_str());
    dl->AddText(ImVec2(sw0.x, sw1.y + pad + lh), ImGui::GetColorU32(ImGuiCol_TextDisabled), c.caption.c_str());
    dl->PopClipRect();
    if (picked) dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(themeAccent()), r, 0, 2.5f);
    if (hovered) ImGui::SetTooltip("%s\n%s", c.name.c_str(), c.about.c_str());
    return hit;
}

// The current brush value in the options bar: its swatch, name and value; a click opens the palette.
bool paletteChip(const char *id, const PaletteCard &c, const char *extra = nullptr) {
    const float em = ImGui::GetFontSize();
    const ImVec2 size(em * 10.0f, ImGui::GetFrameHeight() * 1.2f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton(id, size);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button), themeSpace(2));
    const float pad = themeSpace(1), side = size.y - pad * 2;
    const ImVec2 sw0(p.x + pad, p.y + pad), sw1(sw0.x + side, sw0.y + side);
    dl->AddRectFilled(sw0, sw1, IM_COL32(c.colour.r, c.colour.g, c.colour.b, 255), themeSpace(1));
    if (c.icon[0] != '\0') {
        ImFont *font = ImGui::GetFont();
        const float fs = side * 0.65f;
        const ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, c.icon);
        dl->AddText(font, fs, ImVec2(sw0.x + (side - sz.x) * 0.5f, sw0.y + (side - sz.y) * 0.5f), IM_COL32(255, 255, 255, 240), c.icon);
    }
    const std::string text = c.name + "  " + c.caption;
    dl->AddText(ImVec2(sw1.x + themeSpace(2), p.y + (size.y - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
    const ImVec2 sz = ImGui::GetFont()->CalcTextSizeA(em, FLT_MAX, 0.0f, ICON_CHEVRON_DOWN);
    dl->AddText(ImVec2(p.x + size.x - sz.x - pad * 2, p.y + (size.y - sz.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_CHEVRON_DOWN);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s\n%s", c.about.c_str(), extra != nullptr ? " " : "", extra != nullptr ? extra : "", tr("Click to choose another value. Alt+click on the map picks the value under the cursor."));
    return hit;
}

int gShotPalette = 0; // --studio-shot-palette: 1 floor, 2 areas; the palette opens in the first frames
int gShotPaletteFrames = 0;

// The floor palette: closed and flat, then the ramps and the mirrored ramps, one family a row.
void floorPalette(int &value) {
    const float em = ImGui::GetFontSize();
    const ImVec2 size(em * 6.2f, em * 4.9f);
    const std::vector<std::vector<int>> rows = {{0, 1}, {2, 3, 4, 5, 6, 7}, {16, 17, 18, 19, 20, 21, 22, 23}};
    const char *titles[] = {tr("Ground"), tr("Ramps (rise going east)"), tr("Mirrored ramps (rise going west)")};
    for (size_t r = 0; r < rows.size(); r++) {
        themePushCaption();
        ImGui::TextDisabled("%s", titles[r]);
        themePopText();
        for (size_t i = 0; i < rows[r].size(); i++) {
            if (i > 0) ImGui::SameLine();
            const int v = rows[r][i];
            ImGui::PushID(v);
            if (paletteCard("##card", floorCard(v), value == v, size)) {
                value = v;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
    }
}

// The area palette: no zone, one swatch per battle entry of the stage and "+ New zone" (the next number: its first stroke adds the battle entry).
void areaPalette(const StageView &view, int &value) {
    const float em = ImGui::GetFontSize();
    const ImVec2 size(em * 6.2f, em * 4.9f);
    std::vector<int> values;
    for (int n = 0; n <= view.stage.battles.n; n++) values.push_back(n);
    const int next = view.stage.battles.n + 1;
    const bool canAdd = !view.patch;
    const int total = static_cast<int>(values.size()) + (canAdd ? 1 : 0);
    for (int i = 0; i < total; i++) {
        if (i % 6 != 0) ImGui::SameLine();
        ImGui::PushID(i);
        const bool isNew = i == static_cast<int>(values.size());
        PaletteCard card = isNew ? areaCard(view, next) : areaCard(view, values[i]);
        if (isNew) {
            card.name = tr("+ New zone");
            card.icon = ICON_PLUS;
            card.caption = trf("zone %d", next);
        }
        const int v = isNew ? next : values[i];
        if (paletteCard("##card", card, value == v, size)) {
            value = v;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopID();
    }
}

} // namespace

const ToolInfo &toolInfo(Tool t) { return kTools[static_cast<int>(t)]; }

// The place tool makes whichever kind the options bar has chosen (an exit by default), so it is named and drawn like that kind.
std::string toolLabel(Tool t) { return t == Tool::Exit ? std::string(placeInfo(gState.placeKind).label) : std::string(tr(toolInfo(t).name)); }
const char *toolIcon(Tool t) { return t == Tool::Exit ? placeInfo(gState.placeKind).icon : toolInfo(t).icon; }
ToolState &toolState() { return gState; }
void toolsSetStage(bool readOnly, bool patch) {
    gReadOnly = readOnly;
    gPatch = patch;
}
Tool activeTool() { return toolLocked(gState.active) || !modeHasTool(currentMode(), gState.active) ? Tool::Select : gState.active; }

std::string toolLockedReason(Tool t) {
    if (!toolLocked(t)) return std::string();
    return gPatch && !gReadOnly ? toolPatchWhy(t) : tr("Read-only: click an item to inspect it.");
}

bool toolOffered(Tool t) {
    if (t == Tool::Select) return true;
    if (gReadOnly) return t == Tool::Piece; // an original stage only looks; Pieces saves a region of it as a piece
    return !toolLocked(t); // a patch keeps the tools that add (its brushes, Spawn, Texture and Pieces are locked)
}

void toolChoose(Tool t) {
    gState.active = t;
    if (!modeHasTool(currentMode(), t)) setMode(modeFor(t)); // a tool of another mode: the mode follows
}

void toolHandleShortcuts() {
    ImGuiIO &io = ImGui::GetIO();
    if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || gReadOnly) return;
    for (int i = 0; i < static_cast<int>(Tool::Count); i++)
        if (toolOffered(static_cast<Tool>(i)) && ImGui::IsKeyPressed(kTools[i].key, false)) toolChoose(static_cast<Tool>(i));
    if (activeTool() == Tool::Exit) { // 1-9 pick the kind of place
        const std::vector<PlaceKind> &kinds = placeableKinds();
        for (size_t i = 0; i < kinds.size() && i < 9; i++)
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + i), false)) gState.placeKind = kinds[i];
    }
}

void drawToolbar(ImVec2 screenPos, float maxHeight) {
    const float icon = ImGui::GetStyle().FontSizeBase * 1.43f; // 20 px at the base text size (PushFont scales it by zoom and screen DPI)
    const float iconPx = ImGui::GetFontSize() * 1.43f;          // the same icon in screen pixels, after zoom and DPI
    const float side = iconPx * 1.75f, gap = themeSpace(1), pad = themeSpace(2);
    std::vector<int> shown; // the tools of the mode that the open stage can use (an original stage: Select and Pieces; a patch: the ones that add)
    for (Tool t : modeToolsOffered(currentMode())) shown.push_back(static_cast<int>(t));
    const int n = static_cast<int>(shown.size());
    const int fit = std::max(1, static_cast<int>((maxHeight - pad * 2 + gap) / (side + gap)));
    const int cols = (n + fit - 1) / fit, rows = (n + cols - 1) / cols;
    const ImVec2 size(cols * side + (cols - 1) * gap + pad * 2, rows * side + (rows - 1) * gap + pad * 2);
    ImGui::SetCursorScreenPos(screenPos);
    ImVec4 bg = themeSurface();
    bg.w = 0.94f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, 0.08f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, themeSpace(2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0)); // the label of a button is clipped inside its padding: none, so the icon is never cut
    if (ImGui::BeginChild("##toolbar", size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings)) {
        for (int k = 0; k < n; k++) {
            const int i = shown[static_cast<size_t>(k)];
            const ToolInfo &t = kTools[i];
            const std::string label = toolLabel(static_cast<Tool>(i));
            const bool active = activeTool() == static_cast<Tool>(i);
            const bool disabled = toolLocked(static_cast<Tool>(i));
            ImGui::SetCursorPos(ImVec2(pad + (k / rows) * (side + gap), pad + (k % rows) * (side + gap)));
            ImGui::PushID(i);
            ImGui::BeginDisabled(disabled);
            ImGui::PushStyleColor(ImGuiCol_Button, active ? themeAccent() : ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? themeAccent() : themeElevated());
            ImGui::PushStyleColor(ImGuiCol_Text, active ? themeBackground() : themeText());
            ImGui::PushFont(nullptr, icon);
            if (ImGui::Button((std::string(toolIcon(static_cast<Tool>(i))) + "##tool").c_str(), ImVec2(side, side))) toolChoose(static_cast<Tool>(i));
            ImGui::PopFont();
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();
            if (disabled && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", toolLockedReason(static_cast<Tool>(i)).c_str());
            else if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                const char *hint = toolHintFor(static_cast<Tool>(i));
                ImGui::SetTooltip("%s (%s)%s%s", label.c_str(), t.letter, hint[0] != '\0' ? "\n" : "", hint);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

// The options bar wraps: the next item starts a new line when `width` more pixels do not fit on this one (the first item always stays).
void wrapBefore(float width) { uiSameLineIfFitsWidth(width); }

// The kinds of place the Place tool draws, as one combo that fits any width: each item shows the kind's map glyph and colour, its name, the key
// (1-9) that picks it and a one-line requirement.
void placeKindCombo() {
    const std::vector<PlaceKind> &kinds = placeableKinds();
    const float em = ImGui::GetFontSize();
    const PlaceInfo now = placeInfo(gState.placeKind);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", tr("Kind"));
    ImGui::SameLine();
    const float glyph = em * 1.4f;
    std::string preview(static_cast<size_t>(std::ceil(glyph / ImGui::CalcTextSize(" ").x)) + 1, ' ');
    preview += now.label;
    ImGui::SetNextItemWidth(em * 15);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 30, 0), ImVec2(em * 60, em * 40));
    if (gShotOpenKindCombo > 0 && --gShotOpenKindCombo == 0) ImGui::OpenPopup(ImHashStr("##ComboPopup", 0, ImGui::GetID("##placekind"))); // the combo's own popup id
    ImDrawList *outer = ImGui::GetWindowDrawList(); // BeginCombo makes the popup the current window: the glyph of the preview goes to this list
    const ImVec2 lo = ImGui::GetCursorScreenPos();
    const bool open = ImGui::BeginCombo("##placekind", preview.c_str());
    drawPlaceGlyph(outer, ImVec2(lo.x + 6 + glyph * 0.5f, lo.y + ImGui::GetFrameHeight() * 0.5f), now.kind, now.colour, em * 0.5f);
    if (!open) {
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", now.about);
        return;
    }
    for (size_t i = 0; i < kinds.size(); i++) {
        const PlaceInfo info = placeInfo(kinds[i]);
        ImGui::PushID(static_cast<int>(kinds[i]));
        const float rowH = ImGui::GetTextLineHeightWithSpacing() * 2 + 2;
        ImVec2 pos = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##kind", gState.placeKind == kinds[i], 0, ImVec2(0, rowH))) gState.placeKind = kinds[i];
        ImDrawList *dl = ImGui::GetWindowDrawList();
        drawPlaceGlyph(dl, ImVec2(pos.x + glyph * 0.6f, pos.y + rowH * 0.5f), kinds[i], info.colour, em * 0.55f);
        const float tx = pos.x + glyph * 1.4f;
        std::string head = i < 9 ? std::to_string(i + 1) + "  " + info.label : std::string(info.label);
        dl->AddText(ImVec2(tx, pos.y + 1), ImGui::GetColorU32(ImGuiCol_Text), head.c_str());
        dl->AddText(ImVec2(tx, pos.y + 1 + ImGui::GetTextLineHeightWithSpacing()), ImGui::GetColorU32(ImGuiCol_TextDisabled), placeRequirementLine(kinds[i]));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info.about);
        ImGui::PopID();
    }
    ImGui::EndCombo();
}

std::string toolFloorName(int value) { return floorCard(value).name; }

std::string toolFloorStatusName(int value) {
    if (value == 0 || value == 1) return floorCard(value).name;
    if ((value >= 2 && value <= 7)) return trf("Ramp %d", value);
    if (value >= 16 && value <= 23) return trf("Mirrored ramp %d", value);
    return floorCard(value).name;
}

const char *toolStatusHint(const StageView &view) {
    const Tool t = activeTool();
    if (gReadOnly) return t == Tool::Piece ? piecesToolHint(view) : tr("Read-only: click an item to inspect it.");
    if (itemLocked(view, view.selected) && itemOf(view, view.selected) != nullptr) return tr("Original item: read-only in a patch. Duplicate it to make an added one.");
    if (t == Tool::Piece) return piecesToolHint(view);
    return toolHintFor(t);
}

bool drawToolOptions(StageView &view) {
    const Tool tool = activeTool();
    const ToolInfo &t = toolInfo(tool);
    if (t.options == 0 && tool != Tool::Piece && tool != Tool::Texture && tool != Tool::Exit) return false;
    const float em = ImGui::GetFontSize();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeAccent(), "%s", toolIcon(tool)); // which tool these options belong to; its name and hint are in the toolbar's tooltip and the status bar
    if (ImGui::IsItemHovered()) uiTooltipText(toolLabel(tool).c_str());
    PaletteCard current;
    if (t.options & OPT_FLOOR_VALUE) {
        wrapBefore(em * 12);
        current = floorCard(gState.floorValue);
        if (gShotPalette == 1 && ++gShotPaletteFrames == 4) ImGui::OpenPopup("##palette");
        if (paletteChip("##chip", current, tr("The floor brush changes collision only, not the picture: draw the art in the background image."))) ImGui::OpenPopup("##palette");
        if (ImGui::BeginPopup("##palette")) {
            floorPalette(gState.floorValue);
            ImGui::EndPopup();
        }
    }
    if (t.options & OPT_AREA_VALUE) {
        wrapBefore(em * 12);
        current = areaCard(view, gState.areaValue);
        if (gShotPalette == 2 && ++gShotPaletteFrames == 4) ImGui::OpenPopup("##palette");
        if (paletteChip("##chip", current)) ImGui::OpenPopup("##palette");
        if (ImGui::BeginPopup("##palette")) {
            areaPalette(view, gState.areaValue);
            ImGui::EndPopup();
        }
    }
    if (t.options & OPT_BRUSH_SIZE) {
        wrapBefore(em * 11);
        ImGui::SetNextItemWidth(em * 8);
        ImGui::SliderInt(trId("size"), &gState.brushSize, 1, 64);
    }
    if (t.options & OPT_PIXEL) {
        wrapBefore(em * 6);
        ImGui::Checkbox(trId("pixel"), &gState.pixelPaint);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Off: strokes snap to 8 px blocks (compact map data). On: exact pixels."));
    }
    if (tool == Tool::Piece) piecesToolOptions(view);
    if (tool == Tool::Texture) textureToolOptions(view);
    if (tool == Tool::Exit) { // the kinds of place the tool draws
        wrapBefore(em * 20);
        placeKindCombo();
    }
    return true;
}

bool toolsCanDuplicate(const StageView &view) { return itemOf(view, view.selected) != nullptr && !view.readOnly && kindAddable(view, view.selected.kind); }

bool toolsCanDelete(const StageView &view) {
    if (view.pieceSelected) return !view.readOnly && !view.patch;
    return itemOf(view, view.selected) != nullptr && itemDeletable(view, view.selected);
}

bool toolsDuplicateSelected(StageView &view) {
    if (!toolsCanDuplicate(view)) return false;
    std::unique_ptr<EditCommand> cmd = makeDuplicateItemCommand(view, view.selected);
    if (cmd == nullptr) return false;
    view.history.run(view, std::move(cmd));
    return true;
}

bool toolsDeleteSelected(StageView &view) {
    if (!toolsCanDelete(view)) return false;
    if (view.pieceSelected) {
        std::string why;
        return pieceRemoveSelected(view, why);
    }
    requestDeleteItem(view, view.selected); // asks first when other items mention the id
    return true;
}

void drawSelectionBar(StageView &view) {
    if (itemOf(view, view.selected) == nullptr) return;
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", tr("Selected"));
    ImGui::SameLine();
    ImGui::TextColored(themeAccent(), "%s", itemTitle(view, view.selected).c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(!itemDeletable(view, view.selected));
    if (ImGui::Button(trId("Delete"))) toolsDeleteSelected(view);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Remove the selected item (Del). Undo brings it back."));
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(view.readOnly || !kindAddable(view, view.selected.kind));
    if (ImGui::Button(trId("Duplicate"))) toolsDuplicateSelected(view);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("A copy with a new id, 16 px down and right."));
    ImGui::EndDisabled();
}

void toolsShotPalette(int which) {
    toolChoose(which == 2 ? Tool::AreaBrush : Tool::FloorBrush);
    gShotPalette = which;
}

void toolsShotPlace() {
    toolChoose(Tool::Exit);
    gShotOpenKindCombo = 3;
}
