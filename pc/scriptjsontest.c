/*
 * scriptjsontest: a battle script as rows and JSON (shim/script_json.c, W37e). Hand-made scripts, no game data: every command kind goes bytes -> rows -> bytes
 * and bytes -> rows -> JSON -> rows -> bytes with the same bytes, a row that is not one the interpreter takes is refused with its row and field, and the
 * file's mistakes name their command. The 2135 scripts of the disc are round-tripped by the Studio's proof (--studio-test-script-edit).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shim/script_json.h"
#include "shim/script_mirror.h"

static int failures;
#define CHECK(c)                                                                                  \
    do {                                                                                          \
        if (!(c)) {                                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                   \
            failures++;                                                                           \
        }                                                                                         \
    } while (0)

static unsigned char gB[512];
static int gN;
static void w(int n, const int *v) {
    int i;

    for (i = 0; i < n; i++, gN++) {
        gB[2 * gN] = (unsigned char)(v[i] & 0xFF);
        gB[2 * gN + 1] = (unsigned char)((v[i] >> 8) & 0xFF);
    }
}
#define W(...) do { static const int a_[] = {__VA_ARGS__}; w((int)(sizeof a_ / sizeof a_[0]), a_); } while (0)

static void roundTrip(const unsigned char *b, int len, const char *what) {
    ScriptRows r = {0}, r2 = {0};
    unsigned char *o = NULL, *o2 = NULL;
    size_t ol = 0, o2l = 0, jl = 0;
    char *json = NULL, why[200] = "";

    if (scriptRowsFromBytes(b, (size_t)len, &r, why, sizeof why) != 0) { printf("FAIL %s: decode: %s\n", what, why); failures++; return; }
    CHECK(scriptRowsToBytes(&r, &o, &ol, why, sizeof why) == 0 && ol == (size_t)len && memcmp(o, b, (size_t)len) == 0);
    CHECK(scriptRowsToJson(&r, &json, &jl) == 0);
    if (json != NULL) {
        CHECK(scriptRowsFromJson((const unsigned char *)json, jl, &r2, why, sizeof why) == 0);
        CHECK(scriptRowsToBytes(&r2, &o2, &o2l, why, sizeof why) == 0 && o2l == (size_t)len && memcmp(o2, b, (size_t)len) == 0);
    }
    free(o); free(o2); free(json); scriptRowsFree(&r); scriptRowsFree(&r2);
}

static int bad(const char *json, const char *needle) {
    ScriptRows r = {0};
    char why[200] = "";
    int rc = scriptRowsFromJson((const unsigned char *)json, strlen(json), &r, why, sizeof why);

    scriptRowsFree(&r);
    if (rc == 0 || strstr(why, needle) == NULL) { printf("  wanted \"%s\", got rc %d \"%s\"\n", needle, rc, why); return 0; }
    return 1;
}

int main(void) {
    ScriptRows r = {0};
    char why[200] = "", *json = NULL;
    size_t jl = 0;
    int i, badRow = 0;

    /* every command, each form of it */
    W(1, 5);
    W(2, 0, 0, 14); W(2, 0, 4, 0); W(2, 1, 1); W(2, 2, 2); W(2, 3, 0, -290, 2000, 800, 12); W(2, 4, 0, 10, 20, 29, 7);
    W(2, 5, 0, 1); W(2, 5, 0, 4, 900); W(2, 6, 5, 213); W(2, 7, 0, 8); W(2, 8, 4, 8); W(2, 9, 5);
    W(3, 1, 9999); W(3, 0, 9999, 1, -2, 3);
    W(4, 0, 0x38, 5, 6); W(4, 0, -1); W(4, 1, 33);
    W(5, 4, 0, 3); W(5, 0, 1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, -14);
    W(6, 1, 65); W(6, 0, 65, 1, 2, 3, 4, 5, 6);
    W(7, 0, 10); W(7, 1, 20); W(8); W(9); W(10, 0x62, 29); W(11, 12);
    W(255);
    roundTrip(gB, gN * 2, "all commands");
    CHECK(scriptRowsFromBytes(gB, (size_t)gN * 2, &r, why, sizeof why) == 0 && r.n == 29);
    if (r.n != 29) printf("  rows %d %s\n", r.n, why);
    CHECK(r.n == 29 && r.r[0].v[0] == 5 && r.r[1].v[1] == 14);
    CHECK(scriptRowsToJson(&r, &json, &jl) == 0 && strstr(json, "{\"do\": \"move\", \"model\": 0, \"at\": [-290, 2000, 800], \"time\": 12}") != NULL);
    CHECK(strstr(json, "{\"do\": \"jump\", \"model\": 0, \"kind\": 4, \"distance\": 900}") != NULL && strstr(json, "{\"do\": \"stage\", \"stage\": -1}") != NULL);
    CHECK(strstr(json, "\"proj\": -14") != NULL && strstr(json, "{\"do\": \"end_ff\"}") != NULL);
    CHECK(scriptRowsCheck(&r, NULL, &badRow, why, sizeof why) == 0);
    free(json);

    /* edits the interpreter would not run */
    {
        ScriptRows e = {0};
        int ok = 1;

        e.r = calloc(4, sizeof *e.r);
        e.n = 3;
        e.r[0] = scriptRowNew(scriptDefByName("motion"));
        e.r[1] = scriptRowNew(scriptDefByName("wait"));
        e.r[2] = scriptRowNew(scriptDefByName("end"));
        CHECK(scriptRowsCheck(&e, NULL, &badRow, why, sizeof why) == 0);
        e.r[0].v[1] = 99;
        CHECK(scriptRowsCheck(&e, NULL, &badRow, why, sizeof why) == -1 && badRow == 0 && strstr(why, "row 1 (motion)") != NULL && strstr(why, "99") != NULL);
        e.r[0].v[1] = 14;
        e.r[0].v[0] = 7;
        CHECK(scriptRowsCheck(&e, NULL, &badRow, why, sizeof why) == -1 && strstr(why, "\"model\"") != NULL);
        e.r[0].v[0] = 0;
        e.r[1].v[0] = -5;
        CHECK(scriptRowsCheck(&e, NULL, &badRow, why, sizeof why) == -1 && badRow == 1 && strstr(why, "negative") != NULL);
        e.r[1].v[0] = 5;
        e.n = 2; /* no closing command */
        CHECK(scriptRowsCheck(&e, NULL, &badRow, why, sizeof why) == -1 && strstr(why, "closing") != NULL);
        e.n = 3;
        e.r[1] = scriptRowNew(scriptDefByName("end"));
        CHECK(scriptRowsCheck(&e, NULL, &badRow, why, sizeof why) == -1 && badRow == 1 && strstr(why, "middle") != NULL);
        (void)ok;
        free(e.r);
    }

    /* the file's own mistakes name the command */
    CHECK(bad("{\"format\": \"other\"}", "digimon-script-v1"));
    CHECK(bad("{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"fly\"}]}", "command 1: \"fly\""));
    CHECK(bad("{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"wait\"}]}", "command 1 (wait): \"ticks\" is missing"));
    CHECK(bad("{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"wait\", \"ticks\": 1, \"x\": 2}]}", "a field the command does not take"));
    CHECK(bad("{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"move\", \"model\": 0, \"at\": [1, 2], \"time\": 0}]}", "list of 3"));
    CHECK(bad("{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"wait\", \"ticks\": 70000}]}", "16 bits"));
    CHECK(bad("{\"format\": \"digimon-script-v1\", \"commands\": [{\"do\": \"jump\", \"model\": 0, \"kind\": 1, \"distance\": 5}]}", "does not belong"));

    /* a script the reader refuses is refused */
    {
        unsigned char two[4] = {99, 0, 255, 0};

        CHECK(scriptRowsFromBytes(two, 4, &r, why, sizeof why) == -1);
    }
    for (i = 0; i < scriptDefCount(); i++) CHECK(scriptDefByName(scriptDef(i)->name) == i);
    if (failures == 0) printf("scriptjsontest: all checks passed\n");
    return failures != 0;
}
