// The dockable panels and whether each one is shown (View menu). A closed panel is not drawn at all.
#ifndef DW3_STUDIO_PANELS_H
#define DW3_STUDIO_PANELS_H

enum Panel { PANEL_MODS, PANEL_MAP, PANEL_SCENE, PANEL_INSPECTOR, PANEL_PROBLEMS, PANEL_FLAGS, PANEL_ASSETS, PANEL_STORY, PANEL_MECHANICS, PANEL_MODEL3D, PANEL_EFFECTS, PANEL_DNA, PANEL_BATTLE, PANEL_SLOTS, PANEL_TECHS, PANEL_MODELFORM, PANEL_STAGE, PANEL_COUNT };

const char *panelTitle(Panel p); // "Mods", "Map", "Scene", "Inspector", "Problems", "Flags", "Assets", "Story guide", "Mechanics", "3D model", "Effects" (the last four closed until the View menu or a request opens them)
bool &panelOpen(Panel p);        // read it to know if the panel shows; the View menu writes it
// The open panels as a mask (a bit per Panel), for the workspaces (workspaces.h) that each keep their own.
unsigned panelMask();
void setPanelMask(unsigned mask);

#endif
