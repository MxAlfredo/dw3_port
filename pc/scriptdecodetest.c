/*
 * scriptdecodetest: the battle script decoder (shim/script_decode.c, W37a). Hand-made scripts, no game data: every command kind has its fields, its
 * resolved placeholders (9999, 0x38, the hit sounds) and its place on the clock checked; the decoder walks as many commands as script_mirror's walk does.
 * The 18 scripts of every original fighter are checked against the disc by the Studio's proof (--studio-test-scripts).
 */
#include <stdio.h>
#include <string.h>

#include "shim/script_decode.h"
#include "shim/script_mirror.h"

static int failures;
#define CHECK(c)                                                                                  \
    do {                                                                                          \
        if (!(c)) {                                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                   \
            failures++;                                                                           \
        }                                                                                         \
    } while (0)

#define MAXW 128
typedef struct Script {
    unsigned char b[MAXW * 2];
    int n; /* words */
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
        static const int w_[] = {__VA_ARGS__};         \
        words(s, (int)(sizeof w_ / sizeof w_[0]), w_); \
    } while (0)

static int motionTicks(void *ud, int model, int motion) {
    (void)ud;
    return model == 0 && motion == 14 ? 40 : -1; /* the partner's own motion 14 lasts 40 ticks; anything else is unknown */
}

static int effectTicks(void *ud, int effect) {
    (void)ud;
    return effect == 77 ? 200 : -1;
}

static void sample(Script *s) {
    memset(s, 0, sizeof *s);
    W(s, 3, 1, 9999);                      /* load the technique's sprite effect */
    W(s, 4, 1, 55);                        /* wait for stage 55's motions */
    W(s, 2, 0, 0, 14);                     /* own model: motion 14 */
    W(s, 11, 10);                          /* wait 10 */
    W(s, 2, 3, 0, 100, 200, -300, 20);     /* move the own model (y and z negated by the game) */
    W(s, 2, 0, 0, 0);                      /* wait for the motion: 30 ticks left */
    W(s, 3, 0, 9999, 1, 2, 3);             /* the technique's effect at (1,2,3) */
    W(s, 6, 0, 45, 10, 20, 30, 1, 2, 3);   /* effect model 45 */
    W(s, 5, 0, 0, 3);                      /* camera 3 */
    W(s, 4, 0, 0x38, 4, 4);                /* the technique's stage */
    W(s, 10, 0x62, 0);                     /* a hit sound */
    W(s, 2, 5, 0, 0);                      /* wait for the jump */
    W(s, 3, 0, 77, 0, 0, 0);               /* sprite effect 77 (200 ticks) */
    W(s, 1, 0);                            /* the target's reaction */
    W(s, 255);
}

int main(void) {
    Script s;
    ScriptDecoded d;
    ScriptContext ctx;
    char why[200];
    char whyWalk[200];
    int len;

    sample(&s);
    memset(&ctx, 0, sizeof ctx);
    ctx.script = 5;
    ctx.effect = 123;
    ctx.stage = 33;
    ctx.sound = 57;
    ctx.motionTicks = motionTicks;
    ctx.effectTicks = effectTicks;
    CHECK(scriptDecode(s.b, (size_t)s.n * 2, &ctx, &d, why, sizeof why) == 0);
    len = scriptLength(s.b, (size_t)s.n * 2, whyWalk, sizeof whyWalk);
    CHECK(len == s.n * 2);
    CHECK(d.n == 15);
    CHECK(d.cmd[0].op == SCRIPT_EFFECT && d.cmd[0].sub == 1 && d.cmd[0].id == 123 && d.cmd[0].own == 1);
    CHECK(d.cmd[0].approx & SCRIPT_APPROX_LOAD);
    CHECK(d.cmd[1].op == SCRIPT_STAGE && d.cmd[1].sub == 1 && d.cmd[1].id == 55 && (d.cmd[1].approx & SCRIPT_APPROX_LOAD));
    CHECK(d.cmd[2].op == SCRIPT_MODEL && d.cmd[2].sub == 0 && d.cmd[2].id == 14 && d.cmd[2].model == 0 && d.cmd[2].start == 0);
    CHECK(d.cmd[3].op == SCRIPT_WAIT && d.cmd[3].id == 10 && d.cmd[3].ticks == 10 && d.cmd[3].start == 0);
    CHECK(d.cmd[4].start == 10 && d.cmd[4].hasPos && d.cmd[4].pos[0] == 100 && d.cmd[4].pos[1] == -200 && d.cmd[4].pos[2] == 300 && d.cmd[4].args[5] == 20);
    CHECK(d.cmd[5].start == 10 && d.cmd[5].ticks == 30 && d.cmd[5].approx == 0); /* the motion started at 0 lasts 40 ticks */
    CHECK(d.cmd[6].start == 40 && d.cmd[6].id == 123 && d.cmd[6].own == 1 && d.cmd[6].hasPos && d.cmd[6].pos[2] == 3);
    CHECK(d.cmd[7].op == SCRIPT_EFFECT_MODEL && d.cmd[7].id == 45 && d.cmd[7].pos[1] == -20 && d.cmd[7].pos[2] == -30 && d.cmd[7].rot[1] == -2);
    CHECK(d.cmd[8].op == SCRIPT_CAMERA && d.cmd[8].sub == 0 && d.cmd[8].id == 3);
    CHECK(d.cmd[9].op == SCRIPT_STAGE && d.cmd[9].id == 33 && d.cmd[9].own == 1);
    CHECK(d.cmd[10].op == SCRIPT_SOUND && d.cmd[10].id == 57 && d.cmd[10].own == 1 && (d.cmd[10].approx & SCRIPT_APPROX_HIT));
    CHECK(d.cmd[11].sub == 5 && (d.cmd[11].approx & SCRIPT_APPROX_JUMP) && d.cmd[11].ticks == 0);
    CHECK(d.cmd[12].id == 77 && d.cmd[12].start == 40);
    CHECK(d.cmd[13].op == SCRIPT_HITS && d.cmd[13].sub == 0);
    CHECK(d.cmd[14].op == SCRIPT_END && d.cmd[14].start == 40 && (d.cmd[14].approx & SCRIPT_APPROX_TAIL));
    CHECK(d.endTick == 40 && d.total == 240); /* the sprite effect (200 ticks) from tick 40 outlives the script */
    /* the same words with no context: nothing resolved, the motion's length unknown */
    {
        ScriptDecoded n;

        CHECK(scriptDecode(s.b, (size_t)s.n * 2, NULL, &n, why, sizeof why) == 0);
        CHECK(n.cmd[0].id == 9999 && n.cmd[0].own == 1 && (n.cmd[0].approx & SCRIPT_APPROX_UNRESOLVED));
        CHECK(n.cmd[5].ticks == 0 && (n.cmd[5].approx & SCRIPT_APPROX_MOTION));
        CHECK(n.endTick == 10 && n.total == 10);
        scriptDecodedFree(&n);
    }
    scriptDecodedFree(&d);
    /* an enemy's own side is the models 0x10.. */
    {
        Script e;
        ScriptDecoded n;

        memset(&e, 0, sizeof e);
        W(&e, 2, 0, 0, 14);
        W(&e, 2, 0, 5, 20);
        W(&e, 11, 0);
        W(&e, 0);
        ctx.enemy = 1;
        CHECK(scriptDecode(e.b, (size_t)e.n * 2, &ctx, &n, why, sizeof why) == 0);
        CHECK(n.cmd[0].model == 0x10 && n.cmd[1].model == 0x11 && n.cmd[1].type == 5 && n.cmd[2].ticks == 1 && n.endTick == 1);
        scriptDecodedFree(&n);
    }
    /* a script that does not end is refused with a reason, as scriptLength does */
    {
        ScriptDecoded n;

        CHECK(scriptDecode(s.b, 6, &ctx, &n, why, sizeof why) == -1 && why[0] != '\0');
    }
    if (failures == 0) printf("scriptdecodetest: ok\n");
    return failures != 0;
}
