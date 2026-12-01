// Text size of the Studio. The font is Inter (a subset, scalable) at a base size, times the screen's DPI, times the user's
// own zoom (Ctrl +, Ctrl -, Ctrl 0 or View > Text size). The user's zoom and the interface language are saved in the Studio's ini file.
#ifndef DW3_STUDIO_UI_SCALE_H
#define DW3_STUDIO_UI_SCALE_H

#include <SDL.h>

#include "i18n.h"

// Call once after ImGui::CreateContext, before the first frame: loads the font, scales the style by the screen's DPI
// and registers the "text zoom" entry of the ini file.
void uiScaleInit(SDL_Window *window);

// The monospace font, only for what is code to the modder: ids, raw keys, file names typed into a field.
// Everything else is the text font (Inter).
void uiPushMono();
void uiPopMono();

// Switches the interface language and saves the choice in the ini file (View > Language).
void uiLanguageChoose(StudioLang lang);

void uiScaleBigger();
void uiScaleSmaller();
void uiScaleReset();

// True when the ini file was written with an older default dock layout (it has no Layout= line, or another number): the layout is built again once, so a panel that was
// added or renamed (the Scene tree replaced Layers) shows where it belongs instead of floating.
bool uiLayoutStale();
// The version the default layouts are written with (a saved layout of another version is not used).
int uiLayoutVersion();
// The workspace (workspaces.h) the ini keeps between sessions: its index, 0 (Field) when the ini has none; and the panels each workspace had open (a bit per Panel, -1: none saved). Setting marks the ini dirty.
int uiPrefWorkspace();
void uiPrefSetWorkspace(int workspace);
int uiPrefPanels(int workspace);
void uiPrefSetPanels(int workspace, int mask);
// The Field tool group (modes.h) the ini keeps between sessions: its index, 0 when the ini has none. Setting it marks the ini dirty.
int uiPrefMode();
void uiPrefSetMode(int mode);
// "Show all" of the Scene tree (scene_tree.h): false (the default) lists and draws only what belongs to the editing mode. Kept in the ini ([StudioPrefs] ShowAll=).
bool uiPrefShowAll();
void uiPrefSetShowAll(bool on);

// Reads Ctrl + / Ctrl - / Ctrl 0 once a frame.
void uiScaleHandleKeys();

#endif
