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
// W36b: the line the game gives an original partner: [0] the form it starts as, [1] the first form it learns (no earlier form needed, the lowest Lv.), [2] the form that asks
// [1] as an earlier form (else the first that asks any). `ref` is "dw3:digimon/<id>", "" when the game's tables do not say; `title` its name.
struct PartnerLineForm {
    std::string ref, title;
};
std::vector<PartnerLineForm> partnerOriginalLine(const std::string &baseRef);
std::string partnerFolderOfId(int id); // an original partner's folder name ("agumon"), "" when there is none
std::string partnerStatWord(const std::string &stat); // "level" -> "Level" in the UI language; a resistance number ("9") by name, "none" for ""

// W34b: a digivolution requirement in the terms of the community guide (stratswiki, game mechanics). The data keeps the numbers; the Studio says them in words:
//   stat 7 + value N = the BASE Digimon's level, "Lv. N" (the partner itself: STAT_LEVEL, growth.c:171-174);
//   stat 1-6 / 8-14 + value N = an attribute reaching N (the six battle stats, then the seven resistances Fire..Dark: stats[stat + 5] / stats[stat + 4], growth.c:162-176);
//   need1/need2 + level = a form that must be at "DV Lv. N" (the form's own level, growth.c:151-158).
constexpr int kEvoStatLevel = 7; // the stat number of the base Digimon's level
bool evoStatIsAttribute(int stat); // 1-6 and 8-14
std::string evoAttributeName(int stat); // "Strength", "Fire resistance"... in the UI language, "" for anything but an attribute
int partnerStatNumber(const std::string &stat); // "strength" 1 .. "charisma" 6, "level" 7, "9" 9; 0 for "" or anything else
std::string partnerStatName(int stat);          // the opposite: 1-7 the names the file uses, 8-14 the number as text, "" for 0
struct EvoNeedWord {
    std::string name; // the form's name ("" = no form)
    int level = 1;    // its DV level
};
// The whole row as one sentence ("Raise Betamon to Lv. 5; raise both ExVeemon and Stingmon to DV Lv. 5"), `partner` the base Digimon's name.
std::string evoSentence(const std::string &partner, int stat, int value, const std::vector<EvoNeedWord> &needs);
std::string evoRequirementShort(int stat, int value);              // "Lv. 5" / "Wisdom 300", "" for no requirement
std::string evoNeedShort(const std::string &name, int level);      // "Seadramon DV Lv. 20"
// The tier the guide gives a form the base Digimon learns at Lv. 5, 20 or 40 on its own line: "Champion", "Ultimate" or "Mega"; "" for any other row.
std::string evoTierWord(int stat, int value, bool hasNeeds);
// The kind of requirement on the partner a control picks: nothing, the base level ("Lv.") or an attribute. The controls write the stat number through these.
enum EvoKind { kEvoNothing = 0, kEvoBaseLevel = 1, kEvoAttribute = 2 };
int evoKindOfStat(int stat);
int evoStatForKind(int kind, int currentStat); // nothing 0, base level 7, attribute: the current one when it is one, else Strength (1)
const char *evoHelpText(); // what Lv. and DV Lv. mean, one paragraph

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
    // The chart the Digimon Lab's third screen ("Digivolve Chart") shows for this partner, derived like the game does (shim/lab_chart.h): 16 recipes in 4 rows of 4,
    // each the forms of one line in its five columns ("" for an empty column). `dropped` counts the forms that do not fit. An original partner shows the game's own.
    struct LabRecipe {
        int needed = 0;
        std::string forms[5];
    };
    std::vector<LabRecipe> labChart(int &dropped) const;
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
// W29: a step the checklist can fix with one button (new_digimon.h newDigimonFix); `fixKey` is the Digimon form (or the partner) it is about, `fixArg` a reference index.
// W36c: FixMakeTeam / FixAddQuest write what the checklist says is missing (the team of the first two originals, the two quest rows; `fixKey` is the partner); FixOpenTab /
// FixOpenForm write nothing: they are the button that opens the exact place where the step is done (`fixArg` the partner window's tab, 0 Summary .. 7 Texts; `fixKey` the form
// whose record opens), and the window that shows the checklist does it.
enum PackFix { FixNone = 0, FixFill, FixKeepBaseTech, FixCopyArt, FixPlace, FixValidate, FixMakeTeam, FixAddQuest, FixOpenTab, FixOpenForm };
// The partner window's tabs, in the order of its tab bar.
enum PartnerTab { TabSummary = 0, TabForms, TabDna, TabLab, TabTechniques, TabEquipment, TabPictures, TabTexts };
// The two originals a starter team gets when the modder picks none: the first two that are not the base (`pick` holds the picks that are set; empty ones are filled).
void partnerDefaultTeamPicks(const std::string &base, std::string pick[2]);
struct PackStep {
    enum State { Done, Pending, Manual } state = Pending;
    std::string label, detail;
    bool noDisc = false; // W31a: this step is manual only because the Studio has no disc; the wizard says so once, in a banner, not in every step
    bool needsLoader = false; // the game's loaders answer this one: without the disc it cannot be checked (Manual), whatever language the label is in
    std::string id; // W29: what the step is, in no language ("model", "techs", "tech-bad", "art", "evo", "loaders", "placed"), for the proofs
    PackFix fix = FixNone;
    std::string fixKey;
    int fixArg = 0;
};
// The game's loaders over the mods, in process, and their reset: what the checklists run to read the lines the loaders log about a record.
void partnerRunLoaders();
void partnerResetLoaders();
// `partner` is the partner's key inside `mod`; `team` the team's ("" when none). Runs the loaders once.
std::vector<PackStep> partnerPackSteps(const std::string &mod, const std::string &partner, const std::string &team);
// The wizards, without the window: what "New partner pack..." and "New enemy..." do. partnerMakePack writes, in this order (each step needs the one before): the forms
// (digimon/<key>[-2|-3]/, each based on its own original partner form (W36b), optionally with every model donor set to it), the partner with its evolution links, the
// starter team (the base's two companions: the first two originals that are not the base) and the two unlock quest rows; then the checklist. A failed step stops
// and says why; what was written before it stays (the checklist shows it).
// One form of a partner pack: its name and the original partner form it starts as.
struct PackForm {
    std::string name; // "" = the partner's name; written for every language the record has (editable later)
    std::string from; // "dw3:digimon/<id>": the original partner form this one starts as; "" = the base partner's own line (form 1 the one it starts as, 2 and 3 the ones it learns)
};
struct PackRequest {
    std::string mod, key, name, base; // base: "dw3:partner/3"
    int forms = 3;                    // 1..3
    PackForm form[3];                 // W36b: each form starts from its own original (never one fixed template)
    bool team = true, quest = true, model = true;
    // The starter team: the partner and these two originals ("dw3:partner/N"; "" = the first originals that are not the base).
    std::string teamMembers[2];
    // W29 (New Digimon wizard): the model by reference (model) or the form's own model started from an original (ownModel; modelFrom: the original partner form whose model it
    // starts from, 0 = the form's own original); the empty motion slots of a borrowed model play a filled slot; the base's 2D art copied into the partner's folder; the Lv. of
    // the two evolution links (W36b: 5 and 20, the levels the originals' own links ask) and the DV Lv. the third form's link asks of the second (default 20).
    bool ownModel = false, fill = true, copyArt = true;
    int modelFrom = 0;
    int evoLevel[2] = {5, 20};
    int needLevel = 20;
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
    // W29: as the PackRequest's; modelFrom is an original enemy. encounter > 0 places the enemy in that encounter (1..334) at `slot` (1..3).
    bool ownModel = false, fill = true;
    int modelFrom = 0;
    int encounter = 0, slot = 1, level = 5;
};
bool enemyMake(const EnemyRequest &r, const ContentIndex &ix, std::vector<PackStep> &steps, std::string &why);
// The checklist of a new enemy (a Digimon of the mod): created, named, model by reference, loaded by the game's loader, placed in an encounter.
std::vector<PackStep> enemySteps(const std::string &mod, const std::string &key, const ContentIndex *ix);

#endif
