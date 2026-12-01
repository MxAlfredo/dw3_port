// Reference pictures of a DNA record (W34f): the close-up where a pair's shot holds, the original form's next to the new model's with the record's framing, captured by
// running the game's own preview headless (`boot <disc> --preview-technique <frames> <stem>.png 0 "" <frame list>`, the multi-frame capture that already exists), once per
// (pair, framing, mod files). Nothing is drawn or run here: this builds the command lines and file names the Studio runs and reads; the pictures are read from the player's
// own disc at runtime and live only in the user's cache folder, never in a mod or in the repository.
#ifndef DW3_STUDIO_DNA_SHOTS_H
#define DW3_STUDIO_DNA_SHOTS_H

#include <string>
#include <utility>
#include <vector>

#include "dna_model.h"

// The frames of the pair animation (script 12, normal speed, counted from the start of the run) where the model that matters has stopped and its face is on the screen.
// Evidence (the preview of ExVeemon + Stingmon, tech 374, frames every 20): the caster's close-up comes in by f280, stays put to about f340 and leaves by f360; the incoming
// form's comes in by f440, stays to about f500 and leaves by f540 (the scripts of the pairs share these times). The middle of each stop is taken.
constexpr int kDnaHoldCaster = 310;
constexpr int kDnaHoldIncoming = 470;

// One run of the game: what to start and the pictures it leaves.
struct DnaShotRun {
    std::vector<std::string> args;
    std::vector<std::pair<std::string, std::string>> env;
    std::vector<int> frames;           // the frames captured, ascending
    std::vector<std::string> files;    // the picture of each frame, in the same order
    std::string stem;                  // what the game is told ("<dir>/<name>.png"); it writes <name>_f<frame>.png
    std::string file(int frame) const; // the picture of `frame` ("" when it is not captured)
};

// What a record needs: the ORIGINAL pair's run (the form Q the new model replaces casts, the form P that stays comes in) and the NEW one (the new model M casts in Q's
// place with the record's framing, P comes in). The close-ups are the caster's (Q and M, f310) and P's (the incoming one, f470, the same in both runs: it is taken from the original's).
struct DnaShotPlan {
    std::string dir;                   // <cache>/dna-shots/<record>
    std::string q, p, m;               // the form replaced, the form that stays, the new form
    DnaShotRun original, mine;
};

// The frames each run captures (ascending, at most 8: the game's limit of one capture list); `original` the original pair's run.
std::vector<int> dnaShotFrames(bool original);
// The frame budget of a run that captures `frames`: the last one has to be inside it.
int dnaShotBudget(const std::vector<int> &frames);

// A hash (16 hex digits) of the files of a mod's folder (names, sizes, times): when a model, a script or the record changes, the pictures are made again.
std::string dnaModSignature(const std::string &mod);
// The technique of the game's own pair `q` + `p` ("dw3:tech/374"), "" when they are not a pair.
std::string dnaOriginalTech(const std::string &q, const std::string &p);

// Builds the runs for the record `key` of `mod` ({a: new form, b: form that stays, tech}) with `up`/`back` as its framing (the draft or the saved one: the run takes it through
// DW3_PREVIEW_FRAMING, nothing is written). `q` is the original form the new one replaces. False and a reason when something is missing (no disc, no program, an unknown pair).
bool dnaShotPlan(const std::string &mod, const DnaDoc::Rec &rec, const std::string &q, const std::string &qTech, int up, int back, const std::string &exe, const std::string &disc,
                 const std::string &cacheDir, const std::string &modSig, DnaShotPlan &out, std::string &why);

#endif
