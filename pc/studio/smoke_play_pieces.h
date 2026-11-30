// The headless proof that the GAME starts on a stage with placed pieces (--studio-test-play-pieces, W15g). Every other proof stops at the Studio's own reading of the stage; this one
// places a starter sprite piece AND a captured piece of your own with a cut-out mask on the opened mod stage (a scratch COPY of training-field:lower), saves it, and runs the game on it
// with the command of the Test button (headless, a frame budget, --start-stage). It fails when the game exits with a code other than 0 or prints a line with "rejected" or
// "unknown key". Needs the disc (the command's disc is the one the game remembers: DW3_SETTINGS with a [disc] path) and the exported data (stage 330) with DW3_USER_DIR a scratch folder.
#ifndef DW3_STUDIO_SMOKE_PLAY_PIECES_H
#define DW3_STUDIO_SMOKE_PLAY_PIECES_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "stage_view.h"

// `buildCommand` makes the game's headless command line for the opened stage (the Test button's, with a frame count); false with a reason when there is no disc.
bool runPlayPiecesTest(std::unique_ptr<StageView> &pv, const std::function<bool(std::vector<std::string> &, std::string &)> &buildCommand, std::string &err);

#endif
