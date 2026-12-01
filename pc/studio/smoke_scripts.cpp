// The headless proof of the technique scripts; see smoke_scripts.h.
#include "smoke_scripts.h"

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <vector>

#include "model_doc.h"
#include "model_techs.h"
#include "records_model.h"
#include "tech_script.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/digimon_ext.h"
#include "../shim/script_mirror.h"
#include "../shim/sprite_fx.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

void countCommand(void *ud, size_t, int, size_t) { ++*static_cast<int *>(ud); }

unsigned char *readDiscFile(void *, int file, size_t *len) { return digimonExtDiscFile(file, len); }

uint64_t fnv(uint64_t h, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

// W37b: every sprite effect of the game opens from the disc's files, lasts at least a tick, has its animations, and is drawn at the first, the middle and the last tick into
// a 320x240 canvas the size of the game's screen; a hash of all the pictures is printed (computed at run time from the disc, never stored).
bool spriteEffectsProof(std::string &err) {
    const SfxTables *t = sfxGameTables();
    if (t == nullptr) return fail(err, "the game's sprite effect tables are not there");
    const SfxIo io = {readDiscFile, nullptr};
    int ids[512];
    const int n = sfxEffectIds(t, ids, 512);
    constexpr int kW = 320, kH = 240;
    std::vector<uint8_t> rgba(static_cast<size_t>(kW) * kH * 4);
    uint64_t all = 14695981039346656037ull;
    int opened = 0, anims = 0, shown = 0, frames = 0, empty = 0, approx[5] = {0, 0, 0, 0, 0}, longest = 0, longestId = 0;
    for (int i = 0; i < n; i++) {
        SfxFx *fx = nullptr;
        char why[240];
        if (sfxOpen(t, &io, ids[i], &fx, why, sizeof why) != 0) return fail(err, "sprite effect " + std::to_string(ids[i]) + " does not open: " + why);
        opened++;
        const int ticks = sfxTicks(fx), na = sfxAnimCount(fx);
        if (ticks < 1 || na < 1 || na > 30) return fail(err, "sprite effect " + std::to_string(ids[i]) + " has " + std::to_string(ticks) + " ticks and " + std::to_string(na) + " animations");
        int sum = 0;
        for (int a = 0; a < na; a++) sum += sfxAnimTicks(fx, a);
        if (sum < ticks) return fail(err, "the animations of sprite effect " + std::to_string(ids[i]) + " do not add up to its length");
        anims += na;
        if (ticks > longest) {
            longest = ticks;
            longestId = ids[i];
        }
        int drew = 0;
        for (int tick : {0, ticks / 2, ticks - 1}) {
            drew += sfxRender(fx, tick, kW, kH, kW / 2, kH / 2, rgba.data());
            all = fnv(all, rgba.data(), rgba.size());
            frames++;
        }
        if (sfxRender(fx, ticks, kW, kH, kW / 2, kH / 2, rgba.data()) != 0) return fail(err, "sprite effect " + std::to_string(ids[i]) + " draws past its last tick");
        drew > 0 ? shown++ : empty++;
        for (int b = 0; b < 5; b++)
            if (sfxApprox(fx) & (1 << b)) approx[b]++;
        sfxClose(fx);
    }
    std::printf("scripts: %d sprite effects open, %d animations, %d pictures rendered (320x240 at the first, middle and last tick), %d draw something, %d draw nothing at those ticks; longest %d ticks (effect %d)\n", opened, anims, frames,
                shown, empty, longest, longestId);
    std::printf("scripts: sprite effects with approximations: order %d, blend %d, rotation %d, 8-bit parts %d, reads past an entry %d; hash of all pictures %016llx\n", approx[0], approx[1], approx[2], approx[3], approx[4],
                static_cast<unsigned long long>(all));
    if (opened == 0 || shown * 10 < opened * 8) return fail(err, "fewer than 80% of the sprite effects draw anything");
    return true;
}

} // namespace

bool runScriptsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    RecordDoc disc; // opens the disc the Studio was given for the loader (the fighters file the scripts are read through)
    if (!disc.hasDisc()) return fail(err, "this proof needs the disc as boot's first argument");
    // 1. every original fighter, every slot of its effects archive
    int noArchive = 0, fighters = 0, scripts = 0, commands = 0, approxScripts = 0, bad = 0, ownMotionOutside = 0, ownMotions = 0;
    std::map<int, int> perOp;
    int longest = 0, longestFighter = 0, longestSlot = 0;
    for (int f = 1; f < 471; f++) { // the original fighters (a new Digimon's id starts at 471)
        bool any = false;
        for (int slot = 0; slot < 18; slot++) {
            size_t len = 0;
            char why[200];
            unsigned char *bytes = digimonExtEffectsScript(f, slot, &len, why, sizeof why);
            if (bytes == nullptr) {
                if (std::string(why) == "no such fighter") break; // not a fighter of the game
                if (why[0] != '\0') { // a fighter without an archive of effects (a few have none): nothing to decode
                    noArchive++;
                    break;
                }
                continue; // an empty slot
            }
            any = true;
            TechScript s;
            if (!fighterScriptDecode(f, slot, nullptr, s)) {
                std::free(bytes);
                return fail(err, "fighter " + std::to_string(f) + " slot " + std::to_string(slot) + " does not decode: " + s.why);
            }
            int walked = 0;
            const int walkLen = scriptWalk(bytes, len, countCommand, &walked, nullptr, 0);
            std::free(bytes);
            if (walkLen != static_cast<int>(len) || walked != static_cast<int>(s.cmds.size())) {
                std::printf("scripts: fighter %d slot %d: %zu commands decoded, the walk has %d\n", f, slot, s.cmds.size(), walked);
                bad++;
            }
            if (s.cmds.empty() || s.cmds.back().op != SCRIPT_END) {
                std::printf("scripts: fighter %d slot %d does not end in a closing command\n", f, slot);
                bad++;
            }
            for (const ScriptCmd &c : s.cmds) {
                perOp[c.op]++;
                if (c.op < 0 || c.op > 11) bad++;
                if (c.op == SCRIPT_MODEL && c.sub == 0 && c.type == 0 && c.id >= 2 && slot >= 5 && slot <= 11) { // the motion slots the Studio measured per script
                    ownMotions++;
                    const std::vector<int> slots = motionSlotsOfScript(slot);
                    bool in = false;
                    for (int v : slots) in = in || v == c.id;
                    if (!in) ownMotionOutside++;
                }
            }
            if (s.approx != 0) approxScripts++;
            commands += static_cast<int>(s.cmds.size());
            scripts++;
            if (s.endTick > longest) {
                longest = s.endTick;
                longestFighter = f;
                longestSlot = slot;
            }
        }
        if (any) fighters++;
    }
    std::printf("scripts: %d fighters have no archive of effects\n", noArchive);
    std::printf("scripts: %d fighters, %d scripts, %d commands, %d scripts with an approximated row; longest %d ticks (fighter %d, script %d)\n", fighters, scripts, commands,
                approxScripts, longest, longestFighter, longestSlot);
    std::printf("scripts: commands by opcode:");
    for (const auto &kv : perOp) std::printf(" %d:%d", kv.first, kv.second);
    std::printf("\nscripts: own-model motions of scripts 5..11 outside the measured slots (model_doc.h motionSlotsOfScript): %d of %d\n", ownMotionOutside, ownMotions);
    if (fighters == 0 || scripts == 0) return fail(err, "no original fighter's effects archive could be read: this proof needs the disc as boot's first argument");
    if (bad != 0) return fail(err, std::to_string(bad) + " scripts disagree with script_mirror's walk or do not end");
    // 2. a mod Digimon: betamon plays script 5 from fighter 4's slot 5 ("scripts" override) with fighter 373's archive for the rest
    rescan();
    const std::string mod = "betamon-pack";
    TechReport rep;
    if (!modelTechniques(mod, "betamon", b.content, rep) || rep.rows.empty()) return fail(err, "betamon's techniques did not come: " + rep.why);
    const TechRow *spark = nullptr, *donor = nullptr;
    for (const TechRow &r : rep.rows) {
        if (r.ref == "betamon-pack:spark-bubble") spark = &r;
        else if (!r.overridden && r.script >= 0 && r.effectsHas == 1 && donor == nullptr) donor = &r;
    }
    if (spark == nullptr || !spark->overridden) return fail(err, "Spark Bubble reads its script 5 from an override of fighter 4");
    TechScript viaMod, direct;
    if (!techScriptDecode(*spark, !rep.partner, nullptr, viaMod)) return fail(err, "Spark Bubble's script does not decode: " + viaMod.why);
    if (!fighterScriptDecode(spark->overFrom, spark->overSlot, nullptr, direct) || viaMod.fighter != spark->overFrom || viaMod.slot != spark->overSlot)
        return fail(err, "the mod technique reads fighter " + std::to_string(spark->overFrom) + " slot " + std::to_string(spark->overSlot));
    if (viaMod.cmds.size() != direct.cmds.size()) return fail(err, "the mod's script and the donor's own differ in length");
    std::printf("scripts: Spark Bubble (mod technique of betamon): %zu commands from fighter %d script %d (the \"scripts\" override), %d ticks; effect %d, stage %d, sound %d\n", viaMod.cmds.size(),
                viaMod.fighter, viaMod.slot, viaMod.total, spark->effect, spark->stage, spark->sound);
    if (donor != nullptr) {
        TechScript s;
        if (!techScriptDecode(*donor, !rep.partner, nullptr, s) || s.fighter != donor->effectsFighter) return fail(err, "a technique through the effects donor does not decode: " + s.why);
        std::printf("scripts: %s (script %d) through the effects donor %d: %zu commands, %d ticks\n", donor->ref.c_str(), donor->script, s.fighter, s.cmds.size(), s.total);
    }
    // 3. every row has words, the resolved placeholders are not placeholders any more
    for (const ScriptCmd &c : viaMod.cmds) {
        if (scriptRowText(c).empty()) return fail(err, "a script row has no words");
        if (c.op == SCRIPT_EFFECT && c.own && c.id == 9999 && spark->effect != 0) return fail(err, "the technique's own sprite effect (9999) is resolved");
        if (c.op == SCRIPT_STAGE && c.id == 0x38 && spark->stage != 0x38) return fail(err, "the technique's own stage (0x38) is resolved");
    }
    // 4. the sprite effects (W37b)
    if (!spriteEffectsProof(err)) return false;
    std::printf("studio: scripts ok\n");
    return true;
}
