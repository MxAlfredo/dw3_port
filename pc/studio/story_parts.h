// The story's parts: the 25 parts of the community walkthrough (stratswiki.com/digimon-world-3/walkthrough/) plus the European extra chapter, each
// with the range of GAME.progress values it covers. The table is hand-kept in story_parts.cpp (tools/story_steps.py makes only story_steps.inc and never
// touches it); every progress value belongs to exactly one part and the evidence of each part is recorded next to it. The titles are our own words and
// carry no game text. Names of places and items inside a step's milestone are looked up at run time in the user's own exported data.
#ifndef DW3_STUDIO_STORY_PARTS_H
#define DW3_STUDIO_STORY_PARTS_H

#include <string>
#include <vector>

struct StoryPart {
    int number;           // 1..25; kStoryExtraPart for the European extra chapter
    const char *title;    // TR_NOOP: our own words (proper names of places, bosses and items kept)
    int first, last;      // the GAME.progress values it covers, inclusive; -1 and -1: the part has no step of its own
    const char *evidence; // the step value and the stage code that anchors the part (a comment, never shown)
};

constexpr int kStoryExtraPart = 26;

// The parts in story order (25 parts, then the extra chapter).
const std::vector<StoryPart> &storyParts();
// The part a progress value belongs to; nullptr for a negative value. Values past the last step (45 and up) belong to the extra chapter.
const StoryPart *storyPartOfProgress(int progress);
// "Part 7 · <title>" in the Studio's language ("EU extra chapter" for the extra one).
std::string storyPartLabel(const StoryPart &part);
// The part of a progress value as a label ("Part 7 · <title>"), "" for a negative value.
std::string storyPartLabelOfProgress(int progress);
// The progress the game keeps while the part is played, for a part with no step of its own: the last step before it (-1 when it has steps).
int storyPartHeldProgress(const StoryPart &part);

#endif
