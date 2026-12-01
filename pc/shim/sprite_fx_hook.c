/*
 * The battle draws the 2D effects a mod brings (sprite_fx_mod.h) with the game's own sprite effect path. The game's tables (FIGHTSTG_spriteEffects, FIGHTSTG_effectSheets) are arrays of
 * its data with no room to add to, so the two functions that read them are taken at link time (-Wl,--wrap, as host_gte.c does for the GTE): FIGHTSTG_findEffectSheet, which a script's
 * "load sprite effect" asks for the images and the sheet, and FIGHTSTG_startSpriteEffect. For an id a mod's effect has (a new one, or one of the game's it replaces) they answer with the
 * mod's files, served as virtual files (port_fs.h); every other id goes to the game's own function, untouched. The effect's task is the game's own (a SpriteEffect) with its update replaced
 * by a copy of FIGHTSTG_updateSpriteEffect that reads the mod's sheet and texture place: it starts the same sprite animations, so everything after is the game's code.
 */
#include <stdio.h>

#include "engine/task.h"
#include "battle/battle_mode.h"
#include "port_fs.h"
#include "port_log.h"
#include "effect_model_hook.h"
#include "effect_model_mod.h"
#include "sprite_fx_hook.h"
#include "sprite_fx_mod.h"

#define HOOK_MAX 256

typedef struct HookFx {
    int id;
    s32 file; /* the virtual file: its entries are the sheet, the animations and the TIMs */
} HookFx;

static HookFx sHook[HOOK_MAX];
static int sHookN;

/* The files already served, by the bytes they hold: the Studio loads the mods again after every save, and an effect that did not change keeps its virtual file (the table is not
   filled by reloads). A clear of the virtual files (pfsClearVirtualFiles) is seen by the count going down: everything is served again. */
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

void sfxmLoadAll(void) {
    sfxmLoad();
    sfxHookInstall();
    sfxmInstallNames();
    emodLoad(); /* the 3D effect models of the mods (effect_model_hook.c), read in the same breath */
    emodHookInstall();
    emodInstallNames();
}

int sfxHookInstall(void) {
    int i;

    sHookN = 0;
    for (i = 0; i < sfxmCount() && sHookN < HOOK_MAX; i++) {
        const SfxmEffect *fx = sfxmAt(i);
        const int file = serve(fx->built.file, fx->built.fileLen);

        if (file < 0) {
            plogLine("sprite-fx", "%s:%s could not be served to the game (no virtual file)\n", fx->mod, fx->name);
            continue;
        }
        sHook[sHookN].id = fx->id;
        sHook[sHookN].file = file;
        sHookN++;
    }
    return sHookN;
}

static const HookFx *hookFor(s32 effect) {
    const HookFx *found = NULL;
    int i;

    for (i = 0; i < sHookN; i++)
        if (sHook[i].id == effect) found = &sHook[i]; /* the last mod wins */
    return found;
}

extern s32 __real_FIGHTSTG_findEffectSheet(s32 effect, s32 *images, s32 *sheet, Vec2 *texPos);
extern SpriteEffect *__real_FIGHTSTG_startSpriteEffect(s32 effect, const SVECTOR *pos);

s32 __wrap_FIGHTSTG_findEffectSheet(s32 effect, s32 *images, s32 *sheet, Vec2 *texPos) {
    const HookFx *h = hookFor(effect);

    if (h == NULL) return __real_FIGHTSTG_findEffectSheet(effect, images, sheet, texPos);
    *images = (h->file << 16) | SFXM_ENTRY_IMAGES;
    *sheet = (h->file << 16) | SFXM_ENTRY_SHEET;
    texPos->x = SFXM_TEX_X;
    texPos->y = SFXM_TEX_Y;
    return 1;
}

/* FIGHTSTG_updateSpriteEffect (src/battle/battle_mode/sprite_effect.c) with the mod's sheet: a SpriteAnim for each animation of the archive (up to 30), on the models' layer, ending once they all have */
static void updateModSpriteEffect(SpriteEffect *task, SpriteAnim **children) {
    s32 *archive;
    s32 count, i, done;
    static Vec2 texPos = {SFXM_TEX_X, SFXM_TEX_Y};
    const HookFx *h = hookFor(task->effect);

    switch (task->state) {
    case TASK_INIT:
    default:
        archive = FILE_CACHE.getEntry(task->file);
        for (count = 0; count < 30; count++)
            if (archive[count] == 0) break;
        for (i = 0; i < count; i++)
            children[i] = FIGHTSTG_createSpriteAnim(FILE_CACHE.getArchiveEntry(i, archive), &task->pos, h != NULL ? (h->file << 16) | SFXM_ENTRY_SHEET : 0, &texPos, BATTLE_LAYER_MODELS);
        task->count = count;
        task->nextState(task);
        break;
    case TASK_RUN:
        done = 1;
        for (i = 0; i < task->count; i++)
            if (children[i] != NULL) {
                done = 0;
                break;
            }
        if (done) task->setState(task, TASK_KILL);
        break;
    case TASK_DONE:
    case TASK_KILL:
        break;
    }
}

SpriteEffect *__wrap_FIGHTSTG_startSpriteEffect(s32 effect, const SVECTOR *pos) {
    const HookFx *h = hookFor(effect);
    SpriteEffect *task;

    if (h == NULL) return __real_FIGHTSTG_startSpriteEffect(effect, pos);
    task = __real_FIGHTSTG_startSpriteEffect(FIGHTSTG_spriteEffects[0].id, pos); /* a task of the game's own, made for an effect it has; the mod's takes its place */
    if (task->effect == -1) return task;
    task->effect = effect;
    task->file = (h->file << 16) | SFXM_ENTRY_ANIMS;
    task->update = updateModSpriteEffect;
    PLOG("sprite-fx", PLOG_TRACE, "started sprite effect %d from a mod\n", effect);
    return task;
}
