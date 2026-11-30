#ifndef PC_STAGE_ART_H
#define PC_STAGE_ART_H

/*
 * Art by reference for the stages that mods add (ADR-021, W8a): what stage_new.c asks of the player's own exported data (<data>/stages/s<nnn>/, written from the disc)
 * to draw a stage whose picture and objects are partly the game's. A mod holds only numbers (ADR-001); every pixel read here is the player's, in memory, never saved.
 *
 *  1. Background parts. A stage-v2 "backgroundParts" entry {"stage", "from": [x, y, w, h], "to": [x, y], "mask"} copies a rectangle of an original's background over the
 *     stage's own picture (its background.png, or the original's named by "background"). saComposeBackground makes the 15-bit picture, saBuildPack cuts it into 128 px
 *     tiles with ONE PALETTE PER TILE (a tile of the PACK has its own 256 entry CLUT, map_pack.h), so a part with other colours than the picture still fits; a tile that
 *     ends with more than 256 colours (a part that crosses tile borders brings colours of up to four source tiles) keeps its 256 most used and the rest snap to the nearest
 *     of them, with a note that names the tile.
 *  2. Several object sheets. An object of the map names its sprite sheet ("sheet": n, an original stage), default the stage's "objectSheet". The game draws every object
 *     of a stage from ONE sheet entry and ONE image archive (FieldState.sheetEntry, imageFile), so a stage that uses two or more sheets gets a sheet and an archive made
 *     here from the pieces the player's data has for them (<data>/stages/s<nnn>/objects/objects.json and its PNGs, readable-assets A6.2): saMergeSheets packs the pieces of
 *     the frames the objects use into the 3 pages the objects have in VRAM (x 0x140 to 0x200, FIELD_OBJECTS_X to FIELD_SPRITES_X; 64 halfwords a page, 256 rows) and the 16
 *     rows of the alternate CLUT area (y 0x1F0), and writes a sprite sheet whose frame ids are the ones saMergeSheets hands back for each object.
 *
 * Limits (measured in the exported data of the EU disc, 294 stages: 129 use one page, 110 two and 55 three, and at most 12 of the 16 CLUT rows): 3 pages, 16 colour rows of
 * 256 for 8-bit pieces, 254 frame ids (the id 255 ends the list; only the frames the objects use take one: two objects of the same frame share it, and a frame range of a cycle takes one id each), and a 4-bit piece's palette takes 16 halfwords of a page. An object of a merged stage keeps its frame's own
 * palette: "clutRow" and the CLUT cycles (cycle 2 and 3) need palette rows the exported pieces do not have, so they are refused there.
 *
 * Portable C; the host tests (pc/stageartest.c) run it on synthetic data. Messages are one line, named after the member at fault.
 */

#include <stddef.h>
#include <stdint.h>

#include "../core/stage.h"

#define SA_PAGES 3        /* pages of the objects in VRAM: FIELD_OBJECTS_X 0x140 to FIELD_SPRITES_X 0x200, 0x40 halfwords each */
#define SA_PAGE_W 64      /* halfwords a page is wide */
#define SA_PAGE_H 256     /* rows a page has (y 0x100 to 0x1FF) */
#define SA_CLUT_ROWS 16   /* rows of the alternate CLUT area (y 0x1F0 to 0x1FF) */
#define SA_MAX_FRAMES CORE_OBJECT_PICTURES_MAX /* ids of a sheet: 254, 255 ends the list */
#define SA_MAX_SHEETS CORE_OBJECT_SHEETS_MAX /* distinct sheets one stage's objects may name */

/* ---- 1. background parts ---- */

typedef struct SaBackground {
    int w, h;          /* the picture in pixels */
    uint16_t *words;   /* w * h 15-bit colours with the STP bit set (0x8000 | b << 10 | g << 5 | r); 0x0000 is a transparent pixel of the stage's own picture */
} SaBackground;

/* One line of the log for something that does not stop the stage (a part whose source stage is not exported: it stays empty). NULL: say nothing. */
typedef void (*SaNote)(void *ud, const char *line);

/* Draws the picture of a stage and its parts. `own` is the stage's background.png (NULL when it names an original's: `borrowed` is then that stage's number and its
   exported background.png is the base). `dir` is the stage's folder (for the masks), `mapW` x `mapH` the map. `stageExists` says whether a stage number is one of the game's.
   0 and the picture, or -1 with the reason in err (a stage that is not the game's, a rectangle outside the source, a mask that is missing or the wrong size).
   *drawn is how many parts were copied (a part whose source is not exported is skipped with a note). */
int saComposeBackground(const char *dataDir, const char *dir, const PngImage *own, int borrowed, int mapW, int mapH, const CoreBackgroundPart *parts, int nParts,
                        int (*stageExists)(int), SaBackground *out, int *drawn, SaNote note, void *ud, char *err, size_t cap);
void saBackgroundFree(SaBackground *b);
/* 1 when the player's data has the exported background of the stage (<data>/stages/s<nnn>/background.png) */
int saHasSource(const char *dataDir, int stage);

/* A PACK of the picture: tiles of 128 x 128, each with its own palette, RLEN packed (map_pack.h). A tile that ended with more than 256 colours keeps its 256 most used and
   the rest take the nearest of them, with a note naming the tile. 0, or -1 with the reason (no memory, a PACK the format cannot hold). */
int saBuildPack(const SaBackground *bg, uint8_t **pack, size_t *packLen, SaNote note, void *ud, char *err, size_t cap);

/* ---- 2. several object sheets ---- */

typedef struct SaSheets {
    uint8_t *sheet; size_t sheetLen;   /* the sprite sheet: entry 0 of the stage's TMPK */
    uint8_t *images; size_t imagesLen; /* the image archive (FieldState.imageFile): one TIM a page, the first with the 8-bit CLUT rows */
    int nObjects;
    int *frame, *first, *last;         /* per object of the stage: its frame and its cycle's frames in the merged sheet, -1 for an object that does not use the sheet */
    int pages, clutRows, frames, parts; /* what the merge used: the measure of the limits */
} SaSheets;

/* Merges the sheets the stage's objects use. 0 and *out, or -1 with the reason in err (a sheet that is not a stage of the game, a limit passed, an object member the merge
   cannot honour). A sheet with no exported data is skipped with a note: its objects draw nothing. */
int saMergeSheets(const char *dataDir, const CoreStage *s, int (*stageExists)(int), SaSheets *out, SaNote note, void *ud, char *err, size_t cap);
void saSheetsFree(SaSheets *m);

#endif
