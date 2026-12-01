// W37g: the game's battle stages as scenes the Studio can draw behind a technique (the player's back layer) and show in the 3D model tab. The table (shim/battle_stage.h:
// FILE_FIGHT_STAGES, 57 rows) and every stage's model and motions are read from the disc on demand and kept for the session; nothing of the game is stored. A stage is an
// ordinary battle model whose texture archive holds up to three pages (shim/model_view.h) and whose polygons may be semi-transparent.
#ifndef DW3_STUDIO_BATTLE_STAGES_H
#define DW3_STUDIO_BATTLE_STAGES_H

#include <string>
#include <vector>

#include "imgui.h"
#include "model_scene.h"

extern "C" {
#include "../shim/battle_stage.h"
}

struct BattleStageScene {
    int id = 0;
    bool ok = false;
    std::string why;      // when not
    ModelScene scene;
    int motionSlot = -1;  // the motion the game plays on the stage (slot 0 of its motions, looping), -1 when it has none
    unsigned tex = 0;     // the GL texture (made on first draw, freed by battleStagesFree)
    SceneLights lights;   // the row's lights as the scene shades with them
};

// The table's rows, read from the disc on the first call (empty when the disc is not there). Stage ids are the row numbers, as the script's stage command and the battle's setup name them.
const std::vector<BattleStage> &battleStageTable();
// How many stages the game has (battleStageTable().size()).
int battleStageCount();
// Stage `id`, loaded on the first ask; never null (ok is false with a reason when the id is not a stage or its model cannot be read).
BattleStageScene *battleStageScene(int id);
// "Stage 3": the data names a stage by its number only (the decompilation lists MFSTG001-027 as the files, without a description).
std::string battleStageName(int id);
// The stages whose model entry is distinct (rows may share one); the proof opens each once.
std::vector<int> battleStageDistinctModels();
// The stage's pose at `tick` ticks after it came in: the game plays slot 0 of its motions, looping; a stage with no motion stands at its rest pose.
void battleStagePose(const BattleStageScene &st, int tick, ScenePose &out);
// Draws stage `st` into `dl` as the back layer of a picture: at the stage's own origin (identity), seen through the game's camera `view` (the picture's `centre` is the game's (0, 0), `ppu`
// canvas pixels per game pixel) or, when `view` is null, through the free orbit `orbit` (`orbitPpu` pixels per stage unit about `focus`). The polygons are shaded by the stage's own
// lights and blended as the game's semi-transparent ones are (the approximations are in docs/modding/battle-stages.md). Returns the polygons drawn.
int drawBattleStage(ImDrawList *dl, ImVec2 centre, float ppu, const MvView *view, const SceneCamera &orbit, float orbitPpu, const double focus[3], BattleStageScene &st, int tick, bool bothSides);
// The colour the picture clears to under stage `id` (battleStageClear: black is 1, 1, 1).
void battleStageClearColour(int id, uint8_t rgb[3]);
// The stage's properties for the Inspector (read-only: a stage is an original of the game): where its model and motions are, the colour the screen clears to, the bones whose bounds
// check is off, the music slot, the three lights and the ambient colour, and what the model holds (bones, polygons, texture pages, blends).
void drawBattleStageInfo(int id);
// Hands the Inspector stage `id` (inspector.h inspectorSetSelection): the view that picked it calls this.
void inspectBattleStage(int id);
// Frees every scene and texture.
void battleStagesFree();

#endif
