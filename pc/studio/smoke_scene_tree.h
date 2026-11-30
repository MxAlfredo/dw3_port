// The headless proof of the Scene tree (--studio-test-scene-tree, W11 slice 3): on a scratch COPY of training-field:lower the tree lists every item of the stage by kind with the
// right counts, a row selects its item (the selection the map's Select tool makes) and a placed piece, a double click centres, Delete removes one item as one undoable edit, the
// eye of the Floor layer hides it, the search filters the rows and the status bar names the floor under a known cell. Prints one line per step and "studio: scene-tree script ok".
#ifndef DW3_STUDIO_SMOKE_SCENE_TREE_H
#define DW3_STUDIO_SMOKE_SCENE_TREE_H

#include <memory>
#include <string>

#include "stage_view.h"

bool runSceneTreeTest(std::unique_ptr<StageView> &pv, std::string &err);

#endif
