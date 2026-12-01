// The tools of the Map panel: the table that drives the tool strip and the options bar, and the state they share.
//
// Adding a tool means adding a row to the table in tools.cpp. A tool lists the kinds of option it has (OptionKind) and
// the options bar draws exactly those; what the tool DOES on the map is handled in map_view.cpp (handleToolInput).
#ifndef DW3_STUDIO_TOOLS_H
#define DW3_STUDIO_TOOLS_H

#include <string>

#include "imgui.h"
#include "places.h"
#include "stage_view.h"

enum class Tool { Select, FloorBrush, AreaBrush, Spawn, Actor, Exit, HiddenSpot, Piece, Texture, Count };

// The kinds of option an options bar can show; a tool has a set of them (bits of ToolInfo::options).
enum OptionKind {
    OPT_FLOOR_VALUE = 1 << 0, // pick a value of the floor, with the legend colours
    OPT_AREA_VALUE = 1 << 1,  // pick an area number, with the legend colours
    OPT_BRUSH_SIZE = 1 << 2,  // brush size in map pixels
    OPT_PIXEL = 1 << 3,       // paint pixel by pixel instead of in 8 px blocks
};

struct ToolInfo {
    const char *name;     // "Floor brush"
    const char *letter;   // the shortcut, one letter: "B" (shown as a caption and in the tooltip)
    const char *icon;     // the strip's icon (icons.h)
    ImGuiKey key;
    unsigned options;     // OptionKind bits
    bool implemented;     // false: the options bar says "coming next"
    const char *hint;     // one line under the options: what the tool will do
};

struct ToolState {
    Tool active = Tool::Select;
    int floorValue = 0;  // the value the floor brush paints
    int areaValue = 1;   // the number the area brush paints
    int brushSize = 1;   // pixels
    PlaceKind placeKind = PlaceKind::Exit; // what the exit tool (Tool::Exit) draws: an exit, a dig hole, a Submarimon port or a fishing spot
    bool pixelPaint = false; // false: a stroke snaps to 8 px blocks (keeps the TMPK compact); true: exact pixels
};

const ToolInfo &toolInfo(Tool t);
// What the toolbar calls the tool, in the Studio's language, and its icon: the name and icon of what it makes, never a generic "Place" (the exit tool takes the kind chosen in its options: "Exit", "Dig hole"...).
std::string toolLabel(Tool t);
const char *toolIcon(Tool t);
// The name of a floor value for the options bars ("Closed", "Flat", "Ramp"...), the one the floor palette shows.
std::string toolFloorName(int value);

// Locks the tools the open stage cannot use, with a tooltip that says why: while an original stage is open (read-only) every tool but Select, and in a patch the two
// brushes and the Spawn tool. Call it every frame with the open stage's readOnly and patch (false, false for none).
void toolsSetStage(bool readOnly, bool patch);
// The tool that works now: the chosen one, or Select while the tools are locked.
Tool activeTool();
// True when the open stage can use the tool at all (toolsSetStage): every tool on a stage of a mod; Select and Pieces on an original; on a patch the tools that add (not the brushes, Spawn or Texture).
bool toolOffered(Tool t);
// Why the tool is off on the open stage and what to do instead (its tooltip); empty when it is offered. A patch only adds to the original, so the brushes, Spawn, Pieces and Texture say so (S8).
std::string toolLockedReason(Tool t);
// Chooses the tool; when the current mode (modes.h) does not have it the mode switches to the first one that does. The keys, the Place menu and the asset palettes choose through this.
void toolChoose(Tool t);
ToolState &toolState(); // one state for the Studio: the tool stays chosen when another stage opens

// The tool letters (V B A S C P H L T) switch tools, and 1-9 pick the kind of place while the Place tool is active; ignored while typing in a field or with Ctrl held.
void toolHandleShortcuts();

// --studio-shot-place: chooses the Place tool and opens its kind combo, for the screenshot.
void toolsShotPlace();

// --studio-shot-palette: chooses the floor (1) or the area (2) brush and opens its palette, for the screenshot.
void toolsShotPalette(int which);

// The floating toolbar inside the map: one icon button a tool (20 px; the name, the key and the hint in the tooltip), drawn in a child window at `screenPos` (the map's top left
// corner plus a margin) that grows down as far as `maxHeight` and then into a second column. On an original stage (read-only) it offers Select and Pieces (save a region as a piece) only. The child window takes the mouse
// over it, so a click on the toolbar never reaches the map. Call it after the map is drawn.
void drawToolbar(ImVec2 screenPos, float maxHeight);

// The bar with the active tool's options only (no sentence: the hint is the status bar's). Returns false, drawing nothing, when the tool has no options. `view` gives the legend values to pick from.
bool drawToolOptions(StageView &view);
// The one line the status bar shows for the active tool on this stage: what the tool does with the mouse, or why it only looks (a read-only original, an original item in a patch).
const char *toolStatusHint(const StageView &view);
// The name of the floor value the status bar shows under the cursor: "Closed", "Flat", "Ramp 5", "Mirrored ramp 17"; "Value 9" for one the game has no meaning for.
std::string toolFloorStatusName(int value);

// The row under the options with the selected item's kind and id, and its Delete and Duplicate buttons. Draws nothing
// when no item is selected.
void drawSelectionBar(StageView &view);
// The same actions as that row's buttons, for the Edit menu: Duplicate copies the selected item (a copy with a new id), Delete removes the selected item or placed piece. They do
// nothing and return false when the selection cannot (an original stage, an original item of a patch, nothing selected).
bool toolsCanDuplicate(const StageView &view);
bool toolsCanDelete(const StageView &view);
bool toolsDuplicateSelected(StageView &view);
bool toolsDeleteSelected(StageView &view);

#endif
