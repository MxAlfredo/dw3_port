// What the game's tables show a modder: each column by a plain name and a short note in the UI language (the export's long English notes stay in the hover);
// see table_labels.h. The English texts are the keys of the Spanish table (strings_es.cpp); a column nobody has written yet shows the export's own words.
#include "table_labels.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

#include "i18n.h"

namespace {

struct FieldText {
    const char *table, *field, *title, *about; // table "*": every table; a field ending in "#" stands for the name followed by a number
};

const FieldText kFields[] = {
    {"*", "charisma", TR_NOOP("Charisma bonus"), TR_NOOP("Added to the partner's charisma while worn (the total stops at 999).")},
    {"weapon_data", "kind", TR_NOOP("Where it goes"), TR_NOOP("The hand or body part it takes: right hand, left hand, either, head, body, accessory or both hands.")},
    {"armor_data", "kind", TR_NOOP("Where it goes"), TR_NOOP("The hand or body part it takes: right hand, left hand, either, head, body, accessory or both hands.")},
    {"accessory_data", "kind", TR_NOOP("Accessory type"), TR_NOOP("A plain accessory, or one of a group of which only one is worn at a time.")},
    {"item_effects", "kind", TR_NOOP("Effect"), TR_NOOP("What it does: heals HP, refills TP or raises a stat.")},
    {"field_encounters", "kind", TR_NOOP("Encounter kind"), TR_NOOP("The kind of fight (most random battles, the Digimon Arena...); the enemies' actions can test it.")},
    {"*", "group", TR_NOOP("Group"), TR_NOOP("Items of one group share a slot: only one of them is worn at a time.")},
    {"*", "partners", TR_NOOP("Who can wear it"), TR_NOOP("One bit per partner; 255 is all eight.")},
    {"evolutions", "stat", TR_NOOP("Requirement on the partner"), TR_NOOP("What the partner itself must reach: its base level (Lv.), a battle stat or a resistance (none: no requirement).")},
    {"gym_trainings", "stat", TR_NOOP("Stat it trains"), TR_NOOP("The stat the training raises: a battle stat or a resistance.")},
    {"*", "stat", TR_NOOP("Raises"), TR_NOOP("The stat it raises: none, one of the six, all six or a resistance.")},
    {"item_effects", "amount", TR_NOOP("Amount"), TR_NOOP("The HP healed, the TP refilled or the top of the random stat boost.")},
    {"*", "amount", TR_NOOP("Amount"), TR_NOOP("The bonus itself, signed (a negative one lowers the stat; a stat stops at 999).")},
    {"*", "stat#", TR_NOOP("Bonus %d: stat"), TR_NOOP("The stat this bonus raises: none, one of the six, all six or a resistance.")},
    {"*", "amount#", TR_NOOP("Bonus %d: amount"), TR_NOOP("The bonus itself, signed (a stat stops at 999).")},
    {"*", "def", TR_NOOP("Defense bonus"), TR_NOOP("What it adds to the defense (the total stops at 999).")},
    {"*", "atk", TR_NOOP("Attack bonus"), TR_NOOP("What it adds to the attack (the total stops at 999).")},
    {"*", "evasion", TR_NOOP("Evasion bonus"), TR_NOOP("Added to the partner's evasion in battle; keep it low.")},
    {"*", "accuracy", TR_NOOP("Accuracy bonus"), TR_NOOP("Added to the partner's accuracy in battle; keep it low.")},
    {"*", "hitEffect", TR_NOOP("Hit effect (label)"), TR_NOOP("A label of the status its hits inflict; the game does not read it, the chance and power below do the work.")},
    {"*", "statusChance", TR_NOOP("Status chance"), TR_NOOP("How likely its hits are to inflict the status (only weapons with a hit effect).")},
    {"*", "statusPower", TR_NOOP("Status power"), TR_NOOP("The strength of that status, or the critical bonus.")},
    {"*", "family", TR_NOOP("Family it hits harder"), TR_NOOP("Its hits count as this family and hit that family harder (under 2: none).")},
    {"*", "item", TR_NOOP("Item"), TR_NOOP("The item (none leaves nothing).")},
    {"*", "itemChance", TR_NOOP("Drop chance"), TR_NOOP("The chance of leaving the item, in 1024ths (1023 always drops).")},
    {"*", "rate", TR_NOOP("Rate"), TR_NOOP("How many steps each step takes off the count to the next battle.")},
    {"*", "digimonExp", TR_NOOP("Digimon EXP"), TR_NOOP("EXP shared by the Digimon used in the battle.")},
    {"*", "exp", TR_NOOP("EXP"), TR_NOOP("EXP shared by the partners that fought.")},
    {"*", "money", TR_NOOP("Money"), TR_NOOP("The money the battle gives.")},
    {"*", "blast#", TR_NOOP("Blast form %d"), TR_NOOP("The form the blast turns the partner into at this level band.")},
    {"*", "condition", TR_NOOP("Computer plays it when"), TR_NOOP("When the computer plays the card (a case of the card battle); anything else means never.")},
    {"*", "playCondition", TR_NOOP("Stopped when"), TR_NOOP("A condition that stops the card's effect and shows the message instead.")},
    {"*", "message", TR_NOOP("Message"), TR_NOOP("The card battle text shown when the play condition holds (none shows nothing).")},
    {"*", "target", TR_NOOP("Target"), TR_NOOP("What the play targets: one slot, or every slot of a side.")},
    {"*", "step#", TR_NOOP("Step %d"), TR_NOOP("A step of the card's script (1-174); 0 ends the script.")},
    {"*", "card#", TR_NOOP("Card %d"), TR_NOOP("A card of this place (a card id 1-314, or a mod's card by name).")},
    {"*", "flagged#", TR_NOOP("Flagged %d"), TR_NOOP("The flag bit of this deck place's card word; the computer reads it to pick an answer.")},
    {"*", "group#", TR_NOOP("Draw group %d"), TR_NOOP("When the computer may draw this place's card; 7 is the reserve held back.")},
    {"*", "kind#", TR_NOOP("Play style %d"), TR_NOOP("How the computer plays this place's card (1-7); it sorts its hand by this.")},
    {"*", "counter#", TR_NOOP("Counter card %d"), TR_NOOP("A card the computer answers with a style 4 card.")},
    {"*", "level", TR_NOOP("Level"), TR_NOOP("The level shown in the battle or used for the stats.")},
    {"*", "prize", TR_NOOP("Prize"), TR_NOOP("The prize number; opponents may share one.")},
    {"*", "price", TR_NOOP("Price"), TR_NOOP("What it costs (0 is free).")},
    {"*", "cards", TR_NOOP("Cards"), TR_NOOP("The cards the shop sells, in the order it lists them.")},
    {"*", "card", TR_NOOP("Card"), TR_NOOP("The card of this place of the deck.")},
    {"*", "digimon", TR_NOOP("Form it learns"), TR_NOOP("The form the partner learns when it qualifies (none leaves the entry unused).")},
    {"*", "need#", TR_NOOP("Requirement %d: form"), TR_NOOP("A form the partner must already have learned (none: no requirement).")},
    {"*", "need1Level", TR_NOOP("Requirement 1: DV Lv."), TR_NOOP("The DV Lv. (the form's own level) that form must have reached.")},
    {"*", "need2Level", TR_NOOP("Requirement 2: DV Lv."), TR_NOOP("The DV Lv. (the form's own level) that form must have reached.")},
    {"evolutions", "value", TR_NOOP("Value to reach"), TR_NOOP("The least the requirement must be: with the base level (Lv.) a level, with an attribute its value (read only when there is a requirement).")},
    {"*", "value", TR_NOOP("Value"), TR_NOOP("The least the requirement must be (read only when there is one).")},
    {"*", "enemy#", TR_NOOP("Enemy %d"), TR_NOOP("The enemy of this place: a row of the enemies table (none is empty).")},
    {"*", "ambushChance", TR_NOOP("Ambush chance"), TR_NOOP("The chance of an ambush; it drops the higher the levels are.")},
    {"field_encounters", "poison", TR_NOOP("Blocks poison"), TR_NOOP("Yes keeps the player from poisoning in this battle.")},
    {"field_encounters", "paralysis", TR_NOOP("Blocks paralysis"), TR_NOOP("Yes keeps the player from paralysing in this battle.")},
    {"field_encounters", "confusion", TR_NOOP("Blocks confusion"), TR_NOOP("Yes keeps the player from confusing in this battle.")},
    {"field_encounters", "sleep", TR_NOOP("Blocks sleep"), TR_NOOP("Yes keeps the player from putting to sleep in this battle.")},
    {"field_encounters", "knockOut", TR_NOOP("Blocks knock-out"), TR_NOOP("Yes keeps the player from knocking out in this battle.")},
    {"field_encounters", "drain", TR_NOOP("Blocks drain"), TR_NOOP("Yes keeps the player from draining in this battle.")},
    {"field_encounters", "steal", TR_NOOP("Blocks stealing"), TR_NOOP("Yes keeps the player from stealing in this battle.")},
    {"field_encounters", "lowerAttack", TR_NOOP("Blocks lowering attack"), TR_NOOP("Yes keeps the player from lowering the enemy's attack in this battle.")},
    {"field_encounters", "lowerDefense", TR_NOOP("Blocks lowering defense"), TR_NOOP("Yes keeps the player from lowering the enemy's defense in this battle.")},
    {"field_encounters", "lowerSpeed", TR_NOOP("Blocks lowering speed"), TR_NOOP("Yes keeps the player from lowering the enemy's speed in this battle.")},
    {"field_encounters", "runAway", TR_NOOP("Blocks running away"), TR_NOOP("Yes keeps the player from running away in this battle.")},
    {"*", "block#", TR_NOOP("Block %d (not used)"), TR_NOOP("Nothing in the game reads it.")},
    {"*", "fighter", TR_NOOP("Fighter"), TR_NOOP("The enemy Digimon (a battle table entry).")},
    {"*", "hp", TR_NOOP("HP"), TR_NOOP("Its hit points when the battle starts.")},
    {"*", "mp", TR_NOOP("MP"), TR_NOOP("Its magic points when the battle starts.")},
    {"*", "strength", TR_NOOP("Strength scale"), TR_NOOP("Scales its stats and its techniques' power, in 16ths (16 is the table's own).")},
    {"*", "base", TR_NOOP("Fixed part"), TR_NOOP("The fixed part of what the training adds.")},
    {"*", "range", TR_NOOP("Random range"), TR_NOOP("A random number from 0 up to this minus 1 is added to the fixed part (0: none).")},
    {"*", "cost", TR_NOOP("Cost"), TR_NOOP("The training points the intensity costs.")},
    {"*", "id", TR_NOOP("Training"), TR_NOOP("The training of this slot (none: an empty slot).")},
    {"*", "other", TR_NOOP("Second stat"), TR_NOOP("The second stat of a resistance training: a battle stat it may lower, or a resistance.")},
    {"*", "string", TR_NOOP("Name text"), TR_NOOP("The entry of the inn text file shown as its name.")},
    {"*", "flags", TR_NOOP("Where it can be used"), TR_NOOP("A sum: 1 from the status menu, 2 in battle, 4 marks a card booster.")},
    {"*", "sellPrice", TR_NOOP("Sell price"), TR_NOOP("What a shop pays when it is sold (0: it cannot be sold).")},
    {"*", "threshold", TR_NOOP("Threshold"), TR_NOOP("The party's total of the stat that the check needs to hold.")},
    {"*", "min", TR_NOOP("From step"), TR_NOOP("The lowest story step inside the range.")},
    {"*", "max", TR_NOOP("To step"), TR_NOOP("The highest story step inside the range.")},
    {"*", "gain", TR_NOOP("Gain"), TR_NOOP("The gain for a level at this slot.")},
    {"*", "gain#", TR_NOOP("Gain at roll %d"), TR_NOOP("The gain for a level when the partner's growth plus a random number comes to %d.")},
    {"*", "cut", TR_NOOP("Cut"), TR_NOOP("Taken from a level's HP and MP gain; keep the total above 0.")},
    {"*", "items", TR_NOOP("Items"), TR_NOOP("The items the shop sells, in the order it lists them.")},
    {"*", "primitive", TR_NOOP("Kind of check"), TR_NOOP("What the row asks or does: an item set, a partner, money, a story range, a flag count or the actor icon.")},
    {"*", "op", TR_NOOP("Operation"), TR_NOOP("Which of the kind's tests or actions the row uses.")},
    {"*", "arg", TR_NOOP("Argument"), TR_NOOP("The partner, row or number the operation reads.")},
};

const FieldText *find(const std::string &table, const std::string &field) {
    for (const FieldText &e : kFields)
        if (table == e.table && field == e.field) return &e;
    for (const FieldText &e : kFields)
        if (std::strcmp(e.table, "*") == 0 && field == e.field) return &e;
    return nullptr;
}

// "stat2" -> the entry "stat#" and 2
const FieldText *findNumbered(const std::string &table, const std::string &field, int &n) {
    size_t cut = field.size();
    while (cut > 0 && std::isdigit(static_cast<unsigned char>(field[cut - 1]))) cut--;
    if (cut == field.size() || cut == 0) return nullptr;
    n = std::atoi(field.c_str() + cut);
    return find(table, field.substr(0, cut) + "#");
}

std::string withNumber(const char *english, int n) {
    std::string s = tr(english);
    const size_t at = s.find("%d");
    if (at != std::string::npos) s.replace(at, 2, std::to_string(n));
    return s;
}

std::string firstSentence(const std::string &note) {
    std::string s = note;
    const size_t valid = s.find(" Valid: ");
    if (valid != std::string::npos) s.resize(valid);
    const size_t dot = s.find(". ");
    if (dot != std::string::npos) s.resize(dot + 1);
    return s;
}

// The columns whose notes differ only by the column's number: "step3" of card_effects reads like "step1" with its own number
bool numberedNote(const std::string &table, const std::string &stem) {
    return (table == "card_effects" && stem == "step") || (table == "card_pack_slots" && stem == "card") || (table == "stat_gains" && stem == "gain") ||
           (table == "field_encounters" && stem == "block");
}

// The note as the Spanish table keys it: "about" with the table's name as %s, a numbered column's own number as %d (its first stand-alone use), without " Valid: a to b."
std::string noteKey(const std::string &table, const std::string &field, const std::string &note, std::string &valid, int &number) {
    std::string key = note;
    valid.clear();
    number = -1;
    const size_t at = key.rfind(" Valid: ");
    if (at != std::string::npos && key.size() > at + 8 && key.back() == '.') {
        valid = key.substr(at + 8, key.size() - at - 9);
        key.resize(at);
    }
    if (field == "about") {
        const size_t t = key.find(table);
        if (t != std::string::npos) key.replace(t, table.size(), "%s");
        return key;
    }
    size_t cut = field.size();
    while (cut > 0 && std::isdigit(static_cast<unsigned char>(field[cut - 1]))) cut--;
    if (cut == field.size() || cut == 0 || !numberedNote(table, field.substr(0, cut))) return key;
    const std::string digits = field.substr(cut);
    number = std::atoi(digits.c_str());
    for (size_t i = key.find(digits); i != std::string::npos; i = key.find(digits, i + 1)) {
        const bool before = i > 0 && (std::isdigit(static_cast<unsigned char>(key[i - 1])) || key[i - 1] == '-');
        const size_t e = i + digits.size();
        const bool after = e < key.size() && (std::isdigit(static_cast<unsigned char>(key[e])) || key[e] == '-');
        if (!before && !after) {
            key.replace(i, digits.size(), "%d");
            break;
        }
    }
    return key;
}

} // namespace

bool tableNoteHasSpanish(const std::string &table, const std::string &field, const std::string &note) {
    std::string valid;
    int number = -1;
    return tableNoteSpanish(noteKey(table, field, note, valid, number)) != nullptr;
}

std::string tableNoteText(const std::string &table, const std::string &field, const std::string &note) {
    if (i18nLanguage() != StudioLang::Spanish) return note;
    std::string valid;
    int number = -1;
    const char *es = tableNoteSpanish(noteKey(table, field, note, valid, number));
    if (es == nullptr) return note;
    std::string out = es;
    for (size_t i = out.find("%s"); i != std::string::npos; i = out.find("%s", i + table.size())) out.replace(i, 2, table);
    for (size_t i = out.find("%d"); number >= 0 && i != std::string::npos; i = out.find("%d", i + 1)) out.replace(i, 2, std::to_string(number));
    if (!valid.empty()) {
        const size_t to = valid.find(" to ");
        out += " " + (to == std::string::npos ? tr("Valid:") + std::string(" ") + valid : tr("Valid:") + std::string(" ") + valid.substr(0, to) + " " + tr("to") + " " + valid.substr(to + 4)) + ".";
    }
    return out;
}

std::string tableFieldTitle(const std::string &table, const std::string &field, const std::string &plain) {
    if (const FieldText *e = find(table, field)) return withNumber(e->title, 0);
    int n = 0;
    if (const FieldText *e = findNumbered(table, field, n)) return withNumber(e->title, n);
    return plain;
}

std::string tableFieldAbout(const std::string &table, const std::string &field, const std::string &note) {
    if (const FieldText *e = find(table, field)) return withNumber(e->about, 0);
    int n = 0;
    if (const FieldText *e = findNumbered(table, field, n)) return withNumber(e->about, n);
    return firstSentence(note);
}

std::string tableWhenShort(const std::string &note) {
    if (note.rfind("Set once when", 0) == 0) return tr("Read once when the game starts: a change shows everywhere.");
    if (note.rfind("Set on every entry", 0) == 0) return tr("Applied every time the place is entered: a change shows from then on.");
    if (note.find("battle report") != std::string::npos || note.rfind("A partner's growth", 0) == 0 || note.rfind("The report reads", 0) == 0) return tr("Read after every battle: a change shows in the next report.");
    return note;
}
