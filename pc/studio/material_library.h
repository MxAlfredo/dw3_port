// The materials library (W16d, S13): the modder's tiling textures, shared by every mod like the Mine pieces. A material is `<name>.png` (a square tile of 8 to 128 px, indexed) plus
// `<name>.json` {"floor", "category"?, "about"?}; the library is laid out like a mod's folder, `<user folder>/studio-materials/materials/<name>.{png,json}`, so it reads and writes
// with the very code a mod's materials use (artMaterialsOf, artWrite, coreMaterialReadAt) and its references look the same: "studio-materials:<name>".
//
// A mod stays self-contained: painting a stage with a library material first copies it into that stage's mod (materials/<name>.png + .json, the format the game reads), under a
// new name when the mod already has another picture with that name (materialPlaceInMod). The game never reads the library; only the Studio does.
//
// No ImGui here: the dock (asset_grid) and the headless proof (--studio-test-materials) use the same functions.
#ifndef DW3_STUDIO_MATERIAL_LIBRARY_H
#define DW3_STUDIO_MATERIAL_LIBRARY_H

#include <string>
#include <vector>

#include "art_import.h"

// The name the library has where a mod's name goes ("studio-materials:wood"). A mod called like this would hide behind it: the Studio never lists it as a mod's.
extern const char *const kMaterialLibrary;
// The library's folder ("" without a user folder). It is a sibling of the mods folder, never inside it.
std::string materialLibraryDir();
// True for a reference into the library.
bool materialRefIsLibrary(const std::string &ref);

// The categories that group materials in the dock, in chip order (ids; the label is tr(materialCategoryLabel)). A material with none is "other".
const std::vector<std::string> &materialCategories();
const char *materialCategoryLabel(const std::string &id); // English; tr() it
std::string materialCategoryOf(const ArtMaterial &m);     // the material's category, "other" when it names none or an unknown one

// What the dock lists for a mod: the library's materials (`inMod` when the mod holds an identical copy) and then the mod's own that the library does not hold. Cached until a
// material changes (materialsChanged), so a frame costs nothing.
struct MaterialEntry {
    ArtMaterial m;
    bool library = false; // lives in the library (m.ref is "studio-materials:<name>")
    bool inMod = false;   // library: the open mod holds the same picture and floor; else: it is the mod's own
};
const std::vector<MaterialEntry> &materialEntries(const std::string &mod);
// Bumped by every change of a material (import, rename, delete, edit, copy into a mod): the dock's thumbnails and lists are made again when it moves.
int materialsRevision();
void materialsChanged();

// The text of materials/<name>.json the Studio writes ("floor", then "category" and "about" when given).
std::string materialJson(int floor, const std::string &category, const std::string &about);

// A name for a new library material from a picture's file ("/x/Wood Floor.png" -> "wood-floor"), made unique among the library's ("wood-floor-2"). "material" when nothing is left.
std::string materialSuggestName(const std::string &file);
bool materialNameFree(const std::string &mod, const std::string &name); // no material of `mod` (or of the library) has that name

// Copies the library material `libRef` into `mod`'s materials/ (png + json). When the mod already has a material of that name with the same picture and floor it is reused; with another
// picture the copy gets "<name>-2", "-3"... Never overwrites. `outRef` is the mod's reference ("<mod folder>:<name>"). False with a reason in `why`.
bool materialPlaceInMod(const std::string &mod, const std::string &libRef, std::string &outRef, std::string &why);

// Edits of one material of `owner` (the library's name or a mod's). Delete and edit work on both; rename only on the library's (a mod's stages name its materials).
bool materialSetMeta(const std::string &owner, const std::string &name, int floor, const std::string &category, std::string &why);
bool materialDelete(const std::string &owner, const std::string &name, std::string &why);
bool materialRenameLibrary(const std::string &name, const std::string &newName, std::string &why);

// The stages that use a material, "<mod>:<stage>", read from the stages' files on disk. For a library material it is every stage of every mod that names a copy of it (the same
// picture); for a mod's own material, the stages of that mod.
std::vector<std::string> materialUses(const std::string &owner, const std::string &name);

#endif
