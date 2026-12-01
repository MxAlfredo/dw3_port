// The headless proof of the battle stages (--studio-test-battle-stages, World Editor W37g): the table of the disc has its 57 rows, every distinct stage model opens, every textured polygon
// names a page the model has and a CLUT inside its pages, every stage shows polygons through some fighter camera, the stage a script's stage command names is what the timeline says, and
// the models that were there before (every original fighter, every effect model) parse as they did: their hash is printed, and compared with DW3_MODEL_HASH_EXPECT="<fighters> <effects>"
// (hex) when it is set. Counts are printed. Run it with the disc as boot's first argument.
#ifndef DW3_STUDIO_SMOKE_BATTLE_STAGES_H
#define DW3_STUDIO_SMOKE_BATTLE_STAGES_H

#include <string>

// Prints the counts and "studio: battle stages ok". False with a reason in err.
bool runBattleStagesTest(std::string &err);

#endif
