#ifndef PC_MODEL_VIEW_H
#define PC_MODEL_VIEW_H

/*
 * A reader of a baked model archive (model_bake.h, docs/formats.md 4.6) for a viewer: the bones, each bone's mesh (vertices, normals, triangles with their
 * UVs and CLUT), the keys of every bone, the motion slots and the 4 bit texture. It reads what modelBake wrote (or the game's own file of a fighter: the same
 * layout) and checks every offset against the length, so a damaged blob is an error and never a crash. Nothing here draws: the Studio's 3D view poses the
 * bones (modelViewPose), takes the keyframes of a motion (modelViewMotion) and the texture (modelViewTexture) and draws them with its own renderer.
 * Portable C99, libc only; it keeps no state.
 */

#include <stddef.h>
#include <stdint.h>

#define MV_SLOTS 62
#define MV_TEX 256

typedef struct MvPoly {
    uint8_t idx[3], nrm[3], uv[3][2], clutX, clutY;
} MvPoly;

typedef struct MvKey {
    int16_t x, y, z, f;
} MvKey;

typedef struct MvBone {
    int parent; /* -1 for the root (bone 0: no mesh, no keys) */
    int nv, nn, np;
    int16_t (*v)[3];
    int16_t (*n)[3];
    MvPoly *p;
    int nk[3]; /* position, rotation, scale: the keys, the last one is the sentinel frame 30000 */
    MvKey *k[3];
} MvBone;

typedef struct MvStep {
    int16_t index, count, frame, endFrame;
} MvStep;

typedef struct ModelView {
    int nbones;
    MvBone *bones;
    int nsteps[MV_SLOTS]; /* 0: the slot is empty */
    MvStep *steps[MV_SLOTS];
    int hasTexture;
    uint16_t tex[MV_TEX * 64]; /* the TIM's halfwords: 4 bit pixels packed, the CLUTs in the high rows */
} ModelView;

/* 0 and *mv filled (free it with modelViewFree), or -1 with the reason in err */
int modelViewParse(const uint8_t *blob, size_t len, ModelView *mv, char *err, size_t errCap);
void modelViewFree(ModelView *mv);

/* The world matrix (rows of 3, row-major) and position of every bone at keyframe `frame` of the model's shared timeline (docs/formats.md 4.6, 4):
   keys interpolated linearly, local = R * diag(scale), world = parent * local. visible[i] is 0 for a bone the game hides (scale <= 48/4096).
   R, T and visible hold nbones entries. */
void modelViewPose(const ModelView *mv, int frame, double (*R)[9], double (*T)[3], uint8_t *visible);

/* The keyframes a motion slot plays, one per tick (a blend tick holds the frame it blends to): up to cap are written and the count is returned (0: empty
   slot). *loopFrom is the tick the motion returns to when it ends, or -1 when it ends (the game then goes back to the idle). */
int modelViewMotion(const ModelView *mv, int slot, int *frames, int cap, int *loopFrom);

/* The texture as RGBA (MV_TEX x MV_TEX x 4): every pixel takes the colour its polygons' CLUT gives it; a pixel no polygon uses, and colour 0, are transparent. */
void modelViewTexture(const ModelView *mv, uint8_t *rgba);

/* The model of one fighter with the motions of another, as a Digimon's FighterInfo row takes them (the model file/entry of one fighter and the motions
   file/entry of another, "model": {"model": A, "motions": B}). `model` is the archive whose mesh, keys and texture are kept; `motions` supplies the
   motion table (entry 0). `fill` (-1: none, else a slot 0..61 that must have a motion) makes every empty slot play that slot's motion, by copying its
   offset in the table exactly as digimon_ext.c does for "fill" on the disc's file. 0 and a malloc'ed archive in *out (free it), or -1 with the reason in
   err and *out NULL. The result reads with modelViewParse like any baked archive. */
int modelViewCombine(const uint8_t *model, size_t modelLen, const uint8_t *motions, size_t motionsLen, int fill, uint8_t **out, size_t *outLen,
                     char *err, size_t errCap);

/* ---- blends: the game's own (model_mesh.c FIGHTSTG_setMotion / FIGHTSTG_stepMotion / FIGHTSTG_blendBone, docs/formats.md 5b) ---- */

/* One tick of a motion as the game lays it out. A plain tick poses its keyframe. A blend tick (a step whose endFrame is 0, `count` ticks long) does not pose a
   frame: it moves every bone from the pose the blend starts from toward the key at `target`, by the weight ((i + 1) << 12) / (count + 1) of its place i in the step
   (the game's keyframe 0x8000 | weight); the key it moves toward is the first one at or after `target` (the game does not interpolate between keys there). */
typedef struct MvTick {
    int frame;  /* a plain tick: the keyframe it poses. A blend tick: the target frame (the game's blendTarget; the next step's frame, or the idle's first frame for -1) */
    int weight; /* -1 for a plain tick, else 0..4095 */
    int from;   /* a blend tick: the frame whose pose the blend starts from (the previous step's endFrame), or -1: the pose the model had when the blend began (the game's 0xFFFF) */
    int start;  /* a blend tick: the index of the first tick of its run (ticks that blend toward the same frame keep one starting pose) */
} MvTick;

/* The ticks of a motion slot (as modelViewMotion's, with the blend data): up to cap are written and the count is returned (0: empty slot). *loopFrom as there. */
int modelViewTicks(const ModelView *mv, int slot, MvTick *out, int cap, int *loopFrom);

/* The pose at tick i of `ticks` (n of them, from modelViewTicks): like modelViewPose, but a blend tick is the game's blend. A blend that starts from "the pose the model
   had" (from == -1) starts from the previous tick's pose, and from the rest pose (the first frame of slot 0) when it is the motion's first tick. */
void modelViewPoseTick(const ModelView *mv, const MvTick *ticks, int n, int i, double (*R)[9], double (*T)[3], uint8_t *visible);

/* ---- the game's battle camera (battle_camera.c FIGHTSTG_getFighterView, GsSetRefView2 and the GTE's perspective divide) ---- */

/* A fighter's camera row as FighterInfo / FighterInfoEnemy keep it (model.h): raw values, in the stage's coordinates. */
typedef struct MvCamRow {
    int pos[3], ref[3]; /* camPos, camRef */
    int proj;           /* camProj: the GTE's screen distance (SetGeomScreen) */
} MvCamRow;

/* The view FIGHTSTG_getFighterView builds from a row: the eye (x, -y, -z), the point it looks at (x, -y, -z) and the projection. Stage coordinates, y down. */
typedef struct MvView {
    double eye[3], at[3];
    int proj;
} MvView;
void modelViewFromRow(const MvCamRow *row, MvView *out);

/* Where the game stands a fighter (FIGHTSTG_faceModel, models.c): the root's position and its turn about y (4096 per turn). A partner (id < 0x10) stands at
   z = -(0x1400 + distance) turned 0x800; an enemy at z = 0x1400 + distance, not turned; y = -height for both. */
void modelViewPlace(int partner, int distance, int height, double pos[3], int *yaw);

/* A stage point seen through the view: GsSetRefView2's matrix (the view looks from `eye` to `at`, no roll) then RTPS with the offset 0 (SetGeomOffset(0, 0)):
   *sx, *sy are the screen's pixels from its centre (y down) and *sz the depth along the view. 0 and the values, or -1 when the point is at or behind the eye
   (or the view has no direction). `rot` (9) and `trans` (3) of modelViewMatrix are the same matrix for a caller that projects many points. */
void modelViewMatrix(const MvView *v, double rot[9], double trans[3]);
int modelViewProject(const MvView *v, const double p[3], double *sx, double *sy, double *sz);

#endif
