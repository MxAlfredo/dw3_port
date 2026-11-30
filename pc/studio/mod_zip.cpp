// Export a mod as a .zip and install one from an archive; see mod_zip.h.
#include "mod_zip.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <set>
#include <vector>

#include "i18n.h"
#include "stage_copy.h"

extern "C" {
#include "../core/json.h"
#include "../core/zip.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(ManageResult &out, const std::string &why) {
    out.ok = false;
    out.error = why;
    return false;
}

fs::path pathOf(const std::string &utf8) { return fs::u8path(utf8); }

bool modExists(const std::string &modsDir, const std::string &name) {
    std::error_code ec;
    std::string low = name;
    for (char &c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (fs::directory_iterator it(pathOf(modsDir), ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().u8string();
        for (char &c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (n == low) return true;
    }
    return false;
}

// A name that cannot leave its folder: relative, '/' separated, no empty, "." or ".." parts, no drive letter or control characters.
bool safeName(const std::string &name) {
    if (name.empty() || name[0] == '/' || name.find('\\') != std::string::npos || name.find(':') != std::string::npos) return false;
    size_t at = 0;
    while (at <= name.size()) {
        size_t slash = name.find('/', at);
        std::string part = name.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
        bool last = slash == std::string::npos || slash + 1 == name.size();
        if (part.empty() && !last) return false;
        if (part == "." || part == "..") return false;
        for (unsigned char c : part)
            if (c < 0x20) return false;
        if (slash == std::string::npos) break;
        at = slash + 1;
    }
    return true;
}

bool readManifestOk(ZipReader &z, int index, std::string &err) {
    uint8_t *data = nullptr;
    size_t len = 0;
    char why[160];
    if (zipReadEntry(&z, index, &data, &len, 1 << 20, why, sizeof why) != 0) {
        err = trf("mod.json cannot be read: %s", why);
        return false;
    }
    ExtJson j;
    bool ok = extJsonParse(data, len, &j) == 0;
    free(data);
    if (!ok) {
        err = tr("mod.json is not valid JSON");
        return false;
    }
    const ExtJson *f = extJsonGet(&j, "format");
    ok = f != nullptr && f->t == 1 && f->str != nullptr && std::strcmp(f->str, "mod-v1") == 0;
    extJsonFree(&j);
    if (!ok) err = tr("mod.json is not a mod-v1 manifest (\"format\": \"mod-v1\")");
    return ok;
}

// Checks the open archive; fills info and the index of the manifest entry.
bool checkArchive(ZipReader &z, ModZipInfo &info, int &manifest, std::string &err) {
    info = ModZipInfo();
    manifest = -1;
    if (z.n > kModZipMaxEntries) {
        err = trf("the archive has more than %d entries", kModZipMaxEntries);
        return false;
    }
    std::string top;
    uint64_t total = 0;
    for (int i = 0; i < z.n; i++) {
        const ZipEntry &e = z.e[i];
        std::string name = e.name;
        if (name.compare(0, 9, "__MACOSX/") == 0) continue;
        if (!safeName(name)) {
            err = trf("the archive has an unsafe name (%s): it could write outside the mods folder", name.c_str());
            return false;
        }
        size_t slash = name.find('/');
        if (slash == std::string::npos) {
            err = trf("the archive has a file outside a mod folder (%s): a mod's .zip holds one folder", name.c_str());
            return false;
        }
        std::string first = name.substr(0, slash);
        if (top.empty()) top = first;
        else if (first != top) {
            err = tr("the archive holds more than one top folder: a mod's .zip holds only the mod's folder");
            return false;
        }
        if (e.isDir) continue;
        if (e.usize > kModZipMaxFile) {
            err = trf("%s is bigger than the %s limit for one file", name.c_str(), humanSize(kModZipMaxFile).c_str());
            return false;
        }
        total += e.usize;
        if (total > kModZipMaxTotal) {
            err = trf("the archive is bigger than the %s limit", humanSize(kModZipMaxTotal).c_str());
            return false;
        }
        info.files++;
        if (name == top + "/mod.json") manifest = i;
    }
    if (top.empty()) {
        err = tr("the archive is empty");
        return false;
    }
    if (!validModFolderName(top)) {
        err = trf("the archive's folder name %s is not a mod name (1 to 48 characters of a-z, 0-9, - and _)", top.c_str());
        return false;
    }
    if (manifest < 0) {
        err = tr("the archive has no mod.json in its mod folder");
        return false;
    }
    if (!readManifestOk(z, manifest, err)) return false;
    info.mod = top;
    info.bytes = total;
    return true;
}

bool openArchive(ZipReader &z, const std::string &zipPath, std::string &err) {
    char why[160];
    if (zipOpen(&z, zipPath.c_str(), why, sizeof why) != 0) {
        err = trf("%s cannot be read as a .zip: %s", zipPath.c_str(), why);
        return false;
    }
    return true;
}

bool writeEntryFile(const fs::path &to, const uint8_t *data, size_t len) {
    std::FILE *f = std::fopen(to.string().c_str(), "wb");
    if (f == nullptr) return false;
    bool ok = len == 0 || std::fwrite(data, 1, len, f) == len;
    return std::fclose(f) == 0 && ok;
}

} // namespace

std::string humanSize(uint64_t bytes) {
    char buf[32];
    if (bytes >= (1ull << 20)) std::snprintf(buf, sizeof buf, "%.1f MB", static_cast<double>(bytes) / (1 << 20));
    else if (bytes >= 1024) std::snprintf(buf, sizeof buf, "%.1f KB", static_cast<double>(bytes) / 1024);
    else std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(bytes));
    return buf;
}

bool inspectModZip(const std::string &zipPath, ModZipInfo &info, std::string &err) {
    ZipReader z;
    if (!openArchive(z, zipPath, err)) return false;
    int manifest = -1;
    bool ok = checkArchive(z, info, manifest, err);
    zipClose(&z);
    return ok;
}

bool exportModZip(const std::string &modsDir, const std::string &mod, const std::string &zipPath, ManageResult &out) {
    out = ManageResult();
    fs::path dir = pathOf(modsDir) / pathOf(mod);
    std::error_code ec;
    if (!validModFolderName(mod) || !fs::is_directory(dir, ec)) return fail(out, trf("there is no mod %s", mod.c_str()));
    if (zipPath.empty()) return fail(out, tr("no file was chosen"));
    fs::path target = pathOf(zipPath), absTarget = fs::absolute(target, ec), absDir = fs::absolute(dir, ec);
    for (fs::path p = absTarget.parent_path(); !p.empty() && p != p.parent_path(); p = p.parent_path())
        if (p == absDir) return fail(out, tr("the .zip cannot be saved inside the mod's own folder"));

    // The files first, in a stable order, so the archive is the same for the same folder.
    std::vector<std::string> dirs, files;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        fs::path rel = fs::relative(it->path(), dir, ec);
        std::string name = rel.generic_u8string();
        std::string leaf = it->path().filename().u8string();
        bool top = rel.parent_path().empty();
        bool skip = (!leaf.empty() && leaf[0] == '.') || (top && leaf == "tests") || leaf == "Thumbs.db" || leaf == "desktop.ini";
        std::error_code e2;
        if (skip) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_directory(e2)) dirs.push_back(name);
        else if (it->is_regular_file(e2)) files.push_back(name);
    }
    if (ec) return fail(out, trf("the mod's folder cannot be read: %s", ec.message().c_str()));
    std::sort(dirs.begin(), dirs.end());
    std::sort(files.begin(), files.end());

    std::string part = zipPath + ".part";
    ZipWriter w;
    if (zipWriterOpen(&w, part.c_str()) != 0) return fail(out, trf("%s cannot be written", zipPath.c_str()));
    bool ok = zipAddDir(&w, mod.c_str()) == 0;
    for (const std::string &d : dirs) ok = ok && zipAddDir(&w, (mod + "/" + d).c_str()) == 0;
    uint64_t bytes = 0;
    for (const std::string &f : files) {
        uint64_t n = 0;
        if (!ok) break;
        ok = zipAddFile(&w, (mod + "/" + f).c_str(), (dir / pathOf(f)).string().c_str(), &n) == 0;
        bytes += n;
    }
    if (zipWriterClose(&w) != 0) ok = false;
    if (ok) {
        fs::rename(part, target, ec);
        if (ec) {
            fs::remove(part, ec);
            return fail(out, trf("%s cannot be written", zipPath.c_str()));
        }
    } else {
        fs::remove(part, ec);
        return fail(out, tr("the .zip could not be written (a file of the mod could not be read, a file is over 2 GB, or the disk is full)"));
    }
    uint64_t size = static_cast<uint64_t>(fs::file_size(target, ec));
    out.ok = true;
    out.where = zipPath;
    out.summary = trf("Exported the mod %s to %s (%d files, %s).", mod.c_str(), zipPath.c_str(), static_cast<int>(files.size()), humanSize(size).c_str());
    if (size > kModZipMaxTotal || bytes > kModZipMaxTotal) out.notes.push_back(trf("Over the %s limit Studio accepts when installing a .zip.", humanSize(kModZipMaxTotal).c_str()));
    return true;
}

bool installModZip(const std::string &zipPath, const std::string &modsDir, bool replace, ManageResult &out) {
    out = ManageResult();
    if (modsDir.empty()) return fail(out, tr("there is no mods folder"));
    ZipReader z;
    std::string err;
    if (!openArchive(z, zipPath, err)) return fail(out, err);
    ModZipInfo info;
    int manifest = -1;
    if (!checkArchive(z, info, manifest, err)) {
        zipClose(&z);
        return fail(out, err);
    }
    const std::string &name = info.mod;
    if (modExists(modsDir, name) && !replace) {
        zipClose(&z);
        out.needsReplace = true;
        return fail(out, trf("a mod named %s is installed already", name.c_str()));
    }

    // Extract beside the mods (a dot-folder is not a mod), then move it into place.
    std::error_code ec;
    std::time_t now = std::time(nullptr);
    fs::path tmp = pathOf(modsDir) / (".install-" + name + "-" + std::to_string(static_cast<long long>(now)));
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    if (ec) {
        zipClose(&z);
        return fail(out, trf("could not make %s: %s", tmp.string().c_str(), ec.message().c_str()));
    }
    bool ok = true;
    for (int i = 0; ok && i < z.n; i++) {
        const ZipEntry &e = z.e[i];
        std::string n = e.name;
        if (n.compare(0, 9, "__MACOSX/") == 0) continue; // what macOS archivers add
        fs::path to = tmp / pathOf(n.substr(name.size() + 1));
        if (e.isDir) {
            fs::create_directories(to, ec);
            ok = !ec;
            if (!ok) err = trf("could not make %s", to.string().c_str());
            continue;
        }
        uint8_t *data = nullptr;
        size_t len = 0;
        char why[160];
        if (zipReadEntry(&z, i, &data, &len, kModZipMaxFile, why, sizeof why) != 0) {
            ok = false;
            err = n + ": " + why;
            break;
        }
        fs::create_directories(to.parent_path(), ec);
        if (ec || !writeEntryFile(to, data, len)) {
            ok = false;
            err = trf("could not write %s", to.string().c_str());
        }
        free(data);
    }
    zipClose(&z);
    if (ok && !fs::is_regular_file(tmp / "mod.json", ec)) {
        ok = false;
        err = tr("the archive has no mod.json in its mod folder");
    }
    if (!ok) {
        fs::remove_all(tmp, ec);
        return fail(out, err);
    }
    fs::path dest = pathOf(modsDir) / pathOf(name);
    if (modExists(modsDir, name)) {
        std::string where, e2;
        if (!moveToTrash(pathOf(modsDir + "/" + name).string(), modsDir, where, e2)) {
            fs::remove_all(tmp, ec);
            return fail(out, e2);
        }
        out.where = where;
        out.notes.push_back(trf("The mod that was installed went to %s.", where.c_str()));
    }
    fs::rename(tmp, dest, ec);
    if (ec) {
        fs::remove_all(tmp, ec);
        return fail(out, trf("could not move the mod into place: %s", ec.message().c_str()));
    }
    std::string e3;
    if (!setModEnabled(name, true, e3)) out.notes.push_back(trf("settings.ini: %s", e3.c_str()));
    out.ok = true;
    out.summary = trf("Installed the mod %s (%d files, %s).", name.c_str(), info.files, humanSize(info.bytes).c_str());
    return true;
}
