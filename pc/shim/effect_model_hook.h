#ifndef PC_EFFECT_MODEL_HOOK_H
#define PC_EFFECT_MODEL_HOOK_H

/* The battle's side of the 3D effect models a mod brings (effect_model_mod.h): see effect_model_hook.c. Call after emodLoad and after the virtual files were cleared. Returns how many
   effect models the battle now starts. The link must wrap FIGHTSTG_getEffectModelFile and FIGHTSTG_startEffectModel (pc/Makefile SFX_WRAPS). */
int emodHookInstall(void);

#endif
