#ifndef PC_LAB_CHART_H
#define PC_LAB_CHART_H

/*
 * The Digimon Lab's chart ("Tabla de digievolución", the lab's third screen) for any partner (World Editor W34i, L229-L231).
 *
 * What the original is. STGDGLAB_data.recipes[partner] is one chart per original partner: 16 recipes (4 rows of 4) {needed, ids[5]}. A recipe is
 * one LINE of forms in the game's own tree (Greymon, MetalGreymon, WarGreymon, Omnimon; Kyubimon, Taomon, Sakuyamon; ...): `ids` are the forms'
 * Digimon ids in the order of the line, 0 is an empty column (a line that branches off a form shown in the recipe before starts one column in);
 * `needed` is how many of the ids the partner must own (in the 8 originals it is always the number of ids). The screen shows a recipe only once the
 * partner owns its first id, a row is complete when every recipe of it is. The eight charts are the same 15 lines of the same 44 forms (a partner's
 * own line first, the rest in a different order and offset for each): the chart is a map of the game's tree, NOT a derivation of the partner's
 * evolution list (the lists link far more forms than the lines show).
 *
 * What the port does. An original partner keeps its chart byte for byte. A partner a mod adds takes the chart of its base original partner (the one
 * whose art it borrows) and
 *   - drops the ids of the forms its evolution list does not hold (a recipe with none left is dropped, `needed` counts what is left);
 *   - adds the forms of its list that no original line holds (the mod's own forms): the forms with no source in the list (its entry points) go in a
 *     line of their own in the order of the list, five to a recipe; a form whose source is the last form of a recipe the new forms made
 *     continues it (the entry points' own line excepted), any other starts a recipe one column in (the gap stands for its source). The new recipes come first, as the originals put the
 *     partner's own line first, then the base's, four to a row.
 * An original partner whose list a mod extended gets the extra forms the same way, in the chart's empty recipes (its own recipes do not move).
 * Forms that do not fit in the 16 recipes are counted in `dropped` (the lab cannot show more).
 *
 * The functions are pure (no game state, no disc): the game (src/menus/digimon_lab/lab.c) and the Studio's partner editor call the same code.
 */

#define LAB_CHART_RECIPES 16
#define LAB_CHART_IDS 5

typedef struct LabChartRecipe { /* the layout of LabRecipe (menus/digimon_lab.h) */
    short needed;
    short ids[LAB_CHART_IDS];
} LabChartRecipe;

/* One form of a partner's evolution list: its Digimon id and the id of its first requirement (0 for none; a requirement that is not a form of the
   list counts as none too) */
typedef struct LabChartForm {
    int id;
    int source;
} LabChartForm;

/* The chart of original partner 0..7 (the copy of the game's), NULL otherwise */
const LabChartRecipe *labChartOriginal(int partner);

/* Builds the chart of a partner into out[16]. `base` is the original partner whose chart it starts from (0..7); `isOriginal` 1 keeps that chart as it is
   and only adds the forms it lacks to its empty recipes, 0 builds a mod partner's (above). forms[0..n) is the list in the game's order. Returns how
   many forms did not fit (0 for all shown). */
int labChartBuild(int base, int isOriginal, const LabChartForm *forms, int n, LabChartRecipe out[LAB_CHART_RECIPES]);

/* The frame of the lab's own picture sheet (lab_sheet.h) of an original Digimon id, -1 for an id the sheet has none of (a form a mod adds); the 49 ids
   are STGDGLAB_entries'. labChartFrameAt walks them (the frame of the i-th, its id in *digimonId). */
int labChartFrameOf(int digimonId);
int labChartFrameCount(void);
int labChartFrameAt(int i, int *digimonId);

#endif
