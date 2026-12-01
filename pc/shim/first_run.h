#ifndef PC_FIRST_RUN_H
#define PC_FIRST_RUN_H

/*
 * The first-run screen: the start that has to write the readable copies of the player's disc (data/ folder: text, images, raw files,
 * partners, menus, stage objects, cards, sprites; thousands of small files, minutes on a phone) shows what it is doing instead of a black
 * window. The model here is pure (no SDL, no PsyCross; pc/firstruntest.c drives it): the counters, when the screen is due, the texts in
 * English and Spanish, the word wrap and a 5x7 capital-letter font. shim/first_run_ui.c opens the window early, hooks the exporters' ticks
 * (exp_core.h expTick, exp_types.h expProgressSetHook) and draws the model through PsyCross' overlay.
 *
 * The screen only appears once the work has been running for FR_SHOW_AFTER_MS, so a start whose data is up to date (the exporters skip by
 * manifest version) never flashes it.
 */
#include <stddef.h>

#define FR_SHOW_AFTER_MS 500ul /* busy this long before the first drawing */
#define FR_REDRAW_MS 40ul      /* then a frame at most this often (25 per second) */
#define FR_LINE_CAP 128
#define FR_NAME_CAP 48

typedef struct FrModel {
    int spanish;
    int step, steps; /* 0 before the first counted step; steps 0 while the total is not known */
    char name[FR_NAME_CAP];
    long files; /* files the exporters handled so far */
    unsigned long startMs, lastDrawMs;
    int shown;  /* drawn at least once */
} FrModel;

void frInit(FrModel *m, int spanish, unsigned long nowMs);
/* a counted step starts (exp_types.h expProgressStep): n of total, `name` as the exporter table names it ("Partners") */
void frSetStep(FrModel *m, int n, int total, const char *name);
/* the exporters handled one file; `tag` is their log tag ("text", "raw", "partners", ...); a step that has no name yet takes it from the tag */
void frCountFile(FrModel *m, const char *tag);
/* 1 when a frame is due: the work ran FR_SHOW_AFTER_MS, and FR_REDRAW_MS passed since the last frame */
int frShouldDraw(const FrModel *m, unsigned long nowMs);
void frDrawn(FrModel *m, unsigned long nowMs);
/* 0..1 of the counted steps done before the current one; -1 while the total is not known */
float frFraction(const FrModel *m);

const char *frTitle(void);
const char *frHeadline(int spanish);
/* the step's name in the language ("Partners" -> "Compañeros"); unknown names come back as given */
const char *frStepName(const char *name, int spanish);
/* "Step 3 of 8: Partners" / "Paso 3 de 8: Compañeros"; without a count just the name; "" when there is neither */
void frStepLine(const FrModel *m, char *out, int cap);
/* "12345 files" / "12345 archivos" */
void frFilesLine(const FrModel *m, char *out, int cap);

/* UTF-8: the next code point of *p (advanced); 0 at the end. Bad bytes come back as '?' */
unsigned frNext(const char **p);
/* the text broken into at most maxLines lines of at most maxCols characters (words; a longer word is cut). Returns the lines. */
int frWrap(const char *text, int maxCols, char lines[][FR_LINE_CAP], int maxLines);
/* A capital-letter 5x7 glyph: rows[0..6], bit 4 the leftmost column. Lower case maps to upper case. accent: 0 none, 1 acute, 2 tilde, 3 diaeresis
   (drawn above the glyph). Returns 0 when there is no glyph for cp (it draws as a space). */
int frGlyph(unsigned cp, unsigned char rows[7], int *accent);

unsigned long frNowMs(void);

#endif
