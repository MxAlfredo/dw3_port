/*
 * Model sizes for the DNA scene's camera (model_size.h): the game side. FIGHTSTG_updateModel asks pcModelMeasure once the bones of a model are posed; it
 * measures the model from the 9-point bounds of its meshes at its third pose and remembers the height of that fighter's model (a fighter measured again
 * keeps its first height). pcModelSize answers it.
 */
#include <stdio.h>
extern char *getenv(const char *name); /* <stdlib.h> clashes with the game headers (atoi, random) */

#include "battle/battle_mode.h"
#include "model_size.h"

typedef struct Seen {
    ModelControl *control;
    int fighter, poses;
} Seen;

static Seen sSeen[16]; /* the models in the battle, by control and fighter (a control is reused for another fighter's model) */

/* The height of `model` (its meshes' bounds in world space, y), at its current pose */
static int measure(Model *model, Mesh **children, int *centre) {
    int xyz[3 * 9 * 64], n = 0, i, k;

    for (i = 1; i < model->boneCount && n + 9 <= 64 * 9; i++) {
        ModelBone *bone = &model->bones[i];
        Mesh *mesh = children[i + 1];

        if (!bone->visible || mesh == NULL || mesh->bounds == NULL) {
            continue;
        }
        for (k = 0; k < 9; k++, n++) {
            const ShortVec3 *p = &mesh->bounds[k];

            xyz[3 * n] = ((bone->world.m[0][0] * p->x + bone->world.m[0][1] * p->y + bone->world.m[0][2] * p->z) >> 12) + bone->world.t[0];
            xyz[3 * n + 1] = ((bone->world.m[1][0] * p->x + bone->world.m[1][1] * p->y + bone->world.m[1][2] * p->z) >> 12) + bone->world.t[1];
            xyz[3 * n + 2] = ((bone->world.m[2][0] * p->x + bone->world.m[2][1] * p->y + bone->world.m[2][2] * p->z) >> 12) + bone->world.t[2];
        }
    }
    *centre = modelSizeCentre(xyz, n) - model->control->pos.y; /* relative to the model's origin (bone 0 is at the control's position) */
    return modelSizeHeight(xyz, n);
}

void pcModelMeasure(Model *model, Mesh **children) {
    ModelControl *c = model->control;
    Seen *e = NULL, *spare = NULL;
    int i, h, centre;

    if (c == NULL || c->fighter == 0) return;
    for (i = 0; i < 16; i++) {
        if (sSeen[i].control == c && sSeen[i].fighter == c->fighter) e = &sSeen[i];
        if (spare == NULL && (sSeen[i].control == NULL || sSeen[i].control == c)) spare = &sSeen[i];
    }
    if (e == NULL) {
        if (spare == NULL) return;
        e = spare;
        e->control = c, e->fighter = c->fighter, e->poses = 0;
    }
    if (e->poses >= 3 || ++e->poses != 3) return; /* the meshes set their bounds on their own first update: the third pose */
    if (pcModelSize(c->fighter) == 0 && (h = measure(model, children, &centre)) > 0) {
        modelSizeSet(c->fighter, h, centre);
        if (getenv("DW3_SIZE_LOG") != NULL) printf("size: fighter %d height %d centre %d\n", (int)c->fighter, h, centre);
    }
}
