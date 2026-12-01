// The headless proof of authoring a technique script; see smoke_script_edit.h.
#include "smoke_script_edit.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <thread>

#include "model_doc.h"
#include "model_techs.h"
#include "process_launch.h"
#include "records_model.h"
#include "studio.h"
#include "model_scene.h"
#include "tech_edit.h"
#include "tech_fit.h"
#include "tech_player.h"
#include "tech_script.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/digimon_ext.h"
#include "../shim/disc_picker.h"
#include "../shim/preview_args.h"
#include "../shim/script_json.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// The timeline's edits (W37f): a command dragged in time or added at a tick. The waits change so every other command keeps its tick and the length stays; the bytes round trip; undo
// brings the script back.
bool timelineEdits(ScriptDoc &sd, const TechRow &row, bool enemy, std::string &err) {
    auto decode = [&](TechScript &out) {
        std::vector<unsigned char> b;
        std::string w;
        return sd.bytes(b, w) && techScriptDecodeBytes(row, enemy, nullptr, b.data(), b.size(), out) && out.cmds.size() == sd.rows().size();
    };
    // what every command that is not a wait does, and when
    auto others = [&](const TechScript &t, int skip) {
        std::vector<std::string> v;
        const int waitDef = scriptDefByName("wait");
        for (size_t i = 0; i < sd.rows().size(); i++) {
            if (static_cast<int>(i) == skip || sd.rows()[i].def == waitDef) continue;
            std::string line = std::to_string(sd.rows()[i].def) + "@" + std::to_string(t.cmds[i].start) + ":";
            for (int k = 0; k < SCRIPT_ROW_VALS; k++) line += std::to_string(sd.rows()[i].v[k]) + ",";
            v.push_back(line);
        }
        std::sort(v.begin(), v.end());
        return v;
    };
    TechScript t0;
    if (!decode(t0)) return fail(err, "timeline: the script does not decode row for row");
    std::vector<unsigned char> bytes0;
    std::string why;
    sd.bytes(bytes0, why);
    const int effectDef = scriptDefByName("effect");
    int pick = -1;
    for (size_t i = 0; i < sd.rows().size() && pick < 0; i++)
        if (sd.rows()[i].def == effectDef && t0.cmds[i].start > 40) pick = static_cast<int>(i);
    if (pick < 0) return fail(err, "timeline: the script has no sprite effect to drag");
    const int from = t0.cmds[static_cast<size_t>(pick)].start, to = from - 17;
    auto starts = [&](const TechScript &t) {
        std::vector<int> v;
        for (const ScriptCmd &c : t.cmds) v.push_back(c.start);
        return v;
    };
    // drag the effect 17 ticks earlier
    int at = -1;
    const std::vector<std::string> before = others(t0, pick);
    if (!sd.moveToTick(pick, to, starts(t0), at, why)) return fail(err, "timeline: the drag was refused: " + why);
    TechScript t1;
    if (!decode(t1) || t1.cmds[static_cast<size_t>(at)].start != to) return fail(err, "timeline: the dragged command does not run at tick " + std::to_string(to));
    if (t1.total != t0.total || t1.endTick != t0.endTick) return fail(err, "timeline: the drag changed the script's length");
    if (others(t1, at) != before) return fail(err, "timeline: the drag changed when another command runs");
    std::vector<unsigned char> b1;
    ScriptRows rt{};
    if (!sd.bytes(b1, why) || scriptRowsFromBytes(b1.data(), b1.size(), &rt, nullptr, 0) != 0) return fail(err, "timeline: the dragged script does not round trip: " + why);
    scriptRowsFree(&rt);
    // and later, past where it was
    const int later = from + 23;
    if (!sd.moveToTick(at, later, starts(t1), at, why)) return fail(err, "timeline: the drag later was refused: " + why);
    TechScript t2;
    if (!decode(t2) || t2.cmds[static_cast<size_t>(at)].start != later || t2.total != t0.total || others(t2, at) != before) return fail(err, "timeline: a drag later does not keep the other commands and the length");
    // a command that waits does not move
    int waiting = -1;
    for (size_t i = 0; i + 1 < sd.rows().size() && waiting < 0; i++)
        if (t2.cmds[i + 1].start != t2.cmds[i].start && sd.rows()[i].def != scriptDefByName("wait")) waiting = static_cast<int>(i);
    int dummy = 0;
    if (waiting >= 0 && sd.moveToTick(waiting, 0, starts(t2), dummy, why)) return fail(err, "timeline: a command that waits was moved");
    // one undo per drag
    sd.undo();
    sd.undo();
    std::vector<unsigned char> b3;
    if (!sd.bytes(b3, why) || b3 != bytes0) return fail(err, "timeline: two undos do not bring the script back");
    // a command added at a tick (a sound at tick 50): it runs there and nothing else moves
    TechScript t3;
    if (!decode(t3)) return fail(err, "timeline: decode after the undo");
    const std::vector<std::string> before3 = others(t3, -1);
    const int soundDef = scriptDefByName("sound"), rowsBefore = static_cast<int>(sd.rows().size());
    if (!sd.insertAtTick(soundDef, 50, starts(t3), at, why)) return fail(err, "timeline: adding a command at tick 50 was refused: " + why);
    TechScript t4;
    if (!decode(t4) || static_cast<int>(sd.rows().size()) < rowsBefore + 1 || t4.cmds[static_cast<size_t>(at)].start != 50 || t4.total != t3.total) return fail(err, "timeline: the added command does not run at tick 50, or the length changed");
    std::vector<std::string> after4 = others(t4, at);
    if (after4 != before3) return fail(err, "timeline: adding a command moved another");
    sd.undo();
    if (!sd.bytes(b3, why) || b3 != bytes0) return fail(err, "timeline: undo of the add does not bring the script back");
    std::printf("timeline: the sprite effect at tick %d dragged to %d and to %d (waits split and merged, every other command at its tick, length %d ticks, the bytes round trip), a command that waits refuses to move, a sound added at tick 50, undo brings every step back\n", from, to, later, t0.total);
    return true;
}

// 1. the byte round trip of every original script: bytes -> rows -> bytes, and through the JSON file
bool roundTripEverything(std::string &err) {
    int scripts = 0, json = 0;
    size_t bytesTotal = 0, jsonTotal = 0;
    for (int f = 1; f < 471; f++) {
        for (int slot = 0; slot < 18; slot++) {
            size_t len = 0;
            char why[240] = "";
            unsigned char *bytes = digimonExtEffectsScript(f, slot, &len, why, sizeof why);
            if (bytes == nullptr) {
                if (std::string(why) == "no such fighter" || (why[0] != '\0' && slot == 0)) break;
                continue;
            }
            const std::string name = "fighter " + std::to_string(f) + " slot " + std::to_string(slot);
            ScriptRows rows;
            if (scriptRowsFromBytes(bytes, len, &rows, why, sizeof why) != 0) {
                std::free(bytes);
                return fail(err, name + " has no row form: " + why);
            }
            unsigned char *out = nullptr;
            size_t outLen = 0;
            int bad = -1;
            if (scriptRowsCheck(&rows, nullptr, &bad, why, sizeof why) != 0) {
                std::free(bytes);
                scriptRowsFree(&rows);
                return fail(err, name + " has a row the interpreter's ranges refuse: " + why);
            }
            bool same = scriptRowsToBytes(&rows, &out, &outLen, why, sizeof why) == 0 && outLen == len && std::memcmp(out, bytes, len) == 0;
            std::free(out);
            char *text = nullptr;
            size_t textLen = 0;
            ScriptRows again;
            if (same && scriptRowsToJson(&rows, &text, &textLen) == 0 && scriptRowsFromJson(reinterpret_cast<const unsigned char *>(text), textLen, &again, why, sizeof why) == 0) {
                unsigned char *out2 = nullptr;
                size_t out2Len = 0;
                same = scriptRowsToBytes(&again, &out2, &out2Len, why, sizeof why) == 0 && out2Len == len && std::memcmp(out2, bytes, len) == 0;
                std::free(out2);
                scriptRowsFree(&again);
                json++;
                jsonTotal += textLen;
            } else if (same) {
                same = false;
                std::snprintf(why, sizeof why, "the JSON does not read back");
            }
            std::free(text);
            std::free(bytes);
            scriptRowsFree(&rows);
            if (!same) return fail(err, name + " does not come back identical: " + why);
            scripts++;
            bytesTotal += len;
        }
    }
    std::printf("script edit: %d original scripts (%zu bytes) round-trip bytes -> rows -> JSON (%zu bytes) -> rows -> bytes identically\n", scripts, bytesTotal, jsonTotal);
    if (scripts < 2000 || json != scripts) return fail(err, "fewer original scripts than the disc has were read (this proof needs the disc as boot's first argument)");
    return true;
}

// Runs a command with the headless environment; its exit code and output.
bool runChild(const std::vector<std::string> &args, const std::vector<std::pair<std::string, std::string>> &env, int seconds, int &code, std::string &out, std::string &err) {
    ChildProcess child;
    std::string why;
    std::vector<std::pair<std::string, std::string>> e = {{"SDL_VIDEODRIVER", "offscreen"}, {"SDL_AUDIODRIVER", "dummy"}, {"ALSOFT_DRIVERS", "null"}, {"DW3_LOG", "mods"}};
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

unsigned fnv32(const std::vector<unsigned char> &b) {
    unsigned h = 2166136261u;
    for (unsigned char c : b) h = (h ^ c) * 16777619u;
    return h;
}

char hex[16];
const char *hex8(unsigned v) {
    std::snprintf(hex, sizeof hex, "%08x", v);
    return hex;
}

// 2. a mod Digimon copies an original script into its own folder, edits a row, saves, validates and the game serves the edited bytes; the edited technique plays.
bool editFlow(StageBrowser &b, std::string &err) {
    const std::string mod = "betamon-pack", key = "betamon", dir = recordModDir(mod);
    TechReport rep;
    if (!modelTechniques(mod, key, b.content, rep) || rep.rows.empty()) return fail(err, "betamon's techniques did not come: " + rep.why);
    const TechRow *pick = nullptr;
    for (const TechRow &r : rep.rows)
        if (pick == nullptr && r.script >= 0 && r.effectsHas == 1 && r.scriptFile.empty()) pick = &r;
    if (pick == nullptr) return fail(err, "betamon has no technique whose script an archive plays");
    const TechRow row = *pick;
    TechScript before;
    if (!techScriptDecode(row, !rep.partner, nullptr, before)) return fail(err, row.ref + " does not decode: " + before.why);
    // the copy: a file of the mod, and the form's "scripts" names it
    const std::string path = dir + "/digimon/" + key + "/" + scriptFileName(row.script);
    int height = 0, distance = 0;
    scriptFormPlace(mod, key, rep.effectsFighter, height, distance);
    std::string why;
    if (!scriptCopyFromOriginal(before.fighter, before.slot, rep.partner, height, distance, path, why)) return fail(err, "copying the original script: " + why);
    RecordDoc d;
    if (!d.open(mod, ContentType::Digimon, mod + ":" + key, &b.content, why)) return fail(err, "opening the form: " + why);
    if (!d.setScriptEntry(row.script, "{\"file\": \"" + scriptFileName(row.script) + "\"}", why) || !d.save(why)) return fail(err, "naming the script in the form: " + why);
    d.close();
    // the editor's document: the copy as the original has it, byte for byte
    ScriptDoc sd;
    if (!sd.openFile(path, why)) return fail(err, "opening the copy: " + why);
    std::vector<unsigned char> orig, edited;
    {
        size_t len = 0;
        char w[200] = "";
        unsigned char *bytes = digimonExtEffectsScript(before.fighter, before.slot, &len, w, sizeof w);
        if (bytes == nullptr) return fail(err, "the original script is gone");
        orig.assign(bytes, bytes + len);
        std::free(bytes);
    }
    std::vector<unsigned char> copy;
    if (!sd.bytes(copy, why)) return fail(err, "the copy does not encode: " + why);
    if ((recordDigimonKind(before.fighter) == 1) == rep.partner && copy != orig) return fail(err, "the copy of a script of the same side is not the original's bytes");
    EffectiveModel eff;
    modelEffective(mod, dir, key, rep.partner, eff);
    const ScriptEnv env = scriptEnvOf(eff, rep.partner);
    // an edit: the first wait grows by 7 ticks; a bad edit is refused row by row; undo and redo
    int wait = -1;
    const int waitDef = scriptDefByName("wait");
    for (size_t i = 0; i < sd.rows().size() && wait < 0; i++)
        if (sd.rows()[i].def == waitDef) wait = static_cast<int>(i);
    if (wait < 0) return fail(err, "the copied script has no wait row to edit");
    const int ticks = sd.rows()[static_cast<size_t>(wait)].v[0];
    sd.setValue(wait, 0, -4);
    int bad = -2;
    if (sd.check(env, bad, why) || bad != wait || why.find("negative") == std::string::npos) return fail(err, "a negative wait is not refused with its row: " + why);
    sd.undo();
    if (!sd.check(env, bad, why) || sd.rows()[static_cast<size_t>(wait)].v[0] != ticks || !sd.canRedo()) return fail(err, "undo does not bring the script back: " + why);
    sd.redo();
    sd.undo();
    sd.setValue(wait, 0, ticks + 7);
    const int moveDef = scriptDefByName("motion");
    const size_t rowsBefore = sd.rows().size();
    sd.insert(0, moveDef); // a motion row at the start: the idle (a model's own, slot 1 always has a motion)
    if (sd.rows().size() != rowsBefore + 1 || (sd.rows().back().def != scriptDefByName("end") && sd.rows().back().def != scriptDefByName("end_ff"))) return fail(err, "insert does not keep the closing command last");
    sd.erase(0);
    sd.moveRow(0, 1);
    sd.moveRow(1, -1);
    if (sd.rows().size() != rowsBefore) return fail(err, "erase did not bring the row count back");
    if (!sd.save(env, why)) return fail(err, "saving the edit: " + why);
    if (!sd.bytes(edited, why) || edited.size() != copy.size() || edited == copy) return fail(err, "the edit did not change the bytes");
    if (!timelineEdits(sd, row, !rep.partner, err)) return false;
    std::printf("script edit: %s (script %d) copied from fighter %d slot %d (%zu bytes, %zu rows), the wait at row %d edited %d -> %d, saved to %s\n", row.ref.c_str(), row.script, before.fighter, before.slot, copy.size(), rowsBefore, wait + 1, ticks,
                ticks + 7, path.c_str());
    // the Studio reads the edited script back through the Digimon's form, and its clock is 7 ticks longer
    TechReport rep2;
    if (!modelTechniques(mod, key, b.content, rep2)) return fail(err, "betamon's techniques did not come back");
    TechScript after;
    bool found = false;
    for (const TechRow &r : rep2.rows)
        if (r.ref == row.ref) {
            if (r.scriptFile != path || !r.overridden) return fail(err, "the technique does not name the mod's own script file");
            if (!techScriptDecode(r, !rep.partner, nullptr, after)) return fail(err, "the edited script does not decode: " + after.why);
            found = true;
        }
    TechScript copyDecoded;
    if (!found || !techScriptDecodeBytes(row, !rep.partner, nullptr, copy.data(), copy.size(), copyDecoded)) return fail(err, "the copy does not decode in memory");
    if (after.endTick != copyDecoded.endTick + 7) return fail(err, "the edited script is not 7 ticks longer (" + std::to_string(copyDecoded.endTick) + " -> " + std::to_string(after.endTick) + ")");
    std::printf("script edit: the edited script's clock: %d -> %d ticks; an in-memory decode (no save) of the same rows agrees\n", copyDecoded.endTick, after.endTick);
    // the game: --validate-mod finds no error, the loader serves the edited bytes, and the technique plays in the game's own battle test
    char bin[1024] = "";
    if (dpToolDisc(studioDiscArg(), bin, sizeof bin) == 0) return fail(err, "this proof needs the disc as boot's first argument");
    const std::string exe = currentExecutable();
    int code = -1;
    std::string out;
    if (!runChild({exe, bin, "--validate-mod", mod}, {}, 180, code, out, err)) return false;
    if (code != 0 || out.find("rejected") != std::string::npos) return fail(err, "--validate-mod does not accept the mod: " + out);
    std::printf("script edit: --validate-mod exits %d with no rejection\n", code);
    TechPlay play;
    if (!techPlayCommand(mod, key, rep2.rows.front(), exe, bin, play, why)) return fail(err, "the play command: " + why);
    const std::string scratch = dir + "/../../.."; // beside the scratch user folder: the game writes its frame and its settings there
    play.args = {exe, bin, "300", scratch + "/script-edit-frame.png", "0", "", "200", "--preview-technique"};
    play.env.clear();
    char names[6][32], values[6][96];
    const std::string fighter = mod + ":" + key;
    const int n = previewEnv(fighter.c_str(), -1, row.ref.c_str(), 0, nullptr, names, values, 6);
    for (int i = 0; i < n; i++) play.env.push_back({names[i], values[i]});
    play.env.push_back({"DW3_SETTINGS", scratch + "/script-edit-settings.ini"});
    out.clear();
    if (!runChild(play.args, play.env, 240, code, out, err)) return false;
    if (code != 0) return fail(err, "the game's battle test did not run the edited technique to the end: exit " + std::to_string(code));
    const std::string want = std::string("slot ") + std::to_string(row.script) + " is the mod's own script (" + std::to_string(edited.size()) + " bytes, hash " + hex8(fnv32(edited)) + ")";
    if (out.find(want) == std::string::npos) return fail(err, "the loader does not serve the edited bytes (wanted: " + want + "): " + out.substr(0, 1500));
    std::printf("script edit: --preview-technique on %s with the edited script ran 300 frames and exited %d; the loader served slot %d as %zu bytes, hash %s (the same as the edited rows)\n", row.ref.c_str(), code, row.script, edited.size(),
                hex8(fnv32(edited)));
    return true;
}

// 3. the playback's real models: the fighters every original script adds, the default target of both sides and a chosen target load, and a script plays against a chosen target.
bool playbackFlow(StageBrowser &b, std::string &err) {
    std::map<int, int> added; // fighter -> scripts that add it
    int scriptsWithAdd = 0, ownCameras = 0, rolled = 0, rollMax = 0;
    for (int f = 1; f < 471; f++) {
        for (int slot = 0; slot < 18; slot++) {
            TechScript s;
            if (!fighterScriptDecode(f, slot, nullptr, s)) continue;
            bool any = false;
            for (const ScriptCmd &c : s.cmds) {
                if (c.op == SCRIPT_MODEL && c.sub == 6 && c.id >= 1) {
                    added[c.id]++;
                    any = true;
                }
                if (c.op == SCRIPT_CAMERA && c.sub == 1) {
                    ownCameras++;
                    if (c.nargs > 14 && c.args[14] != 0) {
                        rolled++;
                        rollMax = std::max(rollMax, std::abs(c.args[14]));
                    }
                }
            }
            if (any) scriptsWithAdd++;
        }
    }
    int loaded = 0;
    std::string names;
    for (const auto &kv : added) {
        std::string why;
        if (!techPlayFighterModel(kv.first, &why)) return fail(err, "the model of fighter " + std::to_string(kv.first) + ", which " + std::to_string(kv.second) + " scripts add, does not load: " + why);
        loaded++;
        if (names.size() < 80) names += (names.empty() ? "" : ", ") + std::to_string(kv.first);
    }
    if (scriptsWithAdd == 0 || loaded != static_cast<int>(added.size())) return fail(err, "no script adds a model, or one of them does not load");
    for (const bool partnerSide : {true, false}) {
        const int stand = techPlayStandIn(partnerSide);
        if (stand < 0 || !techPlayFighterModel(stand)) return fail(err, std::string("the generic target of the ") + (partnerSide ? "partner" : "enemy") + " side has no model");
    }
    std::printf("script edit: playback models: %d original scripts add a fighter's model (%zu fighters: %s...), all load; the generic target (fighter %d on the enemy side, %d on the partner's) loads; %d own-view cameras, %d with a roll (largest %d degrees)\n",
                scriptsWithAdd, added.size(), names.c_str(), techPlayStandIn(false), techPlayStandIn(true), ownCameras, rolled, rollMax);
    // the edited technique plays against a chosen target (an original enemy) and against a Digimon of the mod
    const std::string mod = "betamon-pack", key = "betamon";
    TechReport rep;
    if (!modelTechniques(mod, key, b.content, rep)) return fail(err, "betamon's techniques did not come");
    const TechRow *own = nullptr;
    for (const TechRow &r : rep.rows)
        if (own == nullptr && !r.scriptFile.empty()) own = &r;
    if (own == nullptr) return fail(err, "betamon has no technique with its own script file");
    TechPlayHost h;
    h.row = *own;
    h.partner = rep.partner;
    h.cameraFighter = modelCameraFighter(recordModDir(mod), key);
    h.modDir = recordModDir(mod);
    h.key = key;
    if (!techScriptDecode(*own, !rep.partner, nullptr, h.script)) return fail(err, "the own script does not decode: " + h.script.why);
    const int target = techPlayStandIn(!rep.partner) == 1 ? 2 : 1;
    int chosen = -1;
    for (int id = 1; id < 471 && chosen < 0; id++)
        if (recordDigimonKind(id) == (rep.partner ? 2 : 1) && id != techPlayStandIn(!rep.partner) && techPlayFighterModel(id)) chosen = id;
    (void)target;
    if (chosen < 0) return fail(err, "no other original of the other side has a model");
    h.targetFighter = chosen;
    TechPlayData data;
    std::string why;
    if (!data.build(h, why) || data.standIn() != chosen) return fail(err, "the script does not play against fighter " + std::to_string(chosen) + ": " + why);
    std::printf("script edit: %s plays against original fighter %d (its model, camera table and place): %d ticks\n", own->ref.c_str(), chosen, data.play().n);
    const std::vector<FighterCaps> mods = techModFighters(mod);
    for (const FighterCaps &f : mods) {
        if (f.partner == rep.partner) continue;
        TechPlayHost m = h;
        m.targetFighter = -1;
        m.targetMod = mod;
        m.targetKey = f.ref.substr(f.ref.find(':') + 1);
        TechPlayData d2;
        if (!d2.build(m, why)) return fail(err, "the script does not play against " + f.ref + ": " + why);
        std::printf("script edit: ... and against the mod's %s: camera table of fighter %d\n", f.ref.c_str(), d2.standIn());
    }
    // an enemy casting against the mod's partner Digimon as its target: the effective model loads, and its place and camera donor are taken
    {
        TechPlayHost e = h;
        e.partner = false;
        e.cameraFighter = 4;
        e.modDir.clear();
        e.key.clear();
        e.targetFighter = -1;
        e.targetMod = mod;
        e.targetKey = key;
        TechPlayData d3;
        if (!techScriptDecode(*own, true, nullptr, e.script) || !d3.build(e, why)) return fail(err, "an enemy does not play against the mod's " + key + ": " + e.script.why + why);
        EffectiveModel eff;
        ModelScene scene;
        if (!modelEffective(mod, recordModDir(mod), key, true, eff) || !scene.load(eff.blob, why)) return fail(err, "the mod Digimon's effective model does not load as a target: " + eff.why + why);
        std::printf("script edit: an enemy casting against the mod's %s: its effective model loads (height %.0f), camera table of fighter %d, %d ticks\n", key.c_str(), scene.height(), d3.standIn(), d3.play().n);
    }
    techPlayFreeModels();
    return true;
}

} // namespace

bool runScriptEditTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    RecordDoc disc;
    if (!disc.hasDisc()) return fail(err, "this proof needs the disc as boot's first argument");
    if (!roundTripEverything(err)) return false;
    if (!editFlow(b, err)) return false;
    if (!playbackFlow(b, err)) return false;
    std::printf("studio: script edit ok\n");
    return true;
}
