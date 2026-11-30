// See item_groups.h.
#include "item_groups.h"

#define PC_EXT_PLAIN 1
#include <cctype>
#include <cstdlib>

#include "i18n.h"

extern "C" {
#include "../shim/item_ext.h"
}

namespace {

std::string lowerCase(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

ItemGroup itemGroupOfId(int id) {
    ItemGroup g;
    long kind = 0, type = 0, equip = 0;
    if (id < 1 || id > itemExtOriginalMax() || !itemExtFieldOf(id, "kind", &kind) || !itemExtFieldOf(id, "type", &type) || kind < 1 || kind > kItemTops) return g;
    itemExtFieldOf(id, "equipKind", &equip);
    g.top = static_cast<int>(kind) - 1; // ITEM_KIND_KEY 1 .. ITEM_KIND_ACCESSORY 5
    g.type = static_cast<int>(type);
    g.equip = static_cast<int>(equip);
    return g;
}

ItemGroup itemGroupOfRef(const std::string &ref) {
    std::string num = ref;
    if (num.rfind("dw3:item/", 0) == 0) num = num.substr(9);
    if (num.empty() || !std::isalnum(static_cast<unsigned char>(num[0]))) return ItemGroup();
    char *end = nullptr;
    const long id = std::strtol(num.c_str(), &end, 0);
    if (end == nullptr || *end != '\0') return ItemGroup();
    return itemGroupOfId(static_cast<int>(id));
}

ItemGroup itemGroupOfBase(const std::string &base, const std::map<std::string, std::string> &baseOf) {
    std::string ref = base;
    for (int step = 0; step < 8; step++) {
        const ItemGroup g = itemGroupOfRef(ref);
        if (g.ok()) return g;
        const auto it = baseOf.find(ref);
        if (it == baseOf.end()) return ItemGroup();
        ref = it->second;
    }
    return ItemGroup();
}

const char *itemTopLabel(int top) {
    switch (top) {
    case 0: return tr("Important items");
    case 1: return tr("Consumables");
    case 2: return tr("Weapons");
    case 3: return tr("Armour");
    case 4: return tr("Accessories");
    default: return tr("Other items");
    }
}

// The names of the types are the Studio's, taken from what the type holds (the item names of the type and, for the armour, ArmorData.kind: the slot).
std::string itemTypeLabel(int top, int type) {
    switch (type) {
    case 2: return tr("Blades");
    case 3: return tr("Gloves");
    case 4: return tr("Guns and cannons");
    case 5: return tr("Rods");
    case 6: return tr("Fangs");
    case 7: return tr("Swords");
    case 8: return tr("Spears");
    case 10: return tr("Great swords");
    case 11: return tr("Halberds");
    case 12: return tr("Bows");
    case 13: return tr("Guards");
    case 14: return tr("Horns (worn on the head)");
    case 15: return tr("Head: caps and goggles");
    case 16: return tr("Head: ribbons and crowns");
    case 17: return tr("Head: helmets");
    case 18: return tr("Body: clothes and robes");
    case 19: return tr("Body: armour");
    case 20: return tr("Shields");
    case 21: return tr("Gems and rings");
    case 22: return tr("Crests and adapters");
    case 25: return tr("Charges");
    case 26: return tr("Chips");
    case 27: return tr("Disks and plugs");
    case 28: return tr("Card boosters");
    case 29: return tr("Key items");
    default: (void)top; return trf("Type %d", type);
    }
}

std::string itemGroupSearch(const ItemGroup &g) {
    return g.ok() ? lowerCase(std::string(itemTopLabel(g.top)) + " " + itemTypeLabel(g.top, g.type)) : std::string();
}

bool itemTopHasTypes(int top) { return top >= 1 && top <= 4; }
