/*
 * The sprite effect tables of the built game (sprite_fx.h): FIGHTSTG_spriteEffects and FIGHTSTG_effectSheets (src/battle/battle_mode/sprite_effect.c, the version
 * the port is built from) read in place, and the files the battle menu's loader puts in VRAM (normal_battle/loader.c) for the sheets that bring no images of their
 * own. The tables are copied once into the layouts of sprite_fx.h; nothing is written down by hand here.
 */
#include <stdlib.h>

#include "engine/file.h"
#include "sprite_fx.h"

/* the game's layouts (include/battle/battle_mode/effect.h): SpriteEffectEntry and EffectSheet, as plain data */
typedef struct GameEntry {
    short id;
    short sheet;
    int file;
} GameEntry;

typedef struct GameSheet {
    int images;
    int sheet;
    int texX, texY;
} GameSheet;

_Static_assert(sizeof(GameEntry) == 8 && sizeof(GameSheet) == 16, "sprite_fx_game.c reads the game's SpriteEffectEntry and EffectSheet as bytes");

extern GameEntry FIGHTSTG_spriteEffects[];
extern GameSheet FIGHTSTG_effectSheets[];

/* normal_battle/loader.c WFIGHTMN_loadFiles: FILE_BATTLE_IMAGES_n goes to VRAM at these places with loadArchive; the sheets 0..3 sit there */
static const SfxPreload kPreloads[] = {
    {FILE_BATTLE_IMAGES_1, 0x140, 0x100},
    {FILE_BATTLE_IMAGES_2, 0x1C0, 0x100},
    {FILE_BATTLE_IMAGES_3, 0x200, 0x100},
    {FILE_BATTLE_IMAGES_4, 0x240, 0x100},
};

const SfxTables *sfxGameTables(void) {
    static SfxTables tables;
    static SfxEntry *entries;
    static SfxSheet *sheets;
    static int ready;

    if (ready) return &tables;
    {
        int n = 0, i, top = 0;

        while (FIGHTSTG_spriteEffects[n].id != -1) n++;
        entries = malloc(((size_t)n + 1) * sizeof *entries);
        if (entries == NULL) return NULL;
        for (i = 0; i < n; i++) {
            entries[i].id = FIGHTSTG_spriteEffects[i].id;
            entries[i].sheet = FIGHTSTG_spriteEffects[i].sheet;
            entries[i].file = FIGHTSTG_spriteEffects[i].file;
            if (entries[i].sheet + 1 > top) top = entries[i].sheet + 1; /* the sheets table has no end marker: it runs to the highest sheet an effect names */
        }
        entries[n].id = -1;
        entries[n].sheet = 0;
        entries[n].file = 0;
        sheets = malloc((size_t)(top > 0 ? top : 1) * sizeof *sheets);
        if (sheets == NULL) return NULL;
        for (i = 0; i < top; i++) {
            sheets[i].images = FIGHTSTG_effectSheets[i].images;
            sheets[i].sheet = FIGHTSTG_effectSheets[i].sheet;
            sheets[i].texX = FIGHTSTG_effectSheets[i].texX;
            sheets[i].texY = FIGHTSTG_effectSheets[i].texY;
        }
        tables.effects = entries;
        tables.sheets = sheets;
        tables.nSheets = top;
        tables.preloads = kPreloads;
        tables.nPreloads = (int)(sizeof kPreloads / sizeof kPreloads[0]);
    }
    ready = 1;
    return &tables;
}
