// The headless proof of the Mods panel's management actions; see smoke_manage.h.
#include "smoke_manage.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "mod_manage.h"
#include "process_launch.h"

extern "C" {
#include "../shim/mods.h"
#include "../shim/port_paths.h"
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

const ModsReport *reported(const std::string &name) {
    for (int i = 0; i < modsReportCount(); i++)
        if (name == modsReportAt(i)->name) return modsReportAt(i);
    return nullptr;
}

std::string settingsText() {
    char path[PP_CAP];
    return portPath(PP_SETTINGS, path, sizeof path) ? fileOf(path) : std::string();
}

// The line `boot --list-mods` (a new process of this executable, reading the same settings.ini) prints for a mod.
std::string listModsLine(const std::string &mod) {
    std::string cmd = "\"" + currentExecutable() + "\" --list-mods 2>&1";
    FILE *p = popen(cmd.c_str(), "r");
    std::string out, line;
    if (p == nullptr) return "";
    char buf[512];
    while (std::fgets(buf, sizeof buf, p) != nullptr) {
        line = buf;
        if (line.find(mod) != std::string::npos && out.empty()) out = line;
    }
    pclose(p);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

bool run(const ManageRequest &req, const std::string &modsDir, ManageResult &r, std::string &err) {
    if (performManage(req, modsDir, r)) return true;
    return fail(err, r.error);
}

ManageRequest request(ManageKind k, const std::string &mod, const std::string &stage = "", const std::string &newName = "") {
    ManageRequest r;
    r.kind = k;
    r.mod = mod;
    r.stage = stage;
    r.newName = newName;
    r.modKind = "content";
    return r;
}

} // namespace

bool runManageTest(const StudioOptions &opt, const StageBrowser &browser, const std::function<void()> &rescan, std::string &err) {
    const char *xdg = std::getenv("XDG_DATA_HOME");
    if (opt.modsDir == nullptr || std::getenv("DW3_USER_DIR") == nullptr || xdg == nullptr || xdg[0] != '/')
        return fail(err, "--studio-test-manage needs DW3_USER_DIR and XDG_DATA_HOME (an absolute path) set to scratch folders: it moves folders to the trash");
    const std::string modsDir = opt.modsDir, trash = std::string(xdg) + "/Trash";
    const fs::path tf = fs::path(modsDir) / "training-field";
    if (!fs::exists(tf / "stages" / "lower" / "stage.json")) return fail(err, "put a copy of the training-field mod in the scratch mods folder first");
    ManageResult r;

    // 1. a new mod, reached through the --new-mod code
    if (!run(request(ManageKind::NewMod, "", "", "manage-new"), modsDir, r, err)) return false;
    rescan();
    const ModsReport *m = reported("manage-new");
    if (m == nullptr || m->status != MODS_REP_ACTIVE || !fs::exists(fs::path(modsDir) / "manage-new" / "mod.json")) return fail(err, "the new mod is not active in the report");
    std::printf("studio: manage: new mod manage-new made and active\n");

    // 2. disable: the [mods] disabled line of settings.ini, the report, and a separate `boot --list-mods` process all agree
    ManageRequest off = request(ManageKind::SetEnabled, "manage-new");
    off.enable = false;
    if (!run(off, modsDir, r, err)) return false;
    rescan();
    m = reported("manage-new");
    if (settingsText().find("disabled = manage-new") == std::string::npos) return fail(err, "settings.ini has no 'disabled = manage-new' line");
    if (m == nullptr || m->status != MODS_REP_DISABLED || !m->byUser) return fail(err, "the report does not show manage-new turned off by the user");
    std::string line = listModsLine("manage-new");
    if (line.find("disabled") == std::string::npos) return fail(err, "boot --list-mods does not say disabled: " + line);
    std::printf("studio: manage: disabled; settings.ini has the line; list-mods: %s\n", line.c_str());

    // 3. enable
    ManageRequest on = off;
    on.enable = true;
    if (!run(on, modsDir, r, err)) return false;
    rescan();
    m = reported("manage-new");
    if (settingsText().find("manage-new") != std::string::npos) return fail(err, "settings.ini still names manage-new");
    if (m == nullptr || m->status != MODS_REP_ACTIVE) return fail(err, "the report does not show manage-new on again");
    line = listModsLine("manage-new");
    if (line.find("disabled") != std::string::npos) return fail(err, "boot --list-mods still says disabled: " + line);
    std::printf("studio: manage: enabled again; list-mods: %s\n", line.c_str());

    // 4. duplicate a stage
    if (!run(request(ManageKind::DuplicateStage, "training-field", "lower", "lower-copy"), modsDir, r, err)) return false;
    rescan();
    for (const char *f : {"stage.json", "floor.png", "areas.png", "background.png"})
        if (!fs::exists(tf / "stages" / "lower-copy" / f)) return fail(err, std::string("the copy lacks ") + f);
    bool listed = false;
    for (size_t i = 0; i < browser.stagesOfMod.size(); i++)
        if (std::string(modsReportAt(static_cast<int>(i))->name) == "training-field")
            for (const std::string &s : browser.stagesOfMod[i]) listed = listed || s == "lower-copy";
    if (!listed) return fail(err, "the Mods panel's list does not show lower-copy");
    std::printf("studio: manage: duplicated training-field:lower as lower-copy (4 files, listed)\n");

    // 5. rename a stage: the warp of s330 and the slot of lower follow; names that only look alike do not
    std::string s330Before = fileOf(tf / "stages" / "s330" / "stage.json");
    if (s330Before.find("\"training-field:lower\"") == std::string::npos) return fail(err, "the test data changed: s330 no longer warps to training-field:lower");
    if (!run(request(ManageKind::RenameStage, "training-field", "lower", "ground"), modsDir, r, err)) return false;
    if (!run(request(ManageKind::RenameStage, "training-field", "upper", "top"), modsDir, r, err)) return false;
    rescan();
    std::string s330 = fileOf(tf / "stages" / "s330" / "stage.json"), ground = fileOf(tf / "stages" / "ground" / "stage.json");
    if (fs::exists(tf / "stages" / "lower") || fs::exists(tf / "stages" / "upper") || !fs::exists(tf / "stages" / "ground") || !fs::exists(tf / "stages" / "top"))
        return fail(err, "the folders were not renamed");
    // The warp as the example mod has it (its coordinates are the mod's, not this proof's), with the stage's name changed and nothing else.
    const size_t warpAt = s330Before.find("[\"warp\", \"training-field:lower\", "), warpEnd = warpAt == std::string::npos ? warpAt : s330Before.find(']', warpAt);
    if (warpEnd == std::string::npos) return fail(err, "the test data changed: s330 has no warp to training-field:lower");
    std::string warpWant = s330Before.substr(warpAt, warpEnd + 1 - warpAt);
    warpWant.replace(warpWant.find("lower"), 5, "ground");
    if (s330.find(warpWant) == std::string::npos || s330.find("\"training-field:lower\"") != std::string::npos)
        return fail(err, "the warp in s330 was not rewritten");
    if (ground.find("\"stage\": \"training-field:top\"") == std::string::npos || ground.find("\"training-field:upper\"") != std::string::npos)
        return fail(err, "the slot in ground was not rewritten");
    if (ground.find("\"encounter\": \"training-field:lower-coelamon\"") == std::string::npos) return fail(err, "an encounter named like the stage was rewritten");
    std::string notes;
    for (const std::string &n : r.notes) notes += (notes.empty() ? "" : " | ") + n;
    std::printf("studio: manage: renamed lower -> ground and upper -> top; s330 warp and ground slot rewritten, lower-coelamon untouched (%s)\n", notes.c_str());

    // 6. delete a stage: to the trash (XDG_DATA_HOME is scratch), with its .trashinfo
    if (!run(request(ManageKind::DeleteStage, "training-field", "lower-copy"), modsDir, r, err)) return false;
    rescan();
    std::string info = fileOf(trash + "/info/lower-copy.trashinfo");
    if (fs::exists(tf / "stages" / "lower-copy") || !fs::exists(trash + "/files/lower-copy/stage.json")) return fail(err, "the stage is not in the trash's files/");
    if (info.find("[Trash Info]") == std::string::npos || info.find("Path=" + tf.string() + "/stages/lower-copy") == std::string::npos || info.find("DeletionDate=") == std::string::npos)
        return fail(err, "the trashinfo is wrong: " + info);
    std::printf("studio: manage: deleted lower-copy -> %s (trashinfo ok)\n", r.where.c_str());

    // 7. rename a mod (turned off first: settings.ini follows) and delete it
    if (!run(request(ManageKind::NewMod, "", "", "ren-a"), modsDir, r, err)) return false;
    ManageRequest offA = request(ManageKind::SetEnabled, "ren-a");
    offA.enable = false;
    if (!run(offA, modsDir, r, err)) return false;
    if (!run(request(ManageKind::RenameMod, "ren-a", "", "ren-b"), modsDir, r, err)) return false;
    rescan();
    if (reported("ren-a") != nullptr || reported("ren-b") == nullptr || reported("ren-b")->status != MODS_REP_DISABLED) return fail(err, "the renamed mod is not listed as ren-b, off");
    if (fileOf(fs::path(modsDir) / "ren-b" / "mod.json").find("\"name\": \"ren-b\"") == std::string::npos) return fail(err, "mod.json still has the old name");
    if (settingsText().find("disabled = ren-b") == std::string::npos) return fail(err, "settings.ini did not follow the rename");
    std::printf("studio: manage: renamed ren-a -> ren-b (off): mod.json and settings.ini follow\n");
    if (!run(request(ManageKind::DeleteMod, "ren-b"), modsDir, r, err)) return false;
    if (!run(request(ManageKind::DeleteMod, "manage-new"), modsDir, r, err)) return false;
    rescan();
    if (reported("ren-b") != nullptr || reported("manage-new") != nullptr || fs::exists(fs::path(modsDir) / "manage-new")) return fail(err, "a deleted mod is still listed");
    if (settingsText().find("ren-b") != std::string::npos) return fail(err, "settings.ini still names ren-b");
    if (!fs::exists(trash + "/info/manage-new.trashinfo") || !fs::exists(trash + "/info/ren-b.trashinfo") || !fs::exists(trash + "/files/manage-new/mod.json"))
        return fail(err, "the deleted mods are not in the trash");
    std::printf("studio: manage: deleted manage-new and ren-b -> %s (2 trashinfo files; no longer listed)\n", trash.c_str());

    // 8. the fallback: <mods>/.trash/<name>-<timestamp>/ holds a whole mod and the scan ignores it
    if (!run(request(ManageKind::NewMod, "", "", "in-fallback"), modsDir, r, err)) return false;
    std::string where, why;
    if (!moveToModsTrash((fs::path(modsDir) / "in-fallback").string(), modsDir, where, why)) return fail(err, why);
    rescan();
    if (!fs::exists(fs::path(where) / "mod.json") || where.find("/.trash/in-fallback-") == std::string::npos) return fail(err, "the fallback folder is not <mods>/.trash/<name>-<timestamp>");
    for (int i = 0; i < modsReportCount(); i++)
        if (modsReportAt(i)->name[0] == '.' || std::string(modsReportAt(i)->name) == "in-fallback") return fail(err, std::string("the scan lists ") + modsReportAt(i)->name);
    std::printf("studio: manage: fallback %s holds a valid mod; the scan ignores it (%d mods listed)\n", where.c_str(), modsReportCount());
    std::printf("studio: manage script ok\n");
    return true;
}
