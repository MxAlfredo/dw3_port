// The headless proof of the partner form and the wizards; see smoke_partners.h.
#include "smoke_partners.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "i18n.h"
#include "mechanics.h"
#include "partner_editor.h"
#include "partner_model.h"
#include "record_editor.h"
#include "table_model.h"

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

bool anyLine(const std::vector<std::string> &lines, const std::string &part) {
    for (const std::string &l : lines)
        if (contains(l, part)) return true;
    return false;
}

void writeText(const std::string &path, const std::string &text) { std::ofstream(path, std::ios::binary | std::ios::trunc) << text; }

// The checklist labels, as the wizard words them (partner_model.cpp), so a step is found by the text it has in the Studio's language.
const char *const kStepLabels[] = {
    "Forms: one folder digimon/<form>/ for each form the partner starts as or learns",
    "Partner: partners/<key>/partner.json taken by the loader",
    "Evolution links: at least one form it learns, with its requirements",
    "Texts: the English name and the other languages' names",
    "Starter team: three partners, taken by the loader",
    "Unlock quest: two rows of tables/special_conditions.json with the partner's name",
    "Art: portrait.png, icon.png and field/ in the partner's folder",
    "Balance: compare every form with the eight originals",
    "Test: the validator over the whole mod, then play a form",
    "Created: digimon/<key>/digimon.json in the mod",
    "Named: the English name (and the other languages' names)",
    "Model by reference: the four donors (template, model, motions, effects)",
    "Techniques: the first one is never empty",
    "Loader: the game's loader takes it with no line about it",
    "Placed: at least one encounter uses it",
};

// The step whose label begins with `word` ("Forms", "Partner:") once its source text is translated: the label is the whole sentence, so the head is looked up
// in the table above and the label compared to tr() of it.
const PackStep *stepWith(const std::vector<PackStep> &steps, const std::string &wordIn) {
    std::string word = wordIn;
    if (!word.empty() && word.back() == ':') word.pop_back();
    for (const char *full : kStepLabels) {
        const std::string head(full, std::strchr(full, ':') - full);
        if (head != word) continue;
        for (const PackStep &s : steps)
            if (s.label == tr(full)) return &s;
        return nullptr;
    }
    return nullptr;
}

const char *stateWord(PackStep::State s) { return s == PackStep::Done ? "done" : s == PackStep::Pending ? "pending" : "manual"; }

void printSteps(const char *what, const std::vector<PackStep> &steps) {
    for (const PackStep &s : steps) std::printf("partners: %s [%s] %s%s%s\n", what, stateWord(s.state), s.label.c_str(), s.state == PackStep::Done ? "" : " -- ", s.state == PackStep::Done ? "" : s.detail.c_str());
}

} // namespace

bool runPartnersTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack";
    std::string why;
    RecordDoc probe;
    const bool disc = probe.hasDisc();
    std::printf("partners: the loader %s the disc's battle table and fighters file\n", disc ? "has" : "does NOT have");

    // 0. W35e: a technique row's label is its name: no "dw3:" reference in it (the reference is for the tooltip)
    {
        const std::string hot = recordRefTitle(b.content, true, "dw3:tech/53");
        if (hot.empty() || contains(hot, "dw3:") || contains(hot, "(") || recordRefTitle(b.content, true, "53") != hot) return fail(err, "a technique's row label must be its name only, got \"" + hot + "\"");
        const std::string own = recordRefTitle(b.content, true, mod + ":spark-bubble");
        if (own.rfind("dw3:", 0) == 0 || contains(own, "(")) return fail(err, "a mod technique's row label must be its name only, got \"" + own + "\"");
        std::printf("partners: technique row labels read as names (%s, %s)\n", hot.c_str(), own.c_str());
    }

    // 1. the eight originals, by disc number, named; one opens read-only
    const std::vector<PartnerChoice> originals = partnerOriginalChoices();
    if (originals.size() != 8 || originals[0].ref != "dw3:partner/0" || originals[7].ref != "dw3:partner/7") return fail(err, "the original partners are not eight, numbered 0..7");
    bool veemon = false;
    for (const PartnerChoice &c : originals) veemon = veemon || (c.ref == "dw3:partner/4" && c.title == "Veemon");
    if (!veemon) return fail(err, "partner 4 is not named Veemon");
    PartnerDoc d;
    if (!d.open("", "veemon", false, &b.content, why)) return fail(err, "open original Veemon: " + why);
    if (d.editable() || d.base() != "dw3:partner/4" || d.firstForm().empty() || d.title() != "Veemon" || !d.treeNodes().empty()) return fail(err, "an original partner must open read-only, named, with its first form and no tree");
    std::string w;
    if (d.save(w)) return fail(err, "an original partner was evoSaved");
    std::printf("partners: original Veemon (partner 4) read-only, first form %s\n", partnerFormTitle(b.content, d.firstForm()).c_str());
    // 1b. an original partner's evolution list: its 44 entries of tables/evolutions.json, edited as the table editor does
    if (!d.hasEvoTable() || d.evoTableEditable()) return fail(err, "an original partner opens with its list read-only");
    const PartnerDoc::Slot v0 = d.evoSlot(0), v1 = d.evoSlot(1);
    if (v0.form <= 0 || v1.form <= 0 || v0.form == v1.form) return fail(err, "Veemon's first entries are not two forms");
    if (!d.openEvoTable(mod, why) || !d.evoTableEditable()) return fail(err, "open the evolution list in the mod: " + why);
    if (d.setEvoSlot(0, PartnerDoc::Slot{v0.form, 0, 1, 0, 1, 7, 100000}, why) || !contains(why, "0")) return fail(err, "an out of range value was accepted");
    if (d.evoTableChanged()) return fail(err, "a refused slot changed the table");
    why.clear();
    if (!d.swapEvoSlots(0, 1, why) || !d.evoTableChanged() || d.evoSlot(0).form != v1.form || d.evoSlot(1).form != v0.form || !d.evoSlotEdited(0)) return fail(err, "swapping two entries did not show: " + why + " slot0=" + std::to_string(d.evoSlot(0).form) + " v1=" + std::to_string(v1.form) + " stat0=" + std::to_string(d.evoSlot(0).stat) + " lvl=" + std::to_string(d.evoSlot(0).need1Level) + " changed=" + std::to_string(d.evoTableChanged()) + " patch=" + d.evoTablePatch());
    PartnerDoc::Slot empty = d.evoSlot(5);
    empty.form = 0;
    if (!d.setEvoSlot(5, empty, why) || d.evoSlot(5).form != 0) return fail(err, "emptying an entry failed: " + why);
    if (!d.save(why)) return fail(err, "save the list: " + why);
    const std::string patchFile = d.evoTableFile();
    const PartnerDoc::Slot s0 = d.evoSlot(0), s1 = d.evoSlot(1), s5 = d.evoSlot(5);
    std::string evoSaved;
    {
        std::ifstream in(patchFile, std::ios::binary);
        evoSaved.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    d.close();
    fs::remove(patchFile);
    {   // the patch is the table editor's: the same cells set through a TableDoc give the same file
        TableDoc t;
        if (!t.open(mod, "evolutions", &b.content, why)) return fail(err, "open the table: " + why);
        const auto setRow = [&](int entry, const PartnerDoc::Slot &s) {
            const int r = t.rowOfKey(std::to_string(400 + entry));
            const char *names[] = {"digimon", "need1", "need1Level", "need2", "need2Level", "stat", "value"};
            const int vals[] = {s.form, s.need1, s.need1Level, s.need2, s.need2Level, s.stat, s.value};
            for (int k = 0; k < 7; k++)
                for (int f = 0; f < t.fields(); f++)
                    if (t.field(f).name == names[k]) t.setCell(r, f, "=" + std::to_string(vals[k]), why);
        };
        setRow(0, s0);
        setRow(1, s1);
        setRow(5, s5);
        // the file on disk is the patch of the three rows; the table editor, starting from the original, makes the same
            if (t.patchText() != evoSaved) return fail(err, "the patch from the form differs from the table editor's:\n" + evoSaved + "\nvs\n" + t.patchText());
    }
    writeText(patchFile, evoSaved);
    if (!d.open("", "veemon", false, &b.content, why) || !d.openEvoTable(mod, why)) return fail(err, "reopen the list: " + why);
    {
        if (d.evoSlot(0).form != v1.form || d.evoSlot(1).form != v0.form || d.evoSlot(5).form != 0) return fail(err, "the evoSaved list did not read back");
    }
    d.revertEvoSlot(0);
    d.revertEvoSlot(1);
    d.revertEvoSlot(5);
    if (d.evoSlot(0).form != v0.form || d.evoSlot(1).form != v1.form || d.evoSlotEdited(0) || !d.evoTableChanged()) return fail(err, "reverting the entries did not restore the game's own");
    if (!d.save(why)) return fail(err, "save the reverted list: " + why);
    std::error_code rmEc;
    fs::remove(patchFile, rmEc);
    std::printf("partners: Veemon's 44 entries edited through the table model: swap, empty, round trip, patch equal to the table editor's\n");
    // 1c. W34b: a row in the guide's words, and the named controls write the same fields as the table editor's cells (language independent: every word is built from the
    // same source texts with tr/trf, so the check holds in English and in Spanish)
    {
        const std::string who = "Veemon";
        if (evoSentence(who, 7, 5, {}) != trf("Raise %s to Lv. %d", who.c_str(), 5)) return fail(err, "a base level row (stat 7) is not 'Raise <partner> to Lv. N': " + evoSentence(who, 7, 5, {}));
        if (evoTierWord(7, 5, false) != tr("Champion") || evoTierWord(7, 20, false) != tr("Ultimate") || evoTierWord(7, 40, false) != tr("Mega") || !evoTierWord(7, 10, false).empty() || !evoTierWord(7, 5, true).empty() || !evoTierWord(4, 5, false).empty())
            return fail(err, "the tiers are Lv. 5 / 20 / 40 of a row with no source forms, and nothing else");
        if (evoSentence(who, 0, 1, {{"ExVeemon", 5}, {"Stingmon", 5}}) != trf("Raise both %s and %s to DV Lv. %d", "ExVeemon", "Stingmon", 5)) return fail(err, "two source forms at one DV level are not 'Raise both X and Y to DV Lv. N'");
        if (evoSentence(who, 0, 1, {{"Stingmon", 50}}) != trf("Raise %s to DV Lv. %d", "Stingmon", 50)) return fail(err, "one source form is not 'Raise X to DV Lv. N'");
        if (evoSentence(who, 0, 1, {{"ExVeemon", 5}, {"Stingmon", 9}}) != trf("Raise %s to DV Lv. %d", "ExVeemon", 5) + "; " + trf("Raise %s to DV Lv. %d", "Stingmon", 9)) return fail(err, "two source forms at different DV levels are two sentences");
        if (evoSentence(who, 4, 300, {}) != trf("Raise the %s attribute of %s to %d", tr("Wisdom"), who.c_str(), 300)) return fail(err, "an attribute row is not 'Raise the <attribute> attribute of <partner> to N': " + evoSentence(who, 4, 300, {}));
        if (evoAttributeName(9) != trf("%s resistance", mechElementName(1)) || evoAttributeName(7) != "" || evoAttributeName(8) != trf("%s resistance", mechElementName(0)) || evoAttributeName(14) != trf("%s resistance", mechElementName(6)))
            return fail(err, "attributes 8-14 are the seven resistances, Fire to Dark");
        if (evoSentence(who, 7, 20, {{"Seadramon", 5}}) != trf("Raise %s to Lv. %d", who.c_str(), 20) + "; " + trf("Raise %s to DV Lv. %d", "Seadramon", 5)) return fail(err, "a base level plus a source form is two sentences joined");
        // the controls: kind -> stat number, then the cell values; the patch must be the one the table editor's own cells give
        PartnerDoc::Slot s = d.evoSlot(10);
        s.form = v0.form;
        s.need1 = v1.form;
        s.need1Level = 5;
        s.need2 = 0;
        s.stat = evoStatForKind(kEvoBaseLevel, s.stat);
        s.value = 20;
        if (s.stat != 7 || evoKindOfStat(s.stat) != kEvoBaseLevel || !d.setEvoSlot(10, s, why)) return fail(err, "the 'base level' control did not write stat 7: " + why);
        PartnerDoc::Slot s2 = d.evoSlot(11);
        s2.form = v1.form;
        s2.need1 = v0.form;
        s2.need1Level = 50;
        s2.need2 = v1.form;
        s2.need2Level = 50;
        if (evoStatForKind(kEvoAttribute, 7) != 1) return fail(err, "switching from the base level to an attribute starts at Strength");
        s2.stat = evoStatForKind(kEvoAttribute, 4); // the attribute picked in the second combo
        s2.value = 300;
        if (evoKindOfStat(evoStatForKind(kEvoAttribute, 4)) != kEvoAttribute || evoStatForKind(kEvoAttribute, 4) != 4 || evoStatForKind(kEvoNothing, 4) != 0 || !d.setEvoSlot(11, s2, why)) return fail(err, "the 'attribute' control did not write the attribute: " + why);
        TableDoc t;
        if (!t.open(mod, "evolutions", &b.content, why)) return fail(err, "open the table for the controls: " + why);
        const auto setRow = [&](int entry, const PartnerDoc::Slot &x) {
            const int r = t.rowOfKey(std::to_string(400 + entry));
            const char *names[] = {"digimon", "need1", "need1Level", "need2", "need2Level", "stat", "value"};
            const int vals[] = {x.form, x.need1, x.need1Level, x.need2, x.need2Level, x.stat, x.value};
            for (int k = 0; k < 7; k++)
                for (int f = 0; f < t.fields(); f++)
                    if (t.field(f).name == names[k]) t.setCell(r, f, "=" + std::to_string(vals[k]), why);
        };
        setRow(10, s);
        setRow(11, s2);
        if (t.patchText() != d.evoTablePatch()) return fail(err, "the controls' patch differs from the table editor's cells:\n" + d.evoTablePatch() + "\nvs\n" + t.patchText());
        if (!contains(d.evoTablePatch(), "\"stat\": 7") && !contains(d.evoTablePatch(), "\"stat\":7")) return fail(err, "the patch has no stat 7 for the base level row: " + d.evoTablePatch());
        std::printf("partners: evolution rows in the guide's words: '%s' [%s]; '%s'; '%s'; controls write the table's own fields\n", evoSentence(who, s.stat, s.value, {}).c_str(), evoTierWord(7, 20, false).c_str(),
                    evoSentence(who, s2.stat, s2.value, {{"ExVeemon", 50}, {"Stingmon", 50}}).c_str(), evoSentence(who, 0, 1, {{"Stingmon", 50}}).c_str());
        d.revertEvoSlot(10);
        d.revertEvoSlot(11);
    }
    d.close();

    // 1b. a partner of a mod asked for by its short key ("betamon", as a screenshot flag or a script may) is the same partner: the game's loaders know it as "<mod>:betamon" (the red line of W38d's screenshot)
    if (disc) {
        if (!d.open(mod, "betamon", false, &b.content, why)) return fail(err, "open betamon by its short key: " + why);
        if (d.key() != mod + ":betamon" || !d.checked() || !d.loaded() || !d.problems().empty()) return fail(err, "Betamon opened by its short key is not the partner the loaders took: key " + d.key() + ", " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
        std::printf("partners: Betamon opened by its short key is \"%s\", taken by the loaders with 0 lines\n", d.key().c_str());
        d.close();
    }

    // 2. betamon-pack's Betamon: forms, links with requirements, the tree
    if (!d.open(mod, mod + ":betamon", false, &b.content, why)) return fail(err, "open betamon: " + why);
    if (!d.editable() || d.base() != "dw3:partner/3" || d.firstForm() != mod + ":betamon" || d.evolutions().size() != 46 || d.text(0, 2) != "Betamon") return fail(err, "Betamon did not read back (base 3, 46 links: the own line then the 44 forms in the shape of the original partners' lists)");
    const PartnerDoc::Evo &e2 = d.evolutions()[1];
    if (e2.digimon != mod + ":megaseadramon" || !e2.needs.empty() || e2.stat != "level" || e2.value != 20) return fail(err, "the second link (MegaSeadramon at the base level 20, no source form) did not read back");
    const std::vector<PartnerDoc::TreeNode> nodes = d.treeNodes();
    const std::vector<PartnerDoc::TreeEdge> edges = d.treeEdges();
    if (nodes.size() < 3 || edges.size() < 2 || nodes[0].depth != 0 || nodes[1].depth != 1 || nodes[2].depth != 1 || nodes[0].title != "Betamon") return fail(err, "the tree does not start Betamon -> Seadramon and MegaSeadramon (both at the base level): " + std::to_string(nodes.size()) + " nodes " + std::to_string(edges.size()) + " edges");
    if (edges[0].requirement != evoRequirementShort(7, 5) || !edges[0].needs.empty() || edges[1].requirement != evoRequirementShort(7, 20) || !edges[1].needs.empty())
        return fail(err, "the tree's requirements are not the data's: " + edges[0].requirement + " | " + edges[1].requirement + " | " + edges[1].needs); // the words of the stat and of "level" are the UI language's
    std::printf("partners: Betamon tree: %s -> %s [%s] -> %s [%s; %s]\n", nodes[0].title.c_str(), nodes[1].title.c_str(), edges[0].requirement.c_str(), nodes[2].title.c_str(), edges[1].requirement.c_str(), edges[1].needs.c_str());
    {   // W34i: the chart the Digimon Lab will show for Betamon (the same derivation as the game's): its own line first, then Agumon's chart (its base) with every form
        int dropped = -1;
        const std::vector<PartnerDoc::LabRecipe> chart = d.labChart(dropped);
        int total = 0, filled = 0;
        for (const PartnerDoc::LabRecipe &r : chart)
            for (const std::string &f : r.forms) total += f.empty() ? 0 : 1;
        for (const PartnerDoc::LabRecipe &r : chart) filled += r.forms[0].empty() && r.forms[1].empty() && r.forms[2].empty() && r.forms[3].empty() && r.forms[4].empty() ? 0 : 1;
        if (chart.size() != 16 || dropped != 0 || chart[0].forms[0] != mod + ":seadramon" || chart[0].forms[1] != mod + ":megaseadramon" || chart[0].needed != 2 || total != 46)
            return fail(err, "Betamon's lab chart is not Seadramon + MegaSeadramon first and the 44 forms of Agumon's chart after them: " + std::to_string(total) + " forms, " + std::to_string(dropped) + " dropped, first recipe " + chart[0].forms[0] + "/" + chart[0].forms[1]);
        std::printf("partners: Betamon's lab chart: %d recipes, %d forms (%s, %s first), %d dropped\n", filled, total, chart[0].forms[0].c_str(), chart[0].forms[1].c_str(), dropped);
    }
    if (disc) {   // betamon-pack's forms borrow the models of disc enemies: the loaders only take them with the disc's battle table and fighters file
        if (!d.checked() || !d.loaded() || !d.problems().empty()) return fail(err, "the game's loaders do not take Betamon as it is: " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
        std::printf("partners: Betamon taken by the game's loaders on open, 0 lines about it\n");
    } else {
        if (d.loaded() || d.problems().empty()) return fail(err, "without a disc the loaders should say they cannot take Betamon's forms");
        std::printf("partners: no disc: the loaders cannot take Betamon (its forms borrow disc models): %s\n", d.problems()[0].c_str());
    }

    // 3. the numbers and references are the shim's: refused with the range or the reason, nothing changes
    if (d.setEvoValue(0, "40000", why) || !contains(why, "0..32767")) return fail(err, "an evolution value of 40000 was accepted or lacks the range: " + why);
    std::printf("partners: out of range refused: %s\n", why.c_str());
    if (!d.addNeed(1, mod + ":seadramon", 20, why)) return fail(err, "a source form was refused: " + why);
    if (d.setNeedLevel(1, 0, "0", why) || !contains(why, "1..99")) return fail(err, "a need level of 0 was accepted: " + why);
    if (d.setNeedLevel(1, 0, "abc", why)) return fail(err, "a word was accepted as a level");
    d.setHasSet(true);
    if (d.setSetBonus(0, "1000", why) || !contains(why, "-999..999")) return fail(err, "a bonus of 1000 was accepted: " + why);
    if (d.setFirstForm("nobody:nothing", why) || !contains(why, tr("not a partner form"))) return fail(err, "a form that does not exist was accepted: " + why);
    if (d.setFirstForm("dw3:digimon/4", why)) return fail(err, "an enemy (Betamon 4) was accepted as a partner's first form");
    if (d.setBase("dw3:partner/9", why) || !contains(why, tr("the base must be one of the eight original partners (its art and equipment stand in until the partner has its own)"))) return fail(err, "a base that is not an original partner was accepted");
    if (d.setEvoStat(0, "luck", why)) return fail(err, "a stat nobody knows was accepted");
    if (!d.addNeed(0, mod + ":betamon", 5, why) || !d.addNeed(0, mod + ":seadramon", 7, why)) return fail(err, "two needs were refused: " + why);
    if (d.addNeed(0, mod + ":betamon", 5, why) || !contains(why, tr("a link needs at most 2 forms"))) return fail(err, "a third need was accepted: " + why);
    if (d.addEquip(true, "dw3:item/9999", why) || !contains(why, tr("not an item the game or an active mod defines"))) return fail(err, "an item that does not exist was accepted: " + why);
    d.setHasSet(false);
    d.close();

    // 4. edit with accepted values, Save, the game's loaders on the saved file; a member the form does not edit stays
    if (!d.open(mod, mod + ":betamon", false, &b.content, why)) return fail(err, "reopen: " + why);
    const std::string path = d.file();
    {
        std::string text = recordReadFile(path);
        const size_t at = text.rfind('}');
        text = text.substr(0, at) + ",\n  \"notes\": {\"keep\": \"me\"}\n}\n";
        writeText(path, text);
    }
    if (!d.open(mod, mod + ":betamon", false, &b.content, why)) return fail(err, "reopen with a hand-made member: " + why);
    if (d.changed()) return fail(err, "a form that was only opened says it has changes");
    if (!d.setEvoValue(0, "12", why) || !d.addEquip(true, "dw3:item/120", why) || !d.addEquip(false, "dw3:item/100", why) || !d.setEquipLike("dw3:partner/4", why)) return fail(err, "an accepted value was refused: " + why);
    d.setHasSet(true);
    for (int i = 0; i < 4; i++)
        if (!d.setSetItem(i, "dw3:item/" + std::to_string(243 + i), why)) return fail(err, "an equipment set item was refused: " + why);
    if (!d.setSetBonus(0, "-5", why) || !d.setSetBonus(5, "20", why)) return fail(err, "a set bonus was refused: " + why);
    d.setText(1, 2, "Un digimon de rio.");
    d.setText(0, 5, "Betamon-ger");
    if (!d.changed()) return fail(err, "an edited form says it has no changes");
    if (!d.save(why)) return fail(err, "Save: " + why);
    const std::string saved = recordReadFile(path);
    for (const char *part : {"\"format\": \"partners-partner-v1\"", "\"value\": 12", "\"allow\": [\"dw3:item/120\"]", "\"deny\": [\"dw3:item/100\"]", "\"like\": \"dw3:partner/4\"", "\"equipSet\"", "-5, 0, 0, 0, 0, 20", "\"es-419\": \"Un digimon de rio.\"", "\"ger\": \"Betamon-ger\"", "\"keep\": \"me\"", "\"value\": 20"})
        if (!contains(saved, part)) return fail(err, "the saved file lacks " + std::string(part) + ":\n" + saved);
    if (d.changed() || !d.checked() || (disc && (!d.loaded() || !d.problems().empty()))) return fail(err, "after Save the game's loaders did not take the partner with 0 lines: " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
    std::printf("partners: Betamon edited and saved (link value 12, equipment, set, texts); %s; the hand-made notes stayed\n", disc ? "the loaders took it with 0 lines" : "the loaders' verdict needs the disc");
    PartnerDoc again;
    if (!again.open(mod, mod + ":betamon", false, &b.content, why) || again.evolutions()[0].value != 12 || again.allow().size() != 1 || again.setBonus(0) != -5 || !again.hasSet() || again.equipLike() != "dw3:partner/4") return fail(err, "the saved file did not read back the same");
    again.close();

    // 5. the loader's line about a hand-made mistake reaches the form
    {
        std::string text = recordReadFile(path);
        const size_t at = text.find("\"value\": 12");
        if (at == std::string::npos) return fail(err, "the saved file lost the value");
        std::string bad = text;
        bad.replace(at, 11, "\"value\": 40000");
        writeText(path, bad);
        PartnerDoc v;
        if (!v.open(mod, mod + ":betamon", false, &b.content, why)) return fail(err, "open a file with a value of 40000: " + why);
        if (!anyLine(v.problems(), "value") || !anyLine(v.problems(), "0..32767")) return fail(err, "the loader's line about a value of 40000 did not reach the form (lines: " + std::to_string(v.problems().size()) + ")");
        std::printf("partners: a hand-made value of 40000 is flagged by the loader: %s\n", v.problems()[0].c_str());
        writeText(path, text);
    }
    d.close();

    // 6. the team of the pack: three members, texts, the loader's verdict; a partner twice is refused
    if (!d.open(mod, mod + ":river", true, &b.content, why)) return fail(err, "open the team: " + why);
    if (!d.isTeam() || d.member(0) != "dw3:partner/4" || d.member(1) != mod + ":betamon" || d.member(2) != "dw3:partner/1" || d.text(0, 2) != "Paquete R\xC3\xADo") return fail(err, "the team did not read back");
    if (disc && (!d.loaded() || !d.problems().empty())) return fail(err, "the game does not take the team: " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
    if (d.setMember(0, "dw3:partner/1", why) || !contains(why, tr("a partner twice: a team holds three different partners"))) return fail(err, "a partner twice was accepted: " + why);
    if (d.setMember(0, "nobody:nobody", why)) return fail(err, "a partner nobody defines was accepted");
    if (!d.setMember(0, "dw3:partner/2", why)) return fail(err, "an original partner was refused: " + why);
    d.setText(1, 2, "Un equipo de prueba.");
    if (!d.save(why) || (disc && (!d.loaded() || !d.problems().empty()))) return fail(err, "Save of the team: " + why + (d.problems().empty() ? "" : d.problems()[0]));
    if (!contains(recordReadFile(d.file()), "\"dw3:partner/2\"") || !contains(recordReadFile(d.file()), "\"es-419\": \"Un equipo de prueba.\"")) return fail(err, "the saved team lacks the change");
    d.close();
    std::printf("partners: team river (4, Betamon, 1) read, a partner twice refused, a change saved and taken by the loader\n");

    // 6b. W35d: the Techniques tab edits a form's technique slots in place; the window's Save writes them into the form's digimon.json
    {
        const std::string form = mod + ":betamon";
        RecordDoc before;
        if (!before.open(mod, ContentType::Digimon, form, &b.content, why) || before.refs() < 1) return fail(err, "the form betamon has no technique slots to edit: " + why);
        const std::string was = before.refResult(0);
        const std::string other = was == "dw3:tech/12" ? "dw3:tech/13" : "dw3:tech/12";
        if (partnerEditorFormSetTech(mod, form, 99, other, b.content, why)) return fail(err, "a technique slot that does not exist was accepted");
        if (!partnerEditorFormSetTech(mod, form, 0, other, b.content, why)) return fail(err, "setting a technique slot in the tab failed: " + why);
        if (!partnerEditorFormsChanged()) return fail(err, "an edited slot is not reported as unsaved");
        if (!partnerEditorSaveForms(why)) return fail(err, "saving the forms' techniques failed: " + why);
        if (partnerEditorFormsChanged()) return fail(err, "a saved form is still reported as unsaved");
        RecordDoc after;
        if (!after.open(mod, ContentType::Digimon, form, &b.content, why) || after.refResult(0) != other) return fail(err, "the saved technique is not what the form reads back: " + after.refResult(0) + " instead of " + other);
        std::printf("partners: Techniques tab: slot 0 of %s set from %s to %s in place and saved with the window's Save\n", form.c_str(), was.c_str(), other.c_str());
    }

    // 7. the New partner pack wizard: forms, partner, team, quest rows, and a checklist that follows the game's loaders
    PackRequest req;
    req.mod = mod;
    req.name = "Wasp";
    req.key = partnerSuggestKey(mod, req.name);
    req.base = "dw3:partner/2";
    req.copyArt = false; // the checklist's Art line stays a manual one here; the New Digimon proof covers the copy
    req.model = disc; // the forms borrow their base's model by reference: the loaders only take that with the disc
    if (req.key != "wasp") return fail(err, "the suggested key is " + req.key);
    PackRequest bad = req;
    bad.key = "Bad Key";
    PackResult res;
    if (partnerMakePack(bad, b.content, res, why)) return fail(err, "a bad key was accepted by the wizard");
    bad.key = "agumon";
    if (partnerMakePack(bad, b.content, res, why) || !contains(why, tr("original partner"))) return fail(err, "an original partner's folder name was accepted as a new partner: " + why);
    bad = req;
    bad.base = "dw3:partner/12";
    if (partnerMakePack(bad, b.content, res, why)) return fail(err, "a base that is not an original partner was accepted");
    if (!partnerMakePack(req, b.content, res, why)) return fail(err, "New partner pack: " + why);
    rescan();
    printSteps("pack", res.steps);
    for (const char *word : {"Forms", "Partner:", "Evolution links", "Texts", "Starter team", "Unlock quest"}) {
        const PackStep *s = stepWith(res.steps, word);
        const bool needsLoader = std::string(word) != "Texts" && std::string(word) != "Unlock quest";
        if (!disc && needsLoader) { // without the disc the loaders take no new form: the check says it cannot answer, it does not tick
            if (s == nullptr || s->state != PackStep::Manual) return fail(err, std::string("without a disc the checklist item \"") + word + "\" must be manual");
            continue;
        }
        if (s == nullptr || s->state != PackStep::Done) return fail(err, std::string("the checklist item \"") + word + "\" is not done after the wizard: " + (s != nullptr ? s->detail : std::string("missing")));
    }
    for (const char *word : {"Art:", "Balance", "Test:"}) {
        const PackStep *s = stepWith(res.steps, word);
        if (s == nullptr || s->state != PackStep::Manual) return fail(err, std::string("the checklist item \"") + word + "\" should be a manual step");
    }
    // W31a: the checklist reads in words, not as shell commands; the no-disc paragraph is once (the wizard's banner), never in a step
    {
        int validates = 0, noDisc = 0;
        for (const PackStep &st : res.steps) {
            for (const std::string *text : {&st.label, &st.detail})
                for (const char *jargon : {"python3", "--validate-mod", "balance_compare", "boot \"", "DW3_STARTER_SET"})
                    if (contains(*text, jargon)) return fail(err, std::string("a checklist step shows \"") + jargon + "\" to the modder: " + *text);
            if (st.detail.size() > 90 && !disc && st.needsLoader) return fail(err, "a no-disc step repeats the long paragraph: " + st.detail);
            validates += st.fix == FixValidate ? 1 : 0;
            noDisc += st.noDisc ? 1 : 0;
        }
        if (disc ? validates != 1 : (noDisc == 0)) return fail(err, "the checklist has no \"Validate the mod\" button, or (no disc) no step marked as needing the disc");
    }
    if (contentAt(b.content, ContentType::Partner, mod, mod + ":wasp") == nullptr || contentAt(b.content, ContentType::Digimon, mod, mod + ":wasp-3") == nullptr || contentAt(b.content, ContentType::Partner, mod, mod + ":wasp-team") == nullptr)
        return fail(err, "the partner, its third form or its team is not listed in the content index after the wizard");
    PartnerDoc wasp;
    if (!wasp.open(mod, mod + ":wasp", false, &b.content, why) || wasp.evolutions().size() != 2 || wasp.treeNodes().size() != 3) return fail(err, "the wizard's partner did not read back with its two links");
    wasp.close();
    // the checklist ticks from the loaders, not from what the wizard did: break the third form and the same checklist says so
    std::error_code ec;
    fs::rename(fs::path(recordModDir(mod)) / "digimon" / "wasp-3", fs::path(recordModDir(mod)) / "wasp-3.off", ec);
    if (ec) return fail(err, "could not move the third form away: " + ec.message());
    const std::vector<PackStep> broken = partnerPackSteps(mod, "wasp", "wasp-team");
    const PackStep *forms = stepWith(broken, "Forms");
    if (forms == nullptr || forms->state != (disc ? PackStep::Pending : PackStep::Manual)) return fail(err, "with a form folder gone the checklist still says the forms are done");
    printSteps("pack (a form folder moved away)", broken);
    fs::rename(fs::path(recordModDir(mod)) / "wasp-3.off", fs::path(recordModDir(mod)) / "digimon" / "wasp-3", ec);
    const std::vector<PackStep> healed = partnerPackSteps(mod, "wasp", "wasp-team");
    if (stepWith(healed, "Forms") == nullptr || stepWith(healed, "Forms")->state != (disc ? PackStep::Done : PackStep::Manual)) return fail(err, "the forms check did not come back when the folder did");
    std::printf("partners: New partner pack: 3 forms, partner with 2 links, team, 2 quest rows; the checklist flips with a missing form and comes back\n");

    // 8. the New enemy wizard on top of the Digimon writer
    EnemyRequest en;
    en.mod = mod;
    en.name = "Test Wasp";
    en.base = 4;
    en.key = recordSuggestKey(mod, ContentType::Digimon, en.name, 4);
    std::vector<PackStep> esteps;
    EnemyRequest badEnemy = en;
    badEnemy.base = 3; // a partner form
    if (enemyMake(badEnemy, b.content, esteps, why)) return fail(err, "a partner form was accepted as the base of an enemy");
    if (!enemyMake(en, b.content, esteps, why)) return fail(err, "New enemy: " + why);
    rescan();
    printSteps("enemy", esteps);
    for (const char *word : {"Created", "Named", "Model by reference", "Techniques"}) {
        const PackStep *s = stepWith(esteps, word);
        if (s == nullptr || s->state != PackStep::Done) return fail(err, std::string("the enemy checklist item \"") + word + "\" is not done: " + (s != nullptr ? s->detail : std::string("missing")));
    }
    const PackStep *placed = stepWith(esteps, "Placed");
    if (placed == nullptr || placed->state != PackStep::Pending) return fail(err, "an enemy nobody placed must say so");
    const PackStep *loader = stepWith(esteps, "Loader");
    if (loader == nullptr || loader->state != (disc ? PackStep::Done : PackStep::Manual)) return fail(err, "the enemy loader check is not " + std::string(disc ? "done with the disc" : "manual without it") + ": " + (loader != nullptr ? loader->detail : std::string("missing")));
    {   // place it (content/encounters.json) and the same checklist ticks "Placed"
        const std::string dir = recordModDir(mod);
        writeText(dir + "/content/encounters.json", "{\n  \"format\": \"encounters-v1\",\n  \"encounters\": {\"34\": {\"1\": {\"enemy\": \"" + mod + ":" + en.key + "\", \"level\": 5, \"hp\": 100, \"mp\": 0, \"strength\": 16}}}\n}\n");
        const std::vector<PackStep> after = enemySteps(mod, en.key, &b.content);
        const PackStep *p2 = stepWith(after, "Placed");
        if (p2 == nullptr || p2->state != PackStep::Done) return fail(err, "after placing the enemy in an encounter the checklist still says it is not placed");
        std::printf("partners: New enemy %s: created, named, model donors, techniques%s; \"Placed\" flips to done once an encounter uses it\n", en.key.c_str(), disc ? ", loader done" : " (the loader check needs the disc: manual)");
        fs::remove(dir + "/content/encounters.json", ec);
    }

    // 9. the browser: New partner is enabled, partners and teams are listed with names
    if (!contentNewReason(ContentType::Partner).empty()) return fail(err, "New partner is still disabled in the content browser: " + contentNewReason(ContentType::Partner));
    if (contentAt(b.content, ContentType::Partner, mod, mod + ":betamon") == nullptr || contentAt(b.content, ContentType::Partner, mod, mod + ":river") == nullptr) return fail(err, "the browser does not list betamon or river");
    std::printf("partners: New partner enabled; betamon, river and the wizard's wasp are listed\n");
    std::printf("studio: partners script ok\n");
    return true;
}
