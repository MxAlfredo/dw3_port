#define _GNU_SOURCE 1
/*
 * Host test of the model baker (pc/shim/model_bake.c, model-import I5): the neutral source (model.json + glTF + PNG) must bake to the
 * very bytes tools/model_import.py makes, errors never crash, the cache gives the same blob, and the registry of the active mods
 * serves the baked archive as a virtual file. No game, no disc, no window.
 *
 *   modeltest <fixtures> [<parity>]    <fixtures>/<case>/ and <parity>/<case>/ hold model.json, the glTF, the PNG and expected.bin
 *   modeltest --bake <source dir> <out.bin> [--time]    bake one source (checking a re-exported model against the tool)
 *
 * Exit 0: every check held. Exit 1: at least one failed.
 */
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <SDL.h>

#include "shim/content.h"
#include "shim/mods.h"
#include "shim/model_bake.h"
#include "shim/model_export.h"
#include "shim/model_view.h"
#include "shim/port_fs.h"
#include "shim/port_paths.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stdout, "modeltest: FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static char gRoot[600];
static int gSavedErr;
static const char *gLogPath = "/tmp/modeltest.log";

static void logBegin(void) {
    int fd;
    fflush(stderr);
    gSavedErr = dup(2);
    fd = open(gLogPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    dup2(fd, 2);
    close(fd);
}

static char *logEnd(void) {
    static char buf[16384];
    FILE *f;
    size_t n = 0;
    fflush(stderr);
    dup2(gSavedErr, 2);
    close(gSavedErr);
    f = fopen(gLogPath, "rb");
    if (f) {
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
    }
    buf[n] = 0;
    return buf;
}

static unsigned char *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    unsigned char *p;
    long n;
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = (unsigned char *)malloc((size_t)n + 1);
    if (p == NULL || fread(p, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(p);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return p;
}

static void spit(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (f != NULL) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

static void spits(const char *path, const char *text) { spit(path, text, strlen(text)); }

static void sh(const char *fmt, const char *a) {
    char cmd[1500];
    snprintf(cmd, sizeof cmd, fmt, a);
    if (system(cmd)) {}
}

static double nowMs(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static int sWarnings;
static void countLog(void *ud, int warning, const char *msg) {
    (void)ud;
    (void)msg;
    if (warning) sWarnings++;
}

/* one case folder: the bake against expected.bin; 1 when it matched */
static int bakeCase(const char *dir, const char *name) {
    char path[900], err[320];
    size_t elen = 0, i;
    unsigned char *want;
    ModelBaked b;
    int ok = 0;

    snprintf(path, sizeof path, "%s/expected.bin", dir);
    want = slurp(path, &elen);
    if (want == NULL) {
        printf("modeltest: %s: no expected.bin\n", name);
        failures++;
        return 0;
    }
    if (modelBake(dir, "model.json", countLog, NULL, NULL, &b, err, sizeof err) != 0) {
        printf("modeltest: FAIL %s: rejected: %s\n", name, err);
        failures++;
    } else if (b.len != elen) {
        printf("modeltest: FAIL %s: %lu bytes, the tool's blob has %lu\n", name, (unsigned long)b.len, (unsigned long)elen);
        for (i = 0; i < b.len && i < elen && b.blob[i] == want[i]; i++) {}
        printf("modeltest:   first difference at byte %lu\n", (unsigned long)i);
        failures++;
        modelBakedFree(&b);
    } else if (memcmp(b.blob, want, elen) != 0) {
        for (i = 0; i < elen && b.blob[i] == want[i]; i++) {}
        printf("modeltest: FAIL %s: first difference at byte %lu of %lu (%02x, the tool's %02x)\n", name, (unsigned long)i, (unsigned long)elen,
               b.blob[i], want[i]);
        failures++;
        modelBakedFree(&b);
    } else {
        ok = 1;
        modelBakedFree(&b);
    }
    free(want);
    return ok;
}

static int cases(const char *root) {
    DIR *d = opendir(root);
    struct dirent *e;
    int n = 0, ok = 0;
    if (d == NULL) return 0;
    while ((e = readdir(d)) != NULL) {
        char dir[900];
        struct stat st;
        if (e->d_name[0] == '.') continue;
        snprintf(dir, sizeof dir, "%s/%s", root, e->d_name);
        if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        n++;
        ok += bakeCase(dir, e->d_name);
    }
    closedir(d);
    printf("modeltest: %s: %d of %d cases are byte-identical to tools/model_import.py\n", root, ok, n);
    return n;
}

/* ---- the cache hooks, in memory ---- */
static struct {
    uint64_t key;
    unsigned char *blob;
    size_t len;
    int gets, hits, puts;
} gMem;

static int memGet(void *ud, uint64_t key, uint8_t **blob, size_t *len) {
    (void)ud;
    gMem.gets++;
    if (gMem.blob == NULL || gMem.key != key) return 0;
    *blob = (uint8_t *)malloc(gMem.len);
    memcpy(*blob, gMem.blob, gMem.len);
    *len = gMem.len;
    gMem.hits++;
    return 1;
}

static void memPut(void *ud, uint64_t key, const uint8_t *blob, size_t len) {
    (void)ud;
    free(gMem.blob);
    gMem.blob = (unsigned char *)malloc(len);
    memcpy(gMem.blob, blob, len);
    gMem.len = len;
    gMem.key = key;
    gMem.puts++;
}

static void testCache(const char *dir) {
    ModelCacheHooks h = {memGet, memPut, NULL};
    ModelBaked a, b;
    char err[320];
    memset(&gMem, 0, sizeof gMem);
    CHECK(modelBake(dir, "model.json", NULL, NULL, &h, &a, err, sizeof err) == 0 && !a.cached && gMem.puts == 1);
    CHECK(modelBake(dir, "model.json", NULL, NULL, &h, &b, err, sizeof err) == 0 && b.cached && gMem.hits == 1 && gMem.puts == 1);
    CHECK(a.len == b.len && memcmp(a.blob, b.blob, a.len) == 0 && a.key == b.key);
    modelBakedFree(&a);
    modelBakedFree(&b);
}

/* ---- source folders in a scratch place ---- */

static void copyDir(const char *from, const char *to) {
    char cmd[2000];
    snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s' && cp '%s'/m.* '%s'/model.json '%s'/", to, to, from, from, to);
    if (system(cmd)) {}
}

static const char *bakeErr(const char *dir) {
    static char err[320];
    ModelBaked b;
    err[0] = 0;
    if (modelBake(dir, "model.json", NULL, NULL, NULL, &b, err, sizeof err) == 0) {
        modelBakedFree(&b);
        return "";
    }
    return err;
}

static void testErrors(const char *fixture) {
    char dir[900], path[900];
    unsigned char *m;
    size_t n;
    const char *e;

    snprintf(dir, sizeof dir, "%s/bad", gRoot);
    copyDir(fixture, dir);
    CHECK(bakeErr(dir)[0] == 0);
    /* a missing texture */
    snprintf(path, sizeof path, "%s/m.png", dir);
    m = slurp(path, &n);
    remove(path);
    e = bakeErr(dir);
    CHECK(strstr(e, "texture file not found") != NULL);
    spits(path, "not a png at all");
    CHECK(strstr(bakeErr(dir), "not a PNG") != NULL);
    spit(path, m, n);
    free(m);
    /* a missing buffer */
    snprintf(path, sizeof path, "%s/m.bin", dir);
    m = slurp(path, &n);
    remove(path);
    CHECK(strstr(bakeErr(dir), "buffer file not found") != NULL);
    spit(path, m, n / 2);
    CHECK(strstr(bakeErr(dir), "past the end") != NULL);
    spit(path, m, n);
    free(m);
    /* the JSON files */
    snprintf(path, sizeof path, "%s/model.json", dir);
    spits(path, "{\"format\":\"nope\"}");
    CHECK(strstr(bakeErr(dir), "format") != NULL);
    spits(path, "[1,2");
    CHECK(strstr(bakeErr(dir), "not a JSON object") != NULL);
    spits(path, "{\"format\":\"model-src-v1\",\"name\":\"x\",\"gltf\":\"../escape.gltf\"}");
    CHECK(strstr(bakeErr(dir), "no \"..\"") != NULL);
    spits(path, "{\"format\":\"model-src-v1\",\"name\":\"x\",\"gltf\":\"m.gltf\",\"scale\":1,\"fitHeight\":2,\"motions\":{\"0\":\"idle\",\"1\":\"idle\"}}");
    CHECK(strstr(bakeErr(dir), "not both") != NULL);
    spits(path, "{\"format\":\"model-src-v1\",\"name\":\"x\",\"gltf\":\"m.gltf\",\"motions\":{\"0\":\"nowhere\",\"1\":\"idle\"}}");
    CHECK(strstr(bakeErr(dir), "no animation") != NULL);
    spits(path, "{\"format\":\"model-src-v1\",\"name\":\"x\",\"gltf\":\"m.gltf\",\"motions\":{\"0\":\"idle\"}}");
    CHECK(strstr(bakeErr(dir), "slot 1 (idle) is required") != NULL);
    spits(path, "{\"format\":\"model-src-v1\",\"name\":\"x\",\"gltf\":\"m.gltf\",\"fitHeight\":1800,\"scale\":0,\"motions\":{\"0\":\"idle\",\"1\":2}}");
    CHECK(bakeErr(dir)[0] != 0);
    snprintf(path, sizeof path, "%s/m.gltf", dir);
    spits(path, "{\"asset\":{\"version\":\"1.0\"}}");
    CHECK(bakeErr(dir)[0] != 0);
    spits(path, "{");
    CHECK(strstr(bakeErr(dir), "not valid JSON") != NULL);
    sh("rm -rf '%s'", dir);
}

/* a deterministic byte-flip fuzz: whatever the sources hold, the baker returns (a blob or a reason) and never crashes */
static unsigned sRng = 12345u;
static unsigned rnd(void) {
    sRng = sRng * 1664525u + 1013904223u;
    return sRng >> 8;
}

static void testFuzz(const char *fixture, int rounds) {
    static const char *const files[4] = {"m.gltf", "m.bin", "m.png", "model.json"};
    char dir[900], path[900];
    unsigned char *orig[4];
    size_t len[4];
    int i, r, rejected = 0, baked = 0;

    snprintf(dir, sizeof dir, "%s/fuzz", gRoot);
    copyDir(fixture, dir);
    for (i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        orig[i] = slurp(path, &len[i]);
    }
    for (r = 0; r < rounds; r++) {
        int f = (int)(rnd() % 4), flips = 1 + (int)(rnd() % 6), k;
        unsigned char *copy = (unsigned char *)malloc(len[f] + 1);
        size_t cut = len[f];
        ModelBaked b;
        char err[320];
        memcpy(copy, orig[f], len[f]);
        for (k = 0; k < flips; k++) copy[rnd() % len[f]] = (unsigned char)rnd();
        if (rnd() % 8 == 0) cut = rnd() % len[f];
        snprintf(path, sizeof path, "%s/%s", dir, files[f]);
        spit(path, copy, cut);
        if (modelBake(dir, "model.json", NULL, NULL, NULL, &b, err, sizeof err) == 0) {
            baked++;
            CHECK(b.len > 0 && b.len % 8 == 0);
            modelBakedFree(&b);
        } else {
            rejected++;
            CHECK(err[0] != 0);
        }
        spit(path, orig[f], len[f]);
        free(copy);
    }
    for (i = 0; i < 4; i++) free(orig[i]);
    printf("modeltest: fuzz: %d rounds, %d baked, %d rejected, no crash\n", rounds, baked, rejected);
    sh("rm -rf '%s'", dir);
}

/* ---- the registry of the mods and the cache on disk ---- */

static void testRegistry(const char *fixture) {
    char mods[900], dir[900], path[900], want[900], user[900];
    unsigned char *exp, *got2;
    size_t elen = 0, glen = 0;
    const uint8_t *served;
    ModelSrcInfo info;
    char *log;
    int f1, f2, f3;
    double t0, tCold, tWarm;

    snprintf(user, sizeof user, "%s/user", gRoot);
    snprintf(mods, sizeof mods, "%s/mods", gRoot);
    sh("mkdir -p '%s/cache'", user);
    setenv("DW3_USER_DIR", user, 1);
    unsetenv("DW3_CACHE_DIR");
    portPathsReset();
    snprintf(dir, sizeof dir, "%s/rm", mods);
    sh("mkdir -p '%s/digimon'", dir);
    snprintf(path, sizeof path, "%s/mod.json", dir);
    spits(path, "{\"format\":\"mod-v1\",\"name\":\"rm\",\"version\":\"1.0\",\"kind\":\"content\"}");
    snprintf(dir, sizeof dir, "%s/rm/digimon/robot/model", mods);
    copyDir(fixture, dir);
    snprintf(dir, sizeof dir, "%s/rm/digimon/d012/model", mods); /* the folder of original fighter 12: reserved, its model/ is never read */
    copyDir(fixture, dir);
    snprintf(dir, sizeof dir, "%s/rm/content/models/old", mods); /* the layout of before A8.3: not read */
    copyDir(fixture, dir);
    snprintf(dir, sizeof dir, "%s/rm/digimon/bad/model", mods);
    copyDir(fixture, dir);
    snprintf(path, sizeof path, "%s/m.png", dir);
    remove(path);
    modsInit(mods, NULL);
    pfsInit(NULL, 100); /* no disc: the virtual numbers start at 100 */
    pfsClearVirtualFiles();
    modelsReset();

    snprintf(want, sizeof want, "%s/expected.bin", fixture);
    exp = slurp(want, &elen);
    CHECK(exp != NULL);
    CHECK(modelsHas("rm:robot") && modelsHas("rm:bad") && !modelsHas("rm:none") && !modelsHas("zz:robot") && !modelsHas("rm") && !modelsHas("rm:Robot") && !modelsHas("rm:d012") && !modelsHas("rm:old"));
    CHECK(modelsInfo("rm:robot", &info) && info.templateId == 4 && info.effectsId == 383 && info.distance == -1500 && info.height == INT_MIN);
    logBegin();
    t0 = nowMs();
    f1 = modelsFile("rm:robot");
    tCold = nowMs() - t0;
    f2 = modelsFile("rm:robot");
    f3 = modelsFile("rm:bad");
    log = logEnd();
    CHECK(f1 >= 100 && f1 == f2 && f3 == -1);
    CHECK(strstr(log, "[models] rm:robot: baked 5 bones") != NULL);
    CHECK(strstr(log, "[models] rm:bad rejected: texture file not found") != NULL);
    served = pfsResolve(f1, &glen, 0, NULL);
    CHECK(served != NULL && glen == elen && exp != NULL && memcmp(served, exp, elen) == 0);
    {   /* P8: the slots with a motion, read from the baked archive (the robot has "fill": all 62), and from a cache hit alike */
        uint64_t mask = 0;
        const ModelSlotNeed *need;
        int n, i, last = -1;

        CHECK(modelsSlots("rm:robot", &mask) && mask == (((uint64_t)1 << 62) - 1) && modelBlobSlots(served, glen) == mask);
        CHECK(!modelsSlots("rm:bad", &mask) && !modelsSlots("rm:none", &mask) && modelBlobSlots(NULL, 0) == 0);
        n = modelSlotNeeds(0, &need); /* an enemy's: the generic minimum of the baker's own warning (0, 1, 2, 3, 4, 10, 11, 12, 14) */
        CHECK(n == 9 && need[0].slot == 0 && need[8].slot == 14);
        n = modelSlotNeeds(1, &need); /* a partner's adds 13 (blast entrance), 20 and 32 (the attack scripts 6 and 8) */
        CHECK(n == 12);
        for (i = 0; i < n; i++) {
            CHECK(need[i].slot > last && need[i].slot < 62 && need[i].label[0] != '\0' && need[i].why[0] != '\0');
            last = need[i].slot;
        }
    }
    /* the cache file is on disk; a reload (virtual files cleared) takes the blob from it */
    snprintf(path, sizeof path, "%s/cache/models", user);
    {
        DIR *d = opendir(path);
        int files = 0;
        struct dirent *e;
        while (d != NULL && (e = readdir(d)) != NULL) if (e->d_name[0] != '.') files++;
        if (d != NULL) closedir(d);
        CHECK(files == 1);
    }
    pfsClearVirtualFiles();
    modelsReset();
    logBegin();
    t0 = nowMs();
    f1 = modelsFile("rm:robot");
    tWarm = nowMs() - t0;
    log = logEnd();
    CHECK(f1 >= 100 && strstr(log, "from the cache") != NULL);
    served = pfsResolve(f1, &glen, 0, NULL);
    CHECK(served != NULL && glen == elen && exp != NULL && memcmp(served, exp, elen) == 0);
    {
        uint64_t mask = 0;
        CHECK(modelsSlots("rm:robot", &mask) && mask == (((uint64_t)1 << 62) - 1)); /* the same from the cache */
    }
    printf("modeltest: registry: cold %.2f ms, from the cache %.2f ms\n", tCold, tWarm);
    /* a changed source is a new key: the old cache file is not used for it */
    snprintf(path, sizeof path, "%s/rm/digimon/robot/model/model.json", mods);
    got2 = slurp(path, &glen);
    if (got2 != NULL) {
        char *at = strstr((char *)got2, "1800");
        if (at != NULL) at[2] = '5';
        spit(path, got2, glen);
        free(got2);
    }
    pfsClearVirtualFiles();
    modelsReset();
    logBegin();
    f1 = modelsFile("rm:robot");
    log = logEnd();
    CHECK(f1 >= 100 && strstr(log, "from the cache") == NULL && strstr(log, "baked") != NULL);
    /* a damaged cache file is ignored and replaced */
    {
        char cdir[900];
        DIR *d;
        struct dirent *e;
        snprintf(cdir, sizeof cdir, "%s/cache/models", user);
        d = opendir(cdir);
        while (d != NULL && (e = readdir(d)) != NULL) {
            if (e->d_name[0] != '.') {
                snprintf(path, sizeof path, "%s/%s", cdir, e->d_name);
                spits(path, "DW3Mxxxxxxxxxxxx");
            }
        }
        if (d != NULL) closedir(d);
    }
    pfsClearVirtualFiles();
    modelsReset();
    logBegin();
    f1 = modelsFile("rm:robot");
    log = logEnd();
    CHECK(f1 >= 100 && strstr(log, "from the cache") == NULL && strstr(log, "baked") != NULL);
    free(exp);
    pfsClearVirtualFiles();
    modelsReset();
    unsetenv("DW3_USER_DIR");
    portPathsReset();
}


/* ---- the exporter (model_export.c, I7): files by number from a folder of <n>.bin ---- */

static char gBlobDir[900];
static uint8_t *gBlobBuf;

static const uint8_t *dirFile(void *ud, int file, size_t *len) {
    char path[1000];
    (void)ud;
    free(gBlobBuf);
    snprintf(path, sizeof path, "%s/%d.bin", gBlobDir, file);
    gBlobBuf = slurp(path, len);
    return gBlobBuf;
}

static void putLe32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }

/* a fighters file with a partner (100) and an enemy (101) that both use entries 1 (model) and 0 (motions) of file 1 */
static void makeFighters(unsigned char *f /* 0x12C */) {
    int i;
    memset(f, 0, 0x12C);
    putLe32(f + 4, 16);
    putLe32(f + 8, 32);
    putLe32(f + 12, 0xE4);
    f[16] = 100; f[18] = 0; f[19] = 0x10;
    f[20] = 101; f[22] = 0; f[23] = 0x3A;
    for (i = 0; i < 2; i++) {
        unsigned char *r = f + (i ? 0xE4 : 32);
        putLe32(r, (1u << 16) | 1);
        putLe32(r + 4, (1u << 16) | 0);
        putLe32(r + 8, 2u << 16);
        r[0x10] = (unsigned char)(-1500 & 0xFF); r[0x11] = (unsigned char)((-1500 >> 8) & 0xFF);
        r[0x18] = (unsigned char)(321 & 0xFF); r[0x19] = (unsigned char)(321 >> 8);
    }
    /* cameras: the partner's camera 8 (camPos at 0x1A, camRef at 0x62, camProj at 0xAA, 6, 6 and 2 bytes a row) and the enemy's camera 0 and 2 (camRef at 0x2C,
       camProj at 0x3E, cameraCount at 0x44) */
    f[32 + 0x4A] = 111; f[32 + 0x4C] = 0xDE; f[32 + 0x4D] = 0xFF; f[32 + 0x4E] = 0xB3; f[32 + 0x4F] = 0xFE; /* (111, -34, -333) */
    f[32 + 0x92] = 1; f[32 + 0x94] = 2; f[32 + 0x96] = 3;
    f[32 + 0xBA] = 0x2B; f[32 + 0xBB] = 0x02; /* 555 */
    f[0xE4 + 0x1A] = 9; f[0xE4 + 0x1C] = 8; f[0xE4 + 0x1E] = 7;
    f[0xE4 + 0x2C] = 6; f[0xE4 + 0x2E] = 5; f[0xE4 + 0x30] = 4;
    f[0xE4 + 0x3E] = 0x20; f[0xE4 + 0x3F] = 0x03; /* 800 */
    f[0xE4 + 0x42] = 0xB3; f[0xE4 + 0x43] = 0xFF; /* camera 2's proj: -77 */
    f[0xE4 + 0x44] = 4;
}

static void testExport(const char *robot, const char *xparity) {
    char src[900], dir[900], path[1000], err[320], *log;
    ModelBaked b;
    ModelExportIo io;
    ModelExportOut o;
    unsigned char fighters[0x12C];
    int ids[8], n, d1, f1, f2, i;
    size_t len = 0;
    unsigned char *edited;

    snprintf(gBlobDir, sizeof gBlobDir, "%s/blobs", gRoot);
    sh("mkdir -p '%s'", gBlobDir);
    snprintf(src, sizeof src, "%s", robot);
    CHECK(modelBake(src, "model.json", NULL, NULL, NULL, &b, err, sizeof err) == 0);
    snprintf(path, sizeof path, "%s/1.bin", gBlobDir);
    spit(path, b.blob, b.len);
    makeFighters(fighters);
    snprintf(path, sizeof path, "%s/%d.bin", gBlobDir, MODEL_EXPORT_FILE_FIGHTERS);
    spit(path, fighters, sizeof fighters);
    io.file = dirFile;
    io.ud = NULL;
    n = modelExportIds(&io, ids, 8);
    CHECK(n == 2 && ids[0] == 100 && ids[1] == 101);
    CHECK(modelExportBuild(&io, 100, MODEL_EXPORT_UNIT_SCALE, &o, err, sizeof err) == 0);
    CHECK(o.bones == b.bones + 0 || o.bones > 1);
    CHECK(o.gltfLen > 1000 && o.binLen > 100 && o.pngLen > 60 && o.anims > 0 && o.tris > 0);
    CHECK(o.json != NULL && strstr((char *)o.json, "\"scale\": 1000") != NULL && strstr((char *)o.json, "\"distance\": -1500") != NULL);
    /* cameras.json: the partner's 12 rows and the enemy's 3 and its cameraCount, raw (the Studio's battle camera reads them) */
    CHECK(o.cameras != NULL && strstr((char *)o.cameras, "\"side\": \"partner\"") != NULL && strstr((char *)o.cameras, "\"distance\": -1500") != NULL);
    CHECK(strstr((char *)o.cameras, "{\"pos\": [111, -34, -333], \"ref\": [1, 2, 3], \"proj\": 555}") != NULL && strstr((char *)o.cameras, "cameraCount") == NULL);
    modelExportFree(&o);
    CHECK(modelExportBuild(&io, 101, MODEL_EXPORT_UNIT_SCALE, &o, err, sizeof err) == 0);
    CHECK(o.cameras != NULL && strstr((char *)o.cameras, "\"side\": \"enemy\"") != NULL && strstr((char *)o.cameras, "\"cameraCount\": 4") != NULL);
    CHECK(strstr((char *)o.cameras, "{\"pos\": [9, 8, 7], \"ref\": [6, 5, 4], \"proj\": 800}") != NULL && strstr((char *)o.cameras, "\"proj\": -77}") != NULL);
    modelExportFree(&o);
    CHECK(modelExportBuild(&io, 999, MODEL_EXPORT_UNIT_SCALE, &o, err, sizeof err) != 0 && strstr(err, "no fighter") != NULL);
    /* export, then bake the exported source back: the same bones and polygons (the scale is undone by model.json) */
    snprintf(dir, sizeof dir, "%s/data", gRoot);
    modelExportSetup(dir, &io);
    sh("mkdir -p '%s/data/models'", gRoot); /* the folder of before A8.3 */
    logBegin();
    CHECK(modelExportRequest("100, 101, 7, nonsense") == 2);
    log = logEnd();
    CHECK(strstr(log, "models/ is the old layout of the models and is not read any more") != NULL);
    CHECK(modelExportActive());
    while (modelExportPump(1000)) {}
    {
        size_t ml = 0;
        char mp[900];
        unsigned char *mf;
        snprintf(mp, sizeof mp, "%s/data/digimon/manifest.json", gRoot);
        mf = slurp(mp, &ml);
        CHECK(mf != NULL && strstr((char *)mf, "\"d100\": \"dw3:digimon/100\"") != NULL && strstr((char *)mf, "\"d101\": \"dw3:digimon/101\"") != NULL);
        free(mf);
        snprintf(mp, sizeof mp, "%s/data/models/100", gRoot);
        CHECK(access(mp, F_OK) != 0);
    }
    modelExportCounts(&d1, &f1, &f2);
    CHECK(d1 == 2 && f1 == 0 && f2 == 2 && strstr(modelExportStatus(), "Done (2)") != NULL);
    snprintf(dir, sizeof dir, "%s/data/digimon/d100/model", gRoot);
    {
        ModelBaked b2;
        CHECK(modelBake(dir, "model.json", NULL, NULL, NULL, &b2, err, sizeof err) == 0);
        if (b2.blob != NULL) {
            CHECK(b2.bones == b.bones);
            CHECK(b2.polys > 0);
            modelBakedFree(&b2);
        } else printf("modeltest: re-bake failed: %s\n", err);
    }
    if (xparity != NULL) {
        sh("rm -rf '%s'", xparity);
        sh("mkdir -p '%s'", xparity);
        snprintf(path, sizeof path, "cp -r '%s' '%%s/blobs'", gBlobDir);
        sh(path, xparity);
        snprintf(path, sizeof path, "cp -r '%s/data/digimon' '%%s/c'", gRoot);
        sh(path, xparity);
    }
    /* idempotent: a fighter written by this exporter version with its four files in place is skipped without building it */
    CHECK(modelExportRequest("100, 101") == 2);
    while (modelExportPump(1000)) {}
    modelExportCounts(&d1, &f1, &f2);
    CHECK(d1 == 2 && f1 == 0 && modelExportBuilt() == 0);
    snprintf(path, sizeof path, "%s/data/digimon/d101/model/model.png", gRoot);
    CHECK(remove(path) == 0);
    CHECK(modelExportRequest("100, 101") == 2);
    while (modelExportPump(1000)) {}
    CHECK(modelExportBuilt() == 1 && access(path, F_OK) == 0);
    CHECK(modelExportRequestEx("100, 101", 1) == 2);
    while (modelExportPump(1000)) {}
    CHECK(modelExportBuilt() == 2);
    CHECK(modelExportRun("100, 101") == 2 && modelExportBuilt() == 0); /* the settings.ini key: synchronous, all up to date */
    /* a manifest from before the version existed: rebuilt once, then skipped again */
    snprintf(path, sizeof path, "%s/data/digimon/manifest.json", gRoot);
    sh("sed -i 's#\"\\(d10[01]\\)\": [0-9][0-9]*#\"\\1\": 0#g' '%s'", path);
    snprintf(dir, sizeof dir, "%s/data", gRoot);
    modelExportSetup(dir, &io);
    CHECK(modelExportRequest("100, 101") == 2);
    while (modelExportPump(1000)) {}
    CHECK(modelExportBuilt() == 2);
    CHECK(modelExportRequest("100, 101") == 2);
    while (modelExportPump(1000)) {}
    CHECK(modelExportBuilt() == 0);
    /* the manifest rule: an edited file stays and the fresh one goes beside it as .new; an unedited one is replaced silently */
    snprintf(path, sizeof path, "%s/data/digimon/d100/model/model.json", gRoot);
    edited = slurp(path, &len);
    spits(path, "{\"edited\": true}\n");
    snprintf(path, sizeof path, "%s/data/digimon/d100/model/model.bin", gRoot);
    spits(path, "junk");
    CHECK(modelExportRequestEx("100", 1) == 1);
    logBegin();
    while (modelExportPump(1000)) {}
    log = logEnd();
    CHECK(strstr(log, "model.json was edited, kept") != NULL);
    snprintf(path, sizeof path, "%s/data/digimon/d100/model/model.json.new", gRoot);
    {
        size_t l2 = 0;
        unsigned char *nw = slurp(path, &l2);
        CHECK(nw != NULL && edited != NULL && l2 == len && memcmp(nw, edited, len) == 0);
        free(nw);
    }
    snprintf(path, sizeof path, "%s/data/digimon/d100/model/model.json", gRoot);
    {
        size_t l2 = 0;
        unsigned char *kept = slurp(path, &l2);
        CHECK(kept != NULL && strstr((char *)kept, "\"edited\"") != NULL);
        free(kept);
    }
    snprintf(path, sizeof path, "%s/data/digimon/d100/model/model.bin", gRoot);
    {
        size_t l2 = 0;
        unsigned char *bin = slurp(path, &l2);
        /* "junk" was not in the manifest, so it counts as the user's too: kept, with a .new */
        CHECK(bin != NULL && l2 == 4);
        free(bin);
    }
    free(edited);
    snprintf(path, sizeof path, "%s/data/digimon/manifest.json", gRoot);
    CHECK(access(path, F_OK) == 0);
    /* the menu's job on a worker thread: same files and bytes as the synchronous job, a second request while it runs is refused,
       and quitting in the middle stops it cleanly */
    snprintf(dir, sizeof dir, "%s/data2", gRoot);
    modelExportSetup(dir, &io);
    CHECK(modelExportStart("100, 101", 1) == 2);
    CHECK(modelExportActive());
    CHECK(modelExportStart("100", 1) == -1 && modelExportRequestEx("100", 1) == -1 && modelExportOne(100) == -1);
    {
        int spins = 0;
        while (modelExportPump(1)) {
            SDL_Delay(1);
            CHECK(++spins < 20000);
        }
    }
    modelExportCounts(&d1, &f1, &f2);
    CHECK(!modelExportActive() && d1 == 2 && f1 == 0 && f2 == 2 && strstr(modelExportStatus(), "Done (2)") != NULL);
    for (i = 0; i < 8; i++) {
        static const char *const names[4] = {"model.gltf", "model.bin", "model.png", "model.json"};
        char a[1000], b2[1000];
        size_t la = 0, lb = 0;
        unsigned char *ba, *bb;
        if (i < 4 && (i % 4 == 1 || i % 4 == 3)) continue; /* fighter 100's .bin and .json were edited by the rule test above */
        snprintf(a, sizeof a, "%s/data/digimon/d%d/model/%s", gRoot, 100 + i / 4, names[i % 4]);
        snprintf(b2, sizeof b2, "%s/data2/digimon/d%d/model/%s", gRoot, 100 + i / 4, names[i % 4]);
        ba = slurp(a, &la);
        bb = slurp(b2, &lb);
        CHECK(ba != NULL && bb != NULL && la == lb && memcmp(ba, bb, la) == 0);
        free(ba);
        free(bb);
    }
    snprintf(path, sizeof path, "%s/data2/digimon/manifest.json", gRoot);
    CHECK(access(path, F_OK) == 0);
    CHECK(modelExportStart("100", 1) == 1); /* a finished job is reaped by the next request */
    modelExportShutdown();
    CHECK(!modelExportActive());
    modelExportShutdown();
    modelExportSetup("", NULL);
    CHECK(modelExportRequest("all") == -1);
    for (i = 0; i < 0; i++) {}
    modelBakedFree(&b);
}

/* modeltest --export <blob folder of <n>.bin> <fighter> <out folder> [--time]: the exporter on a disc's files dumped by the tool */
static int exportCli(int argc, char **argv) {
    ModelExportIo io;
    ModelExportOut o;
    char err[320], path[1100];
    double t0 = nowMs();
    snprintf(gBlobDir, sizeof gBlobDir, "%s", argv[2]);
    io.file = dirFile;
    io.ud = NULL;
    if (modelExportBuild(&io, atoi(argv[3]), MODEL_EXPORT_UNIT_SCALE, &o, err, sizeof err) != 0) {
        fprintf(stderr, "not exported: %s\n", err);
        return 1;
    }
    if (argc >= 6) printf("exported in %.1f ms: %d bones, %d triangles, %d animations\n", nowMs() - t0, o.bones, o.tris, o.anims);
    sh("mkdir -p '%s'", argv[4]);
    snprintf(path, sizeof path, "%s/model.gltf", argv[4]); spit(path, o.gltf, o.gltfLen);
    snprintf(path, sizeof path, "%s/model.bin", argv[4]); spit(path, o.bin, o.binLen);
    snprintf(path, sizeof path, "%s/model.png", argv[4]); spit(path, o.png, o.pngLen);
    snprintf(path, sizeof path, "%s/model.json", argv[4]); spit(path, o.json, o.jsonLen);
    modelExportFree(&o);
    return 0;
}

/* ---- "from": a model.json that starts from an original fighter (model-polish P3) ---- */

static int gOrigCalls;

static int origBuild(void *ud, int fighterId, ModelExportOut *out, char *err, size_t errCap) {
    ModelExportIo io;
    (void)ud;
    gOrigCalls++;
    io.file = dirFile;
    io.ud = NULL;
    return modelExportBuild(&io, fighterId, MODEL_EXPORT_UNIT_SCALE, out, err, errCap);
}

static void putFile(const char *dir, const char *name, const void *data, size_t len) {
    char path[1000];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    spit(path, data, len);
}

static void putJson(const char *dir, const char *text) { putFile(dir, "model.json", text, strlen(text)); }

static int bakeWith(const char *dir, const ModelOriginals *orig, const ModelCacheHooks *h, ModelBaked *b, char *err, size_t cap) {
    return modelBakeFrom(dir, "model.json", NULL, NULL, h, orig, b, err, cap);
}

static int sameBlob(const ModelBaked *a, const ModelBaked *b) {
    return a->blob != NULL && b->blob != NULL && a->len == b->len && memcmp(a->blob, b->blob, a->len) == 0;
}

static void testFrom(const char *robot) {
    ModelOriginals orig = {origBuild, NULL};
    ModelCacheHooks h = {memGet, memPut, NULL};
    ModelExportOut o;
    ModelBaked full, only, own, ownFull, yaw, yawFull, mot, other, hit;
    ModelSrcInfo info;
    char root[900], dFull[900], dOnly[900], dOwn[900], dOwnFull[900], dTmp[900], path[1000], err[320];
    unsigned char *png;
    size_t pngLen = 0;

    snprintf(root, sizeof root, "%s/from", gRoot);
    snprintf(dFull, sizeof dFull, "%s/full", root);
    snprintf(dOnly, sizeof dOnly, "%s/only", root);
    snprintf(dOwn, sizeof dOwn, "%s/own", root);
    snprintf(dOwnFull, sizeof dOwnFull, "%s/ownfull", root);
    snprintf(dTmp, sizeof dTmp, "%s/tmp", root);
    sh("mkdir -p '%s'", dFull);
    sh("mkdir -p '%s'", dOnly);
    sh("mkdir -p '%s'", dOwn);
    sh("mkdir -p '%s'", dOwnFull);
    sh("mkdir -p '%s'", dTmp);
    /* the exported folder in full, and a folder with only model.json that names it */
    CHECK(origBuild(NULL, 100, &o, err, sizeof err) == 0);
    putFile(dFull, "model.gltf", o.gltf, o.gltfLen);
    putFile(dFull, "model.bin", o.bin, o.binLen);
    putFile(dFull, "model.png", o.png, o.pngLen);
    putFile(dFull, "model.json", o.json, o.jsonLen);
    modelExportFree(&o);
    putJson(dOnly, "{\"from\": \"dw3:model/100\"}\n");
    CHECK(modelBake(dFull, "model.json", NULL, NULL, NULL, &full, err, sizeof err) == 0);
    gOrigCalls = 0;
    CHECK(bakeWith(dOnly, &orig, NULL, &only, err, sizeof err) == 0 && gOrigCalls == 1);
    CHECK(sameBlob(&full, &only));
    /* the model.png of the mod wins (the robot's PNG is another picture; the glTF still names model.png) */
    snprintf(path, sizeof path, "%s/m.png", robot);
    png = slurp(path, &pngLen);
    CHECK(png != NULL);
    putJson(dOwn, "{\"from\": \"dw3:model/100\"}\n");
    putFile(dOwn, "model.png", png, pngLen);
    {
        char cmd[2000];
        snprintf(cmd, sizeof cmd, "cp '%s'/* '%s'/", dFull, dOwnFull);
        if (system(cmd)) {}
    }
    putFile(dOwnFull, "model.png", png, pngLen);
    free(png);
    CHECK(bakeWith(dOwn, &orig, NULL, &own, err, sizeof err) == 0);
    CHECK(modelBake(dOwnFull, "model.json", NULL, NULL, NULL, &ownFull, err, sizeof err) == 0);
    CHECK(sameBlob(&own, &ownFull) && !sameBlob(&own, &only));
    /* the keys of the mod's model.json win over the original's */
    putJson(dTmp, "{\"from\": \"dw3:model/100\", \"yaw\": 90}\n");
    CHECK(bakeWith(dTmp, &orig, NULL, &yaw, err, sizeof err) == 0 && !sameBlob(&yaw, &only));
    snprintf(path, sizeof path, "%s/yawfull", root);
    {
        char cmd[2000];
        snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s'", path, path);
        if (system(cmd)) {}
        snprintf(cmd, sizeof cmd, "cp '%s'/* '%s'/ && sed -i 's#\"scale\": 1000,#\"scale\": 1000,\\n  \"yaw\": 90,#' '%s/model.json'", dFull, path, path);
        if (system(cmd)) {}
    }
    CHECK(modelBake(path, "model.json", NULL, NULL, NULL, &yawFull, err, sizeof err) == 0 && sameBlob(&yaw, &yawFull));
    /* info and template/effects: the mod's keys over the original's, the rest from the original (shallow: "info" is replaced whole) */
    putJson(dTmp, "{\"from\": \"dw3:model/100\", \"template\": \"dw3:digimon/4\", \"info\": {\"distance\": -777}}\n");
    CHECK(modelSourceInfoFrom(dTmp, "model.json", &orig, &info, err, sizeof err) == 0);
    CHECK(info.templateId == 4 && info.effectsId == 100 && info.distance == -777 && info.height == INT_MIN);
    putJson(dTmp, "{\"from\": \"dw3:model/100\"}\n");
    CHECK(modelSourceInfoFrom(dTmp, "model.json", &orig, &info, err, sizeof err) == 0);
    CHECK(info.templateId == 100 && info.effectsId == 100 && info.distance == -1500);
    /* "motions" merges per slot: a slot set to what the original has changes nothing, the others stay */
    putJson(dTmp, "{\"from\": \"dw3:model/100\", \"motions\": {\"0\": \"motion_00\"}}\n");
    CHECK(bakeWith(dTmp, &orig, NULL, &mot, err, sizeof err) == 0 && sameBlob(&mot, &only));
    /* bad "from": a reason each; and no reader for the originals */
    putJson(dTmp, "{\"from\": \"dw3:model/999\"}\n");
    CHECK(bakeWith(dTmp, &orig, NULL, &other, err, sizeof err) != 0 && strstr(err, "no fighter") != NULL);
    putJson(dTmp, "{\"from\": \"dw3:digimon/100\"}\n");
    CHECK(bakeWith(dTmp, &orig, NULL, &other, err, sizeof err) != 0 && strstr(err, "dw3:model/") != NULL);
    putJson(dTmp, "{\"from\": \"dw3:model/x\"}\n");
    CHECK(bakeWith(dTmp, &orig, NULL, &other, err, sizeof err) != 0 && strstr(err, "dw3:model/") != NULL);
    putJson(dTmp, "{\"from\": 100}\n");
    CHECK(bakeWith(dTmp, &orig, NULL, &other, err, sizeof err) != 0 && strstr(err, "\"from\"") != NULL);
    CHECK(bakeWith(dOnly, NULL, NULL, &other, err, sizeof err) != 0 && strstr(err, "disc") != NULL);
    CHECK(modelBake(dOnly, "model.json", NULL, NULL, NULL, &other, err, sizeof err) != 0 && strstr(err, "disc") != NULL);
    /* the cache: the key follows the original's id and the mod's files, and a hit does not build the export */
    memset(&gMem, 0, sizeof gMem);
    gOrigCalls = 0;
    CHECK(bakeWith(dOnly, &orig, &h, &only, err, sizeof err) == 0 && !only.cached && gMem.puts == 1 && gOrigCalls == 1);
    CHECK(bakeWith(dOnly, &orig, &h, &hit, err, sizeof err) == 0 && hit.cached && gOrigCalls == 1 && hit.key == only.key && sameBlob(&hit, &full));
    modelBakedFree(&hit);
    putJson(dTmp, "{\"from\": \"dw3:model/101\"}\n");
    CHECK(bakeWith(dTmp, &orig, &h, &other, err, sizeof err) == 0 && other.key != only.key);
    modelBakedFree(&other);
    CHECK(bakeWith(dOwn, &orig, &h, &other, err, sizeof err) == 0 && other.key != only.key && !other.cached);
    modelBakedFree(&other);
    gOrigCalls = 0;
    CHECK(bakeWith(dOwn, &orig, &h, &other, err, sizeof err) == 0 && other.cached && gOrigCalls == 0);
    modelBakedFree(&other);
    /* the registry: "rt:kot" is a folder with only model.json; rejected with a reason without originals, baked with them */
    {
        char user[900], mods[900], dir[900], *log;
        int f;
        snprintf(user, sizeof user, "%s/ruser", root);
        snprintf(mods, sizeof mods, "%s/rmods", root);
        sh("mkdir -p '%s/cache'", user);
        setenv("DW3_USER_DIR", user, 1);
        unsetenv("DW3_CACHE_DIR");
        portPathsReset();
        snprintf(dir, sizeof dir, "%s/rt", mods);
        sh("mkdir -p '%s/digimon/kot/model'", dir);
        snprintf(path, sizeof path, "%s/mod.json", dir);
        spits(path, "{\"format\":\"mod-v1\",\"name\":\"rt\",\"version\":\"1.0\",\"kind\":\"content\"}");
        snprintf(dir, sizeof dir, "%s/rt/digimon/kot/model", mods);
        putJson(dir, "{\"from\": \"dw3:model/100\", \"template\": \"dw3:digimon/4\"}\n");
        modsInit(mods, NULL);
        pfsInit(NULL, 100);
        pfsClearVirtualFiles();
        modelsReset();
        modelsSetOriginals(NULL);
        logBegin();
        f = modelsFile("rt:kot");
        log = logEnd();
        CHECK(f == -1 && strstr(log, "[models] rt:kot rejected: \"from\": the original models need the disc") != NULL);
        modelsSetOriginals(&orig);
        modelsReset();
        gOrigCalls = 0;
        CHECK(modelsInfo("rt:kot", &info) && info.templateId == 4 && info.effectsId == 100 && info.distance == -1500);
        f = modelsFile("rt:kot");
        CHECK(f >= 100 && gOrigCalls == 2); /* the info and the first bake each build it once; a later start finds the blob in the cache */
        pfsClearVirtualFiles();
        modelsReset();
        gOrigCalls = 0;
        logBegin();
        f = modelsFile("rt:kot");
        log = logEnd();
        CHECK(f >= 100 && gOrigCalls == 0 && strstr(log, "from the cache") != NULL);
        pfsClearVirtualFiles();
        modelsReset();
        modelsSetOriginals(NULL);
        unsetenv("DW3_USER_DIR");
        portPathsReset();
    }
    modelBakedFree(&full);
    modelBakedFree(&only);
    modelBakedFree(&own);
    modelBakedFree(&ownFull);
    modelBakedFree(&yaw);
    modelBakedFree(&yawFull);
    modelBakedFree(&mot);
}


/* ---- W37g: a texture archive of two pages and a polygon's page and blend, on a hand-made archive (no game data) ---- */
static void put16(uint8_t *b, size_t at, int v) {
    b[at] = (uint8_t)v;
    b[at + 1] = (uint8_t)(v >> 8);
}

static void put32le(uint8_t *b, size_t at, unsigned v) {
    put16(b, at, (int)(v & 0xFFFF));
    put16(b, at + 2, (int)(v >> 16));
}

static unsigned get32le(const uint8_t *b) { return (unsigned)b[0] | (unsigned)b[1] << 8 | (unsigned)b[2] << 16 | (unsigned)b[3] << 24; }

/* an "RLEN" coded TIM entry at b+at (16 bit image, w x h halfwords from `px`): returns its length */
static size_t putTim(uint8_t *b, size_t at, int w, int h, const uint16_t *px) {
    const size_t n = 20 + 2 * (size_t)w * (size_t)h;
    size_t o = at + 8, i;
    uint8_t *raw = (uint8_t *)calloc(1, n);
    put32le(raw, 0, 0x10);
    put32le(raw, 4, 2);
    put16(raw, 16, w);
    put16(raw, 18, h);
    for (i = 0; i < (size_t)w * (size_t)h; i++) put16(raw, 20 + 2 * i, px[i]);
    memcpy(b + at, "RLEN", 4);
    put32le(b, at + 4, (unsigned)n);
    for (i = 0; i < n;) {
        const size_t c = n - i > 127 ? 127 : n - i;
        b[o++] = (uint8_t)c;
        memcpy(b + o, raw + i, c);
        o += c;
        i += c;
    }
    b[o++] = 0;
    free(raw);
    return o - at;
}

static void testPages(void) {
    static uint8_t blob[8192];
    static uint16_t p0[64 * 16], p1[64 * 16];
    uint8_t *m;
    size_t at = 0, tex, len;
    ModelView mv;
    static uint8_t rgba[MV_TEX * MV_TEX * 4 * MV_PAGES];
    char err[320];
    int i;

    /* the archive: entry 1 the model, 2 the bone's mesh, 3 its keys, 4 its texture archive */
    put32le(blob, 4, 0x40);  /* model entry */
    put32le(blob, 8, 0x60);  /* mesh archive */
    put32le(blob, 12, 0x100); /* keys archive */
    put32le(blob, 16, 0x180); /* texture archive */
    put32le(blob, 0x40, 4);   /* the texture entry */
    put32le(blob, 0x44, 1);   /* one bone besides the root */
    put32le(blob, 0x48, 0);   /* its parent */
    put32le(blob, 0x4C, 2);   /* its mesh entry */
    put32le(blob, 0x50, 3);   /* its keys entry */
    m = blob + 0x60;          /* the mesh: vertices, normals, commands (offsets from the mesh archive) */
    put32le(m, 0, 0x10);
    put32le(m, 4, 0x30);
    put32le(m, 8, 0x40);
    put16(m, 0x10, 3);
    put16(m + 0x10 + 6, 0, 0), put16(m + 0x10 + 6, 2, 0), put16(m + 0x10 + 6, 4, 0);
    put16(m + 0x10 + 6, 6, 100), put16(m + 0x10 + 6, 8, 0), put16(m + 0x10 + 6, 10, 0);
    put16(m + 0x10 + 6, 12, 0), put16(m + 0x10 + 6, 14, 100), put16(m + 0x10 + 6, 16, 0);
    put16(m + 0x30, 0, 0);
    {
        /* 0x80 triangles, 0x91 textured, 0x01 texture: u 0, page 0, v 0, CLUT (0, 8), 4 bit; one polygon; then 0xE2 (blend mode 2 + ... as 0xE2 = abr 2), page 1, CLUT (64, 8) and a second */
        const uint8_t cmds[] = {0x80, 0x91, 0x01, 0, 0, 0, 0, 8, 0, 0x00, 0, 1, 2, 0, 0, 5, 0, 0, 5, 0xE2, 0x01, 0, 1, 0, 64, 8, 0, 0x00, 0, 1, 2, 0, 0, 5, 0, 0, 5, 0xFF};
        memcpy(m + 0x40, cmds, sizeof cmds);
    }
    m = blob + 0x100; /* the keys: three lists of one key each */
    put32le(m, 0, 16), put32le(m, 4, 24), put32le(m, 8, 32), put32le(m, 12, 40);
    put16(m + 16, 6, 0), put16(m + 24, 6, 0), put16(m + 32, 6, 0);
    /* the texture archive: two pages (a table of the two offsets and the 0 that ends it), each a TIM with its CLUT at row 8 */
    for (i = 0; i < 64 * 16; i++) p0[i] = p1[i] = 0;
    p0[0] = 0x0001;                   /* page 0's texel (0, 0) is colour 1 */
    p1[0] = 0x0002;                   /* page 1's texel (0, 0) is colour 2 */
    p0[8 * 64 + 1] = 0x001F;          /* CLUT (0, 8) colour 1: red */
    p1[8 * 64 + 2] = 0x03E0;          /* CLUT (64, 8) colour 2 in page 1: green */
    tex = 0x180;
    put32le(blob, tex, 12); /* the table's first offset is its size: two pages and the 0 that ends it */
    at = 12;
    put32le(blob, tex + 4, (unsigned)at + (unsigned)putTim(blob, tex + at, 64, 16, p0));
    at = get32le(blob + tex + 4);
    at += putTim(blob, tex + at, 64, 16, p1);
    put32le(blob, tex + 8, 0);
    len = tex + at;

    CHECK(modelViewParseAt(blob, len, 1, 0, &mv, err, sizeof err) == 0);
    if (mv.nbones == 2) {
        const MvBone *b = &mv.bones[1];
        CHECK(mv.npages == 2 && mv.hasTexture);
        CHECK(b->np == 2);
        CHECK(b->p[0].page == 0 && b->p[0].abr == 0 && b->p[0].textured == 1);
        CHECK(b->p[1].page == 1 && b->p[1].abr == 2 && b->p[1].clutX == 64 && b->p[1].clutY == 8);
        memset(rgba, 0, sizeof rgba);
        modelViewTexture(&mv, rgba);
        /* the picture is two pages wide: page 0's texel is red, page 1's green (its CLUT lies in the second page) */
        CHECK(rgba[0] == 255 && rgba[1] == 0 && rgba[3] == 255);
        CHECK(rgba[MV_TEX * 4 + 0] == 0 && rgba[MV_TEX * 4 + 1] == 255 && rgba[MV_TEX * 4 + 3] == 255);
    } else {
        CHECK(0);
    }
    modelViewFree(&mv);
}

/* ---- the viewer's reader (model_view.h): what the baker wrote reads back as the same bones, polygons, motions and texture ---- */
static void testView(const char *robot) {
    ModelBaked b;
    ModelView mv;
    char err[320], big[900];
    double R[64][9], T[64][3];
    uint8_t vis[64];
    int frames[4000], loopFrom = 0, n, i, k, polys = 0, opaque = 0;
    static uint8_t rgba[MV_TEX * MV_TEX * 4];
    uint8_t *copy;

    CHECK(modelBake(robot, "model.json", NULL, NULL, NULL, &b, err, sizeof err) == 0);
    CHECK(modelViewParse(b.blob, b.len, &mv, err, sizeof err) == 0);
    CHECK(mv.nbones == b.bones && mv.nbones > 1 && mv.nbones <= 64);
    for (i = 1; i < mv.nbones; i++) polys += mv.bones[i].np;
    CHECK(polys == b.polys);
    CHECK(mv.bones[0].parent == -1 && mv.bones[1].parent == 0);
    for (i = 1; i < mv.nbones; i++) {
        const MvBone *bn = &mv.bones[i];
        CHECK(bn->parent < i);
        CHECK(bn->nk[0] >= 1 && bn->nk[1] >= 1 && bn->nk[2] >= 1);
        CHECK(bn->k[0][bn->nk[0] - 1].f == 30000);
        for (k = 0; k < bn->np; k++) {
            CHECK(bn->p[k].idx[0] < bn->nv && bn->p[k].idx[1] < bn->nv && bn->p[k].idx[2] < bn->nv);
            CHECK(bn->p[k].nrm[0] < bn->nn);
        }
    }
    CHECK(mv.nsteps[0] > 0 && mv.nsteps[1] > 0 && mv.nsteps[5] > 0); /* "fill" gives every unmapped slot the idle */
    n = modelViewMotion(&mv, 0, frames, 4000, &loopFrom);
    CHECK(n > 1 && loopFrom >= 0 && loopFrom < n);
    CHECK(modelViewMotion(&mv, 61, frames, 4000, &loopFrom) == 0 || mv.nsteps[61] > 0);
    modelViewPose(&mv, frames[0], R, T, vis);
    {
        double top = 0, bottom = 0;
        int seen = 0;
        for (i = 1; i < mv.nbones; i++) {
            const MvBone *bn = &mv.bones[i];
            for (k = 0; k < bn->nv; k++) {
                double y = R[i][3] * bn->v[k][0] + R[i][4] * bn->v[k][1] + R[i][5] * bn->v[k][2] + T[i][1];
                if (!seen || y < top) top = y;
                if (!seen || y > bottom) bottom = y;
                seen = 1;
            }
        }
        CHECK(seen && bottom - top > 1000 && bottom - top < 4000); /* fitHeight 1800 (game y points down) */
    }
    CHECK(mv.hasTexture);
    modelViewTexture(&mv, rgba);
    for (i = 0; i < MV_TEX * MV_TEX; i++) opaque += rgba[i * 4 + 3] == 255;
    CHECK(opaque > 100);
    modelViewFree(&mv);
    /* a truncated or damaged blob is an error, never a crash */
    copy = (uint8_t *)malloc(b.len);
    for (n = 0; n < 300; n++) {
        size_t cut = (size_t)rand() % b.len;
        memcpy(copy, b.blob, b.len);
        if (n % 2) copy[(size_t)rand() % b.len] ^= (uint8_t)(1 + rand() % 255);
        if (modelViewParse(copy, n % 2 ? b.len : cut, &mv, err, sizeof err) == 0) {
            modelViewPose(&mv, 10, R, T, vis);
            modelViewTexture(&mv, rgba);
            modelViewMotion(&mv, 0, frames, 4000, &loopFrom);
            modelViewFree(&mv);
        }
    }
    CHECK(modelViewParse(b.blob, 5, &mv, err, sizeof err) != 0 && strlen(err) > 3);
    (void)big;
    free(copy);
    modelBakedFree(&b);
}

/* ---- modelsBakeSource: what the Studio's Save shows (the registry's own bake, no cache, its lines collected) ---- */
static int gLines, gWarnings;
static char gLine0[300];
static void collectLog(void *ud, int warning, const char *msg) {
    (void)ud;
    if (gLines++ == 0) snprintf(gLine0, sizeof gLine0, "%s", msg);
    gWarnings += warning;
}

static void testBakeSource(const char *robot) {
    ModelBaked b;
    char err[320], dir[900];
    gLines = gWarnings = 0;
    gLine0[0] = 0;
    CHECK(modelsBakeSource(robot, collectLog, NULL, &b, err, sizeof err) == 0);
    CHECK(b.bones > 1 && b.polys > 0 && !b.cached);
    CHECK(gLines > 0 && gLine0[0] != 0);
    modelBakedFree(&b);
    snprintf(dir, sizeof dir, "%s/bs", gRoot);
    sh("mkdir -p '%s'", dir);
    snprintf(dir, sizeof dir, "%s/bs/model.json", gRoot);
    spits(dir, "{\"format\":\"model-src-v1\",\"from\":\"dw3:model/383\"}");
    snprintf(dir, sizeof dir, "%s/bs", gRoot);
    modelsSetOriginals(NULL);
    CHECK(modelsBakeSource(dir, collectLog, NULL, &b, err, sizeof err) != 0);
    CHECK(strstr(err, "need the disc") != NULL);
    snprintf(dir, sizeof dir, "%s/nothing-here", gRoot);
    CHECK(modelsBakeSource(dir, collectLog, NULL, &b, err, sizeof err) != 0 && err[0] != 0);
}


/* ---- the game's blends and its battle camera (model_view.h): a synthetic two-bone model, the numbers worked out by hand from model_mesh.c and GsSetRefView2 ---- */
static MvKey gPosKeys[5] = {{0, 0, 0, 0}, {100, 0, 0, 1}, {400, 0, 0, 10}, {800, 0, 0, 11}, {800, 0, 0, 30000}};
static MvKey gRotKeys[1] = {{0, 0, 0, 30000}};
static MvKey gSclKeys[3] = {{4096, 4096, 4096, 0}, {0, 0, 0, 10}, {0, 0, 0, 30000}};
static MvBone gBones[2];
static MvStep gSteps0[4] = {{0, 2, 0, 1}, {1, 3, 5, 0}, {2, 2, 10, 11}, {3, 0, -32768, 0}};
static MvStep gSteps1[3] = {{0, 2, 10, 0}, {1, 2, 11, 12}, {2, 0, -32768, 0}};
static MvStep gSteps2[3] = {{0, 2, 0, 1}, {1, 1, 5, 0}, {2, 0, -1, 0}};

static double blendX(const ModelView *mv, const MvTick *t, int n, int i, uint8_t *visOut) {
    double R[2][9], T[2][3];
    uint8_t vis[2];
    modelViewPoseTick(mv, t, n, i, R, T, vis);
    if (visOut != NULL) *visOut = vis[1];
    return T[1][0];
}

static void testBlendAndCamera(void) {
    ModelView mv;
    MvTick t[40];
    int n, loop = -2;
    uint8_t vis = 9;
    double x, y, z, pos[3], rot[9], tr[3], p[3];
    int yaw;
    MvCamRow row = {{100, 200, 300}, {10, 20, 30}, 500};
    MvView v;

    memset(&mv, 0, sizeof mv);
    memset(gBones, 0, sizeof gBones);
    gBones[0].parent = -1;
    gBones[1].parent = 0;
    gBones[1].nk[0] = 5; gBones[1].k[0] = gPosKeys;
    gBones[1].nk[1] = 1; gBones[1].k[1] = gRotKeys;
    gBones[1].nk[2] = 3; gBones[1].k[2] = gSclKeys;
    mv.nbones = 2;
    mv.bones = gBones;
    mv.nsteps[0] = 4; mv.steps[0] = gSteps0;
    mv.nsteps[1] = 3; mv.steps[1] = gSteps1;
    mv.nsteps[2] = 3; mv.steps[2] = gSteps2;

    /* slot 0: two plain ticks, a 3 tick blend from the previous step's endFrame (1: x 100) toward the key at the next step's frame (10: x 400), two plain ticks */
    n = modelViewTicks(&mv, 0, t, 40, &loop);
    CHECK(n == 7 && loop == 0);
    CHECK(t[1].weight == -1 && t[2].weight == 1024 && t[3].weight == 2048 && t[4].weight == 3072 && t[5].weight == -1);
    CHECK(t[2].frame == 10 && t[2].from == 1 && t[2].start == 2 && t[4].start == 2);
    CHECK(blendX(&mv, t, n, 0, NULL) == 0 && blendX(&mv, t, n, 1, NULL) == 100);
    CHECK(blendX(&mv, t, n, 2, NULL) == 175); /* 100 + (300 * 1024 >> 12) */
    CHECK(blendX(&mv, t, n, 3, NULL) == 250);
    CHECK(blendX(&mv, t, n, 4, NULL) == 325);
    CHECK(blendX(&mv, t, n, 5, NULL) == 400 && blendX(&mv, t, n, 6, NULL) == 800);
    /* a bone scaled to zero at the target is not scaled in between: the game copies the key when either scale has a zero (model_mesh.c:75) */
    blendX(&mv, t, n, 2, &vis);
    CHECK(vis == 0);
    blendX(&mv, t, n, 1, &vis);
    CHECK(vis == 1);

    /* slot 1: a blend with nothing before it (the game's 0xFFFF) starts from the rest pose; every tick of the run starts from that same pose */
    n = modelViewTicks(&mv, 1, t, 40, &loop);
    CHECK(n == 4 && t[0].weight == 1365 && t[1].weight == 2730 && t[0].from == -1 && t[1].start == 0 && t[0].frame == 11);
    CHECK(blendX(&mv, t, n, 0, NULL) == 266); /* 800 * 1365 >> 12 */
    CHECK(blendX(&mv, t, n, 1, NULL) == 533); /* 800 * 2730 >> 12, from the same start, not from the previous tick's pose */
    CHECK(blendX(&mv, t, n, 2, NULL) == 800 && blendX(&mv, t, n, 3, NULL) == 800); /* then frames 11 and 12 */

    /* slot 2: a step followed by -1 blends into the idle's first frame (slot 0, step 0: frame 0, x 0) */
    n = modelViewTicks(&mv, 2, t, 40, &loop);
    CHECK(n == 3 && loop == -1 && t[2].weight == 2048 && t[2].frame == 0 && t[2].from == 1);
    CHECK(blendX(&mv, t, n, 2, NULL) == 50); /* 100 + (-100 * 2048 >> 12) */

    /* the camera: FIGHTSTG_getFighterView's row, FIGHTSTG_faceModel's place */
    modelViewFromRow(&row, &v);
    CHECK(v.eye[0] == 100 && v.eye[1] == -200 && v.eye[2] == -300 && v.at[0] == 10 && v.at[1] == -20 && v.at[2] == -30 && v.proj == 500);
    modelViewPlace(1, 384, 64, pos, &yaw);
    CHECK(pos[0] == 0 && pos[1] == -64 && pos[2] == -(0x1400 + 384) && yaw == 0x800);
    modelViewPlace(0, 384, 64, pos, &yaw);
    CHECK(pos[0] == 0 && pos[1] == -64 && pos[2] == 0x1400 + 384 && yaw == 0);
    /* straight ahead: x * h / z */
    v.eye[0] = 0; v.eye[1] = 0; v.eye[2] = -1000; v.at[0] = v.at[1] = v.at[2] = 0; v.proj = 500; v.roll = 0;
    p[0] = 100; p[1] = 50; p[2] = 0;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == 0 && fabs(x - 50) < 1e-6 && fabs(y - 25) < 1e-6 && fabs(z - 1000) < 1e-6);
    /* W37e: the roll (GsRVIEW2.rz in degrees: GsSetRefView2 rotates the view by -rz about its axis) turns the picture: a roll of 90 takes (50, 25) to (25, -50) */
    v.roll = 90;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == 0 && fabs(x - 25) < 1e-6 && fabs(y + 50) < 1e-6 && fabs(z - 1000) < 1e-6);
    v.roll = 0;
    /* from the side (+x looking at the origin): a point on +z is to the right */
    v.eye[0] = 1000; v.eye[2] = 0;
    p[0] = 0; p[1] = 0; p[2] = 100;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == 0 && fabs(x - 50) < 1e-6 && fabs(y) < 1e-6 && fabs(z - 1000) < 1e-6);
    /* from above (y points down, so above is -y) looking down at the origin: the far side of the origin is higher on the screen */
    v.eye[0] = 0; v.eye[1] = -1000; v.eye[2] = -1000;
    p[0] = 0; p[1] = 0; p[2] = 1000;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == 0 && fabs(x) < 1e-6 && fabs(y + 500.0 * 707.1067811865 / 2121.3203435596) < 1e-3 && fabs(z - 2121.3203435596) < 1e-3);
    p[0] = p[1] = p[2] = 0;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == 0 && fabs(x) < 1e-6 && fabs(y) < 1e-6 && fabs(z - 1414.2135623731) < 1e-3);
    /* behind the eye, and an eye that is the point it looks at */
    v.eye[0] = 0; v.eye[1] = 0; v.eye[2] = -1000;
    p[0] = 0; p[1] = 0; p[2] = -2000;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == -1);
    modelViewMatrix(&v, rot, tr);
    CHECK(fabs(rot[0] - 1) < 1e-9 && fabs(rot[4] - 1) < 1e-9 && fabs(rot[8] - 1) < 1e-9 && fabs(tr[2] - 1000) < 1e-9);
    v.at[2] = -1000;
    CHECK(modelViewProject(&v, p, &x, &y, &z) == -1);
}


/* ---- modelViewCombine: the model of one fighter with the motions of another and "fill", as the game's FighterInfo row combines them ---- */
static void testCombine(const char *robot) {
    ModelBaked a, b;
    ModelView mv, mb;
    char err[320], dir[900];
    uint8_t *out = NULL;
    size_t outLen = 0;
    int i, polysA = 0, polysC = 0;
    uint64_t mask;

    CHECK(modelBake(robot, "model.json", NULL, NULL, NULL, &a, err, sizeof err) == 0);
    /* B: the same robot with motions only in slots 0, 1 and 2 and no fill */
    snprintf(dir, sizeof dir, "%s/combB", gRoot);
    sh("mkdir -p '%s'", dir);
    snprintf(err, sizeof err, "cp -r '%s'/. '%%s'", robot);
    sh(err, dir);
    snprintf(err, sizeof err, "%s/combB/model.json", gRoot);
    spits(err, "{\"format\":\"model-src-v1\",\"name\":\"robot\",\"gltf\":\"m.gltf\",\"fitHeight\":1800,\"effects\":\"dw3:digimon/383\",\"template\":\"dw3:digimon/4\",\"motions\":{\"0\":\"idle\",\"1\":\"idle\",\"2\":\"idle\"}}");
    CHECK(modelBake(dir, "model.json", NULL, NULL, NULL, &b, err, sizeof err) == 0);
    CHECK(modelBlobSlots(a.blob, a.len) == (((uint64_t)1 << 62) - 1));
    CHECK(modelBlobSlots(b.blob, b.len) == 7);
    /* A's polygons with B's slots, no fill */
    CHECK(modelViewCombine(a.blob, a.len, b.blob, b.len, -1, &out, &outLen, err, sizeof err) == 0 && out != NULL);
    CHECK(modelBlobSlots(out, outLen) == 7);
    CHECK(modelViewParse(a.blob, a.len, &mv, err, sizeof err) == 0);
    for (i = 1; i < mv.nbones; i++) polysA += mv.bones[i].np;
    modelViewFree(&mv);
    CHECK(modelViewParse(out, outLen, &mv, err, sizeof err) == 0);
    for (i = 1; i < mv.nbones; i++) polysC += mv.bones[i].np;
    CHECK(polysC == polysA && polysA == a.polys && mv.nsteps[0] > 0 && mv.nsteps[2] > 0 && mv.nsteps[3] == 0);
    CHECK(modelViewParse(b.blob, b.len, &mb, err, sizeof err) == 0 && mb.nsteps[2] == mv.nsteps[2] && mb.nsteps[0] == mv.nsteps[0]);
    modelViewFree(&mb);
    modelViewFree(&mv);
    free(out);
    out = NULL;
    /* "fill": every empty slot plays the fill slot's motion (digimon_ext.c checkMotions copies its offset the same way) */
    CHECK(modelViewCombine(a.blob, a.len, b.blob, b.len, 0, &out, &outLen, err, sizeof err) == 0);
    mask = modelBlobSlots(out, outLen);
    CHECK(mask == (((uint64_t)1 << 62) - 1));
    CHECK(modelViewParse(out, outLen, &mv, err, sizeof err) == 0 && mv.nsteps[40] == mv.nsteps[0] && mv.nsteps[61] == mv.nsteps[0]);
    modelViewFree(&mv);
    free(out);
    out = NULL;
    /* a fill slot that is empty, a damaged archive: an error with a reason, nothing allocated */
    CHECK(modelViewCombine(a.blob, a.len, b.blob, b.len, 9, &out, &outLen, err, sizeof err) != 0 && out == NULL && strlen(err) > 3);
    CHECK(modelViewCombine(a.blob, a.len, b.blob, 6, -1, &out, &outLen, err, sizeof err) != 0 && out == NULL);
    CHECK(modelViewCombine(a.blob, a.len, b.blob, b.len, 99, &out, &outLen, err, sizeof err) != 0 && out == NULL);
    modelBakedFree(&a);
    modelBakedFree(&b);
}

int main(int argc, char **argv) {
    if (argc >= 5 && strcmp(argv[1], "--export") == 0) return exportCli(argc, argv);
    if (argc >= 4 && strcmp(argv[1], "--bake") == 0) {
        ModelBaked b;
        char err[320];
        double t0 = nowMs();
        int rc = modelBake(argv[2], "model.json", NULL, NULL, NULL, &b, err, sizeof err);
        if (rc != 0) {
            fprintf(stderr, "rejected: %s\n", err);
            return 1;
        }
        if (argc >= 5) printf("baked %lu bytes in %.1f ms: %d bones, %d polygons, %d palettes, rms %.1f\n", (unsigned long)b.len, nowMs() - t0, b.bones, b.polys, b.palettes, b.rms);
        spit(argv[3], b.blob, b.len);
        modelBakedFree(&b);
        return 0;
    }
    if (argc < 2) {
        fprintf(stderr, "usage: modeltest <fixtures> [<parity>]\n");
        return 2;
    }
    snprintf(gRoot, sizeof gRoot, "/tmp/modeltest-%d", (int)getpid());
    sh("rm -rf '%s'", gRoot);
    sh("mkdir -p '%s'", gRoot);
    CHECK(cases(argv[1]) > 0);
    if (argc >= 3) CHECK(cases(argv[2]) > 0);
    {
        char robot[900];
        snprintf(robot, sizeof robot, "%s/robot", argv[1]);
        testCache(robot);
        testErrors(robot);
        testFuzz(robot, getenv("MODELTEST_FUZZ") != NULL ? atoi(getenv("MODELTEST_FUZZ")) : 400);
        testRegistry(robot);
        testExport(robot, argc >= 4 ? argv[3] : NULL);
        testFrom(robot);
        testView(robot);
        testPages();
        testCombine(robot);
        testBlendAndCamera();
        testBakeSource(robot);
    }
    sh("rm -rf '%s'", gRoot);
    if (failures) {
        printf("modeltest: %d check(s) failed\n", failures);
        return 1;
    }
    printf("modeltest: OK\n");
    return 0;
}
