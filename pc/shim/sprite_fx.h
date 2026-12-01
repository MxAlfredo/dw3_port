#ifndef PC_SPRITE_FX_H
#define PC_SPRITE_FX_H

/*
 * The game's 2D battle effects ("sprite effects") as pictures, with no game, no GL and no window (W37b): an effect id becomes its sprite sheet and its
 * animations, and every 1/60 s tick of it an RGBA frame. A future server or tool can reuse it as it is; the Studio draws the frames, the proof hashes them.
 *
 * What the game does, and what is followed here (src/battle/battle_mode/):
 *   - sprite_effect.c: FIGHTSTG_spriteEffects names, per effect id, a sheet (FIGHTSTG_effectSheets: the TIM archive a script loads for it with the script's
 *     command 3/1, the sprite sheet, where its texture goes in VRAM) and a file entry: an archive of up to 30 animations. FIGHTSTG_startSpriteEffect starts one
 *     SpriteAnim per animation; the effect ends when they all have.
 *   - sprite_anim.c: an animation is `flags, stride, duration`, the 9 values of its first frame (frame, CLUT row, x, y, scale x, scale y, rotation x, y, z) and one
 *     row of `stride` values per tick holding the values whose bit is set in `flags`, in that order; a value a row leaves out keeps what it had. It draws when
 *     both scales are not 0, and is over after `duration` ticks (FIGHTSTG_battle.frames is the 60 Hz frames an update takes: one at normal speed).
 *   - gfx/sprite_drawer.c: the sheet's frame is a list of parts (rectangles of the texture); drawn at (x, y) as plain sprites, or as quads rotated (RotMatrixYXZ)
 *     and scaled (ScaleMatrix, 0x1000 = 1.0) about the effect's position when the animation scales or rotates. The CLUT is the part's, at the texture's
 *     position, plus the frame's row and the animation's CLUT row.
 *   - gfx/tim_loader.c: the TIM archive goes to VRAM entry by entry, each 0x40 halfwords to the right of the one before (RLEN-packed entries unpacked first); a
 *     TIM's image block is copied to VRAM as it is (the sheets keep their palettes in its last rows). The first sheets have no archive of their own: the battle
 *     menu's loader (normal_battle/loader.c) put their images in VRAM, and SfxPreload names those files.
 *
 * Approximated, and said in SfxFx.approx: the order the game's ordering table draws overlapping parts in, the semi-transparency (a frame with a blend mode gives its
 * semi-transparent texels an alpha: the picture has no background to blend with), the rotation matrix (the game's fixed-point table to within a rounding), the
 * quads (an inverse mapping per pixel, the GPU's own is affine per triangle), parts with 8-bit textures (not drawn), and reads past the end of an entry (zeros).
 * The 3D position of an effect is not applied: sfxRender takes the screen position the effect stands at.
 *
 * The tables are the game's own (FIGHTSTG_spriteEffects, FIGHTSTG_effectSheets: shim/sprite_fx_game.c hands them over from the built game); nothing of the disc is
 * kept here: files are read through SfxIo, on demand, and the pictures are made at run time.
 */

#include <stddef.h>
#include <stdint.h>

#define SFX_VRAM_W 1024
#define SFX_VRAM_H 512
#define SFX_MAX_TICKS 2048 /* an animation longer than this is refused (the game's longest is a few hundred) */

typedef struct SfxEntry {
    int id; /* the effect id; -1 ends the list */
    int sheet; /* its sheet: an index of SfxTables.sheets */
    int file;  /* (disc file << 16) | entry: the archive of its animations */
} SfxEntry;

typedef struct SfxSheet {
    int images;     /* (file << 16) | entry: the TIM archive the script loads for it, 0 when the battle menu's loader put it in VRAM */
    int sheet;      /* (file << 16) | entry: the sprite sheet, 0 for none */
    int texX, texY; /* where its texture is in VRAM */
} SfxSheet;

/* what the battle menu's loader puts in VRAM before the battle: `file` (the archive itself, no entry), loaded at (x, y) with the TIM loader */
typedef struct SfxPreload {
    int file;
    int x, y;
} SfxPreload;

typedef struct SfxTables {
    const SfxEntry *effects; /* ended by id -1 */
    const SfxSheet *sheets;
    int nSheets;
    const SfxPreload *preloads;
    int nPreloads;
} SfxTables;

typedef struct SfxIo {
    /* the bytes of disc file `file` (malloc'ed, the caller frees), NULL when it cannot be read */
    unsigned char *(*file)(void *ud, int file, size_t *len);
    void *ud;
} SfxIo;

/* SfxFx.approx */
enum {
    SFX_APPROX_ORDER = 1,  /* overlapping parts are drawn in the order the ordering table should give them */
    SFX_APPROX_BLEND = 2,  /* a semi-transparent frame is given an alpha instead of being blended with what is behind it */
    SFX_APPROX_ROT = 4,    /* a rotated frame: the matrix is computed to within the table's rounding */
    SFX_APPROX_MODE1 = 8,  /* a part with an 8-bit texture (its other CLUT) is not drawn */
    SFX_APPROX_BOUNDS = 16 /* an animation or sheet reads past the end of its entry: zeros */
};

/* The values of one animation at one tick (sprite_anim.c's task fields) */
typedef struct SfxState {
    int16_t frame, clutRow, x, y, scaleX, scaleY, rotX, rotY, rotZ;
    int drawn; /* 1 when the game draws it (both scales are not 0) */
} SfxState;

typedef struct SfxFx SfxFx;

/* The effect `effect`: 0 and *out (free it with sfxClose), or -1 with one line in `why` (no such effect, a file cannot be read, a damaged entry...) */
int sfxOpen(const SfxTables *t, const SfxIo *io, int effect, SfxFx **out, char *why, size_t whyCap);
void sfxClose(SfxFx *fx);

int sfxTicks(const SfxFx *fx);          /* how many ticks the effect lasts: the longest of its animations */
int sfxAnimCount(const SfxFx *fx);
int sfxAnimTicks(const SfxFx *fx, int anim);
int sfxApprox(const SfxFx *fx);         /* SFX_APPROX_* that apply to some tick of it */
/* the values of animation `anim` at `tick` (0 and *out), or -1 when the animation is over or out of range */
int sfxState(const SfxFx *fx, int anim, int tick, SfxState *out);
int sfxSheetFrames(const SfxFx *fx);    /* how many frames the sheet has */
/* the effect at `tick` drawn into `rgba` (w x h x 4, cleared first): the effect's screen position is (posX, posY) in canvas pixels, plus each animation's own offset.
   Returns how many pixels it drew (0: an empty frame, or a tick past the end). */
int sfxRender(const SfxFx *fx, int tick, int w, int h, int posX, int posY, uint8_t *rgba);

/* The ids of the effects the tables have, ascending, up to `max`; returns how many there are. */
int sfxEffectIds(const SfxTables *t, int *ids, int max);

/* The tables of the built game (shim/sprite_fx_game.c): FIGHTSTG_spriteEffects, FIGHTSTG_effectSheets, and the files the battle menu's loader puts in VRAM. */
const SfxTables *sfxGameTables(void);

#endif
