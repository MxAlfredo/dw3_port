#ifndef PC_STAGE_NEW_H
#define PC_STAGE_NEW_H

/*
 * The loader of the field stages that mods add (new-stages T5, ADR-012, docs/stages.md section 13).
 *
 * A mod's mods/<mod>/stages/<name>/ (a folder that is not s<nnn>; s<nnn> is an original stage) holds a stage-v2 (core/stage.h, ADR-018): stage.json (the header and the sections as lists with an "id") and PNGs of the map
 * (indexed, one pixel per pixel of the map): background.png cut into 128 px tiles (a Z_STAGE PACK, map_pack.h), floor.png, triggers.png and areas.png (the three
 * layers of the TMPK, map_layers.h). The stage is "<mod>:<name>", the folder name being the name.
 *
 * Order of use (pc/boot.c pcInstallStageMods; each step needs the one before it):
 *   1. nsScan(host): loads every stage folder with the core (coreStageLoad), validates it (coreStageValidate: the planes, the caps of the engine, the ids, a trigger
 *      cell that names a slot the list lacks...), judges what only the game knows (the fallback stage, the banner texts) and builds the TMPK and the PACK in memory;
 *      a stage that is not valid is refused here whole ("[stages] <path> rejected: <reason>") and is never registered; the others are msRegister'ed (mod_stages.h).
 *      The spawns go to MsStage.spawns; the game starts at the first;
 *   2. msSeal();
 *   3. smLoad(host) with host->newCheck = nsCheck and host->stageRefused = nsRefuse: reads the sections (the stage patch layer's own parser), asks nsCheck whether
 *      the map and the sections agree, and refuses a stage whole when they do not;
 *   4. nsInstall(): the virtual files of the stages that stood (msSetFiles) and what the field's setup reads (MsStage).
 *
 * Portable C. It reads the folder with core/stage.h; the game side stays in pc/boot.c (pcModStageSetup).
 */

#include <stddef.h>

#include "mod_stages.h"
#include "stage_mods.h"

#define NS_DIR "stages" /* the topic of the original stages too; s<nnn> folders are the originals, any other folder is a new stage */
#define NS_FILE "stage.json"
#define NS_CELL 128         /* the size of a map tile: the PACK is cut into tiles of this size (the core checks the map is a multiple of it) */

/* Step 1. Returns how many stages it registered. Forgets what an earlier call kept. */
int nsScan(const SmHost *host);

/* Step 3's callbacks (SmHost.newCheck, SmHost.stageRefused). nsCheck: 0 when the stage's trigger and area cells name only slots and battle areas its sections define (the core
   already refuses a stage whose planes name more than its lists hold, so this stays as the host's second look at what smLoad actually parsed). */
int nsCheck(const char *key, const SmNewInfo *info, char *why, size_t whySize);
void nsRefuse(const char *key);

/* Step 4. Returns how many stages it installed. Frees what the scan kept. */
int nsInstall(void);

/* Finds the game's own numbers a stage that borrows from an original needs (stage-v2 "background": {"stage": n} and "objectSheet": n): the PACK file of the background (MsStage.packFile) and
   the sprite sheet reference of the objects (MsStage.sheetRef), read from <data>/stages/s<nnn>/stage.json, the export of the player's own disc. 1 when everything the stage names is known;
   0 (and a line in the log) when the data is not written yet, so a stage that starts first asks again (pc/boot.c pcModStageSetup). Does nothing for a stage that borrows nothing. */
int nsResolveRefs(MsStage *ms);

/* Forgets everything (a reload, or the end of a test). */
void nsReset(void);

/* How many stages the scan kept (before a check refused any) */
int nsPending(void);

#endif
