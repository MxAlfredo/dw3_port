// The headless proof of ALL the starter pieces on one stage (--studio-test-pieces-all <mod>:<name>, L118). The 96 sprite pieces of the starter catalogue come from 49 original stages' object
// sheets; a stage that draws objects of several sheets gets one merged sheet (ADR-021, shim/stage_art.c saMergeSheets: 3 VRAM pages, 16 palette rows, 254 frame ids). On the blank stage the
// flag has just made, this places every starter piece, prints what the Studio says about the stage (the limits it names), saves, reloads, runs `--validate-mod` and starts the game on
// the stage the way the Test button does. It prints the game's own log line of the merged sheet (frames, pieces, pages and palette rows) and fails when the game does not exit with 0.
#ifndef DW3_STUDIO_SMOKE_PIECES_ALL_H
#define DW3_STUDIO_SMOKE_PIECES_ALL_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "stage_view.h"

// `buildCommand` makes the Test button's command line (this executable, the disc, --start-stage ...) with the frame count given.
bool runPiecesAllTest(std::unique_ptr<StageView> &pv, const std::function<bool(int, std::vector<std::string> &, std::string &)> &buildCommand, std::string &err);

#endif
