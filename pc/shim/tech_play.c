/*
 * A decoded battle script played tick by tick: see tech_play.h. battle_script.c has the commands, move.c the moves and the jumps, battle_camera.c the camera's fade.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "tech_play.h"

#define PI 3.14159265358979323846
#define MAX_TICKS 20000 /* a script longer than this is refused (the game's longest is under 2000) */

typedef struct Move {
    int active, start, time;
    double from[3], to[3];
} Move;

typedef struct Jump {
    int active, kind, start, ticks;
    double y0, z0, zTravel, height, speed;
    int sign;
} Jump;

typedef struct Sim {
    const TechPlayCtx *ctx;
    TechFrame cur;
    Move move[TECH_PLAY_MODELS];
    Jump jump; /* children->jump: one at a time, and the wait for it is the script's */
    int jumpModel;
    MvView camFrom, camTo;
    int camStart, camTime;
    TechTimeline *out;
} Sim;

int techPlaySlot(int model) { return model & 0x10 ? 3 + (model & 3) : model & 3; }

static double easeSin(double t) { return sin(PI * t / 4096.0); }            /* ease curve 2: half a sine over the jump */
static double easeUp(double t) { return sin(PI * t / 8192.0); }              /* curve 0: a quarter sine, 0 to 1 */
static double easeDown(double t) { return cos(PI * t / 8192.0); }            /* curve 1: the quarter's cosine, 1 to 0 */

static void lerp3(const double *a, const double *b, double f, double *o) {
    int i;

    for (i = 0; i < 3; i++) o[i] = a[i] + (b[i] - a[i]) * f;
}

static void lerpView(const MvView *a, const MvView *b, double f, MvView *o) {
    lerp3(a->eye, b->eye, f, o->eye);
    lerp3(a->at, b->at, f, o->at);
    o->proj = a->proj + (int)((b->proj - a->proj) * f);
    o->roll = a->roll + (b->roll - a->roll) * f;
}

/* RotMatrixYXZ (libgte): the turn about y after the turn about x after the turn about z, the angles 4096 a turn */
static void rotYXZ(const int r[3], double m[9]) {
    double sx = sin(2 * PI * r[0] / 4096.0), cx = cos(2 * PI * r[0] / 4096.0), sy = sin(2 * PI * r[1] / 4096.0), cy = cos(2 * PI * r[1] / 4096.0);
    double sz = sin(2 * PI * r[2] / 4096.0), cz = cos(2 * PI * r[2] / 4096.0);
    const double rx[9] = {1, 0, 0, 0, cx, -sx, 0, sx, cx}, ry[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy}, rz[9] = {cz, -sz, 0, sz, cz, 0, 0, 0, 1};
    double tmp[9];
    int i, j, k;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            tmp[i * 3 + j] = 0;
            for (k = 0; k < 3; k++) tmp[i * 3 + j] += ry[i * 3 + k] * rx[k * 3 + j];
        }
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            m[i * 3 + j] = 0;
            for (k = 0; k < 3; k++) m[i * 3 + j] += tmp[i * 3 + k] * rz[k * 3 + j];
        }
}

static void startMove(Sim *s, int slot, const double to[3], int time, int tick) {
    Move *m = &s->move[slot];

    if (time <= 0) {
        memcpy(s->cur.model[slot].pos, to, sizeof(double) * 3);
        return;
    }
    m->active = 1;
    m->start = tick;
    m->time = time;
    memcpy(m->from, s->cur.model[slot].pos, sizeof m->from);
    memcpy(m->to, to, sizeof m->to);
}

static void startSprite(Sim *s, const ScriptCmd *c, int ci, int tick) {
    int len = s->ctx->effectTicks != NULL ? s->ctx->effectTicks(s->ctx->ud, c->id) : -1;
    TechSprite *sp;

    if (len < 0) {
        s->out->notShown |= TECH_PLAY_NO_UNKNOWN_EFFECT;
        return;
    }
    if (s->cur.nSprites >= TECH_PLAY_SPRITES) { /* all eight busy: the game drops the start */
        s->out->lostSprites++;
        return;
    }
    sp = &s->cur.sprites[s->cur.nSprites++];
    sp->cmd = ci;
    sp->effect = c->id;
    memcpy(sp->pos, c->pos, sizeof sp->pos);
    sp->start = tick;
    sp->end = tick + len;
    sp->screen = c->pos[2] == 0x7FFF || c->pos[2] == -1;
}

static void startEffectModel(Sim *s, const ScriptCmd *c, int ci, int tick) {
    int len = s->ctx->effectModelTicks != NULL ? s->ctx->effectModelTicks(s->ctx->ud, c->id) : -1, i;
    TechEffectModel *e;

    if (len < 0) {
        s->out->notShown |= TECH_PLAY_NO_UNKNOWN_EFFECT;
        return;
    }
    if (s->cur.nEffectModels >= TECH_PLAY_EFFECT_MODELS) {
        s->out->lostEffectModels++;
        return;
    }
    e = &s->cur.effectModels[s->cur.nEffectModels++];
    e->cmd = ci;
    e->id = c->id;
    for (i = 0; i < 3; i++) {
        e->pos[i] = c->pos[i];
        e->rot[i] = c->rot[i];
    }
    e->start = tick;
    e->end = tick + (len > 0 ? len : 1);
}

/* battle_camera.c: a fighter's view (getFighterView) from the camera rows of the side that owns the model; shot 0 is getEnemyView */
static int shotView(Sim *s, int shot, MvView *out) {
    const TechPlayCtx *c = s->ctx;

    if (c->cameraRow == NULL) return -1;
    if (shot >= 1 && shot <= 4) return c->cameraRow(c->ud, 0, shot + 7, out);
    if (shot >= 5 && shot <= 7) return c->cameraRow(c->ud, 1, shot - 5, out);
    return c->cameraRow(c->ud, 0, (c->enemyCameras > 0 ? c->enemyCameras : 3) - 1, out); /* the game reads the partner's row (enemyInfo.cameraCount - 1) */
}

static void currentView(const Sim *s, int tick, MvView *out) {
    if (s->camTime > 0 && tick - s->camStart < s->camTime) lerpView(&s->camFrom, &s->camTo, (double)(tick - s->camStart) / s->camTime, out);
    else *out = s->camTo;
}

static void camera(Sim *s, const ScriptCmd *c, int ci, int tick) {
    MvView to, now;
    int time = c->nargs > 0 ? c->args[0] : 0, shot = -1;

    s->out->cameraCmds++;
    if (c->sub == 1) { /* its own view: position and target (their y and z negated) in the coordinate the view is attached to (GsRVIEW2.super): a turn and a translation */
        double eye[3], at[3], t[3], r[9];
        int rot[3], i;

        eye[0] = c->nargs > 2 ? c->args[2] : 0;
        eye[1] = c->nargs > 3 ? -c->args[3] : 0;
        eye[2] = c->nargs > 4 ? -c->args[4] : 0;
        at[0] = c->nargs > 5 ? c->args[5] : 0;
        at[1] = c->nargs > 6 ? -c->args[6] : 0;
        at[2] = c->nargs > 7 ? -c->args[7] : 0;
        t[0] = c->nargs > 8 ? c->args[8] : 0;
        t[1] = c->nargs > 9 ? -c->args[9] : 0;
        t[2] = c->nargs > 10 ? -c->args[10] : 0;
        rot[0] = c->nargs > 11 ? c->args[11] : 0;
        rot[1] = c->nargs > 12 ? -c->args[12] : 0;
        rot[2] = c->nargs > 13 ? -c->args[13] : 0;
        rotYXZ(rot, r);
        for (i = 0; i < 3; i++) {
            to.eye[i] = r[i * 3] * eye[0] + r[i * 3 + 1] * eye[1] + r[i * 3 + 2] * eye[2] + t[i];
            to.at[i] = r[i * 3] * at[0] + r[i * 3 + 1] * at[1] + r[i * 3 + 2] * at[2] + t[i];
        }
        to.proj = c->nargs > 15 ? c->args[15] : 0;
        to.roll = c->nargs > 14 ? c->args[14] : 0; /* GsRVIEW2.rz: degrees (battle_camera.c shifts it by 12 into the library's 4096 to a degree) */
        /* a turn about x or z tilts the view's "up" (the look-at view has none): not applied */
        s->cur.camera.approx = rot[0] != 0 || rot[2] != 0;
    } else {
        shot = c->id;
        if (shotView(s, shot, &to) != 0) { /* no row for this shot (the fighter has no such camera): the view stays */
            s->out->shotsMissing++;
            return;
        }
        s->cur.camera.approx = 0;
    }
    currentView(s, tick, &now);
    s->camFrom = now;
    s->camTo = to;
    s->camStart = tick;
    s->camTime = time > 0 ? time : 0;
    s->cur.camera.cmd = ci;
    s->cur.camera.shot = shot;
}

static void startJump(Sim *s, int slot, int kind, int distance, int tick) {
    int height, speed;
    Jump *j = &s->jump;
    TechModel *m = &s->cur.model[slot];

    if (s->ctx->jump == NULL || s->ctx->jump(s->ctx->ud, kind, &height, &speed) != 0 || speed <= 0) return;
    memset(j, 0, sizeof *j);
    j->active = 1;
    j->kind = kind;
    j->start = tick;
    j->ticks = (0x1000 + speed - 1) / speed;
    j->height = height;
    j->speed = speed;
    j->y0 = m->pos[1];
    j->z0 = m->pos[2];
    j->sign = slot >= 3 ? -1 : 1; /* the enemy's z travel is mirrored (control->id == 0x10) */
    if (kind == 4) j->zTravel = distance + 0x2800;
    else if (kind == 5) j->zTravel = fabs(m->pos[2] - s->ctx->home[slot][2]);
    j->zTravel *= j->sign;
    s->jumpModel = slot;
}

/* move.c FIGHTSTG_updateJump: the model's height and, for kinds 4 and 5, its z, from the jump's t */
static void stepJump(Sim *s, int tick) {
    Jump *j = &s->jump;
    TechModel *m = &s->cur.model[s->jumpModel];
    const double *home = s->ctx->home[s->jumpModel];
    double t;

    if (!j->active) return;
    t = (double)(tick - j->start + 1) * j->speed;
    if (t >= 0x1000) { /* TASK_DONE: the final place */
        switch (j->kind) {
        case 4:
        case 5:
        case 6:
            m->pos[1] = home[1];
            break;
        default:
            m->pos[1] = 0;
            break;
        }
        if (j->kind == 4) m->pos[2] = home[2] + j->zTravel;
        if (j->kind == 5) m->pos[2] = home[2];
        j->active = 0;
        return;
    }
    switch (j->kind) {
    case 4:
    case 5:
        m->pos[1] = home[1] - j->height * easeSin(t);
        break;
    case 6:
        m->pos[1] = home[1] * easeUp(t);
        break;
    default:
        m->pos[1] = j->y0 * easeDown(t) - j->height * easeSin(t);
        break;
    }
    if (j->kind == 4) m->pos[2] = home[2] + j->zTravel * easeUp(t);
    if (j->kind == 5) m->pos[2] = home[2] + j->zTravel - j->zTravel * easeUp(t);
}

static void modelCmd(Sim *s, const ScriptCmd *c, int tick) {
    int slot = techPlaySlot(c->model);
    TechModel *m = &s->cur.model[slot];
    int own = s->ctx->enemy ? 3 : 0;
    double to[3];

    if (c->type != 0) s->out->notShown |= TECH_PLAY_NO_OTHERS;
    else if (slot != own) s->out->notShown |= TECH_PLAY_NO_OTHERS;
    switch (c->sub) {
    case 0:
        if (c->id >= 2) {
            m->motion = c->id;
            m->motionStart = tick;
        } else if (c->id == 1) {
            m->motion = -1;
            m->motionStart = tick;
        }
        break;
    case 1:
        m->visible = 1;
        break;
    case 2:
        m->visible = 0;
        break;
    case 3:
        to[0] = c->pos[0];
        to[1] = c->pos[1];
        to[2] = c->pos[2];
        startMove(s, slot, to, c->nargs > 5 ? c->args[5] : 0, tick);
        break;
    case 4:
        m->rot[0] = c->nargs > 2 ? c->args[2] : 0;
        m->rot[1] = c->nargs > 3 ? -c->args[3] : 0;
        m->rot[2] = c->nargs > 4 ? -c->args[4] : 0;
        break;
    case 5:
        if (c->id >= 1) startJump(s, slot, c->id, c->nargs > 3 ? c->args[3] : 0, tick);
        break;
    case 6: /* add a model: it stands at its home */
        m->exists = 1;
        m->visible = 1;
        memcpy(m->pos, s->ctx->home[slot], sizeof m->pos);
        m->rot[0] = m->rot[2] = 0;
        m->rot[1] = s->ctx->homeYaw[slot];
        m->motion = -1;
        m->motionStart = tick;
        break;
    case 7:
        startMove(s, slot, s->ctx->home[slot], c->nargs > 2 ? c->args[2] : 0, tick);
        break;
    case 8:
        to[0] = s->ctx->home[slot][0];
        to[1] = s->ctx->home[slot][1];
        to[2] = s->ctx->home[slot][2] + (slot >= 3 ? -0x2800 : 0x2800);
        startMove(s, slot, to, c->nargs > 2 ? c->args[2] : 0, tick);
        break;
    case 9:
        m->exists = 0;
        break;
    default:
        break;
    }
}

static void apply(Sim *s, const ScriptCmd *c, int ci, int tick) {
    TechTimeline *o = s->out;

    switch (c->op) {
    case SCRIPT_HITS:
        if (o->hits < TECH_PLAY_HITS) {
            o->hitTick[o->hits] = tick;
            o->hitKind[o->hits] = c->sub;
            o->hits++;
        }
        o->notShown |= TECH_PLAY_NO_REACTION;
        break;
    case SCRIPT_MODEL:
        modelCmd(s, c, tick);
        break;
    case SCRIPT_EFFECT:
        if (c->sub == 0) startSprite(s, c, ci, tick);
        break;
    case SCRIPT_EFFECT_MODEL:
        if (c->sub == 0) startEffectModel(s, c, ci, tick);
        break;
    case SCRIPT_STAGE:
        if (c->sub == 0 && c->id != -1) s->cur.stage = c->id == 0 ? -1 : c->id; /* a stage change takes effect at its tick (the game fades the old one out and the new one in); mode 1 only loads its motions */
        break;
    case SCRIPT_CAMERA:
        camera(s, c, ci, tick);
        break;
    case SCRIPT_FADE:
        o->notShown |= TECH_PLAY_NO_FADE;
        break;
    case SCRIPT_SOUND:
        o->notShown |= TECH_PLAY_NO_SOUND;
        break;
    default:
        break;
    }
}

static void expire(Sim *s, int tick) {
    int i, k;

    for (i = k = 0; i < s->cur.nSprites; i++)
        if (s->cur.sprites[i].end > tick) s->cur.sprites[k++] = s->cur.sprites[i];
    s->cur.nSprites = k;
    for (i = k = 0; i < s->cur.nEffectModels; i++)
        if (s->cur.effectModels[i].end > tick) s->cur.effectModels[k++] = s->cur.effectModels[i];
    s->cur.nEffectModels = k;
}

int techTimelineBuild(const ScriptDecoded *d, const TechPlayCtx *ctx, TechTimeline *out, char *why, size_t whyCap) {
    Sim s;
    int n, t, ci = 0, i;

    memset(out, 0, sizeof *out);
    if (d == NULL || d->n == 0 || ctx == NULL) {
        if (why != NULL && whyCap > 0) strncpy(why, "nothing to play", whyCap - 1), why[whyCap - 1] = '\0';
        return -1;
    }
    n = (d->total > d->endTick ? d->total : d->endTick) + 1;
    if (n > MAX_TICKS) {
        if (why != NULL && whyCap > 0) strncpy(why, "the script is too long to play", whyCap - 1), why[whyCap - 1] = '\0';
        return -1;
    }
    out->frames = calloc((size_t)n, sizeof *out->frames);
    if (out->frames == NULL) {
        if (why != NULL && whyCap > 0) strncpy(why, "out of memory", whyCap - 1), why[whyCap - 1] = '\0';
        return -1;
    }
    out->n = n;
    memset(&s, 0, sizeof s);
    s.ctx = ctx;
    s.out = out;
    for (i = 0; i < TECH_PLAY_MODELS; i++) {
        TechModel *m = &s.cur.model[i];

        m->exists = ctx->exists[i];
        m->visible = 1;
        memcpy(m->pos, ctx->home[i], sizeof m->pos);
        m->rot[1] = ctx->homeYaw[i];
        m->motion = -1;
    }
    s.camFrom = s.camTo = ctx->startView;
    s.cur.camera.view = ctx->startView;
    s.cur.camera.cmd = -1;
    s.cur.camera.shot = -1;
    s.cur.stage = -1;
    for (t = 0; t < n; t++) {
        while (ci < d->n && d->cmd[ci].start <= t) {
            apply(&s, &d->cmd[ci], ci, t);
            ci++;
        }
        expire(&s, t);
        for (i = 0; i < TECH_PLAY_MODELS; i++) {
            Move *m = &s.move[i];

            if (!m->active) continue;
            if (t - m->start >= m->time) {
                memcpy(s.cur.model[i].pos, m->to, sizeof m->to);
                m->active = 0;
            } else {
                lerp3(m->from, m->to, (double)(t - m->start) / m->time, s.cur.model[i].pos);
            }
        }
        stepJump(&s, t);
        currentView(&s, t, &s.cur.camera.view);
        s.cur.camera.fading = s.camTime > 0 && t - s.camStart < s.camTime;
        out->frames[t] = s.cur;
        if (s.cur.nSprites > out->peakSprites) out->peakSprites = s.cur.nSprites;
        if (s.cur.nEffectModels > out->peakEffectModels) out->peakEffectModels = s.cur.nEffectModels;
    }
    return 0;
}

void techTimelineFree(TechTimeline *p) {
    free(p->frames);
    memset(p, 0, sizeof *p);
}

const TechFrame *techTimelineFrame(const TechTimeline *p, int tick) {
    if (p == NULL || p->frames == NULL || p->n == 0) return NULL;
    if (tick < 0) tick = 0;
    if (tick >= p->n) tick = p->n - 1;
    return &p->frames[tick];
}
