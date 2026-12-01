/*
 * effectmodelmodtest: the 3D effect models a mod brings (shim/effect_model_mod.c, W37f). A model source folder (model.json "model-src-v1", glTF, .bin, PNG: the repo's own robot fixture, passed
 * as argv[1]) in a mod's effect-models/<name>/ is baked when the mods load and gets an id; a source that cannot be baked is left out with a line in the log; ids stay when a model is
 * added; the names a script file says reach the ids. Usage: effectmodelmodtest <folder with robot.gltf, robot.bin, robot.png>.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "shim/effect_model_hook.h"
#include "shim/effect_model_mod.h"
#include "shim/mods.h"
#include "shim/script_json.h"

static int failures;
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                 \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static char gRoot[700];

static void sh(const char *fmt, const char *a, const char *b) {
    char cmd[2400];

    snprintf(cmd, sizeof cmd, fmt, a, b);
    if (system(cmd)) {}
}

static void putText(const char *rel, const char *text) {
    char path[900], dir[900], *slash;
    FILE *f;

    snprintf(path, sizeof path, "%s/%s", gRoot, rel);
    snprintf(dir, sizeof dir, "%s", path);
    slash = strrchr(dir, '/');
    *slash = '\0';
    sh("mkdir -p '%s'%s", dir, "");
    f = fopen(path, "wb");
    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
}

/* the robot's three files into effect-models/<name>/ with a model.json of the given motions */
static void putModel(const char *src, const char *mod, const char *name, const char *motions) {
    char dir[900], json[900], cp[1800];

    snprintf(dir, sizeof dir, "%s/mods/%s/effect-models/%s", gRoot, mod, name);
    sh("mkdir -p '%s'%s", dir, "");
    snprintf(cp, sizeof cp, "cp '%s/robot.gltf' '%s/robot.bin' '%s/robot.png' '%s/'", src, src, src, dir);
    if (system(cp)) {}
    snprintf(json, sizeof json, "{\"format\":\"model-src-v1\",\"name\":\"%s\",\"gltf\":\"robot.gltf\",\"fitHeight\":900,\"motions\":%s}", name, motions);
    {
        char rel[300];

        snprintf(rel, sizeof rel, "mods/%s/effect-models/%s/model.json", mod, name);
        putText(rel, json);
    }
}

/* The hook (shim/effect_model_hook.c) is linked as the game links it: the game's two functions it stands in front of are stand-ins here that answer from the id alone and count their calls
   (the game's headers clash with libc here, so the types are the same layouts under local names). */
typedef struct { short vx, vy, vz, pad; } TSvec;
typedef struct { int id, file, motionFile; } TModelEntry;
typedef struct { char head[0x50]; int effect, file, motionFile; } TEffectModel;

TModelEntry FIGHTSTG_effectModels[] = {{39, 0, 0}, {0, 0, 0}};

static int gRealFile, gRealStart;
static TEffectModel gFakeTask[4];

int __real_FIGHTSTG_getEffectModelFile(int id) {
    gRealFile++;
    return id * 7 + 3;
}

TEffectModel *__real_FIGHTSTG_startEffectModel(int id, TSvec *pos, TSvec *rot) {
    gRealStart++;
    gFakeTask[id & 3].effect = id;
    gFakeTask[id & 3].file = pos->vx;
    gFakeTask[id & 3].motionFile = rot->vy;
    return &gFakeTask[id & 3];
}

int __wrap_FIGHTSTG_getEffectModelFile(int id);
TEffectModel *__wrap_FIGHTSTG_startEffectModel(int id, TSvec *pos, TSvec *rot);

/* the first number of every row of the game's table `name` in the source file (the rows between its "= {" and "};"), for both versions; -1 if the file or table is missing */
static int gameTableIds(const char *file, const char *name, long *ids, int max) {
    FILE *f = fopen(file, "rb");
    char line[300];
    int n = 0, in = 0;

    if (f == NULL) return -1;
    while (fgets(line, sizeof line, f) != NULL) {
        if (!in) {
            in = strstr(line, name) != NULL && strstr(line, "= {") != NULL;
            continue;
        }
        if (strstr(line, "};") != NULL) {
            in = 0;
            continue;
        }
        if (strchr(line, '{') != NULL && n < max) ids[n++] = strtol(strchr(line, '{') + 1, NULL, 0);
    }
    fclose(f);
    return n > 0 ? n : -1;
}

/* W37 L259 probe: with the hook installed and no mod model, the wrapped functions behave as the game's own for every id 0..4000, and no id of the game's table is one a mod's model can get */
static void testHookPassesThrough(const char *source) {
    static long ids[200];
    int id, i, n;

    emodReset();
    CHECK(emodHookInstall() == 0);
    for (id = 0; id <= 4000; id++) {
        TSvec pos = {(short)id, 0, 0, 0}, rot = {0, (short)(id + 1), 0, 0};
        const int filesBefore = gRealFile, startsBefore = gRealStart;
        TEffectModel *wtask, *rtask;

        CHECK(__wrap_FIGHTSTG_getEffectModelFile(id) == __real_FIGHTSTG_getEffectModelFile(id));
        CHECK(gRealFile == filesBefore + 2);
        wtask = __wrap_FIGHTSTG_startEffectModel(id, &pos, &rot);
        CHECK(gRealStart == startsBefore + 1);
        rtask = __real_FIGHTSTG_startEffectModel(id, &pos, &rot);
        CHECK(wtask == rtask && wtask->effect == id && wtask->file == pos.vx && wtask->motionFile == rot.vy);
    }
    n = gameTableIds(source, "FIGHTSTG_effectModels[]", ids, 200);
    CHECK(n > 20);
    for (i = 0; i < n; i++) CHECK(ids[i] < EMOD_FIRST_ID);
}

int main(int argc, char **argv) {
    char tmpl[800], root[800], why[300], rowsJson[500], *json = NULL;
    const char *src = argc > 1 ? argv[1] : "test_fixtures/studio_models/model-fixture/digimon/boxbot/model";
    const char *source = argc > 2 ? argv[2] : "../src/battle/battle_mode/effect_model.c";
    ScriptRows rows;
    size_t len = 0;
    int id, id2, n;

    snprintf(tmpl, sizeof tmpl, "%s/emod-XXXXXX", getenv("DW3_TEST_TMP") != NULL ? getenv("DW3_TEST_TMP") : "/tmp");
    if (mkdtemp(tmpl) == NULL) {
        printf("no scratch folder\n");
        return 1;
    }
    snprintf(gRoot, sizeof gRoot, "%s", tmpl);
    snprintf(root, sizeof root, "%s/mods", gRoot);
    putText("mods/alpha/mod.json", "{\"format\":\"mod-v1\",\"name\":\"alpha\",\"version\":\"1.0\",\"kind\":\"content\"}");
    putText("mods/beta/mod.json", "{\"format\":\"mod-v1\",\"name\":\"beta\",\"version\":\"1.0\",\"kind\":\"assets\"}");
    putModel(src, "alpha", "ring", "{\"0\": {\"animation\": \"idle\", \"loop\": false}, \"1\": {\"animation\": \"idle\", \"loop\": false}}");
    putModel(src, "alpha", "bad", "{\"0\": \"idle\"}"); /* slot 1 is required: the baker refuses it */
    putModel(src, "beta", "ignored", "{\"0\": \"idle\", \"1\": \"idle\"}"); /* an assets mod is not read */
    modsInit(root, NULL);
    n = emodLoad();
    CHECK(n == 1 && emodCount() == 1);
    id = emodIdOfName("alpha:ring");
    CHECK(id == EMOD_FIRST_ID && emodFind(id) != NULL && emodFind(id)->len > 64);
    CHECK(emodIdOfName("alpha:bad") == -1 && emodIdOfName("beta:ignored") == -1);
    CHECK(emodNameOfId(id) != NULL && strcmp(emodNameOfId(id), "alpha:ring") == 0 && emodNameOfId(5) == NULL);
    /* the archive the game is pointed at: an offset table (entry 0 the motions, 1 the model) */
    {
        const uint8_t *b = emodFind(id)->blob;
        const unsigned first = (unsigned)(b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24);

        CHECK(first >= 12 && first % 4 == 0 && first < emodFind(id)->len);
    }
    emodInstallNames();
    snprintf(rowsJson, sizeof rowsJson, "{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"load_effect_model\", \"model\": \"alpha:ring\"}, {\"do\": \"effect_model\", \"model\": \"alpha:ring\", \"at\": [0, 0, 0], \"rot\": [0, 0, 0]}, {\"do\": \"end\"}]}");
    CHECK(scriptRowsFromJson((const unsigned char *)rowsJson, strlen(rowsJson), &rows, why, sizeof why) == 0);
    CHECK(rows.n == 3 && rows.r[0].v[0] == id && rows.r[1].v[0] == id);
    CHECK(scriptRowsToJson(&rows, &json, &len) == 0 && strstr(json, "\"model\": \"alpha:ring\"") != NULL);
    free(json);
    scriptRowsFree(&rows);
    /* a model that is added never changes the id of another (the Studio brings models in while it runs) */
    putModel(src, "alpha", "aaa-first", "{\"0\": \"idle\", \"1\": \"idle\"}");
    CHECK(emodLoad() == 2);
    id2 = emodIdOfName("alpha:aaa-first");
    CHECK(emodIdOfName("alpha:ring") == id && id2 == id + 1);
    emodReset();
    CHECK(emodCount() == 0);
    testHookPassesThrough(source);
    sh("rm -rf '%s'%s", gRoot, "");
    if (failures == 0) printf("effectmodelmodtest: ok\n");
    return failures != 0;
}
