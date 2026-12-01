// Managing mods from the Studio's Mods panel: new, enable/disable, rename, duplicate and delete (T5k). No ImGui here: the panel's dialogs and the
// headless proof (--studio-test-manage) both call performManage.
//
// Nothing is ever deleted for good: a delete moves the folder to the system trash (the freedesktop trash on Linux, the Recycle Bin on Windows) and,
// when that is not possible, to <mods>/.trash/<name>-<timestamp>/, which the game and the mod scan ignore (a folder starting with a dot is not a mod).
// Turning a mod on or off writes the same [mods] lines of settings.ini that the game's Options > Mods tab writes (inputCfgSaveMods).
#ifndef DW3_STUDIO_MOD_MANAGE_H
#define DW3_STUDIO_MOD_MANAGE_H

#include <string>
#include <vector>

#include "content_delete.h"

// DeleteContent / RenameContent / DuplicateContent (W38c): any other thing a mod added, described by `target` (content_delete.h, content_copy.h).
enum class ManageKind { None, NewMod, SetEnabled, RenameMod, DeleteMod, RenameStage, DuplicateStage, DeleteStage, ExportZip, InstallZip, DeleteDigimon, DeletePartner, DeleteContent, RenameContent, DuplicateContent };

struct ManageRequest {
    ManageKind kind = ManageKind::None;
    std::string mod;     // the mod the action is about
    std::string stage;   // RenameStage, DuplicateStage, DeleteStage: the stage's folder name
    std::string key;     // DeleteDigimon / DeletePartner (W36a): the folder name inside the mod (digimon/<key>/, partners/<key>/)
    std::string newName; // NewMod, RenameMod, RenameStage, DuplicateStage: the new name
    std::string modKind; // NewMod: "assets" or "content"
    bool enable = false; // SetEnabled; InstallZip: replace the installed mod of that name
    ContentTarget target; // DeleteContent, RenameContent, DuplicateContent: what it is about (newName is the new bare name)
    std::string zipPath; // ExportZip: the .zip to write; InstallZip: the .zip to install
};

struct ManageResult {
    bool ok = false;
    std::string error;              // why it failed; empty on success
    std::string summary;            // one line for the dialog
    std::vector<std::string> notes; // what else changed (the rewritten references), one line each
    std::string where;              // a delete: where the folder went; an export: the .zip
    std::string newKey;             // RenameContent / DuplicateContent: "<mod>:<name>" of the result
    bool needsReplace = false;      // InstallZip: failed only because the mod is installed already (ask, then run it again with enable = true)
};

// Runs the action in the mods folder `modsDir`. The caller reads the mods again afterwards (the host's rescanMods hook, then scanStages).
bool performManage(const ManageRequest &req, const std::string &modsDir, ManageResult &out);

// Where a delete of `path` goes right now, in words for the confirm dialog ("the system trash (<folder>)" or "<mods>/.trash/...").
std::string trashDestinationText(const std::string &path, const std::string &modsDir);

// Moves `path` to the system trash; false (and nothing moved) when this system has none the folder can reach. `where` says the trash folder.
bool moveToSystemTrash(const std::string &path, std::string &where, std::string &err);
// Moves `path` to <modsDir>/.trash/<name>-<timestamp>/. `where` is that folder.
bool moveToModsTrash(const std::string &path, const std::string &modsDir, std::string &where, std::string &err);
// The two in order: the system trash, else the mods' own.
bool moveToTrash(const std::string &path, const std::string &modsDir, std::string &where, std::string &err);

// Export a mod as .zip / install one from a .zip: ManageKind::ExportZip and InstallZip run these (mod_zip.h has the rules and limits).

// The new stages (stage-v2 folders) a mod carries, for the confirm text. 0 when it has none.
int countModStages(const std::string &modDir);

// What stage.json text says after `<mod>:<from>` became `<mod>:<to>` in the places a stage is named: a slot's or battle's "stage" and the stage of
// a "warp" action. Returns how many names changed (the text is rewritten in place). Names of tables, texts and flags that look the same are left alone.
int rewriteStageReferences(std::string &json, const std::string &mod, const std::string &from, const std::string &to);

// The [mods] lines of settings.ini the way the game's Options > Mods tab writes them: `mod` on or off. False with a reason in err.
bool setModEnabled(const std::string &mod, bool enable, std::string &err);

#endif
