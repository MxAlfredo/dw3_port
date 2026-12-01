/* The Digimon Lab's chart for any partner: see lab_chart.h */
#include <string.h>

#include "lab_chart.h"

#include "lab_chart_orig.inc"

const LabChartRecipe *labChartOriginal(int partner) {
    return partner >= 0 && partner < 8 ? kOriginal[partner] : NULL;
}

#define LC_FORMS_MAX 512

static int recipe_count(const LabChartRecipe *r) {
    int i, n = 0;

    for (i = 0; i < LAB_CHART_IDS; i++) {
        if (r->ids[i] != 0) n++;
    }
    return n;
}

static int chart_has(const LabChartRecipe *chart, int id) {
    int r, i;

    for (r = 0; r < LAB_CHART_RECIPES; r++) {
        for (i = 0; i < LAB_CHART_IDS; i++) {
            if (chart[r].ids[i] == id) return 1;
        }
    }
    return 0;
}

static int list_has(const LabChartForm *forms, int n, int id) {
    int i;

    for (i = 0; i < n; i++) {
        if (forms[i].id == id) return 1;
    }
    return 0;
}

/* The recipes the forms the base lacks make (at most `cap`); the number of forms left out */
static int make_new(const LabChartRecipe *chart, const LabChartForm *forms, int n, LabChartRecipe *out, int cap, int *count) {
    int i, k, left = 0, seen[LC_FORMS_MAX], seenN = 0;
    int own = -1; /* the recipe the entry points go in */

    *count = 0;
    for (i = 0; i < n && i < LC_FORMS_MAX; i++) {
        int id = forms[i].id, src = forms[i].source, placed = 0, r;

        if (id <= 0 || chart_has(chart, id)) continue;
        for (k = 0; k < seenN; k++) {
            if (seen[k] == id) break;
        }
        if (k < seenN) continue; /* a form twice in the list */
        seen[seenN++] = id;
        if (src <= 0 || src == id || !list_has(forms, n, src)) {
            if (own < 0 || recipe_count(&out[own]) >= LAB_CHART_IDS) {
                if (*count >= cap) {
                    left++;
                    continue;
                }
                own = (*count)++;
                memset(&out[own], 0, sizeof(out[own]));
            }
            out[own].ids[recipe_count(&out[own])] = (short)id;
            out[own].needed = (short)recipe_count(&out[own]);
            continue;
        }
        for (r = 0; r < *count && !placed; r++) {
            int c = 0, last = -1, j;

            for (j = 0; j < LAB_CHART_IDS; j++) {
                if (out[r].ids[j] != 0) {
                    last = j;
                    c++;
                }
            }
            if (last >= 0 && last + 1 < LAB_CHART_IDS && out[r].ids[last] == src && r != own) {
                out[r].ids[last + 1] = (short)id;
                out[r].needed = (short)recipe_count(&out[r]);
                placed = 1;
            }
            (void)c;
        }
        if (placed) continue;
        if (*count >= cap) {
            left++;
            continue;
        }
        memset(&out[*count], 0, sizeof(out[*count]));
        out[*count].ids[1] = (short)id;
        out[*count].needed = 1;
        (*count)++;
    }
    return left;
}

int labChartBuild(int base, int isOriginal, const LabChartForm *forms, int n, LabChartRecipe out[LAB_CHART_RECIPES]) {
    const LabChartRecipe *orig = labChartOriginal(base);
    LabChartRecipe fresh[LAB_CHART_RECIPES];
    int r, k, newCount = 0, left, o = 0;

    memset(out, 0, sizeof(LabChartRecipe) * LAB_CHART_RECIPES);
    if (orig == NULL) return n > 0 ? n : 0;
    if (isOriginal) {
        int free_slots = 0;

        memcpy(out, orig, sizeof(LabChartRecipe) * LAB_CHART_RECIPES);
        for (r = 0; r < LAB_CHART_RECIPES; r++) {
            if (recipe_count(&out[r]) == 0) free_slots++;
        }
        left = make_new(orig, forms, n, fresh, LAB_CHART_RECIPES, &newCount);
        for (r = 0, k = 0; r < LAB_CHART_RECIPES && k < newCount; r++) {
            if (recipe_count(&out[r]) == 0) out[r] = fresh[k++];
        }
        for (; k < newCount; k++) left += recipe_count(&fresh[k]);
        (void)free_slots;
        return left;
    }
    left = make_new(orig, forms, n, fresh, LAB_CHART_RECIPES, &newCount);
    for (k = 0; k < newCount && o < LAB_CHART_RECIPES; k++) out[o++] = fresh[k];
    for (; k < newCount; k++) left += recipe_count(&fresh[k]);
    for (r = 0; r < LAB_CHART_RECIPES; r++) {
        LabChartRecipe kept = orig[r];
        int i, any = 0;

        for (i = 0; i < LAB_CHART_IDS; i++) {
            if (kept.ids[i] != 0 && !list_has(forms, n, kept.ids[i])) kept.ids[i] = 0;
            if (kept.ids[i] != 0) any = 1;
        }
        if (!any) continue;
        kept.needed = (short)recipe_count(&kept);
        if (o < LAB_CHART_RECIPES) {
            out[o++] = kept;
        } else {
            left += recipe_count(&kept);
        }
    }
    return left;
}

#include "lab_frames.inc"

int labChartFrameOf(int digimonId) {
    int i;

    for (i = 0; i < (int)(sizeof kFrames / sizeof kFrames[0]); i++) {
        if (kFrames[i][0] == digimonId) return kFrames[i][1];
    }
    return -1;
}

int labChartFrameCount(void) {
    return (int)(sizeof kFrames / sizeof kFrames[0]);
}

int labChartFrameAt(int i, int *digimonId) {
    if (i < 0 || i >= labChartFrameCount()) return -1;
    if (digimonId != NULL) *digimonId = kFrames[i][0];
    return kFrames[i][1];
}
