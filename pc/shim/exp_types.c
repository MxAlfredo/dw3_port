/* The one table of exporter types (B3): see exp_types.h. */
#include "exp_types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_cfg.h"

static const ExpType *sTypes;
static int sCount;

void expTypesSet(const ExpType *types, int count) {
    sTypes = count > 0 ? types : NULL;
    sCount = sTypes != NULL ? count : 0;
}

int expTypeCount(void) { return sCount; }

const ExpType *expTypeAt(int i) { return i >= 0 && i < sCount ? &sTypes[i] : NULL; }

int expTypeIsJob(const ExpType *t) { return t != NULL && t->start != NULL; }

int expTypesJobCount(void) {
    int i, n = 0;

    for (i = 0; i < sCount; i++) {
        n += expTypeIsJob(&sTypes[i]);
    }
    return n;
}

static void shutdownAll(void) {
    int i;

    for (i = 0; i < sCount; i++) {
        if (sTypes[i].shutdown != NULL) {
            sTypes[i].shutdown(); /* stops and joins a worker between two items; the files are written atomically */
        }
    }
}

void expTypesSetup(const char *dataDir) {
    static int armed;
    int i;

    for (i = 0; i < sCount; i++) {
        const ExpType *t = &sTypes[i];

        inputCfgRegisterExport(t->key, t->note);
        if (t->setup != NULL) {
            t->setup(dataDir);
        }
    }
    if (!armed) {
        armed = 1;
        atexit(shutdownAll);
    }
}

static int sGameStart;

void expTypesSetGameStart(int on) { sGameStart = on != 0; }

/* the spec a start runs the type with: the settings.ini line, else the type's default; 0 when it does not run ("off", or no line and no default) */
static int startSpec(const ExpType *t, char *spec, int cap) {
    if (!inputCfgReadExport(t->key, spec, cap)) {
        if (t->dflt == NULL || (sGameStart && t->modOnly)) {
            return 0;
        }
        snprintf(spec, (size_t)cap, "%s", t->dflt);
    }
    return strcmp(spec, "off") != 0;
}

/* ---- --export-all progress: one stdout line per step, "export: <n>/<total> <name>" ---- */

static int sProgOn, sProgCount, sProgN, sProgTotal;
static ExpStepFn sStepHook;

static void progressCount(int stageData) {
    int i;
    char spec[256];

    sProgCount = 1;
    sProgN = 0;
    sProgTotal = stageData != 0; /* the stage data (boot.c) */
    for (i = 0; i < sCount; i++) {
        sProgTotal += startSpec(&sTypes[i], spec, (int)sizeof(spec)) + expTypeIsJob(&sTypes[i]);
    }
}

void expProgressEnable(void) {
    sProgOn = 1;
    progressCount(1);
}

void expProgressArm(int stageData) { progressCount(stageData); }

void expProgressSetHook(ExpStepFn fn) { sStepHook = fn; }

void expProgressStep(const char *name) {
    if (!sProgCount) {
        return;
    }
    if (sProgN < sProgTotal) {
        sProgN++;
    }
    if (sProgOn) {
        printf("export: %d/%d %s\n", sProgN, sProgTotal, name);
        fflush(stdout);
    }
    if (sStepHook != NULL) {
        sStepHook(sProgN, sProgTotal, name);
    }
}

void expTypesRunSettings(const char *dataDir) {
    int i;

    if (dataDir == NULL) {
        return;
    }
    for (i = 0; i < sCount; i++) {
        const ExpType *t = &sTypes[i];
        char spec[256];

        if (!startSpec(t, spec, (int)sizeof(spec))) {
            continue;
        }
        expProgressStep(t->name);
        t->run(spec);
        if (t->after != NULL) {
            t->after();
        }
    }
}
