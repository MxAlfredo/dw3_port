// The headless proof of the .zip export and install; see smoke_zip.h.
#include "smoke_zip.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "mod_manage.h"
#include "mod_zip.h"

extern "C" {
#include "../core/zip.h"
#include "../shim/mods.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string fileOf(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void put(const fs::path &p, const std::string &text) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary) << text;
}

// Every regular file under dir: relative path -> bytes.
std::map<std::string, std::string> snapshot(const fs::path &dir) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file()) out[fs::relative(it->path(), dir).generic_string()] = fileOf(it->path());
    return out;
}

const ModsReport *reported(const std::string &name) {
    for (int i = 0; i < modsReportCount(); i++)
        if (name == modsReportAt(i)->name) return modsReportAt(i);
    return nullptr;
}

// A hand-made archive of (name, bytes) pairs, for the refusals.
void makeZip(const fs::path &path, const std::map<std::string, std::string> &entries) {
    ZipWriter w;
    zipWriterOpen(&w, path.string().c_str());
    fs::path scratch = path;
    scratch += ".src";
    for (const auto &e : entries) {
        put(scratch, e.second);
        zipAddFile(&w, e.first.c_str(), scratch.string().c_str(), nullptr);
    }
    zipWriterClose(&w);
    std::error_code ec;
    fs::remove(scratch, ec);
}

const char *const kManifest = "{\"format\": \"mod-v1\", \"name\": \"probe\", \"version\": \"1.0.0\", \"kind\": \"assets\"}\n";

} // namespace

bool runZipTest(const StudioOptions &opt, const std::function<void()> &rescan, std::string &err) {
    const char *xdg = std::getenv("XDG_DATA_HOME");
    if (opt.modsDir == nullptr || std::getenv("DW3_USER_DIR") == nullptr || xdg == nullptr || xdg[0] != '/')
        return fail(err, "--studio-test-zip needs DW3_USER_DIR and XDG_DATA_HOME (an absolute path) set to scratch folders: it moves folders to the trash");
    const std::string modsDir = opt.modsDir;
    const fs::path tf = fs::path(modsDir) / "training-field", out = fs::path(modsDir).parent_path() / "zip-out";
    if (!fs::exists(tf / "mod.json")) return fail(err, "put a copy of the training-field mod in the scratch mods folder first");
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::create_directories(out, ec);
    ManageResult r;

    // 1. export: the mod folder at the top; tests/ and dot files are left out
    put(tf / "tests" / "profile.json", "{\"author\": \"test profile\"}\n");
    put(tf / ".cache" / "thumb.bin", "cache");
    put(tf / ".hidden", "hidden");
    std::map<std::string, std::string> before = snapshot(tf);
    before.erase("tests/profile.json");
    before.erase(".cache/thumb.bin");
    before.erase(".hidden");
    const std::string zip = (out / "training-field.zip").string();
    if (!exportModZip(modsDir, "training-field", zip, r)) return fail(err, "export: " + r.error);
    ZipReader z;
    char why[160];
    if (zipOpen(&z, zip.c_str(), why, sizeof why) != 0) return fail(err, std::string("the exported archive does not open: ") + why);
    bool manifest = false;
    int files = 0;
    for (int i = 0; i < z.n; i++) {
        std::string n = z.e[i].name;
        if (n.compare(0, 15, "training-field/") != 0 && n != "training-field/") {
            zipClose(&z);
            return fail(err, "an entry is outside the top folder: " + n);
        }
        if (n.find("tests/") != std::string::npos || n.find("/.") != std::string::npos) {
            zipClose(&z);
            return fail(err, "the archive holds what should be left out: " + n);
        }
        manifest = manifest || n == "training-field/mod.json";
        files += z.e[i].isDir ? 0 : 1;
    }
    zipClose(&z);
    if (!manifest || files != static_cast<int>(before.size())) return fail(err, "the archive lacks mod.json or has " + std::to_string(files) + " files, not " + std::to_string(before.size()));
    std::printf("studio: zip: exported %d files; top folder training-field/, mod.json, no tests/ or dot files; %s\n", files, r.summary.c_str());

    // 2. delete the mod, install the archive back
    ManageRequest del;
    del.kind = ManageKind::DeleteMod;
    del.mod = "training-field";
    if (!performManage(del, modsDir, r)) return fail(err, "delete: " + r.error);
    rescan();
    if (fs::exists(tf) || reported("training-field") != nullptr) return fail(err, "the deleted mod is still there");
    ManageRequest inst;
    inst.kind = ManageKind::InstallZip;
    inst.zipPath = zip;
    if (!performManage(inst, modsDir, r)) return fail(err, "install: " + r.error);
    rescan();
    const ModsReport *m = reported("training-field");
    if (m == nullptr || m->status != MODS_REP_ACTIVE) return fail(err, "the installed mod is not listed as active");
    if (snapshot(tf) != before) return fail(err, "the installed files are not byte-equal to the exported ones");
    std::printf("studio: zip: installed back: listed, active, %d files byte-equal\n", files);

    // 3. installing over an installed mod asks first; with replace the old folder goes to the trash
    if (performManage(inst, modsDir, r) || !r.needsReplace) return fail(err, "installing over an existing mod did not ask to replace");
    if (snapshot(tf) != before) return fail(err, "the refused install changed the mod");
    inst.enable = true;
    if (!performManage(inst, modsDir, r)) return fail(err, "replace: " + r.error);
    rescan();
    if (r.where.empty() || !fs::exists(r.where) || snapshot(tf) != before || fs::exists(fs::path(modsDir) / ".install-training-field")) return fail(err, "the replace left the wrong state");
    std::printf("studio: zip: replace asked first, then moved the old folder to %s and installed\n", r.where.c_str());

    // 4. archives that must be refused (nothing may be written outside the mods folder or inside it)
    const fs::path outside = fs::path(modsDir).parent_path() / "evil.txt";
    struct Bad {
        const char *what;
        std::map<std::string, std::string> entries;
    };
    const Bad bad[] = {
        {"../evil", {{"probe/mod.json", kManifest}, {"../evil.txt", "x"}}},
        {"nested ..", {{"probe/mod.json", kManifest}, {"probe/../../evil.txt", "x"}}},
        {"absolute", {{"probe/mod.json", kManifest}, {"/tmp/dw3-zip-evil.txt", "x"}}},
        {"backslash", {{"probe/mod.json", kManifest}, {"probe\\..\\evil.txt", "x"}}},
        {"no mod.json", {{"probe/readme.txt", "x"}}},
        {"not mod-v1", {{"probe/mod.json", "{\"format\": \"other\"}"}}},
        {"two folders", {{"probe/mod.json", kManifest}, {"other/x.txt", "x"}}},
        {"file at the top", {{"mod.json", kManifest}}},
        {"bad folder name", {{"Bad Name/mod.json", kManifest}}},
    };
    for (const Bad &b : bad) {
        fs::path p = out / "bad.zip";
        makeZip(p, b.entries);
        if (performManage([&] { ManageRequest q; q.kind = ManageKind::InstallZip; q.zipPath = p.string(); q.enable = true; return q; }(), modsDir, r))
            return fail(err, std::string("an archive with ") + b.what + " was installed");
        if (fs::exists(outside) || fs::exists("/tmp/dw3-zip-evil.txt") || fs::exists(fs::path(modsDir) / "probe") || fs::exists(fs::path(modsDir) / "other"))
            return fail(err, std::string("the refused archive (") + b.what + ") wrote something");
        std::printf("studio: zip: refused (%s): %s\n", b.what, r.error.c_str());
    }
    {
        std::string notZip = (out / "not.zip").string();
        put(notZip, "this is not a zip");
        ModZipInfo info;
        std::string e;
        if (inspectModZip(notZip, info, e)) return fail(err, "a text file was accepted as a .zip");
        std::printf("studio: zip: refused (not a zip): %s\n", e.c_str());
    }
    std::printf("studio: zip script ok\n");
    return true;
}
