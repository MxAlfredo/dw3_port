// The headless proof of the partner form and the wizards; see smoke_partners.h.
#include "smoke_partners.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "i18n.h"
#include "partner_model.h"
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
    "Art: portrait.png in the partner's folder",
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
    d.close();

    // 2. betamon-pack's Betamon: forms, links with requirements, the tree
    if (!d.open(mod, mod + ":betamon", false, &b.content, why)) return fail(err, "open betamon: " + why);
    if (!d.editable() || d.base() != "dw3:partner/3" || d.firstForm() != mod + ":betamon" || d.evolutions().size() != 2 || d.text(0, 2) != "Betamon") return fail(err, "Betamon did not read back (base 3, two links)");
    const PartnerDoc::Evo &e2 = d.evolutions()[1];
    if (e2.digimon != mod + ":megaseadramon" || e2.needs.size() != 1 || e2.needs[0].digimon != mod + ":seadramon" || e2.needs[0].level != 20 || e2.stat != "level" || e2.value != 30) return fail(err, "the second link (MegaSeadramon: Seadramon level 20, then level 30) did not read back");
    const std::vector<PartnerDoc::TreeNode> nodes = d.treeNodes();
    const std::vector<PartnerDoc::TreeEdge> edges = d.treeEdges();
    if (nodes.size() != 3 || edges.size() != 2 || nodes[0].depth != 0 || nodes[1].depth != 1 || nodes[2].depth != 2 || nodes[0].title != "Betamon") return fail(err, "the tree is not Betamon -> Seadramon -> MegaSeadramon in three columns");
    if (!contains(edges[0].requirement, ">= 10") || !edges[0].needs.empty() || !contains(edges[1].requirement, ">= 30") || !contains(edges[1].needs, "Seadramon") || !contains(edges[1].needs, "20"))
        return fail(err, "the tree's requirements are not the data's: " + edges[0].requirement + " | " + edges[1].requirement + " | " + edges[1].needs); // the words of the stat and of "level" are the UI language's
    std::printf("partners: Betamon tree: %s -> %s [%s] -> %s [%s; %s]\n", nodes[0].title.c_str(), nodes[1].title.c_str(), edges[0].requirement.c_str(), nodes[2].title.c_str(), edges[1].requirement.c_str(), edges[1].needs.c_str());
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
    for (const char *part : {"\"format\": \"partners-partner-v1\"", "\"value\": 12", "\"allow\": [\"dw3:item/120\"]", "\"deny\": [\"dw3:item/100\"]", "\"like\": \"dw3:partner/4\"", "\"equipSet\"", "-5, 0, 0, 0, 0, 20", "\"es-419\": \"Un digimon de rio.\"", "\"ger\": \"Betamon-ger\"", "\"keep\": \"me\"", "\"level\": 20"})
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

    // 7. the New partner pack wizard: forms, partner, team, quest rows, and a checklist that follows the game's loaders
    PackRequest req;
    req.mod = mod;
    req.name = "Wasp";
    req.key = partnerSuggestKey(mod, req.name);
    req.base = "dw3:partner/2";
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
