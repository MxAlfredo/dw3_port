// The headless proof of the Digimon and enemy form (--studio-test-digimon): the base picker with names, an original opened read-only with the game's own values
// (the shim's table), a new Digimon from a base, the ranges and references refused with the shim's reasons, Save and the game's loader on the saved file, a change
// of an original (the folder d<nnn>), the members of the file the form does not edit kept, where an enemy appears, and the names the table editor shows. Run it on
// a scratch user folder with a copy of the mods; give the disc as boot's first argument (boot "<disc>.bin" --studio --studio-test-digimon) to run the loader's
// enemy and model checks too (without it those steps say so and are skipped).
#ifndef DW3_STUDIO_SMOKE_DIGIMON_H
#define DW3_STUDIO_SMOKE_DIGIMON_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: digimon script ok". False with a reason in err.
bool runDigimonTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
