#ifndef PC_MODEL_SIZE_H
#define PC_MODEL_SIZE_H
/*
 * How tall a battle model is (W34d). A DNA scene's cameras and model moves are written for the sizes of its original pair, so a mod pair's taller
 * (or shorter) models are framed on another part of the body. The port measures every fighter's model once, from the 9-point bounds of its meshes
 * (the same points the game's own on-screen check uses) at its third pose, and remembers the height per fighter id: dna_ext.c compares the
 * model in a slot with the one the scene was written for, measured the same way. This file is the pure part (the height of a point set).
 */
/* The height of a set of points: the largest y minus the smallest, of n points given as x, y, z triples (the game's units) */
int modelSizeHeight(const int *xyz, int n);
/* The y of the middle of the box of the points (the largest y plus the smallest, over two) */
int modelSizeCentre(const int *xyz, int n);
/* What is remembered per fighter: the measured height of fighter `fighter`'s model, 0 when none has been measured yet (pc/shim/dna_fit.c sets it) */
int pcModelSize(int fighter);
/* and where the middle of its box is, in y, relative to the model's origin (a model whose origin is not at its feet has a centre that is not half its height) */
int pcModelCentre(int fighter);
void modelSizeSet(int fighter, int height, int centre);
#endif
