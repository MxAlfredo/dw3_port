// The headless proof of the New Digimon template; see smoke_new_digimon.h.
#include "smoke_new_digimon.h"

#include <cstdio>
#include <filesystem>

#include "i18n.h"
#include "model_doc.h"
#include "records_model.h"
#include "model_techs.h"
#include "new_digimon.h"
#include "partner_model.h"

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

const char *stateWord(PackStep::State s) { return s == PackStep::Done ? "done" : s == PackStep::Pending ? "pending" : "manual"; }

void printSteps(const char *what, const std::vector<PackStep> &steps) {
    for (const PackStep &s : steps) std::printf("new-digimon: %s [%s]%s %s -- %s\n", what, stateWord(s.state), s.fix != FixNone ? " (button)" : "", s.label.c_str(), s.detail.c_str());
}

// The first step whose label contains `word` (the source text; the proof runs with the Studio in English).
const PackStep *stepWith(const std::vector<PackStep> &steps, const std::string &id) {
    for (const PackStep &s : steps)
        if (s.id == id) return &s;
    return nullptr;
}

int pendingCount(const std::vector<PackStep> &steps) {
    int n = 0;
    for (const PackStep &s : steps) n += s.state == PackStep::Pending ? 1 : 0;
    return n;
}

} // namespace

bool runNewDigimonTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack";
    const std::string dir = recordModDir(mod);
    std::string why;
    RecordDoc probe;
    const bool disc = probe.hasDisc();
    std::printf("new-digimon: the loader %s the disc's battle table and fighters file\n", disc ? "has" : "does NOT have");
    std::error_code ec;

    // 1. an enemy from an original with its model by reference: the empty motion slots are filled, every technique is checked, the loaders log nothing about it
    EnemyRequest en;
    en.mod = mod;
    en.name = "Nd Enemy";
    en.base = 4;
    en.key = recordSuggestKey(mod, ContentType::Digimon, en.name, 4);
    std::vector<PackStep> steps;
    if (!enemyMake(en, b.content, steps, why)) return fail(err, "New enemy: " + why);
    rescan();
    printSteps("enemy", steps);
    const std::string full = mod + ":" + en.key;
    {
        RecordDoc d;
        if (!d.open(mod, ContentType::Digimon, full, &b.content, why)) return fail(err, "the new enemy did not read back: " + why);
        EffectiveModel eff;
        if (disc && (!modelEffective(mod, dir, en.key, false, eff) || !eff.ok)) return fail(err, "the borrowed model could not be measured: " + eff.why);
        if (disc && eff.count(SlotOrigin::Missing) != 0) return fail(err, "the borrowed model still has " + std::to_string(eff.count(SlotOrigin::Missing)) + " empty motion slots (fill " + std::to_string(d.fill()) + ")");
        std::printf("new-digimon: enemy %s: fill %d, %d techniques checked\n", en.key.c_str(), d.fill(), d.refs());
        if (disc && d.fill() < 0 && eff.count(SlotOrigin::Inherited) < 62) return fail(err, "slots were empty but no fill was written");
    }
    const PackStep *tech = stepWith(steps, "techs");
    if (tech == nullptr || tech->state != PackStep::Done) return fail(err, "the enemy's techniques are not all accepted: " + (tech != nullptr ? tech->detail : std::string("no step")));
    const PackStep *loaders = stepWith(steps, "loaders");
    if (loaders == nullptr || loaders->state != (disc ? PackStep::Done : PackStep::Manual)) return fail(err, "the loader pass is not clean: " + (loaders != nullptr ? loaders->detail : std::string("missing")));
    const PackStep *placed = stepWith(steps, "placed");
    if (placed == nullptr || placed->state != PackStep::Pending || placed->fix != FixPlace) return fail(err, "an unplaced enemy must offer the Place button");

    // 2. the Place button writes content/encounters.json and the same checklist ticks
    {
        NewPlace p;
        p.encounter = 34;
        p.slot = 2;
        if (!newDigimonFix(*placed, mod, b.content, p, why)) return fail(err, "Place: " + why);
        const PackStep *after = stepWith(newDigimonSteps(false, mod, en.key, "", b.content), "placed");
        if (after == nullptr || after->state != PackStep::Done) return fail(err, "after Place the checklist still says it is not placed");
        NewPlace clash = p;
        EnemyRequest other = en;
        other.key = en.key + "-b";
        other.name = "Nd Enemy B";
        std::vector<PackStep> s2;
        if (!enemyMake(other, b.content, s2, why)) return fail(err, "second enemy: " + why);
        if (newDigimonPlace(mod, other.key, clash, why) || why.empty()) return fail(err, "a slot another enemy holds was taken over");
        clash.slot = 3;
        if (!newDigimonPlace(mod, other.key, clash, why)) return fail(err, "a free slot was refused: " + why);
        std::printf("new-digimon: placed %s in encounter 34 slot 2 and %s in slot 3; a taken slot is refused\n", en.key.c_str(), other.key.c_str());
    }

    // 3. a technique its model cannot play is reported, with the button that goes back to the base's
    if (disc) {
        RecordDoc d;
        if (!d.open(mod, ContentType::Digimon, full, &b.content, why)) return fail(err, why);
        TechReport rep;
        if (!modelTechniques(mod, en.key, b.content, rep) || rep.rows.empty()) return fail(err, "no techniques to check: " + rep.why);
        const int baseFighter = rep.effectsFighter;
        int refIdx = -1;
        for (int r = 0; r < d.refs(); r++)
            if (d.ref(r).tech && d.ref(r).plain == rep.rows[0].label) refIdx = r;
        // a technique the form accepts now (so the form can save it), then by hand (a mistake in the file) another whose script the enemy's effects archive does not have
        int fit = -1, unplayable = -1;
        std::string w;
        for (int t = 1; t < 400 && fit < 0; t++) {
            const int sc = recordTechScript(t);
            if (t == 225 || sc < 0 || recordFighterHasScript(baseFighter, sc) != 1) continue;
            if (d.setRef(refIdx, std::to_string(t), w)) fit = t;
        }
        for (int t = 1; t < 400 && unplayable < 0; t++)
            if (recordTechScript(t) >= 6 && recordFighterHasScript(baseFighter, recordTechScript(t)) == 0) unplayable = t;
        if (fit < 0 || unplayable < 0) return fail(err, "the proof found no (technique that fits, technique the model cannot play) pair: the data has none");
        if (!d.save(w)) return fail(err, "could not save the form with technique " + std::to_string(fit) + ": " + w);
        const std::string file = d.file();
        std::string text = recordReadFile(file);
        const std::string needle = ": " + std::to_string(fit) + "\n";
        const size_t at = text.find(needle);
        if (at == std::string::npos) return fail(err, "technique " + std::to_string(fit) + " is not in the saved file");
        text.replace(at, needle.size(), ": " + std::to_string(unplayable) + "\n");
        if (!recordWriteWholeFile(file, text, w)) return fail(err, w);
        const int fighter = baseFighter, other = unplayable;
        rescan();
        steps = newDigimonSteps(false, mod, en.key, "", b.content);
        printSteps("enemy (a technique its model cannot play)", steps);
        const PackStep *bad = stepWith(steps, "tech-bad");
        if (bad == nullptr || bad->state != PackStep::Pending || bad->fix != FixKeepBaseTech) return fail(err, "the technique the model cannot play was not reported with its fix");
        if (!newDigimonFix(*bad, mod, b.content, NewPlace(), w)) return fail(err, "Keep the base's technique: " + w);
        steps = newDigimonSteps(false, mod, en.key, "", b.content);
        if (stepWith(steps, "tech-bad") != nullptr) return fail(err, "the technique is still reported after the fix");
        std::printf("new-digimon: technique %d (script %d) refused by fighter %d's effects archive, reported with its button; the fix goes back to the base's\n", other, recordTechScript(other), fighter);
    }

    // 4. an enemy with its own model started from an original: its model/ folder, nothing by reference, the loaders log nothing
    {
        EnemyRequest own = en;
        own.key = en.key + "-own";
        own.name = "Nd Own Model";
        own.ownModel = true;
        own.encounter = 0;
        std::vector<PackStep> s3;
        if (!enemyMake(own, b.content, s3, why)) return fail(err, "enemy with its own model: " + why);
        rescan();
        printSteps("enemy own model", s3);
        if (!fs::exists(fs::path(dir) / "digimon" / own.key / "model" / "model.json", ec)) return fail(err, "the own model has no model/model.json");
        const PackStep *l = stepWith(s3, "loaders");
        if (l == nullptr || l->state != (disc ? PackStep::Done : PackStep::Manual)) return fail(err, "the own model's loader pass is not clean: " + (l != nullptr ? l->detail : std::string("missing")));
    }

    // 5. a partner pack of two forms: the base's art copied, evolution levels next to the originals', every check green
    PackRequest req;
    req.mod = mod;
    req.name = "Nd Wasp";
    req.key = partnerSuggestKey(mod, req.name);
    req.base = "dw3:partner/2";
    req.forms = 2;
    req.model = disc;
    req.evoLevel[0] = 12;
    PackResult res;
    if (!partnerMakePack(req, b.content, res, why)) return fail(err, "New partner pack: " + why);
    rescan();
    printSteps("partner", res.steps);
    const fs::path art = fs::path(dir) / "partners" / req.key;
    const fs::path orig = fs::path(recordDataDir()) / "partners" / partnerFolderOfId(2);
    if (fs::exists(orig / "portrait.png", ec) && !fs::exists(art / "portrait.png", ec)) return fail(err, "the base's portrait was not copied");
    if (fs::exists(orig / "icon.png", ec) && !fs::exists(art / "icon.png", ec)) return fail(err, "the base's icon was not copied");
    if (fs::is_directory(orig / "field", ec) && !fs::is_directory(art / "field", ec)) return fail(err, "the base's field art was not copied");
    const PackStep *artStep = stepWith(res.steps, "art");
    if (artStep == nullptr || artStep->state != PackStep::Done) return fail(err, "the art step is not done after the copy: " + (artStep != nullptr ? artStep->detail : std::string("missing")));
    const PackStep *evo = stepWith(res.steps, "evo");
    if (evo == nullptr || !contains(evo->detail, "12") || !contains(evo->detail, trf("originals: %d-%d", newDigimonOriginalEvoRange(false).lo, newDigimonOriginalEvoRange(false).hi))) return fail(err, "the evolution levels do not show the originals' range: " + (evo != nullptr ? evo->detail : std::string("missing")));
    if (disc && pendingCount(res.steps) != 0) return fail(err, "the partner pack's checklist is not green: " + std::to_string(pendingCount(res.steps)) + " pending");
    {
        PartnerDoc p;
        if (!p.open(mod, mod + ":" + req.key, false, &b.content, why) || p.evolutions().size() != 1 || p.evolutions()[0].value != 12) return fail(err, "the evolution level 12 did not reach the partner");
    }

    // 6. without the art copy the art step says the base's art is used and offers the button, which fills only what is missing
    {
        PackRequest bare = req;
        bare.name = "Nd Wasp Bare";
        bare.key = partnerSuggestKey(mod, bare.name);
        bare.forms = 1;
        bare.copyArt = false;
        bare.team = false;
        bare.quest = false;
        PackResult r2;
        if (!partnerMakePack(bare, b.content, r2, why)) return fail(err, "New partner (no art copy): " + why);
        const PackStep *a = stepWith(r2.steps, "art");
        if (a == nullptr || a->state != PackStep::Manual || a->fix != FixCopyArt || !!a->detail.empty()) return fail(err, "an art-less partner must say it uses its base's art and offer the copy");
        if (!newDigimonFix(*a, mod, b.content, NewPlace(), why)) return fail(err, "Copy the art: " + why);
        const PackStep *a2 = stepWith(newDigimonSteps(true, mod, bare.key, "", b.content), "art");
        if (a2 == nullptr || a2->state != PackStep::Done) return fail(err, "the art step did not turn done after the copy");
    }
    std::printf("new-digimon: enemy with fill and checked techniques, Place, an unplayable technique reported and fixed, own model, partner pack with art and levels, the art button\n");
    std::printf("studio: new digimon script ok\n");
    return true;
}
