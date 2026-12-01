// The main menu bar (File, Edit, View) and the keyboard shortcuts that go with it.
//
// The bar does not change anything itself: it returns what the user asked for and the Studio does it (it may first
// have to ask about unsaved changes).
#ifndef DW3_STUDIO_MENU_BAR_H
#define DW3_STUDIO_MENU_BAR_H

#include <string>

enum class MenuAction {
    None, Save, Revert, Close, Quit, Undo, Redo, ResetLayout, CopyAsNew, CreatePatch, Test, ExportData, RestoreSession,
    NewMod, InstallMod, ExportMod, OpenModFolder, Duplicate, Delete, ShowShortcuts, OpenGuide, ShowAbout
};

// What the menus need to know to enable or disable their items.
struct MenuState {
    bool hasStage = false; // a stage is open: Test (F5) can start the game in it
    bool dirty = false;
    bool canCopy = false; // an original stage is open: it can be copied as a new stage
    bool canRestore = false; // the open stage was saved in this session: its version before the session can be put back
    bool canPlace = false; // the open stage can take new places (an editable stage)
    bool hasMod = false;      // a mod is picked in the Mods panel: Export mod and Open the mod folder work on it
    bool canDuplicate = false; // the selected item can be copied (the same test as the Duplicate button of the Map)
    bool canDelete = false;    // the selected item can be removed (the same test as the Delete button of the Map)
    bool canUndo = false, canRedo = false;
    bool testRunning = false; // the game started by the last Test still runs: Test waits for it (one game at a time)
    std::string undoLabel, redoLabel; // "move spawn s1": shown after Undo / Redo
};

// Draws the bar on the main viewport. Call it before the dock space so the panels sit under it.
MenuAction drawMenuBar(const MenuState &state);

// Ctrl+S, Ctrl+Z, Ctrl+Y, Ctrl+Shift+Z, F5 (Test). They work wherever the focus is, except while typing in a field or with a
// dialog open. Call it once a frame.
MenuAction pollShortcuts(const MenuState &state);

#endif
