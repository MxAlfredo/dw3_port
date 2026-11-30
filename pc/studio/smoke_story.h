// The headless proof of the story guide (--studio-test-story): the step table compiled in, and the names built from the exported data.
#ifndef DW3_STUDIO_SMOKE_STORY_H
#define DW3_STUDIO_SMOKE_STORY_H

#include <string>

// Needs the game's data exported (DW3_DATA_DIR) for the names. False with a reason in `err`.
bool runStoryTest(std::string &err);

#endif
