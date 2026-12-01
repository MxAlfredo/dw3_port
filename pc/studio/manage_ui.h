// The dialogs of the Mods panel's management actions (T5k): name a new mod, rename, duplicate, and the confirm question before a delete.
// They only ask; studio.cpp runs the action (mod_manage.h) when drawManageDialogs says the user confirmed.
#ifndef DW3_STUDIO_MANAGE_UI_H
#define DW3_STUDIO_MANAGE_UI_H

#include <functional>
#include <string>

#include "mod_manage.h"
#include "stage_view.h"

struct ManageUi {
    ManageRequest pending;       // what the open dialog is about
    char name[64] = "";          // the name typed
    int kindChoice = 0;          // NewMod: 0 assets, 1 content
    bool openRequested = false;  // the dialog opens next frame
    std::string detail;          // a delete: the lines that say exactly what goes and where
    bool blocked = false;        // W36a: a delete that cannot be done (an original): `detail` says why and the button is off
    std::string openStageNote;   // the open stage is affected: it is closed first
    std::string previewFor;      // W38c: a rename or duplicate of content: the name `detail` is the preview of (it is made again when the name changes)
    bool resultRequested = false;
    ManageResult result;         // what the last action did (the second dialog)
    std::string resultTitle;
};

// Opens the dialog for `kind` on a mod (and a stage; for DeleteDigimon / DeletePartner `stage` is the folder name of the Digimon or partner). `open` is the open stage, or null.
void manageBegin(ManageUi &u, ManageKind kind, const std::string &mod, const std::string &stage, const std::string &modsDir, const StageView *open);

// W38c: opens the dialog for a delete, rename or duplicate of any other thing a mod added (`kind` DeleteContent, RenameContent or DuplicateContent): the preview of what moves to the trash, what is
// cleaned or written, and the warnings; a rename or duplicate asks the new name and shows its preview again as it changes.
void manageBeginContent(ManageUi &u, ManageKind kind, const ContentTarget &target);

// Shows what an action did, or why it failed.
void manageShowResult(ManageUi &u, const std::string &title, const ManageResult &r);

// Export the mod as a .zip: asks where to save (the system's file dialog, file_dialog.h: the answer comes on a later frame), writes it and shows
// the result. Nothing changes in the mods folder. `u` must outlive the picker (the Studio's own).
void manageExportZip(ManageUi &u, const std::string &mod, const std::string &modsDir);

// Install a mod from a .zip the user picks (the system's file dialog, answered on a later frame). `onInstalled` runs when a mod was
// installed: read the mods again there. `u` must outlive the picker.
void manageInstallPick(ManageUi &u, const std::string &modsDir, std::function<void()> onInstalled);

// Install a mod from the .zip at `path` (also what a dropped file calls: studio.cpp passes SDL_DROPFILE's path). Not a .zip: ignored, false. An archive that is
// not a valid mod shows why. A mod of that name installed already opens the Replace question (drawManageDialogs then returns the InstallZip request). True when a
// mod was installed right now: read the mods again.
bool manageInstallDropped(ManageUi &u, const char *path, const std::string &modsDir);

// Draws both dialogs. True in the frame the user confirmed; `req` then says what to do.
bool drawManageDialogs(ManageUi &u, ManageRequest &req);

#endif
