#ifndef CORE_STAGE_H
#define CORE_STAGE_H

/*
 * The headless stage model (ADR-018 section 2), part of libdw3core: portable C99, libc only, no game header, no
 * global state. A CoreStage is the stage-v2 folder in memory:
 *
 *   stages/<name>/stage.json   the header and the lists (docs/modding/schema/stage-v2.schema.json)
 *   stages/<name>/floor.png    required: one pixel per pixel of the map, the index is the cell's floor value
 *   stages/<name>/floor1.png   optional: the second floor (FIELD_MAP_FLOOR1), same format and size as the floor
 *   stages/<name>/areas.png    optional: the index n is the n-th entry of "battles" (0 none)
 *   stages/<name>/triggers.png optional: the index is direction << 5 | slot (0 none)
 *   stages/<name>/background.png optional: the picture of the map, an indexed PNG with its palette
 *
 * The model has no caps: lists are dynamic arrays and the planes keep their full resolution. The caps of the
 * engine live in coreEngineLimits and are reported by coreStageValidate as problems, never as load failures.
 *
 * Loading keeps what it understands in typed fields and everything else as JSON, in order, so a save loses nothing:
 * coreStageSave(coreStageLoad(x)) writes the same text twice (save -> load -> save is byte-identical).
 * What a view of the map needs is typed: the header numbers, and for every item of spawns, slots, actors, events
 * and battles its id, x, y, dir and area. A member that is present but the wrong shape (an x that is not a whole
 * number) is not typed: it stays in `rest` and validation names it.
 */

#include <stddef.h>
#include <stdint.h>

#include "json.h"
#include "png_read.h"
#include "stage_codes.h"

#define CORE_STAGE_FORMAT "stage-v2"
#define CORE_STAGE_FILE "stage.json"

/* The caps of the engine today. Raising a cap means changing the engine and this table (ADR-018 section 3). */
typedef struct CoreEngineLimits {
    int maxMapCells;        /* cells of the map each way */
    int cellPixels;         /* pixels of a cell: the map's size is a multiple of it */
    int maxBackgroundTiles; /* tiles of the background (one tile a cell) */
    int maxTriggerSlots;    /* slots of a stage that the triggers plane can name: 0..31, the 5 bits of a cell (core/stage.c says where the field reads them) */
    int maxBattlesPerArea;  /* battles of one entry of "battles" */
} CoreEngineLimits;

extern const CoreEngineLimits coreEngineLimits;

/* a rectangle of the map in pixels; facing is a direction when hasFacing */
typedef struct CoreArea {
    int x, y, w, h;
    int hasFacing;
    int facing;
} CoreArea;

/* One entry of a list. id is NULL when the file has none (validation asks for it). */
typedef struct CoreItem {
    char *id;
    int hasX, hasY, hasDir, hasArea;
    int x, y, dir;
    CoreArea area;
    ExtJson rest; /* every other member, as an object (t 2), in file order */
} CoreItem;

typedef struct CoreItemList {
    CoreItem *v;
    int n;
} CoreItemList;

/* A file of the stage's folder the stage keeps in memory with its bytes: the mask PNGs of "backgroundParts" (W15). coreStageLoad reads the ones a part names, coreStageSave
 * writes them all and takes out the "piece-*.png" files of the folder that are no longer in the list, so an edit that adds or drops one is undone and saved like the planes. */
typedef struct CoreStageFile {
    char name[64];
    uint8_t *data;
    size_t len;
} CoreStageFile;

typedef struct CoreStage {
    char *schema; /* "$schema", NULL when absent */
    char *format; /* "format" as read */
    int hasTextFile, textFile;
    int hasSoundBank, soundBank;
    ExtJson other; /* the members that are not typed (about, fallback, music, spriteColor, banner, fishing, ...), an object, in file order */
    CoreItemList spawns, slots, actors, events, battles;
    CoreItemList objects; /* the map's pieces (trees, signs): id, x, y; the piece they draw is in `rest` (ADR-019 section 3) */
    /* "hiddenSpots": {"add": [{"x", "y"}...], "prize": {...}} (the kick trees). The points are the typed list `hiddenSpots` (items without an id: x, y and
     * whatever else they hold in `rest`); every other member of the section (the shared prize table) stays as JSON in `spotsRest`. A section that is not an
     * object, or whose "add" is not a list of objects, is not understood: it stays in `other` and hasSpots is 0. The section is written where it was read
     * (spotsPos members of `other` before it; spotsAddPos members of spotsRest before "add", -1 when the file had no "add"). */
    int hasSpots;
    int spotsPos, spotsAddPos;
    ExtJson spotsRest; /* an object (t 2) */
    CoreItemList hiddenSpots;
    PngImage floor, floor1, triggers, areas, background; /* px NULL: the plane is absent */
    CoreStageFile *files;                                /* the mask PNGs, in the order they were added */
    int nFiles;
    struct CoreMaterial *materials; /* the materials the parts name, as the mod's folder has them (coreStageResolveMaterials); never saved */
    int nMaterials;
    /* Floor by reference (W32, coreStageComposeFloor): once the original's cells are in floor / floor1, these hold what the mod's own files say, so a save writes
     * the mod's base and never the original's cells (ADR-001). floorCover: bit 0 = the cell of floor came from a part, bit 1 = the cell of floor1 did. */
    PngImage floorBase, floor1Base;
    uint8_t *floorCover;
    int floorComposed;
} CoreStage;

/* The in-memory file `name` of the stage (NULL when there is none) and a way to set it (a copy of data is kept; len 0 removes it). 0, or -1 out of memory / name too long. */
const CoreStageFile *coreStageFileGet(const CoreStage *s, const char *name);
int coreStageFileSet(CoreStage *s, const char *name, const uint8_t *data, size_t len);

/* One finding of validation. path points at the field like a JSON pointer: "/slots/2/area/w", "/floor.png". */
typedef struct CoreProblem {
    int warning; /* 1: worth a look, the stage still works; 0: the stage cannot be used */
    char path[96];
    char message[256];
} CoreProblem;

typedef struct CoreProblems {
    CoreProblem *v;
    int n, cap;
} CoreProblems;

void coreStageInit(CoreStage *s); /* an empty stage (format stage-v2, no spawns, no planes) */
void coreStageFree(CoreStage *s);

/* Reads an exported original stage (the stage-v1 version 5 folder of `boot --export-all`: stage.json plus floor.png,
 * floor1.png, areas.png, triggers.png and background.png) into the model, so the Studio can show it. Pure core: the few
 * stage-v1 fields it reads are
 *   stage       number (the stage id, kept in other.original.stage), name (string, optional: kept in other.original.name)
 *   start       {x, y, dir}                       -> spawn "start"
 *   slots[]     {x, y, w, h, ...}                 -> slot-<i> (area = the rectangle, the rest kept)
 *   actors[]    {x, y, dir, ...}                  -> actor-<i>
 *   events[]    {x, y, w, h, ...}                 -> event-<i>
 *   battles[]   {area, ...}                       -> battle-<i> (area stays a number in rest)
 *   objects[]   {id, x, y, ...}                   -> objects (id from the export, obj-<n> when it has none)
 * A member the export gives an id ("id" or "key") keeps it; the others get <kind>-<index>. Anything not read stays in `rest`.
 * 0, or -1 with a reason when stage.json or floor.png is missing or not what is described. Not for saving as stage-v2. */
int coreStageFromOriginal(const char *dir, CoreStage *s, char *why, size_t whySize);

/* Makes the model hold the "hiddenSpots" section `hs` (a clone is taken; hs is not changed): the typed points and the rest. 0; 1 when the section is not understood
 * (the model is not changed); -1 out of memory. For a stage patch's "hiddenSpots" (same shape) too. The model must have no section yet. */
int coreStageSpotsRead(CoreStage *s, const ExtJson *hs, int posInOther);
/* Writes the section as the value of a member at `depth` (the member's own depth: 1 in a stage file). */
void coreStageSpotsWrite(ExtJsonBuf *b, const CoreStage *s, int depth);
/* Gives a stage that has no section an empty one ("hiddenSpots": {"add": []}) placed after its other members. */
void coreStageSpotsEnsure(CoreStage *s);

/* The numbers a stage-v2 keeps about the original stages (ADR-019 section 3); 0 when the stage does not have the member.
 *   coreStageOriginalNumber   the stage a coreStageFromOriginal model came from (other.original.stage)
 *   coreStageBackgroundStage  "background": {"stage": N}: the stage whose PACK file is the map's picture (the mod ships no background.png)
 *   coreStageObjectSheet      "objectSheet": N: the stage whose sprite sheet draws every object of the stage (one sheet a stage) */
int coreStageOriginalNumber(const CoreStage *s);
int coreStageBackgroundStage(const CoreStage *s);
int coreStageObjectSheet(const CoreStage *s);

/* Materials (W16c): a mod's own tiling picture that paints the ground like the grass does.
 *   mods/<mod>/materials/<name>.png   an indexed square PNG whose side divides 128 (8, 16, 32, 64, 128), so a painted square never crosses a 128 px tile of the background
 *   mods/<mod>/materials/<name>.json  {"floor": N, "about": "..."}: N is the floor value the square gets (0 closed, 1 flat, 2-7 and 16-23 ramps); "about" is for the modder
 * A part names it "<mod>:<name>" (any mod's, resolved from the stage's folder mods/<mod>/stages/<stage>/). */
#define CORE_MATERIAL_MAX 96
typedef struct CoreMaterial {
    char ref[CORE_MATERIAL_MAX]; /* "<mod>:<name>" */
    int size;                    /* the side in pixels; 0 when the PNG is not there or is not an indexed PNG; a wrong side is kept, the validator says so */
    int w, h;                    /* the PNG's own size (0 when absent) */
    int floor;                   /* the floor value of the .json, -1 when there is no valid one */
} CoreMaterial;
/* 1 when `ref` is "<mod>:<name>" made of letters, digits, - and _ (a name, never a path) */
int coreMaterialRefOk(const char *ref);
/* 1 when a w x h picture can be a material: square, 8, 16, 32, 64 or 128 */
int coreMaterialSizeOk(int w, int h);
/* 1 when a floor value is one the game's floor plane uses: 0, 1, 2-7, 16-23 */
int coreMaterialFloorOk(int floor);
/* The path without extension of material `ref` as seen from a stage folder (mods/<mod>/stages/<stage>): "<dir>/../../../<mod>/materials/<name>". 0, or -1 for a bad ref or a path too long. */
int coreMaterialPath(const char *stageDir, const char *ref, char *out, size_t cap);
/* The same from the folder that holds the mods ("<modsDir>/<mod>/materials/<name>"), for code that has no stage folder (the Studio's palette). */
int coreMaterialPathAt(const char *modsDir, const char *ref, char *out, size_t cap);
int coreMaterialReadAt(const char *modsDir, const char *ref, CoreMaterial *out);
/* Reads the PNG header and the .json of the material at coreMaterialPath(): size 0 when the PNG is missing, floor -1 when the .json has no valid one. 0 for a good ref. */
int coreMaterialRead(const char *stageDir, const char *ref, CoreMaterial *out);
/* The material `ref` as resolved for this stage, NULL when nothing looked for it. */
const CoreMaterial *coreStageMaterial(const CoreStage *s, const char *ref);
/* Looks up (again) every material the parts name from the stage's folder; coreStageLoad does it, and the Studio after an edit of the parts. */
void coreStageResolveMaterials(CoreStage *s, const char *stageDir);

/* Art by reference (ADR-021): a stage-v2 "backgroundParts" entry copies a rectangle of an original stage's background over the stage's own picture when the
 * game loads the stage, from the player's own exported data; the mod keeps only these numbers (ADR-001).
 *   {"stage": N, "from": [x, y, w, h], "to": [x, y], "mask": "name.png", "repeat": [nx, ny]}   mask is optional: a mod's indexed PNG of w x h, index 0 keeps the picture under it;
 *   repeat is optional too (W5c, the texture brush): the rectangle is drawn nx x ny times side by side from "to" (a floor of one tile, painted in one part); the mask repeats with it
 *   {"material": "<mod>:<name>", "to": [x, y], "repeat": [nx, ny], "from"?: [x, y, w, h], "mask"?: ...}  the source is a material; "from" (optional) is a rectangle inside its tile, default the whole tile
 * The list order is the drawing order. */
#define CORE_MASK_MAX 64
typedef struct CoreBackgroundPart {
    int stage;                /* the original stage whose background is the source */
    int fx, fy, fw, fh;       /* the rectangle of the source background, in pixels */
    int tx, ty;               /* where its top-left corner goes in this stage's map */
    char mask[CORE_MASK_MAX]; /* "" for none, else a file of the stage's folder */
    int rx, ry;               /* "repeat": how many times the rectangle is drawn across and down; 0 (a part made in code) counts as 1 */
    char material[CORE_MATERIAL_MAX]; /* "" for a part of an original stage, else "<mod>:<name>": the source is the mod's own tiling PNG (see CoreMaterial), and `stage` is 0 */
} CoreBackgroundPart;
#define CORE_REPEAT_MAX 4096
/* the size in pixels a part covers on the map: its rectangle times its repeat */
int coreBackgroundPartWidth(const CoreBackgroundPart *q);
int coreBackgroundPartHeight(const CoreBackgroundPart *q);
/* Every well formed entry of "backgroundParts" in list order, in a heap array the caller frees (NULL when there are none): the number of them. A stage takes as many
 * parts as it likes: the parts are drawn into the stage's one picture and the game only sees that. *listed (optional) is how many entries the list holds, so a caller can
 * tell that a malformed entry would shift the numbers. */
int coreStageBackgroundPartList(const CoreStage *s, CoreBackgroundPart **out, int *listed);
/* Floor by reference (W32, ADR-021 am. 1): a stage-v2 "floorParts" entry copies the cells of an original stage's floor over the stage's own floor when the game loads the
 * stage, from the player's own exported data (<data>/stages/s<nnn>/floor.png and floor1.png); the mod keeps only these numbers (ADR-001).
 *   {"stage": N, "from": [x, y, w, h], "to": [x, y], "planes": ["floor", "floor1"]}   planes is optional (default both): which of the two floors the part copies; a source
 *   without floor1.png copies nothing to the second floor
 * The mod's own floor.png / floor1.png is the base; the parts are drawn over it in list order, so a later part wins over an earlier one and every part wins over the base. */
typedef struct CoreFloorPart {
    int stage;          /* the original stage whose floor is the source */
    int fx, fy, fw, fh; /* the rectangle of the source floor, in pixels */
    int tx, ty;         /* where its top-left corner goes in this stage's map */
    int planes;         /* bit 0: floor, bit 1: floor1 */
} CoreFloorPart;
#define CORE_FLOOR_PLANE_1 1
#define CORE_FLOOR_PLANE_2 2
/* Every well formed entry of "floorParts" in list order, in a heap array the caller frees (NULL when there are none): the number of them. *listed (optional) is how many entries the list holds. */
int coreStageFloorPartList(const CoreStage *s, CoreFloorPart **out, int *listed);
/* One line of the log for something that does not stop the stage (a part whose source is not exported: the mod's own floor stays there). */
typedef void (*CoreFloorNote)(void *ud, const char *line);
/* Draws the parts into s->floor / s->floor1 from <dataDir>/stages/s<nnn>/ (the game does it after coreStageLoad, the Studio after opening a stage), keeping the mod's own planes in
 * floorBase / floor1Base for coreStageSave. `stageExists` (optional) says whether a number is a stage of the game. *drawn (optional) is how many parts were copied. A part whose
 * floor is not exported is skipped with a note. 0, or -1 with the reason in err (a stage that is not the game's, a rectangle outside the source floor). Calling it twice does nothing. */
int coreStageComposeFloor(CoreStage *s, const char *dataDir, int (*stageExists)(int), CoreFloorNote note, void *ud, int *drawn, char *err, size_t errSize);
/* The original stage whose sprite sheet draws object `it`: its own "sheet", else the stage's "objectSheet"; 0 when it has neither. */
int coreObjectSheet(const CoreStage *s, const CoreItem *it);
/* The distinct sheets the stage's objects use, in order of first use (at most cap); the number of them. One sheet is the borrowed-sheet case; more is a merged sheet. */
int coreStageSheets(const CoreStage *s, int *out, int cap);
/* What a stage that mixes sheets (two or more) can hold: the sheet the game builds from them has 254 frame ids (255 ends the list) and the objects may name 64 sheets
   (ADR-021, shim/stage_art.h). */
#define CORE_OBJECT_PICTURES_MAX 254
#define CORE_OBJECT_SHEETS_MAX 64
/* The different pictures (frame ids of the merged sheet) the stage's objects use: each distinct frame of each sheet, and every frame of a frame cycle; a kick tree draws the
   field's own sheet and takes none. The same count shim/stage_art.c saMergeSheets makes. */
int coreStageObjectPictures(const CoreStage *s);

/* Makes a stage-v2 out of an original stage read by coreStageFromOriginal (the Studio's "Copy as new stage"). `modName` is the name of the mod that will hold
 * the copy: the events it keeps are named "<modName>:event-<n>" so the exits that start them can say so.
 *   - the background and the objects' sheet are REFERENCED ("background": {"stage": N}, "objectSheet": N), never copied: a mod must not hold the game's art (ADR-001);
 *   - floor, floor1, areas and triggers are copied (the modder edits them: they derive from the original);
 *   - spawns, exits, characters, events, battles and objects are converted to the shapes the loader of new stages parses; the hidden spots become "hiddenSpots";
 *   - "fallback" is the original stage; music and spriteColor are carried; the preview lines of the talks (the game's text) are left out;
 *   - a character the game has no field sprite for (characterOk answers 0; NULL keeps them all) is left out, with a note: the actors after it move up one index;
 *   - what cannot be converted is listed in the "notes" member (a list of lines), never lost silently.
 * 0, or -1 with a reason in why (the stage has no number or no spawn, out of memory). `out` is a fresh model; free it with coreStageFree. */
int coreStageCopyOriginal(const CoreStage *orig, const char *modName, int (*characterOk)(int character), CoreStage *out, char *why, size_t whySize);

/* The ground of a blank stage: a square of an original stage's background (stage, x, y, w, h in its pixels), repeated over the map by reference
 * ("backgroundParts" with "repeat"). stage 0: no ground, the map stays black. */
typedef struct CoreBlankGround {
    int stage, x, y, w, h;
} CoreBlankGround;

/* Makes a new empty stage-v2 (the Studio's "New stage... > Blank"): tilesW x tilesH tiles of coreEngineLimits.cellPixels px (at most
 * maxBackgroundTiles in all); a black background.png with the ground's square repeated over it by reference; a flat open floor closed in a
 * 16 px border; empty areas and triggers planes; one spawn "start" in the middle; the header of Central Park (textFile 211, soundBank 9, music bank 9 track 0) like the
 * training-field example. 0, or -1 with a reason in why (a size the engine cannot hold, out of memory). Free `out` with coreStageFree. */
int coreStageNewBlank(int tilesW, int tilesH, const CoreBlankGround *ground, CoreStage *out, char *why, size_t whySize);

/* One item of the "add" list of a stage patch (actors, slots, events, battles of a stage-patch-v1) as an item of the model: x, y, dir and area typed, the
 * id taken from "id" or else from "key" (the patch's name for it), everything else kept in `rest`. `obj` is not changed. 0, or -1 (not an object, out of memory).
 * Free the item with coreItemFree. */
int coreItemFromPatch(const ExtJson *obj, CoreItem *out);
void coreItemFree(CoreItem *it);

/* Reads a stage folder. 0 on success. -1 with a reason in err when stage.json or floor.png is missing, not JSON or not an
 * indexed PNG, or when a plane that exists cannot be read. Anything else wrong with the stage is left to coreStageValidate. */
int coreStageLoad(CoreStage *s, const char *dir, char *err, size_t errSize);

/* Writes stage.json and the planes into `dir`, which must exist. An absent optional plane removes its file. 0 or -1 with a reason. */
int coreStageSave(const CoreStage *s, const char *dir, char *err, size_t errSize);

/* Appends the problems of the stage to `out` (start from a zeroed CoreProblems) and returns how many are errors (not warnings). */
int coreStageValidate(const CoreStage *s, CoreProblems *out);
void coreProblemsFree(CoreProblems *p);

#endif
