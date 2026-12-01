// The editing modes; see modes.h.
#include "modes.h"

#include <string>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "imgui_internal.h" // BeginViewportSideBar
#include "theme.h"
#include "ui_scale.h"

namespace {

constexpr unsigned bit(Tool t) { return 1u << static_cast<int>(t); }

struct ModeInfo {
    const char *name;
    const char *icon;
    const char *about;
    unsigned tools; // the Tool bits the mode's toolbar has
};

// W17: each tool belongs to ONE mode (except Select, in all), so nothing is offered twice. A mode is a view of the same stage: it only chooses which tools the toolbar shows and which panel comes forward. Adding a tool to a mode is adding a bit here.
const ModeInfo kModes[static_cast<int>(Mode::Count)] = {
    {TR_NOOP("Terrain"), ICON_LAYERS, TR_NOOP("Shape the ground: the floor, the battle zones and the textures."),
     bit(Tool::Select) | bit(Tool::FloorBrush) | bit(Tool::AreaBrush) | bit(Tool::Texture)},
    {TR_NOOP("Elements"), ICON_BOX, TR_NOOP("Place what stands on the stage: pieces and kick trees."), bit(Tool::Select) | bit(Tool::HiddenSpot) | bit(Tool::Piece)},
    {TR_NOOP("Characters & events"), ICON_USER, TR_NOOP("Who and what happens: spawns, actors, exits and the places that lead somewhere."),
     bit(Tool::Select) | bit(Tool::Spawn) | bit(Tool::Actor) | bit(Tool::Exit)},
    {TR_NOOP("Story"), ICON_FLAG, TR_NOOP("Where the story is and what moves it on: the Story guide takes the Inspector's place."), bit(Tool::Select)},
    {TR_NOOP("Test profile"), ICON_PLAY, TR_NOOP("Try the stage: the test profile and the launch."), bit(Tool::Select)},
};

int gMode = -1;      // -1: not read from the ini yet
int gFocus = 0;      // modeTakeFocus

const ModeInfo &info(Mode m) { return kModes[static_cast<int>(m)]; }

} // namespace

const char *modeName(Mode m) { return info(m).name; }
const char *modeIcon(Mode m) { return info(m).icon; }
const char *modeAbout(Mode m) { return info(m).about; }

Mode currentMode() {
    if (gMode < 0) gMode = uiPrefMode(); // the last session's mode (0, Terrain, when the ini has none)
    return static_cast<Mode>(gMode);
}

bool modeHasTool(Mode m, Tool t) { return (info(m).tools & bit(t)) != 0; }

void setMode(Mode m, bool focusPanel) {
    if (m == currentMode()) return;
    gMode = static_cast<int>(m);
    uiPrefSetMode(gMode);
    if (!modeHasTool(m, toolState().active)) toolState().active = Tool::Select;
    if (focusPanel) gFocus = m == Mode::Story ? 2 : 1;
}

std::vector<Tool> modeToolsOffered(Mode m) {
    std::vector<Tool> out;
    for (int i = 0; i < static_cast<int>(Tool::Count); i++)
        if (modeHasTool(m, static_cast<Tool>(i)) && toolOffered(static_cast<Tool>(i))) out.push_back(static_cast<Tool>(i));
    return out;
}

Mode modeFor(Tool t) {
    for (int m = 0; m < static_cast<int>(Mode::Count); m++)
        if (modeHasTool(static_cast<Mode>(m), t)) return static_cast<Mode>(m);
    return Mode::Terrain;
}

int modeTakeFocus() {
    const int f = gFocus;
    gFocus = 0;
    return f;
}

namespace {

// One flat button of the bar: transparent until hovered; `accent` fills it (the primary action). True when clicked.
bool barButton(const char *label, bool enabled, bool accent, const ImVec2 &size) {
    ImGui::BeginDisabled(!enabled);
    ImGui::PushStyleColor(ImGuiCol_Button, accent ? themeAccent() : ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent ? themeAccent() : themeElevated());
    ImGui::PushStyleColor(ImGuiCol_Text, accent ? themeBackground() : themeText());
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    return clicked;
}

void tip(const std::string &text, bool allowDisabled = true) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | (allowDisabled ? ImGuiHoveredFlags_AllowWhenDisabled : 0))) ImGui::SetTooltip("%s", text.c_str());
}

} // namespace

MenuAction drawModeBar(const MenuState &st) {
    MenuAction out = MenuAction::None;
    const float frameH = ImGui::GetFrameHeight(), padY = themeSpace(1);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(themeSpace(2), padY));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(themeSpace(1), 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, themeSurface());
    if (ImGui::BeginViewportSideBar("##modebar", ImGui::GetMainViewport(), ImGuiDir_Up, frameH + padY * 2, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings)) {
        for (int i = 0; i < static_cast<int>(Mode::Count); i++) {
            const Mode m = static_cast<Mode>(i);
            const bool active = m == currentMode();
            const std::string label = std::string(modeIcon(m)) + "  " + tr(modeName(m)) + "###mode" + std::to_string(i);
            if (i > 0) ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, active ? themeAccent() : themeTextMuted());
            if (barButton(label.c_str(), true, false, ImVec2(0, frameH))) setMode(m, true);
            ImGui::PopStyleColor();
            if (active) { // the accent underline marks the mode
                const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(lo.x, hi.y - 2.0f), hi, ImGui::GetColorU32(themeAccent()));
            }
            tip(tr(modeAbout(m)), false);
        }
        // the actions, at the right: the menu's own (Undo, Redo, Save, Test) so they are one click away
        const float iconW = ImGui::GetFontSize() * 2.2f;
        const std::string testLabel = std::string(ICON_PLAY) + "  " + (st.testRunning ? tr("Running") : tr("Test")) + "###modetest";
        const float testW = ImGui::CalcTextSize(testLabel.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
        const float total = iconW * 3 + testW + ImGui::GetStyle().ItemSpacing.x * 3 + themeSpace(2);
        const float here = ImGui::GetCursorPosX();
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(here + themeSpace(3), ImGui::GetWindowWidth() - total - ImGui::GetStyle().WindowPadding.x));
        if (barButton((std::string(ICON_UNDO_2) + "###modeundo").c_str(), st.canUndo, false, ImVec2(iconW, frameH))) out = MenuAction::Undo;
        tip(std::string(tr("Undo")) + (st.undoLabel.empty() ? "" : " " + st.undoLabel) + "  Ctrl+Z");
        ImGui::SameLine();
        if (barButton((std::string(ICON_REDO_2) + "###moderedo").c_str(), st.canRedo, false, ImVec2(iconW, frameH))) out = MenuAction::Redo;
        tip(std::string(tr("Redo")) + (st.redoLabel.empty() ? "" : " " + st.redoLabel) + "  Ctrl+Y");
        ImGui::SameLine();
        if (barButton((std::string(ICON_SAVE) + "###modesave").c_str(), st.hasStage && st.dirty, false, ImVec2(iconW, frameH))) out = MenuAction::Save;
        tip(std::string(tr("Save")) + "  Ctrl+S");
        ImGui::SameLine(0, themeSpace(2));
        if (barButton(testLabel.c_str(), st.hasStage && !st.testRunning, true, ImVec2(testW, frameH))) out = MenuAction::Test;
        tip(st.testRunning ? std::string(tr("The game from the last Test is still open: close it to test again.")) : std::string(tr("Test")) + "  F5");
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return out;
}
