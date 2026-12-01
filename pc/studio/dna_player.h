// W37f: the animation of a DNA pair played in the Studio, original or a mod's. The pair's technique plays script 12 of the first form's fighter (the game adds the two forms'
// models and brings the result out); this opens it in the technique player (tech_player.h) as a tab in the middle beside the Map, on the first form's model, with the other form as
// the target. The models the script adds are the originals' (the player draws what it can load, a box for the rest).
#ifndef DW3_STUDIO_DNA_PLAYER_H
#define DW3_STUDIO_DNA_PLAYER_H

#include <string>

#include "stage_browser.h"

extern const char *const kDnaPlayerWindow;

// Asks the Studio to play the pair `a` (the form that casts) + `b` with the pair technique `tech` ("dw3:tech/374"); forms are "dw3:digimon/<id>" or "<mod>:<key>". The panel opens.
void dnaPlayerOpen(const std::string &a, const std::string &b, const std::string &tech);
// What the panel did with the request (the proof reads it): "" until it ran, else the player's total ticks, or a reason.
bool dnaPlayerPlaying(int *ticks, std::string *why);
// Call every frame.
void drawDnaPlayer(const StageBrowser &b);

#endif
