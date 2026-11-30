// The headless proof of the behaviour editor (--studio-test-behaviour): builds, through the command functions the Inspector uses, an actor like the
// fisher of betamon-pack (appears when a new mod flag holds; an intro that sets a flag, a request that gives an item, a default talk; texts in
// English and Spanish), reads the Flags panel's index, undoes everything and redoes it, saves, loads the saved stage again and compares.
// Run it on a scratch COPY of a mod: it writes the stage and the mod's text files.
#ifndef DW3_STUDIO_SMOKE_BEHAVIOUR_H
#define DW3_STUDIO_SMOKE_BEHAVIOUR_H

#include <memory>
#include <string>

#include "stage_view.h"

// Prints one line per step and "studio: behaviour script ok" (and the actor's id, for the in-game check). False with a reason in err when a step fails.
// `pv` may be replaced by a freshly opened view.
bool runBehaviourTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
