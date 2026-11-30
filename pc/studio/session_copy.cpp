// The version of a stage before this Studio session (session_copy.h).
#include "session_copy.h"

#include <ctime>
#include <filesystem>
#include <map>
#include <system_error>
#include <vector>

#include "i18n.h"
#include "mod_texts.h"

namespace fs = std::filesystem;

namespace {

// <mods>/.trash/<mod>-<stage>-<what>-<yyyymmdd-hhmmss>[-n]/, made empty; "" with a reason when it cannot be made.
std::string newTrashFolder(const fs::path &stageDir, const fs::path &modDir, const char *what, std::string &why) {
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    const fs::path base = modDir.parent_path() / ".trash";
    const std::string name = modDir.filename().string() + "-" + stageDir.filename().string() + "-" + what + "-" + stamp;
    std::error_code ec;
    for (int n = 0; n < 100; n++) {
        const fs::path p = base / (n == 0 ? name : name + "-" + std::to_string(n));
        if (fs::exists(p, ec)) continue;
        if (fs::create_directories(p, ec) && !ec) return p.string();
        break;
    }
    why = trf("could not make a folder in %s: %s", base.string().c_str(), ec ? ec.message().c_str() : "taken");
    return "";
}

bool copyTree(const fs::path &from, const fs::path &to, std::string &why) {
    std::error_code ec;
    fs::create_directories(to, ec);
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) {
        why = trf("could not copy %s to %s: %s", from.string().c_str(), to.string().c_str(), ec.message().c_str());
        return false;
    }
    return true;
}

bool copyBoth(const fs::path &stageDir, const fs::path &modDir, const fs::path &to, std::string &why) {
    if (!copyTree(stageDir, to / "stage", why)) return false;
    std::error_code ec;
    if (fs::is_directory(modDir / "text", ec) && !copyTree(modDir / "text", to / "text", why)) return false;
    return true;
}

std::map<std::string, std::string> gCopies; // stage folder -> its session copy

// The folder without a trailing separator ("a/b/" -> "a/b").
fs::path trimmed(const std::string &dir) {
    fs::path p = fs::path(dir).lexically_normal();
    if (p.filename().empty()) p = p.parent_path();
    return p;
}

// Only a real folder at <mods>/<mod>/stages/<name> is copied or restored: a symlinked stage would make the restore empty the
// link's target, and another depth would put the copy outside the mods folder.
bool stageFolderOk(const std::string &stageDir, std::string &why) {
    std::error_code ec;
    const fs::path p = trimmed(stageDir);
    if (fs::is_symlink(p, ec)) {
        why = trf("%s is a link to another folder: the Studio only keeps and restores a real stage folder", p.string().c_str());
        return false;
    }
    if (p.parent_path().filename() != "stages") {
        why = trf("%s is not a stage folder of a mod (<mod>/stages/<name>)", p.string().c_str());
        return false;
    }
    return true;
}

} // namespace

bool sessionCopyMake(const std::string &stageDir, const std::string &modDir, std::string &copyDir, std::string &why) {
    std::error_code ec;
    if (!fs::is_directory(stageDir, ec)) {
        why = trf("%s is not a folder", stageDir.c_str());
        return false;
    }
    if (!stageFolderOk(stageDir, why)) return false;
    copyDir = newTrashFolder(trimmed(stageDir), modDir, "before", why);
    return !copyDir.empty() && copyBoth(stageDir, modDir, copyDir, why);
}

bool sessionCopyRestore(const std::string &copyDir, const std::string &stageDir, const std::string &modDir, std::string &currentCopy, std::string &why) {
    std::error_code ec;
    const fs::path copy(copyDir), stage = trimmed(stageDir), mod(modDir);
    if (!stageFolderOk(stageDir, why)) return false;
    if (!fs::is_directory(copy / "stage", ec)) {
        why = trf("the copy %s has no stage folder", copyDir.c_str());
        return false;
    }
    currentCopy = newTrashFolder(stage, mod, "replaced", why);
    if (currentCopy.empty() || !copyBoth(stage, mod, currentCopy, why)) return false;
    // the stage folder becomes exactly the copy: a layer the session added (triggers.png...) goes too
    std::vector<fs::path> entries;
    for (const fs::directory_entry &e : fs::directory_iterator(stage, ec)) entries.push_back(e.path());
    for (const fs::path &e : entries) {
        std::error_code rm;
        fs::remove_all(e, rm);
        if (rm) ec = rm; // keep the first failure: a later success must not hide it
        if (ec) break;
    }
    if (ec) {
        why = trf("could not empty %s: %s", stageDir.c_str(), ec.message().c_str());
        return false;
    }
    if (!copyTree(copy / "stage", stage, why)) return false;
    if (fs::is_directory(copy / "text", ec) && !copyTree(copy / "text", mod / "text", why)) return false;
    return true;
}

std::string sessionCopyOf(const std::string &stageDir) {
    const auto it = gCopies.find(stageDir);
    return it == gCopies.end() ? std::string() : it->second;
}

std::string sessionModDirOf(const std::string &stageDir) { return trimmed(stageDir).parent_path().parent_path().string(); }

bool sessionSaveStage(StageView &v, std::string &err) {
    if (v.readOnly) return true;
    std::error_code ec;
    if (gCopies.find(v.dir) == gCopies.end() && fs::is_directory(v.dir, ec)) { // a folder that does not exist yet has nothing to keep
        std::string copy, why;
        if (!sessionCopyMake(v.dir, sessionModDirOf(v.dir), copy, why)) {
            err = trf("the version before this session could not be kept (%s), so nothing was written", why.c_str());
            return false;
        }
        gCopies[v.dir] = copy;
    }
    return saveStageAndTexts(v, err);
}

bool sessionRestoreStage(const StageView &v, std::string &currentCopy, std::string &why) {
    const std::string copy = sessionCopyOf(v.dir);
    if (v.readOnly || copy.empty()) {
        why = tr("This stage has no saved version from before this session.");
        return false;
    }
    return sessionCopyRestore(copy, v.dir, sessionModDirOf(v.dir), currentCopy, why);
}

bool testAsksBeforeSaving(const StageView &v) { return !v.readOnly && v.history.dirty(); }
