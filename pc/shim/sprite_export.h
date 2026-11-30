#ifndef PC_SPRITE_EXPORT_H
#define PC_SPRITE_EXPORT_H

/*
 * The original field sprites, one folder each (readable-assets A7.5, ADR-016): every FIELD/SPRT/<NAME>.BIN of the disc but the eight partner followers.
 *
 *   <data>/sprites/<name>/<NNN>.png     one indexed PNG per frame (NNN = the entry's index in the archive, 3 digits; 4 bits, its own 16-colour palette)
 *   <data>/sprites/<name>/sprite.json   the frames, animations and sets: "sprites-sprite-v1" (the fields of sprite_data.h's "sprite-v1")
 *   <data>/sprites/manifest.json        asset-manifest-v1 for the topic; `names` maps each folder to its disc identity ("p001play": "dw3:sprite/p001play")
 *
 * <name> is the lower case of the disc file's name (FIELD/SPRT/P001PLAY.BIN -> p001play, sprFolder in sprite_data.h): the game addresses these files by that name
 * (the stage's image tables and the actors' file words name the file, not a number), so it is the stable identity; the disc has no id for them, hence the identity
 * `dw3:sprite/<name>`. The followers of the eight original partners (P003PKEN ... P010PATA) are part of the partner bundles (partners/<name>/field/) and are not
 * written here. The files are what images/field/sprt/<NAME>/ held before A7.5, byte for byte (the JSON differs in the format name only).
 *
 *   <data>/sprites/characters.json      which sprite shows each character id of the game ("sprites-characters-v1", below); written by a full run when the host gave the character table
 *
 * characters.json answers "what does character N look like" from data instead of the game's memory. The chain, from the decomp: a field actor is made by FIELDSTG_createActor(character, ...)
 * (src/field/field_mode/actor.c), which sets `animFile = FIELDSTG_state.getFileEntry(character)` = FIELDSTG_fileEntries[character] (state.c; fieldstg.c), a word `(disc file number << 16) | entry`;
 * FIELDSTG_animateActor (actor_control.c) reads the set table at that entry of that file and plays its animations and frames. The file is a FIELD/SPRT/<NAME>.BIN, so the
 * character's pictures are the sprites/<name>/ folder (the `image` argument of the actor only picks the VRAM slot the frames are uploaded to; it never changes the file). The
 * disc number becomes a name through port_fs (pfsName). The eight partner followers (characters 3..10) are files of the partner bundles: they are listed with `partner` (0..7)
 * instead of `sprite`; their folder is the partners/ bundle whose manifest name maps to "dw3:partner/<n>" (field/ holds the frames). The player (character 2) is the file of its
 * first set; the game swaps it by animation set (actor_control.c SET_FILE_*), and the thumbnail only needs the first.
 *
 *     { "format": "sprites-characters-v1", "characters": { "11": { "sprite": "p011mino" }, "3": { "partner": 0 } } }
 *
 * A mod's mods/<mod>/sprites/<name>/<NNN>.png (or an edited data/sprites/<name>/<NNN>.png) replaces that frame through the override table of image_data.c
 * (imgSpriteOverridesBuild reads the sprites topic). A folder of a mod whose name is an original's is that sprite's frames, not a new sprite; any other name is a new
 * sprite of the mod (sprite_data.h, sprBankAdd).
 *
 * The disc side lists the disc through the same file list and sector reader as menu_export.h and writes through exp_core.h. Bump SPRITE_EXPORT_VERSION when the bytes
 * or the layout change. It is covered by pc/sprexptest.c.
 */

#include <stddef.h>
#include <stdint.h>

#include "menu_export.h"

#define SPRITE_EXPORT_VERSION 2

typedef struct SpriteExportStats {
    int sprites; /* sprite files converted */
    int frames;  /* PNGs */
    int skipped; /* 1 when everything was up to date and the disc was not read */
    int written, kept, newFiles, failed;
    long bytes;
} SpriteExportStats;

/* The game's character table, for characters.json (optional; without it the file is not written). entry(character) is FIELDSTG_fileEntries[character] ((file << 16) | entry, 0
   for none); fileName(file) gives the disc path of a file number ("AAA/DAT/FIELD/SPRT/P011MINO.BIN"), 1 when there is one. */
typedef struct SpriteCharacterSource {
    int count;
    int (*entry)(int character);
    int (*fileName)(int file, char *path, size_t cap);
} SpriteCharacterSource;
void spriteExportSetCharacters(const SpriteCharacterSource *src);
/* The characters.json text of `src` (malloc'ed, *len bytes), NULL on failure; *listed is how many characters it lists. Exposed for the host test. */
char *spriteCharactersJson(const SpriteCharacterSource *src, size_t *len, int *listed);

void spriteExportSetup(const char *dataDir, const MenuExportIo *io);
/* "all", or sprite names (p001play, P001PLAY) separated by commas or spaces. Synchronous. The number of sprites written or checked, 0 when up to date or when no
   name matches a sprite of the disc, or -1 when there is nothing to do (no data folder, no reader). */
int spriteExportRun(const char *spec);
void spriteExportTotals(SpriteExportStats *out);

#endif
