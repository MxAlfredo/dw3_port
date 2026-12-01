// The headless proof of the New Digimon template; see smoke_new_digimon.h.
#include "smoke_new_digimon.h"

#include <cstdio>
#include <filesystem>

#include "content_delete.h"
#include "dna_model.h"
#include "i18n.h"
#include "manage_ui.h"
#include "mod_manage.h"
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
    // 7. W36a (S26): delete what a mod added, with the list first, the folders in the trash and every reference cleaned
    {
        const auto has = [&](const std::string &file, const std::string &part) { return contains(recordReadFile(file), part); };
        const auto stepsNamed = [&](const std::vector<DeleteStep> &v, const std::string &file) {
            int n = 0;
            for (const DeleteStep &d : v) n += d.file == file ? 1 : 0;
            return n;
        };
        // originals and things that are not the mod's own are refused, with the reason
        DeletePlan refused;
        if (contentDeletePlan(DeleteWhat::Digimon, "", "dw3:digimon/12", refused, why) || !contains(why, "original")) return fail(err, "an original Digimon was not refused: " + why);
        if (contentDeletePlan(DeleteWhat::Digimon, mod, "d330", refused, why) || !contains(why, "original")) return fail(err, "a change to an original (d330) was not refused: " + why);
        if (contentDeletePlan(DeleteWhat::Partner, mod, "agumon", refused, why) || !contains(why, "original")) return fail(err, "an original partner was not refused: " + why);
        if (contentDeletePlan(DeleteWhat::Digimon, mod, "no-such-digimon", refused, why)) return fail(err, "a Digimon the mod does not have was accepted");

        { // the confirm dialog's state: an original is blocked with the reason, a mod's own Digimon shows its list
            ManageUi u;
            manageBegin(u, ManageKind::DeleteDigimon, "", "dw3:digimon/12", "", nullptr);
            if (!u.blocked || !contains(u.detail, "original")) return fail(err, "the dialog for an original is not blocked: " + u.detail);
            manageBegin(u, ManageKind::DeleteDigimon, mod, "seadramon", fs::path(dir).parent_path().string(), nullptr);
            if (u.blocked || !contains(u.detail, "digimon/seadramon")) return fail(err, "the dialog for a Digimon of the mod shows no list: " + u.detail);
        }

        // a three-form pack with its team, its quest rows, an enemy placement of its second form and a DNA pair that names its first
        PackRequest pk;
        pk.mod = mod;
        pk.name = "Nd Doomed";
        pk.key = partnerSuggestKey(mod, pk.name);
        pk.base = "dw3:partner/5";
        pk.forms = 3;
        pk.model = disc;
        PackResult pr;
        if (!partnerMakePack(pk, b.content, pr, why)) return fail(err, "New partner pack (to delete): " + why);
        rescan();
        const std::string f2 = pk.key + "-2", f3 = pk.key + "-3";
        NewPlace pl;
        pl.encounter = 40;
        pl.slot = 1;
        if (!newDigimonPlace(mod, f2, pl, why)) return fail(err, "placing a form of the pack: " + why);
        {
            DnaDoc dna;
            if (!dna.open(mod, why)) return fail(err, "dna.json: " + why);
            DnaDoc::Rec r;
            r.key = "doomed-pair";
            r.a = mod + ":" + pk.key;
            r.b = "dw3:digimon/259";
            r.tech = mod + ":torrent-dragon";
            if (!dna.set(r, why) || !dna.save(why)) return fail(err, "saving a DNA pair of the pack: " + why);
        }
        // another partner of the mod (the pack's own betamon) must come out untouched; remember its file
        const std::string betamonFile = (fs::path(dir) / "partners" / "betamon" / "partner.json").string();
        const std::string betamonBefore = recordReadFile(betamonFile);
        DeletePlan plan;
        if (!contentDeletePlan(DeleteWhat::Partner, mod, pk.key, plan, why)) return fail(err, "plan for the pack: " + why);
        const std::string listing = contentDeleteText(plan);
        std::printf("new-digimon: delete plan for %s:\n%s", pk.key.c_str(), listing.c_str());
        if (plan.folders.size() != 4) return fail(err, "the pack's plan lists " + std::to_string(plan.folders.size()) + " folders, not the partner and its three forms");
        if (stepsNamed(plan.cleanups, "content/teams.json") != 1 || stepsNamed(plan.cleanups, "tables/special_conditions.json") != 2 || stepsNamed(plan.cleanups, "content/encounters.json") != 1 ||
            stepsNamed(plan.cleanups, "content/dna.json") != 1)
            return fail(err, "the plan does not list the team, the two quest rows, the placement and the DNA pair it will clean");
        if (!plan.warnings.empty()) return fail(err, "a clean pack has warnings: " + plan.warnings[0]);
        for (const std::string &f : plan.folders)
            if (!contains(listing, f)) return fail(err, "the dialog text does not name " + f);
        DeleteResult res;
        if (!contentDeleteRun(plan, res)) return fail(err, "delete of the pack: " + res.error);
        for (const std::string &f : plan.folders)
            if (fs::exists(f, ec)) return fail(err, "the folder is still there: " + f);
        if (res.trashed.size() != 4) return fail(err, "not every folder went to the trash");
        for (const std::string &t : res.trashed)
            if (!fs::exists(t, ec)) return fail(err, "a trashed folder is not at " + t + " (nothing may be deleted for good)");
        if (!res.leftovers.empty()) return fail(err, "something still names the pack: " + res.leftovers[0]);
        if (has((fs::path(dir) / "content" / "teams.json").string(), pk.key + "-team")) return fail(err, "the pack's team is still in content/teams.json");
        if (!has((fs::path(dir) / "content" / "teams.json").string(), "\"river\"")) return fail(err, "another team of the mod was lost");
        const std::string sc = recordReadFile((fs::path(dir) / "tables" / "special_conditions.json").string());
        if (contains(sc, pk.key + "-free") || contains(sc, "give-" + pk.key) || !contains(sc, "give-betamon")) return fail(err, "the quest rows were not cleaned exactly");
        if (has((fs::path(dir) / "content" / "encounters.json").string(), f2) || !has((fs::path(dir) / "content" / "encounters.json").string(), "nd-enemy-b")) return fail(err, "the placement was not cleaned exactly");
        if (has((fs::path(dir) / "content" / "dna.json").string(), "doomed-pair") || !has((fs::path(dir) / "content" / "dna.json").string(), "river-dragon")) return fail(err, "the DNA pair was not cleaned exactly");
        if (recordReadFile(betamonFile) != betamonBefore) return fail(err, "another partner's file changed");
        rescan();
        {
            const std::string log = recordCaptureStderr(partnerRunLoaders);
            partnerResetLoaders();
            if (contains(log, pk.key) || contains(log, f3)) return fail(err, "the game's loaders still talk about the deleted pack: " + log);
            if (disc) {
                int bad = 0;
                for (const PackStep &st : newDigimonSteps(true, mod, "betamon", "river", b.content)) bad += st.state == PackStep::Pending ? 1 : 0;
                std::printf("new-digimon: after the delete, the example partner's checklist has %d pending steps\n", bad);
            }
        }
        std::printf("new-digimon: deleted the pack %s: 4 folders to the trash, team, 2 quest rows, placement and DNA pair cleaned, nothing else touched\n", pk.key.c_str());

        // an enemy with placements: the cells go, the other enemies' cells stay
        EnemyRequest e2;
        e2.mod = mod;
        e2.name = "Nd Doomed Enemy";
        e2.base = 4;
        e2.key = recordSuggestKey(mod, ContentType::Digimon, e2.name, 4);
        e2.encounter = 41;
        e2.slot = 1;
        std::vector<PackStep> es;
        if (!enemyMake(e2, b.content, es, why)) return fail(err, "enemy to delete: " + why);
        rescan();
        ManageRequest mreq;
        mreq.kind = ManageKind::DeleteDigimon;
        mreq.mod = mod;
        mreq.key = e2.key;
        ManageResult mres;
        if (!performManage(mreq, fs::path(dir).parent_path().string(), mres)) return fail(err, "delete of the enemy through performManage: " + mres.error);
        std::printf("new-digimon: delete enemy: %s (%zu notes)\n", mres.summary.c_str(), mres.notes.size());
        if (fs::exists(fs::path(dir) / "digimon" / e2.key, ec)) return fail(err, "the enemy's folder is still there");
        if (mres.where.empty() || !fs::exists(mres.where, ec)) return fail(err, "the enemy did not go to the trash");
        if (!newDigimonPlacements(mod, e2.key).empty()) return fail(err, "the enemy's placement was not cleaned");
        if (newDigimonPlacements(mod, "nd-enemy-b").size() != 1) return fail(err, "another enemy's placement was lost");
        // the same request again says it is not there (no crash, no second trash)
        if (performManage(mreq, fs::path(dir).parent_path().string(), mres) || mres.error.empty()) return fail(err, "deleting twice was accepted");

        // a form a surviving partner learns: its evolution link goes, and a partner that STARTS as it is a warning, never edited
        PackRequest keep;
        keep.mod = mod;
        keep.name = "Nd Keeper";
        keep.key = partnerSuggestKey(mod, keep.name);
        keep.base = "dw3:partner/6";
        keep.forms = 2;
        keep.team = false;
        keep.quest = false;
        keep.model = disc;
        PackResult kr;
        if (!partnerMakePack(keep, b.content, kr, why)) return fail(err, "partner to keep: " + why);
        rescan();
        DeletePlan one;
        if (!contentDeletePlan(DeleteWhat::Digimon, mod, keep.key + "-2", one, why)) return fail(err, "plan for a learned form: " + why);
        if (stepsNamed(one.cleanups, "partners/" + keep.key + "/partner.json") != 1) return fail(err, "the evolution link to the form is not in the plan");
        DeleteResult r1;
        if (!contentDeleteRun(one, r1)) return fail(err, "delete of a learned form: " + r1.error);
        {
            PartnerDoc p;
            if (!p.open(mod, mod + ":" + keep.key, false, &b.content, why) || !p.evolutions().empty()) return fail(err, "the partner still has an evolution link to the deleted form");
        }
        DeletePlan first;
        if (!contentDeletePlan(DeleteWhat::Digimon, mod, keep.key, first, why)) return fail(err, "plan for a first form: " + why);
        bool warned = false;
        for (const std::string &w : first.warnings) warned = warned || contains(w, "starts as");
        if (!warned) return fail(err, "deleting the form a partner starts as did not warn");
        const std::string keepFile = (fs::path(dir) / "partners" / keep.key / "partner.json").string(), keepBefore = recordReadFile(keepFile);
        DeleteResult r2;
        if (!contentDeleteRun(first, r2)) return fail(err, "delete of a first form: " + r2.error);
        if (recordReadFile(keepFile) != keepBefore) return fail(err, "a partner that starts as the deleted form was edited behind the modder's back");
        if (r2.leftovers.empty()) return fail(err, "the partner that still names the deleted form was not reported");
        std::printf("new-digimon: learned form deleted with its link; first form deleted with a warning (%s) and the partner left as it was\n", first.warnings[0].c_str());
    }

    // 8. W36b (S26): the wizard makes distinct forms, each from its own original, with the choices a modder makes
    {
        const auto baseOf = [&](const std::string &form, std::string &out) {
            RecordDoc d;
            if (!d.open(mod, ContentType::Digimon, mod + ":" + form, &b.content, why)) return false;
            out = "dw3:digimon/" + std::to_string(d.baseId());
            return true;
        };
        // what the game's tables say about each original partner's line (the default of every form), and the levels its links ask
        std::string seen;
        for (const PartnerChoice &c : partnerOriginalChoices()) {
            const std::vector<PartnerLineForm> ln = partnerOriginalLine(c.ref);
            std::printf("new-digimon: line of %s: %s -> %s -> %s\n", c.title.c_str(), ln[0].title.c_str(), ln[1].title.c_str(), ln[2].title.c_str());
            for (const PartnerLineForm &f : ln)
                if (f.ref.empty()) return fail(err, "the game's tables give no complete line for " + c.title + ": the wizard would have to ask for a pick");
            if (ln[0].ref == ln[1].ref || ln[1].ref == ln[2].ref || ln[0].ref == ln[2].ref) return fail(err, "the line of " + c.title + " repeats a form");
            seen += ln[1].ref;
        }
        const EvoRange firstRange = newDigimonOriginalEvoRange(false), laterRange = newDigimonOriginalEvoRange(true);
        std::printf("new-digimon: the originals' links ask Lv. %d-%d with no earlier form and Lv. %d-%d with one\n", firstRange.lo, firstRange.hi, laterRange.lo, laterRange.hi);

        // the defaults: three forms, each its own original, the partner's name in every language, team of the first two originals, the quest rows
        PackRequest d3;
        d3.mod = mod;
        d3.name = "Nd Line";
        d3.key = partnerSuggestKey(mod, d3.name);
        d3.base = "dw3:partner/3";
        d3.model = disc;
        PackResult r3;
        if (!partnerMakePack(d3, b.content, r3, why)) return fail(err, "default pack: " + why);
        rescan();
        const std::vector<PartnerLineForm> agumon = partnerOriginalLine(d3.base);
        std::string bs[3];
        const std::string ks[3] = {d3.key, d3.key + "-2", d3.key + "-3"};
        for (int i = 0; i < 3; i++)
            if (!baseOf(ks[i], bs[i]) || bs[i] != agumon[static_cast<size_t>(i)].ref) return fail(err, "form " + std::to_string(i + 1) + " does not start from the base partner's own line: " + bs[i] + " vs " + agumon[static_cast<size_t>(i)].ref);
        if (bs[0] == bs[1] || bs[1] == bs[2] || bs[0] == bs[2]) return fail(err, "the forms share one template");
        for (int i = 0; i < 3; i++) {
            RecordDoc f;
            if (!f.open(mod, ContentType::Digimon, mod + ":" + ks[i], &b.content, why)) return fail(err, why);
            for (int lang = 0; lang < kRecordLangs; lang++)
                if (f.text(0, lang) != "Nd Line") return fail(err, "form " + std::to_string(i + 1) + " is not named \"Nd Line\" in language " + std::to_string(lang) + ": " + f.text(0, lang));
        }
        {
            PartnerDoc p;
            if (!p.open(mod, mod + ":" + d3.key, false, &b.content, why)) return fail(err, why);
            for (int lang = 0; lang < kRecordLangs; lang++)
                if (p.text(0, lang) != "Nd Line") return fail(err, "the partner has no name in language " + std::to_string(lang));
            if (p.evolutions().size() != 2 || p.evolutions()[0].value != 5 || p.evolutions()[1].value != 20 || p.evolutions()[1].needs.size() != 1 || p.evolutions()[1].needs[0].level != 20)
                return fail(err, "the default levels are not Lv. 5, Lv. 20 with the second form at DV Lv. 20");
        }
        if (disc && pendingCount(r3.steps) != 0) return fail(err, "the default pack's checklist is not green: " + std::to_string(pendingCount(r3.steps)) + " pending");
        std::printf("new-digimon: default pack %s: forms start as %s / %s / %s\n", d3.key.c_str(), agumon[0].title.c_str(), agumon[1].title.c_str(), agumon[2].title.c_str());

        // every choice: own originals, names, levels, a team of two chosen originals, no quest rows
        const std::vector<PartnerLineForm> kumamon = partnerOriginalLine("dw3:partner/1");
        PackRequest c3;
        c3.mod = mod;
        c3.name = "Nd Pick";
        c3.key = partnerSuggestKey(mod, c3.name);
        c3.base = "dw3:partner/3";
        c3.model = disc;
        c3.form[0].name = "Pick Baby";
        c3.form[1].name = "Pick Mid";
        c3.form[1].from = kumamon[1].ref; // another partner's champion
        c3.form[2].from = kumamon[2].ref;
        c3.teamMembers[0] = "dw3:partner/6";
        c3.teamMembers[1] = "dw3:partner/7";
        c3.quest = false;
        c3.evoLevel[0] = 7;
        c3.evoLevel[1] = 22;
        c3.needLevel = 25;
        PackResult rc;
        if (!partnerMakePack(c3, b.content, rc, why)) return fail(err, "chosen pack: " + why);
        rescan();
        const std::string ck[3] = {c3.key, c3.key + "-2", c3.key + "-3"};
        std::string cb[3];
        for (int i = 0; i < 3; i++)
            if (!baseOf(ck[i], cb[i])) return fail(err, "chosen form " + std::to_string(i + 1) + " is not there");
        if (cb[0] != agumon[0].ref || cb[1] != kumamon[1].ref || cb[2] != kumamon[2].ref) return fail(err, "the picked originals did not reach the forms: " + cb[0] + ", " + cb[1] + ", " + cb[2]);
        {
            RecordDoc f1, f2, f3;
            if (!f1.open(mod, ContentType::Digimon, mod + ":" + ck[0], &b.content, why) || !f2.open(mod, ContentType::Digimon, mod + ":" + ck[1], &b.content, why) || !f3.open(mod, ContentType::Digimon, mod + ":" + ck[2], &b.content, why))
                return fail(err, why);
            for (int lang = 0; lang < kRecordLangs; lang++)
                if (f1.text(0, lang) != "Pick Baby" || f2.text(0, lang) != "Pick Mid" || f3.text(0, lang) != "Nd Pick") return fail(err, "the form names are not written in language " + std::to_string(lang));
        }
        {
            PartnerDoc p;
            if (!p.open(mod, mod + ":" + c3.key, false, &b.content, why)) return fail(err, why);
            if (p.evolutions().size() != 2 || p.evolutions()[0].value != 7 || p.evolutions()[1].value != 22 || p.evolutions()[1].needs.size() != 1 || p.evolutions()[1].needs[0].level != 25 ||
                p.evolutions()[1].needs[0].digimon != mod + ":" + ck[1])
                return fail(err, "the chosen evolution levels and need level did not reach the partner");
            PartnerDoc t;
            if (!t.open(mod, mod + ":" + c3.key + "-team", true, &b.content, why)) return fail(err, "the chosen team is not there: " + why);
            if (t.member(0) != "dw3:partner/6" || t.member(1) != mod + ":" + c3.key || t.member(2) != "dw3:partner/7") return fail(err, "the chosen team members are not [partner 6, the new partner, partner 7]");
        }
        if (contains(recordReadFile((fs::path(dir) / "tables" / "special_conditions.json").string()), "\"" + mod + ":" + c3.key + "-free\"")) return fail(err, "quest rows were written although they were turned off");
        std::printf("new-digimon: chosen pack %s: forms from %s / %s / %s, own names in all %d languages, levels 7/22, need DV Lv. 25, team 6 + new + 7, no quest rows\n", c3.key.c_str(), cb[0].c_str(), cb[1].c_str(), cb[2].c_str(), kRecordLangs);

        // refusals write nothing: a form that starts from an enemy, a team of one original twice
        PackRequest bad = c3;
        bad.name = "Nd Bad";
        bad.key = partnerSuggestKey(mod, bad.name);
        bad.form[1].from = "dw3:digimon/9999";
        if (partnerMakePack(bad, b.content, rc, why) || why.empty()) return fail(err, "a form from something that is no original partner form was accepted");
        bad.form[1].from.clear();
        bad.teamMembers[1] = bad.teamMembers[0];
        if (partnerMakePack(bad, b.content, rc, why) || why.empty()) return fail(err, "a team of one original twice was accepted");
        if (fs::exists(fs::path(dir) / "digimon" / bad.key, ec) || fs::exists(fs::path(dir) / "partners" / bad.key, ec)) return fail(err, "a refused wizard left files behind");
        std::printf("new-digimon: a bad pick is refused before anything is written (%s)\n", why.c_str());
    }

    // 9. W36c (S26): walk the partner-package flow (create -> window -> checklist -> fix buttons) and leave no step that the Studio could do without a button
    {
        const auto byLabel = [](const std::vector<PackStep> &v, const char *start) -> const PackStep * {
            for (const PackStep &st : v)
                if (st.label.rfind(start, 0) == 0) return &st;
            return nullptr;
        };
        // a bare pack: forms with the same name, no team, no quest rows, no art
        PackRequest bare;
        bare.mod = mod;
        bare.name = "Nd Walk";
        bare.key = partnerSuggestKey(mod, bare.name);
        bare.base = "dw3:partner/0";
        bare.model = disc;
        bare.team = false;
        bare.quest = false;
        bare.copyArt = false;
        PackResult wr;
        if (!partnerMakePack(bare, b.content, wr, why)) return fail(err, "walk: the pack: " + why);
        rescan();
        printSteps("walk (bare pack)", wr.steps);
        for (const PackStep &st : wr.steps) {
            if (st.state == PackStep::Done || st.noDisc) continue;
            const bool allowed = st.label.rfind("Balance", 0) == 0; // the one step that stays the modder's judgement
            if (st.fix == FixNone && !allowed) return fail(err, "a step the Studio could fix or open has no button: " + st.label + " -- " + st.detail);
        }
        const PackStep *team = byLabel(wr.steps, "Starter team"), *quest = byLabel(wr.steps, "Unlock quest"), *art = byLabel(wr.steps, "Art:");
        if (team == nullptr || team->fix != FixMakeTeam || quest == nullptr || quest->fix != FixAddQuest || art == nullptr || art->fix != FixCopyArt) return fail(err, "the missing team, quest rows and art do not each offer their button");
        const PackStep *labChart = stepWith(wr.steps, "lab-chart"), *labPics = stepWith(wr.steps, "lab-pictures"), *dna = stepWith(wr.steps, "dna");
        if (labChart == nullptr || labChart->state != PackStep::Done) return fail(err, "the lab chart step is missing or not done for a pack the game derives a chart for");
        if (labPics == nullptr || labPics->state != PackStep::Manual || labPics->fix != FixOpenTab || labPics->fixArg != TabLab) return fail(err, "the lab picture step does not open the Digimon Lab tab");
        if (dna == nullptr || dna->state != PackStep::Manual || dna->fix != FixOpenTab || dna->fixArg != TabDna) return fail(err, "the DNA step does not open the Pair / DNA tab");
        const PackStep *modelStep = byLabel(wr.steps, "Model of Nd Walk");
        if (modelStep == nullptr || !contains(modelStep->label, "(" + bare.key)) return fail(err, "forms with one name are not told apart in the checklist: " + (modelStep != nullptr ? modelStep->label : std::string("no model step")));
        // the buttons
        if (!newDigimonFix(*team, mod, b.content, NewPlace(), why)) return fail(err, "Make the starter team: " + why);
        if (!newDigimonFix(*quest, mod, b.content, NewPlace(), why)) return fail(err, "Add the quest rows: " + why);
        if (!newDigimonFix(*art, mod, b.content, NewPlace(), why)) return fail(err, "Copy the art: " + why);
        if (newDigimonFix(*quest, mod, b.content, NewPlace(), why) == false) return fail(err, "a second Add the quest rows must keep what is there: " + why);
        rescan();
        const std::vector<PackStep> after = newDigimonSteps(true, mod, bare.key, bare.key + "-team", b.content);
        for (const char *label : {"Starter team", "Unlock quest", "Art:"}) {
            const PackStep *st = byLabel(after, label);
            if (st == nullptr || st->state != PackStep::Done) return fail(err, std::string("after its button the step is not done: ") + label + (st != nullptr ? " -- " + st->detail : ""));
        }
        {
            PartnerDoc t;
            if (!t.open(mod, mod + ":" + bare.key + "-team", true, &b.content, why) || t.member(1) != mod + ":" + bare.key) return fail(err, "the made team does not hold the partner in the middle");
            for (int i : {0, 2})
                if (t.member(i).rfind("dw3:partner/", 0) != 0 || t.member(i) == bare.base) return fail(err, "the made team's originals are wrong: " + t.member(i));
        }
        // the names: a language with no name offers the Texts tab, a missing English name is pending with the same button
        {
            PartnerDoc p;
            if (!p.open(mod, mod + ":" + bare.key, false, &b.content, why)) return fail(err, why);
            for (int lang = 1; lang < kRecordLangs; lang++) p.setText(0, lang, "");
            if (!p.save(why)) return fail(err, why);
            const PackStep *tx = byLabel(newDigimonSteps(true, mod, bare.key, bare.key + "-team", b.content), "Texts");
            if (tx == nullptr || tx->state != PackStep::Manual || tx->fix != FixOpenTab || tx->fixArg != TabTexts) return fail(err, "a partner named only in English does not offer the Texts tab");
            p.setText(0, 0, "");
            if (!p.save(why)) return fail(err, why);
            tx = byLabel(newDigimonSteps(true, mod, bare.key, bare.key + "-team", b.content), "Texts");
            if (tx == nullptr || tx->state != PackStep::Pending || tx->fix != FixOpenTab) return fail(err, "a partner with no name does not offer the Texts tab");
        }
        // a one-form pack learns nothing: the evolution step opens the Forms tab
        PackRequest solo = bare;
        solo.name = "Nd Solo";
        solo.key = partnerSuggestKey(mod, solo.name);
        solo.forms = 1;
        PackResult sr;
        if (!partnerMakePack(solo, b.content, sr, why)) return fail(err, "walk: one-form pack: " + why);
        const PackStep *evo1 = byLabel(sr.steps, "Evolution links");
        if (evo1 == nullptr || evo1->state != PackStep::Pending || evo1->fix != FixOpenTab || evo1->fixArg != TabForms) return fail(err, "a partner that learns nothing does not offer the Forms tab");
        std::printf("new-digimon: walk: every step with something to do has its button (make the team, add the quest rows, copy the art, open Texts / Forms / Digimon Lab / Pair-DNA / the form); only Balance stays manual\n");
    }

    std::printf("new-digimon: enemy with fill and checked techniques, Place, an unplayable technique reported and fixed, own model, partner pack with art and levels, the art button, deletes\n");
    std::printf("studio: new digimon script ok\n");
    return true;
}
