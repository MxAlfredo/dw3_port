// The partner and team form's model (World Editor W4, ADR-020): one partners/<key>/partner.json of a mod (or one entry of content/teams.json), read-only for an
// original partner (the exporter's partners/<name>/partner.json), with its forms, evolution links, equipment, texts and the game's own checks.
//
// Nothing here is a second parser or a second set of rules: the numbers' ranges are the shim's (partner_ext.h partnerExtField*, the table the loader reads), the
// forms and items are resolved against the content index, and after every Save the mods are loaded by the game's own loaders (itemExtLoad, techExtLoad,
// digimonExtLoad, partnerExtLoad) and what they made of the record is read back with the lines they logged about it. The partner pack checklist (partnerPackSteps)
// is built from those same results and from the files, never from what the wizard believes it wrote.
#ifndef DW3_STUDIO_PARTNER_MODEL_H
#define DW3_STUDIO_PARTNER_MODEL_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "content_index.h"
#include "records_model.h"

// A thing a picker offers: its reference as the file writes it ("dw3:partner/3", "betamon-pack:betamon") and the name a person reads.
struct PartnerChoice {
    std::string ref, title, detail;
};
std::vector<PartnerChoice> partnerOriginalChoices();                                         // the eight original partners, by disc number (0..7), with the form they start as
std::vector<PartnerChoice> partnerFormChoices(const ContentIndex &ix, const std::string &query); // original partner forms and the mods' new partner forms
std::vector<PartnerChoice> partnerMemberChoices(const ContentIndex &ix);                       // what a team can hold: the eight originals and every mod's partner
std::string partnerFormTitle(const ContentIndex &ix, const std::string &ref);                  // "Betamon", the reference itself when nothing names it
std::string partnerChoiceTitle(const ContentIndex &ix, const std::string &ref);                // a partner reference as a name ("Veemon")
std::string partnerFolderOfId(int id); // an original partner's folder name ("agumon"), "" when there is none
std::string partnerStatWord(const std::string &stat); // "level" -> "Level" in the UI language; "stat 9" for a resistance number, "none" for ""

class TableDoc;

class PartnerDoc {
public:
    struct Need {
        std::string digimon; // a form
        int level = 1;       // 1..99
    };
    struct Evo {
        std::string digimon; // the form it learns
        std::vector<Need> needs; // up to 2
        std::string stat;    // "level", "strength"...: the one the value is compared to ("" when the file has none)
        int value = 1;       // 0..32767
    };
    struct TreeNode {
        std::string form, title;
        int depth = 0;
        bool own = false; // a form of a mod (it has a folder of its own), else an original
    };
    struct TreeEdge {
        int from = 0, to = 0; // indexes in the nodes
        std::string requirement; // "Level >= 10": the stat and the value the link compares
        std::string needs;       // "Seadramon level 20": the earlier forms it asks for ("" when none)
    };

    // Opens the partner (or team) `key` ("<mod>:<name>") of `mod`; mod "" opens an original partner (key: its folder name, "agumon"), read-only.
    bool open(const std::string &mod, const std::string &key, bool team, const ContentIndex *ix, std::string &why);
    void close();
    bool isOpen() const { return open_; }
    bool editable() const { return !mod_.empty(); }
    bool isTeam() const { return team_; }
    const std::string &mod() const { return mod_; }
    const std::string &key() const { return key_; }
    const std::string &file() const { return file_; }
    std::string title() const; // the English name, else the key
    bool changed() const;
    bool savable() const { return editable() || evoTableEditable(); }

    // Partner
    const std::string &base() const { return base_; }           // "dw3:partner/3" or "" (none)
    bool setBase(const std::string &ref, std::string &why);     // an original partner
    const std::string &firstForm() const { return firstForm_; } // "betamon-pack:betamon" or "dw3:digimon/383"
    bool setFirstForm(const std::string &ref, std::string &why);
    const std::string &equipLike() const { return like_; }
    bool setEquipLike(const std::string &ref, std::string &why); // "" keeps the base's
    const std::vector<std::string> &allow() const { return allow_; }
    const std::vector<std::string> &deny() const { return deny_; }
    bool addEquip(bool allow, const std::string &item, std::string &why);
    void removeEquip(bool allow, int i);
    bool hasSet() const { return hasSet_; }
    void setHasSet(bool on);
    const std::string &setItem(int i) const { return setItem_[i]; } // four items worn together
    bool setSetItem(int i, const std::string &ref, std::string &why);
    int setBonus(int i) const { return setBonus_[i]; }              // six bonuses
    bool setSetBonus(int i, const std::string &text, std::string &why);
    // Evolution links
    const std::vector<Evo> &evolutions() const { return evo_; }
    bool addEvolution(const std::string &form, std::string &why); // a link with level >= 1 and no needs
    void removeEvolution(int i);
    bool setEvoForm(int i, const std::string &ref, std::string &why);
    bool setEvoValue(int i, const std::string &text, std::string &why);
    bool setEvoStat(int i, const std::string &stat, std::string &why); // "level", "strength"...
    bool addNeed(int i, const std::string &form, int level, std::string &why);
    bool setNeedLevel(int i, int n, const std::string &text, std::string &why);
    bool setNeedForm(int i, int n, const std::string &ref, std::string &why);
    void removeNeed(int i, int n);
    // The tree of the first form and the forms it grows into, with the requirements as the data holds them. An original partner has none (its list lives in the
    // disc's tables, which the export does not hold).
    std::vector<TreeNode> treeNodes() const;
    std::vector<TreeEdge> treeEdges() const;
    // The eight ORIGINAL partners' evolution list: the 44 rows of tables/evolutions.json that belong to the partner, edited through the table editor's own model
    // (TableDoc) so the patch a mod gets from here is the one the table editor writes. `editable()` stays false for them: only this list can change.
    struct Slot {
        int form = 0;                    // DIGIMON_DATA row + 1 of the form it learns; 0 = the entry is unused
        int need1 = 0, need1Level = 1;   // an earlier form (0 none) and the level it must have reached
        int need2 = 0, need2Level = 1;
        int stat = 0;                    // 0 none, 1-6 the battle stats, 7 the level, 8-14 the resistances
        int value = 1;
    };
    bool hasEvoTable() const { return original_ && !team_; }
    bool openEvoTable(const std::string &mod, std::string &why); // "" reads the original; a mod makes it editable (its patch of the table)
    const std::string &evoTableMod() const { return evoMod_; }
    bool evoTableEditable() const { return evoTable_ != nullptr && !evoMod_.empty(); }
    bool evoTableChanged() const;
    static constexpr int kSlots = 44;
    Slot evoSlot(int i) const; // what the game uses (the original with the mod's patch)
    bool evoSlotEdited(int i) const;
    bool setEvoSlot(int i, const Slot &s, std::string &why);
    bool swapEvoSlots(int i, int j, std::string &why); // the first one that qualifies wins, so the order is part of the data
    void revertEvoSlot(int i);
    std::string evoTableFile() const;
    std::string evoTablePatch() const; // the patch as it would be written now
    // Team
    const std::string &member(int i) const { return member_[i]; } // three partners by reference
    bool setMember(int i, const std::string &ref, std::string &why);
    const std::string &teamBase() const { return teamBase_; }

    // Texts per language: kind 0 the name ("title" / the team's "name"), 1 the description.
    const std::string &text(int kind, int lang) const { return text_[kind][lang]; }
    void setText(int kind, int lang, const std::string &s);
    std::string originalText(int kind, int lang) const; // an original partner's name (the exporter keeps one string)
    int nameWidthPx(int lang) const { return recordTextWidthPx(text_[0][lang]); }
    static int widestOriginalNamePx(); // the widest of the eight original names, the one number the game shows next to the starter screen's box; -1 when unknown
    std::vector<std::string> textProblems() const;

    // Writes the file (keeping every member the form does not edit and the other teams), then runs the game's loaders and reads their verdict.
    bool save(std::string &why);
    bool checked() const { return checked_; }
    bool loaded() const { return loaded_; }
    const std::vector<std::string> &problems() const { return problems_; }
    const std::string &originalNote() const { return note_; }

private:
    friend bool partnerCreate(const std::string &, const std::string &, const std::string &, const std::string &, const std::string &, std::string &);
    friend bool partnerCreateTeam(const std::string &, const std::string &, const std::string &, const std::string[3], std::string &);
    bool writeFile(std::string &why) const;
    std::string entryText() const;
    void verify();

    bool open_ = false, team_ = false, original_ = false;
    std::string mod_, key_, short_, file_, snapshot_, note_;
    std::string base_, firstForm_, like_;
    std::vector<std::string> allow_, deny_;
    bool hasSet_ = false;
    std::string setItem_[4];
    int setBonus_[6] = {0, 0, 0, 0, 0, 0};
    std::vector<Evo> evo_;
    std::shared_ptr<TableDoc> evoTable_;
    std::string evoMod_;
    int originalId_ = -1;
    std::string member_[3], teamBase_;
    std::string text_[2][kRecordLangs];
    struct Raw {
        std::string key, text;
    };
    std::vector<Raw> extra_;
    const ContentIndex *names_ = nullptr;
    bool checked_ = false, loaded_ = false;
    std::vector<std::string> problems_;
};

// "New partner...": makes partners/<key>/partner.json (based on an original partner, first form `firstForm`, English name `name`) or the team `key` of
// content/teams.json (three members). False with a reason when the key is taken or bad, the mod is not a content mod or a name is not what the loader takes.
bool partnerCreate(const std::string &mod, const std::string &key, const std::string &name, const std::string &baseRef, const std::string &firstForm, std::string &why);
bool partnerCreateTeam(const std::string &mod, const std::string &key, const std::string &name, const std::string members[3], std::string &why);
std::string partnerSuggestKey(const std::string &mod, const std::string &name);

// The lines of the partner pack checklist: what is done and what is not yet, from the files and the loaders' results.
struct PackStep {
    enum State { Done, Pending, Manual } state = Pending;
    std::string label, detail;
    bool needsLoader = false; // the game's loaders answer this one: without the disc it cannot be checked (Manual), whatever language the label is in
};
// `partner` is the partner's key inside `mod`; `team` the team's ("" when none). Runs the loaders once.
std::vector<PackStep> partnerPackSteps(const std::string &mod, const std::string &partner, const std::string &team);
// The wizards, without the window: what "New partner pack..." and "New enemy..." do. partnerMakePack writes, in this order (each step needs the one before): the forms
// (digimon/<key>[-2|-3]/ based on the original partner's first form, optionally with every model donor set to it), the partner with its evolution links, the
// starter team (the base's two companions: the first two originals that are not the base) and the two unlock quest rows; then the checklist. A failed step stops
// and says why; what was written before it stays (the checklist shows it).
struct PackRequest {
    std::string mod, key, name, base; // base: "dw3:partner/3"
    int forms = 3;                    // 1..3
    bool team = true, quest = true, model = true;
};
struct PackResult {
    std::string partner, team; // the keys made ("" when none)
    std::vector<PackStep> steps;
};
bool partnerMakePack(const PackRequest &r, const ContentIndex &ix, PackResult &out, std::string &why);
struct EnemyRequest {
    std::string mod, key, name;
    int base = 0; // an original enemy (a battle table row)
    bool model = true;
};
bool enemyMake(const EnemyRequest &r, const ContentIndex &ix, std::vector<PackStep> &steps, std::string &why);
// The checklist of a new enemy (a Digimon of the mod): created, named, model by reference, loaded by the game's loader, placed in an encounter.
std::vector<PackStep> enemySteps(const std::string &mod, const std::string &key, const ContentIndex *ix);

#endif
