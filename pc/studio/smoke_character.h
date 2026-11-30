// The headless proof of the Main character section (--studio-test-main-character, W12 + W9 U4): the three parts are listed under the game and every mod, the balloon
// styles 0..10 compile to the raw rows the port's balloon reads and back, the where-used scan finds the rows of a stage.json (new stage and patch shapes) and the real
// mods' talks, the player's sprites come from the export, and a link of the section reaches the Studio as a request. Run it on a scratch user folder with a copy of the mods.
// Prints one line per step and "studio: main-character script ok".
#ifndef DW3_STUDIO_SMOKE_CHARACTER_H
#define DW3_STUDIO_SMOKE_CHARACTER_H

#include <functional>
#include <string>

#include "stage_browser.h"

bool runMainCharacterTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
