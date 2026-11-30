// The game's story, as facts: the steps of GAME.progress and where the stage code moves the story on (story_steps.inc, made by
// tools/story_steps.py from src/field/stages), grouped into chapters (one per area folder of the decompilation). Facts only: numbers and
// identifiers. Names (places, items, characters) are looked up at run time in the user's own exported data.
#ifndef DW3_STUDIO_STORY_H
#define DW3_STUDIO_STORY_H

#include <map>
#include <string>
#include <vector>

struct StageBrowser;

// One place where the game's code sets GAME.progress to `value`.
struct StoryStep {
    int value = 0;
    int stage = 0;              // the stage number: 460 is s460
    std::string stageName;      // "s460"
    std::string func;           // the function that sets it ("endEvent370")
    int eventId = -1;           // the event the function ends ("endEvent370": 370), -1 when it is not an event's end
    std::string area;           // the area folder ("south_sector")
    std::vector<std::string> items;        // "kind:id" given by the same function
    std::vector<std::string> flags;        // "GG:I" game flags the same function sets
    std::vector<std::string> fights;       // "stage/k": the event battles that lead to the step (the function's own, or the end function that unlocks its event: see tools/story_steps.py)
    std::vector<std::string> duels;        // "opponent:variant": the card duels that lead to the step, the same way
    std::vector<std::string> unlockItems;  // "kind:id": the items the event that unlocks this step's event gives
    std::vector<std::string> talks;        // "stage/actor/talk": the talks that start the event or set the flag that lets it start
    std::vector<std::string> scenes;       // "stage/event": the events whose end unlocks this step's event
    std::vector<std::string> start;        // how the event begins: "arrive" (the player enters the stage), "slot" (steps on a trigger), "talk", "gated" (a flag nothing sets guards it)
};

// One chapter: the stages of an area folder. Chapters come in story order: the one whose first step is lowest first, the areas the story never
// moves on in last.
struct StoryChapter {
    std::string area;
    int first = -1, last = -1;  // the lowest and highest step set in the area, -1 for none
    std::vector<int> steps;     // indexes in StoryData::steps, ascending by value
};

struct StoryData {
    std::vector<StoryStep> steps;       // ascending by value (then stage)
    std::vector<StoryChapter> chapters; // in story order
};

const StoryData &storyData();

// What the player does to reach a step. Fight and Duel are proven by the stage code (see tools/story_steps.py); Item is what the step's own function
// gives; None: the code does not show a fight or an item, so the guide says only that the story moves on there.
enum class StoryMilestoneKind { None, Fight, Duel, Item, Talk, Scene, Place };
struct StoryMilestone {
    StoryMilestoneKind kind = StoryMilestoneKind::None;
    std::string title; // "Beat <enemies> in <place>", "Get <item> in <place>", "Story moves on in <place>": composed from the user's data
};
// The enemies of an event battle, by stage: the encounter of each slot of the stage's fourth battle area (usage.cpp reads them from the exported stages).
typedef std::map<int, std::vector<int>> StoryFights;
// What the Studio reads from the user's exported stages to word the story: who says a talk, what an event's first line is. Never stored in the repo.
struct StoryTalkInfo {
    std::string who, words; // the character (else the speaker of the line) and the first words, in the Studio's language
};
struct StoryEventInfo {
    std::string speaker, words; // the first line of the event worth reading
};
struct StoryEvidence {
    StoryFights fights;
    std::map<std::string, StoryTalkInfo> talks;   // "stage/actor/talk" (the stage.json actor index and talk position)
    std::map<std::string, StoryEventInfo> events; // "stage/event id"
};
StoryMilestone storyMilestone(const StageBrowser *browser, const StoryStep &step, const StoryEvidence &evidence);
// More about a step, composed from the talks and events around it (the user's text, in the Studio's language): `summary` is one short line (what
// is said or where the story goes next), `lines` the longer text for a tooltip. `next` is the step after this one (nullptr for the last).
struct StoryContext {
    std::string summary;
    std::vector<std::string> lines;
};
StoryContext storyContext(const StageBrowser *browser, const StoryStep &step, const StoryStep *next, const StoryEvidence &evidence);
// The step after `value` in story order (nullptr for the last one).
const StoryStep *storyNextStep(int value);
// The chapter's name: the area name the game shows for its places ("South Sector"), else the folder's name made readable.
std::string storyChapterTitle(const StageBrowser *browser, const std::string &area);
// The milestone a flag that matters from story step `band` belongs to inside a chapter: its last step at or before `band`; nullptr when none.
const StoryStep *storyMilestoneStep(const std::string &area, int band);

// The area folder of a stage number, "" when the stage is not in the table.
std::string storyAreaOf(int stage);
// The position of an area in the story order (0 and up; the areas without steps follow the others); a large number for "".
int storyChapterOrder(const std::string &area);
// "south_sector" -> "South Sector"; "" -> "Other".
std::string storyAreaTitle(const std::string &area);
// Every stage number the table knows, ascending.
std::vector<int> storyStages();
// The game flags ("GG:I") the code of a stage applies / checks outside its data, and the progress values it compares.
std::vector<std::string> storyStageFlagsSet(int stage);
std::vector<std::string> storyStageFlagsRead(int stage);
// The place's name when the exported data names it, else "stage 460" (the stage file's own name, WSTAG460, is never shown).
std::string storyPlaceTitle(const StageBrowser *browser, int stage);
// The item named by a "kind:id" token, from the user's exported items ("item N" when the data does not name it).
std::string storyItemName(const std::string &token);
// The first step of a value (the one the picker names), nullptr when no code sets it.
const StoryStep *storyStepOf(int value);

#endif
