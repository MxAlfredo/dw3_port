// The headless proof of the asset library recognised from the originals (--studio-test-asset-library, W10b): the Objects grid browses the frames of every exported original stage (grouped
// by place, searchable), each frame knows its y-sort offset and its footprint (the closed floor cells under its base in its own stage), and placing one from ANOTHER stage on a mod stage writes
// its sheet reference, its sort line and the footprint in ONE undoable edit that Remove takes back byte for byte. Prints one line per step.
#ifndef DW3_STUDIO_SMOKE_ASSET_LIBRARY_H
#define DW3_STUDIO_SMOKE_ASSET_LIBRARY_H

#include <memory>
#include <string>

#include "stage_view.h"

// `pv` is a mod stage (a scratch copy of training-field:lower).
bool runAssetLibraryTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
