// The headless proof of the technique scripts (--studio-test-scripts, World Editor W37a): the 18 scripts of every original fighter of the disc decode (each ends in the
// closing command, the command count is the one script_mirror's walk gets, no command is unknown), a mod Digimon's technique reads the script of its effects donor (or its
// "scripts" override) and every row has words. Run it on a scratch user folder with a copy of the mods and the exported data, with the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_SCRIPTS_H
#define DW3_STUDIO_SMOKE_SCRIPTS_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints the counts and "studio: scripts ok". False with a reason in err.
bool runScriptsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
