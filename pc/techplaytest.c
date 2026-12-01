/*
 * techplaytest: a decoded battle script played on one clock (shim/tech_play.c, W37c). Hand-made scripts, no game data: the own model's motion, move, jump, show / hide
 * and turn, the sprite effects (at most 8 alive, a start with all busy is lost), the effect models (at most 3, each over when its motion is), the camera (a shot, a view
 * of its own, a cut and a fade) and the hits are checked at chosen ticks. The disc's own scripts are played by the Studio's proof (--studio-test-technique-play).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "shim/script_decode.h"
#include "shim/tech_play.h"

static int failures;
#define CHECK(c)                                                                                  \
    do {                                                                                          \
        if (!(c)) {                                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                   \
            failures++;                                                                           \
        }                                                                                         \
    } while (0)
#define NEAR(a, b) (fabs((a) - (b)) < 1e-6)

#define MAXW 256
typedef struct Script {
    unsigned char b[MAXW * 2];
    int n;
} Script;

static void words(Script *s, int count, const int *w) {
    int i;

    for (i = 0; i < count; i++) {
        s->b[2 * s->n] = (unsigned char)(w[i] & 0xFF);
        s->b[2 * s->n + 1] = (unsigned char)((w[i] >> 8) & 0xFF);
        s->n++;
    }
}
#define W(s, ...)                                      \
    do {                                               \
        const int w_[] = {__VA_ARGS__};         \
        words(s, (int)(sizeof w_ / sizeof w_[0]), w_); \
    } while (0)

static int effectTicks(void *ud, int effect) {
    (void)ud;
    return effect == 7 ? 30 : effect == 8 ? 400 : -1;
}
static int effectModelTicks(void *ud, int id) {
    (void)ud;
    return id == 90 ? 20 : -1;
}
static int jumpOf(void *ud, int kind, int *height, int *speed) {
    (void)ud;
    if (kind != 1 && kind != 4) return -1;
    *height = 1000;
    *speed = kind == 1 ? 128 : 64; /* 32 and 64 ticks */
    return 0;
}
static int jumpTicks(void *ud, int kind) {
    int h, s;

    return jumpOf(ud, kind, &h, &s) == 0 ? 0x1000 / s : -1;
}
static int cameraRow(void *ud, int side, int row, MvView *out) {
    (void)ud;
    if (row > 11) return -1;
    memset(out, 0, sizeof *out);
    out->eye[0] = 100 * side + row;
    out->eye[2] = -1000;
    out->proj = 500;
    return 0;
}

static void context(TechPlayCtx *c, int enemy) {
    memset(c, 0, sizeof *c);
    c->enemy = enemy;
    c->home[0][2] = -5000;
    c->home[0][1] = -100;
    c->homeYaw[0] = 0x800;
    c->home[3][2] = 5000;
    c->home[3][1] = -50;
    c->exists[0] = c->exists[3] = 1;
    c->startView.eye[2] = -2000;
    c->startView.proj = 400;
    c->cameraRow = cameraRow;
    c->effectModelTicks = effectModelTicks;
    c->effectTicks = effectTicks;
    c->jump = jumpOf;
}

static int decode(const Script *s, int enemy, ScriptDecoded *d) {
    ScriptContext sc;
    char why[200] = "";

    memset(&sc, 0, sizeof sc);
    sc.script = 5;
    sc.enemy = enemy;
    sc.effect = sc.stage = sc.sound = SCRIPT_UNKNOWN;
    sc.effectTicks = effectTicks;
    sc.jumpTicks = jumpTicks;
    {
        int r = scriptDecode(s->b, (size_t)s->n * 2, &sc, d, why, sizeof why);

        if (r != 0) printf("decode: %s\n", why);
        return r;
    }
}

int main(void) {
    Script s;
    ScriptDecoded d;
    TechPlayCtx c;
    TechTimeline p;
    const TechFrame *f;
    char why[200];
    int i;

    /* the body: a motion, hide / show, a move over 20 ticks, a turn, a jump the script waits for */
    memset(&s, 0, sizeof s);
    W(&s, 2, 0, 0, 14);                 /* motion 14 */
    W(&s, 11, 5);                       /* wait 5 */
    W(&s, 2, 2, 0);                     /* hide */
    W(&s, 2, 3, 0, 100, 200, -300, 20); /* move to (100, -200, 300) over 20 ticks */
    W(&s, 11, 10);                      /* wait 10 */
    W(&s, 2, 1, 0);                     /* show */
    W(&s, 2, 4, 0, 0, 100, 50, 0);      /* turn */
    W(&s, 2, 5, 0, 1);                  /* jump of kind 1 (32 ticks) */
    W(&s, 2, 5, 0, 0);                  /* wait for it */
    W(&s, 2, 0, 0, 1);                  /* idle */
    W(&s, 255);
    CHECK(decode(&s, 0, &d) == 0);
    CHECK(d.cmd[8].ticks == 32 && !(d.cmd[8].approx & SCRIPT_APPROX_JUMP)); /* the jump's wait is known now */
    context(&c, 0);
    CHECK(techTimelineBuild(&d, &c, &p, why, sizeof why) == 0);
    CHECK(p.n == d.total + 1 && d.endTick == 5 + 10 + 32);
    f = techTimelineFrame(&p, 0);
    CHECK(f->model[0].motion == 14 && f->model[0].visible && NEAR(f->model[0].pos[2], -5000) && f->model[0].rot[1] == 0x800);
    f = techTimelineFrame(&p, 6);
    CHECK(f->model[0].motion == 14 && !f->model[0].visible); /* hidden at tick 5 */
    CHECK(NEAR(f->model[0].pos[0], 5.0 * 100 / 20 * 0 + 100.0 * (6 - 5) / 20)); /* the move began on tick 5 */
    f = techTimelineFrame(&p, 25);
    CHECK(NEAR(f->model[0].pos[0], 100) && NEAR(f->model[0].pos[2], 300)); /* done: the move ends 20 ticks after it began (the jump from tick 15 owns the height) */
    f = techTimelineFrame(&p, 15);
    CHECK(f->model[0].visible && f->model[0].rot[1] == -100 && f->model[0].rot[2] == -50); /* shown and turned (y and z negated) on tick 15 */
    f = techTimelineFrame(&p, 15 + 16);
    CHECK(f->model[0].pos[1] < -200 && f->model[0].pos[1] > -1300); /* in the air, over the move's height */
    f = techTimelineFrame(&p, p.n - 1);
    CHECK(f->model[0].motion == -1); /* the idle motion */
    CHECK(f->model[3].exists && NEAR(f->model[3].pos[2], 5000)); /* the other side stands where it was */
    CHECK(techTimelineFrame(&p, 99999) == f && techTimelineFrame(&p, -4) == &p.frames[0]);
    techTimelineFree(&p);
    scriptDecodedFree(&d);

    /* sprite effects: ten starts of a 30-tick effect on one tick: eight live, two are lost; they end 30 ticks later */
    memset(&s, 0, sizeof s);
    for (i = 0; i < 10; i++) W(&s, 3, 0, 7, i, 0, 100);
    W(&s, 3, 0, 8, 0x10, 0x20, 0x7FFF); /* a screen position (400 ticks) */
    W(&s, 11, 31);
    W(&s, 3, 0, 9, 1, 2, 3); /* an effect the game has but the context does not know: not drawn */
    W(&s, 255);
    CHECK(decode(&s, 0, &d) == 0);
    CHECK(techTimelineBuild(&d, &c, &p, why, sizeof why) == 0);
    CHECK(p.peakSprites == 8 && p.lostSprites == 3);
    f = techTimelineFrame(&p, 0);
    CHECK(f->nSprites == 8 && f->sprites[0].effect == 7 && f->sprites[0].end == 30 && !f->sprites[0].screen);
    f = techTimelineFrame(&p, 29);
    CHECK(f->nSprites == 8);
    f = techTimelineFrame(&p, 30);
    CHECK(f->nSprites == 0); /* the starts that found no free slot never came */
    CHECK(p.notShown & TECH_PLAY_NO_UNKNOWN_EFFECT);
    techTimelineFree(&p);
    scriptDecodedFree(&d);

    /* effect models: four at once, three live, one is lost; each lasts 20 ticks; with a position and a turn as the game takes them */
    memset(&s, 0, sizeof s);
    for (i = 0; i < 4; i++) W(&s, 6, 0, 90, 10 * i, 20, 30, 1, 2, 3);
    W(&s, 11, 25);
    W(&s, 6, 0, 90, 0, 0, 0, 0, 0, 0);
    W(&s, 11, 5);
    W(&s, 255);
    CHECK(decode(&s, 0, &d) == 0);
    CHECK(techTimelineBuild(&d, &c, &p, why, sizeof why) == 0);
    CHECK(p.peakEffectModels == 3 && p.lostEffectModels == 1);
    f = techTimelineFrame(&p, 3);
    CHECK(f->nEffectModels == 3 && NEAR(f->effectModels[1].pos[0], 10) && NEAR(f->effectModels[1].pos[1], -20) && f->effectModels[1].rot[2] == -3);
    CHECK(techTimelineFrame(&p, 20)->nEffectModels == 0 && techTimelineFrame(&p, 25)->nEffectModels == 1);
    techTimelineFree(&p);
    scriptDecodedFree(&d);

    /* the camera: the starting view, a cut to shot 2 (the partner's row 9), a fade to a view of its own over 10 ticks, a shot the fighter has no row for */
    memset(&s, 0, sizeof s);
    W(&s, 11, 4);
    W(&s, 5, 0, 0, 2);
    W(&s, 11, 10);
    W(&s, 5, 10, 1, 1000, 500, 0, 2000, -500, 0, 0, 0, 0, 0, 0, 0, 90, 600); /* time, mode, eye, target, translation, turn, roll, projection */
    W(&s, 11, 20);
    W(&s, 5, 0, 0, 6); /* shot 6: the enemy's row 1 */
    W(&s, 11, 1);
    W(&s, 255);
    CHECK(decode(&s, 0, &d) == 0);
    CHECK(techTimelineBuild(&d, &c, &p, why, sizeof why) == 0);
    f = techTimelineFrame(&p, 3);
    CHECK(f->camera.cmd == -1 && NEAR(f->camera.view.eye[2], -2000) && f->camera.view.proj == 400);
    f = techTimelineFrame(&p, 4);
    CHECK(f->camera.shot == 2 && NEAR(f->camera.view.eye[0], 9) && f->camera.view.proj == 500 && !f->camera.fading);
    f = techTimelineFrame(&p, 14);
    CHECK(f->camera.shot == -1 && f->camera.fading && NEAR(f->camera.view.eye[0], 9)); /* the fade begins */
    f = techTimelineFrame(&p, 19);
    CHECK(f->camera.fading && f->camera.view.eye[0] > 9 && f->camera.view.eye[0] < 1000 && f->camera.view.proj > 500 && f->camera.view.proj < 600 && f->camera.view.roll > 0 && f->camera.view.roll < 90); /* the roll fades too */
    f = techTimelineFrame(&p, 24);
    CHECK(!f->camera.fading && NEAR(f->camera.view.eye[0], 1000) && NEAR(f->camera.view.eye[1], -500) && NEAR(f->camera.view.at[0], 2000) && f->camera.view.proj == 600 && NEAR(f->camera.view.roll, 90) && !f->camera.approx); /* the roll is applied, no longer approximated */
    f = techTimelineFrame(&p, 44);
    CHECK(NEAR(f->camera.view.eye[0], 101) && f->camera.shot == 6 && p.cameraCmds == 3 && NEAR(f->camera.view.roll, 0)); /* a fighter's shot has no roll (battle_camera.c: rz = 0) */
    techTimelineFree(&p);
    scriptDecodedFree(&d);

    /* a view of its own attached to a coordinate with a translation and a turn about y: the eye and the target are taken through it (GsRVIEW2.super) */
    memset(&s, 0, sizeof s);
    W(&s, 5, 0, 1, 100, 0, 0, 100, 0, 1000, 1000, -2000, 3000, 0, 1024, 0, 0, 400);
    W(&s, 11, 1);
    W(&s, 255);
    CHECK(decode(&s, 0, &d) == 0);
    CHECK(techTimelineBuild(&d, &c, &p, why, sizeof why) == 0);
    f = techTimelineFrame(&p, 1);
    /* the turn is a quarter about y (4096 / 4 negated by the script): the eye (100, 0, 0) goes to (0, 0, 100) and the target (100, 0, -1000) to (1000, 0, 100); the translation adds (1000, 2000, -3000) */
    CHECK(f->camera.view.proj == 400 && !f->camera.approx);
    CHECK(NEAR(f->camera.view.eye[0], 1000) && NEAR(f->camera.view.eye[1], 2000) && NEAR(f->camera.view.eye[2], -2900));
    CHECK(NEAR(f->camera.view.at[0], 2000) && NEAR(f->camera.view.at[1], 2000) && NEAR(f->camera.view.at[2], -2900));
    techTimelineFree(&p);
    scriptDecodedFree(&d);

    /* hits, the commands this clock does not play, and an enemy caster's own side */
    memset(&s, 0, sizeof s);
    W(&s, 11, 7);
    W(&s, 1, 0);
    W(&s, 4, 0, 5, 1, 2);
    W(&s, 7, 0, 10);
    W(&s, 10, 3, 0);
    W(&s, 2, 0, 0, 20);
    W(&s, 2, 3, 0, 50, 0, 0, 0);
    W(&s, 255);
    CHECK(decode(&s, 1, &d) == 0);
    context(&c, 1);
    CHECK(techTimelineBuild(&d, &c, &p, why, sizeof why) == 0);
    CHECK(p.hits == 1 && p.hitTick[0] == 7 && p.hitKind[0] == 0);
    CHECK((p.notShown & (TECH_PLAY_NO_FADE | TECH_PLAY_NO_SOUND | TECH_PLAY_NO_REACTION)) == (TECH_PLAY_NO_FADE | TECH_PLAY_NO_SOUND | TECH_PLAY_NO_REACTION));
    /* W37g: the stage command changes the stage at its tick (stage 5), and nothing before it does */
    CHECK(techTimelineFrame(&p, 0)->stage == -1 && techTimelineFrame(&p, 6)->stage == -1 && techTimelineFrame(&p, 7)->stage == 5 && techTimelineFrame(&p, p.n - 1)->stage == 5);
    f = techTimelineFrame(&p, 7);
    CHECK(f->model[3].motion == 20 && NEAR(f->model[3].pos[0], 50) && f->model[3].rot[1] == 0); /* the enemy's own model is slot 3 (0x10) */
    CHECK(!(p.notShown & TECH_PLAY_NO_OTHERS));
    techTimelineFree(&p);
    scriptDecodedFree(&d);

    if (failures == 0) printf("techplaytest: ok\n");
    return failures != 0;
}
