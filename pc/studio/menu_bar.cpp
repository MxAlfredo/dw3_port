// The main menu bar and the shortcuts; see menu_bar.h.
#include "menu_bar.h"
#include "i18n.h"

#include "imgui.h"
#include "panels.h"
#include "places.h"
#include "tools.h"
#include "ui_scale.h"

namespace {

// "Undo move actor1": the verb, what it undoes, and a fixed id so the item is the same in every language.
std::string withLabel(const char *verb, const std::string &label, const char *id) {
    return (label.empty() ? std::string(verb) : std::string(verb) + " " + label) + "###" + id;
}

void drawFileMenu(const MenuState &st, MenuAction &out) {
    if (!ImGui::BeginMenu(trId("File"))) return;
    if (ImGui::MenuItem(trId("New mod..."))) out = MenuAction::NewMod;
    if (ImGui::MenuItem(trId("Install mod..."))) out = MenuAction::InstallMod;
    if (ImGui::MenuItem(trId("Export mod (zip)..."), nullptr, false, st.hasMod)) out = MenuAction::ExportMod;
    if (ImGui::MenuItem(trId("Open the mod folder"), nullptr, false, st.hasMod)) out = MenuAction::OpenModFolder;
    ImGui::Separator();
    if (ImGui::MenuItem(trId("Save"), "Ctrl+S", false, st.hasStage && st.dirty)) out = MenuAction::Save;
    if (ImGui::MenuItem(trId("Revert"), nullptr, false, st.hasStage && st.dirty)) out = MenuAction::Revert;
    if (ImGui::MenuItem(trId("Restore the version before this session..."), nullptr, false, st.canRestore)) out = MenuAction::RestoreSession;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Puts the stage (and its mod's texts) back as they were before the first Save of this session. What is there now is kept in the mods' .trash folder."));
    if (ImGui::MenuItem(trId("Create patch..."), nullptr, false, st.canCopy)) out = MenuAction::CreatePatch;
    if (ImGui::MenuItem(trId("Copy as new stage..."), nullptr, false, st.canCopy)) out = MenuAction::CopyAsNew;
    if (ImGui::MenuItem(trId("Close stage"), nullptr, false, st.hasStage)) out = MenuAction::Close;
    ImGui::Separator();
    if (ImGui::MenuItem(trId("Export the game's data..."))) out = MenuAction::ExportData;
    ImGui::Separator();
    if (ImGui::MenuItem(trId("Quit"))) out = MenuAction::Quit;
    ImGui::EndMenu();
}

void drawEditMenu(const MenuState &st, MenuAction &out) {
    if (!ImGui::BeginMenu(trId("Edit"))) return;
    if (ImGui::MenuItem(withLabel(tr("Undo"), st.undoLabel, "undo").c_str(), "Ctrl+Z", false, st.canUndo)) out = MenuAction::Undo;
    if (ImGui::MenuItem(withLabel(tr("Redo"), st.redoLabel, "redo").c_str(), "Ctrl+Y", false, st.canRedo)) out = MenuAction::Redo;
    ImGui::Separator();
    if (ImGui::MenuItem(trId("Duplicate"), nullptr, false, st.canDuplicate)) out = MenuAction::Duplicate;
    if (ImGui::MenuItem(trId("Delete"), "Del", false, st.canDelete)) out = MenuAction::Delete;
    ImGui::EndMenu();
}

void drawHelpMenu(MenuAction &out) {
    if (!ImGui::BeginMenu(trId("Help"))) return;
    if (ImGui::MenuItem(trId("Keyboard shortcuts"))) out = MenuAction::ShowShortcuts;
    if (ImGui::MenuItem(trId("Modding guide"))) out = MenuAction::OpenGuide;
    ImGui::Separator();
    if (ImGui::MenuItem(trId("About the Mod Studio"))) out = MenuAction::ShowAbout;
    ImGui::EndMenu();
}

// Exits and spots: the kinds of spot the exit tool draws; choosing one picks the tool and the kind, then a rectangle on the map places it.
void drawPlaceMenu(const MenuState &st) {
    if (!ImGui::BeginMenu(trId("Exits and spots"))) return;
    for (PlaceKind k : placeableKinds()) {
        const PlaceInfo info = placeInfo(k);
        std::string label = std::string("+ ") + info.label + "###place" + std::to_string(static_cast<int>(k));
        if (ImGui::MenuItem(label.c_str(), nullptr, false, st.canPlace)) {
            toolState().placeKind = k;
            toolChoose(Tool::Exit);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", info.about);
    }
    ImGui::EndMenu();
}

void drawViewMenu(MenuAction &out) {
    if (!ImGui::BeginMenu(trId("View"))) return;
    for (int i = 0; i < PANEL_COUNT; i++) ImGui::MenuItem(trId(panelTitle(static_cast<Panel>(i))), nullptr, &panelOpen(static_cast<Panel>(i)));
    ImGui::Separator();
    if (ImGui::MenuItem(trId("Text bigger"), "Ctrl +")) uiScaleBigger();
    if (ImGui::MenuItem(trId("Text smaller"), "Ctrl -")) uiScaleSmaller();
    if (ImGui::MenuItem(trId("Text size: reset"), "Ctrl 0")) uiScaleReset();
    ImGui::Separator();
    if (ImGui::MenuItem(trId("Reset layout"))) out = MenuAction::ResetLayout;
    if (ImGui::BeginMenu(trId("Language"))) {
        // The choice is kept in studio.ini (ui_scale.cpp's StudioPrefs entry).
        if (ImGui::MenuItem("English", nullptr, i18nLanguage() == StudioLang::English)) uiLanguageChoose(StudioLang::English);
        if (ImGui::MenuItem("Espa\xC3\xB1ol", nullptr, i18nLanguage() == StudioLang::Spanish)) uiLanguageChoose(StudioLang::Spanish);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

} // namespace

MenuAction drawMenuBar(const MenuState &state) {
    MenuAction out = MenuAction::None;
    if (ImGui::BeginMainMenuBar()) {
        drawFileMenu(state, out);
        drawEditMenu(state, out);
        drawPlaceMenu(state);
        drawViewMenu(out);
        if (ImGui::MenuItem(trId("Test"), "F5", false, state.hasStage && !state.testRunning)) out = MenuAction::Test; // starts the game in the open stage
        drawHelpMenu(out);
        ImGui::EndMainMenuBar();
    }
    return out;
}

MenuAction pollShortcuts(const MenuState &state) {
    ImGuiIO &io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return MenuAction::None;
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false) && state.hasStage) return MenuAction::Test;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && state.hasStage && state.dirty) return MenuAction::Save;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z) && state.canUndo) return MenuAction::Undo;
    if ((ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) &&
        state.canRedo)
        return MenuAction::Redo;
    return MenuAction::None;
}
