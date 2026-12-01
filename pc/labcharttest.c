/*
 * Host test of the Digimon Lab's chart for any partner (World Editor W34i): pc/shim/lab_chart.c. No game, no disc: the ids are the game's own
 * (the original charts' ids) and made-up ids for the "mod" forms.
 *
 * Exit 0: every check held.
 */
#include <stdio.h>
#include <string.h>

#include "shim/lab_chart.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stdout, "labcharttest: FAIL line %d: %s\n", __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

#define MODA 9001
#define MODB 9002
#define MODC 9003
#define MODD 9004

static int count_ids(const LabChartRecipe *r) {
    int i, n = 0;

    for (i = 0; i < LAB_CHART_IDS; i++) {
        n += r->ids[i] != 0;
    }
    return n;
}

/* every id of an original chart, in recipe order, as forms with no source */
static int forms_of(int partner, LabChartForm *out) {
    const LabChartRecipe *c = labChartOriginal(partner);
    int r, i, n = 0;

    for (r = 0; r < LAB_CHART_RECIPES; r++) {
        for (i = 0; i < LAB_CHART_IDS; i++) {
            if (c[r].ids[i] != 0) {
                out[n].id = c[r].ids[i];
                out[n].source = 0;
                n++;
            }
        }
    }
    return n;
}

static int chart_has(const LabChartRecipe *c, int id) {
    int r, i;

    for (r = 0; r < LAB_CHART_RECIPES; r++) {
        for (i = 0; i < LAB_CHART_IDS; i++) {
            if (c[r].ids[i] == id) return 1;
        }
    }
    return 0;
}

int main(void) {
    LabChartForm forms[128];
    LabChartRecipe out[LAB_CHART_RECIPES];
    int p, r, n, left;

    /* the originals: eight charts of the same 44 forms in 14 or 15 recipes; `needed` is the number of ids */
    CHECK(labChartOriginal(-1) == NULL && labChartOriginal(8) == NULL);
    for (p = 0; p < 8; p++) {
        const LabChartRecipe *c = labChartOriginal(p);
        int total = 0;

        CHECK(c != NULL);
        for (r = 0; r < LAB_CHART_RECIPES; r++) {
            CHECK(c[r].needed == count_ids(&c[r]));
            total += count_ids(&c[r]);
        }
        CHECK(total == 44);
    }
    CHECK(labChartOriginal(3)[0].ids[0] != 0 && labChartOriginal(3)[0].needed == 4); /* Agumon's own line first: 4 forms */

    /* an original partner whose list holds only its 44 forms keeps its chart byte for byte */
    for (p = 0; p < 8; p++) {
        n = forms_of(p, forms);
        left = labChartBuild(p, 1, forms, n, out);
        CHECK(left == 0);
        CHECK(memcmp(out, labChartOriginal(p), sizeof(out)) == 0);
    }

    /* an original partner with two forms a mod added: they go in empty recipes, nothing else moves */
    n = forms_of(3, forms);
    forms[n].id = MODA;
    forms[n].source = 0;
    forms[n + 1].id = MODB;
    forms[n + 1].source = MODA;
    left = labChartBuild(3, 1, forms, n + 2, out);
    CHECK(left == 0);
    CHECK(chart_has(out, MODA) && chart_has(out, MODB));
    for (r = 0; r < LAB_CHART_RECIPES; r++) {
        const LabChartRecipe *o = &labChartOriginal(3)[r];

        if (count_ids(o) != 0) CHECK(memcmp(&out[r], o, sizeof(*o)) == 0);
    }

    /* a mod partner on base 3: its own forms first (entry points in the order of the list, a form from the last one continues the line), then Agumon's chart */
    n = forms_of(3, forms);
    memmove(forms + 3, forms, sizeof(forms[0]) * (size_t)n);
    forms[0].id = MODA;
    forms[0].source = 0;
    forms[1].id = MODB;
    forms[1].source = 0;
    forms[2].id = MODC;
    forms[2].source = MODB;
    left = labChartBuild(3, 0, forms, n + 3, out);
    CHECK(left == 0);
    CHECK(out[0].ids[0] == MODA && out[0].ids[1] == MODB && out[0].ids[2] == 0 && out[0].needed == 2);
    CHECK(out[1].ids[0] == 0 && out[1].ids[1] == MODC && out[1].needed == 1); /* a form from the line's last form is not part of the entry points' recipe: one column in */
    CHECK(memcmp(&out[2], &labChartOriginal(3)[0], sizeof(out[2])) == 0);      /* then Agumon's chart, empty recipes skipped */
    {
        int total = 0;

        for (r = 0; r < LAB_CHART_RECIPES; r++) total += count_ids(&out[r]);
        CHECK(total == 44 + 3);
    }

    /* a mod partner whose list lacks forms: their ids go, a recipe with none left goes, `needed` is what is left */
    n = forms_of(3, forms);
    {
        int keep = 0, i;
        LabChartForm few[128];

        for (i = 0; i < n; i++) {
            /* drop every form of Agumon's own line (its first recipe) */
            int in_first = 0, k;

            for (k = 0; k < LAB_CHART_IDS; k++) in_first |= labChartOriginal(3)[0].ids[k] == forms[i].id;
            if (!in_first) few[keep++] = forms[i];
        }
        left = labChartBuild(3, 0, few, keep, out);
        CHECK(left == 0);
        CHECK(!chart_has(out, labChartOriginal(3)[0].ids[0]));
        for (r = 0; r < LAB_CHART_RECIPES; r++) CHECK(out[r].needed == count_ids(&out[r]));
        CHECK(memcmp(&out[0], &labChartOriginal(3)[1], sizeof(out[0])) == 0);
    }

    /* more forms than the 16 recipes hold: the rest are counted */
    {
        LabChartForm many[100];
        int i;

        for (i = 0; i < 100; i++) {
            many[i].id = 8000 + i;
            many[i].source = 0;
        }
        left = labChartBuild(3, 0, many, 100, out);
        CHECK(left == 100 - 80);
        for (r = 0; r < LAB_CHART_RECIPES; r++) CHECK(count_ids(&out[r]) == 5 && out[r].needed == 5);
    }

    /* an unknown base gives an empty chart and every form unplaced */
    left = labChartBuild(9, 0, forms, 3, out);
    CHECK(left == 3 && count_ids(&out[0]) == 0);

    if (failures == 0) printf("labcharttest: all checks passed\n");
    return failures != 0;
}
