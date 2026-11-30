// The "Main character" section of the content browser (World Editor W12, S9): the things that belong to the player character, gathered in one place: the
// balloons ("emotes") that float over a head, the satellite that follows the player and the player's own sprite. Each part shows its pictures, what it does,
// the stage scripts of the mod that use it and, for the sprite, the art tools that replace it. The model (the parts, the sprite folders, the uses) is plain data
// so --studio-test-main-character can check it without a window.
#ifndef DW3_STUDIO_CHARACTER_SECTION_H
#define DW3_STUDIO_CHARACTER_SECTION_H

#include <string>
#include <vector>

#include "content_index.h"
#include "emotes.h"

// One of the player's characters and the folder of its sprite (data/sprites/characters.json).
struct PlayerSprite {
    int character = 0;
    std::string folder; // "p002play"
    int frames = 0;     // the PNGs of the original folder; 0 when the data is not exported
    bool mods = false;  // the mod's own sprites/<folder> exists (only when a mod is asked)
};
// The player's characters in the order the game lists them (field_map.h FIELD_CHARACTER_PLAYER: 1, 2, 0x6A, 0x146, 0x147), with their sprites. `modDir` (may be
// empty) marks the folders the mod replaces. Empty when the export has no characters.json.
std::vector<PlayerSprite> playerSprites(const std::string &dataDir, const std::string &modDir);

// The Inspector's view of a "Main character" entry (key "emotes", "satellite" or "player-sprite").
void drawCharacterPart(const ContentEntry &e);

#endif
