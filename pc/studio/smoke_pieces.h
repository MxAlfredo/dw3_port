// The headless proof of the piece library (--studio-test-pieces, W8b): on a scratch COPY of training-field:lower it places the s405 drop piece (one backgroundPart, the wall of
// 16 x 22 - 17 px of floor, the trigger strip, the drop slot arg 22), undoes it (everything gone), redoes it, saves and reopens (it stays), validates, places every starter piece
// and an object of stage 330's sheet, removes a placed piece as one edit, and saves a region of the original stage 405 as a piece of its own (DW3_USER_DIR must be a scratch folder).
// Prints one line per step and "studio: pieces script ok"; false with a reason in err.
#ifndef DW3_STUDIO_SMOKE_PIECES_H
#define DW3_STUDIO_SMOKE_PIECES_H

#include <memory>
#include <string>

#include "stage_view.h"

// Registers the nine background cut-outs the starter catalogue used to hold (test fixtures, as the user's own pieces: DW3_USER_DIR must be a scratch folder). False with a reason in err.
bool smokeRegisterArtPieces(std::string &err);
bool runPiecesTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
