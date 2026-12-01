/*
 * The loader of the stages that mods add: see stage_new.h and docs/stages.md section 13.
 */
#include "stage_new.h"

#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "content.h"
#include "../core/map_layers.h"
#include "../core/map_pack.h"
#include "mod_stages.h"
#include "mods.h"
#include "../core/png_read.h"
#include "../core/stage.h"
#include "port_fs.h"
#include "port_log.h"
#include "stage_art.h"
#include "../core/stage_codes.h"
#include "text_data.h"

/* What a stage kept between the scan and the install: the two files the field reads, and what the check of the sections needs to know of the maps */
typedef struct Pending {
    char key[MS_KEY_MAX + 1];
    uint8_t *layers, *pack;
    size_t layersLen, packLen;
    int maxArea; /* the biggest value of the area layer: the battle area it names is value - 1 */
    int maxSlot; /* the biggest slot a nonzero cell of the trigger layer names (value & 0x1F), -1 when none */
    int tilesW, tilesH;
    int hasFloor1; /* the TMPK's entry 4 is the second floor (FIELD_MAP_FLOOR1) */
    int bgStage, sheetStage; /* the original stages whose PACK file and sprite sheet the stage uses (0: its own background.png, no objects) */
    uint8_t *sheet, *images; /* a stage that mixes object sheets: its own sprite sheet (entry 0 of the TMPK) and image archive (a virtual file), stage_art.h */
    size_t sheetLen, imagesLen;
    MsTile *objects; /* the StageTile table of the stage's "objects", ended by an entry with margin 0 (NULL: none); moves to MsStage.objects with the stage */
} Pending;

static Pending *sPend[MS_MODE_COUNT];
static int sPendCount;

#define MUSIC_VALUE(bank, track) (0x60000000 | ((bank) << 18) | (track)) /* include/engine/sound.h MUSIC(bank, n) */

/* ---- reading ---- */

static void say(char *err, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void say(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;

    if (!err || !cap) return;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

typedef struct Header {
    int fallbackMode, fallbackX, fallbackY, fallbackDir;
    int textFile, soundBank, music;
    int color[4];
    char bannerArea[MS_KEY_MAX + 1], bannerPlace[MS_KEY_MAX + 1]; /* the names of the two texts of the area name banner, "" for none */
} Header;

/* a whole-number member of a header object the core already checked (0 when it is absent) */
static int numberOf(const ExtJson *o, const char *key) {
    const ExtJson *j = extJsonGet(o, key);

    return j != NULL && j->t == 0 ? (int)j->num : 0;
}

/* The header members only the game can judge: the fallback must be a stage of the game and the banner's names texts the port can find. The shapes (whole numbers in
   range, the lists) are the core's (coreStageValidate); the spawns are read by nsScan. */
static int readHeader(const SmHost *host, const CoreStage *s, Header *h, char *err, size_t cap) {
    const ExtJson *j;
    int i;

    memset(h, 0, sizeof *h);
    h->textFile = s->hasTextFile ? s->textFile : 0;
    h->soundBank = s->hasSoundBank ? s->soundBank : 0;
    if ((j = extJsonGet(&s->other, "fallback")) != NULL) {
        int stage = numberOf(j, "stage");

        h->fallbackX = numberOf(j, "x");
        h->fallbackY = numberOf(j, "y");
        h->fallbackDir = numberOf(j, "dir");
        if (stage >= MS_NUMBER_BASE || !host || !host->stageMode || (host->stageExists && !host->stageExists(stage)) || host->stageMode(stage) <= 0) {
            say(err, cap, "\"fallback\".\"stage\" %d is not a stage of the game", stage);
            return 0;
        }
        h->fallbackMode = host->stageMode(stage);
    }
    if ((j = extJsonGet(&s->other, "music")) != NULL) h->music = MUSIC_VALUE(numberOf(j, "bank"), numberOf(j, "track"));
    if ((j = extJsonGet(&s->other, "spriteColor")) != NULL) {
        for (i = 0; i < 4 && i < j->n; i++) h->color[i] = j->v[i].t == 0 ? (int)j->v[i].num : 0;
    }
    if ((j = extJsonGet(&s->other, "banner")) != NULL) {
        const ExtJson *ja = extJsonGet(j, "area"), *jp = extJsonGet(j, "place");

        if (!ja->str || !jp->str || !scModNameValid(ja->str) || !scModNameValid(jp->str) || strlen(ja->str) > MS_KEY_MAX || strlen(jp->str) > MS_KEY_MAX) {
            say(err, cap, "\"banner\" needs \"area\" and \"place\", each the name \"<mod>:<text>\" of a line of text/<lang>/stages.json (the area name's big line and the place name's)");
            return 0;
        }
        snprintf(h->bannerArea, sizeof h->bannerArea, "%s", ja->str);
        snprintf(h->bannerPlace, sizeof h->bannerPlace, "%s", jp->str);
    }
    return 1;
}

/* ---- the maps ---- */

/* the PSX 1555 colour of palette entry i: 5 bits a channel, the opaque bit set; a tRNS entry of 0 is the transparent word 0 */
static uint16_t clutOf(const PngImage *im, int i) {
    unsigned c;

    if (i >= im->nPal) return 0;
    if (i < im->nAlpha && im->alpha[i] == 0) return 0;
    c = (unsigned)(im->rgb[i * 3] >> 3) | ((unsigned)(im->rgb[i * 3 + 1] >> 3) << 5) | ((unsigned)(im->rgb[i * 3 + 2] >> 3) << 10);
    return (uint16_t)(0x8000u | c);
}

static void freeTiles(uint8_t **blocks, int n) {
    int i;

    for (i = 0; i < n; i++) free(blocks[i]);
    free(blocks);
}

/* the PACK of a background: tiles of 128 x 128 px, one sprite that shows each whole, the PNG's palette as the CLUT (map_pack.h) */
static int buildPack(const PngImage *bg, uint8_t **out, size_t *outLen, char *err, size_t cap) {
    int tw = bg->w / NS_CELL, th = bg->h / NS_CELL, n = tw * th, i, y, rc;
    uint8_t **blocks = (uint8_t **)calloc((size_t)n, sizeof *blocks);
    size_t *lens = (size_t *)calloc((size_t)n, sizeof *lens);
    uint8_t *pix = (uint8_t *)malloc((size_t)NS_CELL * NS_CELL);

    if (!blocks || !lens || !pix) {
        say(err, cap, "out of memory");
        free(blocks);
        free(lens);
        free(pix);
        return 0;
    }
    for (i = 0; i < n; i++) {
        MpTile t;
        int c;

        for (y = 0; y < NS_CELL; y++) {
            memcpy(pix + y * NS_CELL, bg->px + (size_t)((i / tw) * NS_CELL + y) * (size_t)bg->w + (size_t)((i % tw) * NS_CELL), NS_CELL);
        }
        mpTileSimple(&t, NS_CELL, NS_CELL, pix);
        t.rle = 1;
        for (c = 0; c < MP_CLUT; c++) t.clut[c] = clutOf(bg, c);
        rc = mpTileEncode(&t, &blocks[i], &lens[i]);
        if (rc != MP_OK) {
            say(err, cap, "tile %d: %s", i, mpErrorText(rc));
            freeTiles(blocks, n);
            free(lens);
            free(pix);
            return 0;
        }
    }
    rc = mpPackBuild(tw, th, 0, (const uint8_t *const *)blocks, lens, out, outLen);
    freeTiles(blocks, n);
    free(lens);
    free(pix);
    if (rc != MP_OK) {
        say(err, cap, "the tiles do not fit a PACK: %s", mpErrorText(rc));
        return 0;
    }
    return 1;
}

/* the biggest slot a nonzero cell of the trigger plane names (value & 0x1F; -1 when none) and the biggest value of the area plane */
static void planeMaxima(const CoreStage *s, Pending *pd) {
    size_t i, n = (size_t)s->floor.w * (size_t)s->floor.h;

    pd->maxSlot = -1;
    pd->maxArea = 0;
    for (i = 0; s->triggers.px != NULL && i < n; i++) {
        if (s->triggers.px[i] != 0 && (s->triggers.px[i] & 0x1F) > pd->maxSlot) pd->maxSlot = s->triggers.px[i] & 0x1F;
    }
    for (i = 0; s->areas.px != NULL && i < n; i++) {
        if (s->areas.px[i] > pd->maxArea) pd->maxArea = s->areas.px[i];
    }
}

/* ---- the objects and the original stages the stage borrows from (ADR-019 section 3) ---- */

/* a small whole number member of an object (the loader's defaults when it is absent; the core already checked the range) */
static int objectNumber(const CoreItem *it, const char *key, int def) {
    const ExtJson *j = extJsonGet(&it->rest, key);

    return j != NULL && j->t == 0 ? (int)j->num : def;
}

/* The map's objects as the game's StageTile table: the list in order, then the end marker (margin 0). NULL (and *n 0) when the stage has none or on no memory. */
static MsTile *buildObjects(const CoreStage *s, const SaSheets *merged) {
    MsTile *tbl;
    int i;

    if (s->objects.n == 0) return NULL;
    tbl = (MsTile *)calloc((size_t)s->objects.n + 1, sizeof *tbl);
    if (tbl == NULL) return NULL;
    for (i = 0; i < s->objects.n; i++) {
        const CoreItem *it = &s->objects.v[i];
        MsTile *t = &tbl[i];

        t->visible = (uint8_t)objectNumber(it, "visible", 1);
        t->anim = (uint8_t)objectNumber(it, "anim", 0);
        t->margin = (uint8_t)objectNumber(it, "margin", 100); /* how far off the view it is still drawn; 0 would end the table */
        t->depth = (uint8_t)objectNumber(it, "depth", 0);
        t->frame = (uint8_t)objectNumber(it, "frame", 0);
        t->cycle = (uint8_t)objectNumber(it, "cycle", 0);
        t->cycleFirst = (uint8_t)objectNumber(it, "cycleFirst", 0);
        t->cycleLast = (uint8_t)objectNumber(it, "cycleLast", 0);
        if (merged != NULL && merged->frame[i] >= 0) { /* the frames of a merged sheet (stage_art.h) */
            t->frame = (uint8_t)merged->frame[i];
            if (merged->first[i] >= 0) {
                t->cycleFirst = (uint8_t)merged->first[i];
                t->cycleLast = (uint8_t)merged->last[i];
            }
        }
        t->cycleDelay = (uint8_t)objectNumber(it, "cycleDelay", 0);
        t->clutRow = (uint8_t)objectNumber(it, "clutRow", 0);
        t->x = (int16_t)it->x;
        t->y = (int16_t)it->y;
        t->sortY = (int16_t)objectNumber(it, "sortY", 0);
        t->cycleTime = (int16_t)objectNumber(it, "cycleTime", 0);
    }
    return tbl; /* tbl[n] is zero: margin 0, the end */
}

/* A number of the exported data of an original stage: <data>/stages/s<nnn>/stage.json (stage-v1) "mapFile" or "sheetEntry". 1 with *out, 0 when there is no data folder, no file or no member. */
static int originalNumber(int stage, const char *key, int *out) {
    char path[1500];
    uint8_t *text = NULL;
    size_t len = 0;
    ExtJson root;
    const ExtJson *j;
    int ok = 0;

    if (assetDataDir() == NULL) return 0;
    snprintf(path, sizeof path, "%s/stages/s%03d/stage.json", assetDataDir(), stage);
    if (tdReadFile(path, &text, &len) != 0) return 0;
    if (extJsonParse(text, len, &root) == 0) {
        j = extJsonGet(&root, key);
        if (j != NULL && j->t == 0 && extWhole(j->num, 1, 2147483647L)) {
            *out = (int)j->num;
            ok = 1;
        }
        extJsonFree(&root);
    }
    free(text);
    return ok;
}

int nsResolveRefs(MsStage *ms) {
    int ok = 1;

    if (ms->bgStage != 0 && ms->packFile == 0) {
        if (originalNumber(ms->bgStage, "mapFile", &ms->packFile)) PLOG("stages", PLOG_MODS, "%s: background = the PACK file %d of the stage %d\n", ms->key, ms->packFile, ms->bgStage);
        else ok = 0;
    }
    if (ms->sheetStage != 0 && ms->sheetRef == 0) {
        if (originalNumber(ms->sheetStage, "sheetEntry", &ms->sheetRef)) PLOG("stages", PLOG_MODS, "%s: object sheet = %d of the stage %d\n", ms->key, ms->sheetRef, ms->sheetStage);
        else ok = 0;
        /* The sheet only holds the frames: the objects' pixels and CLUT rows are the image archives the original's setupStage names (FieldState.imageFile / imageEntry,
           loaded at the objects' VRAM place by file_loader.c). Without them the frames draw with an empty palette: black silhouettes. Both are optional (0 = none). */
        if (ok) {
            int v = 0;

            if (ms->imageFile == 0 && originalNumber(ms->sheetStage, "imageFile", &v)) ms->imageFile = v;
            v = 0;
            if (ms->imageEntry == 0 && originalNumber(ms->sheetStage, "imageEntry", &v)) ms->imageEntry = v;
            PLOG("stages", PLOG_MODS, "%s: object images = file %d, entry %d of the stage %d\n", ms->key, ms->imageFile, ms->imageEntry, ms->sheetStage);
        }
    }
    if (!ok) plogLine("stages", "%s: the data of the original stages %d / %d (data/stages/s<nnn>/stage.json) is not there: run the game once so it writes it\n", ms->key, ms->bgStage, ms->sheetStage);
    return ok;
}

/* where a problem of the core points: a plane's own file ("/floor.png"), else the stage.json */
static void problemFile(const char *dir, const CoreProblem *p, char *at, size_t atCap) {
    if (strstr(p->path, ".png") != NULL) snprintf(at, atCap, "%s%s", dir, p->path);
    else snprintf(at, atCap, "%s/" NS_FILE, dir);
}

/* Loads one stage folder with the core (coreStageLoad, coreStageValidate), judges what only the game knows and bakes the TMPK and the PACK. On failure returns 0
   with the path of the file at fault in *at and the reason in err. */
static const SmHost *sArtHost; /* the host of the scan in progress: stage_art.h asks it which stages the game has */
static const char *sArtDir;    /* the stage folder being loaded, for the notes */

static int artStageExists(int stage) {
    return stage > 0 && stage < MS_NUMBER_BASE && sArtHost != NULL && (sArtHost->stageExists == NULL || sArtHost->stageExists(stage));
}

static void artNote(void *ud, const char *line) {
    (void)ud;
    plogLine("stages", "%s: %s\n", sArtDir != NULL ? sArtDir : "", line);
}

static int loadStage(const SmHost *host, const char *dir, Header *h, MsSpawn **spawns, int *nSpawns, Pending *pd, char *at, size_t atCap, char *err, size_t cap) {
    CoreStage s;
    CoreProblems probs;
    uint8_t *entry[4] = {NULL, NULL, NULL, NULL};
    size_t entryLen[4] = {0, 0, 0, 0};
    uint8_t *zero = NULL;
    const uint8_t *layer[4];
    SaSheets merged = {0};
    int ok = 0, i, errors, rc, w, hgt, reported = 0, sheetList[8], nSheets;
    int haveMerged = 0;

    memset(&probs, 0, sizeof probs);
    coreStageInit(&s);
    snprintf(at, atCap, "%s/" NS_FILE, dir);
    if (coreStageLoad(&s, dir, err, cap) != 0) {
        char *colon = strstr(err, ": "); /* the core's reason is "<file>: <why>" */

        if (colon != NULL) {
            *colon = '\0';
            snprintf(at, atCap, "%s", err);
            memmove(err, colon + 2, strlen(colon + 2) + 1);
        }
        goto done;
    }
    { /* floor by reference (W32): the cells of an original's floor, from the player's own export, over the mod's own floor; its own stays where the export has none */
        int cells = 0, nFloorParts;
        CoreFloorPart *fp;

        nFloorParts = coreStageFloorPartList(&s, &fp, NULL);
        free(fp);
        if (nFloorParts > 0) {
            snprintf(at, atCap, "%s/" NS_FILE, dir);
            sArtHost = host;
            sArtDir = dir;
            if (coreStageComposeFloor(&s, assetDataDir(), artStageExists, artNote, NULL, &cells, err, cap) != 0) goto done;
            plogLine("stages", "%s: %d of %d floor parts drawn from your exported data\n", dir, cells, nFloorParts);
        }
    }
    errors = coreStageValidate(&s, &probs);
    for (i = 0; i < probs.n; i++) {
        const CoreProblem *p = &probs.v[i];

        if (!p->warning) {
            if (reported++ == 0) {
                problemFile(dir, p, at, atCap);
                if (strstr(p->path, ".png") != NULL) say(err, cap, "%s", p->message); /* `at` names the plane's file already */
                else say(err, cap, "%s: %s", p->path, p->message);
            } else {
                plogLine("stages", "%s%s: %s\n", dir, p->path, p->message); /* the first one is the refusal's reason, the others follow it */
            }
        } else {
            plogLine("stages", "%s%s: %s\n", dir, p->path, p->message);
        }
    }
    if (errors > 0) goto done;
    pd->bgStage = coreStageBackgroundStage(&s);
    pd->sheetStage = coreStageObjectSheet(&s);
    sArtHost = host;
    sArtDir = dir;
    memset(&merged, 0, sizeof merged);
    nSheets = coreStageSheets(&s, sheetList, 8);
    if (nSheets == 1) pd->sheetStage = sheetList[0]; /* every object names one sheet: the game's own, borrowed whole */
    else if (nSheets > 1) pd->sheetStage = 0;        /* several: a sheet and an image archive made from the pieces (below) */
    if (s.background.px == NULL && pd->bgStage == 0) {
        snprintf(at, atCap, "%s/background.png", dir);
        say(err, cap, "the file is required: the game draws the map from it (an indexed PNG, one pixel per pixel of floor.png), or the stage's \"background\" names an original stage whose picture it uses");
        goto done;
    }
    if (pd->bgStage >= MS_NUMBER_BASE || pd->sheetStage >= MS_NUMBER_BASE ||
        (host && host->stageExists && ((pd->bgStage != 0 && !host->stageExists(pd->bgStage)) || (pd->sheetStage != 0 && !host->stageExists(pd->sheetStage))))) {
        say(err, cap, "\"background\" and \"objectSheet\" must name a stage of the game (the stage %d / %d is not one)", pd->bgStage, pd->sheetStage);
        goto done;
    }
    if (!readHeader(host, &s, h, err, cap)) goto done;
    w = s.floor.w;
    hgt = s.floor.h;
    pd->tilesW = w / NS_CELL;
    pd->tilesH = hgt / NS_CELL;
    planeMaxima(&s, pd);
    *nSpawns = s.spawns.n;
    *spawns = (MsSpawn *)calloc((size_t)s.spawns.n, sizeof **spawns);
    if (!*spawns) {
        say(err, cap, "out of memory");
        goto done;
    }
    for (i = 0; i < s.spawns.n; i++) {
        const CoreItem *it = &s.spawns.v[i];

        snprintf((*spawns)[i].id, sizeof (*spawns)[i].id, "%s", it->id);
        (*spawns)[i].x = it->x;
        (*spawns)[i].y = it->y;
        (*spawns)[i].dir = it->hasDir ? it->dir : 0;
    }

    zero = (uint8_t *)calloc((size_t)w * (size_t)hgt, 1);
    if (!zero) {
        say(err, cap, "out of memory");
        goto done;
    }
    layer[0] = s.floor.px;
    layer[1] = s.triggers.px != NULL ? s.triggers.px : zero;
    layer[2] = s.areas.px != NULL ? s.areas.px : zero;
    layer[3] = s.floor1.px; /* optional: the second floor is entry 4 of the TMPK */
    pd->hasFloor1 = s.floor1.px != NULL;
    {
        static const char *const names[4] = {"floor.png", "triggers.png", "areas.png", "floor1.png"};

        for (i = 0; i < 3 + pd->hasFloor1; i++) {
            rc = mlEncode(layer[i], w, hgt, &entry[i], &entryLen[i]);
            if (rc != ML_OK) {
                snprintf(at, atCap, "%s/%s", dir, names[i]);
                say(err, cap, "the layer does not fit the map format: %s", mlErrorText(rc));
                goto done;
            }
        }
    }
    snprintf(at, atCap, "%s/background.png", dir);
    {
        CoreBackgroundPart *parts;
        int nParts = coreStageBackgroundPartList(&s, &parts, NULL);
        SaBackground bg;
        int drawn = 0;

        if (nParts > 0 && pd->bgStage != 0 && !saHasSource(assetDataDir(), pd->bgStage)) {
            plogLine("stages", "%s: the picture of the stage %d (\"background\") is not in your exported data: its %d background parts are skipped this run\n", dir, pd->bgStage, nParts);
            nParts = 0;
        }
        if (nParts > 0) { /* art by reference (ADR-021): the parts are drawn over the picture from the player's data; the PACK is the stage's own */
            snprintf(at, atCap, "%s/" NS_FILE, dir);
            if (saComposeBackground(assetDataDir(), dir, s.background.px != NULL ? &s.background : NULL, pd->bgStage, w, hgt, parts, nParts, artStageExists, &bg, &drawn, artNote, NULL, err, cap) != 0 ||
                saBuildPack(&bg, &pd->pack, &pd->packLen, artNote, NULL, err, cap) != 0) {
                saBackgroundFree(&bg);
                free(parts);
                goto done;
            }
            saBackgroundFree(&bg);
            {
                int k, mats = 0;

                for (k = 0; k < nParts; k++) mats += parts[k].material[0] != '\0';
                if (mats > 0) plogLine("stages", "%s: %d of %d background parts drawn (%d name a material of the mod)\n", dir, drawn, nParts, mats);
            }
            pd->bgStage = 0;
            snprintf(at, atCap, "%s/background.png", dir);
        } else if (pd->bgStage == 0 && !buildPack(&s.background, &pd->pack, &pd->packLen, err, cap)) {
            free(parts);
            goto done;
        }
        free(parts);
    }
    if (nSheets > 1) {
        snprintf(at, atCap, "%s/" NS_FILE, dir);
        if (saMergeSheets(assetDataDir(), &s, artStageExists, &merged, artNote, NULL, err, cap) != 0) goto done;
        haveMerged = 1;
        pd->sheet = merged.sheet;
        pd->sheetLen = merged.sheetLen;
        pd->images = merged.images;
        pd->imagesLen = merged.imagesLen;
        merged.sheet = merged.images = NULL; /* the stage's now */
        PLOG("stages", PLOG_MODS, "%s: merged object sheets: %d frames, %d pieces, %d pages, %d CLUT rows\n", dir, merged.frames, merged.parts, merged.pages, merged.clutRows);
        snprintf(at, atCap, "%s/background.png", dir);
    }
    rc = mlArchiveBuild(pd->sheet, pd->sheetLen, (const uint8_t *const *)entry, entryLen, 3 + pd->hasFloor1, &pd->layers, &pd->layersLen);
    if (rc != ML_OK) {
        free(pd->pack);
        pd->pack = NULL;
        snprintf(at, atCap, "%s/" NS_FILE, dir);
        say(err, cap, "the layers do not fit a TMPK: %s", mlErrorText(rc));
        goto done;
    }
    pd->objects = buildObjects(&s, haveMerged ? &merged : NULL);
    if (s.objects.n > 0 && pd->objects == NULL) {
        say(err, cap, "out of memory");
        goto done;
    }
    ok = 1;
done:
    free(zero);
    for (i = 0; i < 4; i++) free(entry[i]);
    coreProblemsFree(&probs);
    coreStageFree(&s);
    saSheetsFree(&merged);
    if (!ok) {
        free(*spawns);
        *spawns = NULL;
        *nSpawns = 0;
    }
    return ok;
}

/* ---- the registry side ---- */

static Pending *pendingOf(const char *key) {
    int i;

    for (i = 0; key != NULL && i < sPendCount; i++) {
        if (!strcmp(sPend[i]->key, key)) return sPend[i];
    }
    return NULL;
}

static void pendFree(Pending *p) {
    if (!p) return;
    free(p->layers);
    free(p->pack);
    free(p->sheet);
    free(p->images);
    free(p->objects);
    free(p);
}

void nsReset(void) {
    int i;

    for (i = 0; i < sPendCount; i++) {
        pendFree(sPend[i]);
        sPend[i] = NULL;
    }
    sPendCount = 0;
}

int nsPending(void) {
    return sPendCount;
}

/* s<nnn> (any case) is the folder of an original stage: its stage.json is a stage-patch-v1, and the loaders of the original stages own it */
static int isOriginalFolder(const char *name) {
    int i;

    if (strlen(name) != 4 || tolower((unsigned char)name[0]) != 's') return 0;
    for (i = 1; i <= 3; i++) {
        if (!isdigit((unsigned char)name[i])) return 0;
    }
    return 1;
}

int nsScan(const SmHost *host) {
    int m, kept = 0;

    nsReset();
    for (m = 0; m < modsCount(); m++) {
        char root[1400];
        DIR *d;
        struct dirent *e;

        if (!assetModDir(m, NULL, NS_DIR, root, sizeof root)) continue;
        d = opendir(root);
        if (!d) continue;
        while ((e = readdir(d)) != NULL) {
            char dir[1700], key[200], at[1800], err[400], why[300];
            struct stat st;
            Header h;
            MsSpawn *spawns = NULL;
            int nSpawns = 0;
            Pending *pd;
            MsStage *ms;

            if (e->d_name[0] == '.') continue;
            snprintf(dir, sizeof dir, "%s/%s", root, e->d_name);
            if (stat(dir, &st) || !S_ISDIR(st.st_mode)) continue;
            if (isOriginalFolder(e->d_name)) continue;
            if (!extValidKey(e->d_name)) {
                plogLine("stages", "%s ignored: a new stage's folder is named with 1 to 48 characters of a-z, 0-9, - and _ (s<nnn> is an original stage)\n", dir);
                continue;
            }
            snprintf(key, sizeof key, "%s:%s", modsNameOf(m), e->d_name);
            pd = (Pending *)calloc(1, sizeof *pd);
            if (!pd) continue;
            snprintf(pd->key, sizeof pd->key, "%s", key);
            at[0] = err[0] = '\0';
            if (!loadStage(host, dir, &h, &spawns, &nSpawns, pd, at, sizeof at, err, sizeof err)) {
                plogLine("stages", "%s rejected: %s\n", at[0] ? at : dir, err[0] ? err : "the stage could not be built");
                pendFree(pd);
                continue;
            }
            why[0] = '\0';
            ms = msRegister(key, why, sizeof why);
            if (!ms) {
                plogLine("stages", "%s rejected: %s\n", dir, why[0] ? why : "the stage could not be registered");
                free(spawns);
                pendFree(pd);
                continue;
            }
            ms->fallbackMode = h.fallbackMode;
            ms->fallbackX = h.fallbackX;
            ms->fallbackY = h.fallbackY;
            ms->fallbackDir = h.fallbackDir;
            ms->textFile = h.textFile;
            ms->soundBank = h.soundBank;
            ms->music = h.music;
            ms->objects = pd->objects; /* the registry owns the table now too (msReset frees it) */
            pd->objects = NULL;
            ms->bgStage = pd->bgStage;
            ms->sheetStage = pd->sheetStage;
            ms->spawns = spawns; /* the registry owns them now (msReset frees them); the game starts at the first */
            ms->nSpawns = nSpawns;
            ms->startX = spawns[0].x;
            ms->startY = spawns[0].y;
            ms->startDir = spawns[0].dir;
            memcpy(ms->spriteColor, h.color, sizeof ms->spriteColor);
            memcpy(ms->bannerArea, h.bannerArea, sizeof ms->bannerArea);
            memcpy(ms->bannerPlace, h.bannerPlace, sizeof ms->bannerPlace);
            if (sPendCount < MS_MODE_COUNT) {
                sPend[sPendCount++] = pd;
                kept++;
            } else {
                pendFree(pd);
            }
        }
        closedir(d);
    }
    return kept;
}

int nsCheck(const char *key, const SmNewInfo *info, char *why, size_t whySize) {
    const Pending *pd = pendingOf(key);

    if (!pd || !info) return 0;
    if (pd->maxSlot >= info->slots) {
        say(why, whySize, "the trigger layer names the slot %d (a cell holds direction << 5 | slot) and the stage's \"slots\" list has %d: slots count from 0, in list order",
            pd->maxSlot, info->slots);
        return 1;
    }
    if (pd->maxArea > info->battleAreas) {
        say(why, whySize, "the area layer holds the area %d and the stage's \"battles\" list has %d: an area cell n is the n-th entry, from 1", pd->maxArea,
            info->battleAreas);
        return 1;
    }
    return 0;
}

void nsRefuse(const char *key) {
    msRefuse(key);
}

int nsInstall(void) {
    int i, n = 0;

    for (i = 0; i < msCount(); i++) {
        MsStage *ms = msAt(i);
        Pending *pd;

        if (!ms || ms->refused) continue;
        pd = pendingOf(ms->key);
        if (!pd) continue;
        if (pd->bgStage != 0 ? msSetLayersOnly(ms, pd->layers, pd->layersLen) != 0 : msSetFiles(ms, pd->layers, pd->layersLen, pd->pack, pd->packLen) != 0) {
            plogLine("stages", "%s rejected: the port has no room for the stage's files\n", ms->key);
            msRefuse(ms->key);
            continue;
        }
        ms->hasFloor1 = pd->hasFloor1;
        if (pd->images != NULL) { /* the image archive of a stage that mixes sheets: a virtual file the field loads at the objects' place */
            ms->imageFile = pfsAddVirtualFile(pd->images, pd->imagesLen);
            if (ms->imageFile < 0) {
                ms->imageFile = 0;
                plogLine("stages", "%s rejected: the port has no room for the stage's files\n", ms->key);
                msRefuse(ms->key);
                continue;
            }
        }
        if (ms->bgStage != 0 || ms->sheetStage != 0) nsResolveRefs(ms); /* the data may not be written yet (the first run): pcModStageSetup asks again when the stage starts */
        PLOG("stages", PLOG_MODS, "new stage %s: mode 0x%X, %d x %d tiles, files %d (layers) and %d (tiles)\n", ms->key, ms->mode, pd->tilesW, pd->tilesH, ms->layerFile,
             ms->packFile);
        n++;
    }
    nsReset();
    return n;
}
