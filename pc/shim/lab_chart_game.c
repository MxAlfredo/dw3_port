/*
 * The Digimon Lab's chart (the third screen) for every partner, from the game's own state (World Editor W34i): the glue between the lab
 * (src/menus/digimon_lab/) and the pure derivation of lab_chart.h. The lab asks for the recipe table of `table` (the partner number the screen
 * reads), the item its big picture shows and whether a Digimon id has an icon in the lab's picture sheet.
 */
/* game.h declares its own strlen / memcpy: no <string.h> here */
#include "battle/report.h"
#include "engine/digimon_access.h"
#include "engine/partner_access.h"
#undef OVL_NAME
#include "menus/digimon_lab.h"

#include "lab_chart.h"
#include "port_log.h"

typedef char labrecipe_layout[(sizeof(LabRecipe) == sizeof(LabChartRecipe)) ? 1 : -1];

static LabRecipe sChart[LAB_CHART_RECIPES];
static int sTable = -1;
static int sCount = -1;
static int sChecked;
static void checkLabFrames(void);

static int sameBytes(const void *a, const void *b, int n) {
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    int i;

    for (i = 0; i < n; i++) {
        if (x[i] != y[i]) return 0;
    }
    return 1;
}

/* The chart copy the Studio reads must be the game's own: checked once, loudly */
static void checkCopy(void) {
    int p;

    if (sChecked) return;
    sChecked = 1;
    checkLabFrames();
    for (p = 0; p < 8; p++) {
        if (!sameBytes(labChartOriginal(p), STGDGLAB_data.recipes[p], (int)sizeof(LabChartRecipe) * LAB_CHART_RECIPES)) {
            plogLine("lab", "the chart copy of original partner %d (shim/lab_chart_orig.inc) differs from the game's STGDGLAB_recipes%d; fix the copy\n", p, p);
        }
    }
}

static void checkLabFrames(void) {
    int i;

    for (i = 0; STGDGLAB_entries[i].id != 0; i++) {
        if (labChartFrameOf(STGDGLAB_entries[i].id) != STGDGLAB_entries[i].sprite) {
            plogLine("lab", "the picture frame copy of Digimon %d (shim/lab_frames.inc) differs from the game's STGDGLAB_entries; fix the copy\n", (int)STGDGLAB_entries[i].id);
        }
    }
    if (i != labChartFrameCount()) plogLine("lab", "the picture frame copy (shim/lab_frames.inc) has %d entries, the game's table %d; fix the copy\n", labChartFrameCount(), i);
}

static int formId(int ref) {
    return ref >= 1 && ref <= pcDigimonRowCount() ? PC_DIGIMON(ref - 1).id : 0;
}

LabRecipe *pcLabChart(s32 table) {
    const Evolution *list;
    LabChartForm forms[PC_PARTNER_ENTRY_MAX];
    int n, count, i, base, original = table >= 0 && table < PARTNER_COUNT;

    checkCopy();
    if (table < 0 || table >= PC_PARTNER_COUNT) {
        for (i = 0; i < LAB_CHART_RECIPES; i++) {
            sChart[i].needed = 0;
            sChart[i].ids[0] = sChart[i].ids[1] = sChart[i].ids[2] = sChart[i].ids[3] = sChart[i].ids[4] = 0;
        }
        sTable = -1;
        return sChart;
    }
    count = PC_EVOLUTION_COUNT(table);
    if (original && count <= PC_EVOLUTION_ORIG_COUNT) {
        return STGDGLAB_data.recipes[table]; /* the game's own chart, as it is */
    }
    if (table == sTable && count == sCount) {
        return sChart;
    }
    list = PC_EVOLUTION_LIST(table, STFGTREP_evolutions[table < PARTNER_COUNT ? table : 0]);
    for (i = 0, n = 0; i < count && n < PC_PARTNER_ENTRY_MAX; i++) {
        int id = formId(list[i].digimon);

        if (id == 0) continue;
        forms[n].id = id;
        forms[n].source = 0;
        n++;
    }
    for (i = 0, n = 0; i < count && n < PC_PARTNER_ENTRY_MAX; i++) { /* the source of each form: its first requirement that is a form of the list */
        int id = formId(list[i].digimon), k, j;

        if (id == 0) continue;
        for (k = 0; k < 2 && forms[n].source == 0; k++) {
            int need = formId(list[i].needs[k].digimon);

            for (j = 0; need != 0 && j < count; j++) {
                if (formId(list[j].digimon) == need) {
                    forms[n].source = need;
                    break;
                }
            }
        }
        n++;
    }
    base = PC_PARTNER_ART(table);
    if (base < 0 || base >= 8) base = 3;
    i = labChartBuild(original ? table : base, original, forms, n, (LabChartRecipe *)sChart);
    if (i > 0) {
        plogLine("lab", "partner %d: %d form(s) of its evolution list do not fit in the lab's chart (16 recipes of 5)\n", (int)table, i);
    }
    sTable = table;
    sCount = count;
    return sChart;
}

s32 pcLabHasIcon(s32 id) {
    int i;

    for (i = 0; STGDGLAB_entries[i].id != 0; i++) {
        if (STGDGLAB_entries[i].id == id) return 1;
    }
    return 0;
}

/* The Digimon the chart's big picture shows: an original partner's own, a mod partner's first form (0 when that form has no icon: the lab then draws its "?") */
s32 pcLabTableItem(s32 table) {
    int id;

    if (table >= 0 && table < PARTNER_COUNT) return STGDGLAB_tableItems[table];
    if (table < 0 || table >= PC_PARTNER_COUNT) return 0;
    id = formId(PC_PARTNER_ROW(table) + 1);
    return pcLabHasIcon(id) ? id : 0;
}

/* The big picture of a mod partner's chart: its first form's lab picture, else its own portrait's first cell (a 32x32 as well); 0 for neither */
s32 pcLabBigDraw(SpriteDrawer *sprite, s32 table, s32 x, s32 y) {
    if (table >= 0 && table < PARTNER_COUNT) return pcLabPicDraw(sprite, STGDGLAB_tableItems[table], x, y); /* an original patched by a mod */
    if (table < PARTNER_COUNT || table >= PC_PARTNER_COUNT) return 0;
    if (pcLabPicDraw(sprite, formId(PC_PARTNER_ROW(table) + 1), x, y)) return 1;
    return pcPartnerArtDraw(sprite, table, 0, x, y);
}
