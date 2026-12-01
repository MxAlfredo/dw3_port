// The headless proof of "Play technique" and of what a technique asks of a fighter (--studio-test-technique-play, World Editor W37c and W37d): every script of every original
// fighter is played tick by tick (the clock is as long as the decoded script, at most 8 sprite effects and 3 effect models are alive at once, every effect model resolves to a
// model that loads, every camera command resolves to a view), a mod Digimon's techniques play too, and every original technique gets its "reusable / bound to its fighter"
// report with the counts printed. `DW3_PLAY_DUMP=<fighter>:<script>` prints that script's rows and what the clock does tick by tick, `DW3_PLAY_SAMPLES=1` lists the first fighters' scripts that
// throw effect models (to pick what to compare with `boot <disc> --preview-technique`). Run it on a scratch user folder with a copy of the mods and the exported data, with the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_TECHNIQUE_PLAY_H
#define DW3_STUDIO_SMOKE_TECHNIQUE_PLAY_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints the counts and "studio: technique play ok". False with a reason in err.
bool runTechniquePlayTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
