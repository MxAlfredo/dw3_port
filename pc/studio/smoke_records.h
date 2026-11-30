// The headless proof of the item and technique forms (--studio-test-records): on a scratch copy of betamon-pack it makes a new item from a base ("New item..."),
// edits its price, sell price, effect and texts through the model's own functions, saves, loads the mods with the shim's own loader (the values it made are read
// back and compared), edits again (the file round-trips, the other entries and members stay), refuses out-of-range values naming the range, flags a description
// that is wider than the game's box (and shows what the game shows), checks the base picker lists names, and that a technique the game gives no name has the
// plain fallback. Run it on a scratch user folder with a copy of the mods: it writes betamon-pack's content files.
#ifndef DW3_STUDIO_SMOKE_RECORDS_H
#define DW3_STUDIO_SMOKE_RECORDS_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: records script ok". False with a reason in err.
bool runRecordsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);


// The proof of the card form (--studio-test-cards): a new card from a base through the shim's loader, an effect out of range refused, a generated picture
// reduced to the card face and read back by the loader, the base picker with names. Prints "studio: cards script ok". False with a reason in err.
bool runCardsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
