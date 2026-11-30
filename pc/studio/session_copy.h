#ifndef STUDIO_SESSION_COPY_H
#define STUDIO_SESSION_COPY_H

// The version of a stage before this Studio session: the first Save of a stage in a session copies its folder and its mod's
// text/ folder (the talks are saved there with the stage) to <mods>/.trash/<mod>-<stage>-before-<timestamp>/, which the game and
// the mod scan ignore (a folder starting with a dot is not a mod). File > "Restore the version before this session" puts it back.
// No ImGui here: the Studio and its headless proof call the same functions.

#include <string>

#include "stage_view.h"

// Copies <stageDir> to <copy>/stage/ and <modDir>/text/ (when it exists) to <copy>/text/. `copyDir` gets <copy>. False with a reason.
bool sessionCopyMake(const std::string &stageDir, const std::string &modDir, std::string &copyDir, std::string &why);

// Puts a session copy back: the current stage folder and text/ folder first go to another .trash copy (`currentCopy`), then the
// stage folder becomes exactly <copy>/stage/ and each file of <copy>/text/ replaces the mod's. False with a reason; on a failure
// after the current files were copied, they are still in `currentCopy`.
bool sessionCopyRestore(const std::string &copyDir, const std::string &stageDir, const std::string &modDir, std::string &currentCopy, std::string &why);

// The session's copy of a stage folder: the first Save of a stage in this process makes it (sessionSaveStage); "" when the stage was not saved yet.
std::string sessionCopyOf(const std::string &stageDir);
// The mod folder of a stage folder: <mods>/<mod>/stages/<name> -> <mods>/<mod>.
std::string sessionModDirOf(const std::string &stageDir);
// What every Save of the Studio does: before the first write of this stage in this session, the session copy (False with a reason when it cannot be made: the stage is NOT
// written, a modder's files are never replaced before their old version is somewhere safe), then saveStageAndTexts.
bool sessionSaveStage(StageView &v, std::string &err);
// File > "Restore the version before this session...": puts the stage's session copy back (sessionCopyRestore with this session's copy). `currentCopy` is where the files it
// replaces went. False with a reason when the stage has no session copy.
bool sessionRestoreStage(const StageView &v, std::string &currentCopy, std::string &why);

// F5 Test: true when the stage has unsaved changes the game would not see (the game reads the saved stage from disk), so the Studio asks before saving.
bool testAsksBeforeSaving(const StageView &v);

#endif
