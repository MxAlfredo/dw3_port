#ifndef PC_EMOTE_MODS_H
#define PC_EMOTE_MODS_H

/*
 * The balloons a mod brings (World Editor W9/W12, "emote-v1"). The game's balloon over a head has 11 pictures (stage_vocab.h SCV_BALLOON_STYLES); a mod adds
 * its own kinds as a folder:
 *
 *   mods/<mod>/emotes/<name>/emote.json   {"format": "emote-v1", "name": {"eng": "Surprise", "es-419": "Sorpresa"},
 *                                          "frames": ["0.png", "1.png"], "time": [20, 20]}
 *   mods/<mod>/emotes/<name>/<frame>.png  one indexed PNG per frame, exactly EM_W x EM_H (24 x 24) pixels, at most 16
 *                                          colours (EM_COLOURS), index 0 transparent
 *
 * "time" is how long each frame stays, in the game's frame time (the unit of the game's own balloon rows, FIELDSTG_triggerAnims: 22 is the usual
 * half beat); 1 to 255, one per frame. The animation repeats while the balloon stays open. A script names the emote as the command of a balloon row,
 * ["command", 803, "<mod>:<name>", <character>] (the style "<mod>:<name>" of the Studio's "balloon" row), which core/stage_codes.c compiles to the number
 * SC_EMOTE_COMMAND_BASE + the emote's index here.
 *
 * Mods load once (modsInit before emModsLoad); the registry is served from memory and never polled. The folders are read in mod load order, a mod's own
 * in name order, so an index does not depend on the file system. A folder that does not read is skipped whole with a line "<path> rejected: <why>" (the
 * validator, --validate-mod, shows it). The VRAM side (slots, upload, drawing) is emote_vram.c.
 *
 * Portable C, no game header.
 */

#include <stddef.h>

#include "partner_art.h"

/* The size of a balloon picture, measured in the export of the game's own balloon frames (images/field/fieldcom/02_00.json, atlas of FIELD/FIELDCOM.BIN entry 0):
   the red "!" (frame 0) and the grey scribble (frames 1 and 2) are each one piece of 24 x 24 pixels, mode "4bit" (16 colours, index 0 clear), drawn at (-12, -32)
   from the balloon's point (pc/field/balloon.c draws at the actor's x, y - 0x1B). A mod's picture is exactly that size and is drawn at that place, so it sits in the
   bubble's circle as the game's own do. */
#define EM_W 24
#define EM_H 24
#define EM_DRAW_X (-12)
#define EM_DRAW_Y (-32)
#define EM_COLOURS 16
/* The safe ink area, measured in the same export: the open bubble (frame 53, a 24 x 30 piece at the same corner) is white (palette index 1) inside a rim of 2 to 4;
   the largest rectangle of pure white over the icon canvas is columns 3-19, rows 2-19 (17 x 18), and the ink of the game's own pictures (the "!" at columns 9-13, rows 4-18;
   the two scribbles at columns 4-19, rows 3-19 together) is the 16 x 17 box below, inside it. Ink outside that box covers the bubble's rim. It is a warning, not a refusal. */
#define EM_SAFE_X 4
#define EM_SAFE_Y 3
#define EM_SAFE_W 16
#define EM_SAFE_H 17
#define EM_FRAMES_MAX 16 /* frames of one emote */
#define EM_MAX 128       /* emotes the port holds */

typedef struct EmEmote {
    char name[128];     /* "<mod>:<name>" */
    char mod[64];       /* the mod's folder name */
    char label[2][96];  /* the shown name: [0] English, [1] es-419 ("" when the file has none) */
    int nframes;
    int time[EM_FRAMES_MAX]; /* frame time units, 1..255 */
    PaArt art[EM_FRAMES_MAX];
} EmEmote;

/* How many pixels of a frame (index 0 is clear) are outside the safe ink area */
int emInkOutsideSafe(const PaArt *a);

/* Reads every active mod's emotes/ (after modsInit, before the stage scripts are read: they name emotes) and gives core/stage_codes.c its names. Returns how many
   emotes registered. */
int emModsLoad(void);
void emModsFree(void);
int emModsCount(void);
const EmEmote *emModsAt(int index);
int emModsFind(const char *name); /* the index of "<mod>:<name>", -1 when there is none */
const char *emModsName(int index);

#endif
