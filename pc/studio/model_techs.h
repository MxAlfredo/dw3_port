// W21f: the techniques of a Digimon next to its 3D model. A technique's animation is TechData.script (0..17), a slot of the effects archive of the fighter that casts
// it (the "effects" donor of the Digimon's model, else its template, else its base; "scripts" can replace single slots with another fighter's script, docs/modding
// README 8.2). The script drives the model only by motion slot number (model_doc.h motionSlotsOfScript), so a technique plays only when the effective model has
// those slots (modelEffective). Nothing here plays the effects bytecode (W21i).
#ifndef DW3_STUDIO_MODEL_TECHS_H
#define DW3_STUDIO_MODEL_TECHS_H

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "content_index.h"
#include "model_doc.h"

struct TechRow {
    std::string ref;                // "dw3:tech/225" or "<mod>:<key>"
    std::string label;              // where the Digimon has it: "Technique at slot 6"
    std::string title;              // its name ("" when the index has none)
    int script = -1;                // TechData.script, -1 when the export cannot say
    int effect = 0, stage = -1, sound = 0; // what the technique gives its script (TechData.scriptEffect, the stage of an element or family, TechData.scriptSound)
    int effectsFighter = -1;        // whose effects archive plays it
    bool overridden = false;        // that slot of the archive is another fighter's script ("scripts")
    int overFrom = -1, overSlot = -1;   // ... (-1, -1 when it is the mod's own file)
    std::string scriptFile;         // W37e: the mod's own script of this slot (digimon-script-v1, absolute path), "" when it is an archive's
    int effectsHas = -1;            // the archive (or the override's source) has the script: 1 yes, 0 no, -1 cannot tell
    std::vector<int> slots;         // the motion slots the script plays (motionSlotsOfScript; empty when not measured)
    std::vector<int> swapScripts;   // a partner: scripts 6 and/or 8 the battle code may switch to (techs.c choosePartnerScript)
    std::vector<int> swapSlots;     // their motion slots
    std::vector<int> swapNoScript;  // of swapScripts, those the effects archive lacks (the loader refuses such a technique)
};

struct TechReport {
    bool ok = false;
    std::string why;                // when !ok
    bool partner = false;
    int effectsFighter = -1;
    std::string effectsVia;         // "effects donor" / "template" / "model" / "model.json effects" / "template of model.json" / "base"
    std::vector<TechRow> rows;
};

// The techniques of the Digimon `key` of `mod` (digimon/<key>/digimon.json): its skills and techs as the form lists them, from the file or its base.
bool modelTechniques(const std::string &mod, const std::string &key, const ContentIndex &names, TechReport &out);

// The motion slots the technique asks for (its script's, and with `includeSwap` a partner's swap scripts) that the effective model has no motion for.
std::vector<int> techMissingSlots(const TechRow &row, const EffectiveModel &model, bool includeSwap);
// The same question on any source of motions (W37d: an original fighter's motion table, a mod Digimon's effective model): of `needed`, the slots (0..61) `hasMotion` says nothing plays in.
// techMissingSlots is this with the effective model's slots; tech_fit.h asks it of every fighter.
std::vector<int> techMissingSlotsFrom(const std::vector<int> &needed, const std::function<bool(int)> &hasMotion);
// The row of one technique `techRef` as the Digimon `key` of `mod` would play it (its effects donor and "scripts" overrides, its facet for the partner's swap scripts), without the
// technique being in the Digimon's file yet: the partner editor shows what a slot's pick will do before it is saved. False and a reason when the Digimon cannot be opened.
bool techRowFor(const std::string &mod, const std::string &key, const std::string &techRef, const ContentIndex &names, TechRow &row, bool &partner, std::string &why);

// The row of technique `techRef` as original fighter `fighter` plays it from its own effects archive (the DNA animation of a pair: its first form's fighter plays script 12), no mod.
TechRow techRowOriginal(int fighter, const std::string &techRef, const ContentIndex &names, bool partner);

// W21i: "Play in the game". The game's own battle test plays the technique's script on the Digimon (boot <disc> --preview-technique with the DW3_PREVIEW_*
// variables, pc/shim/preview_args.h); the mods are read from disk when it starts, so it plays what the folder holds now.
struct TechPlay {
    std::vector<std::string> args;
    std::vector<std::pair<std::string, std::string>> env;
};

// The command that plays `row` on the Digimon <mod>:<key>. False and the reason (shown in the button's tooltip) when the script is not one of the 18 of an
// archive of effects, the archive of effects has no script in that slot, or the game cannot be started (no executable or no disc).
// `enemy`: the Digimon casts from the enemy side (DW3_PREVIEW_SIDE), `target`: who takes the hit (DW3_PREVIEW_TARGET: "dw3:digimon/<n>" or "<mod>:<key>"), "" for the battle test's own.
bool techPlayCommand(const std::string &mod, const std::string &key, const TechRow &row, const std::string &exe, const std::string &disc, TechPlay &out, std::string &why, bool enemy = false, const std::string &target = std::string());

#endif
