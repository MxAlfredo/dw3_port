// The copies of the game's art into a mod; see original_copy.h.
#include "original_copy.h"

#include <filesystem>
#include <vector>

#include "i18n.h"

extern "C" {
#include "../core/json.h"
}

namespace fs = std::filesystem;

namespace {

// The files under `from` (relative paths); empty when it is not a folder.
std::vector<fs::path> filesUnder(const fs::path &from) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) out.push_back(fs::relative(it->path(), from, ec));
    return out;
}

} // namespace

bool modHasPartnerFolder(const std::string &modDir, const std::string &name) {
    std::error_code ec;
    return !modDir.empty() && extValidKey(name.c_str()) && fs::is_directory(fs::path(modDir) / "partners" / name, ec);
}

bool copyOriginalSprite(const std::string &dataDir, const std::string &name, const std::string &modDir, std::string &why) {
    std::error_code ec;
    if (!extValidKey(name.c_str())) {
        why = trf("\"%s\" is not a valid sprite name.", name.c_str());
        return false;
    }
    const fs::path from = fs::path(dataDir) / "sprites" / name, to = fs::path(modDir) / "sprites" / name;
    if (modDir.empty() || !fs::is_directory(modDir, ec)) {
        why = tr("Pick a mod in the Mods panel first.");
        return false;
    }
    if (!fs::is_directory(from, ec)) {
        why = trf("The game's data has no sprite %s (export the game's data first).", name.c_str());
        return false;
    }
    if (fs::exists(to, ec)) {
        why = trf("The mod already has sprites/%s/: nothing was copied, so nothing of yours is lost.", name.c_str());
        return false;
    }
    fs::create_directories(to.parent_path(), ec);
    fs::copy(from, to, fs::copy_options::recursive, ec);
    if (ec) {
        fs::remove_all(to, ec);
        why = trf("Could not copy sprites/%s/ into the mod.", name.c_str());
        return false;
    }
    return true;
}

bool copyOriginalPartnerArt(const std::string &dataDir, const std::string &name, const std::string &modDir, std::string &why) {
    int copied = 0;
    return copyOriginalPartnerArtTo(dataDir, name, modDir, name, false, copied, why);
}

bool copyOriginalPartnerArtTo(const std::string &dataDir, const std::string &name, const std::string &modDir, const std::string &dest, bool onlyMissing, int &copied, std::string &why) {
    std::error_code ec;
    copied = 0;
    const fs::path from = fs::path(dataDir) / "partners" / name, to = fs::path(modDir) / "partners" / dest;
    if (!modHasPartnerFolder(modDir, dest)) {
        why = trf("This mod has no partners/%s/ folder. Make the partner in this mod first (Partners > New...).", dest.c_str());
        return false;
    }
    if (!fs::is_directory(from, ec)) {
        why = trf("The game's data has no partner %s (export the game's data first).", name.c_str());
        return false;
    }
    std::vector<fs::path> files;
    for (const char *part : {"portrait.png", "icon.png"})
        if (fs::is_regular_file(from / part, ec)) files.emplace_back(part);
    for (const char *dir : {"field", "training"})
        for (const fs::path &f : filesUnder(from / dir)) files.push_back(fs::path(dir) / f);
    if (files.empty()) {
        why = trf("The game's partner %s has no art to copy.", name.c_str());
        return false;
    }
    if (!onlyMissing)
        for (const fs::path &f : files)
            if (fs::exists(to / f, ec)) {
                why = trf("The mod already has partners/%s/%s: nothing was copied, so nothing of yours is lost.", dest.c_str(), f.generic_string().c_str());
                return false;
            }
    for (const fs::path &f : files) {
        if (onlyMissing && fs::exists(to / f, ec)) continue;
        fs::create_directories((to / f).parent_path(), ec);
        fs::copy_file(from / f, to / f, fs::copy_options::none, ec);
        if (ec) {
            why = trf("Could not copy partners/%s/%s into the mod.", dest.c_str(), f.generic_string().c_str());
            return false;
        }
        copied++;
    }
    return true;
}
