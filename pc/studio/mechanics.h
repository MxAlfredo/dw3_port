// The Mechanics guide (World Editor W14d): a read-only reference of how the game's numbers work, for the modder who edits Digimon, evolutions and gyms.
// Attributes (the six stats and seven resistances, the elements and the family bonus), digivolutions (the evolution table's rules and the original entries) and gyms
// (what each training raises, what it costs). Every fact is either read from the game's own tables (the element pairs come from FIGHTSTG_opposedElements, the
// evolutions and gyms from data/tables/*.json, the values of a Digimon from its record) or is a rule of the decomp stated with its file and line in mechanics.cpp.
// What the data or the decomp does not prove is left out or says so. Nothing here changes a file.
#ifndef DW3_STUDIO_MECHANICS_H
#define DW3_STUDIO_MECHANICS_H

#include <string>
#include <vector>

struct StageBrowser;
class RecordDoc;

extern const char *const kMechanicsWindow;

// ---- attributes ----

constexpr int kMechElements = 7; // the resistances, in the game's order: fire, water, ice, wind, thunder, machine, dark (record keys "resistances.0".."6")
const char *mechElementName(int i); // "Fire", in the Studio's language
// The element a Field of element `i` weakens (an index 0..6), read from the game's FIGHTSTG_opposedElements; -1 for a bad index.
int mechElementWeakens(int i);
// The element whose Field weakens element `i` (the reverse of the above), -1 when none does.
int mechElementWeakenedBy(int i);
// The damage multiplier, in percent, of a magic technique of an element against a target with `resist` in that element (damage.c:141-150).
int mechResistPercent(int resist);
// Percent more damage a technique of the target's own family does (damage.c:48-51 and 170-172), and what a family value means (values under 2 are none).
int mechFamilyBonusPercent();
bool mechFamilyIsSome(int family);
// The explanation of a family value for a Digimon form's hover: the rule, and how many original Digimon share the family.
std::string mechFamilyAbout(int family);
// W24: the game names no family, so these are the Studio's words, proven where a "Buster" technique names the family (Dino, Devil, Wing, Bug, Fish, Dramon
// Buster) and by the members elsewhere (`inferred`: true then). "Family 8 (insects: Kabuterimon, Stingmon...)", the members read from the exported Digimon;
// "No family" for the values under 2.
std::string mechFamilyLabel(int family, bool *inferred = nullptr);
// W24: a battle scene (an arena of the game's FIGHTSTG list, 1-55) by name. 0 is the default scene; 33-53 are the element arenas (33 + element * 3, +1 strong, +2 the
// third variant: counterattack.c); the others only have the number and the file the game's battle test lists ("MEFT0054"): the game names no arena.
std::string mechArenaName(long arena);
// What a stat does in a battle ("stats.strength", "stats.attack"), in a few words for the guide's table; "" for anything else.
std::string mechAttributeBrief(const std::string &fieldName);
// The full rule with its file and line, for the hover: a stat's, or what a resistance does ("resistances.3"); "" for anything else.
std::string mechAttributeAbout(const std::string &fieldName);
// The plain name of a stat key ("strength" -> "Strength"; an enemy's "attack" is its Strength).
std::string mechStatName(const std::string &key);

// ---- the Digimon form's summary ----

struct MechSummaryRow {
    std::string field;      // "stats.strength", "resistances.2"
    std::string label;      // "Strength", "Fire"
    long original = 0, result = 0;
    bool resistance = false;
    std::string about;      // the hover
};
struct MechSummary {
    std::vector<MechSummaryRow> stats, resistances;
    int family = 0;          // the record's family value
    long originalFamily = 0;
    std::string familyAbout; // the hover of the family chip
    bool ok() const { return !stats.empty(); }
};
// The selected Digimon's six (or five) stats and seven resistances, the record's result beside the original, and its family.
MechSummary mechSummary(const RecordDoc &d);
void drawMechanicsSummary(const MechSummary &s, bool editable);

// ---- digivolutions ----

struct MechEvoRow {
    int partner = 0, entry = 0;    // the table key partner * 100 + entry
    int form = 0;                  // DIGIMON_DATA row + 1 the partner learns (0: the entry is unused)
    int need1 = 0, need1Level = 1, need2 = 0, need2Level = 1;
    int stat = 0, value = 0;       // 0 none, 1-6 a stat, 7 the level, 8-14 a resistance
};
struct MechEvolutions {
    bool ok = false;
    std::vector<MechEvoRow> rows;  // the original 44 entries of each of the eight partners
    int used = 0;                  // the rows that name a form
};
const MechEvolutions &mechEvolutions();
// The original fighter ("dw3:digimon/<id>") a table value names (DIGIMON_DATA row + 1), 0 when it names none (W36b: the wizard starts a form from it).
int mechFormFighter(int rowPlusOne);
// "Greymon" for the form a table value names (DIGIMON_DATA row + 1), "" when it names none.
std::string mechFormName(int rowPlusOne);
// What the entry asks, in words: "Agumon at level 20", "Strength 280"; "" when it asks nothing.
std::string mechEvoNeeds(const MechEvoRow &r);
// The plain name of the stat a requirement or training names (1-6 stats, 7 level, 8-14 resistances).
std::string mechStatByNumber(int stat);

// ---- gyms ----

struct MechTraining {
    int gym = 0, slot = 0, id = 0, stat = 0, other = 0;
    std::string label; // the game's name of the training ("Punch")
};
struct MechGain {
    int base = 0, range = 0; // the result is base + a random number from 0 to range - 1
};
struct MechGyms {
    bool ok = false;
    std::vector<MechTraining> trainings; // the entries with an id, in table order
    int cost[3] = {0, 0, 0};             // training points per intensity (gym_intensity_costs)
    MechGain statGain[12];               // gym_stat_gains: column = kind * 6 + bonus * 3 + intensity
    MechGain statLoss[3];                // gym_stat_losses by intensity
    MechGain hpmpGain[9];                // gym_hp_mp_gains: slot = intensity * 3 + tier
    std::vector<int> gymNumbers;         // the gyms that have a training
};
const MechGyms &mechGyms();
std::string mechTrainingEffect(const MechTraining &t); // "Raises Strength", "Raises Fire resistance; may lower Defense"

// Forgets what was read from the data (the next call reads again): the proof and a changed data folder.
void mechanicsReload();

// ---- the window ----

void mechanicsRequestShot(int section = 0); // the screenshot: 0 attributes, 1 digivolutions, 2 gyms open
void drawMechanicsGuide(const StageBrowser *browser);

#endif
