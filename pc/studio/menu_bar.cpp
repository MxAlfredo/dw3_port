// The main menu bar and the shortcuts; see menu_bar.h.
#include "menu_bar.h"
#include "i18n.h"

#include "imgui.h"
#include "panels.h"
#include "workspaces.h"
#include "ui_scale.h"
#include "ui_widgets.h"

namespace {

// What the bar drew this frame and which top-level menu the proof forces open (menu_bar.h menuBarProbe).
std::vector<std::string> gSeen;
std::string gForce;
bool gRecord = false;

void note(const char *label) {
    if (gRecord) gSeen.push_back(label);
}

bool item(const char *label, const char *shortcut = nullptr, bool selected = false, bool enabled = true) {
    note(label);
    return ImGui::MenuItem(label, shortcut, selected, enabled);
}

bool item(const char *label, const char *shortcut, bool *selected) {
    note(label);
    return ImGui::MenuItem(label, shortcut, selected);
}

bool beginMenu(const char *label) {
    note(label);
    if (!gForce.empty() && std::string(label).find("###" + gForce) != std::string::npos) ImGui::OpenPopup(label);
    return ImGui::BeginMenu(label);
}

// "Undo move actor1": the verb, what it undoes, and a fixed id so the item is the same in every language.
std::string withLabel(const char *verb, const std::string &label, const char *id) {
    return (label.empty() ? std::string(verb) : std::string(verb) + " " + label) + "###" + id;
}

enum VerbIndex { kOpen = 0, kNew, kDuplicate, kRename, kDelete, kUsages, kFolder, kCopy };

// A row verb of the focused context: its item, its tooltip when it cannot run.
bool verbItem(const MenuState &st, int v, const char *label, const char *keys, MenuAction action, MenuAction &out) {
    const bool hit = item(label, keys, false, st.verb[v]);
    if (!st.verb[v] && !st.verbWhy[v].empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(st.verbWhy[v].c_str());
    if (hit) out = action;
    return hit;
}

void drawFileMenu(const MenuState &st, MenuAction &out) {
    if (!beginMenu(trId("File"))) return;
    if (item(trId("New mod..."))) out = MenuAction::NewMod;
    if (item(trId("Install mod..."))) out = MenuAction::InstallMod;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Install a mod from a .zip. You can also drop the .zip on this window."));
    if (item(trId("Export mod as .zip..."), nullptr, false, st.hasMod)) out = MenuAction::ExportMod;
    if (item(trId("Open mod folder"), nullptr, false, st.hasMod)) out = MenuAction::OpenModFolder;
    ImGui::Separator();
    if (item(trId("Save"), "Ctrl+S", false, st.canSave)) out = MenuAction::Save;
    if (item(trId("Save all"), "Ctrl+Shift+S", false, st.canSaveAll)) out = MenuAction::SaveAll;
    if (item(trId("Revert"), nullptr, false, st.canSave)) out = MenuAction::Revert;
    ImGui::Separator();
    if (item(trId("Export the game's data..."))) out = MenuAction::ExportData;
    ImGui::Separator();
    if (item(trId("Quit"))) out = MenuAction::Quit;
    ImGui::EndMenu();
}

void drawEditMenu(const MenuState &st, MenuAction &out) {
    if (!beginMenu(trId("Edit"))) return;
    if (item(withLabel(tr("Undo"), st.undoLabel, "undo").c_str(), "Ctrl+Z", false, st.canUndo)) out = MenuAction::Undo;
    if (item(withLabel(tr("Redo"), st.redoLabel, "redo").c_str(), "Ctrl+Y", false, st.canRedo)) out = MenuAction::Redo;
    ImGui::Separator();
    verbItem(st, kDuplicate, trId("Duplicate"), "Ctrl+D", MenuAction::Duplicate, out);
    verbItem(st, kRename, trId("Rename..."), "F2", MenuAction::Rename, out);
    verbItem(st, kDelete, trId("Delete..."), "Del", MenuAction::Delete, out);
    verbItem(st, kUsages, trId("Show usages"), nullptr, MenuAction::ShowUsages, out);
    ImGui::EndMenu();
}

void drawViewMenu(const MenuState &st, MenuAction &out, int &arg) {
    if (!beginMenu(trId("View"))) return;
    for (int i = 0; i < static_cast<int>(Workspace::Count); i++) {
        const Workspace w = static_cast<Workspace>(i);
        const std::string label = std::string(tr(workspaceName(w))) + "###viewws" + std::to_string(i);
        const std::string keys = "Ctrl+" + std::to_string(i + 1);
        if (item(label.c_str(), keys.c_str(), st.workspace == i)) {
            out = MenuAction::SwitchWorkspace;
            arg = i;
        }
    }
    ImGui::Separator();
    for (int i = 0; i < PANEL_COUNT; i++) // the panels of the current workspace (workspaces.h): another workspace's are not offered
        if (workspaceShows(static_cast<Panel>(i))) item(trId(panelTitle(static_cast<Panel>(i))), nullptr, &panelOpen(static_cast<Panel>(i)));
    ImGui::Separator();
    if (item(trId("Reset this workspace's layout"))) out = MenuAction::ResetLayout;
    ImGui::Separator();
    if (item(trId("Text bigger"), "Ctrl +")) uiScaleBigger();
    if (item(trId("Text smaller"), "Ctrl -")) uiScaleSmaller();
    if (item(trId("Text size: reset"), "Ctrl 0")) uiScaleReset();
    if (beginMenu(trId("Language"))) {
        // The choice is kept in studio.ini (ui_scale.cpp's StudioPrefs entry).
        if (item("English", nullptr, i18nLanguage() == StudioLang::English)) uiLanguageChoose(StudioLang::English);
        if (item("Espa\xC3\xB1ol", nullptr, i18nLanguage() == StudioLang::Spanish)) uiLanguageChoose(StudioLang::Spanish);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void newItems(const std::vector<MenuNewItem> &items, MenuAction &out, int &arg) {
    for (const MenuNewItem &n : items) {
        if (item((n.label + "###new" + std::to_string(n.kind)).c_str(), nullptr, false, n.why.empty())) {
            out = MenuAction::NewContent;
            arg = n.kind;
        }
        if (!n.why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(n.why.c_str());
    }
}

// Content: what the browsers hold. New is the "+" of the current workspace (and every kind), the other verbs act on the browser's selected row.
void drawContentMenu(const MenuState &st, MenuAction &out, int &arg) {
    if (!beginMenu(trId("Content"))) return;
    if (beginMenu(trId("New"))) {
        newItems(st.newHere, out, arg);
        if (!st.newHere.empty()) ImGui::Separator();
        if (beginMenu(trId("All kinds"))) {
            newItems(st.newAll, out, arg);
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    verbItem(st, kOpen, trId("Open"), "Enter", MenuAction::Open, out);
    verbItem(st, kFolder, trId("Open folder"), nullptr, MenuAction::OpenFolder, out);
    verbItem(st, kCopy, trId("Copy to my mod"), nullptr, MenuAction::CopyToMod, out);
    ImGui::Separator();
    if (item(trId("Restore the version before this session..."), nullptr, false, st.canRestore)) out = MenuAction::RestoreSession;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Puts the stage (and its mod's texts) back as they were before the first Save of this session. What is there now is kept in the mods' .trash folder."));
    if (item(trId("Close stage"), nullptr, false, st.hasStage)) out = MenuAction::Close;
    ImGui::EndMenu();
}

void drawTestMenu(const MenuState &st, MenuAction &out) {
    if (!beginMenu(trId("Test"))) return;
    if (item(trId("Run"), "F5", false, st.hasStage && !st.testRunning)) out = MenuAction::Test; // starts the game in the open stage
    if (item(trId("Test profile..."))) out = MenuAction::TestProfile;
    ImGui::EndMenu();
}

void drawHelpMenu(MenuAction &out) {
    if (!beginMenu(trId("Help"))) return;
    if (item(trId("Keyboard shortcuts"))) out = MenuAction::ShowShortcuts;
    if (item(trId("Modding guide"))) out = MenuAction::OpenGuide;
    ImGui::Separator();
    if (item(trId("About the Mod Studio"))) out = MenuAction::ShowAbout;
    ImGui::EndMenu();
}

} // namespace

MenuAction drawMenuBar(const MenuState &state, int &arg) {
    MenuAction out = MenuAction::None;
    if (ImGui::BeginMainMenuBar()) {
        drawFileMenu(state, out);
        drawEditMenu(state, out);
        drawViewMenu(state, out, arg);
        drawContentMenu(state, out, arg);
        drawTestMenu(state, out);
        drawHelpMenu(out);
        ImGui::EndMainMenuBar();
    }
    return out;
}

MenuAction pollShortcuts(const MenuState &state, int &arg) {
    ImGuiIO &io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return MenuAction::None;
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false) && state.hasStage) return MenuAction::Test;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S) && state.canSaveAll) return MenuAction::SaveAll;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && state.canSave) return MenuAction::Save;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z) && state.canUndo) return MenuAction::Undo;
    if ((ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) && state.canRedo) return MenuAction::Redo;
    if (state.focus == MenuFocus::Map && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D) && state.verb[kDuplicate]) return MenuAction::Duplicate; // (the browsers handle theirs on their rows)
    for (int i = 0; i < static_cast<int>(Workspace::Count); i++)
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | static_cast<ImGuiKey>(ImGuiKey_1 + i))) {
            arg = i;
            return MenuAction::SwitchWorkspace;
        }
    return MenuAction::None;
}

void menuBarProbe(bool record, const char *forceOpen) {
    gRecord = record;
    gForce = forceOpen != nullptr ? forceOpen : "";
    gSeen.clear();
}

std::vector<std::string> menuBarSeen() { return gSeen; }
