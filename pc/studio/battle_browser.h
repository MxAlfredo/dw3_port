// The Battle browser (W38b, S28): the left dock of the Battle workspace, a compact tree of everything in 3D the game and the active mods have: Digimon (fighter models), Techniques, Sprite
// effects, Effect models, DNA animations and Battle stages. Each kind comes from the data its own module already reads (the content index for Digimon and techniques, the effect registries, the
// DNA pairs, the stage table): this is a view, not a second index. A click selects into the Inspector; a double-click (or Enter, or the context menu's Open) opens the item's document in
// the centre. The row model (drawBrowserRow, content_browser.h) is the one the other browsers will share (W38c).
#ifndef DW3_STUDIO_BATTLE_BROWSER_H
#define DW3_STUDIO_BATTLE_BROWSER_H

#include <string>

#include "stage_browser.h"

extern const char *const kBattleBrowserWindow;

enum class BattleKind { Digimon, Technique, SpriteEffect, EffectModel, DnaAnimation, Stage };

// Draws the dock (call every frame; nothing is drawn outside Battle or while it is closed).
void drawBattleBrowser(StageBrowser &b);

// How many items of each kind there are (every source, no search or filter).
struct BattleCounts {
    int digimon = 0, techniques = 0, spriteEffects = 0, effectModels = 0, dnaAnimations = 0, stages = 0;
};
BattleCounts battleBrowserCounts(const StageBrowser &b);

// What a double-click on the item does (the proof calls it): selects it into the Inspector and opens its document. `source` is "" for the game's, else the mod; `key` is the content key
// (a Digimon's model entry, a technique's), the effect id or name, the effect model id or name, the DNA pair's index or record, the stage number. False when there is no such item.
bool battleBrowserOpen(StageBrowser &b, BattleKind kind, const std::string &source, const std::string &key);

// The Start tab's list of the items opened in this session (a click opens one again); `wrap` is the width of the tab's text column.
void battleDrawStartList(float wrap);

#endif
