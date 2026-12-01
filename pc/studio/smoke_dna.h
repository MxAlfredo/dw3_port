// The headless proof of the Pair / DNA panel's model (--studio-test-dna): what a form pairs with (the game's own pairs read only, the mod's record), adding, editing and
// removing a record with the loaders' words for a refusal, the browser listing the pair, the blast forms written and read back, and the command that plays the pair's
// animation in the game. Run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_DNA_H
#define DW3_STUDIO_SMOKE_DNA_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: dna script ok". False with a reason in err.
bool runDnaTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
