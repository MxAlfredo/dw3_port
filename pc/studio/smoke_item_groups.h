// The headless proof of the items grouped by the game's kind and type (--studio-test-item-groups, W14a): the five top groups exist, every original item is in the
// group the decomp's ITEMS table gives it (the counts per type are the table's), the type's equipment slot proves which armour is head gear and which body gear,
// a mod's item takes its base's group, the search finds items across groups by their group's words, and the pickers list the items under their group.
// Run it on a scratch user folder with a copy of the mods (it writes betamon-pack's content/items.json). Prints one line per step and "studio: item groups script ok".
#ifndef DW3_STUDIO_SMOKE_ITEM_GROUPS_H
#define DW3_STUDIO_SMOKE_ITEM_GROUPS_H

#include <functional>
#include <string>

#include "stage_browser.h"

bool runItemGroupsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
