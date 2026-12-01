// The headless proof of the effects a mod brings (--studio-test-effects, World Editor W37f): a mod makes a 2D battle effect from PNGs it authors here (reduced to what the game's 4-bit
// textures hold), saves it, and replaces one of the game's effects with another; an edited script uses both (by name, "<mod>:<effect>"); --validate-mod accepts the mod, and the game's
// own battle test plays the technique with both effects started from the mod. Run it on a scratch user folder with a copy of the mods, with the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_EFFECTS_H
#define DW3_STUDIO_SMOKE_EFFECTS_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints what it checked and "studio: effects ok". False with a reason in err.
bool runEffectsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
