// Which panels are shown; see panels.h.
#include "panels.h"

#include "asset_grid.h"
#include "flags_panel.h"
#include "inspector.h"
#include "scene_tree.h"
#include "map_view.h"
#include "problems_panel.h"
#include "stage_browser.h"
#include "mechanics.h"
#include "model_ui.h"
#include "story_guide.h"

namespace {
bool gOpen[PANEL_COUNT] = {true, true, true, true, true, true, true, false, false, false}; // the Story guide, the Mechanics guide and the 3D model start closed
}

const char *panelTitle(Panel p) {
    switch (p) {
    case PANEL_MODS: return kTreeWindow;
    case PANEL_MAP: return kMapWindow;
    case PANEL_SCENE: return kSceneWindow;
    case PANEL_INSPECTOR: return kInspectorWindow;
    case PANEL_FLAGS: return kFlagsWindow;
    case PANEL_ASSETS: return kAssetsWindow;
    case PANEL_STORY: return kStoryWindow;
    case PANEL_MECHANICS: return kMechanicsWindow;
    case PANEL_MODEL3D: return kModelWindow;
    default: return kProblemsWindow;
    }
}

bool &panelOpen(Panel p) { return gOpen[p]; }

void showAllPanels() {
    for (int i = 0; i < PANEL_STORY; i++) gOpen[i] = true;
}
