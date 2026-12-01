// The headless proof of the "New Digimon" template (--studio-test-new-digimon, W29): an enemy from an original with a borrowed model (fill set, techniques checked, the loaders log no
// line), a technique its model cannot play reported with its fix, an own model, a place in an encounter, a partner pack of two forms with the base's art copied, the evolution levels next
// to the originals', and the checklist green. Run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_NEW_DIGIMON_H
#define DW3_STUDIO_SMOKE_NEW_DIGIMON_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: new digimon script ok". False with a reason in err.
bool runNewDigimonTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
