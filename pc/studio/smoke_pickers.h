// The headless proof of the pickers (--studio-test-pickers): loads both catalogues, then through the command functions the
// Inspector uses sets an actor's character (a game's and a mod's sprite), a battle slot's encounter (a game's, a mod's and a new
// one made with the form), undoes and redoes, saves, loads the saved stage again and validates it.
// Run it on a scratch COPY of a mod: it writes the stage and the mod's tables/field_encounters.json.
#ifndef DW3_STUDIO_SMOKE_PICKERS_H
#define DW3_STUDIO_SMOKE_PICKERS_H

#include <memory>
#include <string>

#include "stage_view.h"

// Prints "studio: pickers: <n> characters (<k> with sprites), <m> encounters" and one line per step, then "studio: pickers script ok".
// False with a reason in err when a step fails.
bool runPickersTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
