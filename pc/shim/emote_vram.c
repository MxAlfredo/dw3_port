/*
 * The VRAM side of a mod's balloons (emote_mods.h): every frame of every emote takes one slot of the port's band (sprite_data.h), the same band the extra actor
 * images and the followers use, so there is one mechanism for a mod's own art in the field. The slots are made by pcEmotesAlloc, which pcFollowersBuild (boot.c)
 * calls right after the followers' own: the first slots of the band, the same places whatever the stage. A frame goes up (palette and texels) the moment it is
 * drawn, so a menu, a battle or a stage change that used the band does not matter; it is a few hundred bytes. The picture is drawn through a one-frame sheet
 * with the drawer pointed at the band for that one draw (as partner_art_vram.c does for a portrait).
 */
#include "engine/game.h"
#include <libgs.h>
#include <libetc.h>

#include "emote_mods.h"
#include "port_log.h"
#include "sprite_data.h"

static SprSlot sSlot[EM_MAX][EM_FRAMES_MAX];
static PaSheet sSheet[EM_MAX][EM_FRAMES_MAX];
static int sPlaced[EM_MAX]; /* 1 when every frame of the emote got a slot */

void pcEmotesAlloc(SprVram *v) {
    int i, f;

    for (i = 0; i < EM_MAX; i++) sPlaced[i] = 0;
    for (i = 0; i < emModsCount(); i++) {
        const EmEmote *e = emModsAt(i);
        int ok = 1;

        for (f = 0; f < e->nframes && ok; f++) {
            if (sprVramAlloc(v, e->art[f].w, e->art[f].h, &sSlot[i][f]) != 0) ok = 0;
        }
        if (!ok) {
            plogLine("emotes", "emote %s gets no slot in the port's VRAM band (no room left): its balloon draws nothing\n", e->name);
            continue;
        }
        for (f = 0; f < e->nframes; f++) {
            const SprSlot *sl = &sSlot[i][f];

            /* the place the game's own balloon pictures have (emote_mods.h): the same corner, so the picture is centred in the circle as theirs are */
            paSheetBuildSize(&sSheet[i][f], 0, e->art[f].w, e->art[f].h, sl->u, sl->v, sl->clutX - sl->x, sl->clutY - sl->y, EM_DRAW_X, EM_DRAW_Y);
        }
        sPlaced[i] = 1;
    }
}

int pcEmoteFrames(int index) {
    const EmEmote *e = emModsAt(index);

    return e != NULL && sPlaced[index] ? e->nframes : 0;
}

int pcEmoteTime(int index, int frame) {
    const EmEmote *e = emModsAt(index);

    return e != NULL && frame >= 0 && frame < e->nframes ? e->time[frame] : 1;
}

/* Draws frame `frame` of emote `index` with the game's balloon offset from (x, y) */
void pcEmoteDraw(SpriteDrawer *sprite, int index, int frame, s32 x, s32 y) {
    const EmEmote *e = emModsAt(index);
    const SprSlot *sl;
    RECT r;
    s32 tx, ty;

    if (e == NULL || !sPlaced[index] || frame < 0 || frame >= e->nframes) return;
    sl = &sSlot[index][frame];
    r.x = (short)sl->clutX;
    r.y = (short)sl->clutY;
    r.w = 16;
    r.h = 1;
    LoadImage(&r, (u_long *)e->art[frame].pal);
    r.x = (short)sl->imageX;
    r.y = (short)sl->imageY;
    r.w = (short)e->art[frame].rowHw;
    r.h = (short)e->art[frame].h;
    LoadImage(&r, (u_long *)e->art[frame].img);
    tx = sprite->tpageX;
    ty = sprite->tpageY;
    sprite->setTexture(sl->x, sl->y);
    sprite->draw((s32 *)&sSheet[index][frame], 0, x, y);
    sprite->setTexture(tx, ty);
}
