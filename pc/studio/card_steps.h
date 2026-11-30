// The steps of a card's effect script by name (the cases of CARDGAME_runEffectStep, effect_script.c); see card_steps.cpp.
#ifndef DW3_STUDIO_CARD_STEPS_H
#define DW3_STUDIO_CARD_STEPS_H

#include <string>
#include <vector>

// What step 0..174 does, in the UI language ("Pause (45 frames)"); "" for a number the game has no step for.
std::string cardStepName(long step);
// "4 Start a loop (x3), 18 Play a card (side 0)": the steps of a script (a comma list of numbers) each with its name, one per line; "" when empty.
std::string cardScriptNames(const std::string &commaList);
// Every step name the table holds, so the strings check reads them.
std::vector<std::string> cardStepNamesForTest();

#endif
