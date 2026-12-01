#ifndef PC_SPRITE_FX_MOD_H
#define PC_SPRITE_FX_MOD_H

/*
 * 2D battle effects a mod brings (W37f). A mod's folder effects/<name>/ holds effect.json ("sprite-effect-v1") and the PNGs it names; this unit reads it once when the mods load,
 * checks it and builds from it what the game's own sprite effect path reads (sprite_fx.h describes that path: a sprite sheet, a TIM archive with its picture, the animations),
 * so the battle draws a mod's effect with the game's code. Headless: no game, no GL; the Studio previews the built bytes with sprite_fx.c and the battle gets them as virtual files
 * (sprite_fx_hook.c). docs/modding/sprite-effects.md is the format.
 *
 *   { "format": "sprite-effect-v1",
 *     "replaces": 33,                      (optional: the effect of the game this one takes the place of; absent: a new effect, named "<mod>:<name>")
 *     "frames": [ { "image": "frames/a.png", "ticks": 4, "offset": [0, 0], "scale": [100, 100], "blend": "none" }, ... ] }
 *
 * What the game can draw decides the format. A sheet's texture is one 256 x 256 page of 4-bit texels, so every frame is an indexed PNG of at most 15 colours used (plus
 * transparent: tRNS or the palette entry the PNG marks) and all the frames together must fit the page with a row of palettes (16 colours a frame, four to a row) under
 * them: the build packs the frames in shelves and says how much was left over, or that they do not fit. Each frame is one part of the sheet; an animation shows them in order, each for
 * its `ticks`, at its `offset` from the effect's position and scaled (`scale`: percent of the picture's size, x and y); `blend` is the game's semi-transparency of the frame
 * ("none", "half", "add", "subtract", "quarter": the PS1's four modes). Everything is 16-bit in the game: offsets are -32768..32767 screen pixels, a scale 1..800 percent.
 */

#include <stddef.h>
#include <stdint.h>

#include "sprite_fx.h"

#define SFXM_MAX_FRAMES 128 /* a frame is a part with its own palette: 128 palettes are 32 rows of the page */
#define SFXM_PAGE 256       /* the texture page: 256 x 256 4-bit texels */
#define SFXM_COLOURS 15     /* a frame's colours: the 16th palette entry is transparent */
#define SFXM_TEX_X 896      /* where the page goes in VRAM (halfwords): the place the game's own effect sheets share, one effect at a time */
#define SFXM_TEX_Y 256
#define SFXM_FIRST_ID 3000  /* the id a new effect gets first; ids are kept for the run: adding an effect never renumbers the others */
#define SFXM_FILE_BASE 0x7E00 /* the synthetic file numbers sfxmIo serves, one to an effect (the Studio's preview); the game gets virtual files from pfs */

typedef struct SfxmFrame {
    char image[128];  /* path of the PNG inside the effect's folder */
    int ticks;        /* how long it shows, 1..600 */
    int offX, offY;   /* where it is drawn, from the effect's position */
    int scaleX, scaleY; /* percent, 1..800 (100: the picture's own size) */
    int blend;        /* -1 none, 0 half, 1 add, 2 subtract, 3 quarter */
} SfxmFrame;

typedef struct SfxmSpec {
    int replaces;     /* the game's effect this one replaces, -1 for a new effect */
    int nframes;
    SfxmFrame frames[SFXM_MAX_FRAMES];
} SfxmSpec;

/* An indexed picture of a frame: w*h palette indices, the palette and which entries are transparent. */
typedef struct SfxmPicture {
    int w, h;
    uint8_t *idx;
    int nPal;
    uint8_t rgb[256 * 3];
    uint8_t alpha[256]; /* 0 transparent .. 255 opaque, per palette entry */
} SfxmPicture;

void sfxmPictureFree(SfxmPicture *p);
/* Reads a PNG file (an indexed one: colour type 3, tRNS for the transparent entries); 0 or -1 with a reason. */
int sfxmPictureRead(const char *path, SfxmPicture *out, char *why, size_t whyCap);
/* A picture from an indexed PNG held in memory. */
int sfxmPictureFromPng(const uint8_t *png, size_t len, SfxmPicture *out, char *why, size_t whyCap);

/* The file (malloc'ed in *json) and back; the reader names the field a refusal is about. */
int sfxmSpecParse(const uint8_t *json, size_t len, SfxmSpec *out, char *why, size_t whyCap);
int sfxmSpecToJson(const SfxmSpec *s, char **json, size_t *len);

/* What the game's path reads, as one file of its own layout: three entries, the sprite sheet, the animations (one) and the TIMs (one: a 4-bit TIM of 64 x rows halfwords, no CLUT: the
   palettes are in its last rows). The game's own effect files are laid out the same way, and a script's "load" waits for the file. */
#define SFXM_ENTRY_SHEET 0
#define SFXM_ENTRY_ANIMS 1
#define SFXM_ENTRY_IMAGES 2
typedef struct SfxmBuilt {
    uint8_t *file; size_t fileLen;
    int ticks;                         /* how long the effect lasts */
    int atlasRows;                     /* the rows the pictures take; the palettes follow */
    int rows;                          /* the TIM's height: pictures + palettes */
} SfxmBuilt;

void sfxmBuiltFree(SfxmBuilt *b);
/* Packs the pictures (one per frame of `spec`, in order) into the page and writes the three files. 0 or -1 with a reason (a picture with more than 15 colours, too big, the frames do
   not fit the page). */
int sfxmBuild(const SfxmSpec *spec, const SfxmPicture *pics, SfxmBuilt *out, char *why, size_t whyCap);

/* ---- the mods' effects, read once ---- */

typedef struct SfxmEffect {
    char mod[64], name[48];  /* the folder names: the effect is "<mod>:<name>" */
    int id;                  /* what the game runs it as: the original's id for a replacement, else SFXM_FIRST_ID and up */
    int replaces;            /* -1 for a new effect */
    SfxmSpec spec;
    SfxmBuilt built;
} SfxmEffect;

/* Reads effects/<name>/effect.json of every active content mod (mods.h), in load order, and builds each; a folder that cannot be built is logged ("sprite-fx" channel:
   "<path> rejected: <why>") and left out. Forgets what was read before. Returns how many effects are ready. */
int sfxmLoad(void);
void sfxmReset(void);
int sfxmCount(void);
const SfxmEffect *sfxmAt(int i);
unsigned sfxmGeneration(void);              /* changes whenever the registry is read again: a cache of ids or lengths is stale then */
const SfxmEffect *sfxmFind(int id);          /* by the id the game runs it as */
int sfxmIdOfName(const char *fullName);      /* "<mod>:<name>" -> id, -1 when there is none */
const char *sfxmNameOfId(int id);            /* the name of a new effect's id, NULL for an id the game has itself or a replacement */
/* Builds `spec` with its pictures read from <dir> (what sfxmReadFolder does after parsing effect.json), so an edit not yet saved can be built. */
int sfxmBuildFolder(const char *dir, const SfxmSpec *spec, SfxmBuilt *built, char *why, size_t whyCap);
/* An effect built, opened as sprite_fx.h's SfxFx (the editor's preview of a frame list that is not in the registry): 0 and *out (free it with sfxClose), or -1 with a reason. */
int sfxmOpenBuilt(const SfxmBuilt *b, SfxFx **out, char *why, size_t whyCap);
/* The same for one folder (the Studio's editor reads the effect it is editing): the effect built from <dir>/effect.json, not entered in the registry. */
int sfxmReadFolder(const char *dir, SfxmSpec *spec, SfxmBuilt *built, char *why, size_t whyCap);
/* the ids names are looked up with (script_json.h ScriptNames), already filled in */
void sfxmInstallNames(void);

/* The game's tables with the mods' effects added (a replacement after the effect it replaces, as the game reads "the last one"), and an I/O that serves the mods' bytes under
   synthetic file numbers (SFXM_FILE_BASE and up) and everything else through `base`. For the Studio's preview: sfxOpen(sfxmTables(game), sfxmIo(&io), id, ...). */
const SfxTables *sfxmTables(const SfxTables *game);
const SfxIo *sfxmIo(const SfxIo *base);

#endif
