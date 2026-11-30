// The headless proof of the patch editor (--studio-test-patch): opens a patch of an original stage (a mod's stages/sNNN), checks the original's items come
// first and are locked, edits the added ones through the commands the tools and the Inspector use, undoes and redoes, saves, opens the file again and
// compares: only the "actors.add" list may differ from the file the test started from.
// Run it on a scratch COPY of a mod: it writes the patch file.
#ifndef DW3_STUDIO_SMOKE_PATCH_H
#define DW3_STUDIO_SMOKE_PATCH_H

#include <memory>
#include <string>

#include "stage_view.h"

// Prints one line per step and "studio: patch script ok". False with a reason in err when a step fails. `pv` is replaced by the reopened view.
bool runPatchTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
