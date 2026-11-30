// The headless proof of the content browser (--studio-test-browser): every kind of content lists entries of the original game when the data is exported, the search
// finds an item and a Digimon by name, the "changed" filter shows a mod's overrides (betamon-pack's patch of s330 and its table patches), and "New..." on a table makes a
// file that parses in the game's format and refuses a second one. Run it on a scratch user folder with copies of the mods (it writes into one of them).
#ifndef DW3_STUDIO_SMOKE_BROWSER_H
#define DW3_STUDIO_SMOKE_BROWSER_H

#include <functional>
#include <string>

#include "stage_browser.h"

// `rescan` reads the mods and the Mods panel's lists again. Prints one line per step and "studio: browser script ok". False with a reason in err.
bool runBrowserTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
