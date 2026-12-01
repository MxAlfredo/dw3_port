// The editing modes; see modes.h.
#include "modes.h"

#include <string>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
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
    {TR_NOOP("Story"), ICON_FLAG, TR_NOOP("Where the story is and what moves it on: the Story guide is a tab beside the Inspector."), bit(Tool::Select)},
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

// The tool groups at the top of the Map: flat buttons with the accent underline on the active one.
void drawToolGroupBar() {
    const float frameH = ImGui::GetFrameHeight();
    for (int i = 0; i < static_cast<int>(Mode::Count); i++) {
        const Mode m = static_cast<Mode>(i);
        const bool active = m == currentMode();
        const std::string label = std::string(modeIcon(m)) + "  " + tr(modeName(m)) + "###toolgroup" + std::to_string(i);
        if (i > 0) ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeElevated());
        ImGui::PushStyleColor(ImGuiCol_Text, active ? themeAccent() : themeTextMuted());
        const bool clicked = ImGui::Button(label.c_str(), ImVec2(0, frameH));
        ImGui::PopStyleColor(3);
        if (clicked) setMode(m, true);
        if (active) { // the accent underline marks the group
            const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(lo.x, hi.y - 2.0f), hi, ImGui::GetColorU32(themeAccent()));
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("%s", tr(modeAbout(m)));
    }
    ImGui::Separator();
}
