// W29 (S21): the "New Digimon" template. One wizard (an enemy, or a partner pack of 1 to 3 forms) that never leaves a broken Digimon: the model by reference with the empty motion
// slots filled or the form's own model, every technique checked against the model that plays it, the base's 2D art copied, the evolution levels shown next to the originals', an
// optional place in an encounter, and a checklist read from the files and the game's own loaders, where each failing step has a button that fixes it or says why not.
// partnerMakePack / enemyMake (partner_model.h) do the creating and call these pieces; nothing here is a second writer of records.
#ifndef DW3_STUDIO_NEW_DIGIMON_H
#define DW3_STUDIO_NEW_DIGIMON_H

#include <string>
#include <vector>

#include "partner_model.h"
#include "records_model.h"

// The model of one new form (digimon/<key>/): by reference (the four donors: template and effects of the base, model and motions of `modelFrom`, 0 = the base) or its own
// model/ folder started from an original (modelCreate). Sets the donors on the open record; the caller saves it.
bool newDigimonModelSetup(RecordDoc &form, const std::string &mod, const std::string &key, int baseId, int modelFrom, bool own, bool partner, std::string &why);
// After the form is saved: when its model is by reference and some motion slot is empty, sets "fill" to a slot the motions donor has (the generic attack 14 when it can) and saves.
// `slot` gets the slot (-1: none was needed or the Studio has no disc to measure it). False with a reason only when the record cannot be written.
bool newDigimonFill(const std::string &mod, const std::string &key, const ContentIndex &ix, int &slot, std::string &why);

// The levels the eight original partners ask for in their evolution list (the "level" entries): the first links (no earlier form needed) or the later ones. known = false when
// the data folder has none.
struct EvoRange {
    bool known = false;
    int lo = 0, hi = 0;
};
EvoRange newDigimonOriginalEvoRange(bool laterLinks);

// Adds the enemy `key` of `mod` to content/encounters.json (format encounters-v1: made when missing, every other placement kept) at encounter 1..334, slot 1..3. Refuses a slot
// another enemy of this file already holds. `level` 1..99.
struct NewPlace {
    int encounter = 0, slot = 1, level = 5, hp = 100, mp = 0, strength = 16;
};
bool newDigimonPlace(const std::string &mod, const std::string &key, const NewPlace &p, std::string &why);
// W36a: the placements of that file that use the enemy `key` ((encounter, slot) pairs), and their removal (`removed` counts the cells; every other placement is kept).
std::vector<std::pair<int, int>> newDigimonPlacements(const std::string &mod, const std::string &key);
bool newDigimonUnplace(const std::string &mod, const std::string &key, int &removed, std::string &why);

// The whole checklist of a new Digimon: partnerPackSteps (a partner: `key` is the partner, `team` its team) or enemySteps (an enemy), plus, for each own form: the model and its
// fill, one line per technique the game would refuse (or the model cannot play), the 2D art files, the evolution levels, and the loaders' lines about its names. The steps with a
// `fix` have a button: newDigimonFix runs it.
std::vector<PackStep> newDigimonSteps(bool partner, const std::string &mod, const std::string &key, const std::string &team, const ContentIndex &ix);
// Runs the fix of `step`. `place` is what FixPlace writes. False with a reason.
bool newDigimonFix(const PackStep &step, const std::string &mod, const ContentIndex &ix, const NewPlace &place, std::string &why);

#endif
