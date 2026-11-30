// The headless proof of the Mechanics guide; see smoke_mechanics.h.
#include "smoke_mechanics.h"

#include <cstdio>
#include <filesystem>
#include <set>

#include "content_index.h"
#include "i18n.h"
#include "mechanics.h"
#include "records_model.h"
#include "table_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/digimon_ext.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

// A number of an original Digimon in the exported reference (data/content/digimon.json): "stats.attack", "resistances.3", "family"; -1 when it has none.
long exported(const ExtJson &doc, int id, const std::string &path) {
    const ExtJson *entries = extJsonGet(&doc, "entries");
    const ExtJson *v = entries != nullptr ? extJsonGet(entries, ("dw3:digimon/" + std::to_string(id)).c_str()) : nullptr;
    size_t at = 0;
    while (v != nullptr && at <= path.size()) {
        const size_t dot = path.find('.', at);
        v = extJsonGet(v, path.substr(at, dot == std::string::npos ? std::string::npos : dot - at).c_str());
        if (dot == std::string::npos) break;
        at = dot + 1;
    }
    return v != nullptr && v->t == 0 ? static_cast<long>(v->num) : -1;
}

int col(const TableDoc &t, const char *name) {
    for (int f = 0; f < t.fields(); f++)
        if (t.field(f).name == name) return f;
    return -1;
}

} // namespace

bool runMechanicsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    mechanicsReload();
    std::string why;

    // 1. the seven element pairs: the owner's guide and the game's Field descriptions (pc/battletest.c: fire>ice, water>fire, ice>wind, wind>water, thunder>machine, machine>dark,
    //    dark>thunder; in the game's element order fire, water, ice, wind, thunder, machine, dark) equal what the view reads from FIGHTSTG_opposedElements
    const int weakens[kMechElements] = {2, 0, 3, 1, 5, 6, 4}; // index of the element each one's Field weakens
    std::set<std::string> names;
    for (int i = 0; i < kMechElements; i++) {
        if (mechElementWeakens(i) != weakens[i]) return fail(err, std::string("the guide says ") + mechElementName(i) + " weakens " + mechElementName(mechElementWeakens(i)) + ", the game's pairs say " + mechElementName(weakens[i]));
        if (mechElementWeakenedBy(weakens[i]) != i) return fail(err, "the reverse pair of " + std::string(mechElementName(i)) + " is wrong");
        if (std::string(mechElementName(i)).empty()) return fail(err, "an element has no name");
        names.insert(mechElementName(i));
        if (!contains(mechAttributeAbout("resistances." + std::to_string(i)), mechElementName(weakens[i]))) return fail(err, "the hover of " + std::string(mechElementName(i)) + " does not name the element it weakens");
    }
    if (names.size() != 7 || mechElementWeakens(7) != -1 || mechElementWeakens(-1) != -1) return fail(err, "the seven element names are not distinct or a bad index is accepted");
    std::printf("mechanics: 7 element pairs equal the game's FIGHTSTG_opposedElements and its Field descriptions\n");

    // 2. the resistance curve (damage.c:141-150, worked by hand): 0 -> 400%, 99 -> 103%, 100 -> 100%, 299 -> 51%, 300 -> 50%, 999 -> 16%
    const int curve[][2] = {{0, 400}, {99, 103}, {100, 100}, {299, 51}, {300, 50}, {999, 16}};
    for (const auto &c : curve)
        if (mechResistPercent(c[0]) != c[1]) return fail(err, "resistance " + std::to_string(c[0]) + " lets " + std::to_string(mechResistPercent(c[0])) + "% through, the formula gives " + std::to_string(c[1]));
    std::printf("mechanics: the resistance curve matches damage.c at 0, 99, 100, 299, 300, 999\n");

    // 3. the family: +50% (damage.c:49-51: result += result / 2), values under 2 are none (battle.h:36-39); the original Digimon of family 2 are counted from the export
    if (mechFamilyBonusPercent() != 50 || mechFamilyIsSome(0) || mechFamilyIsSome(1) || !mechFamilyIsSome(2)) return fail(err, "the family rule is not +50% from family 2 up");
    int family2 = 0;
    {
        const std::string text = recordReadFile((std::filesystem::path(recordDataDir()) / "content" / "digimon.json").string());
        ExtJson doc{};
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &doc) != 0) return fail(err, "cannot read content/digimon.json");
        const ExtJson *entries = extJsonGet(&doc, "entries");
        for (int i = 0; entries != nullptr && i < entries->n; i++) {
            const ExtJson *f = extJsonGet(&entries->v[i], "family");
            if (f != nullptr && f->t == 0 && static_cast<int>(f->num) == 2) family2++;
        }
        extJsonFree(&doc);
    }
    if (family2 < 2) return fail(err, "the export has no Digimon of family 2");
    const std::string about2 = mechFamilyAbout(2);
    if (about2 != trf("Family %d. A technique of the same family as its target does %d%% more damage (damage.c:48-51, 170-172); a weapon of that family gives the same bonus to techniques that have no family of their own (damage.c:52-58).", 2, 50) + "\n" + trf("%d original Digimon share this family. The game names no family: the words are the Studio's, from their members and the Buster techniques.", family2))
        return fail(err, "the family hover is not the rule with " + std::to_string(family2) + " Digimon: " + about2);
    std::printf("mechanics: family bonus 50%%, families from 2, %d original Digimon in family 2\n", family2);

    // 4. a Digimon form's summary of an original partner form (Agumon, 3) and an original enemy (Betamon, 4): every value is the record's and the game's own table (the partner
    //    form's from the shim's DIGIMON_DATA; an enemy's from the exported reference, because the shim reads the battle table only with the disc)
    ExtJson ref{};
    {
        const std::string text = recordReadFile((std::filesystem::path(recordDataDir()) / "content" / "digimon.json").string());
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &ref) != 0) return fail(err, "cannot read content/digimon.json");
    }
    for (const int id : {3, 4}) {
        RecordDoc d;
        if (!d.open("", ContentType::Digimon, "dw3:digimon/" + std::to_string(id), &b.content, why)) return fail(err, "open original Digimon " + std::to_string(id) + ": " + why);
        const MechSummary s = mechSummary(d);
        const size_t wantStats = d.partnerFacet() ? 6 : 5; // a partner form has six stats, an enemy five (no charisma)
        if (s.stats.size() != wantStats || s.resistances.size() != 7) return fail(err, "the summary of " + std::to_string(id) + " has " + std::to_string(s.stats.size()) + " stats and " + std::to_string(s.resistances.size()) + " resistances");
        for (const MechSummaryRow &r : s.stats) {
            long v = exported(ref, id, r.field), g = 0;
            if ((id == 3 && (!digimonExtFieldOf(id, r.field.c_str(), &g) || g != v)) || v < 0 || v != r.original || v != r.result) return fail(err, std::to_string(id) + " " + r.field + ": the summary shows " + std::to_string(r.result) + " but the game's table has " + std::to_string(v));
            if (r.about.empty() || r.label.empty()) return fail(err, r.field + " has no label or hover");
        }
        for (int i = 0; i < 7; i++) {
            const MechSummaryRow &r = s.resistances[static_cast<size_t>(i)];
            long v = exported(ref, id, r.field), g = 0;
            if (r.field != "resistances." + std::to_string(i) || (id == 3 && (!digimonExtFieldOf(id, r.field.c_str(), &g) || g != v)) || v < 0 || v != r.result || v != r.original) return fail(err, std::to_string(id) + " " + r.field + ": the summary disagrees with the game's table");
            if (r.label != mechElementName(i) || !r.resistance || r.about != mechAttributeAbout(r.field)) return fail(err, r.field + " is not named or explained as element " + mechElementName(i));
        }
        const long fam = exported(ref, id, "family");
        if (fam < 0 || s.family != fam || s.familyAbout != mechFamilyAbout(static_cast<int>(fam))) return fail(err, std::to_string(id) + ": the family chip is not the record's family");
        if (id == 3 && (s.stats[0].label != std::string(tr("Strength")) || s.family != 2 || s.resistances[0].original != 130)) return fail(err, "Agumon: expected Strength first, family 2 and fire resistance 130 (the record the form shows)");
        if (id == 4 && s.stats[0].field != "stats.attack") return fail(err, "an enemy's first stat should be stats.attack");
        std::printf("mechanics: Digimon %d summary: %zu stats, 7 resistances, family %d, equal to the game's table\n", id, s.stats.size(), s.family);
    }

    extJsonFree(&ref);

    // 5. a mod's change shows beside the original (a new Digimon based on Agumon whose fire resistance is raised)
    const std::string mod = "betamon-pack", key = "mech-probe", full = mod + ":" + key;
    if (contentAt(b.content, ContentType::Digimon, mod, full) == nullptr) {
        if (!recordCreate(mod, ContentType::Digimon, 3, key, why)) return fail(err, "New Digimon: " + why);
        rescan();
    }
    RecordDoc m;
    if (!m.open(mod, ContentType::Digimon, full, &b.content, why)) return fail(err, "open the probe Digimon: " + why);
    const int fFire = m.fieldOf("resistances.0"), fFam = m.fieldOf("family");
    if (fFire < 0 || fFam < 0 || !m.setField(fFire, "200", why) || !m.setField(fFam, "3", why)) return fail(err, "set the probe's fire resistance and family: " + why);
    const MechSummary c = mechSummary(m);
    if (c.resistances.size() != 7 || c.resistances[0].original != 130 || c.resistances[0].result != 200 || c.resistances[1].result != c.resistances[1].original) return fail(err, "the changed resistance does not show 200 beside the original 130");
    if (c.family != 3 || c.originalFamily != 2 || c.familyAbout != mechFamilyAbout(3)) return fail(err, "the changed family does not show 3 beside the original 2");
    m.close();
    std::printf("mechanics: a mod's change shows: fire resistance 200 (was 130), family 3 (was 2)\n");

    // 6. digivolutions: the entries equal the table the shim merges (352 rows), the names are the game's forms, the requirement words follow the notes of evolutions.json
    const MechEvolutions &e = mechEvolutions();
    TableDoc t;
    if (!t.open("", "evolutions", &b.content, why)) return fail(err, "open the evolutions table: " + why);
    const int fDig = col(t, "digimon"), fN1 = col(t, "need1"), fL1 = col(t, "need1Level"), fN2 = col(t, "need2"), fL2 = col(t, "need2Level"), fSt = col(t, "stat"), fVal = col(t, "value");
    if (!e.ok || e.rows.size() != 352 || t.rows() != 352 || fDig < 0 || fN1 < 0 || fL1 < 0 || fN2 < 0 || fL2 < 0 || fSt < 0 || fVal < 0) return fail(err, "the evolutions are not 352 rows (8 partners x 44 entries)");
    int used = 0;
    for (const MechEvoRow &r : e.rows) {
        const int row = t.rowOfKey(std::to_string(r.partner * 100 + r.entry));
        if (row < 0 || t.result(row, fDig) != r.form || t.result(row, fN1) != r.need1 || t.result(row, fL1) != r.need1Level || t.result(row, fN2) != r.need2 || t.result(row, fL2) != r.need2Level || t.result(row, fSt) != r.stat || t.result(row, fVal) != r.value)
            return fail(err, "evolution entry " + std::to_string(r.partner * 100 + r.entry) + " differs from the table");
        if (r.form > 0) used++;
    }
    if (used != e.used || used == 0) return fail(err, "the count of used entries is not the table's");
    if (mechFormName(1) != "Kotemon" || mechFormName(9) != "Dinohumon" || mechFormName(0) != "" || mechFormName(53) != "") return fail(err, "the form names are not the game's (row + 1: 1 Kotemon, 9 Dinohumon, 53 a placeholder)");
    const MechEvoRow &first = e.rows[0]; // partner 0 entry 0: Dinohumon at level 5 (stat 7 = the level, value 5)
    if (first.form != 9 || first.stat != 7 || first.value != 5 || mechEvoNeeds(first) != trf("%s %d or more", mechStatByNumber(7).c_str(), 5) || mechStatByNumber(7) != std::string(tr("Level"))) return fail(err, "the first entry of partner 0 is not 'Dinohumon: Level 5 or more'");
    MechEvoRow made = first;
    made.need1 = 9;
    made.need1Level = 20;
    made.stat = 8;
    made.value = 200;
    if (mechEvoNeeds(made) != trf("%s at level %d", "Dinohumon", 20) + ", " + trf("%s %d or more", trf("%s resistance", mechElementName(0)).c_str(), 200)) return fail(err, "the requirement words of a form plus a resistance are wrong: " + mechEvoNeeds(made));
    std::printf("mechanics: %zu evolution entries (%d used) equal the table; first entry: %s -> %s\n", e.rows.size(), used, mechEvoNeeds(first).c_str(), mechFormName(first.form).c_str());

    // 7. gyms: costs, gains and the trainings equal the tables; a resistance training says what it also does
    const MechGyms &g = mechGyms();
    TableDoc tc, tg, tt;
    if (!tc.open("", "gym_intensity_costs", &b.content, why) || !tg.open("", "gym_stat_gains", &b.content, why) || !tt.open("", "gym_trainings", &b.content, why)) return fail(err, "open the gym tables: " + why);
    if (!g.ok || col(tc, "cost") < 0 || col(tg, "base") < 0 || col(tg, "range") < 0 || col(tt, "id") < 0) return fail(err, "the gym tables did not read");
    for (int i = 0; i < 3; i++)
        if (g.cost[i] != tc.result(tc.rowOfKey(std::to_string(i)), col(tc, "cost"))) return fail(err, "intensity " + std::to_string(i) + " costs " + std::to_string(g.cost[i]) + " in the guide, not the table's");
    if (g.cost[0] != 1 || g.cost[1] != 5 || g.cost[2] != 10) return fail(err, "the original intensities cost 1, 5 and 10 TP (gym_intensity_costs)");
    for (int i = 0; i < 12; i++) {
        const int r = tg.rowOfKey(std::to_string(i));
        if (g.statGain[i].base != tg.result(r, col(tg, "base")) || g.statGain[i].range != tg.result(r, col(tg, "range"))) return fail(err, "stat gain column " + std::to_string(i) + " differs from the table");
    }
    int wanted = 0;
    for (int r = 0; r < tt.rows(); r++) wanted += tt.result(r, col(tt, "id")) != 0;
    if (static_cast<int>(g.trainings.size()) != wanted || wanted == 0) return fail(err, "the guide lists " + std::to_string(g.trainings.size()) + " trainings, the table " + std::to_string(wanted));
    const MechTraining *heat = nullptr, *water = nullptr;
    for (const MechTraining &x : g.trainings) {
        if (x.gym == 1 && x.slot == 8) heat = &x;
        if (x.gym == 1 && x.slot == 9) water = &x;
    }
    if (heat == nullptr || water == nullptr || heat->label != "Heat Tolerance" || heat->stat != 8 || heat->other != 16) return fail(err, "gym 1 slot 8 should be Heat Tolerance (stat 8, other 16)");
    if (mechTrainingEffect(*heat) != trf("Raises %s", trf("%s resistance", mechElementName(0)).c_str()) + "; " + tr("also raises the maximum MP")) return fail(err, "the effect of Heat Tolerance is not 'raises fire resistance; also raises the maximum MP': " + mechTrainingEffect(*heat));
    if (mechTrainingEffect(*water) != trf("Raises %s", trf("%s resistance", mechElementName(1)).c_str()) + "; " + trf("may lower %s", mechStatByNumber(2).c_str())) return fail(err, "the effect of Water Tolerance is wrong: " + mechTrainingEffect(*water));
    std::printf("mechanics: %zu trainings in %zu gyms, costs %d/%d/%d TP equal the tables; \"%s\": %s\n", g.trainings.size(), g.gymNumbers.size(), g.cost[0], g.cost[1], g.cost[2], heat->label.c_str(), mechTrainingEffect(*heat).c_str());

    std::printf("studio: mechanics script ok\n");
    return true;
}
