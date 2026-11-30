// False colours of the map layers; see layer_colors.h. Meaning of the values: docs/stages.md section 13.
#include "layer_colors.h"
#include "i18n.h"

#include <cmath>
#include <cstdio>

namespace {

// Colour n of a ring of hues that keeps neighbouring numbers apart (the golden angle).
Rgba hue(int n, uint8_t alpha) {
    float h = std::fmod(static_cast<float>(n) * 0.61803f, 1.0f) * 6.0f;
    float s = 0.75f, v = 0.95f;
    int i = static_cast<int>(h);
    float f = h - static_cast<float>(i);
    float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float r = v, g = t, b = p;
    switch (i % 6) {
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    case 5: r = v; g = p; b = q; break;
    default: break;
    }
    return {static_cast<uint8_t>(r * 255), static_cast<uint8_t>(g * 255), static_cast<uint8_t>(b * 255), alpha};
}

Rgba floorColor(int v) {
    if (v == 0) return {215, 50, 50, 200};  // closed: red
    if (v == 1) return {70, 190, 90, 120};  // flat: soft green
    if (v >= 2 && v <= 7) return {static_cast<uint8_t>(40 + 12 * (v - 2)), static_cast<uint8_t>(110 + 10 * (v - 2)), 235, 190}; // slopes: blue
    if (v >= 16 && v <= 23) return {240, static_cast<uint8_t>(120 + 12 * (v - 16)), 40, 190}; // mirrored slopes: orange
    return {255, 0, 255, 230}; // a value the game has no meaning for
}

} // namespace

Rgba layerColor(LayerId layer, int value) {
    switch (layer) {
    case LAYER_FLOOR:
    case LAYER_FLOOR1: return floorColor(value);
    case LAYER_AREAS: return value == 0 ? Rgba{0, 0, 0, 0} : hue(value, 170);
    case LAYER_TRIGGERS: return value == 0 ? Rgba{0, 0, 0, 0} : hue((value & 31) + 3, 190); // by slot: the direction is in the label
    default: return {0, 0, 0, 0};
    }
}

void layerValueLabel(LayerId layer, int value, char *out, int outSize) {
    switch (layer) {
    case LAYER_FLOOR:
    case LAYER_FLOOR1:
        if (value == 0) std::snprintf(out, outSize, "%s", tr("0 closed"));
        else if (value == 1) std::snprintf(out, outSize, "%s", tr("1 flat"));
        else if (value >= 2 && value <= 7) std::snprintf(out, outSize, tr("%d slope"), value);
        else if (value >= 16 && value <= 23) std::snprintf(out, outSize, tr("%d mirrored slope"), value);
        else std::snprintf(out, outSize, tr("%d unknown"), value);
        break;
    case LAYER_AREAS: std::snprintf(out, outSize, tr("zone %d"), value); break;
    case LAYER_TRIGGERS: std::snprintf(out, outSize, tr("slot %d dir %d"), value & 31, value >> 5); break;
    default: std::snprintf(out, outSize, "%d", value); break;
    }
}
