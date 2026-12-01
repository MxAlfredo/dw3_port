/*
 * Host test of the first-run screen's model (shim/first_run.c): when the screen is due, the step and file counters, the fraction, the texts in
 * both languages, the word wrap and the font.
 *
 * Exit 0: every check held. Exit 1: at least one failed.
 */
#include <stdio.h>
#include <string.h>

#include "shim/first_run.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

int main(void) {
    FrModel m;
    char line[FR_LINE_CAP], lines[8][FR_LINE_CAP];
    unsigned char rows[7];
    int accent, n, i;
    const char *p;

    /* due only after the busy time: an up-to-date start never shows it */
    frInit(&m, 0, 1000);
    CHECK(!frShouldDraw(&m, 1000));
    CHECK(!frShouldDraw(&m, 1000 + FR_SHOW_AFTER_MS - 1));
    CHECK(frShouldDraw(&m, 1000 + FR_SHOW_AFTER_MS));
    frDrawn(&m, 1600);
    CHECK(!frShouldDraw(&m, 1600 + FR_REDRAW_MS - 1));
    CHECK(frShouldDraw(&m, 1600 + FR_REDRAW_MS));

    /* before the first counted step the exporter's tag names the work; the step takes over */
    CHECK(frFraction(&m) < 0.0f);
    frCountFile(&m, "text");
    frCountFile(&m, "text");
    CHECK(m.files == 2 && !strcmp(m.name, "Text"));
    frStepLine(&m, line, sizeof line);
    CHECK(!strcmp(line, "Text"));
    frSetStep(&m, 3, 8, "Partners");
    CHECK(frFraction(&m) > 0.249f && frFraction(&m) < 0.251f);
    frCountFile(&m, "partners");
    CHECK(!strcmp(m.name, "Partners") && m.files == 3);
    frStepLine(&m, line, sizeof line);
    CHECK(!strcmp(line, "Step 3 of 8: Partners"));
    frFilesLine(&m, line, sizeof line);
    CHECK(!strcmp(line, "3 files"));
    frSetStep(&m, 0, 8, "Stage data");
    CHECK(frFraction(&m) == 0.0f);

    /* Spanish */
    frInit(&m, 1, 0);
    frSetStep(&m, 5, 8, "Partners");
    frStepLine(&m, line, sizeof line);
    CHECK(!strcmp(line, "Paso 5 de 8: Compa\xc3\xb1" "eros"));
    CHECK(!strcmp(frStepName("Nothing known", 1), "Nothing known"));
    CHECK(strstr(frHeadline(1), "primera vez") != NULL);
    CHECK(strstr(frHeadline(0), "first time only") != NULL);

    /* wrap: never wider than the columns, no word lost */
    n = frWrap(frHeadline(0), 30, lines, 8);
    CHECK(n >= 3 && n <= 8);
    for (i = 0; i < n; i++) {
        const char *q = lines[i];
        int cols = 0;

        while (frNext(&q) != 0) cols++;
        CHECK(cols <= 30 && cols > 0);
    }
    CHECK(strncmp(lines[0], "Preparing the game data", 23) == 0);
    n = frWrap("ABCDEFGHIJKLMNOP", 5, lines, 8);
    CHECK(n == 4 && !strcmp(lines[0], "ABCDE") && !strcmp(lines[3], "P"));
    CHECK(frWrap("", 10, lines, 8) == 0);

    /* UTF-8 */
    p = "\xc3\xb1" "a";
    CHECK(frNext(&p) == 0xF1 && frNext(&p) == 'a' && frNext(&p) == 0);
    p = "\xff";
    CHECK(frNext(&p) == '?');

    /* the font: every character the texts use has a glyph; the accents ride on the capital */
    CHECK(frGlyph('a', rows, &accent) && accent == 0 && rows[6] == 0x11);
    CHECK(frGlyph(0xF1, rows, &accent) && accent == 2);
    CHECK(frGlyph(0xE1, rows, &accent) && accent == 1);
    CHECK(!frGlyph('~', rows, &accent));
    for (n = 0; n < 2; n++) {
        const char *texts[3];
        int t;

        texts[0] = frHeadline(n);
        texts[1] = frTitle();
        texts[2] = "Paso 12 de 34: Compa\xc3\xb1" "eros Men\xc3\xbas Im\xc3\xa1genes 0123456789 archivos files";
        for (t = 0; t < 3; t++) {
            const char *q = texts[t];
            unsigned cp;

            while ((cp = frNext(&q)) != 0) {
                CHECK(cp == ' ' || frGlyph(cp, rows, &accent));
            }
        }
    }

    if (failures == 0) printf("firstruntest: all checks held\n");
    return failures != 0;
}
