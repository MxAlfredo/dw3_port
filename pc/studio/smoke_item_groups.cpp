// The headless proof of the items grouped by kind and type; see smoke_item_groups.h.
#include "smoke_item_groups.h"

#define PC_EXT_PLAIN 1
#include <cstdio>
#include <fstream>
#include <sstream>
#include <map>
#include <set>

#include "behaviour.h"
#include "content_index.h"
#include "i18n.h"
#include "item_groups.h"
#include "records_model.h"

extern "C" {
#include "../shim/item_ext.h"
#include "../shim/mods.h"
}

namespace {

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string modDirOf(const std::string &mod) {
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) return modsReportAt(i)->dir;
    return "";
}

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// The original items per type, counted from src/engine/game/items.c ITEMS (ItemInfo.kind and .type of the 402 rows): {top, type} -> count.
const std::map<std::pair<int, int>, int> kTable = {
    {{0, 29}, 51}, {{1, 25}, 4}, {{1, 26}, 19}, {{1, 27}, 25}, {{1, 28}, 35}, {{2, 2}, 14}, {{2, 3}, 14}, {{2, 4}, 12}, {{2, 5}, 13}, {{2, 6}, 12}, {{2, 7}, 10},
    {{2, 8}, 9}, {{2, 10}, 7}, {{2, 11}, 7}, {{2, 12}, 9}, {{2, 13}, 8}, {{2, 14}, 8}, {{3, 15}, 11}, {{3, 16}, 10}, {{3, 17}, 13}, {{3, 18}, 13},
    {{3, 19}, 13}, {{3, 20}, 17}, {{4, 21}, 24}, {{4, 22}, 44}};

} // namespace

bool runItemGroupsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack";
    std::string why;

    // 1. every original item is in the group of the decomp's table: the five top groups, the count of each type
    std::map<std::pair<int, int>, int> seen;
    int total = 0;
    for (int i : contentGroup(b.content, "", ContentType::Item)) {
        const ContentEntry &e = b.content.entries[static_cast<size_t>(i)];
        if (e.itemTop < 0) return fail(err, "original item " + e.key + " has no group");
        seen[{e.itemTop, e.itemType}]++;
        total++;
    }
    if (seen != kTable || total != 402) return fail(err, "the groups of the original items do not match the ITEMS table (" + std::to_string(seen.size()) + " groups, " + std::to_string(total) + " items)");
    std::printf("item groups: 402 originals in %zu types of 5 top groups, the counts of the ITEMS table\n", seen.size());

    // 2. known members: a key item, a weapon, armour and an accessory (ids of the table), and the top labels
    struct Known { int id, top, type; };
    for (const Known &k : {Known{1, 0, 29}, Known{43, 1, 25}, Known{92, 2, 2}, Known{207, 2, 14}, Known{215, 3, 15}, Known{275, 3, 20}, Known{292, 4, 21}}) {
        const ItemGroup g = itemGroupOfId(k.id);
        if (g.top != k.top || g.type != k.type) return fail(err, "item " + std::to_string(k.id) + " is in group " + std::to_string(g.top) + "/" + std::to_string(g.type));
        if (itemGroupOfRef("dw3:item/" + std::to_string(k.id)).type != k.type) return fail(err, "dw3:item/" + std::to_string(k.id) + " is not read as item " + std::to_string(k.id));
    }
    std::set<std::string> labels;
    for (int t = 0; t < kItemTops; t++) {
        const std::string l = itemTopLabel(t);
        if (l.empty() || !labels.insert(l).second) return fail(err, "top group " + std::to_string(t) + " has no distinct label");
    }
    if (std::string(itemTopLabel(2)) != tr("Weapons") || std::string(itemTopLabel(0)) != tr("Important items")) return fail(err, "the English top labels changed");
    std::string typeLabels;
    std::set<std::string> typeSet;
    for (const auto &kv : kTable) {
        const std::string l = itemTypeLabel(kv.first.first, kv.first.second);
        if (l.empty() || l == trf("Type %d", kv.first.second) || !typeSet.insert(l).second) return fail(err, "type " + std::to_string(kv.first.second) + " has no distinct label of its own: \"" + l + "\"");
    }
    if (itemTypeLabel(4, 23) != trf("Type %d", 23)) return fail(err, "a type nobody named must read \"Type N\"");
    std::printf("item groups: top labels %s / %s / %s / %s / %s, %zu type labels\n", itemTopLabel(0), itemTopLabel(1), itemTopLabel(2), itemTopLabel(3), itemTopLabel(4), typeSet.size());

    // 3. head or body gear is the equipment slot of the type's rows (EQUIP_KIND_HEAD 4, BODY 5, LEFT_HAND 2: ArmorData.kind), read from the game's table
    const std::map<int, int> slotOfArmourType = {{15, 4}, {16, 4}, {17, 4}, {18, 5}, {19, 5}, {20, 2}};
    for (int i : contentGroup(b.content, "", ContentType::Item)) {
        const ContentEntry &e = b.content.entries[static_cast<size_t>(i)];
        if (e.itemTop != 3) continue;
        const ItemGroup g = itemGroupOfRef(e.key);
        if (g.equip != slotOfArmourType.at(e.itemType)) return fail(err, e.key + " is type " + std::to_string(e.itemType) + " but its equipment slot is " + std::to_string(g.equip));
    }
    if (itemGroupOfId(207).equip != 4) return fail(err, "the horns (type 14) are worn on the head");
    std::printf("item groups: armour types 15-17 are head gear, 18-19 body gear, 20 shields (the equipment slot of every armour row); weapon type 14 (horns) is worn on the head\n");

    // 4. a mod's item takes its base's group; the picker lists it under that group
    const std::pair<int, int> bases[] = {{92, 2}, {215, 3}, {1, 0}, {47, 1}};
    for (const auto &bs : bases)
        if (!recordCreate(mod, ContentType::Item, bs.first, "grp-" + std::to_string(bs.first), why)) return fail(err, "New item from " + std::to_string(bs.first) + ": " + why);
    { // a base can be another mod's item: write one by hand ("grp-chain" is based on "grp-215", which is based on an armour)
        const std::string path = modDirOf(mod) + "/content/items.json";
        std::string text = readAll(path);
        const size_t at = text.find("\"new\": {");
        if (at == std::string::npos) return fail(err, "cannot find \"new\" in " + path);
        text.insert(at + 8, "\"grp-chain\": {\"base\": \"" + mod + ":grp-215\", \"name\": {\"eng\": \"Chain\"}}, ");
        std::ofstream(path, std::ios::binary) << text;
    }
    rescan();
    {
        const ContentEntry *c = contentAt(b.content, ContentType::Item, mod, mod + ":grp-chain");
        if (c == nullptr || c->itemTop != 3 || c->itemType != 15) return fail(err, "an item based on a mod's item is not in the group of that item's base");
        bool inPicker = false;
        for (const RefEntry &r : itemEntries()) inPicker = inPicker || (r.key == mod + ":grp-chain" && r.group.rfind(itemTopLabel(3), 0) == 0);
        if (!inPicker) return fail(err, "the picker does not list the chained item under Armour");
    }
    for (const auto &bs : bases) {
        const ContentEntry *e = contentAt(b.content, ContentType::Item, mod, mod + ":grp-" + std::to_string(bs.first));
        if (e == nullptr) return fail(err, "the new item based on " + std::to_string(bs.first) + " is not listed");
        const ItemGroup base = itemGroupOfId(bs.first);
        if (e->itemTop != bs.second || e->itemTop != base.top || e->itemType != base.type) return fail(err, "the item based on " + std::to_string(bs.first) + " is in group " + std::to_string(e->itemTop) + "/" + std::to_string(e->itemType));
    }
    std::string weaponGroup, armourGroup;
    for (const RefEntry &r : itemEntries()) {
        if (r.key == "dw3:item/92") weaponGroup = r.group;
        if (r.key == "dw3:item/215") armourGroup = r.group;
    }
    if (weaponGroup.empty() || armourGroup.empty() || weaponGroup == armourGroup) return fail(err, "the item picker does not list the originals under their groups");
    for (const auto &kv : {std::make_pair(std::string(mod + ":grp-92"), weaponGroup), std::make_pair(std::string(mod + ":grp-215"), armourGroup)}) {
        bool found = false;
        for (const RefEntry &r : itemEntries())
            if (r.key == kv.first) {
                found = true;
                if (r.group != kv.second) return fail(err, kv.first + " is listed under \"" + r.group + "\", its base is under \"" + kv.second + "\"");
            }
        if (!found) return fail(err, kv.first + " is not in the item picker");
    }
    // the picker's entries of one group sit together (a header per group, never twice)
    std::set<std::string> done;
    std::string last;
    for (const RefEntry &r : itemEntries()) {
        if (r.group != last) {
            if (!done.insert(r.group).second) return fail(err, "the picker lists the group \"" + r.group + "\" in two places");
            last = r.group;
        }
    }
    std::printf("item groups: mod items take their base's group (weapon, armour, key item, consumable, and an item based on a mod's item); the picker has %zu groups, each in one place\n", done.size());

    // 5. the search finds items across groups by their group's words, the mod's too
    const std::vector<int> weapons = contentFind(b.content, std::string(tr("Weapons")), ContentFilter::All);
    bool mineFound = false;
    int inWeapons = 0;
    for (int i : weapons) {
        const ContentEntry &e = b.content.entries[static_cast<size_t>(i)];
        if (e.type != ContentType::Item) continue;
        if (e.itemTop != 2) return fail(err, "searching \"weapons\" found " + e.key + ", which is not a weapon");
        inWeapons++;
        mineFound = mineFound || e.key == mod + ":grp-92";
    }
    if (inWeapons != 123 + 1 || !mineFound) return fail(err, "searching \"weapons\" found " + std::to_string(inWeapons) + " items (123 originals and the mod's one expected)");
    const std::vector<int> head = contentFind(b.content, std::string(itemTypeLabel(3, 17)), ContentFilter::All);
    int heads = 0;
    for (int i : head)
        if (b.content.entries[static_cast<size_t>(i)].type == ContentType::Item && b.content.entries[static_cast<size_t>(i)].itemType == 17) heads++;
    if (heads != 13) return fail(err, "searching the label of type 17 found " + std::to_string(heads) + " items, not 13");
    std::printf("item groups: search \"weapons\" finds %d items across the weapon types; the label of type 17 finds its %d\n", inWeapons, heads);

    std::printf("studio: item groups script ok\n");
    return true;
}
