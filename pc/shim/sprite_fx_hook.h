#ifndef PC_SPRITE_FX_HOOK_H
#define PC_SPRITE_FX_HOOK_H

/* The battle's side of the 2D effects a mod brings (sprite_fx_mod.h): see sprite_fx_hook.c. Call after sfxmLoad and after the virtual files were cleared (pfsClearVirtualFiles). Returns how many
   effects the battle now draws. The link must wrap FIGHTSTG_findEffectSheet and FIGHTSTG_startSpriteEffect (pc/Makefile SFX_WRAPS). */
int sfxHookInstall(void);
/* The three in one, for the sprite effects and the 3D effect models of the mods: what digimon_ext.c's digimonExtLoad calls first (a weak reference: units that do not link this one skip it). */
void sfxmLoadAll(void);

#endif
