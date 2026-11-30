// The headless proof of the first-open flow (--studio-test-export): with an empty data folder the Studio detects that the game's data is missing, runs
// `boot <disc> --export-all` as a child process (disc: the DW3_TEST_DISC variable, else the one settings.ini remembers), parses its progress lines,
// and after it ends reads the data again: the originals list must not be empty. Run it on a scratch user folder (DW3_USER_DIR, DW3_SETTINGS).
#ifndef DW3_STUDIO_SMOKE_EXPORT_H
#define DW3_STUDIO_SMOKE_EXPORT_H

#include <functional>
#include <string>

#include "stage_browser.h"
#include "studio.h"

// `rescan` is what the Studio does when an export ends (catalogueReload, scanStages, refEntriesReload). Prints one line per step and
// "studio: export script ok". False with a reason in err when a step fails.
bool runExportTest(const StudioOptions &opt, StageBrowser &browser, const std::function<void()> &rescan, std::string &err);

#endif
