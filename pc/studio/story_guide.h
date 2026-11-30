// The Story guide: the game's story in order, chapter by chapter (one per area), each story step with its place and what happens there, and the
// game flags around it with plain names. Everything is composed at run time from the facts in story_steps.inc and the user's exported data.
#ifndef DW3_STUDIO_STORY_GUIDE_H
#define DW3_STUDIO_STORY_GUIDE_H

#include <string>
#include <vector>

#include "story.h"
#include "story_extras.h"

struct StageBrowser;

extern const char *const kStoryWindow;

// A click in the guide: open this original stage and select the event whose id is `eventId` (-1: just open the stage).
struct StoryRequest {
    bool open = false;
    std::string stage; // "s460"
    int eventId = -1;
};

// One row of the guide, ready to draw (also what the headless proof reads).
struct StoryGuideFlag {
    std::string key, plain, detail; // "40:1E", the plain title and the dim line under it (where, from which step)
    int stage = -1;         // where it is set, -1 when unknown
};
struct StoryGuideStep {
    int value = 0;
    StoryMilestoneKind kind = StoryMilestoneKind::None;
    std::string detail;                  // the dim line under `what`: "progress 29  -  <area>  -  what happens"
    std::string place, what, chapter, stageName; // what: the milestone ("Beat <enemies> in <place>"); chapter: the area's name, a label, never a grouping
    std::string tip;                     // the longer text (starts, who says what, what comes next), one line per row
    int eventId = -1;
    int part = 0;                        // the story part (story_parts.h) the step belongs to
    std::string search;                  // lower case
    std::vector<StoryGuideFlag> flags;   // the flags that belong to the milestone: the step's code sets them, or they matter from this step until the next one
};
struct StoryGuideArea {
    std::string title;
    std::vector<StoryGuideFlag> flags;   // the area's flags that no story step ties them to
};
// One part of the story (story_parts.h): its header and the steps under it.
struct StoryGuidePart {
    int number = 0;                      // 1..25, kStoryExtraPart for the EU extra chapter
    std::string label, title;            // "Part 7 · <title>" and the title alone
    std::string note;                    // for a part with no step of its own: what the game keeps instead; else empty
    std::vector<size_t> steps;           // indexes in StoryGuide::steps
    std::string search;                  // lower case: the label and the progress numbers it covers
};
// One extra (story_extras.h) ready to draw: the optional fights the walkthrough lists apart from the story.
struct StoryGuideExtra {
    size_t index = 0;                    // in storyExtras()
    std::string name, place, enemies;    // the fight's name, the place (from the export, else "stage 375") and the enemies of its encounter ("" without the export)
    std::string detail, tip;             // the dim line under the name and the hover (stage, battle, flags, item, gate)
    std::string stageName;               // "s375": what a click opens
    bool proven = true;
    std::string search;                  // lower case: name, group, place, enemies
};
struct StoryGuideExtraGroup {
    ExtraGroup group = ExtraGroup::AsukaBosses;
    std::string title, note;
    std::vector<StoryGuideExtra> entries;
};
// The story in the order it happens (by step number), grouped by part. The area of each step is a label on its row; the flags no step ties to come after, by area.
struct StoryGuide {
    std::vector<StoryGuideStep> steps;
    std::vector<StoryGuidePart> parts;   // the 25 parts of the walkthrough in order, then the EU extra chapter (a part without a step stays listed)
    std::vector<StoryGuideArea> areas;
    std::vector<StoryGuideExtraGroup> extras; // the extras after the parts: optional bosses, dungeon masters, post-game leaders, Kurt, the Legendary Gym
};

// The guide's content. Rebuilt when the exported data or the language changes.
const StoryGuide &storyGuide(const StageBrowser *browser);

// The steps (indexes in StoryGuide::steps, in order) whose row matches the lower-case query: the step's place, milestone, area, text, flags, "progress N" or the
// title of its part. An empty query matches every step.
std::vector<size_t> storyGuideSearch(const StoryGuide &guide, const std::string &query);

// The extras (as pointers into the guide, in order) whose name, group, place or enemies match the lower-case query. An empty query matches every extra.
std::vector<const StoryGuideExtra *> storyGuideExtraSearch(const StoryGuide &guide, const std::string &query);

// The screenshot (--studio-shot-story): the window opens in front with the Extras section open at the top.
void storyGuideRequestShot();

void drawStoryGuide(const StageBrowser *browser, StoryRequest &request);

#endif
