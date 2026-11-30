#define _GNU_SOURCE 1
/*
 * Host test of the balloons a mod brings (World Editor W9/W12): pc/shim/emote_mods.c (the loader of mods/<mod>/emotes/<name>/emote.json and its PNG
 * frames), the one-picture reader paFrameFromPngFit (shim/partner_art.c) and the names core/stage_codes.c compiles: ["command", 803, "<mod>:<name>", 2]
 * is the number SC_EMOTE_COMMAND_BASE + the emote's index and back.
 *   - a good emote: its name, its labels, its frames and times; mod order then folder name order give the indexes;
 *   - every refusal names the file and the reason, and leaves the other emotes alone: no format, no English name, frames/time of different length, a time of 0,
 *     a frame that is a path, a missing PNG, a picture that is not exactly 24x24 (smaller, bigger, one row short), more than 16 colours, a bad folder name;
 *   - 16 colours and 24x24 pass, index 0 transparent;
 *   - the script: the name compiles and reads back, an unknown name is refused with the reason, the game's own balloon rows keep their numbers.
 * No game, no disc, no retail bytes (the pictures are drawn here). Scratch folder under $TMPDIR.
 *
 * Exit 0: every check held.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/json.h"
#include "core/png_write.h"
#include "core/stage_codes.h"
#include "shim/emote_mods.h"
#include "shim/mods.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stdout, "emotetest: FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static char root[1024];
static int sSavedErr;

static void makeDirOf(const char *path) {
    char cmd[1500], mk[1600], *slash;

    snprintf(cmd, sizeof cmd, "%s", path);
    slash = strrchr(cmd, '/');
    *slash = '\0';
    snprintf(mk, sizeof mk, "mkdir -p '%s'", cmd);
    if (system(mk) != 0) abort();
}

static void put(const char *rel, const char *text) {
    char path[1300];
    FILE *f;

    snprintf(path, sizeof path, "%s/%s", root, rel);
    makeDirOf(path);
    f = fopen(path, "wb");
    if (!f) abort();
    fputs(text, f);
    fclose(f);
}

/* a w x h picture drawn here: a `colours`-colour diagonal ramp over a transparent index 0 */
static void putPng(const char *rel, int w, int h, int colours) {
    char path[1300];
    uint8_t *px = (uint8_t *)malloc((size_t)w * (size_t)h), rgb[256 * 3], alpha[1] = {0}, *out = NULL;
    size_t len = 0;
    FILE *f;
    int i;

    for (i = 0; i < colours; i++) {
        rgb[3 * i] = (uint8_t)(i * 255 / (colours > 1 ? colours - 1 : 1));
        rgb[3 * i + 1] = (uint8_t)(255 - i * 200 / colours);
        rgb[3 * i + 2] = (uint8_t)(40 + (i * 7) % 200);
    }
    for (i = 0; i < w * h; i++) px[i] = (uint8_t)((i % w < 3 || i / w < 3) ? 0 : 1 + (i % (colours - 1)));
    if (pngWriteIndexed(px, w, h, 8, rgb, colours, alpha, 1, &out, &len) != 0) abort();
    snprintf(path, sizeof path, "%s/%s", root, rel);
    makeDirOf(path);
    f = fopen(path, "wb");
    if (!f || fwrite(out, 1, len, f) != len) abort();
    fclose(f);
    free(out);
    free(px);
}

/* a 24x24 picture whose ink is only inside the safe area (columns 4-19, rows 3-19) */
static void putPngSafe(const char *rel) {
    char path[1300];
    uint8_t px[24 * 24], rgb[6] = {0, 0, 0, 200, 40, 40}, alpha[1] = {0}, *out = NULL;
    size_t len = 0;
    FILE *f;
    int x, y;

    for (y = 0; y < 24; y++)
        for (x = 0; x < 24; x++) px[y * 24 + x] = (x >= EM_SAFE_X && x < EM_SAFE_X + EM_SAFE_W && y >= EM_SAFE_Y && y < EM_SAFE_Y + EM_SAFE_H) ? 1 : 0;
    if (pngWriteIndexed(px, 24, 24, 8, rgb, 2, alpha, 1, &out, &len) != 0) abort();
    snprintf(path, sizeof path, "%s/%s", root, rel);
    makeDirOf(path);
    f = fopen(path, "wb");
    if (!f || fwrite(out, 1, len, f) != len) abort();
    fclose(f);
    free(out);
}

static void logBegin(const char *path) {
    int fd;

    fflush(stderr);
    sSavedErr = dup(2);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    dup2(fd, 2);
    close(fd);
}

static char *logEnd(const char *path) {
    FILE *f;
    long n;
    char *b;

    fflush(stderr);
    dup2(sSavedErr, 2);
    close(sSavedErr);
    f = fopen(path, "rb");
    if (!f) return strdup("");
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)calloc((size_t)n + 1, 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) b[0] = '\0';
    fclose(f);
    return b;
}

static void mod(const char *name) {
    char rel[200];

    snprintf(rel, sizeof rel, "%s/mod.json", name);
    put(rel, "{\"format\": \"mod-v1\", \"name\": \"t\", \"version\": \"1.0.0\"}\n");
}

#define EMOTE_JSON(frames, times) \
    "{\"format\": \"emote-v1\", \"name\": {\"eng\": \"Wow\", \"es-419\": \"Guau\"}, \"frames\": " frames ", \"time\": " times "}\n"

static void testScript(void) {
    const char *src = "{\"s\": [[\"command\", 803, \"a:wow\", 2], [\"command\", 803, 805, 2], [\"command\", 804, 1030, 2], [\"command\", 803, 1100, 2], [\"end\"]]}";
    const char *bad = "{\"s\": [[\"command\", 803, \"a:nothing\", 2], [\"end\"]]}";
    ExtJson j;
    int16_t *w = NULL;
    int n = 0;
    char err[300];
    ScBuf B;

    memset(&B, 0, sizeof B);
    CHECK(extJsonParse((const uint8_t *)src, strlen(src), &j) == 0);
    CHECK(scScriptFromJson(extJsonGet(&j, "s"), &w, &n, err, sizeof err) == 0 && n == 17);
    /* the name is the number SC_EMOTE_COMMAND_BASE + its index; the game's own rows and a number nobody names stay numbers */
    CHECK(w[0] != 0 && w[1] == 803 && w[2] == SC_EMOTE_COMMAND_BASE + emModsFind("a:wow") && w[3] == 2);
    CHECK(w[5] == 803 && w[6] == 805 && w[9] == 804 && w[10] == 1030 && w[13] == 803 && w[14] == 1100);
    CHECK(scScriptToJson(w, n, &B) == 0);
    CHECK(strstr(B.b, "[\"command\", 803, \"a:wow\", 2]") != NULL);
    CHECK(strstr(B.b, "[\"command\", 803, 805, 2]") != NULL && strstr(B.b, "[\"command\", 804, 1030, 2]") != NULL && strstr(B.b, "[\"command\", 803, 1100, 2]") != NULL);
    scFree(&B);
    free(w);
    extJsonFree(&j);

    CHECK(extJsonParse((const uint8_t *)bad, strlen(bad), &j) == 0);
    CHECK(scScriptFromJson(extJsonGet(&j, "s"), &w, &n, err, sizeof err) == -1 && w == NULL);
    CHECK(strstr(err, "there is no emote called \"a:nothing\"") != NULL);
    extJsonFree(&j);
}

int main(void) {
    char tmpl[] = "/tmp/emotetest.XXXXXX";
    char *base = getenv("TMPDIR"), *dir, *log, logPath[1100];
    const EmEmote *e;

    if (base && *base) {
        snprintf(root, sizeof root, "%s/emotetest.XXXXXX", base);
        dir = mkdtemp(root);
    } else {
        dir = mkdtemp(tmpl);
        if (dir) snprintf(root, sizeof root, "%s", dir);
    }
    if (!dir) {
        fprintf(stdout, "emotetest: no scratch folder\n");
        return 2;
    }
    mod("a");
    mod("b");
    /* a: two good emotes (folders in name order: wow, zed), and one with many colours */
    put("a/emotes/wow/emote.json", EMOTE_JSON("[\"0.png\", \"1.png\"]", "[20, 30]"));
    putPng("a/emotes/wow/0.png", 24, 24, 4);
    putPng("a/emotes/wow/1.png", 24, 24, 5);
    put("a/emotes/zed/emote.json", "{\"format\": \"emote-v1\", \"name\": {\"eng\": \"Zed\"}, \"frames\": [\"many.png\"], \"time\": [255]}\n");
    putPng("a/emotes/zed/many.png", 24, 24, 16);
    put("a/emotes/toomany/emote.json", EMOTE_JSON("[\"c.png\"]", "[10]"));
    putPng("a/emotes/toomany/c.png", 24, 24, 40);
    /* a: the refusals */
    put("a/emotes/noformat/emote.json", "{\"name\": {\"eng\": \"X\"}, \"frames\": [\"0.png\"], \"time\": [10]}\n");
    putPng("a/emotes/noformat/0.png", 24, 24, 3);
    put("a/emotes/noname/emote.json", "{\"format\": \"emote-v1\", \"name\": {\"es-419\": \"X\"}, \"frames\": [\"0.png\"], \"time\": [10]}\n");
    putPng("a/emotes/noname/0.png", 24, 24, 3);
    put("a/emotes/lens/emote.json", EMOTE_JSON("[\"0.png\", \"1.png\"]", "[10]"));
    putPng("a/emotes/lens/0.png", 24, 24, 3);
    put("a/emotes/zerotime/emote.json", EMOTE_JSON("[\"0.png\"]", "[0]"));
    putPng("a/emotes/zerotime/0.png", 24, 24, 3);
    put("a/emotes/path/emote.json", EMOTE_JSON("[\"../wow/0.png\"]", "[10]"));
    put("a/emotes/missing/emote.json", EMOTE_JSON("[\"0.png\", \"1.png\"]", "[10, 10]"));
    putPng("a/emotes/missing/0.png", 24, 24, 3);
    put("a/emotes/small/emote.json", EMOTE_JSON("[\"0.png\"]", "[10]"));
    putPng("a/emotes/small/0.png", 16, 16, 3);
    put("a/emotes/big/emote.json", EMOTE_JSON("[\"0.png\"]", "[10]"));
    putPng("a/emotes/big/0.png", 32, 32, 3);
    put("a/emotes/odd/emote.json", EMOTE_JSON("[\"0.png\"]", "[10]"));
    putPng("a/emotes/odd/0.png", 24, 23, 3);
    put("a/emotes/Bad Name/emote.json", EMOTE_JSON("[\"0.png\"]", "[10]"));
    putPng("a/emotes/Bad Name/0.png", 24, 24, 3);
    put("a/emotes/empty/readme.txt", "nothing\n");
    put("a/emotes/safe/emote.json", EMOTE_JSON("[\"s.png\"]", "[10]"));
    putPngSafe("a/emotes/safe/s.png");
    /* b: one good emote */
    put("b/emotes/spark/emote.json", EMOTE_JSON("[\"s.png\"]", "[12]"));
    putPng("b/emotes/spark/s.png", 24, 24, 3);

    snprintf(logPath, sizeof logPath, "%s/.log", root);
    CHECK(modsInit(root, "a, b") == 2);
    logBegin(logPath);
    CHECK(emModsLoad() == 4);
    log = logEnd(logPath);

    CHECK(emModsCount() == 4);
    CHECK(emModsFind("a:safe") == 0 && emModsFind("a:wow") == 1 && emModsFind("a:zed") == 2 && emModsFind("b:spark") == 3 && emModsFind("a:noformat") == -1 && emModsFind(NULL) == -1);
    CHECK(strcmp(emModsName(1), "a:wow") == 0 && emModsName(4) == NULL && emModsAt(-1) == NULL);
    e = emModsAt(1);
    CHECK(e != NULL && e->nframes == 2 && e->time[0] == 20 && e->time[1] == 30 && strcmp(e->label[0], "Wow") == 0 && strcmp(e->label[1], "Guau") == 0);
    CHECK(e->art[0].w == 24 && e->art[0].h == 24 && e->art[1].w == 24 && e->art[1].h == 24 && e->art[1].rowHw == 6 && e->art[0].pal[0] == 0 && e->art[0].pal[1] != 0);
    e = emModsAt(2);
    CHECK(e->nframes == 1 && e->time[0] == 255 && e->label[1][0] == '\0' && e->art[0].w == 24);
    CHECK(strstr(log, "emotes/wow/0.png covers the bubble's rim") != NULL && strstr(log, "emotes/safe/s.png covers") == NULL);
    CHECK(emInkOutsideSafe(&emModsAt(0)->art[0]) == 0 && emInkOutsideSafe(&emModsAt(1)->art[0]) > 0);
    CHECK(strstr(log, "emotes/toomany rejected: frame 0 (c.png): at most 16 colours (index 0 clear), it has 40") != NULL);

    CHECK(strstr(log, "emotes/noformat rejected: \"format\" must be \"emote-v1\"") != NULL);
    CHECK(strstr(log, "emotes/noname rejected: \"name\" must be an object with a text \"eng\"") != NULL);
    CHECK(strstr(log, "emotes/lens rejected: \"time\" must list one time per frame (2 of them)") != NULL);
    CHECK(strstr(log, "emotes/zerotime rejected: time 0: a whole number of 1 to 255") != NULL);
    CHECK(strstr(log, "emotes/path rejected: frame 0: a frame is a plain file name ending in .png") != NULL);
    CHECK(strstr(log, "emotes/missing rejected: frame 1: 1.png is missing") != NULL);
    CHECK(strstr(log, "emotes/small rejected: frame 0 (0.png): the picture must be exactly 24x24 pixels, the size of the game's balloon pictures, not 16x16") != NULL);
    CHECK(strstr(log, "emotes/big rejected: frame 0 (0.png): the picture must be exactly 24x24 pixels, the size of the game's balloon pictures, not 32x32") != NULL);
    CHECK(strstr(log, "emotes/odd rejected: frame 0 (0.png): the picture must be exactly 24x24 pixels, the size of the game's balloon pictures, not 24x23") != NULL);
    CHECK(strstr(log, "emotes/Bad Name skipped: the folder name must be 1 to 48 characters") != NULL);
    CHECK(strstr(log, "emotes/empty rejected: there is no emote.json") != NULL);
    free(log);

    testScript();

    /* loading again starts from nothing: the same registry, not a doubled one */
    CHECK(emModsLoad() == 4 && emModsCount() == 4);
    emModsFree();
    CHECK(emModsCount() == 0 && emModsFind("a:wow") == -1);

    fprintf(stdout, "emotetest: %s (%d failure%s)\n", failures ? "FAILED" : "ok", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
