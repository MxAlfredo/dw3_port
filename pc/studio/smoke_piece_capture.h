// The headless proof of "select pixels -> new piece" (--studio-test-piece-capture, W15b): on the original stage 330 it selects a region with a lasso, a magic wand and a brush, captures it
// (mask rows, the exact floor cells under the selected pixels, the slots, objects, kick trees and characters inside) and checks each number against the original; saves the piece to the
// modder's own file and reads it back; places it on a scratch COPY of training-field:lower (the picture outside the mask unchanged, the floor, slots, objects and characters recreated, one undo
// and a remove restore everything); and changes the cut-out of the saved piece. DW3_USER_DIR must be a scratch folder. Prints one line per step and "studio: piece capture ok".
#ifndef DW3_STUDIO_SMOKE_PIECE_CAPTURE_H
#define DW3_STUDIO_SMOKE_PIECE_CAPTURE_H

#include <memory>
#include <string>

#include "stage_view.h"

bool runPieceCaptureTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
