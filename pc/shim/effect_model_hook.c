/*
 * The battle starts the 3D effect models a mod brings (effect_model_mod.h) with the game's own effect model task. The game's table (FIGHTSTG_effectModels) is an array of its data with no
 * room to add to, so the two functions that read it are taken at link time (-Wl,--wrap, as sprite_fx_hook.c does for the sprite effects): FIGHTSTG_getEffectModelFile (a script's
 * "load effect model" waits for that file) and FIGHTSTG_startEffectModel. For an id a mod's model has they answer with the baked archive, served as a virtual file (port_fs.h): the task is
 * the game's own (an EffectModel made for an effect model the game has) with its model and motion references pointed at the archive's entries, so everything after is the game's code.
 */
#include <stdio.h>

#include "engine/task.h"
#include "battle/battle_mode.h"
#include "effect_model_hook.h"
#include "effect_model_mod.h"
#include "port_fs.h"
#include "port_log.h"

#define HOOK_MAX 128

typedef struct HookModel {
    int id;
    s32 file;
} HookModel;

static HookModel sHook[HOOK_MAX];
static int sHookN;

/* the files already served, by their bytes (the Studio loads the mods again after every save and the virtual file table is not filled by reloads); a clear of the virtual files is seen by
   the count going down */
static struct {
    unsigned long long hash;
    size_t len;
    int file;
} sServed[HOOK_MAX];
static int sServedN, sSeenCount;

static unsigned long long hashOf(const unsigned char *p, size_t n) {
    unsigned long long h = 1469598103934665603ULL;
    size_t i;

    for (i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ULL;
    return h;
}

static int serve(const unsigned char *bytes, size_t len) {
    const unsigned long long h = hashOf(bytes, len);
    int i, file;

    if (pfsVirtualCount() < sSeenCount) sServedN = 0;
    for (i = 0; i < sServedN; i++)
        if (sServed[i].hash == h && sServed[i].len == len) return sServed[i].file;
    file = pfsAddVirtualFile(bytes, len);
    if (file >= 0 && sServedN < HOOK_MAX) {
        sServed[sServedN].hash = h;
        sServed[sServedN].len = len;
        sServed[sServedN++].file = file;
    }
    sSeenCount = pfsVirtualCount();
    return file;
}

int emodHookInstall(void) {
    int i;

    sHookN = 0;
    for (i = 0; i < emodCount() && sHookN < HOOK_MAX; i++) {
        const EmodEffect *fx = emodAt(i);
        const int file = serve(fx->blob, fx->len);

        if (file < 0) {
            plogLine("effect-models", "%s:%s could not be served to the game (no virtual file)\n", fx->mod, fx->name);
            continue;
        }
        sHook[sHookN].id = fx->id;
        sHook[sHookN].file = file;
        sHookN++;
    }
    return sHookN;
}

static const HookModel *hookFor(s32 id) {
    const HookModel *found = NULL;
    int i;

    for (i = 0; i < sHookN; i++)
        if (sHook[i].id == id) found = &sHook[i];
    return found;
}

extern s32 __real_FIGHTSTG_getEffectModelFile(s32 id);
extern EffectModel *__real_FIGHTSTG_startEffectModel(s32 id, SVECTOR *pos, SVECTOR *rot);

s32 __wrap_FIGHTSTG_getEffectModelFile(s32 id) {
    const HookModel *h = hookFor(id);

    return h != NULL ? h->file : __real_FIGHTSTG_getEffectModelFile(id);
}

EffectModel *__wrap_FIGHTSTG_startEffectModel(s32 id, SVECTOR *pos, SVECTOR *rot) {
    const HookModel *h = hookFor(id);
    EffectModel *task;

    if (h == NULL) return __real_FIGHTSTG_startEffectModel(id, pos, rot);
    task = __real_FIGHTSTG_startEffectModel(FIGHTSTG_effectModels[0].id, pos, rot); /* a task of the game's own, made for an effect model it has; the mod's takes its place */
    if (task->effect == 0) return task;
    task->effect = id;
    task->file = (h->file << 16) | 1;      /* the baked archive: entry 1 the model, entry 0 its motions */
    task->motionFile = (h->file << 16) | 0;
    PLOG("effect-models", PLOG_TRACE, "started effect model %d from a mod\n", id);
    return task;
}
