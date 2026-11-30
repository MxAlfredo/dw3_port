// The headless proof of the Mods panel's management actions (--studio-test-manage): through performManage, the function the dialogs call, it makes a mod,
// turns it off and on (checking settings.ini and the game's own `--list-mods`), duplicates and renames stages (checking the rewritten references),
// deletes a stage and a mod to the trash (checking the trashinfo files), and checks that a folder in <mods>/.trash/ is not a mod to the scan.
// Run it on a scratch user folder that holds a COPY of the training-field mod: DW3_USER_DIR and XDG_DATA_HOME must both point at scratch folders.
#ifndef DW3_STUDIO_SMOKE_MANAGE_H
#define DW3_STUDIO_SMOKE_MANAGE_H

#include <functional>
#include <string>

#include "stage_browser.h"
#include "studio.h"

// `rescan` reads the mods and the stage lists again (what the Studio does after every action). Prints one line per step and
// "studio: manage script ok". False with a reason in err when a step fails.
bool runManageTest(const StudioOptions &opt, const StageBrowser &browser, const std::function<void()> &rescan, std::string &err);

#endif
