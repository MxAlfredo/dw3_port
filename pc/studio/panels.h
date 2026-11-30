// The dockable panels and whether each one is shown (View menu). A closed panel is not drawn at all.
#ifndef DW3_STUDIO_PANELS_H
#define DW3_STUDIO_PANELS_H

enum Panel { PANEL_MODS, PANEL_MAP, PANEL_SCENE, PANEL_INSPECTOR, PANEL_PROBLEMS, PANEL_FLAGS, PANEL_ASSETS, PANEL_STORY, PANEL_MECHANICS, PANEL_MODEL3D, PANEL_COUNT };

const char *panelTitle(Panel p); // "Mods", "Map", "Scene", "Inspector", "Problems", "Flags", "Assets", "Story guide", "Mechanics", "3D model" (the last three closed until the View menu or a request opens them)
bool &panelOpen(Panel p);        // read it to know if the panel shows; the View menu writes it
void showAllPanels();

#endif
