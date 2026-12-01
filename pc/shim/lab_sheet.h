#ifndef PC_LAB_SHEET_H
#define PC_LAB_SHEET_H

/*
 * The Digimon Lab's own picture sheet, read from the player's disc (World Editor W34j; docs/formats.md 4.12b). Nothing of it is stored: the Studio decodes it
 * at run time to show the lab's chart the way the game draws it, and it never reaches a mod or the repository (ADR-001).
 *
 * The format (decoded from the game's code, src/menus/digimon_lab/lab.c and recipe_screen.c, and checked on the EU disc):
 *   - file FILE_LAB_SPRITES (EU 0x2C5) is an archive of two sprite sheets; entry 1 is the picture sheet: 54 parts of 32x32 pixels, mode 1 (8 bits a pixel),
 *     frame f (0..51) is one part drawn at (0, 0), each part has a palette of its own: row (clutY - 256) of the texture's CLUT block;
 *   - file FILE_LAB_SPRITES + 1 is the texture archive; its entry 2 (RLEN packed) is a TIM whose image the game loads at VRAM (0x140, 0x100) and whose CLUT
 *     (256 colours x 54 rows) it loads at (0x280, 0). The part's (u, v) are pixels of that image.
 *   - the picture of a Digimon is frame STGDGLAB_entries[].sprite of its id (49 ids, lab_chart.h labChartFrameOf); the big picture beside the chart is the same
 *     frame.
 */

#include <stddef.h>
#include <stdint.h>

#define LAB_SHEET_SIDE 32
#define LAB_SHEET_FRAMES 52

/* Decodes frame `frame` (0..LAB_SHEET_FRAMES-1) as 32x32 RGBA (colour 0x0000 transparent). `sheetFile` is the archive of the two sheets, `texFile` the
   texture archive. 0 on success, -1 when a file is not what it should be. */
int labSheetFrame(const uint8_t *sheetFile, size_t sheetLen, const uint8_t *texFile, size_t texLen, int frame, uint8_t rgba[LAB_SHEET_SIDE * LAB_SHEET_SIDE * 4]);

#endif
