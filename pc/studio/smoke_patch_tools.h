// The headless proof of the patch tools (--studio-test-patch-tools, W20, S8, S12, S15): on s330 of the game it makes a patch in a scratch mod (Create patch), checks that only the
// tools that add are offered and that each other tool says why it is off and what to do, adds one of everything a patch can add through the commands the UI uses (an actor with a
// talk, an exit of each kind, an event, a kick tree), changes an original battle zone (battles.patch), saves, reloads and checks the file and the validator (0 errors); on s825 it
// adds the battle zone its map paints and the game's list lacks (battles.add, no "key"). Then `--validate-mod` on the mod exits 0. Prints one line per step and "studio: patch tools script ok".
#ifndef DW3_STUDIO_SMOKE_PATCH_TOOLS_H
#define DW3_STUDIO_SMOKE_PATCH_TOOLS_H

#include <functional>
#include <string>
#include <vector>

#include "stage_view.h"

// `modsDir` is the scratch user folder's mods; `buildCommand(view, frames, args, why)` makes the Test button's command line for a view (args[0] is this executable, args[1] the disc).
bool runPatchToolsTest(const std::string &modsDir, const std::function<bool(const StageView &, int, std::vector<std::string> &, std::string &)> &buildCommand, std::string &err);

#endif
