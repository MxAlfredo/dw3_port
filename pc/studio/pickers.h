// The pickers of the Inspector (T5i): an actor's character with its sprite, and a battle's encounter with what is in it, plus
// the "new encounter" form. Every choice is an ordinary edit command, so it is undone like any other field.
#ifndef DW3_STUDIO_PICKERS_H
#define DW3_STUDIO_PICKERS_H

#include <memory>
#include <string>
#include <vector>

#include "catalogue.h"
#include "edit_history.h"
#include "stage_view.h"

// Sets the actor's look: "character": N (and no "sprite") for the game's, "sprite": "<mod>:<name>" (and no "character") for a mod's.
// Null when the reference is stale.
// The two sections of the character picker for a lower case search text: the looks of standing characters, and the "Effects and emotes" looks
// (effects, partners that follow the player, objects: actor_kinds.h); both are indexes in catalogue().looks.
void pickerSections(const std::string &lowerQuery, std::vector<int> &characters, std::vector<int> &other);
std::unique_ptr<EditCommand> makeSetCharacterCommand(const StageView &v, ItemRef actor, const CharacterEntry &who);

// Sets the "encounter" of one battle of a battle entry to `key` (a number of the game's or "<mod>:<name>"). Null when stale.
std::unique_ptr<EditCommand> makeSetEncounterCommand(const StageView &v, ItemRef battle, size_t slot, const std::string &key);

// A new encounter of the mod: the shape tables/field_encounters.json of a mod already uses (docs/modding/README.md, "Encuentros nuevos").
struct NewEncounter {
    std::string mod, name; // the row is named "<mod>:<name>"
    std::vector<EnemyChoice> enemies; // 1 to 3
    int ambushChance = 0, kind = 1, money = 0, exp = 0, digimonExp = 0;
};
// Adds the row to <mod>/tables/field_encounters.json (made when missing, the other rows kept) and reloads the catalogue.
// False with a reason in why when the name is not valid or already taken, or the file cannot be written. This writes a file of the mod
// at once; it is not part of the stage's undo history.
bool addModEncounter(const NewEncounter &e, std::string &key, std::string &why);
// A new special condition of the mod: the row "<mod>:<name>" of tables/special_conditions.json with its primitive, op and arg (a number, or a partner's name). Same rules as addModEncounter.
bool addModSpecial(const std::string &mod, const std::string &name, int primitive, int op, const std::string &arg, std::string &key, std::string &why);
// W36a: the opposite: takes the row "<mod>:<name>" out of tables/<table>.json (every other row kept; no file or no such row is fine). removeModSpecial does it for special_conditions.
bool removeModTableRow(const std::string &mod, const char *table, const std::string &name, std::string &why);
bool removeModSpecial(const std::string &mod, const std::string &name, std::string &why);

// Inspector pieces. The first shows the actor's current look and a button that opens the character picker; the second is one
// battle's encounter field (a button with the encounter's name that opens the encounter picker) and returns true in the frame a
// choice was made, with the key in `chosen`. `mod` is where a new encounter is written.
// drawCharacterField is one line for a grid cell: the look's name (cut to the room there is) and a "Change..." button. `width` of the
// encounter button is 0 for its text's size or -FLT_MIN for the room that is left.
void drawCharacterField(StageView &v, const CoreItem &actor);
bool drawEncounterField(const std::string &current, const std::string &mod, std::string &chosen, float width = 0.0f);
// The actor's look as text ("Ranger", "character 12", "(none)") and as a square picture of `size` pixels (the Inspector's header).
std::string actorCharacterName(const CoreItem &actor, const std::string &mod); // "Leomon"; empty when no name is proven
std::string actorLookLabel(const CoreItem &actor, const std::string &mod);  // mod: the stage's, for a bare "sprite" name
// A small picture (a PNG path, e.g. CharacterEntry::thumbPng) fitted in a square of `size` pixels at the cursor; a frame when there is none.
void drawThumbPng(const std::string &png, float size);
void drawActorThumb(const CoreItem &actor, float size, const std::string &mod);

// For the screenshot (--studio-shot-picker character|encounter): opens that picker at once; ready when its pictures are up.
void pickersRequestShot(const char *which);
bool pickersShotReady();
bool pickersShotStuck(); /* the requested picker never opened: the screenshot run must fail instead of waiting */

#endif
