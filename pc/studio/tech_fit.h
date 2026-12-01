// W37d: what a technique's script asks of the fighter that plays it. Every command of a script is either REUSABLE (it names something global: a sprite effect, an effect
// model, a stage, a sound) or BOUND to the fighter it was written for (a motion number of its own model, a jump or a move, a camera shot, a position tuned to its body),
// or neither (waits, hits, fades). From that the technique's needs follow (the motion slots, the camera rows, whether it can be mirrored to the other side), and so does the
// answer to "which fighters can use it as it is": the originals of the game (their motion tables, shim/model_export.h modelExportInfo) and the open mod's Digimon (their
// effective model). The slots question is model_techs.h techMissingSlotsFrom, the one the Techniques tab already asks; nothing here plays or draws a script.
#ifndef DW3_STUDIO_TECH_FIT_H
#define DW3_STUDIO_TECH_FIT_H

#include <cstdint>
#include <string>
#include <vector>

#include "model_doc.h"
#include "model_techs.h"
#include "tech_script.h"

// One command: what is global in it (reusable) and what is the fighter's own (bound). A command can be both (a sprite effect id is reusable, its fixed position is bound);
// both false for the timing commands (wait, hit, fade, the closing command).
struct TechTag {
    bool reusable = false, bound = false;
    std::string reusableWhat, boundWhat; // "sprite effect 12" / "motion slot 14", "fixed position", "camera shot 3"... in the Studio's language
};
TechTag techCommandTag(const ScriptCmd &c);

// What a whole script needs and what it brings.
struct TechNeeds {
    bool ok = false;
    std::vector<int> motionSlots;  // the own model's motion slots the script plays (a motion command of model 0 with a slot of 2 or more), ascending
    std::vector<int> shots;        // the fighter camera shots (0..7) it names, ascending
    int rawCameras = 0;            // camera commands with a view of its own (positions tuned to the stage and the models)
    int casterRows = 0;            // camera rows of the caster's own side the shots read (a partner: up to row 11 for shots 1-4; an enemy: up to row 2 for shots 5-7); 0 none
    bool sideBound = false;        // it cannot be turned into the other side's script: a camera with a view of its own, or a partner's top view (shot 4); script_mirror.h
    int jumps = 0, moves = 0, turns = 0, fixedPositions = 0; // bound commands: jumps, moves (also home / away), turns, sprite effects and effect models at a place of the stage
    std::vector<int> sprites, effectModels, stages, sounds;  // the global ids it uses, ascending, no repeats
    int reusableCmds = 0, boundCmds = 0, neutralCmds = 0;    // by command (a command both reusable and bound counts in both)
    int bothCmds = 0;
};
// `casterPartner`: the script's caster is on the partner side (its shots 1-4 are its own cameras), else on the enemy's (shots 5-7).
TechNeeds techNeeds(const TechScript &s, bool casterPartner);
// One line each for the Techniques tab: "Reusable: sprite effects 2, 64; effect model 65; stage 33; sounds 39, 99" and "Bound to this fighter: motion slots 14, 15; 2 jumps; ...".
std::string techReusableText(const TechNeeds &n);
std::string techBoundText(const TechNeeds &n);

// What a fighter offers a technique.
struct FighterCaps {
    bool ok = false;
    std::string ref;       // "dw3:digimon/12" or "<mod>:<key>"
    std::string name;
    bool partner = true;
    bool mod = false;
    uint64_t slots = 0;    // bit n: motion slot n has a motion
    int cameraRows = 0;    // the rows of its camera table (a partner 12, an enemy 3)
};
// The originals of the game (every fighter the fighters file lists), read once from the disc; empty without it.
const std::vector<FighterCaps> &techOriginalFighters();
// The Digimon `key` of `mod` through its effective model (motion slots by donor, fill and own folder) and its camera donor.
bool techModFighter(const std::string &mod, const std::string &key, FighterCaps &out, std::string &why);
// The Digimon of `mod` (every digimon/<key>/digimon.json of the mod), through techModFighter.
std::vector<FighterCaps> techModFighters(const std::string &mod);

// A technique on one fighter.
struct TechFit {
    bool usable = false;                 // as it is: nothing missing
    std::vector<int> missingSlots;       // motion slots the script plays that the fighter has no motion for (techMissingSlotsFrom)
    bool camerasMissing = false;         // the caster's own camera rows the shots read are not in its table
    bool needsMirror = false;            // the script is the other side's: the loader converts it (script_mirror.h)
    bool cannotMirror = false;           // ... and it cannot (a camera with a view of its own, shot 4): the fighter must be of the script's side
};
// `scriptPartner`: the script was written for a partner caster.
TechFit techFitOn(const TechNeeds &n, bool scriptPartner, const FighterCaps &f);

// A technique's report: which fighters can play its script as it is, and what the others lack.
struct TechFitReport {
    TechNeeds needs;
    bool scriptPartner = true;
    int originals = 0, originalsUsable = 0;
    std::vector<int> usableOriginals;                 // up to the first 12 by number
    std::vector<std::pair<int, int>> lackedSlots;     // (slot, how many originals lack it), most lacked first
    int originalsWrongSide = 0;                       // lacking nothing else, but of the other side and the script cannot be mirrored
    std::vector<std::pair<FighterCaps, TechFit>> mods; // the open mod's Digimon with their answer
};
// `modFighters`: the open mod's Digimon (techModFighters), empty for none.
TechFitReport techFitReport(const TechNeeds &n, bool scriptPartner, const std::vector<FighterCaps> &modFighters);

// An original technique's script as its first user casts it: the technique's data (script, effect, stage, sound), the fighter that lists it among its skills or techs
// and that fighter's archive slot decoded with the technique's own values. False with a reason when no original fighter uses it or the slot is not there.
bool techOriginalScript(int tech, TechScript &out, int &caster, bool &casterPartner, std::string &why);
// The original techniques of the game (their numbers, ascending, from content/techs.json).
std::vector<int> techOriginalTechs();
// The original fighters that list technique `tech` among their skills or techs, ascending (the Digimon that use it).
std::vector<int> techOriginalUsers(int tech);

#endif
