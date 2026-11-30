// The headless proof of the Assets browser (--studio-test-assets, W11 slice 7): the categories each mode shows, the search, a simulated drop of a piece, an object and a character on a mod
// stage (one undoable edit each, the tools' own commands), an original that refuses every drop, a patch that takes only characters, and a click that chooses the asset in its tool.
// Prints one line per step and "studio: assets script ok".
#ifndef DW3_STUDIO_SMOKE_ASSETS_H
#define DW3_STUDIO_SMOKE_ASSETS_H

#include <memory>
#include <string>

#include "stage_view.h"

// `pv` is a mod stage (a scratch copy of training-field:lower); the proof opens an original (s330) and a patch (betamon-pack:s330) itself.
bool runAssetsTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
