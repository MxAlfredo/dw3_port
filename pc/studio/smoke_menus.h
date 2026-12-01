// The headless proof of the menu and Problems fixes (W31b) that need no window (--studio-test-menus): the Problems panel's lines in the modder's language, a stage object named by the
// catalogue piece it matches, a behaviour row naming an item, the Help menu's content (the guide file, the version, the real shortcuts). The menu actions, Duplicate / Delete
// and the Inspector's "Turn the mod on / off" need the Studio's state and are checked in studio.cpp next to this call.
#ifndef DW3_STUDIO_SMOKE_W31B_H
#define DW3_STUDIO_SMOKE_W31B_H

#include <string>

// Prints one line per step; false with a reason in err.
bool runMenusTest(std::string &err);

#endif
