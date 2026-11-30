// The headless proof of exporting a mod as .zip and installing one from an archive (--studio-test-zip): exports training-field, checks the entries, deletes the
// mod to the trash, installs the archive back (the mod is listed, active and byte-equal), replaces it, and refuses archives that could write outside the mods
// folder or that are not a mod. Run it on a scratch user folder that holds a COPY of the training-field mod: DW3_USER_DIR and XDG_DATA_HOME must both point at scratch folders.
#ifndef DW3_STUDIO_SMOKE_ZIP_H
#define DW3_STUDIO_SMOKE_ZIP_H

#include <functional>
#include <string>

#include "studio.h"

// `rescan` reads the mods again (what the Studio does after every action). Prints one line per step and "studio: zip script ok". False with a reason in err.
bool runZipTest(const StudioOptions &opt, const std::function<void()> &rescan, std::string &err);

#endif
