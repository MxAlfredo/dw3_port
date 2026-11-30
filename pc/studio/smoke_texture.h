// The headless proof of the texture brush (--studio-test-texture-brush, W5c): on a scratch COPY of training-field:lower and the player's exported data it paints a stroke
// of cells of stage 330's background (one part with a repeat for the block, one for the stray cell), checks the stage's backgroundParts, the picture the map shows and the floor
// under the cells (the value the original has there), undoes it (equal to the start), redoes it, saves, reopens and validates; then the stroke over the same place (the part
// under it goes), the edge of the map, "paint floor too" off and the most parts a stage takes. Prints one line per step and "studio: texture brush script ok".
#ifndef DW3_STUDIO_SMOKE_TEXTURE_H
#define DW3_STUDIO_SMOKE_TEXTURE_H

#include <memory>
#include <string>

#include "stage_view.h"

bool runTextureTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
