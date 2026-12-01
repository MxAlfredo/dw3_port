// The headless proof that a modder can always undo what they put on a stage (--studio-test-undo-anything): on a scratch COPY of training-field:lower it places the stairs piece and
// saves (the first Save keeps the version before the session), reloads the stage as after a restart, picks the piece with the Select tool's hit test and removes it through the
// function the Inspector button and Delete call; paints a 3 x 2 texture block and erases its middle column (split parts, composed picture, floor untouched), a corner of a block,
// and a stage past 256 parts; checks the session copy equals the stage as first opened, restores it (the stage folder is byte-equal to the original) and that Test asks before
// saving a dirty stage. Prints one line per step and "studio: undo-anything script ok".
#ifndef DW3_STUDIO_SMOKE_UNDO_H
#define DW3_STUDIO_SMOKE_UNDO_H

#include <memory>
#include <string>

#include "stage_view.h"

bool runUndoAnythingTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
