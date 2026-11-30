// The headless proof of the Mechanics guide (--studio-test-mechanics, W14d): the seven element pairs equal the game's own table and the Field boost's behaviour (battletest),
// the resistance curve and the family bonus are the decomp's numbers, the digivolution and gym facts equal the tables the shim merges, and a Digimon form's summary shows its
// stats and resistances as the record holds them (original, result, a mod's change), with the family. Run it on a scratch user folder with a copy of the mods.
// Prints one line per step and "studio: mechanics script ok".
#ifndef DW3_STUDIO_SMOKE_MECHANICS_H
#define DW3_STUDIO_SMOKE_MECHANICS_H

#include <functional>
#include <string>

#include "stage_browser.h"

bool runMechanicsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
