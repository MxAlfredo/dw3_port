// The headless proof of the connections between stages (--studio-test-connections, W25): picking an arrival is one undoable edit, "Make the way back" adds the exit
// to a mod's stage (and refuses an original), the Ways in index lists the exits of the originals and of the mods that arrive at a stage, and the open-then-centre request
// the buttons make. Run it on a scratch DW3_USER_DIR copy of training-field with training-field:lower open and the exported data. Prints "studio: connections script ok".
#ifndef DW3_STUDIO_SMOKE_CONNECTIONS_H
#define DW3_STUDIO_SMOKE_CONNECTIONS_H

#include <memory>
#include <string>

#include "stage_browser.h"
#include "stage_view.h"

bool runConnectionsTest(std::unique_ptr<StageView> &pv, StageBrowser &browser, std::string &err);

#endif
