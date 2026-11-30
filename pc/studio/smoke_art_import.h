// The headless proof of the W5 art import and the animation editors (--studio-test-art-import): every kind's rule (the error texts name what to change), the
// reducer on pictures the test makes, the files written and read back (the game's own loader for the portrait and the icon), the sprite.json and training.json
// editors saved and parsed by the game's parsers with the members the form does not edit kept. Prints "studio: art import script ok". False with a reason in err.
#ifndef DW3_STUDIO_SMOKE_ART_IMPORT_H
#define DW3_STUDIO_SMOKE_ART_IMPORT_H

#include <functional>
#include <string>

#include "stage_browser.h"

bool runArtImportTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
