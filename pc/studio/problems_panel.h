// The Problems panel: what the mod scan rejected and what coreStageValidate found in the open stage.
// Clicking a problem that names an item ("/slots/2/area/w") selects it and centres the map on it.
#ifndef DW3_STUDIO_PROBLEMS_PANEL_H
#define DW3_STUDIO_PROBLEMS_PANEL_H

#include "stage_view.h"

extern const char *const kProblemsWindow;

// `view` may be null; loadError is why the last stage could not be opened ("" for none).
void drawProblems(StageView *view, const char *loadError);

#endif
