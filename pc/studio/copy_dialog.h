// The "Copy as new stage" dialog: picks the mod that gets the copy (or makes a new one) and the new stage's name.
// It only asks; studio.cpp does the copy (stage_copy.h) when drawCopyDialog says the user confirmed.
#ifndef DW3_STUDIO_COPY_DIALOG_H
#define DW3_STUDIO_COPY_DIALOG_H

#include <string>

#include "stage_view.h"

struct CopyDialog {
    bool patch = false;
    bool blank = false;         // New stage: a blank stage (true) or a copy of the open original (false)
    bool canCopy = false;       // an original stage was open when the dialog opened, so "Copy of ..." is offered
    std::string originalName;   // its name, for the dialog's text
    int tilesW = 8, tilesH = 5; // a blank stage's size in tiles of 128 px
    int ground = 0;             // index in kBlankGrounds         // "Create patch": the same dialog without the new stage's name (a patch is named after the original stage)
    bool openRequested = false; // set by the menu: the dialog opens next frame
    int modChoice = 0;          // index in the list the dialog builds; the last entry is "New mod..."
    char newMod[64] = "";
    char stageName[64] = "";
    std::string error;          // why the last attempt failed (shown in the dialog)
};

struct CopyRequest {
    std::string mod, name;
    bool createMod = false;
    bool patch = false; // a patch of the original stage (name = the stage's own name), not a copy
    bool blank = false; // a blank stage of tilesW x tilesH tiles with the ground kBlankGrounds[ground], not a copy
    int tilesW = 8, tilesH = 5, ground = 0;
};

// Opens the dialog for the original stage (its default name is "<sNNN>-copy"); with `patch` it asks only for the mod that gets the patch.
void openCopyDialog(CopyDialog &d, const StageView &original, bool patch = false);
// "New stage...": a blank stage of the size and ground the user picks, or (when `original` is an original stage) a copy of it. `mod` is chosen
// in the mod list when given (the mod whose "New stage..." was pressed).
void openNewStageDialog(CopyDialog &d, const StageView *original, const std::string &mod);

// Draws it. True in the frame the user confirmed a valid choice; `req` then says what to do (a failed copy is reported by the Studio in the Problems panel).
bool drawCopyDialog(CopyDialog &d, CopyRequest &req);

#endif
