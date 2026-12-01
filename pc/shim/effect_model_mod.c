/*
 * 3D battle effect models a mod brings; see effect_model_mod.h.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "effect_model_mod.h"
#include "mods.h"
#include "model_bake.h"
#include "port_log.h"
#include "script_json.h"
#include "../core/json.h"

#define MAX_MODELS 128

static EmodEffect *sModels[MAX_MODELS];
static int sCount, sLoaded;
static unsigned sGeneration = 1;
/* ids kept for the whole run (the Studio brings models in while it runs) */
static struct {
    char full[120];
    int id;
} sAssigned[MAX_MODELS];
static int sAssignedCount, sNextId = EMOD_FIRST_ID;

static void logSource(void *ud, int warning, const char *msg) {
    (void)ud;
    if (warning && strstr(msg, "fighters need") == NULL) plogLine("effect-models", "warning: %s\n", msg); /* the fighters' motion slots are not an effect model's business */
}

int emodBakeFolder(const char *dir, uint8_t **blob, size_t *len, char *why, size_t whyCap) {
    ModelBaked baked;

    memset(&baked, 0, sizeof baked);
    if (modelBake(dir, "model.json", logSource, NULL, NULL, &baked, why, whyCap) != 0) return -1;
    *blob = baked.blob; /* the archive is the caller's now */
    *len = baked.len;
    baked.blob = NULL;
    modelBakedFree(&baked);
    return 0;
}

void emodReset(void) {
    int i;

    sLoaded = 1;
    sGeneration++;
    for (i = 0; i < sCount; i++) {
        free(sModels[i]->blob);
        free(sModels[i]);
        sModels[i] = NULL;
    }
    sCount = 0;
}

static int idFor(const char *full) {
    int i;

    for (i = 0; i < sAssignedCount; i++)
        if (strcmp(sAssigned[i].full, full) == 0) return sAssigned[i].id;
    if (sAssignedCount >= MAX_MODELS) return -1;
    snprintf(sAssigned[sAssignedCount].full, sizeof sAssigned[0].full, "%s", full);
    sAssigned[sAssignedCount].id = sNextId++;
    return sAssigned[sAssignedCount++].id;
}

static int byName(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int emodLoad(void) {
    int m;

    emodReset();
    for (m = 0; m < modsCount(); m++) {
        char root[1200], dir[1400];
        DIR *d;
        struct dirent *e;
        char *names[MAX_MODELS];
        int n = 0, i;

        if (strcmp(modsKindOf(m), "content") != 0 || !assetModDir(m, NULL, "effect-models", root, sizeof root)) continue;
        d = opendir(root);
        if (d == NULL) continue;
        while ((e = readdir(d)) != NULL && n < MAX_MODELS) {
            if (e->d_name[0] == '.' || !extValidKey(e->d_name)) continue;
            names[n++] = strdup(e->d_name);
        }
        closedir(d);
        qsort(names, (size_t)n, sizeof names[0], byName);
        for (i = 0; i < n; i++) {
            char why[300] = "", full[120];
            uint8_t *blob = NULL;
            size_t len = 0;
            EmodEffect *fx;

            snprintf(dir, sizeof dir, "%s/%s", root, names[i]);
            snprintf(full, sizeof full, "%s:%s", modsNameOf(m), names[i]);
            if (sCount >= MAX_MODELS || emodBakeFolder(dir, &blob, &len, why, sizeof why) != 0) {
                plogLine("effect-models", "%s rejected: %s\n", dir, why[0] != '\0' ? why : "too many effect models");
                free(names[i]);
                continue;
            }
            fx = calloc(1, sizeof *fx);
            if (fx == NULL || (fx->id = idFor(full)) < 0) {
                plogLine("effect-models", "%s rejected: too many effect models\n", dir);
                free(blob);
                free(fx);
                free(names[i]);
                continue;
            }
            snprintf(fx->mod, sizeof fx->mod, "%s", modsNameOf(m));
            snprintf(fx->name, sizeof fx->name, "%s", names[i]);
            fx->blob = blob;
            fx->len = len;
            PLOG("effect-models", PLOG_MODS, "effect model %s ready as %d (%zu bytes)\n", full, fx->id, len);
            sModels[sCount++] = fx;
            free(names[i]);
        }
    }
    return sCount;
}

int emodCount(void) {
    if (!sLoaded) emodLoad();
    return sCount;
}
unsigned emodGeneration(void) { return sGeneration; }
const EmodEffect *emodAt(int i) { return i >= 0 && i < sCount ? sModels[i] : NULL; }

const EmodEffect *emodFind(int id) {
    const EmodEffect *found = NULL;
    int i;

    if (!sLoaded) emodLoad();
    for (i = 0; i < sCount; i++)
        if (sModels[i]->id == id) found = sModels[i];
    return found;
}

int emodIdOfName(const char *fullName) {
    int i;

    if (!sLoaded) emodLoad();
    for (i = 0; i < sCount; i++) {
        char full[120];

        snprintf(full, sizeof full, "%s:%s", sModels[i]->mod, sModels[i]->name);
        if (strcmp(full, fullName) == 0) return sModels[i]->id;
    }
    return -1;
}

const char *emodNameOfId(int id) {
    static char name[120];
    const EmodEffect *fx = emodFind(id);

    if (fx == NULL) return NULL;
    snprintf(name, sizeof name, "%s:%s", fx->mod, fx->name);
    return name;
}

static int idOfName(void *ud, int kind, const char *name) {
    (void)ud;
    return kind == SF_EFFECT_MODEL ? emodIdOfName(name) : -1;
}

static const char *nameOfId(void *ud, int kind, int id) {
    (void)ud;
    return kind == SF_EFFECT_MODEL ? emodNameOfId(id) : NULL;
}

/* known from the start of the program wherever this unit is linked (see sprite_fx_mod.c) */
__attribute__((constructor)) static void installNamesAtStart(void) { emodInstallNames(); }

void emodInstallNames(void) {
    ScriptNames n;

    n.idOf = idOfName;
    n.nameOf = nameOfId;
    n.ud = NULL;
    scriptJsonAddNames(&n);
}
