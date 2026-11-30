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

/* the spec a start runs the type with: the settings.ini line, else the type's default; 0 when it does not run ("off", or no line and no default) */
static int startSpec(const ExpType *t, char *spec, int cap) {
    if (!inputCfgReadExport(t->key, spec, cap)) {
        if (t->dflt == NULL) {
            return 0;
        }
        snprintf(spec, (size_t)cap, "%s", t->dflt);
    }
    return strcmp(spec, "off") != 0;
}

/* ---- --export-all progress: one stdout line per step, "export: <n>/<total> <name>" ---- */

static int sProgOn, sProgN, sProgTotal;

void expProgressEnable(void) {
    int i;
    char spec[256];

    sProgOn = 1;
    sProgN = 0;
    sProgTotal = 1; /* the stage data (boot.c) */
    for (i = 0; i < sCount; i++) {
        sProgTotal += startSpec(&sTypes[i], spec, (int)sizeof(spec)) + expTypeIsJob(&sTypes[i]);
    }
}

void expProgressStep(const char *name) {
    if (!sProgOn) {
        return;
    }
    if (sProgN < sProgTotal) {
        sProgN++;
    }
    printf("export: %d/%d %s\n", sProgN, sProgTotal, name);
    fflush(stdout);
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
