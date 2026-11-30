// The headless proof of the editing modes and the original / patch states (--studio-test-modes, W11 slices 5-6): every mode offers exactly its tools, a tool shortcut switches to a mode that has
// it, the selection survives a mode change and the mode is kept for the next session, an original stage offers only Select (and Pieces) and "Create patch" (which writes the smallest patch and
// opens as one), a patch offers only the tools that add, and the Inspector's groups for an actor are data. Prints one line per step and "studio: modes script ok".
#ifndef DW3_STUDIO_SMOKE_MODES_H
#define DW3_STUDIO_SMOKE_MODES_H

#include <memory>
#include <string>

#include "stage_view.h"

// `pv` is a mod stage (a scratch copy of training-field:lower); the proof opens an original (s330) and a patch (betamon-pack:s330) itself. `modsDir` is the scratch user folder's mods.
bool runModesTest(std::unique_ptr<StageView> &pv, const std::string &modsDir, std::string &err);

#endif
