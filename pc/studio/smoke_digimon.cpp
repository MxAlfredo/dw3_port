// The headless proof of the Digimon and enemy form; see smoke_digimon.h.
#include "smoke_digimon.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "i18n.h"
#include "records_model.h"
#include "table_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/digimon_ext.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string readAll(const std::string &path) { return recordReadFile(path); }

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

// True when `why` is the message made from the format `source` in the Studio's language: the longest stretch between the format's % specifiers, translated,
// is in it (the specifiers hold names and numbers the proof does not repeat).
bool said(const std::string &why, const char *source) {
    const std::string text = tr(source);
    std::string best, cur;
    for (size_t i = 0; i <= text.size(); i++) {
        if (i == text.size() || text[i] == '%') {
            if (cur.size() > best.size()) best = cur;
            cur.clear();
            while (i + 1 < text.size() && std::isalpha(static_cast<unsigned char>(text[i + 1]))) i++;
            if (i + 1 < text.size() && text[i + 1] == 'l') i++;
            continue;
        }
        cur += text[i];
    }
    return why.find(best) != std::string::npos;
}


bool namesRange(const std::string &why, long lo, long hi) {
    const size_t a = why.find(std::to_string(lo));
    return a != std::string::npos && why.find(std::to_string(hi), a + 1) != std::string::npos;
}

bool anyLine(const std::vector<std::string> &lines, const std::string &part) {
    for (const std::string &l : lines)
        if (contains(l, part)) return true;
    return false;
}

} // namespace

bool runDigimonTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack";
    std::string why;
    RecordDoc probe;
    const bool disc = probe.hasDisc();
    std::printf("digimon: the loader %s the disc's battle table and fighters file\n", disc ? "has" : "does NOT have");

    // 1. the base picker lists names: every original except the empty placeholder rows, found by name or number
    const std::vector<RecordBase> all = recordBaseChoices(b.content, ContentType::Digimon, "");
    if (all.size() < 240 || all.size() > 248) return fail(err, "the base picker lists " + std::to_string(all.size()) + " Digimon");
    for (const RecordBase &r : all)
        if (r.title.size() < 2) return fail(err, "Digimon " + std::to_string(r.id) + " is listed with the name \"" + r.title + "\"");
    bool agumon = false, betamon = false;
    for (const RecordBase &r : recordBaseChoices(b.content, ContentType::Digimon, "AGUMON")) agumon = agumon || (r.id == 3 && r.title == "Agumon");
    for (const RecordBase &r : recordBaseChoices(b.content, ContentType::Digimon, "4 betamon")) betamon = betamon || (r.id == 4 && r.title == "Betamon");
    if (!agumon || !betamon) return fail(err, "the base picker does not find Agumon (3) or Betamon (4) by name and number");
    std::printf("digimon: base picker: %zu Digimon (3 = Agumon, 4 = Betamon)\n", all.size());

    // 2. an original opens read-only; its values are the game's own table (the shim's, an independent source of the export's)
    RecordDoc d;
    if (!d.open("", ContentType::Digimon, "dw3:digimon/3", &b.content, why)) return fail(err, "open original Digimon 3: " + why);
    if (d.editable() || !d.partnerFacet() || d.text(0, 0) != "Agumon" || d.refs() != 6) return fail(err, "an original partner form must open read-only with its name and six skill slots");
    int compared = 0;
    for (int f = 0; f < d.fields(); f++) {
        long v = 0;
        if (!digimonExtFieldOf(3, d.field(f).name.c_str(), &v)) return fail(err, "the shim has no value for " + d.field(f).name);
        if (v != d.original(f)) return fail(err, d.field(f).name + ": the form shows " + std::to_string(d.original(f)) + " but the game's table has " + std::to_string(v));
        compared++;
    }
    const int fHp = d.fieldOf("hp");
    if (fHp < 0 || d.original(fHp) != 160 || d.setField(fHp, "5", why)) return fail(err, "Agumon's HP is not 160 or an original accepted an edit");
    if (d.ref(5).original != "dw3:tech/68" && d.ref(5).original.empty()) return fail(err, "Agumon has no technique in slot 6");
    d.close();
    std::printf("digimon: original Agumon: %d fields equal the game's table, read-only\n", compared);

    // 3. New Digimon: refused for a bad key, an original's folder name, a base that is not a Digimon, a taken key; made from a partner base
    const std::string key = recordSuggestKey(mod, ContentType::Digimon, "Test Agumon", 3);
    if (key != "test-agumon") return fail(err, "the suggested key is " + key);
    if (recordCreate("training-field", ContentType::Digimon, 3, key, why) || !said(why, "%s is not a content mod: set \"kind\": \"content\" in its mod.json to add items, techniques or cards")) return fail(err, "a mod that is not a content mod was accepted: " + why);
    if (recordCreate(mod, ContentType::Digimon, 3, "Bad Key", why)) return fail(err, "a bad key was accepted");
    if (recordCreate(mod, ContentType::Digimon, 3, "d003", why) || !said(why, "a key of d and three digits is an original Digimon's folder (it changes that Digimon), never a new one: pick another key")) return fail(err, "an original's folder name was accepted as a new Digimon: " + why);
    if (recordCreate(mod, ContentType::Digimon, 9999, key, why) || recordCreate(mod, ContentType::Digimon, 2, key, why)) return fail(err, "a base that is not an original Digimon was accepted");
    if (!recordCreate(mod, ContentType::Digimon, 3, key, why)) return fail(err, "New Digimon: " + why);
    if (recordCreate(mod, ContentType::Digimon, 3, key, why)) return fail(err, "a taken key was accepted");
    rescan();
    const std::string full = mod + ":" + key;
    if (contentAt(b.content, ContentType::Digimon, mod, full) == nullptr) return fail(err, full + " is not listed in the content index after New Digimon");
    if (!d.open(mod, ContentType::Digimon, full, &b.content, why)) return fail(err, "open the new Digimon: " + why);
    if (!d.editable() || d.changed() || d.baseId() != 3 || d.baseName() != "Agumon" || d.text(0, 0) != "Test agumon" || !d.partnerFacet()) return fail(err, "the new Digimon is not a clean copy of its base");
    std::printf("digimon: New Digimon %s based on 3 \"%s\": %d fields, %d references\n", full.c_str(), d.baseName().c_str(), d.fields(), d.refs());

    // 4. the ranges and references are the shim's: refused with the range (or the reason) named, nothing changes
    const int fStr = d.fieldOf("stats.strength"), fFam = d.fieldOf("family"), fRes = d.fieldOf("resistGrowth.0"), fLv = d.fieldOf("skills.1.level");
    if (fStr < 0 || fFam < 0 || fRes < 0 || fLv < 0 || fHp < 0) return fail(err, "the form lacks stats.strength, family, resistGrowth.0, skills.1.level or hp");
    if (d.setField(fHp, "256", why) || !namesRange(why, 0, 255)) return fail(err, "an HP of 256 was accepted or its message lacks the range: " + why);
    std::printf("digimon: out of range refused: %s\n", why.c_str());
    if (d.setField(fStr, "1000", why) || !namesRange(why, 0, 999)) return fail(err, "a strength of 1000 was accepted: " + why);
    if (d.setField(fRes, "0", why) || !namesRange(why, 1, 5)) return fail(err, "a resistance growth of 0 was accepted: " + why);
    if (d.setField(fLv, "100", why) || !namesRange(why, 1, 99)) return fail(err, "a skill level of 100 was accepted: " + why);
    if (d.setField(fFam, "99", why) || !said(why, "%ld is not a value any original %s has: pick one from the list")) return fail(err, "a family no original has was accepted: " + why);
    if (d.fields() <= 40 || d.field(fFam).allowed.empty() || d.changed()) return fail(err, "family has no list of allowed values, or a refusal changed the form");
    if (d.setRef(0, "dw3:tech/9999", why) || !said(why, "not a technique: 0, 1 to %d, \"dw3:tech/<id>\" or \"<mod>:<key>\"")) return fail(err, "a technique that does not exist was accepted: " + why);
    if (d.setRef(0, "nobody:nothing", why)) return fail(err, "a technique of a mod that does not exist was accepted");
    if (d.setDonor(1, "dw3:digimon/4", why) || !said(why, "a model donor must be an original partner form (it has the layout of this kind)")) return fail(err, "an enemy was accepted as the donor of a partner form: " + why);
    std::printf("digimon: reference refused: %s\n", why.c_str());

    // 4b. a technique the model cannot animate is not offered and is refused (digimon_ext.c techFits / tech_ext.c firstMissingSlot: script in the
    // model's scriptSlots; a partner's script 5 also needs 6 and 8); an enemy's normal attack (SKLNAM "a", the game says "Attack!") is hidden for a partner
    if (d.techFits("dw3:tech/137") || !d.techFits("dw3:tech/53")) return fail(err, "Agumon (no script slot 9) fits Flame Ball (script 9) or not Hot Head (script 11)");
    if (d.setRef(0, "dw3:tech/137", why) || !said(why, "its model (%s, %d) has no script slot %d to animate it (the technique's animation is script %d)")) return fail(err, "a technique Agumon's model cannot animate was accepted: " + why);
    std::printf("digimon: technique refused: %s\n", why.c_str());
    if (!recordEnemyNormalAttack(225) || recordEnemyNormalAttack(53)) return fail(err, "technique 225 (Betamon's normal attack) or 53 (Hot Head) is classed wrong");
    if (d.techOffered("dw3:tech/225", false) || !d.techOffered("dw3:tech/225", true) || d.techOffered("dw3:tech/137", true) || !d.techOffered("dw3:tech/53", false))
        return fail(err, "the partner's technique list does not hide normal attacks (unless asked) and techniques its model cannot animate");
    std::printf("digimon: techniques offered by the model's script slots; normal attacks of enemies hidden for a partner\n");

    // 5. edit with accepted values, Save, and the game's loader on the saved file
    if (!d.setField(fHp, "77", why) || !d.setField(fStr, "123", why) || !d.setField(fLv, "12", why) || !d.setField(fFam, std::to_string(d.field(fFam).allowed[0]), why)) return fail(err, "an accepted value was refused: " + why);
    if (!d.setRef(0, "dw3:tech/53", why)) return fail(err, "technique 53 refused: " + why);
    d.setText(0, 2, "Agumon de prueba");
    d.setText(1, 0, "A test partner.");
    if (!d.changed()) return fail(err, "an edited form says it has no changes");
    const std::string path = d.file();
    {   // a member the form does not edit stays: add one to the file by hand, as a modder's evolution or notes
        std::string text = readAll(path);
        const size_t at = text.rfind('}');
        text = text.substr(0, at) + ",\n  \"notes\": {\"keep\": \"me\"}\n}\n";
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        if (!d.open(mod, ContentType::Digimon, full, &b.content, why)) return fail(err, "reopen with a hand-made member: " + why);
        d.setField(d.fieldOf("hp"), "77", why), d.setField(d.fieldOf("stats.strength"), "123", why), d.setField(d.fieldOf("skills.1.level"), "12", why);
        d.setField(d.fieldOf("family"), std::to_string(d.field(d.fieldOf("family")).allowed[0]), why);
        d.setRef(0, "dw3:tech/53", why);
        d.setText(0, 2, "Agumon de prueba");
        d.setText(1, 0, "A test partner.");
    }
    if (!d.save(why)) return fail(err, "Save: " + why);
    const std::string saved = readAll(path);
    for (const char *part : {"\"format\": \"digimon-digimon-v1\"", "\"base\": \"dw3:digimon/3\"", "\"hp\": 77", "\"strength\": 123", "\"tech\": \"dw3:tech/53\"", "\"level\": 12", "\"es-419\": \"Agumon de prueba\"", "\"keep\": \"me\""})
        if (!contains(saved, part)) return fail(err, "the saved file lacks " + std::string(part) + ":\n" + saved);
    if (contains(saved, "\"mp\"") || contains(saved, "\"statGrowth\"")) return fail(err, "the saved file holds values the mod did not change");
    ExtJson j = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(saved.data()), saved.size(), &j) != 0) return fail(err, "the saved file is not valid JSON");
    extJsonFree(&j);
    if (!d.checked()) return fail(err, "Save did not run the loader");
    if (disc) {
        if (!d.loaded() || !d.problems().empty()) return fail(err, "the game's loader did not take the new partner form: " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
        std::printf("digimon: new partner form saved and loaded by the game's loader, 0 lines about it\n");
    } else {
        if (d.discNote().empty() || d.loaded()) return fail(err, "without a disc the form must say what it could not check");
        std::printf("digimon: no disc: Save wrote the file and the form says: %s\n", d.discNote().c_str());
    }
    // a record the loader would refuse: a technique the file names that no mod defines is rejected when the file is loaded (the form already refuses it above); here the loader's
    // own verdict on a hand-made bad value is shown the same way
    {
        std::string text = readAll(path);
        const size_t at = text.find("\"hp\": 77");
        if (at == std::string::npos) return fail(err, "the saved file lost hp");
        text.replace(at, 8, "\"hp\": 700");
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        RecordDoc bad;
        if (!bad.open(mod, ContentType::Digimon, full, &b.content, why)) return fail(err, "open a file with hp 700: " + why);
        if (!anyLine(bad.problems(), "\"hp\"") || bad.problems().empty()) return fail(err, "a file with hp 700 opens without saying the game does not accept it");
        std::printf("digimon: a hand-made hp of 700 is flagged on open: %s\n", bad.problems()[0].c_str());
        std::ofstream(path, std::ios::binary | std::ios::trunc) << saved;
    }
    d.close();

    // 6. an enemy: New Digimon from Betamon (4), a technique and an item by name, the donors of its model
    RecordDoc e;
    const std::string ekey = recordSuggestKey(mod, ContentType::Digimon, "Test Betamon", 4);
    if (!recordCreate(mod, ContentType::Digimon, 4, ekey, why)) return fail(err, "New enemy: " + why);
    rescan();
    const std::string efull = mod + ":" + ekey;
    if (!e.open(mod, ContentType::Digimon, efull, &b.content, why)) return fail(err, "open the new enemy: " + why);
    if (e.partnerFacet() || e.refs() != 4 || e.fieldOf("itemChance") < 0 || e.fieldOf("stats.attack") < 0 || e.fieldOf("hp") >= 0) return fail(err, "an enemy must have techs, an item, itemChance and the five enemy stats and no HP");
    if (e.setRef(0, "0", why) || !said(why, "the first technique cannot be empty")) return fail(err, "the first technique of an enemy was allowed to be empty: " + why);
    if (!e.setRef(1, "dw3:tech/393", why) || !e.setRef(3, "dw3:item/43", why) || !e.setField(e.fieldOf("itemChance"), "512", why)) return fail(err, "enemy references refused: " + why);
    if (e.setRef(3, "dw3:item/9999", why) || !said(why, "not an item: 0, 1 to 402, \"dw3:item/<id>\" or \"<mod>:<key>\"")) return fail(err, "an item that does not exist was accepted: " + why);
    if (!e.setDonor(0, "dw3:digimon/4", why) || !e.setDonor(1, "dw3:digimon/4", why)) return fail(err, "an enemy donor was refused: " + why);
    if (e.setDonor(2, "dw3:digimon/3", why)) return fail(err, "a partner form was accepted as the donor of an enemy");
    if (!e.save(why)) return fail(err, "Save enemy: " + why);
    const std::string esaved = readAll(e.file());
    for (const char *part : {"\"model\": {", "\"from\": \"dw3:digimon/4\"", "\"techs\": {", "\"2\": \"dw3:tech/393\"", "\"item\": \"dw3:item/43\"", "\"itemChance\": 512"})
        if (!contains(esaved, part)) return fail(err, "the saved enemy lacks " + std::string(part) + ":\n" + esaved);
    if (disc) {
        if (!e.loaded()) return fail(err, "the game's loader did not take the new enemy: " + (e.problems().empty() ? std::string("not loaded") : e.problems()[0]));
        std::printf("digimon: new enemy saved and loaded by the game's loader (model donors 4/4), %zu lines about it\n", e.problems().size());
    } else {
        std::printf("digimon: no disc: the enemy was written, the loader's enemy and model checks were skipped\n");
    }
    if (disc) { // the loader's verdict reaches the form: a member the game does not know is kept by Save and reported by the loader with the record's name
        std::string text = readAll(e.file());
        const size_t at = text.rfind('}');
        text = text.substr(0, at) + ",\n  \"bogusfield\": 5\n}\n";
        std::ofstream(e.file(), std::ios::binary | std::ios::trunc) << text;
        RecordDoc v;
        if (!v.open(mod, ContentType::Digimon, efull, &b.content, why) || !v.save(why)) return fail(err, "save with an unknown member: " + why);
        if (!contains(readAll(v.file()), "bogusfield") || !anyLine(v.problems(), "bogusfield")) return fail(err, "the loader's line about an unknown member did not reach the form (problems: " + std::to_string(v.problems().size()) + ")");
        std::printf("digimon: the loader's line reaches the form: %s\n", v.problems()[0].c_str());
    }
    e.close();

    // 7. a change of an original (the folder d004): read, edited, saved under "enemy", the rest of the file kept
    {
        const std::string dir = (fs::path(recordModDir(mod)) / "digimon" / "d004").string();
        std::error_code ec;
        fs::create_directories(dir, ec);
        std::ofstream(dir + "/digimon.json", std::ios::binary | std::ios::trunc) << "{\n  \"format\": \"digimon-digimon-v1\",\n  \"name\": \"d004\",\n  \"enemy\": {\n    \"stats\": {\"defense\": 120},\n    \"item\": \"dw3:item/43\",\n    \"itemChance\": 1023\n  },\n  \"notes\": \"mine\"\n}\n";
        rescan();
        RecordDoc c;
        if (!c.open(mod, ContentType::Digimon, mod + ":d004", &b.content, why)) return fail(err, "open the change of Betamon: " + why);
        const int fDef = c.fieldOf("stats.defense"), fChance = c.fieldOf("itemChance");
        if (!c.changesOriginal() || c.partnerFacet() || c.baseId() != 4 || fDef < 0 || !c.hasChange(fDef) || c.result(fDef) != 120 || c.original(fDef) != 60 || c.result(fChance) != 1023) return fail(err, "the change of an original did not read back (defense 120 over 60, itemChance 1023)");
        if (c.ref(3).value != "dw3:item/43" || c.ref(3).name != "item") return fail(err, "the change's item did not read back");
        std::printf("digimon: change of original d004 read: defense %ld (original %ld), itemChance %ld\n", c.result(fDef), c.original(fDef), c.result(fChance));
        if (!c.setField(fDef, "130", why) || !c.save(why)) return fail(err, "Save the change: " + why);
        const std::string csaved = readAll(c.file());
        if (!contains(csaved, "\"enemy\": {") || !contains(csaved, "\"defense\": 130") || !contains(csaved, "\"notes\": \"mine\"") || contains(csaved, "\"base\"") || contains(csaved, "\"title\"")) return fail(err, "the saved change is not an original's change:\n" + csaved);
        if (!c.loaded() && disc) return fail(err, "the loader did not take the change of an original: " + (c.problems().empty() ? std::string("not loaded") : c.problems()[0]));
        c.close();
    }

    // 8. where it appears: Betamon (4) is in the game's encounters, a mod's table places "river-megaseadramon"
    {
        RecordDoc o;
        if (!o.open("", ContentType::Digimon, "dw3:digimon/4", &b.content, why)) return fail(err, "open original Betamon: " + why);
        const std::vector<RecordDoc::Appearance> ap = o.appearances();
        if (ap.empty()) return fail(err, "Betamon appears in no encounter of the game's tables");
        std::printf("digimon: Betamon appears in %zu encounter slots of the game (first: encounter %s, %s%s%s)\n", ap.size(), ap[0].encounter.c_str(), ap[0].slot.c_str(),
                    ap[0].stages.empty() ? "" : ", stages ", ap[0].stages.c_str());
        RecordDoc r;
        if (r.open(mod, ContentType::Digimon, mod + ":river-megaseadramon", &b.content, why)) {
            bool mine = false;
            for (const RecordDoc::Appearance &a : r.appearances()) mine = mine || a.source == mod;
            if (!mine) return fail(err, "river-megaseadramon is placed by betamon-pack's encounter but the form does not list it");
            std::printf("digimon: river-megaseadramon is placed in %zu encounter slot(s) of betamon-pack\n", r.appearances().size());
        }
    }

    // 9. the table editor names the Digimon: the fighter of an enemy row, the enemies of an encounter
    {
        TableDoc t;
        if (!t.open("", "field_enemies", &b.content, why)) return fail(err, "open field_enemies: " + why);
        int fFighter = -1;
        for (int f = 0; f < t.fields(); f++)
            if (t.field(f).name == "fighter") fFighter = f;
        if (fFighter < 0 || t.valueName(fFighter, 4) != "Betamon") return fail(err, "the table editor does not name fighter 4 (Betamon)");
        TableDoc q;
        if (!q.open("", "field_encounters", &b.content, why)) return fail(err, "open field_encounters: " + why);
        int fe1 = -1;
        for (int f = 0; f < q.fields(); f++)
            if (q.field(f).name == "enemy1") fe1 = f;
        int named = 0;
        for (int r = 0; fe1 >= 0 && r < q.rows(); r++) named += !q.valueName(fe1, q.original(r, fe1)).empty();
        if (fe1 < 0 || named == 0) return fail(err, "the table editor names no enemy of any encounter");
        std::printf("digimon: table editor names: fighter 4 = Betamon; %d encounters name their first enemy\n", named);
    }
    std::printf("studio: digimon script ok\n");
    return true;
}
