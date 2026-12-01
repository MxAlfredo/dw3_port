// What the pickers choose from (T5i): the characters an actor can be and the encounters a battle can start. Both are read
// from the exported data (portPath(PP_DATA)) and the enabled mods only; nothing here touches a game global.
#ifndef DW3_STUDIO_CATALOGUE_H
#define DW3_STUDIO_CATALOGUE_H

#include <string>
#include <vector>

#include "actor_kinds.h"

// An actor's look: one of the game's characters ("character": N) or a sprite a mod brings ("sprite": "<mod>:<name>").
struct CharacterEntry {
    int id = -1;           // the game's number; -1 for a mod's sprite
    std::string sprite;    // "<mod>:<name>" for a mod's sprite, empty for the game's
    std::string name;      // the character's name ("Leomon"), empty when none is proven: see nameSource
    enum class NameFrom { None, Partner, PartnerSprite, Talks, Disagree } nameFrom = NameFrom::None; // where name comes from (None: no talk names the character)
    int nameVotes = 0, nameTotal = 0; // when the name comes from the talks: the lines that name it and the lines that name anybody
    std::string folder;    // the sprite folder that shows the character ("p160ngir"); empty for a mod's sprite
    std::vector<int> sameLook; // the other characters that use the same sprite folder, ascending
    std::string label;     // what the list shows: "27 Leomon", "character 27", "training-field:sign"
    std::string thumbPng;  // the first frame facing down, a PNG path; empty when there is no sprite to show
    std::string search;    // lower case text the search box looks in
    int look = -1;         // index in Catalogue::looks of the look this character has
};

// One look: the characters that share a sprite folder (or a partner's follower sprite) look exactly the same, so the picker shows ONE card for them.
// A mod's sprite is a look of its own, and so is a character the game gave no folder.
struct CharacterLook {
    std::string key;       // the sprite folder, "partner:<key>" for a partner's follower, "sprite:<mod>:<name>" or "id:<n>" otherwise
    bool partner = false;  // a partner's follower
    std::string name;      // the agreed name of its characters ("Guilmon"); empty when none has one
    std::string folder;    // the sprite folder; empty for a mod's sprite
    std::string label;     // what the card shows: "Guilmon", "Guilmon (partner)", "character 64", a mod sprite's short name
    std::vector<int> ids;  // the game's characters with this look, ascending (empty for a mod's sprite)
    int first = -1;        // index in Catalogue::characters of the lowest id (the one picking the card uses when the actor has none of the look)
    std::string thumbPng;
    ActorKind kind = ActorKind::Character; // what it is in the game (actor_kinds.cpp): the kind of its lowest id; a mod sprite is a Character
    std::string search;    // lower case: the label, every id and the folder
};

// One encounter a battle slot can name: a number of the game's table or "<mod>:<name>" of a mod's own.
struct EncounterEntry {
    std::string key;                  // "12" or "training-field:lower-coelamon": what "encounter" holds
    std::string title;                // the Digimon in it: "Numemon, Numemon"
    std::string source;               // "game" or the mod's name
    std::vector<std::string> members; // one line per enemy: "Numemon  Lv 9"
    std::vector<std::string> enemyRefs; // the Digimon of each member as a reference the previews take (previews.h): "dw3:digimon/<fighter>" or "<mod>:<key>"; empty when it is not known
    std::string mod;                  // a mod's encounter: the mod a bare enemy key belongs to
    std::string search;
};

// An enemy the "new encounter" form can start from: a row of the game's field_enemies table.
struct EnemyChoice {
    int fighter = 0, level = 1, hp = 1, mp = 0, strength = 16;
    std::string name; // "Numemon"
    int row = 0;
};

struct Catalogue {
    std::vector<CharacterEntry> characters;
    std::vector<CharacterLook> looks; // the characters grouped by look, in the order of their lowest id; the mods' sprites last
    std::vector<EncounterEntry> encounters;
    std::vector<EnemyChoice> enemies;
    int withSprites = 0;       // how many characters have a thumbnail
    bool exported = false;     // the data folder has the tables (the export was run)
    std::string dataDir;
};

// The hooks the host gives the Studio (studio.h). characterSprite may be null; then the game's characters show no sprite.
typedef int (*CharacterOkFn)(int character);
typedef int (*CharacterSpriteFn)(int character, char *name, size_t cap);
void catalogueSetHooks(CharacterOkFn ok, CharacterSpriteFn sprite);

// Loads both catalogues the first time and after catalogueReload(); the result lives until the next reload.
const Catalogue &catalogue();
void catalogueReload();

// The character an actor's "character"/"sprite" names. A bare sprite name ("river-digimon") is a sprite of `mod`, the mod of the file that
// names it, the rule the game's loader follows (pc/shim/stage_mods.c, "sprite"); empty `mod` takes the name as written.
const CharacterEntry *findCharacter(const Catalogue &c, int id, const std::string &sprite, const std::string &mod = "");
// The character a card of the picker gives an actor: the actor's own (`currentId`) when it already has that look,
// else the look's lowest id.
const CharacterEntry &characterForLook(const Catalogue &c, const CharacterLook &look, int currentId);
const EncounterEntry *findEncounter(const Catalogue &c, const std::string &key);

// What the character table and the stages' talks prove about one folder of the game's data/sprites ("p047leom"): the name the characters that use it agree on
// ("Leomon") and where that name comes from. False when no character of the catalogue uses the folder (nothing is then claimed about it).
struct SpriteIdentity {
    std::string name;   // empty when the folder is used by a character the game gives no proven name
    CharacterEntry::NameFrom from = CharacterEntry::NameFrom::None;
    std::string thumbPng;
};
bool spriteIdentity(const Catalogue &c, const std::string &folder, SpriteIdentity &out);
// The picture that stands for a sprite folder (absolute path of a folder holding sprite.json and frame PNGs): the first frame of the first animation facing down,
// else its lowest numbered PNG; empty when the folder has none.
std::string spriteDirThumb(const std::string &dir);

#endif
