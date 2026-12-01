// What the game's own stages use, read from the exported originals (data/stages/*/stage.json): the lists the Studio's selects offer where a value
// names something the game has no names list for. Every entry says WHERE the original stages use the value, so a modder picks "what the game
// does" instead of typing a code. Built once from the data folder; empty when the game's data is not exported.
#ifndef DW3_STUDIO_USAGE_H
#define DW3_STUDIO_USAGE_H

#include <map>
#include <string>
#include <vector>

extern "C" {
#include "../core/json.h"
}

#include "behaviour.h"
#include "story.h"

struct StageBrowser;

// Where a game flag belongs in the story: its chapter (the area folder of the stage that sets it, else the one that reads it), the story step it
// belongs to (-1 when no progress condition or step code ties it to one), the stage that sets it and a plain title composed from the user's data.
struct FlagStory {
    std::string area;
    std::string plain;  // the short title
    std::string detail; // the dim second line: where, and from which step
    int band = -1;
    int stage = -1;
    int step = -1;     // the milestone it belongs to inside its chapter (the value of the last step at or before `band`), -1 for none
    bool talk = false; // `plain` quotes the line a talk says (from stage.json talks[].preview)
};

struct UsageCatalogue {
    std::vector<RefEntry> flags;  // "1A:1F": set by / read by which actor or slot of which stage
    std::vector<RefEntry> music;  // the music word of a stage or a battle, as a decimal number: "music of <stage title>"
    std::vector<RefEntry> arenas; // the fight stage (battle scene) number of a battle: "arena of <stage title>"
    std::vector<RefEntry> duels;  // "opponent:variant" of a card duel: the character and the stage it is fought in
    std::map<std::string, FlagStory> flagStory; // by flag key ("1A:1F"); every entry of `flags` has one
    std::vector<RefEntry> progress; // the story steps in story order: key the number, title what the player does, detail "Step N - <area> - what happens" (no groups)
    StoryEvidence evidence;       // what the user's stages tell about the story: the enemies of event battles, who says talks, what events open with
    int stages = 0;               // how many original stages were read
};

// `browser` gives the stages' place names ("Central Park"); without it the list the last stage scan made (or one made now) does. A stage the game gives no place name is "stage 330", never its file name.
const UsageCatalogue &usageCatalogue(const StageBrowser *browser);
void usageReload();
// A story step in words ("Part 7 · <title>  -  step 15: Get <item> in <place>"; `withPartTitle` false: "Part 7  -  step 15: ..."); empty when no stage code sets that
// value or the data is not exported.
std::string usageStepTitle(int value, bool withPartTitle = true);
// The number of the original stage an exit, dig hole or port slot leads to: its "stage" member, else the stage that runs the game mode its "arg" holds (an original's slot
// names a mode, not a stage: mode 541 is stage 330). 0 when it leads nowhere known, or to a mod's stage (a "<mod>:<name>" text).
int usageExitStage(const ExtJson &slot);

#endif
