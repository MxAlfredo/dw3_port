// DNA (the pair technique) and blast forms in the Studio (World Editor W33b, S23): what a partner form pairs with, the mod's own pair records
// (<mod>/content/dna.json, format "dna-v1", pc/shim/dna_ext.h) and the five blast forms of a form of the mod (digimon/<key>/digimon.json "blastForms").
//
// Nothing here is a second parser or a second set of rules: after every Save the game's own loaders run (itemExtLoad, techExtLoad, digimonExtLoad, which loads
// dna.json) and what they made of the records is read back, with the lines they logged about them.
#ifndef DW3_STUDIO_DNA_MODEL_H
#define DW3_STUDIO_DNA_MODEL_H

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "content_index.h"

// One pair of a form, as the game will play it.
struct DnaPair {
    std::string other;     // the other form ("dw3:digimon/259", "betamon-pack:seadramon")
    std::string tech;      // the pair technique ("dw3:tech/374", "betamon-pack:torrent-dragon")
    std::string digimon;   // the Digimon that comes out ("" when the game's own script decides and the Studio cannot read it)
    int mp = 0;            // what both partners pay
    bool original = false; // the game's own pair (read only)
    bool replaced = false; // an original pair that a record of a mod replaces
    std::string record;    // "<mod>:<key>" of the record that makes it ("" for an original)
    std::string takes;     // a record's pair: the original form this record's new form takes the place of ("" for an original pair, and for the form that stays)
    int up = 0, back = 0;  // a record's framing of the new model, percent of its height (0: automatic)
};

// One of the game's own pairs, the ones a record builds on (a record swaps one form of it for another form). Heights are the measured model heights (-1 unknown).
struct DnaScene {
    std::string a, b, result; // "dw3:digimon/259", "dw3:digimon/260", "dw3:digimon/254" ("" when the script cannot be read)
    int tech = 0;             // the pair technique, 1-based
    int heightA = -1, heightB = -1, heightResult = -1;
};

// What the loaders make of a set of forms: their pairs and their blast forms. Runs the loaders once.
struct DnaView {
    std::map<std::string, std::vector<DnaPair>> pairs;               // form -> pairs (the game's, then the mods')
    std::map<std::string, std::array<std::string, 5>> blast;         // form -> the five blast forms by tier ("" for none)
    std::vector<DnaScene> scenes;                                      // the game's own pairs (11), the ones a record builds on
    std::map<std::string, int> animates;                               // partner form -> 1 it has motions 12 and 56 (can come out), 0 it lacks one, -1 unknown
    std::vector<std::string> problems;                                 // the loaders' lines about dna.json and blastForms
};
DnaView dnaView(const std::vector<std::string> &forms);

// The levels each blast tier covers, in the UI language ("Level 1-3").
std::string dnaBlastTierWord(int tier);

// The mod's content/dna.json, edited as a list of records. `open` reads it (none yet is an empty list); `save` writes it and returns the loaders' verdict.
class DnaDoc {
public:
    // A record swaps ONE form of an original pair for another form: `b` is the original form that stays (it keeps its slot and role), `a` the form that takes its
    // partner's place. `digimon` "" = the pair's own result (never moved). up/back: the framing of the new model, percent of its height (0 automatic).
    struct Rec {
        std::string key, a, b, tech, digimon;
        int up = 0, back = 0;
    };
    bool open(const std::string &mod, std::string &why);
    bool isOpen() const { return open_; }
    const std::string &mod() const { return mod_; }
    const std::vector<Rec> &records() const { return recs_; }
    bool changed() const;
    // Adds or replaces (same key) a record; refuses a key that is not 1-48 of a-z, 0-9, - and _ and a record with an empty name.
    bool set(const Rec &r, std::string &why);
    void remove(const std::string &key);
    // The loaders' own words for a record as it is now, before it is saved ("" when they take it).
    std::string check(const Rec &r) const;
    bool save(std::string &why);
    // The framing a record had when the file was opened (a record added since: when it was first set): what "Recommended" goes back to. False for an unknown key.
    bool shipped(const std::string &key, int &up, int &back) const;
    std::string file() const;
    const std::vector<std::string> &problems() const { return problems_; }

private:
    std::string text() const;
    bool open_ = false;
    std::string mod_, notes_, snapshot_;
    std::vector<Rec> recs_;
    std::vector<std::string> problems_;
    std::map<std::string, std::pair<int, int>> shipped_;
};

// The framing of ONE record being edited by hand: the values are read only until "Edit framing"; the sliders move a draft, and nothing reaches the file until Save.
// Cancel drops the draft, Recommended takes the framing the record had when the file was opened, Automatic is 0 / 0.
struct FramingDraft {
    bool editing = false;
    int up = 0, back = 0;                 // the draft
    int savedUp = 0, savedBack = 0;       // what the file holds now
    int shippedUp = 0, shippedBack = 0;   // what the file held when it was opened
    // Reads the record's saved and shipped framing and starts the draft from the saved one. False when the record is not in the document.
    bool begin(const DnaDoc &doc, const std::string &key);
    void cancel() { editing = false; }
    void recommended() { up = shippedUp, back = shippedBack; }
    void automatic() { up = back = 0; }
    bool dirty() const { return editing && (up != savedUp || back != savedBack); }
    // Writes the draft: checks it with the loaders' words, sets the record and saves the file. On success the draft closes and the saved values are the draft's.
    bool save(DnaDoc &doc, const std::string &key, std::string &why);
};

// The record that swaps one form of the game's pair `pairFirst` (DnaScene::a) for `newForm`: `replaceFirst` true replaces the pair's first form (the second stays), false the second.
// Refuses a new form that is itself one of the game's pair forms (an original in a foreign slot) and an unknown pair, in words. Key, technique and result are left to the caller.
bool dnaRecordFor(const DnaView &v, const std::string &pairFirst, bool replaceFirst, const std::string &newForm, DnaDoc::Rec &out, std::string &why);
// What a record builds on: the game's pair that has its form `b` (and which of its two forms stays), nullptr when `b` is not a form of one.
const DnaScene *dnaPairOf(const DnaView &v, const std::string &keptForm);

// The command that shows a pair's animation in the game: its battle test plays the pair technique (script 12) of form `a` with `b` as its pair, so the two models come
// in and the Digimon of the record comes out, with the game's own code. State-driven: the game starts straight in it, nobody presses anything.
struct DnaPlay {
    std::vector<std::string> args;
    std::vector<std::pair<std::string, std::string>> env;
};
// speed: BATTLE_SPEED_* (0 normal, 1 x1.5, 2 x2, 3 x3) the test plays at, passed as DW3_PREVIEW_SPEED; the player's own setting is never read or written
bool dnaPlayCommand(const std::string &a, const std::string &b, const std::string &tech, const std::string &exe, const std::string &disc, DnaPlay &out, std::string &why, int speed = 0);

// Sets the five blast forms of the form `key` of `mod` (digimon/<key>/digimon.json, a partner form of the mod): names, "" for none (the base's stays then). Keeps every other member.
bool dnaSetBlast(const std::string &mod, const std::string &key, const std::array<std::string, 5> &forms, std::string &why);

#endif
