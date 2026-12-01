// The headless proof of "Play technique"; see smoke_technique_play.h.
#include "smoke_technique_play.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

#include "effect_models.h"
#include "effects_ui.h"
#include "model_doc.h"
#include "model_techs.h"
#include "records_model.h"
#include "tech_player.h"
#include "tech_fit.h"
#include "tech_script.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/battle_tables.h"
#include "../shim/digimon_ext.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

int jumpTicksCb(void *, int kind) { return battleJumpTicks(kind); }
int effectTicksCb(void *, int effect) { return effectTicksOf(effect); }

// W37c: every script of every original fighter plays.
bool playEverything(std::string &err) {
    int fighters = 0, scripts = 0, ticks = 0, maxSprites = 0, maxModels = 0, lostSprites = 0, lostModels = 0, cameraCmds = 0, shotsMissing = 0, hits = 0, noCameras = 0, longest = 0;
    int longestFighter = 0, longestSlot = 0, withModels = 0, withShots = 0, withStage = 0, stageCmds = 0;
    std::set<int> stageIds;
    std::set<int> modelIds;
    std::map<int, int> sidePartner;
    for (int f = 1; f < 471; f++) {
        bool any = false;
        ModelCameras cams;
        std::string why;
        const bool haveCams = ModelDoc::originalFolder(f).empty() ? false : modelCamerasOf(f, cams, why);
        for (int slot = 0; slot < 18; slot++) {
            size_t len = 0;
            char w[200];
            unsigned char *bytes = digimonExtEffectsScript(f, slot, &len, w, sizeof w);
            if (bytes == nullptr) {
                if (std::string(w) == "no such fighter" || w[0] != '\0') break;
                continue;
            }
            std::free(bytes);
            ScriptContext ctx{};
            ctx.script = slot;
            ctx.effect = ctx.stage = ctx.sound = SCRIPT_UNKNOWN;
            ctx.effectTicks = effectTicksCb;
            ctx.jumpTicks = jumpTicksCb;
            TechPlayHost h;
            ctx.enemy = haveCams && !cams.partner ? 1 : 0;
            if (!fighterScriptDecode(f, slot, &ctx, h.script)) return fail(err, "fighter " + std::to_string(f) + " slot " + std::to_string(slot) + " does not decode: " + h.script.why);
            h.partner = !haveCams || cams.partner;
            h.cameraFighter = haveCams ? f : -1;
            TechPlayData data;
            std::string bw;
            if (!data.build(h, bw)) return fail(err, "fighter " + std::to_string(f) + " slot " + std::to_string(slot) + " does not play: " + bw);
            const TechTimeline &p = data.play();
            // the clock is as long as the script: ticks 0 .. total
            if (p.n != std::max(h.script.total, h.script.endTick) + 1) return fail(err, "the clock of fighter " + std::to_string(f) + " slot " + std::to_string(slot) + " has " + std::to_string(p.n) + " ticks, the script " + std::to_string(h.script.total));
            if (p.peakSprites > TECH_PLAY_SPRITES || p.peakEffectModels > TECH_PLAY_EFFECT_MODELS) return fail(err, "more effects alive than the game's slots at fighter " + std::to_string(f) + " slot " + std::to_string(slot));
            for (int t = 0; t < p.n; t++) {
                const TechFrame *fr = techTimelineFrame(&p, t);
                if (fr->nSprites > TECH_PLAY_SPRITES || fr->nEffectModels > TECH_PLAY_EFFECT_MODELS) return fail(err, "a frame has more effects than the game's slots");
            }
            if (slot == 12 && f == 196 && std::getenv("DW3_PLAY_SAMPLES") != nullptr) { // the pair's script: which fighters it adds
                for (const ScriptCmd &c : h.script.cmds)
                    if (c.op == SCRIPT_MODEL && c.sub == 6) std::printf("technique play: sample: fighter 196 script 12 adds fighter %d as model %d at tick %d\n", c.args[2], c.model, c.start);
            }
            if (const char *dump = std::getenv("DW3_PLAY_DUMP")) { // "<fighter>:<script>": its rows and what the clock does, for comparing with the game
                int df = 0, ds = 0;
                if (std::sscanf(dump, "%d:%d", &df, &ds) == 2 && df == f && ds == slot) {
                    std::printf("technique play: dump: fighter %d is on the %s side; stand-in for the other side: fighter %d\n", f, h.partner ? "partner" : "enemy", data.standIn());
                    for (const ScriptCmd &c : h.script.cmds) std::printf("technique play: dump: tick %4d  %s\n", c.start, scriptRowText(c).c_str());
                    for (int t : {60, 61, 90, 120, 180, 240, 300}) {
                        if (t >= p.n) break;
                        const TechFrame *fr = techTimelineFrame(&p, t);
                        for (int m = 0; m < TECH_PLAY_MODELS; m++)
                            if (fr->model[m].exists) std::printf("technique play: dump: t=%d model %d visible %d pos (%.0f, %.0f, %.0f) rot (%d, %d, %d) motion %d\n", t, m, fr->model[m].visible, fr->model[m].pos[0], fr->model[m].pos[1], fr->model[m].pos[2], fr->model[m].rot[0], fr->model[m].rot[1], fr->model[m].rot[2], fr->model[m].motion);
                        for (int sp = 0; sp < fr->nSprites; sp++) std::printf("technique play: dump: t=%d sprite %d at (%d, %d, %d) since %d\n", t, fr->sprites[sp].effect, fr->sprites[sp].pos[0], fr->sprites[sp].pos[1], fr->sprites[sp].pos[2], fr->sprites[sp].start);
                        std::printf("technique play: dump: t=%d camera eye (%.0f, %.0f, %.0f) at (%.0f, %.0f, %.0f) proj %d\n", t, fr->camera.view.eye[0], fr->camera.view.eye[1], fr->camera.view.eye[2], fr->camera.view.at[0], fr->camera.view.at[1], fr->camera.view.at[2], fr->camera.view.proj);
                    }
                    for (int t = 0; t < p.n && false; t += 10) {
                        const TechFrame *fr = techTimelineFrame(&p, t);
                        const TechModel &m = fr->model[h.partner ? 0 : 3];
                        std::printf("technique play: dump: t=%d motion %d pos (%.0f, %.0f, %.0f) rot y %d, %d sprites, %d effect models, camera eye (%.0f, %.0f, %.0f) proj %d\n", t, m.motion, m.pos[0], m.pos[1], m.pos[2], m.rot[1], fr->nSprites,
                                    fr->nEffectModels, fr->camera.view.eye[0], fr->camera.view.eye[1], fr->camera.view.eye[2], fr->camera.view.proj);
                    }
                }
            }
            // W37g: a stage command changes the stage at its tick, and nothing before it does
            bool hasStage = false;
            for (const ScriptCmd &c : h.script.cmds) {
                if (c.op != SCRIPT_STAGE || c.sub != 0 || c.id == -1 || c.id == SCRIPT_UNKNOWN) continue;
                const int want = c.id == 0 ? -1 : c.id;
                if (c.start >= p.n || techTimelineFrame(&p, c.start)->stage != want) return fail(err, "fighter " + std::to_string(f) + " slot " + std::to_string(slot) + ": the stage command at tick " + std::to_string(c.start) + " does not change the stage in the timeline");
                hasStage = true;
                stageCmds++;
                if (c.id > 0) stageIds.insert(c.id);
                if (std::getenv("DW3_PLAY_SAMPLES") != nullptr && f >= 3 && f <= 12) std::printf("technique play: sample: fighter %d script %d: stage %d at tick %d (%d ticks)\n", f, slot, c.id, c.start, p.n);
            }
            withStage += hasStage;
            bool shots = false;
            for (const ScriptCmd &c : h.script.cmds) {
                if (c.op == SCRIPT_EFFECT_MODEL) modelIds.insert(c.id);
                if (c.op == SCRIPT_CAMERA && c.sub == 0) shots = true;
            }
            if (p.peakEffectModels > 0) {
                withModels++;
                if (f >= 3 && f <= 12 && std::getenv("DW3_PLAY_SAMPLES") != nullptr) { // the first fighters' scripts that throw effect models (to pick the ones to compare with the game)
                    std::string ids;
                    for (const ScriptCmd &c : h.script.cmds)
                        if (c.op == SCRIPT_EFFECT_MODEL && c.sub == 0) ids += " " + std::to_string(c.id);
                    std::printf("technique play: sample: fighter %d script %d: effect models%s (peak %d), %d ticks\n", f, slot, ids.c_str(), p.peakEffectModels, p.n);
                }
            }
            if (shots) withShots++;
            maxSprites = std::max(maxSprites, p.peakSprites);
            maxModels = std::max(maxModels, p.peakEffectModels);
            lostSprites += p.lostSprites;
            lostModels += p.lostEffectModels;
            cameraCmds += p.cameraCmds;
            shotsMissing += haveCams ? p.shotsMissing : 0;
            hits += p.hits;
            ticks += p.n;
            if (p.n > longest) {
                longest = p.n;
                longestFighter = f;
                longestSlot = slot;
            }
            scripts++;
            any = true;
        }
        if (any) {
            fighters++;
            if (!haveCams) noCameras++;
            sidePartner[f] = haveCams && cams.partner ? 1 : 0;
        }
    }
    int partners = 0;
    for (const auto &kv : sidePartner) partners += kv.second;
    std::printf("technique play: %d fighters (%d partners), %d scripts played, %d ticks in all; longest %d ticks (fighter %d, script %d); %d fighters without exported cameras\n", fighters, partners, scripts, ticks, longest,
                longestFighter, longestSlot, noCameras);
    std::printf("technique play: at most %d sprite effects and %d effect models alive at once (the game's slots: %d and %d); starts lost because the slots were busy: %d sprite effects, %d effect models\n", maxSprites, maxModels,
                TECH_PLAY_SPRITES, TECH_PLAY_EFFECT_MODELS, lostSprites, lostModels);
    std::printf("technique play: %d camera commands, %d fighter shots without a camera row, %d hit commands; %d scripts start effect models, %d use fighter shots\n", cameraCmds, shotsMissing, hits, withModels, withShots);
    std::printf("technique play: %d scripts have a stage command (%d commands, %zu distinct stages named): the timeline changes the stage at their ticks\n", withStage, stageCmds, stageIds.size());
    if (fighters == 0 || scripts == 0) return fail(err, "no original fighter's script could be played: this proof needs the disc as boot's first argument and the exported data");
    if (maxSprites > TECH_PLAY_SPRITES || maxModels > TECH_PLAY_EFFECT_MODELS) return fail(err, "more effects at once than the game's slots");
    if (shotsMissing != 0) return fail(err, std::to_string(shotsMissing) + " fighter shots name a camera row the fighter does not have");
    // every effect model of every script resolves to a model that loads
    int loaded = 0, bones = 0, forever = 0, longestModel = 0;
    std::string noEntry;
    const std::vector<int> table = effectModelIds();
    for (int id : modelIds) {
        if (!std::binary_search(table.begin(), table.end(), id)) { // effect_model.c FIGHTSTG_startEffectModel kills an id the table does not have: the game starts nothing
            noEntry += (noEntry.empty() ? "" : ", ") + std::to_string(id);
            continue;
        }
        const EffectModelInfo *m = effectModelInfo(id);
        if (!m->ok) return fail(err, "effect model " + std::to_string(id) + " does not load: " + m->why);
        if (m->scene.view().nbones < 2 || m->ticks < 1) return fail(err, "effect model " + std::to_string(id) + " has no bones or no motion 0");
        loaded++;
        bones += m->scene.view().nbones;
        if (m->ticks == kEffectModelForever) forever++;
        else longestModel = std::max(longestModel, m->ticks);
    }
    std::printf("technique play: %d effect models named by the scripts, all load (%d bones in all; %d loop for ever, the longest of the others %d ticks); the game's table has %zu\n", loaded, bones, forever, longestModel,
                effectModelIds().size());
    std::printf("technique play: effect model ids the scripts name that the game's table has no entry for (the game starts nothing for them): %s\n", noEntry.empty() ? "none" : noEntry.c_str());
    if (loaded == 0) return fail(err, "no script names an effect model");
    return true;
}

// W37d: every original technique's script is tagged (reusable / bound), and its report says which fighters can play it as it is.
bool fitEverything(const std::vector<FighterCaps> &modFighters, std::string &err) {
    const std::vector<int> techs = techOriginalTechs();
    const size_t fighters = techOriginalFighters().size();
    if (techs.empty() || fighters == 0) return fail(err, "no original technique or fighter to report on: this proof needs the disc and the exported data");
    int reported = 0, noUser = 0, casterCannot = 0, boundTechs = 0, reusableOnly = 0, noReusable = 0, sideBound = 0, usableAll = 0;
    long long reusableCmds = 0, boundCmds = 0, neutralCmds = 0, bothCmds = 0;
    int sample = -1, sampleCaster = -1, minUsable = 1 << 30, minTech = -1;
    TechFitReport sampleRep;
    for (int tech : techs) {
        TechScript s;
        int caster = -1;
        bool partner = true;
        std::string why;
        if (!techOriginalScript(tech, s, caster, partner, why)) {
            noUser++;
            continue;
        }
        const TechNeeds n = techNeeds(s, partner);
        if (!n.ok) return fail(err, "technique " + std::to_string(tech) + " has no needs");
        if (n.reusableCmds + n.boundCmds - n.bothCmds + n.neutralCmds != static_cast<int>(s.cmds.size())) return fail(err, "the tags of technique " + std::to_string(tech) + " do not add up to its commands");
        const TechFitReport rep = techFitReport(n, partner, modFighters);
        reported++;
        reusableCmds += n.reusableCmds;
        boundCmds += n.boundCmds;
        bothCmds += n.bothCmds;
        neutralCmds += n.neutralCmds;
        if (n.boundCmds > 0) boundTechs++;
        else reusableOnly++;
        if (n.reusableCmds == 0) noReusable++;
        if (n.sideBound) sideBound++;
        if (rep.originalsUsable == rep.originals) usableAll++;
        // the fighter that casts it can play it as it is: it has the slots its own script plays
        bool casterUsable = false;
        for (int id : rep.usableOriginals) casterUsable = casterUsable || id == caster;
        if (!casterUsable && rep.originalsUsable <= 12) casterCannot++;
        if (!casterUsable && rep.originalsUsable > 12) { // the list holds the first 12 only: ask the fighter itself
            for (const FighterCaps &f : techOriginalFighters())
                if (f.ref == "dw3:digimon/" + std::to_string(caster)) casterUsable = techFitOn(n, partner, f).usable;
            if (!casterUsable) casterCannot++;
        }
        if (std::getenv("DW3_PLAY_FIT") != nullptr && (tech == 374 || rep.originalsUsable < 30 || n.sideBound))
            std::printf("technique fit: tech %d (script %d, caster %d %s): usable by %d of %d originals, %d wrong side; slots %s; lacks %s; side bound %d\n", tech, s.slot, caster, partner ? "partner" : "enemy", rep.originalsUsable, rep.originals, rep.originalsWrongSide,
                        std::to_string(n.motionSlots.size()).c_str(), rep.lackedSlots.empty() ? "-" : (std::to_string(rep.lackedSlots[0].first) + "x" + std::to_string(rep.lackedSlots[0].second)).c_str(), n.sideBound ? 1 : 0);
        if (rep.originalsUsable < minUsable) {
            minUsable = rep.originalsUsable;
            minTech = tech;
        }
        if (tech == 123) { // a triple-hit attack of fighter 19 (script 8): the slots of its steps are the ones few fighters have
            sample = tech;
            sampleRep = rep;
            sampleCaster = caster;
        }
    }
    std::printf("technique fit: %zu original fighters, %zu original techniques: %d reported (%d no original fighter uses)\n", fighters, techs.size(), reported, noUser);
    std::printf("technique fit: commands %lld reusable, %lld bound to the fighter, %lld both (an effect's id and its fixed position), %lld timing; %d techniques have bound commands, %d are reusable only; %d cannot go to the other side; %d have no global id\n",
                reusableCmds, boundCmds, bothCmds, neutralCmds, boundTechs, reusableOnly, sideBound, noReusable);
    std::printf("technique fit: %d techniques any original can play as they are; the fewest fighters that can play one: %d (technique %d)\n", usableAll, minUsable, minTech);
    if (reported == 0) return fail(err, "no original technique could be reported");
    if (casterCannot != 0) return fail(err, std::to_string(casterCannot) + " techniques cannot even be played by the fighter that casts them");
    // the known case: technique 123 is bound to the few fighters whose motion table has the slots of its steps
    if (sample < 0) return fail(err, "technique 123 is not in the report");
    std::printf("technique fit: known case: technique %d (script %d of fighter %d): bound commands %d (motion slots %zu, jumps %d, moves %d, camera shots %zu), reusable ids: %s; usable by %d of %d originals (%d wrong side); the slot most fighters lack: %d (%d fighters)\n",
                sample, 8, sampleCaster, sampleRep.needs.boundCmds, sampleRep.needs.motionSlots.size(), sampleRep.needs.jumps, sampleRep.needs.moves, sampleRep.needs.shots.size(), techReusableText(sampleRep.needs).c_str(),
                sampleRep.originalsUsable, sampleRep.originals, sampleRep.originalsWrongSide, sampleRep.lackedSlots.empty() ? -1 : sampleRep.lackedSlots[0].first, sampleRep.lackedSlots.empty() ? 0 : sampleRep.lackedSlots[0].second);
    if (sampleRep.needs.boundCmds == 0 || sampleRep.needs.motionSlots.empty()) return fail(err, "the known bound technique has nothing bound to its fighter");
    if (sampleRep.originalsUsable * 10 > sampleRep.originals) return fail(err, "the known bound technique is usable by more than a tenth of the fighters");
    // the open mod's Digimon are in the answer: each says what it lacks
    for (const auto &m : sampleRep.mods) {
        std::string lacks;
        for (int slot : m.second.missingSlots) lacks += (lacks.empty() ? "" : ",") + std::to_string(slot);
        std::printf("technique fit: technique %d on the mod's %s: %s%s\n", sample, m.first.name.c_str(), m.second.usable ? "as it is" : "lacks slots ", lacks.c_str());
    }
    if (sampleRep.mods.size() != modFighters.size()) return fail(err, "the report does not hold every Digimon of the mod");
    return true;
}

} // namespace

bool runTechniquePlayTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    RecordDoc disc;
    if (!disc.hasDisc()) return fail(err, "this proof needs the disc as boot's first argument");
    if (!playEverything(err)) return false;
    // a mod Digimon: betamon's techniques play through its effects donor and its "scripts" override
    const std::string mod = "betamon-pack";
    TechReport rep;
    if (!modelTechniques(mod, "betamon", b.content, rep) || rep.rows.empty()) return fail(err, "betamon's techniques did not come: " + rep.why);
    int played = 0, withCamera = 0;
    for (const TechRow &r : rep.rows) {
        if (r.script < 0 || r.effectsHas == 0) continue;
        TechPlayHost h;
        h.row = r;
        h.partner = rep.partner;
        h.cameraFighter = modelCameraFighter(recordModDir(mod), "betamon");
        h.modDir = recordModDir(mod);
        h.key = "betamon";
        if (!techScriptDecode(r, !rep.partner, nullptr, h.script)) return fail(err, r.ref + " does not decode: " + h.script.why);
        TechPlayData data;
        std::string why;
        if (!data.build(h, why)) return fail(err, r.ref + " does not play: " + why);
        if (data.play().n != std::max(h.script.total, h.script.endTick) + 1) return fail(err, r.ref + ": the clock is not as long as the script");
        if (data.play().cameraCmds > 0) withCamera++;
        if (data.play().shotsMissing != 0) return fail(err, r.ref + ": a camera shot has no row");
        played++;
    }
    std::printf("technique play: betamon (mod Digimon): %d of its %zu techniques play (%d with camera commands)\n", played, rep.rows.size(), withCamera);
    if (played == 0) return fail(err, "no technique of betamon plays");
    effectModelsFree();
    // W37d: what each technique asks of a fighter, with the open mod's Digimon in the answer
    const std::vector<FighterCaps> modFighters = techModFighters(mod);
    std::printf("technique fit: the mod %s has %zu Digimon:", mod.c_str(), modFighters.size());
    for (const FighterCaps &f : modFighters) std::printf(" %s (%s)", f.name.c_str(), f.partner ? "partner" : "enemy");
    std::printf("\n");
    if (modFighters.empty()) return fail(err, "the mod's Digimon were not read");
    if (!fitEverything(modFighters, err)) return false;
    std::printf("studio: technique play ok\n");
    return true;
}
