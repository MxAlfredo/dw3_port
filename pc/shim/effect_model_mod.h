#ifndef PC_EFFECT_MODEL_MOD_H
#define PC_EFFECT_MODEL_MOD_H

/*
 * 3D battle effect models a mod brings (W37f): the projectiles, rings and beams a script throws with the "effect_model" command. A mod's folder effect-models/<name>/ holds a model source
 * exactly as a Digimon's model does (model.json "model-src-v1", the glTF 2.0 file and its PNG: shim/model_bake.h), so the model import path is the same, and the baker makes the game's model
 * archive from it when the mods load. The game's effect models (FIGHTSTG_effectModels) are one model and one motion table of the disc; here the archive is the baked one (entry 0 the motions,
 * 1 the model, 2 the texture) served as a virtual file, and the battle starts it through the game's own effect model task (shim/effect_model_hook.c).
 *
 * What an effect model needs: motion slots 0 and 1 of model.json mapped to an animation (the baker asks for both), the model a few thousand units across like the game's (a projectile is
 * about 500 to 1500), and its animation not looping if the effect should end with it: the task is over when its motion ends.
 * docs/modding/effect-models.md is the format.
 */

#include <stddef.h>
#include <stdint.h>

#define EMOD_FIRST_ID 1000 /* the id a new effect model gets first (the game's are below 400); ids are kept for the run, so a new model never renumbers the others */

typedef struct EmodEffect {
    char mod[64], name[48]; /* the folder names: the model is "<mod>:<name>" */
    int id;
    uint8_t *blob;          /* the baked archive */
    size_t len;
    int bones, polys, clips;
} EmodEffect;

/* Reads effect-models/<name>/model.json of every active content mod, in load order, and bakes each; one that cannot be baked is logged ("effect-models" channel: "<path> rejected:
   <why>") and left out. Forgets what was read before. Returns how many are ready. */
int emodLoad(void);
void emodReset(void);
int emodCount(void);
unsigned emodGeneration(void); /* changes whenever the registry is read again */
const EmodEffect *emodAt(int i);
const EmodEffect *emodFind(int id);
int emodIdOfName(const char *fullName);
const char *emodNameOfId(int id);
/* Bakes one folder (not entered in the registry): the Studio's preview of a model it just brought in. 0 and *blob (malloc'ed), or -1 with a reason. */
int emodBakeFolder(const char *dir, uint8_t **blob, size_t *len, char *why, size_t whyCap);
/* the names a script file may say (script_json.h): SF_EFFECT_MODEL */
void emodInstallNames(void);

#endif
