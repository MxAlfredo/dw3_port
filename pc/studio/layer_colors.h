// False colours of the map layers (ADR-017 section 3): the planes hold indices, so the Studio paints them with a
// legend a modder can read. The same functions colour the textures and the legend swatches.
#ifndef DW3_STUDIO_LAYER_COLORS_H
#define DW3_STUDIO_LAYER_COLORS_H

#include <cstdint>

#include "stage_view.h"

struct Rgba {
    uint8_t r, g, b, a;
};

// The colour of one index of a layer. The background is coloured by its own palette in stage_view.cpp, not here.
Rgba layerColor(LayerId layer, int value);

// "closed", "slope 3" ... what the value means in that layer. Written into a caller's buffer.
void layerValueLabel(LayerId layer, int value, char *out, int outSize);

#endif
