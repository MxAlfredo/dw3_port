#include "engine/task.h"
#include "battle/battle_mode.h"
#include "debug/battle_test.h"
#include "battle_preview.h"
#include "engine/digimon_access.h"
#include <stdio.h>

#define PREVIEW_MODELS_FRAMES 45 /* the fighters get their models before the script starts */
#define PREVIEW_REPLAY_FRAMES 90 /* between the end of the script and the next play */

static PreviewArgs preview;
static int armed;
static int playing, length;

void battlePreviewArm(const PreviewArgs *args) {
    preview = *args;
    armed = 1;
}

int battlePreviewArmed(void) {
    return armed;
}

int battlePreviewPlaying(void) {
    return armed && playing;
}

int battlePreviewSpeed(void) {
    return armed ? preview.speed : -1;
}

/* The script's slot in the effects archive of the caster, the way FIGHTSTG_updateBattleScript reads it (battle_script.c): 1 when it has one, 0 when the
   slot is empty (the game would read the start of the file as bytecode), and why in *why when the archive cannot be read */
static int casterHasScript(s32 fighter, s32 index, const char **why) {
    FighterInfo *info = FIGHTSTG_fighterCache.funcs.getInfo(fighter);
    s32 *table;

    if (info == NULL || info->effects == 0) {
        *why = "the fighter has no archive of effects";
        return 0;
    }
    table = FILE_CACHE.getEntry(info->effects);
    if (table == NULL) {
        *why = "its archive of effects cannot be read";
        return 0;
    }
    return index >= 0 && index < PREVIEW_SCRIPT_COUNT && table[index] != 0;
}

/* What WFIGHTTS's pickEffect does for a picked effect (battle_test.c), with the technique's own numbers when it gave them */
static void play(BattleTestChildren *children) {
    BattleScript *script = FIGHTSTG_createBattleScript();

    if (preview.dna >= 0) {
        pcDnaBegin(GET_DIGIMON(preview.fighter), GET_DIGIMON(preview.dna)); /* the pair's models and the Digimon that comes out (dna_ext.h) */
    }
    script->index = preview.script;
    script->enemy = preview.side;
    script->hits[0] = 3;
    script->hits[1] = 3;
    script->hits[2] = 3;
    script->hits[3] = 1; /* the last hit lands: the target plays its reaction (the battle test's own is 2, a knock-out) */
    script->effect = preview.effect;
    script->stage = preview.stage;
    script->sound = preview.sound;
    children->task.script = script;
}

void battlePreviewTick(BattleTest *task, BattleTestChildren *children) {
    static int phase, wait;
    s32 casterSlot = preview.side != 0 ? 0x10 : 0, otherSlot = preview.side != 0 ? 0 : 0x10;
    const char *why = "";

    if (!armed || phase >= 3) {
        return;
    }
    previewQuitOnEscape();
    if (task->state != 1 || task->substate != 0 || children->models == NULL || children->camera == NULL) {
        return; /* the battle test is still setting up */
    }
    switch (phase) {
    case 0:
        if (FIGHTSTG_fighterCache.funcs.getInfo(preview.fighter) == NULL ||
            (preview.target >= 0 && FIGHTSTG_fighterCache.funcs.getInfo(preview.target) == NULL)) {
            printf("preview: the battle has no fighter %d: nothing to play\n", (int)(FIGHTSTG_fighterCache.funcs.getInfo(preview.fighter) == NULL ? preview.fighter : preview.target));
            phase = 3;
            break;
        }
        children->models->add(children->models, casterSlot, preview.fighter, 1);
        children->models->face(children->models, casterSlot);
        if (preview.target >= 0) {
            children->models->add(children->models, otherSlot, preview.target, 1);
            children->models->face(children->models, otherSlot);
        }
        children->camera->set(children->camera, children->camera->getEnemyView(children->camera));
        printf("preview: %s casts script %d%s%s on the %s side\n", preview.fighterName, (int)preview.script, preview.techName[0] != '\0' ? " of " : "", preview.techName,
               preview.side != 0 ? "enemy" : "partner");
        wait = PREVIEW_MODELS_FRAMES;
        phase = 1;
        break;
    case 1:
        if (--wait > 0) {
            break;
        }
        if (!casterHasScript(preview.fighter, preview.script, &why)) {
            printf("preview: %s has no script %d (%s): nothing to play\n", preview.fighterName, (int)preview.script,
                   why[0] != '\0' ? why : "that slot of its archive of effects is empty");
            phase = 3;
            break;
        }
        play(children);
        phase = 2;
        break;
    case 2:
        if (playing && children->task.task == NULL) {
            printf("preview: the script played in %d presented frames at speed mode %d\n", length, battlePreviewSpeed());
        }
        length = children->task.task != NULL ? length + 1 : 0;
        playing = children->task.task != NULL;
        if (children->task.task != NULL) {
            wait = PREVIEW_REPLAY_FRAMES; /* it plays */
        } else if (--wait <= 0) {
            play(children);
            wait = PREVIEW_REPLAY_FRAMES;
        }
        break;
    }
}
