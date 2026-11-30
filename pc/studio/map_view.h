// The Map panel (ADR-017 section 3): the map of the open stage with a floating toolbar and zoom controls over it, an options bar above and a status bar under it.
// The layer controls live in the Scene tree. In T5a only the Select tool works: a click selects an item.
#ifndef DW3_STUDIO_MAP_VIEW_H
#define DW3_STUDIO_MAP_VIEW_H

#include "stage_view.h"

extern const char *const kMapWindow;

// Draws the panel. `view` may be null (no stage open).
void drawMapView(StageView *view);

// For the screenshot (--studio-shot-hover): from now on the map behaves as if the cursor were over this point of the map (in map pixels).
void mapViewForceHover(int mapX, int mapY);

// What the status bar says about the floor under the map pixel (x, y): "Closed", "Flat", "Ramp 5", "Mirrored ramp 17"... Empty when the pixel is outside the map or the stage has no floor.
std::string mapStatusFloorName(const StageView &view, int x, int y);

#endif
