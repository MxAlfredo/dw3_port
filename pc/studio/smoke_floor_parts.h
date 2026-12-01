// The headless proof of floor by reference (--studio-test-floor-parts, W32): on a mod stage whose "floorParts" take an original's floor (the training field's seabed and tunnel) it checks that the
// floor the map shows (the Floor layer's plane) and the checks read is the composed one: a cell the original closes (a fence, a rock) is closed, the two ends walk to each other on foot, and the exits stand on
// open floor; and that saving writes only the mod's own floor (every cell of floor.png closed), never the original's cells (ADR-001). Run it on a scratch COPY of the mod with the exported data and
// DW3_USER_DIR a scratch folder. Prints one line per step and "studio: floor parts ok".
#ifndef DW3_STUDIO_SMOKE_FLOOR_PARTS_H
#define DW3_STUDIO_SMOKE_FLOOR_PARTS_H

#include <memory>
#include <string>

#include "stage_view.h"

bool runFloorPartsTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
