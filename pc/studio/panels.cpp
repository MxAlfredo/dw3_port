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
#include "effects_ui.h"
#include "dna_player.h"
#include "story_guide.h"
#include "battle_browser.h"

namespace {
bool gOpen[PANEL_COUNT] = {true, true, true, true, true, true, true, false, false, false, false, false, true, true, true, true, true}; // the Story guide, the Mechanics guide, the 3D model, the Effects and the DNA animation start closed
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
    case PANEL_EFFECTS: return kEffectsWindow;
    case PANEL_DNA: return kDnaPlayerWindow;
    case PANEL_BATTLE: return kBattleBrowserWindow;
    case PANEL_SLOTS: return kSlotsWindow;
    case PANEL_TECHS: return kTechniquesWindow;
    case PANEL_MODELFORM: return kModelFormWindow;
    case PANEL_STAGE: return kStageWindow;
    default: return kProblemsWindow;
    }
}

bool &panelOpen(Panel p) { return gOpen[p]; }

unsigned panelMask() {
    unsigned mask = 0;
    for (int i = 0; i < PANEL_COUNT; i++)
        if (gOpen[i]) mask |= 1u << i;
    return mask;
}

void setPanelMask(unsigned mask) {
    for (int i = 0; i < PANEL_COUNT; i++) gOpen[i] = (mask >> i & 1u) != 0;
}
