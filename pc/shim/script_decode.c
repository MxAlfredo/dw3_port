/*
 * A battle script as rows on the game's clock: see script_decode.h. The fields and the waits are read from src/battle/battle_mode/battle_script.c
 * (FIGHTSTG_updateBattleScript and the FIGHTSTG_runScript* functions); the command lengths come from script_mirror.c's walk.
 */

#include <stdlib.h>
#include <string.h>

#include "script_decode.h"
#include "script_mirror.h"

#define MODEL_SLOTS 6 /* the partner's 0..2 and the enemy's 0x10..0x12 */

typedef struct Decoder {
    const unsigned char *in;
    ScriptContext ctx;
    ScriptCmd *cmd;
    int n, cap;
    int t;                       /* the tick the next command runs on */
    int motionEnd[MODEL_SLOTS];  /* the tick the motion a model plays is done, -1 when not known */
    int tail;                    /* a sprite effect of unknown length, a jump or a reaction script is started: the end waits for it */
    int effectEnd;               /* the latest end of the sprite effects and jumps whose length is known */
    int jumpEnd;                 /* the tick the jump the script started is done, -1 when none runs or its length is not known (children->jump: one at a time) */
    int failed;
} Decoder;

static int wordAt(const unsigned char *b, size_t i) {
    return (short)(b[2 * i] | (b[2 * i + 1] << 8));
}

/* the model slot (0..5) of a game model number (0..2, 0x10..0x12) */
static int slotOf(int model) {
    return model & 0x10 ? 3 + (model & 3) : model & 3;
}

/* FIGHTSTG_getScriptModel: the model a TYPE names */
static int modelOfType(const Decoder *d, int type) {
    switch (type) {
    case 1: return 0;
    case 2: return 1;
    case 3: return 2;
    case 4: return 0x10;
    case 5: return 0x11;
    case 6: return 0x12;
    default: return d->ctx.enemy ? 0x10 : 0;
    }
}

static void modelCommand(Decoder *d, ScriptCmd *c, size_t base) {
    int cmd = c->sub = wordAt(d->in, base + 1), arg = c->words > 3 ? wordAt(d->in, base + 3) : 0;

    c->type = wordAt(d->in, base + 2);
    c->model = modelOfType(d, c->type);
    switch (cmd) {
    case 0:
        c->id = arg;
        if (arg == 0) { /* waits for the motion that plays */
            int slot = slotOf(c->model);

            if (d->motionEnd[slot] >= 0) {
                c->ticks = d->motionEnd[slot] > d->t ? d->motionEnd[slot] - d->t : 0;
                d->motionEnd[slot] = d->t + c->ticks;
            } else {
                c->approx |= SCRIPT_APPROX_MOTION;
            }
        } else if (arg == 1) {
            d->motionEnd[slotOf(c->model)] = -1; /* the idle motion loops */
        } else {
            int len = d->ctx.motionTicks != NULL ? d->ctx.motionTicks(d->ctx.ud, c->model, arg) : -1;

            d->motionEnd[slotOf(c->model)] = len >= 0 ? d->t + len : -1;
        }
        break;
    case 3:
        c->hasPos = 1;
        c->pos[0] = wordAt(d->in, base + 3);
        c->pos[1] = -wordAt(d->in, base + 4);
        c->pos[2] = -wordAt(d->in, base + 5);
        break;
    case 5:
        c->id = arg;
        if (arg == 0) {
            if (d->jumpEnd >= 0) { /* waits while the jump runs (battle_script.c: state < 2) */
                c->ticks = d->jumpEnd > d->t ? d->jumpEnd - d->t : 0;
            } else {
                c->approx |= SCRIPT_APPROX_JUMP;
            }
        } else {
            int len = d->ctx.jumpTicks != NULL ? d->ctx.jumpTicks(d->ctx.ud, arg) : -1;

            if (len >= 0) { /* the end waits for a jump too */
                d->jumpEnd = d->t + len;
                if (d->jumpEnd > d->effectEnd) d->effectEnd = d->jumpEnd;
            } else {
                d->jumpEnd = -1;
                d->tail = 1;
            }
        }
        break;
    case 6:
        c->id = arg;
        if (d->ctx.script == 12) c->approx |= SCRIPT_APPROX_LOAD; /* waits while the fighter's model file loads */
        break;
    default:
        break;
    }
}

static void effectCommand(Decoder *d, ScriptCmd *c, size_t base) {
    c->sub = wordAt(d->in, base + 1);
    c->id = wordAt(d->in, base + 2);
    if (c->id == 9999) {
        c->own = 1;
        if (d->ctx.effect != SCRIPT_UNKNOWN) c->id = d->ctx.effect;
        else c->approx |= SCRIPT_APPROX_UNRESOLVED;
    }
    if (c->sub == 1) {
        c->approx |= SCRIPT_APPROX_LOAD;
        return;
    }
    c->hasPos = 1;
    c->pos[0] = wordAt(d->in, base + 3);
    c->pos[1] = wordAt(d->in, base + 4);
    c->pos[2] = wordAt(d->in, base + 5);
    {
        int len = d->ctx.effectTicks != NULL ? d->ctx.effectTicks(d->ctx.ud, c->id) : -1;

        if (len >= 0) {
            if (d->t + len > d->effectEnd) d->effectEnd = d->t + len;
        } else {
            d->tail = 1;
        }
    }
}

static void stageCommand(Decoder *d, ScriptCmd *c, size_t base) {
    c->sub = wordAt(d->in, base + 1);
    c->id = wordAt(d->in, base + 2);
    if (c->id == 0x38) {
        c->own = 1;
        if (d->ctx.stage != SCRIPT_UNKNOWN) c->id = d->ctx.stage;
        else c->approx |= SCRIPT_APPROX_UNRESOLVED;
    }
    if (c->sub == 1 && c->id != -1 && c->id != 0) c->approx |= SCRIPT_APPROX_LOAD;
    if (c->id == -1 && c->words == 5) c->approx |= SCRIPT_APPROX_STAGE;
}

static void soundCommand(Decoder *d, ScriptCmd *c, size_t base) {
    c->id = wordAt(d->in, base + 1);
    if (c->id == 0x62 || c->id == 0x63) { /* the hit's sound: the technique's, or 0x38 for a hit of result 3 */
        c->own = 1;
        c->approx |= SCRIPT_APPROX_HIT;
        if (d->ctx.sound != SCRIPT_UNKNOWN) c->id = d->ctx.sound;
        else c->approx |= SCRIPT_APPROX_UNRESOLVED;
    }
}

static void visit(void *ud, size_t base, int op, size_t words) {
    Decoder *d = ud;
    ScriptCmd *c;
    size_t i;

    if (d->failed) return;
    if (d->n == d->cap) {
        int cap = d->cap != 0 ? d->cap * 2 : 32;
        ScriptCmd *grown = realloc(d->cmd, (size_t)cap * sizeof *grown);

        if (grown == NULL) {
            d->failed = 1;
            return;
        }
        d->cmd = grown;
        d->cap = cap;
    }
    c = &d->cmd[d->n++];
    memset(c, 0, sizeof *c);
    c->word = (int)base;
    c->words = (int)words;
    c->op = op == 255 ? SCRIPT_END : op; /* 0 and 255 are the same closing command */
    c->type = -1;
    c->model = -1;
    c->id = -1;
    c->start = d->t;
    for (i = 1; i < words && i - 1 < SCRIPT_MAX_ARGS; i++) c->args[c->nargs++] = wordAt(d->in, base + i);
    switch (op) {
    case SCRIPT_HITS:
        c->sub = c->nargs > 0 ? c->args[0] : 0;
        if (c->sub == 0 || c->sub == 5) d->tail = 1; /* the other side's script plays */
        break;
    case SCRIPT_MODEL:
        modelCommand(d, c, base);
        break;
    case SCRIPT_EFFECT:
        effectCommand(d, c, base);
        break;
    case SCRIPT_STAGE:
        stageCommand(d, c, base);
        break;
    case SCRIPT_CAMERA:
        c->sub = wordAt(d->in, base + 2);
        c->id = c->sub == 0 ? wordAt(d->in, base + 3) : -1;
        break;
    case SCRIPT_EFFECT_MODEL:
        c->sub = wordAt(d->in, base + 1);
        c->id = wordAt(d->in, base + 2);
        if (c->sub == 1) {
            c->approx |= SCRIPT_APPROX_LOAD;
        } else {
            c->hasPos = 1;
            c->pos[0] = wordAt(d->in, base + 3);
            c->pos[1] = -wordAt(d->in, base + 4);
            c->pos[2] = -wordAt(d->in, base + 5);
            c->rot[0] = wordAt(d->in, base + 6);
            c->rot[1] = -wordAt(d->in, base + 7);
            c->rot[2] = -wordAt(d->in, base + 8);
        }
        break;
    case SCRIPT_FADE:
        c->sub = wordAt(d->in, base + 1);
        c->id = wordAt(d->in, base + 2);
        break;
    case SCRIPT_SOUND:
        soundCommand(d, c, base);
        break;
    case SCRIPT_WAIT:
        c->id = wordAt(d->in, base + 1);
        c->ticks = c->id > 1 ? c->id : 1; /* the game counts the wait down from the next frame: a wait of N is N ticks, and never fewer than 1 */
        break;
    default:
        break;
    }
    d->t += c->ticks;
}

int scriptDecode(const unsigned char *in, size_t avail, const ScriptContext *ctx, ScriptDecoded *out, char *why, size_t whyCap) {
    Decoder d;
    int i, len;

    memset(out, 0, sizeof *out);
    memset(&d, 0, sizeof d);
    d.in = in;
    if (ctx != NULL) d.ctx = *ctx;
    else {
        d.ctx.script = -1;
        d.ctx.effect = d.ctx.stage = d.ctx.sound = SCRIPT_UNKNOWN;
    }
    for (i = 0; i < MODEL_SLOTS; i++) d.motionEnd[i] = -1;
    d.jumpEnd = -1;
    len = scriptWalk(in, avail, visit, &d, why, whyCap);
    if (len < 0 || d.failed || d.n == 0) {
        free(d.cmd);
        if (len >= 0 && why != NULL && whyCap > 0) strncpy(why, "out of memory", whyCap - 1), why[whyCap - 1] = '\0';
        return -1;
    }
    out->cmd = d.cmd;
    out->n = d.n;
    out->endTick = d.cmd[d.n - 1].start;
    out->total = d.effectEnd > out->endTick ? d.effectEnd : out->endTick;
    if (d.tail) d.cmd[d.n - 1].approx |= SCRIPT_APPROX_TAIL;
    for (i = 0; i < d.n; i++) out->approx |= d.cmd[i].approx;
    return 0;
}

void scriptDecodedFree(ScriptDecoded *d) {
    free(d->cmd);
    memset(d, 0, sizeof *d);
}
