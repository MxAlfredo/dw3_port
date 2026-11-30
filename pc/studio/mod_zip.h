// Export a mod as a .zip and install one from an archive (T9). No ImGui here: the Mods panel (manage_ui) and the headless proof
// (--studio-test-zip) both call these. The archive format is core/zip.h; the layout is `<mod>/mod.json`, `<mod>/...` (the mod folder itself at the top).
#ifndef DW3_STUDIO_MOD_ZIP_H
#define DW3_STUDIO_MOD_ZIP_H

#include <cstdint>
#include <string>

#include "mod_manage.h"

// Size limits an archive is held to (a mod that needs more is shared another way): per file, in all, and entries.
constexpr uint64_t kModZipMaxFile = 256ull << 20;
constexpr uint64_t kModZipMaxTotal = 1024ull << 20;
constexpr int kModZipMaxEntries = 20000;

struct ModZipInfo {
    std::string mod; // the archive's one top folder: the mod's name
    int files = 0;
    uint64_t bytes = 0;
};

// Checks the archive the way an install does, without writing anything: one top folder named like a mod, `<mod>/mod.json` of format mod-v1, no absolute
// or ".." or backslash names (zip-slip), the size limits. False with the reason in err.
bool inspectModZip(const std::string &zipPath, ModZipInfo &info, std::string &err);

// Writes `zipPath` holding `<mod>/...` of <modsDir>/<mod>: everything but dot-folders and dot-files (.trash and editor leftovers), the author's tests/ folder
// (test profiles) and the system's thumbnail files. The result's summary says the path and the size; `where` is the path.
bool exportModZip(const std::string &modsDir, const std::string &mod, const std::string &zipPath, ManageResult &out);

// Installs the archive into <modsDir>/<name> and turns the mod on. When a mod of that name exists and `replace` is false it fails with out.needsReplace set and
// touches nothing; with `replace` the old folder goes to the trash like a delete. The caller reads the mods again afterwards.
bool installModZip(const std::string &zipPath, const std::string &modsDir, bool replace, ManageResult &out);

// "1.4 MB" style size.
std::string humanSize(uint64_t bytes);

#endif
