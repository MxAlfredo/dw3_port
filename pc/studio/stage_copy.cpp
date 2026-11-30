// "Copy as new stage"; see stage_copy.h.
#include "stage_copy.h"

#include <cstdio>
#include <filesystem>

#include "i18n.h"
#include "stage_browser.h"

extern "C" {
#include "../shim/mod_tools.h"
}

static int (*gCharacterOk)(int) = nullptr;

bool validNewStageName(const std::string &name) {
    if (!extValidKey(name.c_str())) return false;
    bool original = name.size() == 4 && name[0] == 's' && name[1] >= '0' && name[1] <= '9' && name[2] >= '0' && name[2] <= '9' && name[3] >= '0' && name[3] <= '9';
    return !original;
}

bool validModFolderName(const std::string &name) { return extValidKey(name.c_str()); }

void setCopyCharacterCheck(int (*characterOk)(int character)) { gCharacterOk = characterOk; }

namespace {

// The text modToolsNew printed on a stream, read back (its messages are sentences for the user).
std::string readAll(std::FILE *f) {
    std::string text;
    std::rewind(f);
    char buf[256];
    while (size_t n = std::fread(buf, 1, sizeof buf, f)) text.append(buf, n);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text;
}

// Makes the mod through the --new-mod code (modToolsNew); on failure `error` says why.
bool makeMod(const std::string &modsDir, const std::string &mod, std::string &error) {
    std::FILE *say = std::tmpfile(), *err = std::tmpfile();
    int rc = say != nullptr && err != nullptr ? modToolsNew(modsDir.c_str(), mod.c_str(), "", say, err) : 1;
    if (rc != 0) error = err != nullptr ? readAll(err) : std::string(tr("could not make the mod"));
    if (say != nullptr) std::fclose(say);
    if (err != nullptr) std::fclose(err);
    if (rc != 0 && error.empty()) error = trf("could not make the mod %s", mod.c_str());
    return rc == 0;
}

// The folder a new stage "<mod>:<name>" goes to, checked: valid names, a mods folder, a known mod (unless it is to be made) and no stage there yet.
// Empty with the reason in out.error.
std::string newStageFolder(const std::string &mod, bool createMod, const std::string &name, const std::string &modsDir, CopyResult &out) {
    if (!validModFolderName(mod)) {
        out.error = tr("the mod's name is 1 to 48 characters of a-z, 0-9, - and _");
        return "";
    }
    if (!validNewStageName(name)) {
        out.error = tr("the stage's name is 1 to 48 characters of a-z, 0-9, - and _, and not \"s\" and three digits (that is an original stage)");
        return "";
    }
    if (modsDir.empty()) {
        out.error = tr("there is no mods folder");
        return "";
    }
    std::string dir = modsDir + "/" + mod + "/stages/" + name;
    if (!createMod) {
        std::string known = stageFolder(mod, name); // empty: the mod is not in the report
        if (known.empty()) {
            out.error = trf("there is no mod named %s", mod.c_str());
            return "";
        }
        dir = known;
    }
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) {
        out.error = trf("%s:%s already exists; pick another name", mod.c_str(), name.c_str());
        return "";
    }
    return dir;
}

// Writes the new stage into its folder (the mod is made first when createMod); `notes` come back in out.dropped. Frees `stage`.
bool writeNewStage(CoreStage &stage, const std::string &mod, bool createMod, const std::string &modsDir, const std::string &dir, CopyResult &out) {
    if (createMod && !makeMod(modsDir, mod, out.error)) {
        coreStageFree(&stage);
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        coreStageFree(&stage);
        out.error = trf("could not make the folder %s", dir.c_str());
        return false;
    }
    char saveErr[256] = "";
    bool saved = coreStageSave(&stage, dir.c_str(), saveErr, sizeof saveErr) == 0;
    if (saved) {
        const ExtJson *notes = extJsonGet(&stage.other, "notes");
        for (int i = 0; notes != nullptr && i < notes->n; i++)
            if (notes->v[i].str != nullptr) out.dropped.push_back(notes->v[i].str);
    } else {
        out.error = trf("could not save the stage: %s", saveErr);
    }
    coreStageFree(&stage);
    out.dir = dir;
    return saved;
}

} // namespace

const BlankGroundChoice kBlankGrounds[] = {
    // squares of Central Park's background (stage 330), the ones the training-field example paints with (tools/make_stages.py WINDOWS)
    {TR_NOOP("Grass"), {330, 402, 768, 32, 32}},
    {TR_NOOP("Dark grass"), {330, 348, 318, 32, 32}},
    {TR_NOOP("Sandy dirt"), {330, 432, 376, 64, 64}},
    {TR_NOOP("Packed earth"), {330, 740, 352, 32, 32}},
    {TR_NOOP("None (black)"), {0, 0, 0, 0, 0}},
};
const int kBlankGroundCount = static_cast<int>(sizeof kBlankGrounds / sizeof kBlankGrounds[0]);

bool copyOriginalAsNew(const StageView &original, const std::string &mod, bool createMod, const std::string &name, const std::string &modsDir, CopyResult &out) {
    out = CopyResult();
    out.mod = mod;
    out.name = name;
    if (!original.readOnly || coreStageOriginalNumber(&original.stage) == 0) {
        out.error = tr("only an original stage of the game can be copied");
        return false;
    }
    std::string dir = newStageFolder(mod, createMod, name, modsDir, out);
    if (dir.empty()) return false;
    CoreStage copy;
    char why[256] = "";
    if (coreStageCopyOriginal(&original.stage, mod.c_str(), gCharacterOk, &copy, why, sizeof why) != 0) {
        out.error = trf("the stage could not be converted: %s", why);
        return false;
    }
    return writeNewStage(copy, mod, createMod, modsDir, dir, out);
}

bool createBlankStage(const std::string &mod, bool createMod, const std::string &name, int tilesW, int tilesH, int ground, const std::string &modsDir, CopyResult &out) {
    out = CopyResult();
    out.mod = mod;
    out.name = name;
    std::string dir = newStageFolder(mod, createMod, name, modsDir, out);
    if (dir.empty()) return false;
    const CoreBlankGround *g = ground >= 0 && ground < kBlankGroundCount && kBlankGrounds[ground].ground.stage > 0 ? &kBlankGrounds[ground].ground : nullptr;
    CoreStage stage;
    char why[256] = "";
    if (coreStageNewBlank(tilesW, tilesH, g, &stage, why, sizeof why) != 0) {
        out.error = trf("the stage could not be made: %s", why);
        return false;
    }
    return writeNewStage(stage, mod, createMod, modsDir, dir, out);
}

bool createPatchOfOriginal(const StageView &original, const std::string &mod, bool createMod, const std::string &modsDir, CopyResult &out) {
    out = CopyResult();
    out.mod = mod;
    out.name = original.name;
    if (!original.readOnly || coreStageOriginalNumber(&original.stage) == 0) {
        out.error = tr("only an original stage of the game can be patched");
        return false;
    }
    if (!validModFolderName(mod)) {
        out.error = tr("the mod's name is 1 to 48 characters of a-z, 0-9, - and _");
        return false;
    }
    if (modsDir.empty()) {
        out.error = tr("there is no mods folder");
        return false;
    }
    std::string dir = modsDir + "/" + mod + "/stages/" + original.name;
    if (!createMod) {
        const std::string known = stageFolder(mod, original.name); // empty: the mod is not in the report
        if (known.empty()) {
            out.error = trf("there is no mod named %s", mod.c_str());
            return false;
        }
        dir = known;
    }
    out.dir = dir;
    std::error_code ec;
    if (std::filesystem::exists(dir + "/" + CORE_STAGE_FILE, ec)) { // the mod already patches this stage: that patch is the one to open
        out.existed = true;
        return true;
    }
    if (createMod && !makeMod(modsDir, mod, out.error)) return false;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        out.error = trf("could not make the folder %s", dir.c_str());
        return false;
    }
    std::FILE *f = std::fopen((dir + "/" + CORE_STAGE_FILE).c_str(), "wb");
    const char text[] = "{\n  \"format\": \"stage-patch-v1\"\n}\n";
    if (f == nullptr || std::fwrite(text, 1, sizeof text - 1, f) != sizeof text - 1) {
        if (f != nullptr) std::fclose(f);
        out.error = trf("could not write %s", (dir + "/" + CORE_STAGE_FILE).c_str());
        return false;
    }
    std::fclose(f);
    return true;
}
