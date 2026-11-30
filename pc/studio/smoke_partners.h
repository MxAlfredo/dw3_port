// The headless proof of the partner form and the wizards (--studio-test-partners): the original partners read-only, the evolution tree with its requirements, the
// numbers refused with the loader's ranges, Save and the game's own loaders on the saved file (a hand-made mistake shows with the loader's line), equipment, a team,
// the "New partner pack" wizard with a checklist that follows the loaders (breaking a form flips its check), and the "New enemy" wizard. Run it on a scratch user
// folder with a copy of the mods; give the disc as boot's first argument (boot "<disc>.bin" --studio --studio-test-partners) to run the enemy loader checks too.
#ifndef DW3_STUDIO_SMOKE_PARTNERS_H
#define DW3_STUDIO_SMOKE_PARTNERS_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: partners script ok". False with a reason in err.
bool runPartnersTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
