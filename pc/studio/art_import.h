// The image import of the World Editor (W5, ADR-020): one flow for every art kind a mod can bring. Pick a PNG, check it against what the kind's loader
// asks for (size, number of colours, names), reduce it with art_image.h's one reducer, preview it, and write it where the loader reads it.
//
// The rules are the loaders' own, not new ones: each kind names where its rule comes from (ArtKindInfo::rule) and the numbers are the shim's constants where it
// has them (partner_art.h PA_*, sprite_data.h SPR_SLOT_MAX_*), else the literal of the loader's check, cited at its place in art_import.cpp. Nothing here reads
// the disc: the picture is the modder's own (ADR-001, ADR-021); the Studio never writes an original's pixels into a mod.
#ifndef DW3_STUDIO_ART_IMPORT_H
#define DW3_STUDIO_ART_IMPORT_H

#include <string>
#include <vector>

#include "art_image.h"

enum class ArtKind { Portrait, Icon, FieldSprite, Training, CardFace, ObjectPiece, MenuPiece, StageBackground, Material, LabPicture, PartnerField, GameImage };
constexpr int kArtKinds = 12;

struct ArtKindInfo {
    ArtKind kind;
    const char *id;     // a short word for the proof and the command line: "portrait"
    const char *label;  // TR_NOOP: "Partner portrait"
    const char *where;  // TR_NOOP: the file the loader reads, "partners/<key>/portrait.png"
    const char *rule;   // TR_NOOP: the rule in words, with where it comes from
};
const ArtKindInfo &artKindInfo(ArtKind k);
bool artKindFromId(const std::string &id, ArtKind &out);

// What the person fills in for a kind (the fields a kind does not use stay as they are).
struct ArtRequest {
    ArtKind kind = ArtKind::Portrait;
    std::string mod;     // the mod that gets the file
    std::string key;     // portrait/icon/training: the partner's folder; field sprite: the sprite's folder; card: the card's key; object piece and background: the stage's folder; menu piece: the screen
    std::string sub;     // training: the training's folder ("punch"); object piece: the piece's file name; menu piece: the piece's file name ("f000p00"); others unused
    int number = 0;      // field sprite and training: the frame's number (EEE / NNN)
    int cells = 3;       // portrait: the cells of 32x32 side by side (1..PA_CELLS_MAX)
    int menuW = 0, menuH = 0; // menu piece: the piece's size, which the disc fixes
    bool eightBit = false;    // object piece and menu piece: a 256 colour piece (else 16)
    bool fit = true;     // cut and resize the picture to the size the kind asks for, when it is another size
    int materialSize = 32;   // material: the side of the square tile (8, 16, 32, 64 or 128: a divisor of the 128 px background tiles); key is the material's name
    int floor = 1;           // material: the floor value a painted square gets (0 closed, 1 flat, 2-7 and 16-23 ramps)
    std::string about;       // material: a note for the modder (materials/<name>.json "about")
    bool gameClear = false;  // game image: the original's colour 0 is transparent (the PNG's tRNS), so the picture keeps a clear colour 0
    std::string category;    // material: grass, dirt, stone, wood, water or other: the group it has in the Assets dock (materials/<name>.json "category"; the game ignores it)
};

struct ArtIssue {
    bool error = false; // blocks the import; else a note about what will be done
    std::string text;
};

// What the kind's loader asks for, given the picture's size: the size of the result and the palette limit, and the issues. `ok` is false when something blocks.
struct ArtPlan {
    bool ok = true;
    ArtTarget target;
    std::string relPath; // inside the mod, "partners/test/portrait.png" (empty when a name is wrong: an issue says which)
    int depth = 8;       // the PNG's bit depth the file is written with: 4 for 16 colours, else 8
    std::vector<ArtIssue> issues;
};
ArtPlan artPlan(const ArtRequest &req, int srcW, int srcH);

// artPlan, then the reducer; the plan's issues also say how many colours were cut and what was cropped. False (with the reason in plan.issues) when blocked.
bool artImport(const ArtRequest &req, const FaceSource &src, ArtPlan &plan, ArtImage &out);

// The ORIGINAL game's picture for `relPath` (a plan's path inside a mod): the exported data keeps the originals in the same layout the mods use
// (`<data>/partners/<key>/portrait.png`, `<data>/menus/<screen>/<piece>.png`, ...). The file's path, or "" when the export has no such picture (a new
// partner, a sprite of the mod's own, no export yet). Shown beside the mod's picture (ADR-020 S3); never copied into a mod (ADR-001).
std::string artOriginalFile(const std::string &dataDir, const std::string &relPath);

// What the game's own menu pieces are, read from the export's `<data>/menus/<screen>/menu.json` (menu_export.c writes it from the same sheet menu_pack.c
// patches by): a piece's file, size and colour mode. The loader takes the size from the disc's sheet, so these are the sizes a replacement must have.
struct ArtMenuPiece {
    std::string file; // "f000p00.png"
    int w = 0, h = 0;
    bool eightBit = false; // mode "8bit" (256 colours), else "4bit"
};
// The screens that have a menu.json in the export (sorted); empty without an export.
std::vector<std::string> artMenuScreens(const std::string &dataDir);
// The pieces of a screen that have a PNG (the ones the exporter lists with file null cannot be replaced). False with the reason when the file is missing or wrong.
bool artMenuPieces(const std::string &dataDir, const std::string &screen, std::vector<ArtMenuPiece> &out, std::string &why);
// Sets req.menuW, menuH and eightBit from the piece req.key/req.sub names (sub without ".png"). False with the reason (and the request untouched) when the
// export does not know the piece: the person then types the size.
bool artMenuFill(const std::string &dataDir, ArtRequest &req, std::string &why);

// W35c: the loose pictures of the game's export (<data>/images/<folder>/<file>/<NN>_<MM>.png and the original stage backgrounds images/field/stage/s<nnn>bg<nn>/<ii>.png), as
// "folder/file/stem" (no .png), sorted; empty without an export. The loader (shim/image_data.c imgSubstitute) takes a replacement only at the original's size,
// with at most the original's colours; its own palette then replaces the game's.
std::vector<std::string> artGameImages(const std::string &dataDir);
// Sets req.menuW, menuH, eightBit and gameClear from the original picture "req.key/req.sub" (key the folder path, sub the stem). False with the reason when the export lacks it.
bool artGameImageFill(const std::string &dataDir, ArtRequest &req, std::string &why);

// ---- what exists, for the target fields (S12: the importer never offers a name that makes something nothing uses) ----
// The new stages of the mod (stage-v2 folders of stages/ with a stage.json; the "sNNN" folders are patches of original stages, which have no picture of their own).
std::vector<std::string> artModStages(const std::string &mod);
// The partners a picture can belong to: the mod's own (partners/<key>/partner.json), then the originals the export lists (<data>/partners/<name>/partner.json).
std::vector<std::string> artPartnerTargets(const std::string &mod, const std::string &dataDir);
// The forms a lab picture can belong to: the mod's own Digimon (digimon/<key>/digimon.json; the d<nnn> folders are changes of originals, which no lab picture replaces).
std::vector<std::string> artFormTargets(const std::string &mod);
// The forms a lab picture can go to: the mod's own forms, then the originals the lab's chart draws (d<nnn>: the mod patches their picture, W35b).
std::vector<std::string> artLabFormTargets(const std::string &mod);
// The cards a face can belong to: the mod's own (cards/<key>/card.json), then the originals c001 to c316.
std::vector<std::string> artCardTargets(const std::string &mod);
// The twelve gym trainings (the folders partner_train.c reads).
const std::vector<std::string> &artTrainingNames();
// The stages that have object pieces to replace: the mod's own stages that draw objects, then the originals whose export has an objects/ folder (their names, "s330").
std::vector<std::string> artObjectStages(const std::string &mod, const std::string &dataDir);
// The pieces of `stage` a mod can replace: the original's (<data>/stages/<stage>/objects/*.png), those of the original sheets a mod stage draws from, and the ones the mod already has.
std::vector<std::string> artObjectPieces(const std::string &mod, const std::string &dataDir, const std::string &stage);

// A material of a mod (materials/<name>.png + .json, docs/modding/README.md "Materiales"), as the brush palette lists it.
struct ArtMaterial {
    std::string ref, name; // "<mod>:<name>", "<name>"
    int size = 0;          // the tile's side; 0 when the PNG is not a usable tile
    int floor = -1;        // the .json's floor value, -1 when it has none
    std::string about, category;
};
// The mod's materials, sorted by name (a PNG without a usable shape is listed with size 0).
std::vector<ArtMaterial> artMaterialsOf(const std::string &mod);
// The tile as RGBA (size * size * 4); false when it cannot be read.
bool artMaterialRgba(const ArtMaterial &m, std::vector<uint8_t> &rgba);

// The folder of a mod ("" when the Studio does not know it). The name material_library.h's kMaterialLibrary gives the materials library's folder (laid out like a mod's).
std::string artModDir(const std::string &mod);
// Writes the PNG at `<mod>/<plan.relPath>` (folders made), reads it back and checks it against the kind's rule; the loader of the portrait and the icon (the shim's
// own paFromPngFit) reads it too. `written` is the file's path. False with the reason.
bool artWrite(const ArtRequest &req, const ArtPlan &plan, const ArtImage &img, std::string &written, std::string &why);

#endif
