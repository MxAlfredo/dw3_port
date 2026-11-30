/* The balloons a mod brings: see emote_mods.h */
#include "emote_mods.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../core/json.h"
#include "../core/png_read.h"
#include "../core/stage_codes.h"
#include "mods.h"
#include "port_log.h"
#include "text_data.h"

static EmEmote *sEmotes;
static int sCount;

static int cmpName(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* a frame's file name: a plain name of letters, digits, . _ - ending in .png (no folder, so an emote reads nothing outside its own folder) */
static int plainPng(const char *s) {
    size_t n = strlen(s), i;

    if (n < 5 || n > 60 || strcmp(s + n - 4, ".png") != 0 || s[0] == '.') return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

int emInkOutsideSafe(const PaArt *a) {
    int x, y, n = 0;

    for (y = 0; y < a->h; y++)
        for (x = 0; x < a->w; x++) {
            unsigned nib = (a->img[(size_t)y * (size_t)a->rowHw + (size_t)(x / 4)] >> ((x & 3) * 4)) & 0xFu;

            if (nib != 0 && (x < EM_SAFE_X || x >= EM_SAFE_X + EM_SAFE_W || y < EM_SAFE_Y || y >= EM_SAFE_Y + EM_SAFE_H)) n++;
        }
    return n;
}

static void freeEmote(EmEmote *e) {
    int i;

    for (i = 0; i < e->nframes; i++) paFree(&e->art[i]);
    memset(e, 0, sizeof *e);
}

/* Builds one emote from its folder; 0, or -1 with the reason in why */
static int readEmote(const char *dir, const char *mod, const char *key, EmEmote *e, char *why, size_t cap) {
    char path[1500], pngWhy[200];
    uint8_t *data = NULL;
    size_t len = 0;
    ExtJson j;
    const ExtJson *v, *frames, *times, *name;
    int i;

    memset(e, 0, sizeof *e);
    snprintf(path, sizeof path, "%s/emote.json", dir);
    if (tdReadFile(path, &data, &len) != 0) {
        snprintf(why, cap, "there is no emote.json");
        return -1;
    }
    if (extJsonParse(data, len, &j) != 0) {
        free(data);
        snprintf(why, cap, "emote.json is not a JSON object");
        return -1;
    }
    free(data);
    v = extJsonGet(&j, "format");
    if (v == NULL || v->t != 1 || strcmp(v->str, "emote-v1") != 0) {
        snprintf(why, cap, "\"format\" must be \"emote-v1\"");
        goto bad;
    }
    name = extJsonGet(&j, "name");
    v = name != NULL && name->t == 2 ? extJsonGet(name, "eng") : NULL;
    if (v == NULL || v->t != 1 || v->str[0] == '\0' || strlen(v->str) >= sizeof e->label[0]) {
        snprintf(why, cap, "\"name\" must be an object with a text \"eng\" (and optionally \"es-419\"), each under %d bytes", (int)sizeof e->label[0]);
        goto bad;
    }
    snprintf(e->label[0], sizeof e->label[0], "%s", v->str);
    v = extJsonGet(name, "es-419");
    if (v != NULL) {
        if (v->t != 1 || strlen(v->str) >= sizeof e->label[1]) {
            snprintf(why, cap, "\"name\".\"es-419\" must be a text under %d bytes", (int)sizeof e->label[1]);
            goto bad;
        }
        snprintf(e->label[1], sizeof e->label[1], "%s", v->str);
    }
    frames = extJsonGet(&j, "frames");
    times = extJsonGet(&j, "time");
    if (frames == NULL || frames->t != 4 || frames->n < 1 || frames->n > EM_FRAMES_MAX) {
        snprintf(why, cap, "\"frames\" must list 1 to %d PNG file names", EM_FRAMES_MAX);
        goto bad;
    }
    if (times == NULL || times->t != 4 || times->n != frames->n) {
        snprintf(why, cap, "\"time\" must list one time per frame (%d of them)", frames->n);
        goto bad;
    }
    for (i = 0; i < frames->n; i++) {
        const ExtJson *f = &frames->v[i], *t = &times->v[i];
        int reduced = 0;

        if (f->t != 1 || !plainPng(f->str)) {
            snprintf(why, cap, "frame %d: a frame is a plain file name ending in .png (letters, digits, . _ -)", i);
            goto bad;
        }
        if (t->t != 0 || !extWhole(t->num, 1, 255)) {
            snprintf(why, cap, "time %d: a whole number of 1 to 255", i);
            goto bad;
        }
        snprintf(path, sizeof path, "%s/%s", dir, f->str);
        if (tdReadFile(path, &data, &len) != 0) {
            snprintf(why, cap, "frame %d: %s is missing", i, f->str);
            goto bad;
        }
        pngWhy[0] = '\0';
        {
            PngImage im;

            if (pngReadIndexed(data, len, &im, pngWhy, sizeof pngWhy) != 0) {
                free(data);
                snprintf(why, cap, "frame %d (%s): %s", i, f->str, pngWhy);
                goto bad;
            }
            if (im.w != EM_W || im.h != EM_H) {
                snprintf(why, cap, "frame %d (%s): the picture must be exactly %dx%d pixels, the size of the game's balloon pictures, not %dx%d", i, f->str, EM_W, EM_H, im.w, im.h);
                pngImageFree(&im);
                free(data);
                goto bad;
            }
            if (im.nPal > EM_COLOURS) {
                snprintf(why, cap, "frame %d (%s): at most %d colours (index 0 clear), it has %d", i, f->str, EM_COLOURS, im.nPal);
                pngImageFree(&im);
                free(data);
                goto bad;
            }
            pngImageFree(&im);
        }
        if (paFrameFromPngFit(data, len, &e->art[i], &reduced, pngWhy, sizeof pngWhy) != 0) {
            free(data);
            snprintf(why, cap, "frame %d (%s): %s", i, f->str, pngWhy);
            goto bad;
        }
        free(data);
        {
            int out = emInkOutsideSafe(&e->art[i]);

            if (out > 0)
                plogLine("emotes", "mods/%s/emotes/%s/%s covers the bubble's rim: %d pixel(s) of ink outside the safe area (columns %d-%d, rows %d-%d of the %dx%d picture); it is still drawn\n", mod, key,
                         f->str, out, EM_SAFE_X, EM_SAFE_X + EM_SAFE_W - 1, EM_SAFE_Y, EM_SAFE_Y + EM_SAFE_H - 1, EM_W, EM_H);
        }
        if (reduced) plogLine("emotes", "mods/%s/emotes/%s/%s: %d colours reduced to 16 (a 4-bit palette holds 16)\n", mod, key, f->str, reduced);
        e->time[i] = (int)t->num;
        e->nframes = i + 1;
    }
    snprintf(e->mod, sizeof e->mod, "%s", mod);
    snprintf(e->name, sizeof e->name, "%s:%s", mod, key);
    extJsonFree(&j);
    return 0;
bad:
    extJsonFree(&j);
    freeEmote(e);
    return -1;
}

void emModsFree(void) {
    int i;

    for (i = 0; i < sCount; i++) freeEmote(&sEmotes[i]);
    free(sEmotes);
    sEmotes = NULL;
    sCount = 0;
}

int emModsLoad(void) {
    int m;

    emModsFree();
    scSetEmoteHooks(emModsFind, emModsName);
    for (m = 0; m < modsCount(); m++) {
        char dirPath[1400];
        DIR *d;
        struct dirent *ent;
        char **names = NULL;
        int nn = 0, i;

        if (!assetModDir(m, NULL, "emotes", dirPath, sizeof dirPath)) continue;
        d = opendir(dirPath);
        if (d == NULL) continue;
        while ((ent = readdir(d)) != NULL) {
            char sub[1700];
            char **grown;
            struct stat st;

            if (ent->d_name[0] == '.') continue;
            snprintf(sub, sizeof sub, "%s/%s", dirPath, ent->d_name);
            if (stat(sub, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
            grown = (char **)realloc(names, (size_t)(nn + 1) * sizeof *names);
            if (grown == NULL) break;
            names = grown;
            names[nn] = strdup(ent->d_name);
            if (names[nn] != NULL) nn++;
        }
        closedir(d);
        qsort(names, (size_t)nn, sizeof *names, cmpName);
        for (i = 0; i < nn; i++) {
            char sub[1700], why[300];
            EmEmote *grown;

            snprintf(sub, sizeof sub, "%s/%s", dirPath, names[i]);
            if (!extValidKey(names[i])) {
                plogLine("emotes", "%s skipped: the folder name must be 1 to 48 characters of a-z, 0-9, - and _\n", sub);
                continue;
            }
            if (sCount >= EM_MAX) {
                plogLine("emotes", "%s skipped: the port holds %d mod emotes\n", sub, EM_MAX);
                continue;
            }
            grown = (EmEmote *)realloc(sEmotes, (size_t)(sCount + 1) * sizeof *sEmotes);
            if (grown == NULL) continue;
            sEmotes = grown;
            why[0] = '\0';
            if (readEmote(sub, modsNameOf(m), names[i], &sEmotes[sCount], why, sizeof why) != 0) {
                plogLine("emotes", "%s rejected: %s\n", sub, why);
                continue;
            }
            PLOG("emotes", PLOG_MODS, "emote %s is balloon style %d (command %d, %d frames)\n", sEmotes[sCount].name, 11 + sCount, SC_EMOTE_COMMAND_BASE + sCount,
                 sEmotes[sCount].nframes);
            sCount++;
        }
        for (i = 0; i < nn; i++) free(names[i]);
        free(names);
    }
    return sCount;
}

int emModsCount(void) { return sCount; }

const EmEmote *emModsAt(int index) { return index >= 0 && index < sCount ? &sEmotes[index] : NULL; }

int emModsFind(const char *name) {
    int i;

    for (i = 0; name != NULL && i < sCount; i++) {
        if (strcmp(sEmotes[i].name, name) == 0) return i;
    }
    return -1;
}

const char *emModsName(int index) { return index >= 0 && index < sCount ? sEmotes[index].name : NULL; }
