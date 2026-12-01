// The workspaces (W38a, S28): the Studio's top-level screens, [Field | Battle | Characters | Data | Media | Test]. Each has its own set of panels (what the View menu lists for it), its own
// default dock layout and its own saved layout, so what belongs to one never gets in the way of another; a workspace's panels are not drawn in the others.
//
// How the layouts are kept: Dear ImGui has ONE dock layout at a time (a window has one dock place). Leaving a workspace saves the layout's window and dock settings (SaveIniSettingsToMemory,
// without the [StudioPrefs] section) to memory and to studio-layout-<workspace>.ini next to studio.ini; entering one loads its saved text (LoadIniSettingsFromMemory) or, the first time, builds its
// default preset with the dock builder. studio.ini itself always holds the layout of the workspace that was open when the Studio closed, plus [StudioPrefs] Workspace= and Panels.<workspace>=.
// The 3D documents (3D model, Effects, DNA animation, the script editor) stay open across workspaces: they are only drawn in Battle.
#ifndef DW3_STUDIO_WORKSPACES_H
#define DW3_STUDIO_WORKSPACES_H

#include <string>

#include "imgui.h"
#include "menu_bar.h"
#include "panels.h"

enum class Workspace { Field, Battle, Characters, Data, Media, Test, Count };

const char *workspaceName(Workspace w);  // the tab's text in English; tr() it
const char *workspaceId(Workspace w);    // "field", "battle", ...: the ini's and --studio-workspace's name
const char *workspaceIcon(Workspace w); // its Lucide glyph
const char *workspaceAbout(Workspace w); // one line for the tab's tooltip
bool workspaceParse(const char *id, Workspace &out);

Workspace currentWorkspace();
// Asks for the switch; it is done at the start of the next frame (workspaceBeginFrame). The same workspace is a no-op.
void setWorkspace(Workspace w);

// True when the panel belongs to the workspace: the View menu lists it there and it is drawn there. A panel can only be turned on in a workspace that has it.
bool workspaceHasPanel(Workspace w, Panel p);
// The panels the workspace opens by default (a bit per Panel); the 3D documents are never in it (they open on request).
unsigned workspaceDefaultPanels(Workspace w);
// True when `p` is drawn now: the current workspace has it. The 3D documents ask this before drawing, so they stay open (and keep their state) while another workspace shows.
bool workspaceShows(Panel p);
// Opens a 3D document's workspace: a model, a script, an effect or a DNA animation asked to open, so Battle comes forward.
void workspaceOpenBattleDocument();

// Where the layouts of the other workspaces are kept (the folder of studio.ini); empty keeps them in memory only. Call once, before the first frame.
void workspaceInit(const std::string &iniFile);
// Starts in this workspace (--studio-workspace) instead of the ini's.
void workspaceStartIn(Workspace w);

// Call once a frame, right after ImGui::NewFrame and before any window: reads the ini's workspace the first time, does the pending switch and keeps the panels' bits.
void workspaceBeginFrame();
// Forgets every saved layout and panel set (not the files: they are written again as workspaces are left), so each workspace starts from its preset. The proof starts with it.
void workspaceForgetSaved();
// Asks for the current workspace's default layout and panels (View > Reset this workspace's layout, a missing or old layout).
void workspaceRequestBuild();
// True once, when the dock space must be built; then call workspaceBuildLayout.
bool workspaceTakeBuild();
void workspaceBuildLayout(ImGuiID dock);
// The "Start" tab of the workspaces whose centre is for documents (Battle, Characters, Data, Media): a line saying where to begin and the documents opened lately there, shown only while no other document is open there. Call once a frame, after the dock space.
void workspaceDrawStart();
// The dock node in the middle of the current workspace, where the documents of Characters, Data and Media open (0 when it has none); and a counter that changes every time the layout is rebuilt,
// so a document knows it must dock again.
ImGuiID workspaceCentreDock();
int workspaceLayoutEpoch();
// False in the frames after a switch or a layout build, while the dock settles (a screenshot waits for it).
bool workspaceSettled();

// The bar under the menu: the workspace tabs and, at the right, Undo, Redo, Save and Test (the menu's own actions, returned like the menu's). Draw it after the menu bar and before the dock space.
MenuAction drawWorkspaceBar(const MenuState &state);

#endif
