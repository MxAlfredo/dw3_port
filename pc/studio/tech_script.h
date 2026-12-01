// W37a: a technique's battle script as readable rows. The bytes come from the effects archive of the fighter that casts it (the donor model_techs.h resolves), the
// rows from the headless decoder (shim/script_decode.h), which follows the game's own clock; the Studio only words them. A script row is "Motion 14 (Attack)",
// "Sprite effect 123 at (x, y, z)", "Wait 12"... with the tick it runs on, and a note on whatever the clock had to guess (a motion the model has no length for, a file
// that loads, a hit's sound).
#ifndef DW3_STUDIO_TECH_SCRIPT_H
#define DW3_STUDIO_TECH_SCRIPT_H

#include <string>
#include <vector>

#include "model_techs.h"

extern "C" {
#include "../shim/model_view.h"
#include "../shim/script_decode.h"
}

struct TechScript {
    bool ok = false;
    std::string why;         // when !ok: what stopped it (the slot is empty, the disc is not there, the bytes are no script)
    int fighter = -1, slot = -1; // whose archive and which of its 18 scripts were read (a "scripts" override: the donor's)
    std::vector<ScriptCmd> cmds;
    int endTick = 0;         // the script's own length in 1/60 s ticks
    int total = 0;           // endTick, or later when a sprite effect it starts is known to last longer
    int approx = 0;          // SCRIPT_APPROX_* of every row, or'ed
};

// Decodes the script `row` plays: the bytes of its slot of its effects archive (the "scripts" override's source when the form replaces it), the technique's own
// effect / stage / sound resolved, and the length of each motion of the caster's own model taken from `motions` (the model the Digimon plays with, nullptr when
// not known). `enemy`: the caster stands on the enemy side.
bool techScriptDecode(const TechRow &row, bool enemy, const ModelView *motions, TechScript &out);
// The same for a script given as bytes (W37e: an edited script in memory, or a mod's own file encoded): `row` gives it the technique's effect, stage and sound, `out.fighter` and
// `out.slot` are -1 (no archive plays it).
bool techScriptDecodeBytes(const TechRow &row, bool enemy, const ModelView *motions, const unsigned char *bytes, size_t len, TechScript &out);
// The same for one slot of an original fighter's archive with nothing resolved (the proof walks every slot of every fighter with it).
bool fighterScriptDecode(int fighter, int slot, const ScriptContext *ctx, TechScript &out);

// The row's words ("Motion 14 (Attack)", "Wait 12 ticks") and its note (what the clock guessed, the raw numbers), in the Studio's language.
std::string scriptRowText(const ScriptCmd &c);
std::string scriptRowNote(const ScriptCmd &c);
std::string scriptApproxText(int approx);
// "134 ticks (2.2 s)" for a length in 1/60 s ticks.
std::string scriptLengthText(int ticks);

// Draws the rows as a table (tick, what) with the length under it; `id` makes the ImGui ids unique.
// A click on a row selects it (its words in the Inspector; the editor's row, editable there, when `inEditor`: the script is the one the editor has open).
void drawTechScript(const char *id, const TechScript &s, bool inEditor = false);

#endif
