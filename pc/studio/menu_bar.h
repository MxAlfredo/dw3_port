// The main menu bar (File, Edit, View, Content, Test, Help) and the keyboard shortcuts that go with it (W38f, S28).
//
// One command has one place: every item of the bar appears once, and the commands that act on "the thing you are working on" (Save, Revert, Undo, Redo, Duplicate, Rename, Delete,
// Show usages) go to the focused context: the Mods or Battle browser's selected row, the Map's selected item, or the focused document. The bar does not change anything itself: it
// returns what the user asked for and the Studio does it (it may first have to ask about unsaved changes).
#ifndef DW3_STUDIO_MENU_BAR_H
#define DW3_STUDIO_MENU_BAR_H

#include <string>
#include <vector>

enum class MenuAction {
    None, Save, SaveAll, Revert, Close, Quit, Undo, Redo, ResetLayout, CreatePatch, Test, TestProfile, ExportData, RestoreSession,
    NewMod, InstallMod, ExportMod, OpenModFolder,
    Open, Duplicate, Rename, Delete, ShowUsages, OpenFolder, CopyToMod, // the row verbs (content_actions.h RowVerb), routed to the focused context
    NewContent,      // arg: the NewKind (content_actions.h)
    SwitchWorkspace, // arg: the Workspace (workspaces.h)
    ShowShortcuts, OpenGuide, ShowAbout
};

// Where Save, Undo, Duplicate... go: the last of these the user worked in (the menus themselves never take the focus).
enum class MenuFocus { Map, Browser, Document };

struct MenuNewItem {
    int kind = 0;     // content_actions.h NewKind
    std::string label; // translated
    std::string why;   // empty when it can be made now, else why not (the tooltip of the disabled item)
};

// What the menus need to know to enable or disable their items.
struct MenuState {
    MenuFocus focus = MenuFocus::Map;
    bool hasStage = false;     // a stage is open: Test (F5) can start the game in it
    bool canSave = false;      // the focused document or the stage has unsaved changes
    bool canSaveAll = false;   // any document or the stage has unsaved changes
    bool canRestore = false;   // the open stage was saved in this session: its version before the session can be put back
    bool hasMod = false;       // a mod is picked in the Mods panel: Export mod and Open the mod folder work on it
    bool canUndo = false, canRedo = false;
    bool testRunning = false;  // the game started by the last Test still runs: Test waits for it (one game at a time)
    std::string undoLabel, redoLabel; // "move spawn s1": shown after Undo / Redo
    bool verb[8] = {};         // the row verbs that work on the focused context now, in RowVerb order: Open, New, Duplicate, Rename, Delete, Show usages, Open folder, Copy to my mod
    std::string verbWhy[8];    // why not, for the others
    std::vector<MenuNewItem> newHere, newAll; // the "+" list of the current workspace, and every kind
    int workspace = 0;         // the current Workspace
};

// Draws the bar on the main viewport. Call it before the dock space so the panels sit under it. `arg` is the payload of NewContent and SwitchWorkspace.
MenuAction drawMenuBar(const MenuState &state, int &arg);

// Ctrl+S, Ctrl+Shift+S, Ctrl+Z, Ctrl+Y, Ctrl+Shift+Z, Ctrl+D (the Map's), Ctrl+1..6, F5 (Test). They work wherever the focus is, except while typing in a field or with a dialog open.
// Call it once a frame. (F2, Del and Ctrl+D also act in the browsers and the Map themselves, where their rows and tools are.)
MenuAction pollShortcuts(const MenuState &state, int &arg);

// For the proof: records the labels of the items the bar draws (menus and items, "###id" included), and forces the top-level menu named `forceOpen` ("File", "Edit"...) open;
// menuBarSeen returns what the last drawMenuBar drew. menuBarProbe(false, nullptr) stops both.
void menuBarProbe(bool record, const char *forceOpen);
std::vector<std::string> menuBarSeen();

#endif
