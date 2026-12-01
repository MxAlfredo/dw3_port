// The model of the item, technique, card and Digimon forms (World Editor W2a/W2b/W3, ADR-020): one record of a mod's content/items.json or content/techs.json (or, read-only, an
// original item or technique), with its fields, its texts per language and the checks of the game.
//
// Nothing here is a second parser or a second set of rules: the ranges and the checks come from the shim's own tables (item_ext.h, tech_ext.h: the
// functions the loader calls), the original values are read from the game's tables through the same units, and after every Save the mods are loaded by the
// shim's own loader (itemExtLoad / techExtLoad) and what it made of the record is read back, with the lines it logged about it. The description box is
// measured with the text layer's own width code (text_reflow.h; text_data.h tdFitLine, the one that fits new descriptions in the game).
#ifndef DW3_STUDIO_RECORDS_MODEL_H
#define DW3_STUDIO_RECORDS_MODEL_H

#include <string>
#include <vector>

#include "card_face.h"
#include "content_index.h"

// One field of the form (a value of the record).
struct RecordField {
    std::string name;  // as the file writes it: "price", "effect.amount", "mp"
    std::string plain; // for people: "Price"
    std::string note;  // what it is (the tooltip)
    long lo = 0, hi = 0;
    bool fromOriginals = false; // only a value some original technique uses is accepted
    std::vector<long> allowed;  // those values, ascending (when fromOriginals)
};

// How a description sits in the game's one-line box.
struct RecordFit {
    bool checked = false; // the text layer's metrics were available
    bool fits = true;
    int px = 0;           // the width of the text
    int budget = 0;       // the width of the box
    std::string shown;    // what the game shows when it does not fit (cut at a word, "...")
};

constexpr int kRecordLangs = 6; // the game's text languages, kTextLangs order: eng, spa, es-419, fra, ita, ger
const char *recordLangCode(int lang);
std::string recordLangLabel(int lang); // "English (eng)"

class RecordDoc {
public:
    // Opens `key` ("<mod>:<name>" of `mod`'s content file, or "dw3:item/<id>" / "dw3:tech/<id>" / "dw3:card/<id>" with mod empty: an original, read-only).
    bool open(const std::string &mod, ContentType type, const std::string &key, const ContentIndex *names, std::string &why);
    void close();
    bool isOpen() const { return open_; }
    bool editable() const { return !mod_.empty(); }
    bool isItem() const { return type_ == ContentType::Item; }
    ContentType type() const { return type_; }
    const std::string &mod() const { return mod_; }
    const std::string &key() const { return key_; }   // the full name: "<mod>:<name>" or "dw3:item/18"
    const std::string &file() const { return file_; } // <mod>/content/items.json
    std::string title() const;                        // the name a person reads: the English name, else the key

    // The base: the original item or technique this one starts as ("based on"); for an original, itself.
    int baseId() const { return baseId_; }
    std::string baseName() const; // "Mega Potion", or "Technique 225 (no name in the game)"
    bool setBase(int id, std::string &why); // must be an original (1..402 or 1..443); the mod's values stay

    int fields() const { return static_cast<int>(fields_.size()); }
    const RecordField &field(int f) const { return fields_[f]; }
    int fieldOf(const std::string &name) const; // -1 when this record has no such field
    long original(int f) const { return orig_[f]; } // from the base (the game's own table)
    bool hasChange(int f) const { return set_[f] != 0; }
    std::string editText(int f) const; // what the mod gives, "" when it keeps the original
    long result(int f) const;          // what the game uses: the mod's value, else the original
    // Sets the field from text ("" keeps the original). False with the reason of the shim's check (it names the range) and nothing changes.
    bool setField(int f, const std::string &text, std::string &why);
    void revertField(int f);

    // Texts: kind 0 the name, 1 the description; per language. The original text is the base's own, in that language ("" when the game has none).
    const std::string &text(int kind, int lang) const { return text_[kind][lang]; }
    void setText(int kind, int lang, const std::string &s);
    std::string originalText(int kind, int lang) const;
    RecordFit fit(int lang) const; // the description of `lang` in the game's one-line box

    bool changed() const; // changes not saved yet
    // Writes the file (keeping the other entries and members), then loads the mods with the shim's loader to see what it makes of this record.
    bool save(std::string &why);
    // Cards (World Editor W2b). The effect copied from an original option card ("like", 0 for none) and the effect script (a list of steps; "" keeps the
    // base's), both checked by the shim's own rules; the face picture; and the mod's table rows that name this card (shop stock, pack slots...).
    bool isCard() const { return type_ == ContentType::Card; }
    long like() const { return like_; }
    bool setLike(const std::string &text, std::string &why); // "" or "0": none
    bool scriptChanged() const { return scriptSet_; }
    std::string scriptText() const;         // "3, 7": what the mod gives, "" when it keeps the original's
    std::string originalScriptText() const; // the base's
    std::string resultScriptText() const;   // what the game uses
    bool setScript(const std::string &text, std::string &why);
    std::string loaderScriptText() const;   // what the loader made of it (valid when loaded())
    std::string facePath() const;           // <mod>/cards/<key>/face.png
    bool hasFace() const;
    std::string originalFacePath() const;   // <data>/cards/c<nnn>/face.png of the base
    // Writes the reduced face as face.png, then runs the loader: faceAccepted() says whether it read that picture.
    bool saveFace(const CardFace &face, std::string &why);
    bool faceAccepted() const { return faceAccepted_; }
    struct TableRef {
        std::string table, row;
    };
    std::vector<TableRef> tableRefs() const;

    // Digimon and enemies (World Editor W3): a record of <mod>/digimon/<folder>/digimon.json. A folder d<nnn> changes original <nnn> (its facet's fields nested under
    // "partner" or "enemy"), any other folder is a new Digimon (a flat record with "base", "model", "title"). The numbers are fields like an item's (flat names:
    // "stats.strength", "skills.6.level"); the techniques, the item and the model donors are references, listed below. Originals are read from the exported
    // reference (data/content/digimon.json); every check is the shim's (digimon_ext.h) and Save runs its loader (digimonExtLoad, and the file builders, which log the
    // warnings about a model's motions), with the disc when the Studio has one (hasDisc()).
    bool isDigimon() const { return type_ == ContentType::Digimon; }
    bool partnerFacet() const { return partner_; }  // a partner form (stats, skills) or an enemy (stats, techs, item)
    bool changesOriginal() const { return changesOriginal_; }  // the folder d<nnn>: the base is the Digimon itself and cannot change
    struct Ref {
        std::string name, plain; // "skills.6.tech", "techs.1", "item"; "Technique at slot 6"
        bool tech = true;        // else an item
        bool optional = true;    // may be "none" (0)
        std::string original;    // the base's: "dw3:tech/156", "" when none
        std::string value;       // the mod's, "" when it keeps the original's
    };
    int refs() const { return static_cast<int>(refs_.size()); }
    const Ref &ref(int r) const { return refs_[static_cast<size_t>(r)]; }
    std::string refResult(int r) const { return refs_[static_cast<size_t>(r)].value.empty() ? refs_[static_cast<size_t>(r)].original : refs_[static_cast<size_t>(r)].value; }
    // "" keeps the original; a number, "dw3:tech/N" / "dw3:item/N" or "<mod>:<key>" of a technique or item the game knows (0: none). False with the loader's reason.
    bool setRef(int r, const std::string &text, std::string &why);
    void revertRef(int r) { refs_[static_cast<size_t>(r)].value.clear(); }
    // The model by reference ("model": {"from": template, "model", "motions", "effects"}): four original fighters of this facet, or none (the folder's own model/).
    static constexpr int kDonors = 4;
    bool hasModel() const { return hasModel_; }
    const char *donorName(int i) const; // "from" ...
    std::string donorPlain(int i) const;
    const std::string &donor(int i) const { return donor_[i]; } // "dw3:digimon/373", "" when absent
    bool setDonor(int i, const std::string &text, std::string &why); // "" removes it; the others of the model object stay
    // W29: "fill" of the model object: a motion slot 0..61 of the motions donor that every empty slot plays (-1: none). It needs a model by reference.
    int fill() const;
    bool setFill(int slot, std::string &why); // -1 removes it
    // W37e: "scripts" of the model object, one slot: the entry as JSON text ({"from": "dw3:digimon/4", "slot": 5} or {"file": "scripts/slot5.json"}), "" when the slot has none.
    std::string scriptEntry(int slot) const;
    // Sets (entryJson) or removes ("") the entry of `slot` 0..17, the other slots of "scripts" staying; needs a model by reference.
    bool setScriptEntry(int slot, const std::string &entryJson, std::string &why);
    // The fighter whose effects archive animates this Digimon's techniques, as the loader picks it (digimon_ext.c n->model): the "from" donor, else the base.
    int animModel() const;
    // True when that fighter can animate the technique `ref` ("dw3:tech/N", a number or "<mod>:<key>"): its script is one of the fighter's
    // scriptSlots, and for a partner form script 5 also needs 6 and 8, script 6 needs 8 (tech_ext.c firstMissingSlot). True when the export cannot
    // tell (a mod's technique, no exported data); the loader still checks on Save. `why` gets the reason when it is false.
    bool techFits(const std::string &ref, std::string *why = nullptr) const;
    // What the technique picker lists: the techniques the model can animate, and for a partner form not the normal attacks of enemies unless asked.
    bool techOffered(const std::string &ref, bool showNormalAttacks) const;
    int nameWidthPx(int lang) const; // the name of `lang` as the game's text layer measures it; -1 when a character has no glyph (or the metrics are not available)
    bool hasDisc() const;     // the loader had the game's battle table and fighters file (the checks of enemies, bases and motions need them)
    std::string discNote() const; // what the Studio could not check without a disc ("" when it had one)
    // Where it appears: the encounters (of the game's tables/field_encounters and the mod's) with this fighter in a slot, and the stages that use them.
    struct Appearance {
        std::string source, encounter, slot, stages; // "", "12", "slot 2", "s210, s211"
    };
    std::vector<Appearance> appearances() const;

    // The loader's verdict after Save: checked (it ran), loaded (the game has the record) and the lines it logged about it.
    void check() { verify(); } // runs the game's loaders over the files as they are (nothing is written): what the partner pack and enemy checklists read
    bool checked() const { return checked_; }
    bool loaded() const { return loaded_; }
    const std::vector<std::string> &problems() const { return problems_; }
    long loaderValue(int f) const { return loader_[f]; } // what the loader made of a field (valid when loaded())
    // The descriptions that do not fit the box (the loader does not look at them: the text layer cuts them when the game starts).
    std::vector<std::string> textProblems() const;

private:
    struct Raw {
        std::string key, text;
    };
    std::string entryText() const; // the entry's JSON, members at depth 3
    bool writeFile(std::string &why) const;
    void buildFields();
    void verify(); // the loader's look at the saved mods
    const char *textKey(int kind) const; // "name" / "description", a card's or Digimon's "title" / "description"
    // Digimon (digimon_model.cpp)
    bool openDigimon(std::string &why);
    void buildFieldsDigimon();
    std::string entryTextDigimon() const;
    void verifyDigimon();

    bool open_ = false;
    ContentType type_ = ContentType::Item;
    std::string mod_, key_, short_, file_, snapshot_;
    int baseId_ = 0;
    std::vector<RecordField> fields_;
    std::vector<long> orig_, loader_, value_;
    std::vector<char> set_;
    std::string text_[2][kRecordLangs];
    long like_ = 0;
    bool scriptSet_ = false, faceAccepted_ = false;
    std::vector<long> script_, loaderScript_;
    std::string format_, name_;
    bool partner_ = false, changesOriginal_ = false, hasModel_ = false;
    std::vector<Ref> refs_;
    std::string donor_[4];
    std::vector<Raw> modelExtra_; // members of "model" the form does not edit ("scripts", "fill"): kept as they are
    bool discChecked_ = false;
    std::vector<Raw> extra_; // members of the entry the form does not edit (learnedBy...): kept as they are
    const ContentIndex *names_ = nullptr;
    bool checked_ = false, loaded_ = false;
    std::vector<std::string> problems_;
};

// Shared with digimon_model.cpp: the file and folder helpers of this unit.
std::string recordReadFile(const std::string &path);
std::string recordDataDir();
std::string recordModDir(const std::string &mod, std::string *kind = nullptr);
std::string recordCaptureStderr(void (*fn)());
// True for a loader line that only says the Studio's in-process loader lacks something the game has (the virtual file numbers of a motions copy): not a problem of the mod.
bool recordLoaderNoise(const std::string &line);
bool recordWriteWholeFile(const std::string &file, const std::string &text, std::string &why);
// Writes <file> ({"format", other members, "new": {...}}) with entry `key` replaced by `entry` (its JSON text, members at depth 3), added when missing; the others stay.
bool recordWriteContentEntry(const std::string &file, ContentType type, const std::string &key, const std::string &entry, std::string &why);
// W36a: the opposite of recordWriteContentEntry: takes the entry `key` out of the file's "new" object and keeps every other one (a file that is not there is fine).
bool recordRemoveContentEntry(const std::string &file, ContentType type, const std::string &key, std::string &why);
// The text recordWriteContentEntry (or, with `erase`, recordRemoveContentEntry) would write for the content file whose current text is `srcText` (`exists`: the file is there), without writing it.
bool recordContentFileText(const std::string &srcText, bool exists, ContentType type, const std::string &key, const std::string &entry, bool erase, std::string &out, std::string &why);
// W38c: many files at once, all or nothing. {path, whole new text} pairs. A read-only file is refused before anything is written; the new texts go to temporary files first and are renamed into place
// after; if a rename fails the files already replaced are put back from their originals. `why` says what happened.
bool recordWriteFilesAtomic(const std::vector<std::pair<std::string, std::string>> &files, std::string &why);
// The width in pixels of a text as the game's text layer measures it (its longest line); -1 when a character has no glyph or the metrics are not available.
int recordTextWidthPx(const std::string &text);
// The reference of the original Digimon (<data>/content/digimon.json): kind 0 none, 1 partner form, 2 enemy; the English name; whether a new Digimon can be based on it.
int recordOriginalNamed(ContentType type, const std::string &name); // "dw3:digimon/12" -> 12, -1 for anything else
int recordDigimonKind(int id);
std::string recordDigimonName(int id);
bool recordDigimonBase(int id);
// W21f: the animation script (0..17) of an original technique (content/techs.json), -1 when the export does not say; and whether an original fighter's effects archive
// holds that script (its "scriptSlots"): 1 yes, 0 no, -1 when the export cannot tell.
int recordTechScript(int tech);
// W37a: what an original technique gives its battle script (TechData script, scriptEffect, scriptSound, and the stage WFIGHTMN_startTech gives a technique with an
// element or a family, else -1), the way the game's own preview reads them. False when the export does not have the technique.
struct TechScriptData {
    int script = -1, effect = 0, stage = -1, sound = 0;
};
bool recordTechScriptData(int tech, TechScriptData &out);
int recordFighterHasScript(int fighter, int script);
// W35e: up to `max` English names of original techniques whose animation script is one of `scripts` (real examples for a slot's name); empty when the export is not loaded.
std::vector<std::string> recordTechNamesOfScripts(const std::vector<int> &scripts, int max);
// The Studio's way to the disc for the Digimon loader: the host's hook (StudioOptions.digimonBase) and the disc the command line named.
void recordSetDiscHook(int (*hook)(const char *disc), const char *disc);
// True when the Studio has the disc (the host opened it for its files and handed the loaders what they need, the model baker's "from" originals included).
bool recordDiscReady();
// What the Studio cannot check without the game's disc, in words (the wizard's checklist says it once, at its top).
std::string recordDiscMissingNote();

// "Item 12 / Technique 225 / Card 7 (no name in the game)": what the Studio calls an original whose text file holds only a placeholder.
std::string recordPlainFallback(ContentType type, int id);
// True when original technique `id` is the first technique of an original enemy (BattleTableEntry.techs[0]): its normal attack, which the game
// announces as "Attack!" and never by name (first_tech.c).
bool recordEnemyNormalAttack(int id);
// True when original technique `id` is one the game names "a": an attack (the battle menu's Attack), not a technique of its tech menu. The Studio lists the two apart.
bool recordIsAttack(int id);

// W24: a technique field's value in words ("element" 2 -> "Fire", "effect" 8 -> "HP drain", "icon" 2 -> "Physical", "kind", "family"); "" when the field has no names
// or the value none. A name the game's code does not give (its constant) carries "(inferred)": it is named from the techniques that use it.
std::string recordValueName(ContentType type, const std::string &field, long value);
// True when recordValueName names this field (its values are picked by name, not typed).
std::string recordScriptValueName(const std::string &field, long v); // scriptStage/scriptEffect/scriptSound in words
std::string recordFieldPlain(ContentType type, const std::string &name); // the field as a person reads it in the UI language, "" when it has no such name
bool recordFieldHasNames(ContentType type, const std::string &field);

// The originals a record can be based on, with their names, filtered by the words of `query` (any case; every word must be in the name, the number or
// the detail). In the order of the game's numbers; techniques: the named ones first, then the attacks.
struct RecordBase {
    int id = 0;
    std::string title, detail;
    int top = -1, type = 0; // an item's group (item_groups.h), -1 for anything else
    bool attack = false;    // a technique the game names "a" (recordIsAttack): listed after the named techniques, apart
};
std::vector<RecordBase> recordBaseChoices(const ContentIndex &ix, ContentType type, const std::string &query);

// "New...": adds the entry `key` (a-z 0-9 - _) based on original `baseId` to <mod>/content/items.json or techs.json (made when missing), or makes the card
// folder <mod>/cards/<key>/card.json, with no change of values and the key as its English name. False with a reason when the key is taken or bad, the mod is not a content mod or the base is not an original.
bool recordCreate(const std::string &mod, ContentType type, int baseId, const std::string &key, std::string &why);
// A valid unused key suggested for a base: its name as lower case words joined with "-" ("new-item-12" when the name is a placeholder).
std::string recordSuggestKey(const std::string &mod, ContentType type, const std::string &baseName, int baseId);

#endif
