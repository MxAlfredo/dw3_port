/*
 * The host's copy of the field's balloons (battle-entry T1): one guard the
 * upstream unit does not have, and the rest copied verbatim from
 * src/field/field_mode/balloon.c.
 *
 * Why the guard is here and not upstream (ADR-003 keeps the game's own src/
 * untouched): FIELDSTG_balloonCommand sets task->actor from
 * TASK_REGISTRY.funcs.find(FIELD_TASK_ACTOR, id, -1) without a NULL check
 * (commands 0x325/0x327), and FIELDSTG_drawBalloon then reads
 * task->actor->tile. Only TASK_INIT re-finds a missing actor; a balloon already
 * running keeps the NULL. On the PlayStation that read hits mapped low RAM
 * (there is no MMU) and the balloon draws at whatever position it finds there;
 * on x86-64 page 0 is unmapped and the read faults -- the owner's two
 * SIGSEGVs in FIELDSTG_drawBalloon (school hallways, the "register first"
 * notice, battle-entry.md 2026-10-24). What the PlayStation reads at those
 * low addresses is NOT measured, so the host draws nothing instead: a host-side
 * accommodation, not a fix to the game, the same pattern as
 * pc/field/file_loader.c (T22).
 *
 * Second host difference: FIELDSTG_balloonCommand also reads the command
 * 1024 + n (n = 2..10) as "balloon animation n" (W9 U4), so a mod's script can
 * show every picture row of FIELDSTG_triggerAnims; no original script sends it.
 *
 * Third: a mod's own balloon kinds (emote-v1, shim/emote_mods.h): the command SC_EMOTE_COMMAND_BASE (1035) + n puts the n-th emote over the actor, key2 is
 * then BALLOON_EMOTE_FIRST + n and the picture is a frame of the mod's own PNGs (drawn by shim/emote_vram.c from the port's VRAM band) instead of a row of
 * FIELDSTG_triggerAnims. The pop-up bubble is still the game's own.
 *
 * Keep this file in sync with the upstream unit: apart from the guard, that
 * addition (and this comment), its body is copied verbatim from
 * src/field/field_mode/balloon.c. pc/Makefile drops that upstream unit from
 * the field-mode glob and compiles this one in its place.
 */

/* The balloons over an actor's head */

#include "field/field_mode.h"

/* Steps a balloon's animation (FIELDSTG_triggerAnims) and returns its frame */
s32 FIELDSTG_stepBalloonAnim(Balloon *task) {
    task->time -= GFX.funcs.getFrameTime();
    if (task->time < 0) {
        task->frame += 2;
        if (FIELDSTG_triggerAnims[task->key2][task->frame] == 0xFF) {
            task->frame = 0;
        }
        task->time = FIELDSTG_triggerAnims[task->key2][task->frame + 1];
    }
    return FIELDSTG_triggerAnims[task->key2][task->frame];
}

/* A mod's own balloon kind (shim/emote_mods.h, shim/emote_vram.c): its balloon style is BALLOON_EMOTE_FIRST + its index */
#define BALLOON_ANIM_COUNT 11
#define BALLOON_EMOTE_FIRST BALLOON_ANIM_COUNT
extern int pcEmoteFrames(int index);
extern int pcEmoteTime(int index, int frame);
extern void pcEmoteDraw(SpriteDrawer *sprite, int index, int frame, s32 x, s32 y);

/* Steps a mod balloon's animation: task->frame is the picture and task->time what is left of it (set when the balloon is told its kind) */
static s32 stepEmote(Balloon *task, int index) {
    int count = pcEmoteFrames(index);

    task->time -= GFX.funcs.getFrameTime();
    if (count > 0 && task->time < 0) {
        task->frame = task->frame + 1 >= count ? 0 : task->frame + 1;
        task->time = pcEmoteTime(index, task->frame);
    }
    return task->frame;
}

/* Draws a balloon over its actor: its frame, and once open, its animation */
void FIELDSTG_drawBalloon(Balloon *task) {
    SpriteDrawer sprite;
    Vec2 pos;
    s32 frame;

    /* host guard (see the file comment): no actor, nothing to draw over */
    if (task->actor == NULL) {
        return;
    }
    pos.x = task->actor->tile.x;
    pos.y = task->actor->tile.y - (task->actor->z >> 8);
    initSpriteDrawer(&sprite);
    sprite.setLayerId(FIELD_LAYER_MAP, 1);
    sprite.setTexture(FIELD_SPRITES_X, FIELD_SPRITES_Y);
    if (task->substate == 2) {
        if (task->key2 >= BALLOON_EMOTE_FIRST) {
            frame = stepEmote(task, task->key2 - BALLOON_EMOTE_FIRST);
            pcEmoteDraw(&sprite, task->key2 - BALLOON_EMOTE_FIRST, frame, pos.x, pos.y - 0x1B);
        } else {
            frame = FIELDSTG_stepBalloonAnim(task);
            sprite.draw(FILE_CACHE.getEntry(FIELD_SPRITES_FILE << 16), frame, pos.x, pos.y - 0x1B);
        }
    }
    sprite.draw(FILE_CACHE.getEntry(FIELD_SPRITES_FILE << 16), task->pop >> 2, pos.x, pos.y - 0x1B);
}

/* A balloon's update: it pops open over the player (or another actor), stays
   while the trigger is on offer and pops shut in TASK_DONE */
void FIELDSTG_updateBalloon(Balloon *task) {
    switch (task->state) {
        default:
        case TASK_INIT:
            if (task->actor == NULL) {
                task->actor = TASK_REGISTRY.funcs.find(FIELD_TASK_ACTOR, -1, 0);
                if (task->actor == NULL) {
                    break;
                }
            }
            if (task->key1 == 0) {
                task->popStart = 0xC8;
                task->popOpen = 0xD4;
                task->popEnd = 0xDC;
            } else {
                task->popStart = 0x104;
                task->popOpen = 0x10C;
                task->popEnd = 0x114;
            }
            if (task->key2 != 1) {
                SOUND.playSound(SOUND_FUKIDASH);
            }
            task->nextState(task);
            /* fallthrough */
        case TASK_RUN:
            if (FIELDSTG_state.menuOpen != 0) {
                break;
            }
            switch (task->substate) {
                default:
                case 0:
                    task->pop = task->popStart;
                    task->nextSubstate(task);
                    /* fallthrough */
                case 1:
                    task->pop += GFX.funcs.getFrameTime();
                    if (task->pop >= task->popOpen) {
                        task->pop = task->popOpen;
                        task->nextSubstate(task);
                    }
                    break;
                case 2:
                    break;
            }
            FIELDSTG_drawBalloon(task);
            break;
        case TASK_DONE:
            task->pop += GFX.funcs.getFrameTime();
            if (task->pop >= task->popEnd) {
                task->pop = task->popEnd;
                task->setState(task, TASK_KILL);
            }
            FIELDSTG_drawBalloon(task);
            break;
        case TASK_KILL:
            break;
    }
}

/* Creates a balloon of a kind (its sprites) with an animation, under a task
   id */
Balloon *FIELDSTG_createBalloon(s32 kind, s32 anim, s32 id) {
    Balloon *task = createTaskWithId(FIELDSTG_updateBalloon, sizeof(Balloon), 0, id);
    task->key1 = kind;
    task->key2 = anim;
    return task;
}

/* The balloon over the player: script commands 803 to 806
   (FIELDSTG_scriptCommands) */
void FIELDSTG_createPlayerBalloon(s32 id) {
    FIELDSTG_createBalloon(0, 0, id);
}

/* The port's addition to the balloon's script commands (stage_vocab.h, "balloon" style 2..10): the command 1024 + n (n = 2..10) puts the balloon over
   the actor id with animation n, a row of FIELDSTG_triggerAnims the game's own prompts use (ladder, drop, gauge, exits). The game's handler ignores every
   command but 0x325, 0x326 and 0x327, so no original script is affected. */
#define BALLOON_COMMAND_ANIM_BASE 1024
#define BALLOON_EMOTE_COMMAND_BASE (BALLOON_COMMAND_ANIM_BASE + BALLOON_ANIM_COUNT) /* = SC_EMOTE_COMMAND_BASE (core/stage_codes.h) */

/* A balloon's script commands: 0x325 and 0x327 put it over the actor id with
   animation 0 or 1, 0x326 pops it shut */
void FIELDSTG_balloonCommand(Balloon *task, s32 command, s32 id) {
    if (task != NULL) {
        s32 anim = -1;

        switch (command) {
        case 0x325:
            task->key2 = 0;
            break;
        case 0x327:
            task->key2 = 1;
            break;
        case 0x326:
            task->setState(task, TASK_DONE);
            break;
        default:
            /* host addition: the other animations of the sheet (see above) */
            if (command >= BALLOON_COMMAND_ANIM_BASE + 2 && command < BALLOON_COMMAND_ANIM_BASE + BALLOON_ANIM_COUNT) {
                anim = command - BALLOON_COMMAND_ANIM_BASE;
                if (task->key2 != anim) {
                    task->frame = 0; /* start the new row at its first picture */
                    task->time = 0;
                }
                task->key2 = anim;
            } else if (command >= BALLOON_EMOTE_COMMAND_BASE && pcEmoteFrames(command - BALLOON_EMOTE_COMMAND_BASE) > 0) {
                /* a mod's own balloon: starts at its first picture */
                anim = command - BALLOON_EMOTE_COMMAND_BASE + BALLOON_EMOTE_FIRST;
                if (task->key2 != anim) {
                    task->frame = 0;
                    task->time = pcEmoteTime(anim - BALLOON_EMOTE_FIRST, 0);
                }
                task->key2 = anim;
            }
            break;
        }
        if (command == 0x325 || command == 0x327 || anim >= 0) {
            task->actor = TASK_REGISTRY.funcs.find(FIELD_TASK_ACTOR, id, -1);
        }
    }
}
