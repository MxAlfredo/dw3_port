// Items grouped the way the game groups them (World Editor W14a): five top groups from ItemInfo.kind (ITEM_KIND_*, include/engine/game_state.h), and under each
// the game's item types (ItemInfo.type). Both are read from the game's own ITEMS table through the item type's field API (pc/shim/item_ext.h, itemExtFieldOf
// "kind" / "type" / "equipKind"), so the export carries nothing new and nothing here is a copy of the table. The words are the Studio's own: the game draws a
// type's category as a picture of the menu sprites (ITEM_TYPE_CATEGORIES is a sprite frame, not a text id), so there is no game text to read.
//
// A mod's item takes the group of its base, kind and type included (the loader copies the base's ItemInfo); a base can be an original or another mod's item.
#ifndef DW3_STUDIO_ITEM_GROUPS_H
#define DW3_STUDIO_ITEM_GROUPS_H

#include <map>
#include <string>

constexpr int kItemTops = 5; // 0 important items (kind 1), 1 consumables (2), 2 weapons (3), 3 armour (4), 4 accessories (5)

struct ItemGroup {
    int top = -1;   // 0..4, or -1 when the item is unknown
    int type = 0;   // ItemInfo.type
    int equip = 0;  // EQUIP_KIND_* of a piece of equipment (4 head, 5 body, 2 left hand...), 0 for the rest
    bool ok() const { return top >= 0; }
};

// An original item by its number (1..402).
ItemGroup itemGroupOfId(int id);
// An original item by the name a mod or the export uses: "dw3:item/18", "0x12" or "18". Not ok for anything else.
ItemGroup itemGroupOfRef(const std::string &ref);
// A mod's item by its base as the mod writes it: an original ("dw3:item/18", 18) or another mod's item ("<mod>:<key>"), whose own base is looked up in `baseOf`
// (full key -> its base text) and followed, up to a few steps. Not ok for a base nobody defines or a loop.
ItemGroup itemGroupOfBase(const std::string &base, const std::map<std::string, std::string> &baseOf);
// "Weapons", in the Studio's language.
const char *itemTopLabel(int top);
// "Head: helmets" or, for a type nobody named, "Type 23".
std::string itemTypeLabel(int top, int type);
// Lower case words the search box matches: the top group's and the type's.
std::string itemGroupSearch(const ItemGroup &g);
// True when the top group holds more than one type (a header per type is worth showing).
bool itemTopHasTypes(int top);

#endif
