// Managing mods from the Studio; see mod_manage.h.
#include "mod_manage.h"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "content_delete.h"
#include "content_copy.h"
#include "i18n.h"
#include "mod_zip.h"
#include "stage_copy.h"

extern "C" {
// shim/input_cfg.h pulls in PsyCross headers the Studio is not built with: the four settings functions it needs are declared here the same way.
char *inputCfgReadModsOrderAlloc(void);
const char *inputCfgModsOrderText(void);
const char *inputCfgModsDisabledText(void);
int inputCfgSaveMods(const char *order, const char *disabled);
#include "../shim/mod_tools.h"
}

#ifdef _WIN32
#define _BSDTYPES_DEFINED // pc/win/compat.h (force-included) already declares u_long & co. as the game wants them; MinGW's <_bsd_types.h> would clash
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

// ---- the [mods] names of settings.ini ----

std::vector<std::string> splitNames(const char *text) {
    std::vector<std::string> out;
    std::string cur;
    for (const char *p = text != nullptr ? text : ""; ; p++) {
        if (*p == ',' || *p == '\0') {
            size_t a = cur.find_first_not_of(" \t\r\n"), b = cur.find_last_not_of(" \t\r\n");
            if (a != std::string::npos) out.push_back(cur.substr(a, b - a + 1));
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur += *p;
        }
    }
    return out;
}

std::string joinNames(const std::vector<std::string> &names) {
    std::string out;
    for (const std::string &n : names) out += (out.empty() ? "" : ", ") + n;
    return out;
}

bool has(const std::vector<std::string> &v, const std::string &s) { return std::find(v.begin(), v.end(), s) != v.end(); }

// Loads the settings file's [mods] lines into the settings module (the Studio does not run the game's start-up) and gives both lists.
void loadModLists(std::vector<std::string> &order, std::vector<std::string> &disabled) {
    free(inputCfgReadModsOrderAlloc());
    order = splitNames(inputCfgModsOrderText());
    disabled = splitNames(inputCfgModsDisabledText());
}

bool saveModLists(const std::vector<std::string> &order, const std::vector<std::string> &disabled, std::string &err) {
    if (inputCfgSaveMods(joinNames(order).c_str(), joinNames(disabled).c_str()) != 0) {
        err = tr("The mod settings could not be saved");
        return false;
    }
    return true;
}

// ---- files ----

std::string readFile(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool writeFile(const fs::path &p, const std::string &text) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << text;
    return static_cast<bool>(f);
}

// Calls fn on every .json file under dir.
template <class Fn> void forEachJson(const fs::path &dir, Fn fn) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && it->path().extension() == ".json") fn(it->path());
    }
}

int replaceAll(std::string &text, const std::string &from, const std::string &to) {
    int n = 0;
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
        n++;
    }
    return n;
}

int countOf(const std::string &text, const std::string &what) {
    int n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) n++;
    return n;
}

std::string timestamp(const char *format) {
    std::time_t t = std::time(nullptr);
    char buf[64];
    std::strftime(buf, sizeof buf, format, std::localtime(&t));
    return buf;
}

bool folderExists(const fs::path &p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

bool pathExistsAnyCase(const fs::path &dir, const std::string &name) {
    std::error_code ec;
    if (fs::exists(dir / name, ec)) return true;
    std::string low = name;
    for (char &c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().string();
        for (char &c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (n == low) return true;
    }
    return false;
}

std::string capture(FILE *f) {
    std::string text;
    if (f == nullptr) return text;
    std::rewind(f);
    char buf[256];
    while (size_t n = std::fread(buf, 1, sizeof buf, f)) text.append(buf, n);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text;
}

} // namespace

// ---- stage references ----

int rewriteStageReferences(std::string &json, const std::string &mod, const std::string &from, const std::string &to) {
    const std::string lit = "\"" + mod + ":" + from + "\"", rep = "\"" + mod + ":" + to + "\"";
    std::string out;
    size_t pos = 0;
    int changed = 0;
    for (size_t at = json.find(lit); at != std::string::npos; at = json.find(lit, pos)) {
        size_t b = at;
        while (b > 0 && std::isspace(static_cast<unsigned char>(json[b - 1]))) b--;
        bool isStage = false;
        if (b > 0 && json[b - 1] == ':') { // a member's value: its key must be "stage"
            size_t k = b - 1;
            while (k > 0 && std::isspace(static_cast<unsigned char>(json[k - 1]))) k--;
            isStage = k >= 7 && json.compare(k - 7, 7, "\"stage\"") == 0;
        } else if (b > 0 && json[b - 1] == ',') { // the element after "warp" in an action: ["warp", "<mod>:<stage>", x, y, dir]
            size_t k = b - 1;
            while (k > 0 && std::isspace(static_cast<unsigned char>(json[k - 1]))) k--;
            if (k >= 6 && json.compare(k - 6, 6, "\"warp\"") == 0) {
                size_t m = k - 6;
                while (m > 0 && std::isspace(static_cast<unsigned char>(json[m - 1]))) m--;
                isStage = m > 0 && json[m - 1] == '[';
            }
        }
        out.append(json, pos, at - pos);
        out += isStage ? rep : lit;
        changed += isStage ? 1 : 0;
        pos = at + lit.size();
    }
    out.append(json, pos, std::string::npos);
    json = out;
    return changed;
}

// ---- enabling ----

bool setModEnabled(const std::string &mod, bool enable, std::string &err) {
    std::vector<std::string> order, disabled;
    loadModLists(order, disabled);
    if (enable) {
        disabled.erase(std::remove(disabled.begin(), disabled.end(), mod), disabled.end());
        if (!order.empty() && !has(order, mod)) order.push_back(mod); // with an explicit order only the listed mods are on
    } else if (!has(disabled, mod)) {
        disabled.push_back(mod);
    }
    return saveModLists(order, disabled, err);
}

// ---- the trash ----

namespace {

#ifdef __linux__
std::string trashBase() {
    const char *xdg = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
    if (xdg != nullptr && xdg[0] == '/') return std::string(xdg) + "/Trash";
    if (home != nullptr && home[0] == '/') return std::string(home) + "/.local/share/Trash";
    return "";
}

std::string percentEncode(const std::string &path) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : path) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// The nearest folder of `p` that exists (the trash may not have been made yet).
fs::path existingAncestor(fs::path p) {
    std::error_code ec;
    while (!p.empty() && !fs::exists(p, ec)) p = p.parent_path();
    return p;
}
#endif

} // namespace

std::string trashDestinationText(const std::string &path, const std::string &modsDir) {
#ifdef _WIN32
    (void)path;
    (void)modsDir;
    return tr("the Recycle Bin");
#elif defined(__linux__)
    std::string base = trashBase();
    struct stat a, b;
    if (!base.empty() && stat(path.c_str(), &a) == 0 && stat(existingAncestor(base).string().c_str(), &b) == 0 && a.st_dev == b.st_dev) return trf("the system trash (%s)", base.c_str());
#endif
    return trf("the folder %s/.trash/ (this system has no trash the folder can reach); the game ignores it", modsDir.c_str());
}

bool moveToSystemTrash(const std::string &path, std::string &where, std::string &err) {
    std::error_code ec;
#ifdef _WIN32
    (void)ec;
    std::string from = fs::absolute(path).make_preferred().string();
    from.push_back('\0'); // SHFileOperation wants a list ended by two NULs
    SHFILEOPSTRUCTA op;
    std::memset(&op, 0, sizeof op);
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    int rc = SHFileOperationA(&op);
    if (rc != 0 || op.fAnyOperationsAborted) {
        err = trf("the Recycle Bin refused it (code %d)", static_cast<int>(rc));
        return false;
    }
    where = tr("the Recycle Bin");
    return true;
#elif defined(__linux__)
    std::string base = trashBase();
    if (base.empty()) {
        err = tr("no trash folder (HOME is not set)");
        return false;
    }
    fs::path files = fs::path(base) / "files", info = fs::path(base) / "info";
    fs::create_directories(files, ec);
    fs::create_directories(info, ec);
    if (!folderExists(files) || !folderExists(info)) {
        err = trf("could not make %s", base.c_str());
        return false;
    }
    chmod(base.c_str(), 0700);
    fs::path abs = fs::absolute(path, ec).lexically_normal();
    if (!abs.has_filename()) abs = abs.parent_path();
    std::string name = abs.filename().string();
    std::string pick;
    FILE *infoFile = nullptr;
    for (int n = 0; n < 1000 && infoFile == nullptr; n++) { // a name that is free in files/ and in info/
        std::string cand = n == 0 ? name : name + "." + std::to_string(n);
        if (fs::exists(files / cand, ec) || fs::symlink_status(files / cand, ec).type() != fs::file_type::not_found) continue;
        int fd = ::open((info / (cand + ".trashinfo")).c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0) continue;
        infoFile = fdopen(fd, "wb");
        pick = cand;
    }
    if (infoFile == nullptr) {
        err = trf("could not make a trashinfo file in %s", info.string().c_str());
        return false;
    }
    std::string text = "[Trash Info]\nPath=" + percentEncode(abs.string()) + "\nDeletionDate=" + timestamp("%Y-%m-%dT%H:%M:%S") + "\n";
    std::fwrite(text.data(), 1, text.size(), infoFile);
    std::fclose(infoFile);
    fs::rename(abs, files / pick, ec);
    if (ec) { // another disk: a rename cannot cross it, and the mods folder's own trash can
        fs::remove(info / (pick + ".trashinfo"), ec);
        err = tr("the trash is on another disk");
        return false;
    }
    where = files.string() + "/" + pick;
    return true;
#else
    (void)path;
    (void)where;
    err = tr("no system trash on this platform");
    return false;
#endif
}

bool moveToModsTrash(const std::string &path, const std::string &modsDir, std::string &where, std::string &err) {
    std::error_code ec;
    fs::path src = fs::path(path).lexically_normal();
    if (!src.has_filename()) src = src.parent_path();
    fs::path trash = fs::path(modsDir) / ".trash";
    fs::create_directories(trash, ec);
    std::string stamp = src.filename().string() + "-" + timestamp("%Y%m%d-%H%M%S");
    fs::path dest = trash / stamp;
    for (int n = 2; fs::exists(dest, ec) && n < 1000; n++) dest = trash / (stamp + "-" + std::to_string(n));
    fs::rename(src, dest, ec);
    if (ec) {
        err = trf("could not move it to %s: %s", dest.string().c_str(), ec.message().c_str());
        return false;
    }
    where = dest.string();
    return true;
}

bool moveToTrash(const std::string &path, const std::string &modsDir, std::string &where, std::string &err) {
    std::string whyNot;
    if (moveToSystemTrash(path, where, whyNot)) return true;
    return moveToModsTrash(path, modsDir, where, err);
}

int countModStages(const std::string &modDir) {
    std::error_code ec;
    int n = 0;
    for (fs::directory_iterator it(fs::path(modDir) / "stages", ec), end; !ec && it != end; it.increment(ec))
        if (it->path().filename().string()[0] != '.' && it->is_directory(ec)) n++;
    return n;
}

// ---- the actions ----

namespace {

bool fail(ManageResult &out, const std::string &why) {
    out.ok = false;
    out.error = why;
    return false;
}

// "2 files": the number and the noun in the current language (give the nouns as TR_NOOP).
std::string plural(int n, const char *one, const char *many) { return std::to_string(n) + " " + tr(n == 1 ? one : many); }

bool doNewMod(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    if (!validModFolderName(req.newName)) return fail(out, tr("a mod's name is 1 to 48 characters of a-z, 0-9, - and _"));
    if (req.modKind != "assets" && req.modKind != "content") return fail(out, tr("the kind is assets or content"));
    FILE *say = std::tmpfile(), *err = std::tmpfile();
    int rc = say != nullptr && err != nullptr ? modToolsNew(modsDir.c_str(), req.newName.c_str(), req.modKind.c_str(), say, err) : 1;
    std::string why = rc != 0 ? capture(err) : "";
    if (say != nullptr) std::fclose(say);
    if (err != nullptr) std::fclose(err);
    if (rc != 0) return fail(out, why.empty() ? std::string(tr("could not make the mod")) : why);
    std::string e;
    std::vector<std::string> order, disabled;
    loadModLists(order, disabled);
    if (!order.empty() && !setModEnabled(req.newName, true, e)) out.notes.push_back(trf("it was not added to the [mods] order: %s", e.c_str())); // an explicit order only runs the mods it lists
    out.summary = trf("Made the mod %s (%s).", req.newName.c_str(), req.modKind.c_str());
    return true;
}

bool doRenameMod(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    if (!validModFolderName(req.newName)) return fail(out, tr("a mod's name is 1 to 48 characters of a-z, 0-9, - and _"));
    if (req.newName == req.mod) return fail(out, tr("that is the mod's name already"));
    fs::path from = fs::path(modsDir) / req.mod, to = fs::path(modsDir) / req.newName;
    if (!folderExists(from)) return fail(out, trf("there is no mod %s", req.mod.c_str()));
    if (pathExistsAnyCase(modsDir, req.newName)) return fail(out, trf("a mod named %s exists already", req.newName.c_str()));
    std::error_code ec;
    fs::rename(from, to, ec);
    if (ec) return fail(out, trf("could not rename the folder: %s", ec.message().c_str()));
    // The mod's own files name its things "<mod>:<thing>": tables, texts, stages. They follow the folder.
    int refs = 0, files = 0;
    forEachJson(to, [&](const fs::path &p) {
        std::string text = readFile(p);
        int n = replaceAll(text, "\"" + req.mod + ":", "\"" + req.newName + ":");
        if (p.filename() == "mod.json" && p.parent_path() == to) n += replaceAll(text, "\"name\": \"" + req.mod + "\"", "\"name\": \"" + req.newName + "\"");
        if (n > 0 && writeFile(p, text)) {
            refs += n;
            files++;
        }
    });
    out.notes.push_back(refs > 0 ? trf("Rewrote %s \"%s:...\" in %s of this mod.", plural(refs, TR_NOOP("name"), TR_NOOP("names")).c_str(), req.mod.c_str(), plural(files, TR_NOOP("file"), TR_NOOP("files")).c_str())
                                 : trf("No file of this mod used \"%s:...\".", req.mod.c_str()));
    std::vector<std::string> order, disabled;
    loadModLists(order, disabled);
    if (has(order, req.mod) || has(disabled, req.mod)) {
        for (std::string &n : order) if (n == req.mod) n = req.newName;
        for (std::string &n : disabled) if (n == req.mod) n = req.newName;
        std::string e;
        if (!saveModLists(order, disabled, e)) out.notes.push_back(trf("Mod settings: %s", e.c_str()));
        else out.notes.push_back(tr("The list of turned-off mods follows the new name."));
    }
    // Other mods may use the old name (a dependency, a stage warp, a table row): they are not touched.
    for (fs::directory_iterator it(modsDir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string other = it->path().filename().string();
        if (other[0] == '.' || other == req.newName || !it->is_directory(ec)) continue;
        int uses = 0;
        forEachJson(it->path(), [&](const fs::path &p) { uses += countOf(readFile(p), "\"" + req.mod + ":") + (p.filename() == "mod.json" ? countOf(readFile(p), "\"" + req.mod + "\"") : 0); });
        if (uses > 0) out.notes.push_back(trf("Warning: the mod %s uses \"%s:...\" (%d times) and will break until you change it.", other.c_str(), req.mod.c_str(), uses));
    }
    out.summary = trf("Renamed the mod %s to %s.", req.mod.c_str(), req.newName.c_str());
    return true;
}

bool doDeleteMod(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    fs::path dir = fs::path(modsDir) / req.mod;
    if (!folderExists(dir)) return fail(out, trf("there is no mod %s", req.mod.c_str()));
    std::string err;
    if (!moveToTrash(dir.string(), modsDir, out.where, err)) return fail(out, err);
    std::vector<std::string> order, disabled;
    loadModLists(order, disabled);
    if (has(order, req.mod) || has(disabled, req.mod)) { // a name left in the lines would be listed as "missing"
        order.erase(std::remove(order.begin(), order.end(), req.mod), order.end());
        disabled.erase(std::remove(disabled.begin(), disabled.end(), req.mod), disabled.end());
        std::string e;
        if (!saveModLists(order, disabled, e)) out.notes.push_back(trf("Mod settings: %s", e.c_str()));
    }
    out.summary = trf("Moved the mod %s to %s.", req.mod.c_str(), out.where.c_str());
    return true;
}

fs::path stageDirOf(const std::string &modsDir, const std::string &mod, const std::string &stage) { return fs::path(modsDir) / mod / "stages" / stage; }

bool doRenameStage(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    if (!validNewStageName(req.newName)) return fail(out, tr("a stage's name is 1 to 48 characters of a-z, 0-9, - and _, and not \"s\" and three digits"));
    if (req.newName == req.stage) return fail(out, tr("that is the stage's name already"));
    fs::path from = stageDirOf(modsDir, req.mod, req.stage), to = stageDirOf(modsDir, req.mod, req.newName);
    if (!folderExists(from)) return fail(out, trf("there is no stage %s:%s", req.mod.c_str(), req.stage.c_str()));
    if (pathExistsAnyCase(to.parent_path(), req.newName)) return fail(out, trf("%s:%s exists already", req.mod.c_str(), req.newName.c_str()));
    std::error_code ec;
    fs::rename(from, to, ec);
    if (ec) return fail(out, trf("could not rename the folder: %s", ec.message().c_str()));
    int total = 0;
    fs::path stages = fs::path(modsDir) / req.mod / "stages";
    for (fs::directory_iterator it(stages, ec), end; !ec && it != end; it.increment(ec)) {
        fs::path json = it->path() / "stage.json";
        if (!it->is_directory(ec) || !fs::exists(json, ec)) continue;
        std::string text = readFile(json);
        int n = rewriteStageReferences(text, req.mod, req.stage, req.newName);
        if (n == 0) continue;
        if (!writeFile(json, text)) {
            out.notes.push_back(trf("Could not rewrite %s", json.string().c_str()));
            continue;
        }
        total += n;
        out.notes.push_back(trf("Rewrote %s to %s:%s in stages/%s/stage.json", plural(n, TR_NOOP("reference"), TR_NOOP("references")).c_str(), req.mod.c_str(), req.stage.c_str(), it->path().filename().string().c_str()));
    }
    if (total == 0) out.notes.push_back(trf("No stage of this mod named %s:%s.", req.mod.c_str(), req.stage.c_str()));
    out.notes.push_back(trf("Other mods that use %s:%s (a warp, a start stage) keep the old name and will break.", req.mod.c_str(), req.stage.c_str()));
    out.summary = trf("Renamed the stage %s:%s to %s (%s rewritten).", req.mod.c_str(), req.stage.c_str(), req.newName.c_str(), plural(total, TR_NOOP("reference"), TR_NOOP("references")).c_str());
    return true;
}

bool doDuplicateStage(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    if (!validNewStageName(req.newName)) return fail(out, tr("a stage's name is 1 to 48 characters of a-z, 0-9, - and _, and not \"s\" and three digits"));
    fs::path from = stageDirOf(modsDir, req.mod, req.stage), to = stageDirOf(modsDir, req.mod, req.newName);
    if (!folderExists(from)) return fail(out, trf("there is no stage %s:%s", req.mod.c_str(), req.stage.c_str()));
    if (pathExistsAnyCase(to.parent_path(), req.newName)) return fail(out, trf("%s:%s exists already", req.mod.c_str(), req.newName.c_str()));
    std::error_code ec;
    fs::copy(from, to, fs::copy_options::recursive, ec);
    if (ec) {
        fs::remove_all(to, ec);
        return fail(out, trf("could not copy the folder: %s", ec.message().c_str()));
    }
    out.notes.push_back(tr("Names in the copy still point at the same places as the original (its exits keep their targets)."));
    out.summary = trf("Copied %s:%s to %s:%s.", req.mod.c_str(), req.stage.c_str(), req.mod.c_str(), req.newName.c_str());
    return true;
}

bool doDeleteStage(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    fs::path dir = stageDirOf(modsDir, req.mod, req.stage);
    if (!folderExists(dir)) return fail(out, trf("there is no stage %s:%s", req.mod.c_str(), req.stage.c_str()));
    std::string err;
    if (!moveToTrash(dir.string(), modsDir, out.where, err)) return fail(out, err);
    out.notes.push_back(trf("Exits and warps that go to %s:%s now point at nothing: the Problems panel lists them when you open those stages.", req.mod.c_str(), req.stage.c_str()));
    out.summary = trf("Moved the stage %s:%s to %s.", req.mod.c_str(), req.stage.c_str(), out.where.c_str());
    return true;
}

} // namespace

// W36a: a Digimon of a mod, or a whole partner package: content_delete.h does the work (trash + references); this reports it like the other deletes.
bool doDeleteContent(const ManageRequest &req, ManageResult &out) {
    DeletePlan plan;
    std::string why;
    if (!contentDeletePlan(req.kind == ManageKind::DeletePartner ? DeleteWhat::Partner : DeleteWhat::Digimon, req.mod, req.key, plan, why)) return fail(out, why);
    DeleteResult r;
    if (!contentDeleteRun(plan, r)) {
        // the references are cleaned before the folders move: say which edits already happened (deleting again finishes the job)
        std::string error = r.error;
        if (!r.cleaned.empty()) {
            error += std::string("\n") + tr("Already cleaned (deleting again finishes the job):");
            for (const std::string &c : r.cleaned) error += "\n- " + c;
        }
        return fail(out, error);
    }
    out.summary = req.kind == ManageKind::DeletePartner ? trf("Moved the partner %s:%s and %s to the trash.", req.mod.c_str(), plan.key.c_str(), plural(static_cast<int>(plan.folders.size()) - 1, TR_NOOP("form folder"), TR_NOOP("form folders")).c_str())
                                                        : trf("Moved the Digimon %s:%s to the trash.", req.mod.c_str(), plan.key.c_str());
    for (const std::string &c : r.cleaned) out.notes.push_back(c);
    for (const std::string &l : r.leftovers) out.notes.push_back(trf("Still names it, not edited: %s", l.c_str()));
    out.where = r.trashed.empty() ? "" : r.trashed[0];
    return true;
}

// W38c: delete, rename or duplicate any other thing a mod added (content_delete.h, content_copy.h).
bool doContentTarget(const ManageRequest &req, ManageResult &out) {
    std::string why;
    if (req.kind == ManageKind::DeleteContent) {
        DeletePlan plan;
        if (!contentDeleteTargetPlan(req.target, plan, why)) return fail(out, why);
        DeleteResult r;
        if (!contentDeleteRun(plan, r)) {
            std::string error = r.error;
            if (!r.cleaned.empty()) {
                error += std::string("\n") + tr("Already cleaned (deleting again finishes the job):");
                for (const std::string &c : r.cleaned) error += "\n- " + c;
            }
            return fail(out, error);
        }
        out.summary = trf("Moved the %s %s to the trash.", plan.noun.c_str(), plan.title.c_str());
        if (plan.folders.empty()) out.summary = trf("Removed the %s %s from its file.", plan.noun.c_str(), plan.title.c_str());
        for (const std::string &c : r.cleaned) out.notes.push_back(c);
        for (const std::string &l : r.leftovers) out.notes.push_back(trf("Still names it, not edited: %s", l.c_str()));
        out.where = r.trashed.empty() ? "" : r.trashed[0];
        return true;
    }
    const CopyHow how = req.kind == ManageKind::RenameContent ? CopyHow::Rename : CopyHow::Duplicate;
    CopyPlan plan;
    if (!contentCopyPlan(how, req.target, req.newName, plan, why)) return fail(out, why);
    ContentCopyResult r;
    if (!contentCopyRun(plan, r)) return fail(out, r.error);
    out.summary = how == CopyHow::Rename ? trf("Renamed %s to %s.", req.target.key.c_str(), r.newKey.c_str()) : trf("Made %s as a copy of %s.", r.newKey.c_str(), req.target.key.c_str());
    for (size_t i = 1; i < r.notes.size(); i++) out.notes.push_back(r.notes[i]);
    out.newKey = r.newKey;
    return true;
}

bool performManage(const ManageRequest &req, const std::string &modsDir, ManageResult &out) {
    out = ManageResult();
    if (modsDir.empty()) return fail(out, tr("there is no mods folder"));
    bool ok = false;
    switch (req.kind) {
    case ManageKind::NewMod: ok = doNewMod(req, modsDir, out); break;
    case ManageKind::SetEnabled: {
        std::string err;
        ok = setModEnabled(req.mod, req.enable, err);
        if (!ok) return fail(out, err);
        out.summary = req.enable ? trf("Turned on %s.", req.mod.c_str()) : trf("Turned off %s.", req.mod.c_str());
        break;
    }
    case ManageKind::RenameMod: ok = doRenameMod(req, modsDir, out); break;
    case ManageKind::DeleteMod: ok = doDeleteMod(req, modsDir, out); break;
    case ManageKind::RenameStage: ok = doRenameStage(req, modsDir, out); break;
    case ManageKind::DuplicateStage: ok = doDuplicateStage(req, modsDir, out); break;
    case ManageKind::DeleteStage: ok = doDeleteStage(req, modsDir, out); break;
    case ManageKind::DeleteDigimon:
    case ManageKind::DeletePartner: ok = doDeleteContent(req, out); break;
    case ManageKind::DeleteContent:
    case ManageKind::RenameContent:
    case ManageKind::DuplicateContent: ok = doContentTarget(req, out); break;
    case ManageKind::ExportZip: ok = exportModZip(modsDir, req.mod, req.zipPath, out); break;
    case ManageKind::InstallZip: ok = installModZip(req.zipPath, modsDir, req.enable, out); break;
    case ManageKind::None: return fail(out, tr("nothing to do"));
    }
    out.ok = ok;
    return ok;
}
