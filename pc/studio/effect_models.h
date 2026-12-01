// W37c: the game's effect models (the 3D things a technique's script throws: projectiles, rings, beams) as models the Studio can show. The game's table
// (FIGHTSTG_effectModels, shim/battle_tables.h) names, per effect model id, a model and a motions file of the disc; they are read from the disc, baked in memory the
// way a fighter's model is (shim/model_export.h writes the glTF, the baker bakes it) and kept for the session. Nothing is stored: the files are rebuilt from the disc on
// demand, so no data of the game is written beyond the short-lived folder the baker reads.
#ifndef DW3_STUDIO_EFFECT_MODELS_H
#define DW3_STUDIO_EFFECT_MODELS_H

#include <string>
#include <vector>

#include "model_scene.h"

// An effect model that stays in the scene until the script ends (its motion 0 loops, so it is never "over": the game's effect task would wait for ever).
constexpr int kEffectModelForever = 100000;

struct EffectModelInfo {
    int id = 0;
    bool ok = false;        // the model is baked and loaded
    std::string why;        // when not
    unsigned modelRef = 0, motionsRef = 0; // the table's file references ((disc file << 16) | entry)
    ModelScene scene;
    int ticks = -1;         // motion 0 until it ends (kEffectModelForever when it loops), -1 when not known
    unsigned tex = 0;       // the GL texture the Studio draws it with (made on first draw, freed by effectModelsFree)
};

// The effect model `id`, baked on the first ask; never null (ok is false with a reason when the game has no such model, the disc cannot be read or the baker refuses).
EffectModelInfo *effectModelInfo(int id);
// The ticks effect model `id` lasts (EffectModelInfo::ticks), -1 when it cannot be read.
int effectModelTicksOf(int id);
// The ids the game has, ascending.
std::vector<int> effectModelIds();
// Frees every baked model and texture (the Studio does it when the technique player closes).
void effectModelsFree();

#endif
