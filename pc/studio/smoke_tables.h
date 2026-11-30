// The headless proof of the table editor (--studio-test-tables): on training-field's field_encounters (and the shops' list field) it sets one value, one "+k" and one "*k"
// through the model's own editing functions, checks that the results equal what the shim's merge gives when it loads the saved file (the game's path, in a fresh
// registration), saves, reloads (the values are kept), refuses an out-of-range value with the field's range in the message, adds and removes list items, and reverts
// (the original comes back). Run it on a scratch user folder with a copy of the mods: it writes training-field's tables.
#ifndef DW3_STUDIO_SMOKE_TABLES_H
#define DW3_STUDIO_SMOKE_TABLES_H

#include <functional>
#include <string>

#include "stage_browser.h"

// Prints one line per step and "studio: tables script ok". False with a reason in err.
bool runTablesTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
