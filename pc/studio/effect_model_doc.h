// W37f: bringing a 3D effect model into a mod (headless half). The model import path is the Digimon models' own: the glTF 2.0 file, its .bin and PNG are copied into the mod
// (model_doc.h modelBringGltf) and a model.json ("model-src-v1") is written next to them; the baker (shim/model_bake.h) makes the game's model archive from them when the mods load.
// The effect model lives in <mod>/effect-models/<name>/ and scripts name it "<mod>:<name>" (shim/effect_model_mod.h).
#ifndef DW3_STUDIO_EFFECT_MODEL_DOC_H
#define DW3_STUDIO_EFFECT_MODEL_DOC_H

#include <string>

// Brings the glTF `srcGltf` into <mod>/effect-models/<name>/, writes its model.json (the first animation of the glTF is the effect's motion, played once: slots 0 and 1; `fitHeight` is the model's
// height in game units, 700 by default: a projectile or a ring is about 500 to 1500) and bakes it. On any failure the folder this made is removed again and `why` says what the baker or the import
// refused. On success the registry has the model (emodLoad) and `id` the number the game runs it as.
bool effectModelImport(const std::string &mod, const std::string &name, const std::string &srcGltf, int fitHeight, int &id, std::string &why);
// Removes <mod>/effect-models/<name>/ (the folder this editor made) and reads the registry again.
bool effectModelRemove(const std::string &mod, const std::string &name, std::string &why);

#endif
