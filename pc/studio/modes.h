// The editing modes (W11 slice 5): the tabs under the menu bar, [Terrain | Objects | Characters & events | Story | Test]. A mode only filters which tools the floating toolbar
// offers and which panel comes forward; the stage data, the selection and every command stay the same. The last mode is kept in studio.ini ([StudioPrefs] Mode=).
#ifndef DW3_STUDIO_MODES_H
#define DW3_STUDIO_MODES_H

#include <vector>

#include "menu_bar.h"
#include "tools.h"

enum class Mode { Terrain, Objects, Events, Story, Test, Count };

const char *modeName(Mode m);  // the tab's text in English ("Characters & events"); tr() it
const char *modeIcon(Mode m);  // its Lucide glyph
const char *modeAbout(Mode m); // one line for the tab's tooltip

Mode currentMode();
// Picks the mode: when the active tool is not in it the tool becomes Select. With `focusPanel` (a click on the tab) the panel the mode works in asks for the focus (modeTakeFocus); a tool's key does not take the focus from the map.
void setMode(Mode m, bool focusPanel = false);

// True when the mode's own table has the tool (what it lists, whatever the open stage allows).
bool modeHasTool(Mode m, Tool t);
// The tools the toolbar shows in the mode on the open stage (toolsSetStage): the mode's table, minus what the stage cannot use (an original stage: Select and Pieces only; a patch: only the
// tools that add), in the toolbar's order.
std::vector<Tool> modeToolsOffered(Mode m);
// The first mode, in tab order, that has the tool (the one a shortcut for a tool the current mode lacks switches to).
Mode modeFor(Tool t);

// Panel focus the last setMode asked for: 1 the Inspector, 2 the Story guide (which is opened); 0 none. Taking it clears it.
int modeTakeFocus();

// The bar under the menu: the mode tabs and, at the right, Undo, Redo, Save and Test (the menu's own actions, returned like the menu's). Draw it after the menu bar and before the dock space.
MenuAction drawModeBar(const MenuState &state);

#endif
