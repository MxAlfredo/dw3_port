// The headless proof of the 2D/3D previews (--studio-test-previews): a Digimon of a mod resolves a model (by reference, its base's) and produces triangles, an original
// fighter too; a partner resolves its portrait, icon and field frame from the mod and, where the mod has none, from its base; an encounter's enemies (the game's and a
// mod's) resolve a model and a static snapshot; a menu screen of the export has a first piece; the live view is one at a time and is released when its form stops
// drawing it. Run it on a scratch user folder with copies of the example mods and the game's data exported.
#ifndef DW3_STUDIO_SMOKE_PREVIEWS_H
#define DW3_STUDIO_SMOKE_PREVIEWS_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: previews script ok". False with a reason in err.
bool runPreviewsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
