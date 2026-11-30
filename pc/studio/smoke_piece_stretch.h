// The headless proof of the resizable movement pieces (--studio-test-piece-stretch, W15d): a ladder (vertical middle segment) and a flight of stairs (diagonal one), both saved as the
// modder's own pieces with a stretch, are placed on a scratch COPY of training-field:lower and stretched to 3 segments and back. For each it checks the composed picture against an
// independent model (start + middle x 3 + end, each cut by the piece's cut-out), the floor cells against the band pattern repeated, the climb strip growing by two segments with its type and
// arg, that one undo restores each step, that the record holds the length and survives a save and reopen, that move and remove still take everything with them, and that a prop refuses a
// stretch. DW3_USER_DIR must be a scratch folder. Prints one line per step and "studio: piece stretch ok".
#ifndef DW3_STUDIO_SMOKE_PIECE_STRETCH_H
#define DW3_STUDIO_SMOKE_PIECE_STRETCH_H

#include <memory>
#include <string>

#include "stage_view.h"

// The two stretchable fixtures (ladder-s, stairs-s) and a plain prop, saved as the modder's own pieces unless they are already there (the screenshots use them too).
bool smokeRegisterStretchPieces(std::string &err);
bool runPieceStretchTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
