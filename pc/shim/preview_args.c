#include "preview_args.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(char *err, size_t cap, const char *fmt, const char *a) {
    snprintf(err, cap, fmt, a != NULL ? a : "");
}

static const char *set(const char *(*get)(const char *), const char *name) {
    const char *v = get(name);

    return v != NULL && v[0] != '\0' ? v : NULL;
}

/* a whole decimal number (an optional 0x for hex), or -1 */
static int wholeNumber(const char *s) {
    char *end;
    long v;

    if (s == NULL || s[0] == '\0') {
        return -1;
    }
    v = strtol(s, &end, 0);
    return *end == '\0' && v >= 0 && v < 100000 ? (int)v : -1;
}

int previewParse(const char *(*get)(const char *name), const PreviewHost *host, PreviewArgs *out, char *err, size_t cap) {
    const char *fighter = set(get, "DW3_PREVIEW_FIGHTER"), *script = set(get, "DW3_PREVIEW_SCRIPT"), *tech = set(get, "DW3_PREVIEW_TECH");
    const char *side = set(get, "DW3_PREVIEW_SIDE"), *target = set(get, "DW3_PREVIEW_TARGET"), *dna = set(get, "DW3_PREVIEW_DNA");
    const char *speed = set(get, "DW3_PREVIEW_SPEED");
    PreviewTech t;

    memset(out, 0, sizeof *out);
    out->target = -1;
    out->speed = -1;
    out->dna = -1;
    out->sound = 0x39;
    out->stage = -1;
    if (fighter == NULL && script == NULL && tech == NULL && side == NULL && target == NULL) {
        return 0;
    }
    if (fighter == NULL) {
        fail(err, cap, "DW3_PREVIEW_FIGHTER is not set (the Digimon that casts it)%s", NULL);
        return -1;
    }
    out->fighter = host->fighter(fighter);
    if (out->fighter < 0) {
        fail(err, cap, "DW3_PREVIEW_FIGHTER %s is not a Digimon of the game or of a mod", fighter);
        return -1;
    }
    snprintf(out->fighterName, sizeof out->fighterName, "%s", fighter);
    if (target != NULL) {
        out->target = host->fighter(target);
        if (out->target < 0) {
            fail(err, cap, "DW3_PREVIEW_TARGET %s is not a Digimon of the game or of a mod", target);
            return -1;
        }
    }
    if (dna != NULL) {
        out->dna = host->fighter(dna);
        if (out->dna < 0) {
            fail(err, cap, "DW3_PREVIEW_DNA %s is not a Digimon of the game or of a mod", dna);
            return -1;
        }
    }
    if (speed != NULL) {
        const char *v = speed[0] == 'x' || speed[0] == 'X' ? speed + 1 : speed;

        if (strcmp(v, "normal") == 0 || strcmp(v, "1") == 0) {
            out->speed = 0;
        } else if (strcmp(v, "1.5") == 0) {
            out->speed = 1;
        } else if (strcmp(v, "2") == 0) {
            out->speed = 2;
        } else if (strcmp(v, "3") == 0) {
            out->speed = 3;
        } else {
            fail(err, cap, "DW3_PREVIEW_SPEED %s: it is normal, 1.5, 2 or 3", speed);
            return -1;
        }
    }
    if (side != NULL) {
        if (strcmp(side, "0") == 0 || strcmp(side, "partner") == 0) {
            out->side = 0;
        } else if (strcmp(side, "1") == 0 || strcmp(side, "enemy") == 0) {
            out->side = 1;
        } else {
            fail(err, cap, "DW3_PREVIEW_SIDE %s: it is partner (0) or enemy (1)", side);
            return -1;
        }
    }
    out->script = -1;
    if (tech != NULL) {
        if (host->tech == NULL || !host->tech(tech, &t)) {
            fail(err, cap, "DW3_PREVIEW_TECH %s is not a technique of the game or of a mod", tech);
            return -1;
        }
        snprintf(out->techName, sizeof out->techName, "%s", tech);
        out->script = t.script;
        out->effect = t.effect;
        out->sound = t.sound;
        out->stage = t.stage;
    }
    if (script != NULL) {
        int n = wholeNumber(script);

        if (n < 0 || n >= PREVIEW_SCRIPT_COUNT) {
            fail(err, cap, "DW3_PREVIEW_SCRIPT %s: a script is a number from 0 to 17", script);
            return -1;
        }
        out->script = n;
    }
    if (out->script < 0 || out->script >= PREVIEW_SCRIPT_COUNT) {
        if (tech != NULL && script == NULL && out->script >= PREVIEW_SCRIPT_COUNT) {
            char shown[16];

            snprintf(shown, sizeof shown, "%d", out->script);
            fail(err, cap, "the technique's script is %s: a script is a number from 0 to 17", shown);
        } else {
            fail(err, cap, "neither DW3_PREVIEW_SCRIPT nor DW3_PREVIEW_TECH is set (what to play)%s", NULL);
        }
        return -1;
    }
    return 1;
}

int previewEnv(const char *fighter, int script, const char *tech, int side, const char *target, char names[][32], char values[][96], int max) {
    int n = 0;

#define ADD(NAME, ...)                                           \
    if (n < max) {                                               \
        snprintf(names[n], 32, "%s", NAME);                      \
        snprintf(values[n], 96, __VA_ARGS__);                    \
        n++;                                                     \
    }
    ADD("DW3_PREVIEW_FIGHTER", "%s", fighter);
    if (script >= 0) {
        ADD("DW3_PREVIEW_SCRIPT", "%d", script);
    }
    if (tech != NULL && tech[0] != '\0') {
        ADD("DW3_PREVIEW_TECH", "%s", tech);
    }
    ADD("DW3_PREVIEW_SIDE", "%s", side != 0 ? "enemy" : "partner");
    if (target != NULL && target[0] != '\0') {
        ADD("DW3_PREVIEW_TARGET", "%s", target);
    }
#undef ADD
    return n;
}
