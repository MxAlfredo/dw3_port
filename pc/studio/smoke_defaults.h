// The headless proof of the Studio's defaults (--studio-test-defaults <mod>:<name>, W18, S15, S12): on the blank stage the flag has just made, it creates one of
// everything a modder adds with "New", "+" and the place tools (a battle zone with its fights, prize rows, every kind of place, a spawn, an actor with a talk, an
// event) through the commands the UI uses, and checks that each default is a value the game runs (a battle music that names a sound bank, a start-battle row
// that does too). Then it saves, reloads (0 errors from coreStageValidate), runs `--validate-mod` on the mod (exit code 0) and starts the game on the stage the way the
// Test button does (exit code 0, nothing rejected). Prints one line per step and "studio: defaults script ok".
#ifndef DW3_STUDIO_SMOKE_DEFAULTS_H
#define DW3_STUDIO_SMOKE_DEFAULTS_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "stage_view.h"

// `buildCommand` makes the Test button's command line (this executable, the disc, --start-stage ...) with the frame count given.
bool runDefaultsTest(std::unique_ptr<StageView> &pv, const std::function<bool(int, std::vector<std::string> &, std::string &)> &buildCommand, std::string &err);

#endif
