// W37b: the Effects panel: the game's 2D battle effects (sprite effects: the sparks, rings, flashes and numbers a technique's script starts) played in the Studio.
// The list holds every effect id the game has, named by the techniques that use it (TechData.scriptEffect); a picked one plays on a loop with a scrubber, its frame
// count, how many animations it has and what the picture approximates (shim/sprite_fx.h decodes it headless from the game's own files: the sheets, the TIM archives,
// the animations). A sprite-effect row of a technique's script (tech_script.h) opens it here.
#ifndef DW3_STUDIO_EFFECTS_UI_H
#define DW3_STUDIO_EFFECTS_UI_H

#include <string>
#include <vector>

struct StageBrowser;

// The panel's title (View menu, docking).
extern const char *const kEffectsWindow;
// Opens (or brings forward) the panel on sprite effect `id`.
void effectsViewerOpen(int id);
// Opens (or brings forward) the panel on the mod's own effect <mod>:<name> in its editor; false and a reason when it cannot be read.
bool effectsViewerOpenMod(const std::string &mod, const std::string &name, std::string &why);
// Opens the panel on the effect model `sel`: "<mod>:<name>" of a mod's, or "dw3:<id>" for one of the game's (read only).
void effectsViewerOpenModel(const std::string &sel);
// W38c: brings the panel forward and asks for its "New effect" dialog (or the effect model import, with `model`).
void effectsViewerAskNew(bool model);
// The ids of the game's sprite effects (empty without the disc).
const std::vector<int> &effectsGameIds();
// For the screenshots: opens the panel on `id` paused at `tick` (-1: halfway).
void effectsViewerShow(int id, int tick);
void drawEffectsViewer(const StageBrowser &b); // call it every frame (a dockable panel: nothing is drawn while it is closed)
// Frees the picture and the effect; the panel frees them itself when it closes.

// The effect's length in ticks of the game's 60 Hz clock (the script's end waits for it), -1 when the effect cannot be read (no disc, no such effect). Cached.
int effectTicksOf(int id);
// The name the list gives an effect: "Effect 2: Flame Arrow +3" (the techniques that use it), "Effect 1011" for one no technique names.
std::string effectName(int id);

#endif
