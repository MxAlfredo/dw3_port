/* The first-run screen's drawing: PsyCross' overlay shapes over a cleared frame. See first_run_ui.h */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psx/libgpu.h>

#include <PsyX/PsyX_overlay.h>
#include <PsyX/PsyX_public.h>

#include "exp_core.h"
#include "exp_types.h"
#include "first_run.h"
#include "first_run_ui.h"
#include "host.h"
#include "options_language.h"

static FrModel sModel;
static int sOpen, sFrames, sInFrame;
static const char *sShotPrefix;

static void rect(int kind, float x, float y, float w, float h, float r, float g, float b, float a) {
    PsyXOverlayShape s;

    memset(&s, 0, sizeof s);
    s.kind = kind;
    s.x = x;
    s.y = y;
    s.w = w;
    s.h = h;
    s.r = r;
    s.g = g;
    s.b = b;
    s.a = a;
    PsyX_OverlayShape(&s);
}

static void glyphShape(const unsigned char rows[7], float x, float y, float cell, float r, float g, float b) {
    PsyXOverlayShape s;

    memset(&s, 0, sizeof s);
    s.kind = PSYX_SHAPE_GLYPH;
    s.x = x;
    s.y = y;
    s.w = 5.0f * cell;
    s.h = 7.0f * cell;
    s.r = r;
    s.g = g;
    s.b = b;
    s.a = 1.0f;
    memcpy(s.rows, rows, 7);
    PsyX_OverlayShape(&s);
}

static int textCols(const char *t) {
    int n = 0;

    while (frNext(&t) != 0) n++;
    return n;
}

/* one line of text, its left edge at x, its top at y; cell is one font pixel in window pixels */
static void drawText(const char *t, float x, float y, float cell, float r, float g, float b) {
    unsigned cp;

    while ((cp = frNext(&t)) != 0) {
        unsigned char rows[7], mark[7];
        int accent;

        if (frGlyph(cp, rows, &accent)) {
            glyphShape(rows, x, y, cell, r, g, b);
            if (accent) {
                memset(mark, 0, sizeof mark);
                if (accent == 1) {
                    mark[0] = 0x02;
                    mark[1] = 0x04;
                } else if (accent == 2) {
                    mark[0] = 0x09;
                    mark[1] = 0x16;
                } else {
                    mark[1] = 0x0A;
                }
                glyphShape(mark, x, y - 2.0f * cell, cell, r, g, b);
            }
        }
        x += 6.0f * cell;
    }
}

static void drawCentered(const char *t, float cx, float y, float cell, float r, float g, float b) {
    drawText(t, cx - (float)textCols(t) * 6.0f * cell * 0.5f, y, cell, r, g, b);
}

static void overlay(void) {
    int w, h, i, n;
    float cell, cx, y, bx, bw, bh, frac, t;
    char line[FR_LINE_CAP], lines[8][FR_LINE_CAP];
    int cols;

    PsyX_GetScreenSize(&w, &h);
    if (w <= 0 || h <= 0) return;
    cell = (float)w / 280.0f;
    if ((float)h / 190.0f < cell) cell = (float)h / 190.0f;
    if (cell < 1.0f) cell = 1.0f;
    cx = (float)w * 0.5f;
    cols = (int)((float)w * 0.9f / (6.0f * cell));
    n = frWrap(frHeadline(sModel.spanish), cols, lines, 8);
    /* the block's height in cells: title 14, gap 10, lines 10 each, gap 12, step 10, bar 6, gap 8, files 10 */
    y = ((float)h - (14.0f + 10.0f + 10.0f * (float)n + 12.0f + 10.0f + 6.0f + 8.0f + 10.0f) * cell) * 0.5f;
    drawCentered(frTitle(), cx, y, cell * 2.0f, 1.0f, 0.82f, 0.30f);
    y += 24.0f * cell;
    for (i = 0; i < n; i++) {
        drawCentered(lines[i], cx, y, cell, 0.90f, 0.92f, 0.97f);
        y += 10.0f * cell;
    }
    y += 12.0f * cell;
    frStepLine(&sModel, line, (int)sizeof line);
    drawCentered(line, cx, y, cell, 0.70f, 0.85f, 1.0f);
    y += 10.0f * cell;
    bw = (float)w * 0.7f;
    bx = cx - bw * 0.5f;
    bh = 6.0f * cell;
    rect(PSYX_SHAPE_PILL, bx, y, bw, bh, 0.22f, 0.25f, 0.34f, 1.0f);
    frac = frFraction(&sModel);
    if (frac > 0.0f) {
        float fw = bw * frac;

        if (fw < bh) fw = bh;
        rect(PSYX_SHAPE_PILL, bx, y, fw, bh, 0.30f, 0.75f, 0.45f, 1.0f);
    }
    /* the step in progress has no count of its own: a light moving over the bar says it is working */
    t = (float)((frNowMs() - sModel.startMs) % 1600ul) / 1600.0f;
    t = t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f;
    rect(PSYX_SHAPE_PILL, bx + (bw - bw * 0.18f) * t, y, bw * 0.18f, bh, 1.0f, 1.0f, 1.0f, 0.30f);
    y += bh + 8.0f * cell;
    frFilesLine(&sModel, line, (int)sizeof line);
    drawCentered(line, cx, y, cell, 0.55f, 0.60f, 0.70f);
}

static void saveShot(void) {
    char path[1100];
    int w, h;

    if (sShotPrefix == NULL || sFrames % 60 != 1) return;
    PsyX_GetScreenSize(&w, &h);
    snprintf(path, sizeof path, "%s_%d.png", sShotPrefix, sFrames / 60);
    PsyX_OverlayRun(); /* the picture is read before PsyX_EndScene would draw the overlay */
    pcSaveShot(path, w, h);
    fprintf(stderr, "first-run: frame %d saved to %s\n", sFrames, path);
}

static void frDrawFrame(void) {
    DRAWENV env;
    DISPENV disp;

    SetDefDrawEnv(&env, 0, 0, 320, 240);
    env.isbg = 1;
    env.r0 = 14;
    env.g0 = 18;
    env.b0 = 38;
    PutDrawEnv(&env);
    SetDefDispEnv(&disp, 0, 0, 320, 240);
    PutDispEnv(&disp);
    PsyX_BeginScene(); /* also polls the window's events */
    sFrames++;
    saveShot();
    PsyX_EndScene();
}

static void pump(void) {
    unsigned long now;

    if (!sOpen || sInFrame) return;
    now = frNowMs();
    if (!frShouldDraw(&sModel, now)) return;
    sInFrame = 1;
    frDrawFrame();
    frDrawn(&sModel, frNowMs());
    sInFrame = 0;
}

static void onTick(const char *tag) {
    frCountFile(&sModel, tag);
    pump();
}

static void onStep(int n, int total, const char *label) {
    frSetStep(&sModel, n, total, label);
    pump();
}

void frUiOpen(void) {
    const char *lang = getenv("DW3_FIRSTRUN_LANG");
    int choice, es;

    if (lang != NULL && lang[0] != '\0') {
        es = lang[0] == 'e' && lang[1] == 's';
    } else {
        choice = optLangSystem();
        es = choice == OPT_LANG_ES || choice == OPT_LANG_ES419;
    }
    frInit(&sModel, es, frNowMs());
    sShotPrefix = getenv("DW3_FIRSTRUN_SHOT");
    if (sShotPrefix != NULL && sShotPrefix[0] == '\0') sShotPrefix = NULL;
    sFrames = 0;
    sOpen = 1;
    PsyX_SetOverlayHook(overlay);
    expSetTick(onTick);
    expProgressSetHook(onStep);
}

void frUiClose(void) {
    if (!sOpen) return;
    sOpen = 0;
    expSetTick(NULL);
    expProgressSetHook(NULL);
    PsyX_SetOverlayHook(NULL);
    if (sFrames > 0) fprintf(stderr, "first-run: screen drawn %d frames, %ld files handled\n", sFrames, sModel.files);
}

int frUiFrames(void) { return sFrames; }
