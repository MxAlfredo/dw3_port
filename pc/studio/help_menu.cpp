// The Help menu's content; see help_menu.h.
#include "help_menu.h"

#include <filesystem>

#include "imgui.h"
#include "tools.h"
#include "ui_widgets.h"

#include "../shim/port_version.h"

namespace fs = std::filesystem;

std::vector<ShortcutRow> helpShortcutRows() {
    std::vector<ShortcutRow> rows = {
        {"Ctrl+S", tr("Save the stage")},
        {"Ctrl+Z", tr("Undo")},
        {"Ctrl+Y, Ctrl+Shift+Z", tr("Redo")},
        {"F5", tr("Test the stage in the game")},
        {"Ctrl +  /  Ctrl -  /  Ctrl 0", tr("Text bigger / smaller / reset")},
        {"Del", tr("Remove the selected item")},
        {"Arrows  (Shift: 8 px)", tr("Nudge the selected item")},
        {tr("Mouse wheel"), tr("Zoom the map")},
        {tr("Middle button drag"), tr("Move the map")},
        {tr("Right button drag"), tr("Move the map (tools that do not erase)")},
        {"Space + drag", tr("Move the map while selecting pixels")},
        {"Esc", tr("Close a window or cancel")},
    };
    for (int i = 0; i < static_cast<int>(Tool::Count); i++) {
        const Tool t = static_cast<Tool>(i);
        rows.push_back({toolInfo(t).letter, toolLabel(t)});
    }
    rows.push_back({"1 - 9", tr("The kind of spot while the Exit tool is chosen")});
    return rows;
}

std::string helpGuideFile(StudioLang lang, const std::string &exeDir) {
    const char *name = lang == StudioLang::Spanish ? "README.md" : "README.en.md";
    std::vector<fs::path> roots;
    if (!exeDir.empty()) {
        // next to the program, one folder up (an install with a docs folder) and the source tree the program was built in (pc/build/boot)
        roots = {fs::path(exeDir) / "docs/modding", fs::path(exeDir) / "../docs/modding", fs::path(exeDir) / "../../docs/modding", fs::path(exeDir) / "../../../docs/modding"};
    }
    roots.push_back(fs::path("docs/modding"));
    for (const fs::path &r : roots) {
        std::error_code ec;
        const fs::path f = r / name;
        if (fs::is_regular_file(f, ec)) return fs::weakly_canonical(f, ec).string();
    }
    return "";
}

std::string helpVersionLine() { return trf("Mod Studio for the DW3 PC port, version %s", PORT_VERSION); }

void drawHelpWindows(HelpUi &ui) {
    const ImVec2 centre = ImGui::GetMainViewport()->GetCenter();
    if (ui.shortcutsRequested) {
        ui.shortcutsRequested = false;
        ui.shortcutsOpen = true;
    }
    if (ui.aboutRequested) {
        ui.aboutRequested = false;
        ui.aboutOpen = true;
    }
    if (ui.shortcutsOpen) {
        ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0), ImGuiCond_Appearing);
        if (ImGui::Begin(trId("Keyboard shortcuts"), &ui.shortcutsOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking)) {
            if (uiGridBegin("##shortcuts")) {
                for (const ShortcutRow &r : helpShortcutRows()) {
                    uiGridRow(r.keys.c_str());
                    ImGui::TextWrapped("%s", r.what.c_str());
                }
                uiGridEnd();
            }
        }
        ImGui::End();
    }
    if (ui.aboutOpen) {
        ImGui::SetNextWindowPos(centre, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin(trId("About the Mod Studio"), &ui.aboutOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking)) {
            ImGui::TextUnformatted(helpVersionLine().c_str());
            ImGui::Spacing();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
            ImGui::TextWrapped("%s", tr("Make mods for Digimon World 3: stages, Digimon, partners, items, art and texts. The game's own data is read from your disc; nothing of it is stored in a mod."));
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    }
}
