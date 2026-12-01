// The headless proof of authoring a technique script for a mod Digimon (--studio-test-script-edit, World Editor W37e): every original script (2135) goes bytes -> rows ->
// JSON -> rows -> bytes with identical bytes; a mod Digimon copies an original script into its own folder, edits a row, saves, validates (--validate-mod) and the game's
// loader serves the edited bytes for that slot; the edited technique plays in the Studio's player and in the game's own battle test; the playback's real target and
// DNA models load. Run it on a scratch user folder with a copy of the mods, with the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_SCRIPT_EDIT_H
#define DW3_STUDIO_SMOKE_SCRIPT_EDIT_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints the counts and "studio: script edit ok". False with a reason in err.
bool runScriptEditTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
