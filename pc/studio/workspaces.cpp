// The workspaces; see workspaces.h.
#include "workspaces.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "battle_browser.h"
#include "content_actions.h"
#include "documents.h"
#include "i18n.h"
#include "icons.h"
#include "imgui_internal.h" // DockBuilder, the settings handlers
#include "theme.h"
#include "ui_scale.h"

namespace {

constexpr unsigned bit(Panel p) { return 1u << static_cast<int>(p); }
const unsigned kDocs = bit(PANEL_MODEL3D) | bit(PANEL_EFFECTS) | bit(PANEL_DNA); // the 3D documents: open across workspaces, drawn in Battle

struct WorkspaceInfo {
    const char *name;
    const char *id;
    const char *icon;
    const char *about;
    unsigned panels;    // the panels the workspace has (the View menu lists them)
    unsigned open;      // the ones it opens by default
    const char *start;  // the line of its Start tab; null: no Start tab (its centre is never empty)
};

const WorkspaceInfo kWorkspaces[static_cast<int>(Workspace::Count)] = {
    {TR_NOOP("Field"), "field", ICON_TREES, TR_NOOP("The 2D world: maps and stages, with their terrain, elements, characters, events and the story."),
     bit(PANEL_MODS) | bit(PANEL_MAP) | bit(PANEL_SCENE) | bit(PANEL_INSPECTOR) | bit(PANEL_PROBLEMS) | bit(PANEL_FLAGS) | bit(PANEL_ASSETS) | bit(PANEL_STORY) | bit(PANEL_MECHANICS),
     bit(PANEL_MODS) | bit(PANEL_MAP) | bit(PANEL_SCENE) | bit(PANEL_INSPECTOR) | bit(PANEL_PROBLEMS) | bit(PANEL_FLAGS) | bit(PANEL_ASSETS), nullptr},
    {TR_NOOP("Battle"), "battle", ICON_SWORDS, TR_NOOP("Everything in 3D: models, technique scripts, effects and DNA animations."),
     bit(PANEL_BATTLE) | bit(PANEL_INSPECTOR) | bit(PANEL_SLOTS) | bit(PANEL_TECHS) | bit(PANEL_MODELFORM) | bit(PANEL_STAGE) | kDocs,
     bit(PANEL_BATTLE) | bit(PANEL_INSPECTOR) | bit(PANEL_SLOTS) | bit(PANEL_TECHS) | bit(PANEL_MODELFORM) | bit(PANEL_STAGE),
     TR_NOOP("Pick something in the Battle browser and double-click it: a Digimon's 3D model, a technique script, an effect or a DNA animation opens here.")},
    {TR_NOOP("Characters"), "characters", ICON_USER, TR_NOOP("Digimon and partners: their records, art and techniques."),
     bit(PANEL_MODS) | bit(PANEL_INSPECTOR), bit(PANEL_MODS) | bit(PANEL_INSPECTOR), TR_NOOP("Double-click something in the Mods browser to open it here.")},
    {TR_NOOP("Data"), "data", ICON_GRID_2X2, TR_NOOP("Items, tables and the other records of the game."),
     bit(PANEL_MODS) | bit(PANEL_INSPECTOR) | bit(PANEL_MECHANICS), bit(PANEL_MODS) | bit(PANEL_INSPECTOR), TR_NOOP("Double-click something in the Mods browser to open it here.")},
    {TR_NOOP("Media"), "media", ICON_SPARKLES, TR_NOOP("Pictures, sounds, music and videos."),
     bit(PANEL_MODS) | bit(PANEL_INSPECTOR), bit(PANEL_MODS) | bit(PANEL_INSPECTOR), TR_NOOP("Double-click something in the Mods browser to open it here.")},
    {TR_NOOP("Test"), "test", ICON_ROCKET, TR_NOOP("Try the stage: the test profile, the problems and the launch."),
     bit(PANEL_MODS) | bit(PANEL_INSPECTOR) | bit(PANEL_PROBLEMS), bit(PANEL_INSPECTOR) | bit(PANEL_PROBLEMS), nullptr},
};

const WorkspaceInfo &info(Workspace w) { return kWorkspaces[static_cast<int>(w)]; }

int gCurrent = -1;       // -1: not read from the ini yet (it loads in the first frame)
int gStart = -1;         // --studio-workspace
int gPending = -1;       // a switch asked for
bool gStarted = false;   // the first frame read the ini
bool gBuild = false;     // the dock space must be built
int gEpoch = 0;          // counts the layout builds
int gSettle = 0;         // frames left while the dock settles after a switch or a build
unsigned gPrevMask = 0;  // the panels open last frame (a panel turned on without a place docks beside the Inspector)
bool gIgnoreFiles = false; // workspaceForgetSaved: the files of an earlier run are not read
std::string gDir;        // the folder of studio.ini; empty: layouts stay in memory
std::string gLayouts[static_cast<int>(Workspace::Count)]; // the saved layout text of the workspaces left in this run (or read from their files)

Workspace cur() { return static_cast<Workspace>(std::max(0, gCurrent)); }

std::string layoutFile(Workspace w) { return gDir.empty() ? std::string() : gDir + "/studio-layout-" + info(w).id + ".ini"; }

// The ini text of the windows and docks without the [StudioPrefs] section (the zoom, the language and the panels are the Studio's, not a layout's).
std::string layoutText() {
    const std::string all = ImGui::SaveIniSettingsToMemory();
    std::string out;
    std::istringstream in(all);
    std::string line;
    bool skip = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line[0] == '[') skip = line.rfind("[StudioPrefs]", 0) == 0;
        if (!skip) out += line + "\n";
    }
    return "; layout=" + std::to_string(uiLayoutVersion()) + "\n" + out;
}

void saveLayout(Workspace w) {
    gLayouts[static_cast<int>(w)] = layoutText();
    const std::string path = layoutFile(w);
    if (path.empty()) return;
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (f) f << gLayouts[static_cast<int>(w)];
}

// The saved layout of a workspace: from this run, else its file when it was written by this layout version; empty when none.
std::string savedLayout(Workspace w) {
    std::string &text = gLayouts[static_cast<int>(w)];
    if (text.empty() && !gIgnoreFiles && !layoutFile(w).empty()) {
        std::ifstream f(layoutFile(w), std::ios::binary);
        std::stringstream all;
        all << f.rdbuf();
        text = all.str();
    }
    int version = 0;
    if (std::sscanf(text.c_str(), "; layout=%d", &version) != 1 || version != uiLayoutVersion()) text.clear();
    return text;
}

// The panels a workspace shows: the saved bits (or the default ones) for its own panels, and the 3D documents as they are.
unsigned panelsFor(Workspace w) {
    const int saved = uiPrefPanels(static_cast<int>(w));
    const unsigned own = saved >= 0 ? static_cast<unsigned>(saved) : info(w).open;
    return (own & info(w).panels & ~kDocs) | (panelMask() & kDocs);
}

void switchTo(Workspace to) {
    const Workspace from = cur();
    if (to == from) return;
    uiPrefSetPanels(static_cast<int>(from), static_cast<int>(panelMask() & info(from).panels & ~kDocs));
    saveLayout(from);
    gCurrent = static_cast<int>(to);
    uiPrefSetWorkspace(gCurrent);
    setPanelMask(panelsFor(to));
    const std::string text = savedLayout(to);
    if (text.empty()) gBuild = true;
    else ImGui::LoadIniSettingsFromMemory(text.c_str(), text.size());
    gPrevMask = panelMask();
    gSettle = 4;
}

ImGuiID dockOf(const char *winName) {
    if (ImGuiWindow *w = ImGui::FindWindowByName(winName)) return w->DockId;
    if (ImGuiWindowSettings *s = ImGui::FindWindowSettingsByID(ImHashStr(winName))) return s->DockId;
    return 0;
}

// A panel turned on in a workspace whose layout has no place for it (Mods in Battle, say) joins the Inspector's dock instead of floating.
void dockNewPanels() {
    const unsigned now = panelMask(), added = now & ~gPrevMask & info(cur()).panels;
    gPrevMask = now;
    if (added == 0) return;
    const ImGuiID inspector = dockOf(winId(panelTitle(PANEL_INSPECTOR)));
    if (inspector == 0) return;
    for (int i = 0; i < PANEL_COUNT; i++) {
        const Panel p = static_cast<Panel>(i);
        if ((added & bit(p)) == 0 || p == PANEL_INSPECTOR) continue;
        if (dockOf(winId(panelTitle(p))) == 0) ImGui::DockBuilderDockWindow(winId(panelTitle(p)), inspector);
    }
}

void dock(Panel p, ImGuiID node) { ImGui::DockBuilderDockWindow(winId(panelTitle(p)), node); }

void buildField(ImGuiID root) {
    // The shares are for a big window; a smaller one (1280x720 laptops) gives the Map more room: narrower side columns and a shorter bottom dock.
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    const bool narrow = work.x < 1500.0f, short_ = work.y < 800.0f;
    ImGuiID centre = root;
    ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, narrow ? 0.235f : 0.28f, nullptr, &centre);
    ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, short_ ? 0.34f : 0.42f, nullptr, &left); // the Scene tree under Mods (the content browser wants the room)
    ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, narrow ? 0.27f : 0.34f, nullptr, &centre);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, short_ ? 0.17f : 0.20f, nullptr, &centre); // a small Console-like dock: the Map keeps the height
    ImGuiID bottomRight = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, narrow ? 0.38f : 0.42f, nullptr, &bottom); // the Assets browser takes the bottom's left, Flags and Problems its right
    dock(PANEL_MODS, left);
    dock(PANEL_SCENE, leftBottom);
    dock(PANEL_INSPECTOR, right);
    dock(PANEL_STORY, right); // the Story guide and the Mechanics guide are tabs beside the Inspector, once the Story group or the View menu opens them
    dock(PANEL_MECHANICS, right);
    dock(PANEL_ASSETS, bottom);
    dock(PANEL_FLAGS, bottomRight); // a tab beside Problems
    dock(PANEL_PROBLEMS, bottomRight);
    dock(PANEL_MAP, centre);
}

// Battle: the Battle browser on the left, the 3D documents in the whole middle, the Inspector on the right with the model's own docks (Slots, Techniques, Model, Stage) as tabs beside it
// (Unity's Inspector sits in a tab group the same way; each list gets the full height of the column and can be pulled out or closed from the View menu).
void buildBattle(ImGuiID root) {
    const bool narrow = ImGui::GetMainViewport()->WorkSize.x < 1500.0f;
    ImGuiID centre = root;
    ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, narrow ? 0.19f : 0.16f, nullptr, &centre);
    ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, narrow ? 0.33f : 0.26f, nullptr, &centre);
    dock(PANEL_BATTLE, left);
    dock(PANEL_INSPECTOR, right);
    dock(PANEL_SLOTS, right);
    dock(PANEL_TECHS, right);
    dock(PANEL_MODELFORM, right);
    dock(PANEL_STAGE, right);
    dock(PANEL_MODEL3D, centre);
    dock(PANEL_EFFECTS, centre);
    dock(PANEL_DNA, centre);
    ImGui::DockBuilderDockWindow("###workspacestart", centre);
}

// Characters, Data and Media: the browser on the left, the Inspector on the right, the middle for the editors (the documents of W38d: each editor is a tab here).
void buildBrowser(ImGuiID root) {
    const bool narrow = ImGui::GetMainViewport()->WorkSize.x < 1500.0f;
    ImGuiID centre = root;
    ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, narrow ? 0.26f : 0.24f, nullptr, &centre);
    ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, narrow ? 0.30f : 0.28f, nullptr, &centre);
    dock(PANEL_MODS, left);
    dock(PANEL_INSPECTOR, right);
    ImGui::DockBuilderDockWindow("###workspacestart", centre);
}

// Test: the test profile (the Inspector's test view) is the middle, Problems sit under it.
void buildTest(ImGuiID root) {
    const bool short_ = ImGui::GetMainViewport()->WorkSize.y < 800.0f;
    ImGuiID centre = root;
    ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, short_ ? 0.30f : 0.26f, nullptr, &centre);
    dock(PANEL_INSPECTOR, centre);
    dock(PANEL_PROBLEMS, bottom);
}

} // namespace

const char *workspaceName(Workspace w) { return info(w).name; }
const char *workspaceId(Workspace w) { return info(w).id; }
const char *workspaceIcon(Workspace w) { return info(w).icon; }
const char *workspaceAbout(Workspace w) { return info(w).about; }

bool workspaceParse(const char *id, Workspace &out) {
    for (int i = 0; i < static_cast<int>(Workspace::Count); i++)
        if (std::strcmp(id, kWorkspaces[i].id) == 0) {
            out = static_cast<Workspace>(i);
            return true;
        }
    return false;
}

Workspace currentWorkspace() { return gCurrent < 0 ? static_cast<Workspace>(uiPrefWorkspace()) : cur(); }

void setWorkspace(Workspace w) {
    if (w != currentWorkspace() || gPending >= 0) gPending = static_cast<int>(w);
}

bool workspaceHasPanel(Workspace w, Panel p) { return (info(w).panels & bit(p)) != 0; }
unsigned workspaceDefaultPanels(Workspace w) { return info(w).open; }
bool workspaceShows(Panel p) { return workspaceHasPanel(currentWorkspace(), p); }
void workspaceOpenBattleDocument() { setWorkspace(Workspace::Battle); }

void workspaceInit(const std::string &iniFile) {
    const size_t slash = iniFile.find_last_of('/');
    gDir = slash == std::string::npos ? std::string() : iniFile.substr(0, slash);
}

void workspaceStartIn(Workspace w) { gStart = static_cast<int>(w); }

void workspaceBeginFrame() {
    if (!gStarted) { // the ini loaded in this frame's NewFrame: its workspace and the panels it had open
        gStarted = true;
        gCurrent = uiPrefWorkspace();
        setPanelMask(panelsFor(cur()));
        gPrevMask = panelMask();
        if (gStart >= 0) gPending = gStart;
    }
    if (gPending >= 0) {
        switchTo(static_cast<Workspace>(gPending));
        gPending = -1;
    }
    setPanelMask(panelMask() & (info(cur()).panels | kDocs)); // a panel the workspace does not have is shut
    dockNewPanels();
    uiPrefSetPanels(gCurrent, static_cast<int>(panelMask() & info(cur()).panels & ~kDocs));
    if (gSettle > 0) gSettle--;
}

void workspaceForgetSaved() {
    gIgnoreFiles = true;
    for (std::string &t : gLayouts) t.clear();
    for (int i = 0; i < static_cast<int>(Workspace::Count); i++) uiPrefSetPanels(i, -1);
}

void workspaceRequestBuild() { gBuild = true; }

bool workspaceTakeBuild() {
    const bool b = gBuild;
    gBuild = false;
    return b;
}

void workspaceBuildLayout(ImGuiID root) {
    ImGui::DockBuilderRemoveNode(root);
    ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(root, ImGui::GetMainViewport()->WorkSize);
    switch (cur()) {
    case Workspace::Field: buildField(root); break;
    case Workspace::Battle: buildBattle(root); break;
    case Workspace::Test: buildTest(root); break;
    default: buildBrowser(root); break;
    }
    ImGui::DockBuilderFinish(root);
    gEpoch++;
    setPanelMask(info(cur()).open | (panelMask() & kDocs));
    gPrevMask = panelMask();
    gSettle = 4;
}

ImGuiID workspaceCentreDock() { return gStarted ? dockOf("###workspacestart") : 0; }
int workspaceLayoutEpoch() { return gEpoch; }

bool workspaceSettled() { return gStarted && gPending < 0 && !gBuild && gSettle == 0; }

void workspaceDrawStart() {
    const WorkspaceInfo &w = info(cur());
    if (w.start == nullptr) return;
    // A document is open here: the tab goes away. Decided by the documents themselves (listed this frame, so one that opens never shares a frame with Start), not by the dock's windows.
    if (documentsListedIn(cur())) return;
    if (cur() == Workspace::Battle && (panelMask() & kDocs) != 0) return; // the 3D model, Effects and DNA animation documents
    const std::string title = std::string(tr("Start")) + "###workspacestart";
    ImGui::Begin(title.c_str(), nullptr, ImGuiWindowFlags_NoFocusOnAppearing); // (it comes back whenever the last document closes: it must not take the focus from the browser)
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    const float wrap = std::min(ImGui::GetContentRegionAvail().x * 0.8f, ImGui::GetFontSize() * 34.0f);
    const float top = std::max(0.0f, ImGui::GetContentRegionAvail().y * 0.4f);
    ImGui::SetCursorPos(ImVec2(std::max(0.0f, (ImGui::GetWindowWidth() - wrap) * 0.5f), ImGui::GetCursorPosY() + top));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextWrapped("%s", tr(w.start));
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (cur() == Workspace::Battle) battleDrawStartList(wrap);
    else contentActionsDrawRecent(cur(), wrap);
    ImGui::End();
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

MenuAction drawWorkspaceBar(const MenuState &st) {
    MenuAction out = MenuAction::None;
    const float frameH = ImGui::GetFrameHeight(), padY = themeSpace(1);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(themeSpace(2), padY));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(themeSpace(1), 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, themeSurface());
    if (ImGui::BeginViewportSideBar("##workspacebar", ImGui::GetMainViewport(), ImGuiDir_Up, frameH + padY * 2, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings)) {
        for (int i = 0; i < static_cast<int>(Workspace::Count); i++) {
            const Workspace w = static_cast<Workspace>(i);
            const bool active = w == currentWorkspace();
            const std::string label = std::string(workspaceIcon(w)) + "  " + tr(workspaceName(w)) + "###workspace" + std::to_string(i);
            if (i > 0) ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, active ? themeAccent() : themeTextMuted());
            if (barButton(label.c_str(), true, false, ImVec2(0, frameH))) setWorkspace(w);
            ImGui::PopStyleColor();
            if (active) { // the accent underline marks the workspace
                const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(lo.x, hi.y - 2.0f), hi, ImGui::GetColorU32(themeAccent()));
            }
            tip(tr(workspaceAbout(w)), false);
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
        if (barButton((std::string(ICON_SAVE) + "###modesave").c_str(), st.canSave, false, ImVec2(iconW, frameH))) out = MenuAction::Save;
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
