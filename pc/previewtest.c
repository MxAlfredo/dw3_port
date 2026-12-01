/*
 * Offline check of the technique preview's parameters (pc/shim/preview_args.c): the DW3_PREVIEW_* variables, the names resolved through a stand-in for the
 * game's registries, the script range 0..17, and the environment the Studio's button builds.
 */
#include <stdio.h>
#include <string.h>

#include "shim/preview_args.h"

static int failures;
static const char *table[8][2];
static int tableN;

static void expect(int ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        failures++;
    }
}

static const char *get(const char *name) {
    int i;

    for (i = 0; i < tableN; i++) {
        if (strcmp(table[i][0], name) == 0) {
            return table[i][1];
        }
    }
    return NULL;
}

static void env(int n, const char *a, const char *b, const char *c, const char *d, const char *e, const char *f, const char *g, const char *h) {
    const char *v[8] = {a, b, c, d, e, f, g, h};
    int i;

    tableN = 0;
    for (i = 0; i + 1 < n * 2; i += 2) {
        table[tableN][0] = v[i];
        table[tableN][1] = v[i + 1];
        tableN++;
    }
}

static int fighterOf(const char *name) {
    if (strcmp(name, "dw3:digimon/4") == 0 || strcmp(name, "4") == 0) return 4;
    if (strcmp(name, "betamon-pack:betamon") == 0) return 471;
    return -1;
}

static int techOf(const char *name, PreviewTech *out) {
    if (strcmp(name, "dw3:tech/225") == 0) {
        out->script = 5, out->effect = 3, out->sound = 0x20, out->stage = 40;
        return 1;
    }
    if (strcmp(name, "betamon-pack:spark-bubble") == 0) {
        out->script = 21, out->effect = 0, out->sound = 0, out->stage = -1; /* a script out of the archive */
        return 1;
    }
    return 0;
}

int main(void) {
    static const PreviewHost host = {fighterOf, techOf};
    PreviewArgs a;
    char err[200];
    char names[6][32], values[6][96];
    int n;

    tableN = 0;
    expect(previewParse(get, &host, &a, err, sizeof err) == 0, "no variable set: no preview asked");

    env(2, "DW3_PREVIEW_FIGHTER", "dw3:digimon/4", "DW3_PREVIEW_SCRIPT", "5", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.fighter == 4 && a.script == 5 && a.side == 0 && a.target == -1 && a.sound == 0x39 && a.stage == -1,
           "fighter and script: the defaults of the battle test (partner side, its own target, sound 0x39, no stage)");

    env(4, "DW3_PREVIEW_FIGHTER", "betamon-pack:betamon", "DW3_PREVIEW_TECH", "dw3:tech/225", "DW3_PREVIEW_SIDE", "enemy", "DW3_PREVIEW_TARGET", "4");
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.fighter == 471 && a.script == 5 && a.effect == 3 && a.sound == 0x20 && a.stage == 40 && a.side == 1 && a.target == 4,
           "a mod's fighter and a technique: its script, effect, sound and stage, the enemy side and a target");

    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_TECH", "dw3:tech/225", "DW3_PREVIEW_SCRIPT", "8", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.script == 8 && a.effect == 3, "an explicit script wins over the technique's, which still gives the rest");

    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "18", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "0 to 17") != NULL, "script 18 is out of the archive");
    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "-1", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1, "a negative script is refused");
    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "five", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1, "a script that is not a number is refused");
    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_TECH", "betamon-pack:spark-bubble", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "21") != NULL, "a technique whose script is out of the archive is refused, naming it");
    env(2, "DW3_PREVIEW_FIGHTER", "nobody", "DW3_PREVIEW_SCRIPT", "5", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "nobody") != NULL, "an unknown fighter is named");
    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_TECH", "nothing", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "nothing") != NULL, "an unknown technique is named");
    env(1, "DW3_PREVIEW_FIGHTER", "4", 0, 0, 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "what to play") != NULL, "a fighter alone has nothing to play");
    env(1, "DW3_PREVIEW_SCRIPT", "5", 0, 0, 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "FIGHTER") != NULL, "a script alone has nobody to play it");
    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "5", "DW3_PREVIEW_SIDE", "middle", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "middle") != NULL, "an unknown side is named");
    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "5", "DW3_PREVIEW_TARGET", "nobody", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "TARGET") != NULL, "an unknown target is named");

    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", "DW3_PREVIEW_DNA", "betamon-pack:betamon", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.dna == 471 && a.script == 12, "a DNA preview names the other form of the pair");
    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.dna == -1, "no DNA variable: no pair (a plain script preview is unchanged)");
    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", "DW3_PREVIEW_DNA", "nobody", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "DW3_PREVIEW_DNA nobody") != NULL, "an unknown DNA form is named");

    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", "DW3_PREVIEW_SPEED", "x3", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.speed == 3, "DW3_PREVIEW_SPEED x3 is the third mode");
    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", "DW3_PREVIEW_SPEED", "1.5", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.speed == 1, "DW3_PREVIEW_SPEED 1.5 is the first mode");
    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", "DW3_PREVIEW_SPEED", "normal", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.speed == 0, "DW3_PREVIEW_SPEED normal is mode 0");
    env(2, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", 0, 0, 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == 1 && a.speed == -1, "no speed: the player's setting");
    env(3, "DW3_PREVIEW_FIGHTER", "4", "DW3_PREVIEW_SCRIPT", "12", "DW3_PREVIEW_SPEED", "fast", 0, 0);
    expect(previewParse(get, &host, &a, err, sizeof err) == -1 && strstr(err, "DW3_PREVIEW_SPEED fast") != NULL, "a bad speed is named");

    n = previewEnv("betamon-pack:betamon", -1, "betamon-pack:spark-bubble", 0, NULL, names, values, 6);
    expect(n == 3 && strcmp(names[0], "DW3_PREVIEW_FIGHTER") == 0 && strcmp(values[1], "betamon-pack:spark-bubble") == 0 && strcmp(values[2], "partner") == 0,
           "the Studio's environment: fighter, technique and side, no script when the technique gives it");
    n = previewEnv("dw3:digimon/4", 5, "", 1, "dw3:digimon/9", names, values, 6);
    expect(n == 4 && strcmp(names[1], "DW3_PREVIEW_SCRIPT") == 0 && strcmp(values[1], "5") == 0 && strcmp(values[2], "enemy") == 0 && strcmp(values[3], "dw3:digimon/9") == 0,
           "the Studio's environment with a script and a target");

    if (failures == 0) {
        printf("previewtest: ok\n");
    }
    return failures != 0;
}
