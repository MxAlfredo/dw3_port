// What each step of a card's effect script does. Proven by the code: src/cardgame/card_battle/effect_script.c 193-1190.
// A step in a range is one of a family of cases of the same kind; the card colours the steps name are shown as numbers, nothing in the game's code names them.
#include "card_steps.h"

#include <cstdlib>

#include "i18n.h"

namespace {

struct StepName {
    int lo, hi;
    const char *name;
};

const StepName kSteps[] = {
    {0, 0, TR_NOOP("End of the script")},
    {1, 1, TR_NOOP("Pause (45 frames)")},
    {2, 2, TR_NOOP("Skip 2 steps")},
    {3, 3, TR_NOOP("Start a loop (twice)")},
    {4, 4, TR_NOOP("Start a loop (3 times)")},
    {5, 5, TR_NOOP("Start a loop (5 times)")},
    {6, 6, TR_NOOP("End of the loop")},
    {7, 8, TR_NOOP("Skip steps if the last card was the second side's")},
    {9, 9, TR_NOOP("Skip 9 steps if the hand holds 10 cards or fewer")},
    {10, 10, TR_NOOP("Go back 9 steps if the hand holds more than 10 cards")},
    {11, 11, TR_NOOP("Skip 9 steps if the hand holds 3 cards or fewer")},
    {12, 12, TR_NOOP("Go back 9 steps if the hand holds more than 3 cards")},
    {13, 13, TR_NOOP("Skip 4 steps if the hand holds more than 2 cards")},
    {14, 14, TR_NOOP("Skip 2 steps if the rival still has cards")},
    {15, 15, TR_NOOP("Go back 4 steps if the rival has a card of another colour")},
    {16, 16, TR_NOOP("Skip 5 steps if a slot is free")},
    {17, 17, TR_NOOP("Swap the sides")},
    {18, 18, TR_NOOP("Play a card (first side)")},
    {19, 19, TR_NOOP("Play a card (second side)")},
    {20, 20, TR_NOOP("Deal 6 cards")},
    {21, 21, TR_NOOP("Attack (first side)")},
    {22, 22, TR_NOOP("Attack (second side)")},
    {23, 24, TR_NOOP("Discard the slots")},
    {25, 26, TR_NOOP("Show the total")},
    {27, 27, TR_NOOP("Swap the totals")},
    {28, 29, TR_NOOP("End the round")},
    {30, 35, TR_NOOP("Add to the value of a colour")},
    {36, 40, TR_NOOP("Take 2 off one of the rival's colours")},
    {41, 41, TR_NOOP("Empty the colour values")},
    {42, 42, TR_NOOP("Remember the last card")},
    {43, 46, TR_NOOP("Close or open a panel")},
    {47, 49, TR_NOOP("Show a message")},
    {50, 61, TR_NOOP("Mark cards (deck, hand, discards, colour slots)")},
    {62, 65, TR_NOOP("Discard the chosen or the previous card")},
    {66, 66, TR_NOOP("Take a card from the hand")},
    {67, 67, TR_NOOP("Take a card from the discards")},
    {68, 68, TR_NOOP("Return the discards to the deck")},
    {69, 69, TR_NOOP("Draw 2 cards")},
    {70, 70, TR_NOOP("Draw up to 3 cards")},
    {71, 71, TR_NOOP("Draw 6 cards")},
    {72, 72, TR_NOOP("Draw the marked cards")},
    {73, 73, TR_NOOP("Discard the hand")},
    {74, 75, TR_NOOP("Choose a card")},
    {76, 76, TR_NOOP("Remove the marked slots")},
    {77, 78, TR_NOOP("Walk through the marked slots")},
    {79, 85, TR_NOOP("Put a card in a slot")},
    {86, 86, TR_NOOP("Move the hand to a slot")},
    {87, 87, TR_NOOP("Flip a card")},
    {88, 89, TR_NOOP("Wait for the effects")},
    {90, 90, TR_NOOP("Add up the totals")},
    {91, 92, TR_NOOP("Mark the target slots")},
    {93, 93, TR_NOOP("Count the values")},
    {94, 105, TR_NOOP("Move the marked slots")},
    {106, 111, TR_NOOP("Fade")},
    {112, 130, TR_NOOP("Choose from a set with a filter")},
    {131, 132, TR_NOOP("Choose the previous card")},
    {133, 140, TR_NOOP("Mark slots and ask for a card of the table")},
    {141, 141, TR_NOOP("The player chooses a card of the table")},
    {142, 149, TR_NOOP("Show the target slots of one type")},
    {150, 151, TR_NOOP("Choose a card from the next side's hand")},
    {152, 152, TR_NOOP("Yes or no question")},
    {153, 156, TR_NOOP("Choose cards from the hand or the discards")},
    {157, 157, TR_NOOP("The computer chooses")},
    {158, 158, TR_NOOP("Final count")},
    {159, 166, TR_NOOP("Message of a step")},
    {167, 167, TR_NOOP("Draw lots for who starts")},
    {168, 168, TR_NOOP("Look at the table")},
    {169, 174, TR_NOOP("Choose a card (player, computer, deck or table)")},
};

} // namespace

std::string cardStepName(long step) {
    for (const StepName &s : kSteps)
        if (step >= s.lo && step <= s.hi) return tr(s.name);
    return "";
}

std::string cardScriptNames(const std::string &list) {
    std::string out;
    const char *p = list.c_str();
    while (*p != '\0') {
        char *end = nullptr;
        const long n = std::strtol(p, &end, 10);
        if (end == p) break;
        const std::string name = cardStepName(n);
        out += (out.empty() ? "" : "\n") + std::to_string(n) + "  " + (name.empty() ? std::string(tr("not a step of the game")) : name);
        p = end;
        while (*p == ',' || *p == ' ') p++;
    }
    return out;
}

std::vector<std::string> cardStepNamesForTest() {
    std::vector<std::string> v;
    for (const StepName &s : kSteps) v.push_back(s.name);
    return v;
}
