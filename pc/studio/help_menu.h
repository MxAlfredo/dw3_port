// The Help menu's content: the keyboard shortcuts window, the About window and where the modding guide is.
#ifndef DW3_STUDIO_HELP_MENU_H
#define DW3_STUDIO_HELP_MENU_H

#include <string>
#include <vector>

#include "i18n.h"

struct HelpUi {
    bool shortcutsRequested = false; // Help > Keyboard shortcuts: the window opens next frame
    bool aboutRequested = false;
    bool shortcutsOpen = false;
    bool aboutOpen = false;
};

// One line of the shortcuts window: the keys and what they do, in the Studio's language. The list is the bindings the code reads (menu_bar.cpp, tools.cpp,
// tool_select.cpp, map_view.cpp, ui_scale.cpp); the tool letters come from the tool table itself.
struct ShortcutRow {
    std::string keys, what;
};
std::vector<ShortcutRow> helpShortcutRows();

// The modding guide the install carries, in the language ("README.md" Spanish, "README.en.md" English): its path, or empty when no copy is found next to the
// program or in the source tree it was built from. `exeDir` is the program's folder (with a trailing separator, or empty).
std::string helpGuideFile(StudioLang lang, const std::string &exeDir);
// "Mod Studio 2.1.0": the port's version (shim/port_version.h).
std::string helpVersionLine();

// Draws the two windows when they are open.
void drawHelpWindows(HelpUi &ui);

#endif
