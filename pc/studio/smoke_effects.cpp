// The headless proof of the effects a mod brings; see smoke_effects.h.
#include "smoke_effects.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>

#include "effect_doc.h"
#include "effect_model_doc.h"
#include "effect_models.h"
#include "model_doc.h"
#include "model_techs.h"
#include "process_launch.h"
#include "records_model.h"
#include "studio.h"
#include "tech_edit.h"
#include "tech_script.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/png_write.h"
#include "../shim/digimon_ext.h"
#include "../shim/effect_model_mod.h"
#include "../shim/disc_picker.h"
#include "../shim/preview_args.h"
#include "../shim/script_json.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool runChild(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, int seconds, int &code, std::string &out, std::string &err) {
    ChildProcess child;
    std::string why;
    std::vector<std::pair<std::string, std::string>> e = {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}};
    bool level = false;
    for (const auto &kv : env) level = level || kv.first == "DW3_LOG";
    if (!level) e.push_back({"DW3_LOG", "mods"}); // the level the caller did not choose
    e.insert(e.end(), env.begin(), env.end());
    if (!child.start(args, e, why)) return fail(err, "the process did not start: " + why);
    const auto t0 = std::chrono::steady_clock::now();
    while (child.poll(out)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(seconds)) {
            child.cancel();
            return fail(err, "the process did not finish in " + std::to_string(seconds) + " s");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    code = child.exitCode();
    return true;
}

// A picture authored here (never the game's): a disc of `r` pixels whose colour goes from `a` to `b` across 40 steps (more colours than a frame may keep, so the import reduces
// it) with a soft transparent edge; an indexed PNG of 8 bits with tRNS, which is what the Studio's own reader turns into RGBA.
std::string makePng(const std::string &path, int size, const unsigned char a[3], const unsigned char b[3]) {
    std::vector<unsigned char> px(static_cast<size_t>(size) * size), rgb(41 * 3), alpha(41, 255);
    for (int k = 0; k < 40; k++)
        for (int c = 0; c < 3; c++) rgb[static_cast<size_t>(k + 1) * 3 + c] = static_cast<unsigned char>(a[c] + (b[c] - a[c]) * k / 39);
    alpha[0] = 0; // palette entry 0 is transparent
    const double c0 = (size - 1) / 2.0, r = size / 2.0 - 1;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const double d = std::hypot(x - c0, y - c0);
            px[static_cast<size_t>(y) * size + x] = d > r ? 0 : static_cast<unsigned char>(1 + std::min(39.0, d / r * 39.0));
        }
    unsigned char *png = nullptr;
    size_t len = 0;
    if (pngWriteIndexed(px.data(), size, size, 8, rgb.data(), 41, alpha.data(), 1, &png, &len) != 0) return "the PNG could not be written";
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    std::string why;
    const bool ok = recordWriteWholeFile(path, std::string(reinterpret_cast<char *>(png), len), why);
    std::free(png);
    return ok ? std::string() : why;
}

// A tiny glTF authored here: a cube of 8 vertices skinned to one joint that turns once about the vertical axis in a second ("spin"), with its .bin and a 2-colour PNG. The model the effect
// model import path takes (a glTF 2.0 file with a separate .bin and PNG).
std::string makeRingGltf(const std::string &dir) {
    std::vector<unsigned char> bin;
    auto f32 = [&](float v) {
        unsigned char b[4];
        std::memcpy(b, &v, 4);
        bin.insert(bin.end(), b, b + 4);
    };
    auto u16 = [&](int v) {
        bin.push_back(static_cast<unsigned char>(v & 255));
        bin.push_back(static_cast<unsigned char>(v >> 8));
    };
    auto view = [&](size_t &start) {
        while (bin.size() % 4 != 0) bin.push_back(0);
        start = bin.size();
    };
    size_t o[9];
    view(o[0]);
    for (int k = 0; k < 16; k++) f32(k % 5 == 0 ? 1.f : 0.f); // the inverse bind matrix: identity
    view(o[1]);
    for (int v = 0; v < 8; v++) f32((v & 1) ? 0.5f : -0.5f), f32((v & 2) ? 0.5f : -0.5f), f32((v & 4) ? 0.5f : -0.5f);
    view(o[2]);
    for (int v = 0; v < 8; v++) f32((v & 1) ? 0.577f : -0.577f), f32((v & 2) ? 0.577f : -0.577f), f32((v & 4) ? 0.577f : -0.577f);
    view(o[3]);
    for (int v = 0; v < 8; v++) f32((v & 1) ? 1.f : 0.f), f32((v & 2) ? 1.f : 0.f);
    view(o[4]);
    for (int v = 0; v < 8; v++) bin.insert(bin.end(), {0, 0, 0, 0});
    view(o[5]);
    for (int v = 0; v < 8; v++) f32(1.f), f32(0.f), f32(0.f), f32(0.f);
    view(o[6]);
    static const int tri[36] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
    for (int i : tri) u16(i);
    view(o[7]);
    for (int k = 0; k < 5; k++) f32(static_cast<float>(k) * 0.25f);
    view(o[8]);
    for (int k = 0; k < 5; k++) {
        const double a = k * 3.14159265358979 / 2;
        f32(0.f), f32(static_cast<float>(std::sin(a / 2))), f32(0.f), f32(static_cast<float>(std::cos(a / 2)));
    }
    const size_t total = bin.size();
    char js[4000];
    std::snprintf(js, sizeof js,
                  "{\"asset\": {\"version\": \"2.0\"}, \"scene\": 0, \"scenes\": [{\"nodes\": [0, 2]}],"
                  " \"nodes\": [{\"name\": \"Armature\", \"children\": [1]}, {\"name\": \"root\", \"translation\": [0, 0, 0]}, {\"name\": \"mesh\", \"mesh\": 0, \"skin\": 0}],"
                  " \"skins\": [{\"inverseBindMatrices\": 0, \"skeleton\": 1, \"joints\": [1]}],"
                  " \"meshes\": [{\"name\": \"cube\", \"primitives\": [{\"attributes\": {\"POSITION\": 1, \"NORMAL\": 2, \"TEXCOORD_0\": 3, \"JOINTS_0\": 4, \"WEIGHTS_0\": 5}, \"indices\": 6, \"material\": 0, \"mode\": 4}]}],"
                  " \"materials\": [{\"name\": \"m\", \"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0}, \"metallicFactor\": 0.0}}],"
                  " \"textures\": [{\"source\": 0}], \"images\": [{\"uri\": \"ring.png\"}], \"buffers\": [{\"byteLength\": %zu, \"uri\": \"ring.bin\"}],"
                  " \"bufferViews\": [{\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 64}, {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 96, \"target\": 34962}, {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 96, \"target\": 34962},"
                  " {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 64, \"target\": 34962}, {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 32, \"target\": 34962}, {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 128, \"target\": 34962},"
                  " {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 72, \"target\": 34963}, {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 20}, {\"buffer\": 0, \"byteOffset\": %zu, \"byteLength\": 80}],"
                  " \"accessors\": [{\"bufferView\": 0, \"componentType\": 5126, \"count\": 1, \"type\": \"MAT4\"}, {\"bufferView\": 1, \"componentType\": 5126, \"count\": 8, \"type\": \"VEC3\", \"min\": [-0.5, -0.5, -0.5], \"max\": [0.5, 0.5, 0.5]},"
                  " {\"bufferView\": 2, \"componentType\": 5126, \"count\": 8, \"type\": \"VEC3\"}, {\"bufferView\": 3, \"componentType\": 5126, \"count\": 8, \"type\": \"VEC2\"}, {\"bufferView\": 4, \"componentType\": 5121, \"count\": 8, \"type\": \"VEC4\"},"
                  " {\"bufferView\": 5, \"componentType\": 5126, \"count\": 8, \"type\": \"VEC4\"}, {\"bufferView\": 6, \"componentType\": 5123, \"count\": 36, \"type\": \"SCALAR\"}, {\"bufferView\": 7, \"componentType\": 5126, \"count\": 5, \"type\": \"SCALAR\", \"min\": [0.0], \"max\": [1.0]},"
                  " {\"bufferView\": 8, \"componentType\": 5126, \"count\": 5, \"type\": \"VEC4\"}],"
                  " \"animations\": [{\"name\": \"spin\", \"samplers\": [{\"input\": 7, \"output\": 8, \"interpolation\": \"LINEAR\"}], \"channels\": [{\"sampler\": 0, \"target\": {\"node\": 1, \"path\": \"rotation\"}}]}]}",
                  total, o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7], o[8]);
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string why;
    if (!recordWriteWholeFile(dir + "/ring.gltf", js, why) || !recordWriteWholeFile(dir + "/ring.bin", std::string(bin.begin(), bin.end()), why)) return why;
    unsigned char px[16 * 16], rgb[6] = {200, 200, 60, 60, 120, 255}, *png = nullptr;
    size_t len = 0;
    for (int i = 0; i < 256; i++) px[i] = static_cast<unsigned char>(((i % 16) / 4 + i / 64) % 2);
    if (pngWriteIndexed(px, 16, 16, 8, rgb, 2, nullptr, 0, &png, &len) != 0) return "the texture could not be written";
    const bool ok = recordWriteWholeFile(dir + "/ring.png", std::string(reinterpret_cast<char *>(png), len), why);
    std::free(png);
    return ok ? std::string() : why;
}

unsigned hashOf(const std::vector<uint8_t> &v) {
    unsigned h = 2166136261u;
    for (uint8_t c : v) h = (h ^ c) * 16777619u;
    return h;
}

} // namespace

bool runEffectsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    RecordDoc disc;
    if (!disc.hasDisc()) return fail(err, "this proof needs the disc as boot's first argument");
    const std::string mod = "betamon-pack", key = "betamon", dir = recordModDir(mod);
    if (dir.empty()) return fail(err, "the mod " + mod + " is not in the scratch folder");
    const std::string scratch = dir + "/../../..";
    std::string why, note;
    // 1. a new effect from three authored pictures (the first has 40 colours: the import reduces it to 15)
    sfxmLoad();
    EffectDoc fx;
    if (!fx.create(mod, "flash", why)) return fail(err, "creating the effect: " + why);
    static const unsigned char warm[3] = {255, 60, 0}, hot[3] = {255, 240, 120}, cool[3] = {0, 120, 255}, ice[3] = {200, 240, 255};
    const std::string src = scratch + "/effects-source";
    if (!(why = makePng(src + "/a.png", 32, warm, hot)).empty() || !(why = makePng(src + "/b.png", 24, hot, warm)).empty() || !(why = makePng(src + "/c.png", 40, cool, ice)).empty()) return fail(err, why);
    if (!fx.addFrame(src + "/a.png", 6, why, &note) || note.find("reduced from") == std::string::npos) return fail(err, "adding the first picture (a 40-colour one must be reduced): " + why + note);
    const std::string reduced = note;
    if (!fx.addFrame(src + "/b.png", 5, why) || !fx.addFrame(src + "/c.png", 7, why)) return fail(err, "adding the pictures: " + why);
    fx.setOffset(1, 10, -8);
    fx.setScale(1, 200, 150);
    fx.setBlend(2, 1); // add
    SfxFx *view = nullptr;
    view = fx.preview(why);
    if (view == nullptr || sfxTicks(view) != 18 || sfxSheetFrames(view) != 3) return fail(err, "the preview of the unsaved effect: " + why);
    std::vector<uint8_t> rgba(320 * 240 * 4);
    std::vector<unsigned> drawn;
    for (int tick : {0, 7, 15}) {
        drawn.push_back(static_cast<unsigned>(sfxRender(view, tick, 320, 240, 160, 120, rgba.data())));
        if (drawn.back() == 0) return fail(err, "the preview draws nothing at tick " + std::to_string(tick));
    }
    const unsigned hashFlash = hashOf(rgba);
    if (!fx.save(why)) return fail(err, "saving the effect: " + why);
    const int flashId = sfxmIdOfName((mod + ":flash").c_str());
    if (flashId < SFXM_FIRST_ID || fx.runtimeId() != flashId || !fs::exists(dir + "/effects/flash/effect.json")) return fail(err, "the saved effect has no id in the registry");
    std::printf("effects: %s:flash made from 3 authored pictures (%s), 18 ticks, drawn at ticks 0, 7 and 15 as %u, %u and %u pixels (hash of the last %08x), saved; the game runs it as effect %d\n", mod.c_str(), reduced.c_str(), drawn[0], drawn[1], drawn[2], hashFlash, flashId);
    // undo and redo of the edits
    {
        EffectDoc again;
        if (!again.open(mod, "flash", why) || again.spec().nframes != 3 || again.spec().frames[1].scaleX != 200 || again.spec().frames[2].blend != 1) return fail(err, "the saved effect does not read back: " + why);
        again.setTicks(0, 20);
        again.undo();
        if (again.spec().frames[0].ticks != 6 || !again.canRedo()) return fail(err, "undo does not bring the frame back");
    }
    // 2. an effect of the game replaced (effect 2): the registry holds it under the game's id
    EffectDoc rep;
    if (!rep.create(mod, "hit-two", why) || !rep.addFrame(src + "/c.png", 9, why)) return fail(err, "making the replacement: " + why);
    rep.setReplaces(2);
    if (!rep.save(why)) return fail(err, "saving the replacement: " + why);
    if (sfxmFind(2) == nullptr || sfxmFind(2)->built.ticks != 9 || sfxmNameOfId(2) != nullptr) return fail(err, "the replacement of effect 2 is not in the registry");
    // 3. the script uses both: a copy of the technique's script, the new effect added at tick 50 by the timeline's operation, by name in the file
    TechReport trep;
    if (!modelTechniques(mod, key, b.content, trep) || trep.rows.empty()) return fail(err, "betamon's techniques did not come: " + trep.why);
    const TechRow *pick = nullptr;
    for (const TechRow &r : trep.rows)
        if (pick == nullptr && r.script >= 0 && r.effectsHas == 1 && r.scriptFile.empty()) pick = &r;
    if (pick == nullptr) return fail(err, "betamon has no technique whose script an archive plays");
    const TechRow row = *pick;
    TechScript before;
    if (!techScriptDecode(row, !trep.partner, nullptr, before)) return fail(err, "the script does not decode: " + before.why);
    const std::string path = dir + "/digimon/" + key + "/" + scriptFileName(row.script);
    int height = 0, distance = 0;
    scriptFormPlace(mod, key, trep.effectsFighter, height, distance);
    if (!scriptCopyFromOriginal(before.fighter, before.slot, trep.partner, height, distance, path, why)) return fail(err, "copying the script: " + why);
    {
        RecordDoc d;
        if (!d.open(mod, ContentType::Digimon, mod + ":" + key, &b.content, why) || !d.setScriptEntry(row.script, "{\"file\": \"" + scriptFileName(row.script) + "\"}", why) || !d.save(why)) return fail(err, "naming the script: " + why);
        d.close();
    }
    sfxmInstallNames();
    ScriptDoc sd;
    if (!sd.openFile(path, why)) return fail(err, "opening the copy: " + why);
    EffectiveModel eff;
    modelEffective(mod, dir, key, trep.partner, eff);
    const ScriptEnv env = scriptEnvOf(eff, trep.partner);
    std::vector<unsigned char> bytes;
    TechScript t;
    if (!sd.bytes(bytes, why) || !techScriptDecodeBytes(row, !trep.partner, nullptr, bytes.data(), bytes.size(), t)) return fail(err, "the copy does not decode");
    std::vector<int> starts;
    for (const ScriptCmd &c : t.cmds) starts.push_back(c.start);
    int at = -1, loadAt = -1;
    // a script loads an effect's picture before it starts it (the page the pictures go to is shared, so right before): "load_effect", then "effect" at the screen's centre
    if (!sd.insertAtTick(scriptDefByName("load_effect"), 50, starts, loadAt, why)) return fail(err, "adding the load row at tick 50: " + why);
    sd.setValue(loadAt, 0, flashId);
    if (!sd.bytes(bytes, why) || !techScriptDecodeBytes(row, !trep.partner, nullptr, bytes.data(), bytes.size(), t)) return fail(err, "the script with the load row does not decode");
    starts.clear();
    for (const ScriptCmd &c : t.cmds) starts.push_back(c.start);
    if (!sd.insertAtTick(scriptDefByName("effect"), 50, starts, at, why) || at != loadAt + 1) return fail(err, "adding the effect row at tick 50 after its load: " + why);
    sd.setValue(at, 0, flashId);
    sd.setValue(at, 3, 32767); // z 32767: a position on the screen, as the game's own flashes have
    int bad = -2;
    if (!sd.check(env, bad, why)) return fail(err, "the script with the mod's effect is refused: row " + std::to_string(bad + 1) + ": " + why);
    if (!sd.save(env, why)) return fail(err, "saving the script: " + why);
    const std::string file = recordReadFile(path);
    if (file.find("\"effect\": \"" + mod + ":flash\"") == std::string::npos || file.find("\"effect\": 2,") == std::string::npos) return fail(err, "the script file does not name the mod's effect (and the replaced one by its number): " + file.substr(0, 400));
    // 3b. a 3D effect model from the glTF authored above: the import path of the Digimon models, a "load_effect_model" and an "effect_model" row naming it
    if (!(why = makeRingGltf(src + "/ring")).empty()) return fail(err, "authoring the glTF: " + why);
    int ringId = -1;
    if (!effectModelImport(mod, "ring", src + "/ring/ring.gltf", 600, ringId, why)) return fail(err, "importing the effect model: " + why);
    if (ringId < EMOD_FIRST_ID || emodNameOfId(ringId) == nullptr || !fs::exists(dir + "/effect-models/ring/model.json")) return fail(err, "the imported effect model is not in the registry");
    EffectModelInfo *ring = effectModelInfo(ringId);
    if (!ring->ok || ring->ticks <= 0) return fail(err, "the Studio cannot load the imported effect model: " + ring->why);
    if (ring->ticks >= kEffectModelForever) return fail(err, "the imported effect model's motion loops: the effect would never end");
    std::printf("effects: effect model %s:ring imported from an authored glTF, ready as %d, its motion lasts %d ticks and ends, loads in the Studio\n", mod.c_str(), ringId, ring->ticks);
    int loadModelAt = -1, modelAt = -1;
    if (!sd.bytes(bytes, why) || !techScriptDecodeBytes(row, !trep.partner, nullptr, bytes.data(), bytes.size(), t)) return fail(err, "the script does not decode");
    starts.clear();
    for (const ScriptCmd &c : t.cmds) starts.push_back(c.start);
    if (!sd.insertAtTick(scriptDefByName("load_effect_model"), 100, starts, loadModelAt, why)) return fail(err, "adding the effect model's load row: " + why);
    sd.setValue(loadModelAt, 0, ringId);
    if (!sd.bytes(bytes, why) || !techScriptDecodeBytes(row, !trep.partner, nullptr, bytes.data(), bytes.size(), t)) return fail(err, "the script does not decode");
    starts.clear();
    for (const ScriptCmd &c : t.cmds) starts.push_back(c.start);
    if (!sd.insertAtTick(scriptDefByName("effect_model"), 100, starts, modelAt, why)) return fail(err, "adding the effect model's row: " + why);
    sd.setValue(modelAt, 0, ringId);
    if (!sd.check(env, bad, why)) return fail(err, "the script with the mod's effect model is refused: row " + std::to_string(bad + 1) + ": " + why);
    if (!sd.save(env, why)) return fail(err, "saving the script with the effect model: " + why);
    const std::string file2 = recordReadFile(path);
    if (file2.find("\"model\": \"" + mod + ":ring\"") == std::string::npos) return fail(err, "the script file does not name the mod's effect model: " + file2.substr(0, 600));
    ScriptDoc back2;
    if (!back2.openFile(path, why) || back2.rows()[static_cast<size_t>(modelAt)].v[0] != ringId) return fail(err, "the script file does not read back to the effect model's id");
    std::printf("effects: the script loads and starts %s:ring (rows %d and %d, tick 100), written by name and read back as id %d\n", mod.c_str(), loadModelAt + 1, modelAt + 1, ringId);
    // a number outside what any effect has is refused, and the same file read back gives the same ids
    ScriptDoc back;
    if (!back.openFile(path, why) || back.rows()[static_cast<size_t>(at)].v[0] != flashId) return fail(err, "the script file does not read back to the effect's id");
    back.setValue(at, 0, 2999);
    if (back.check(env, bad, why) || bad != at) return fail(err, "an effect id nobody has is not refused");
    std::printf("effects: the script loads %s at row %d and starts it at row %d, tick 50 (written by name, read back as id %d); effect 2 is the mod's replacement and stays a number\n", (mod + ":flash").c_str(), loadAt + 1, at + 1, flashId);
    // 4. the game: --validate-mod accepts the mod, and the battle test plays the technique with both effects started from the mod
    char bin[1024] = "";
    if (dpToolDisc(studioDiscArg(), bin, sizeof bin) == 0) return fail(err, "this proof needs the disc as boot's first argument");
    const std::string exe = currentExecutable();
    int code = -1;
    std::string out;
    if (!runChild({exe, bin, "--validate-mod", mod}, {}, 180, code, out, err)) return false;
    if (code != 0 || out.find("rejected") != std::string::npos) return fail(err, "--validate-mod does not accept the mod: " + out.substr(0, 1500));
    std::printf("effects: --validate-mod exits %d with no rejection\n", code);
    std::vector<std::pair<std::string, std::string>> envv;
    char names[6][32], values[6][96];
    const std::string fighter = mod + ":" + key;
    const int n = previewEnv(fighter.c_str(), -1, row.ref.c_str(), 0, nullptr, names, values, 6);
    for (int i = 0; i < n; i++) envv.push_back({names[i], values[i]});
    envv.push_back({"DW3_SETTINGS", scratch + "/effects-settings.ini"});
    envv.push_back({"DW3_LOG", "trace"});
    envv.push_back({"DW3_LOG_CHANNELS", "sprite-fx,effect-models"});
    out.clear();
    if (!runChild({exe, bin, "420", scratch + "/effects-frame.png", "0", "", "200", "--preview-technique"}, envv, 300, code, out, err)) return false;
    recordWriteWholeFile(scratch + "/effects-child.log", out, why); // what the game printed, for whoever reads a failure
    if (code != 0) return fail(err, "the game's battle test did not run the technique to the end: exit " + std::to_string(code) + " (its output: " + scratch + "/effects-child.log)");
    const std::string a = "started sprite effect " + std::to_string(flashId) + " from a mod", c = "started sprite effect 2 from a mod", m = "started effect model " + std::to_string(ringId) + " from a mod";
    if (out.find(a) == std::string::npos) return fail(err, "the battle did not start the mod's effect (" + a + "); its output is " + scratch + "/effects-child.log");
    if (out.find(c) == std::string::npos) return fail(err, "the battle did not start the replacement of effect 2; its output is " + scratch + "/effects-child.log");
    if (out.find(m) == std::string::npos) return fail(err, "the battle did not start the mod's effect model; its output is " + scratch + "/effects-child.log");
    std::printf("effects: --preview-technique on %s ran 420 frames, exit %d: the battle started the new effect %d, the game's effect 2 and the effect model %d from the mod's files\n", row.ref.c_str(), code, flashId, ringId);
    std::printf("studio: effects ok\n");
    return true;
}
