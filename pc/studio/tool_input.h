// What the map tools do with the mouse and the keyboard. Each tool file (tool_select, tool_brush, tool_place,
// tool_exit) has an Input function that builds EditCommands for v.history.run and a Draw function for its preview.
// map_view.cpp calls them for the active tool.
#ifndef DW3_STUDIO_TOOL_INPUT_H
#define DW3_STUDIO_TOOL_INPUT_H

#include <cmath>

#include "imgui.h"
#include "stage_view.h"

// The mouse on the map canvas for this frame.
struct MapMouse {
    bool hovered = false;      // the cursor is over the canvas
    bool focused = false;      // the Map window has the keyboard
    float mx = 0, my = 0;      // the cursor in map pixels (can be outside the map)
    ItemRef hit;               // the item under the cursor
    ImVec2 origin;             // screen position of map pixel (0, 0)
    float zoom = 1.0f;
    ImGuiID itemId = 0;        // the canvas widget: the owner of the keys the tools take (arrows)
    ImVec2 toScreen(float x, float y) const { return ImVec2(origin.x + x * zoom, origin.y + y * zoom); }
    int px() const { return static_cast<int>(std::floor(mx)); }
    int py() const { return static_cast<int>(std::floor(my)); }
};

// Select / Move: click selects, a drag moves (one command), arrows nudge, Delete removes.
void selectToolInput(StageView &v, const MapMouse &m);
// Deletes the item (one command), or asks first when other items mention its id. The Delete key and the options bar call it.
void requestDeleteItem(StageView &v, ItemRef ref);
// The "Delete it?" question when other items mention the item's id. Call it every frame, inside the Map window.
void drawDeleteConfirm(StageView &v);

// Floor and area brushes.
void brushToolInput(StageView &v, const MapMouse &m, LayerId layer);
void brushToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m, LayerId layer);

// Spawn and Actor: a click places a new item and selects it.
void placeToolInput(StageView &v, const MapMouse &m, ItemKind kind);

// Exit: dragging a rectangle makes a slot.
void exitToolInput(StageView &v, const MapMouse &m);
void exitToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m);

#endif
