// New stages (ADR-019 section 3): a new stage-v2 folder in a mod, made blank or from an original stage the Studio has open.
// No ImGui here: the dialog (copy_dialog) and the headless proof (--studio-copy-original) both call copyOriginalAsNew.
#ifndef DW3_STUDIO_STAGE_COPY_H
#define DW3_STUDIO_STAGE_COPY_H

#include <string>
#include <vector>

#include "stage_view.h"

struct CopyResult {
    std::string mod, name, dir;       // the new stage "<mod>:<name>" and its folder
    std::string error;                // why the copy failed; empty on success
    std::vector<std::string> dropped; // the lines of the copy's "notes": what could not be converted
    bool existed = false;             // createPatchOfOriginal: the mod already had a patch of the stage (nothing was written)
};

// A name a new stage can have: a key (1 to 48 characters of a-z, 0-9, - and _) that is not "s" + 3 digits (an original stage's folder).
bool validNewStageName(const std::string &name);
// A name a mod can have: the folder name, a key of the same alphabet (a stage is "<mod>:<name>").
bool validModFolderName(const std::string &name);

// The game's answer to "has this character a field sprite?", so a copy leaves out the actors the game cannot show. NULL (the default) keeps them all.
void setCopyCharacterCheck(int (*characterOk)(int character));

// Copies the open original stage into `mod`'s stages/<name>/. With createMod the mod is made first through the --new-mod code
// (modToolsNew, shim/mod_tools.c) in `modsDir`. The folder must not exist. The copy references the original's background and sheet
// and copies the layers (coreStageCopyOriginal); `dropped` lists what did not convert. False with the reason in out.error.
bool copyOriginalAsNew(const StageView &original, const std::string &mod, bool createMod, const std::string &name, const std::string &modsDir, CopyResult &out);

// A ground a blank stage can start with: its name (an English source string, tr() it) and the square of an original stage it repeats; stage 0: none.
struct BlankGroundChoice {
    const char *label;
    CoreBlankGround ground;
};
extern const BlankGroundChoice kBlankGrounds[];
extern const int kBlankGroundCount;

// "New stage > Blank": a new empty stage in `mod`'s stages/<name>/ (coreStageNewBlank): tilesW x tilesH tiles of 128 px, the ground kBlankGrounds[ground]
// repeated over it by reference, a flat floor closed at the border and a start in the middle. With createMod the mod is made first. The folder must not
// exist. False with the reason in out.error.
bool createBlankStage(const std::string &mod, bool createMod, const std::string &name, int tilesW, int tilesH, int ground, const std::string &modsDir, CopyResult &out);

// "Create patch": the smallest patch of the open original stage in `mod` (mods/<mod>/stages/<sNNN>/stage.json, "format": "stage-patch-v1", nothing else: the game's own stage stays
// and the patch only adds to it). With createMod the mod is made first. A mod that already patches the stage is left as it is (out.existed): that patch is the one to open.
bool createPatchOfOriginal(const StageView &original, const std::string &mod, bool createMod, const std::string &modsDir, CopyResult &out);

#endif
