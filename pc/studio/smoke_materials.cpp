// The headless proof of Materials; see smoke_materials.h.
#include "smoke_materials.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include <filesystem>

#include "art_import.h"
#include "asset_grid.h"
#include "edit_commands.h"
#include "material_library.h"
#include "smoke_edit.h"
#include "texture_brush.h"
#include "tool_texture.h"
#include "tools.h"

namespace {

struct Snap {
    int partCount = 0;
    std::vector<uint8_t> floor, picture;
    std::string parts;
};

Snap snap(const StageView &v) {
    Snap s;
    CoreBackgroundPart parts[CORE_PARTS_MAX];
    s.partCount = coreStageBackgroundParts(&v.stage, parts, CORE_PARTS_MAX);
    for (int i = 0; i < std::min(s.partCount, static_cast<int>(CORE_PARTS_MAX)); i++)
        s.parts += std::string(parts[i].material) + "/" + std::to_string(parts[i].stage) + ":" + std::to_string(parts[i].fx) + "," + std::to_string(parts[i].fy) + "," + std::to_string(parts[i].fw) + "," +
                   std::to_string(parts[i].fh) + "@" + std::to_string(parts[i].tx) + "," + std::to_string(parts[i].ty) + "x" + std::to_string(parts[i].rx) + "," + std::to_string(parts[i].ry) + ";";
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    if (f != nullptr) s.floor.assign(f->px, f->px + static_cast<size_t>(f->w) * f->h);
    if (v.borrowedBackground.rgbPx != nullptr) s.picture.assign(v.borrowedBackground.rgbPx, v.borrowedBackground.rgbPx + static_cast<size_t>(v.borrowedBackground.w) * v.borrowedBackground.h * 3);
    return s;
}

bool same(const Snap &a, const Snap &b) { return a.parts == b.parts && a.floor == b.floor && a.picture == b.picture; }

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

FaceSource tile(int size, int r, int g, int b) {
    FaceSource src;
    src.w = src.h = size;
    src.rgba.resize(static_cast<size_t>(size) * size * 4, 255);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            uint8_t *p = &src.rgba[(static_cast<size_t>(y) * size + x) * 4];
            const bool plank = (y / 8) % 2 == 0;
            p[0] = static_cast<uint8_t>(plank ? r : r - 48);
            p[1] = static_cast<uint8_t>(plank ? g : g - 32);
            p[2] = static_cast<uint8_t>(plank ? b : b - 16);
            if (x % 16 == 0) p[0] = 64; // a seam
        }
    return src;
}

// One import into the library, as the importer window's Write does it.
bool importToLibrary(const std::string &key, const FaceSource &src, int floor, const std::string &category, const std::string &about, std::string &why) {
    ArtRequest req;
    req.kind = ArtKind::Material;
    req.mod = kMaterialLibrary;
    req.key = key;
    req.materialSize = src.w;
    req.floor = floor;
    req.category = category;
    req.about = about;
    ArtPlan plan;
    ArtImage img;
    if (!artImport(req, src, plan, img)) {
        why = "the importer refused the tile: " + (plan.issues.empty() ? std::string("?") : plan.issues.front().text);
        return false;
    }
    std::string written;
    return artWrite(req, plan, img, written, why);
}

std::vector<uint8_t> fileBytes(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::string modFolder(const std::string &mod) { return artModDir(mod); }
std::string modFolderName(const std::string &mod) { return std::filesystem::path(artModDir(mod)).filename().string(); }

std::string firstError(const StageView &v) {
    for (int i = 0; i < v.problems.n; i++)
        if (!v.problems.v[i].warning) return std::string(v.problems.v[i].path) + ": " + v.problems.v[i].message;
    return "";
}

} // namespace

bool runMaterialsTest(std::unique_ptr<StageView> &pv, const std::string &mod, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-materials needs an editable mod stage");
    const int C = 32;
    const std::string ref = mod + ":wood-test";

    // ---- S12: the importer's targets are what exists ----
    const std::vector<std::string> stages = artModStages(mod);
    if (std::find(stages.begin(), stages.end(), v->name) == stages.end()) return fail(err, "the stage list of the importer does not hold the mod's own stage " + v->name);
    if (std::find(stages.begin(), stages.end(), "texturas") != stages.end()) return fail(err, "the stage list holds a folder that is not a stage");
    for (const std::string &n : stages)
        if (n.size() == 4 && n[0] == 's') return fail(err, "the stage list holds a patch of an original stage");
    std::printf("studio: materials importer targets: Stage background picks one of %zu stage(s) of %s (%s is there), no free name\n", stages.size(), mod.c_str(), v->name.c_str());

    // ---- the importer writes into the LIBRARY: two imports of the same file are two materials, never a replacement ----
    toolsSetStage(false, false);
    if (!artMaterialsOf(kMaterialLibrary).empty()) return fail(err, "the library is not empty: run this proof with a fresh DW3_USER_DIR");
    const std::string file = "/somewhere/wood-test.png";
    const std::string name1 = materialSuggestName(file);
    if (name1 != "wood-test") return fail(err, "the first suggestion for wood-test.png is " + name1);
    std::string written, why;
    const FaceSource wood = tile(C, 160, 104, 56);
    if (!importToLibrary(name1, wood, 16, "wood", "a \"wood\" tile", why)) return fail(err, "writing the first material: " + why);
    const std::string name2 = materialSuggestName(file);
    if (name2 != "wood-test-2") return fail(err, "the second suggestion for the same file is " + name2);
    if (!importToLibrary(name2, wood, 1, "grass", "", why)) return fail(err, "writing the second material: " + why);
    ArtRequest req;
    req.kind = ArtKind::Material;
    req.mod = kMaterialLibrary;
    req.key = name1;
    req.materialSize = C;
    req.floor = 16;
    ArtRequest odd = req;
    odd.materialSize = 24;
    if (artPlan(odd, 24, 24).ok) return fail(err, "a 24 px material was accepted: it would cross a 128 px tile");
    ArtRequest badFloor = req;
    badFloor.floor = 9;
    if (artPlan(badFloor, 32, 32).ok) return fail(err, "floor value 9 was accepted");
    const std::vector<ArtMaterial> lib = artMaterialsOf(kMaterialLibrary);
    if (lib.size() != 2 || lib[0].name != "wood-test" || lib[1].name != "wood-test-2") return fail(err, "the library does not hold the two imports");
    if (lib[0].ref != std::string(kMaterialLibrary) + ":wood-test") return fail(err, "the library's reference is " + lib[0].ref);
    if (lib[0].size != C || lib[0].floor != 16 || lib[0].about != "a \"wood\" tile" || lib[0].category != "wood" || lib[1].floor != 1 || lib[1].category != "grass")
        return fail(err, "the library's materials do not keep their size, floor, note and category");
    if (!artMaterialsOf(mod).empty()) return fail(err, "the import wrote into the mod: the library is the only place an import goes");
    std::printf("studio: materials library: the same file imported twice is %s and %s (two materials), floor, category and note kept, nothing written into %s; 24 px and floor 9 refused\n", name1.c_str(), name2.c_str(), mod.c_str());

    // ---- shared by every mod, listed by Terrain's Assets dock ----
    for (const char *other : {mod.c_str(), "another-mod"}) {
        const std::vector<MaterialEntry> &es = materialEntries(other);
        if (es.size() != 2 || !es[0].library || !es[1].library || es[0].inMod) return fail(err, std::string("the library is not listed for ") + other);
    }
    const std::vector<AssetCat> terrain = assetCategoriesFor(Mode::Terrain);
    if (terrain.size() != 2 || terrain[0] != AssetCat::Materials || terrain[1] != AssetCat::GameTextures) return fail(err, "Terrain's dock does not show Materials and Game textures");
    AssetFilter mf;
    mf.cat = AssetCat::Materials;
    mf.mod = mod;
    std::vector<AssetCell> cells = assetCells(mf);
    if (cells.size() != 2 || !cells[0].library || cells[0].size != C || cells[0].floor != 16 || cells[0].category != "wood" || cells[0].title != "wood-test") return fail(err, "the Materials grid is not the library");
    mf.materialGroup = 1 + static_cast<int>(std::find(materialCategories().begin(), materialCategories().end(), "wood") - materialCategories().begin());
    cells = assetCells(mf);
    if (cells.size() != 1 || cells[0].title != "wood-test") return fail(err, "the Wood chip does not keep only the wood material");
    mf.materialGroup = 0;
    mf.search = "GRASS";
    cells = assetCells(mf);
    if (cells.size() != 1 || cells[0].title != "wood-test-2") return fail(err, "searching grass does not find the grass material");
    mf.search.clear();
    cells = assetCells(mf);
    AssetFilter gf;
    gf.cat = AssetCat::GameTextures;
    if (!assetCells(gf).empty()) return fail(err, "Game textures is a picker, not a grid of cells");
    assetChoose(cells[0]);
    if (textureToolChosenMaterial() != cells[0].ref || activeTool() != Tool::Texture) return fail(err, "a click on a material did not arm the Texture brush with it");
    std::printf("studio: materials dock: Terrain shows Materials (%zu cells, Wood chip 1, search \"grass\" 1) and Game textures; a click arms the Texture brush with %s\n", cells.size(), cells[0].ref.c_str());

    // ---- the brush: a block of 3 x 2 squares and a stray one ----
    TextureSource msrc;
    const std::string libRef = std::string(kMaterialLibrary) + ":wood-test";
    if (!textureSourceMaterial(libRef, msrc) || msrc.size != C || msrc.material != libRef || textureFloorOf(msrc) != 16) return fail(err, "the brush cannot read the library's material as a source");
    if (!artMaterialsOf(mod).empty()) return fail(err, "the mod has a material before anything was painted");
    const Snap start = snap(*v);
    const int errorsStart = v->errors, depth0 = v->history.undoDepth();
    TextureStroke st;
    st.src = msrc;
    for (int cy = 3; cy <= 4; cy++)
        for (int cx = 2; cx <= 4; cx++) st.cells.emplace_back(cx, cy);
    st.cells.emplace_back(6, 1);
    std::unique_ptr<EditCommand> cmd = makeTextureStrokeCommand(*v, st, textureFloorOf(msrc), why);
    if (cmd == nullptr) return fail(err, "the material stroke gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    if (v->history.undoDepth() != depth0 + 1) return fail(err, "a stroke is not ONE undo step");
    const std::vector<ArtMaterial> mats = artMaterialsOf(mod);
    if (mats.size() != 1 || mats[0].ref != ref || mats[0].size != C || mats[0].floor != 16 || mats[0].category != "wood") return fail(err, "painting did not copy the library material into the mod's materials/");
    if (fileBytes(modFolder(mod) + "/materials/wood-test.png") != fileBytes(materialLibraryDir() + "/materials/wood-test.png")) return fail(err, "the mod's copy is not the library's picture");
    {
        const std::vector<MaterialEntry> &es = materialEntries(mod);
        if (es.size() != 2 || !es[0].inMod || es[1].inMod) return fail(err, "the dock does not mark the library material the mod now holds as in this mod");
    }
    const Snap painted = snap(*v);
    CoreBackgroundPart parts[CORE_PARTS_MAX];
    const int n = std::min(coreStageBackgroundParts(&v->stage, parts, CORE_PARTS_MAX), static_cast<int>(CORE_PARTS_MAX));
    if (painted.partCount != start.partCount + 2) return fail(err, "the stroke did not add exactly two parts");
    const CoreBackgroundPart &one = parts[n - 2], &blk = parts[n - 1]; // the cut goes row by row: the stray square (row 1) first, then the block (row 3)
    if (ref != blk.material || blk.stage != 0 || blk.fx != 0 || blk.fy != 0 || blk.fw != C || blk.fh != C || blk.tx != 2 * C || blk.ty != 3 * C || blk.rx != 3 || blk.ry != 2 || one.tx != 6 * C || one.ty != C)
        return fail(err, "the parts are not {material, from [0,0,32,32], to (64,96), repeat [3,2]} and the stray square");
    for (int y = 0; y < v->mapH; y++)
        for (int x = 0; x < v->mapW; x++) {
            const bool in = (x >= 2 * C && x < 5 * C && y >= 3 * C && y < 5 * C) || (x >= 6 * C && x < 7 * C && y >= C && y < 2 * C);
            const int want = in ? 16 : start.floor[static_cast<size_t>(y) * v->mapW + x];
            if (planeValue(*v, LAYER_FLOOR, x, y) != want) return fail(err, "the floor at " + std::to_string(x) + "," + std::to_string(y) + " is not " + std::to_string(want));
        }
    std::vector<uint8_t> rgba;
    if (!artMaterialRgba(mats[0], rgba)) return fail(err, "the material's pixels cannot be read");
    const PngImage &pic = v->borrowedBackground;
    if (pic.rgbPx == nullptr) return fail(err, "the map has no composed picture after the stroke");
    for (int y = 0; y < C; y++)
        for (int x = 0; x < C; x++)
            if (std::memcmp(&pic.rgbPx[(static_cast<size_t>(3 * C + y) * pic.w + 2 * C + x) * 3], &rgba[(static_cast<size_t>(y) * C + x) * 4], 3) != 0 ||
                std::memcmp(&pic.rgbPx[(static_cast<size_t>(4 * C + y) * pic.w + 4 * C + x) * 3], &rgba[(static_cast<size_t>(y) * C + x) * 4], 3) != 0)
                return fail(err, "the picture of the painted squares is not the material's tile");
    if (v->errors != errorsStart) return fail(err, "the stroke made the stage invalid: " + firstError(*v));
    std::printf("studio: materials stroke: 7 squares -> 2 parts ({material %s, from [0,0,32,32], to (64,96), repeat [3,2]} and (192,32)), floor 16 under all, picture = the tile, %d errors\n", ref.c_str(), v->errors);

    v->history.undo(*v);
    if (!same(snap(*v), start)) return fail(err, "one undo did not take the whole stroke away");
    v->history.redo(*v);
    if (!same(snap(*v), painted)) return fail(err, "redo did not bring the stroke back");
    std::printf("studio: materials undo equals the start (parts, floor, picture); redo puts the stroke back\n");
    {
        TextureStroke again;
        again.src = msrc;
        again.cells.emplace_back(0, 0);
        std::unique_ptr<EditCommand> c2 = makeTextureStrokeCommand(*v, again, 16, why);
        if (c2 == nullptr) return fail(err, "the second library stroke gave no command: " + why);
        v->history.run(*v, std::move(c2));
        if (artMaterialsOf(mod).size() != 1) return fail(err, "a second stroke with the same library material copied it again");
        v->history.undo(*v);
        if (!same(snap(*v), painted)) return fail(err, "undo of the second stroke did not bring the first back");
        std::printf("studio: materials: painting again with the same library material reuses the mod's copy (still 1 material in the mod)\n");
    }


    // ---- the eraser takes one square out of the block: the pieces keep the material ----
    {
        std::unique_ptr<EditCommand> e = makeTextureEraseCommand(*v, {{3, 3}}, C, why);
        if (e == nullptr) return fail(err, "the eraser found no material square: " + why);
        v->history.run(*v, std::move(e));
        const int m = std::min(coreStageBackgroundParts(&v->stage, parts, CORE_PARTS_MAX), static_cast<int>(CORE_PARTS_MAX));
        int withMaterial = 0;
        for (int i = 0; i < m; i++) withMaterial += ref == parts[i].material;
        // the stray square and the block cut around the erased one: two columns of 1 x 2 and one square
        if (withMaterial != 4 || v->errors != errorsStart)
            return fail(err, "the erased block is not cut into parts that keep the material (" + std::to_string(withMaterial) + " of " + std::to_string(m) + ", started with " + std::to_string(start.partCount) + "): " + firstError(*v));
        v->history.undo(*v);
        {
            const Snap back = snap(*v);
            if (!same(back, painted))
                return fail(err, std::string("undo of the eraser did not bring the block back (") + (back.parts != painted.parts ? "parts" : back.floor != painted.floor ? "floor" : "picture") + "): " + back.parts + " | " + painted.parts);
        }
        std::printf("studio: materials eraser: one square out of the block leaves %d material parts, undo brings the block back\n", withMaterial);
    }

    // ---- save, reopen, validate ----
    if (!smokeSaveView(*v, err) || !smokeReopen(pv, err)) return false;
    v = pv.get();
    if (!same(snap(*v), painted) || v->errors != errorsStart) return fail(err, "the stroke is not the same after a save and reopen: " + firstError(*v));
    const CoreMaterial *cm = coreStageMaterial(&v->stage, ref.c_str());
    if (cm == nullptr || cm->size != C || cm->floor != 16) return fail(err, "the reopened stage does not resolve the material");
    CoreProblems pr = {};
    const int errors = coreStageValidate(&v->stage, &pr);
    coreProblemsFree(&pr);
    if (errors != 0) return fail(err, "the saved stage has " + std::to_string(errors) + " errors");
    std::ifstream f(v->dir + "/stage.json");
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (text.find("\"material\": \"" + ref + "\"") == std::string::npos) return fail(err, "stage.json does not name the material");
    std::printf("studio: materials saved and reopened: the parts, the floor and the picture are there, the material resolves (%d px, floor %d), %d errors\n", cm->size, cm->floor, errors);

    // ---- where it is used, a name clash, rename / edit / delete ----
    AssetFilter uf;
    uf.cat = AssetCat::Materials;
    uf.mod = mod;
    const AssetCell libWood = assetCells(uf)[0];
    const std::vector<std::string> uses = materialUses(kMaterialLibrary, "wood-test");
    if (std::find(uses.begin(), uses.end(), mod + ":" + v->name) == uses.end()) return fail(err, "the where-used of the library material does not name " + mod + ":" + v->name);
    const std::string msg = assetsMaterialDeleteMessage(libWood);
    if (msg.find(mod + ":" + v->name) == std::string::npos) return fail(err, "the delete message does not name the stage that uses the material");
    std::printf("studio: materials where-used: the delete message names %s:%s\n", mod.c_str(), v->name.c_str());
    { // the library's picture changes (same name, other colours): the mod's old copy is another picture now, so painting names the new copy "-2" and never overwrites the old one
        if (!importToLibrary("wood-test", tile(C, 96, 160, 72), 16, "wood", "", why)) return fail(err, "replacing the library's picture: " + why);
        const std::vector<uint8_t> oldCopy = fileBytes(modFolder(mod) + "/materials/wood-test.png");
        TextureSource again;
        TextureStroke st2;
        if (!textureSourceMaterial(libRef, again)) return fail(err, "the replaced library material cannot be read");
        st2.src = again;
        st2.cells.emplace_back(0, 0);
        std::unique_ptr<EditCommand> c3 = makeTextureStrokeCommand(*v, st2, 16, why);
        if (c3 == nullptr) return fail(err, "the clash stroke gave no command: " + why);
        v->history.run(*v, std::move(c3));
        if (fileBytes(modFolder(mod) + "/materials/wood-test.png") != oldCopy) return fail(err, "the mod's material was overwritten by a library material with another picture");
        const std::vector<ArtMaterial> after = artMaterialsOf(mod);
        if (after.size() != 2 || after[1].name != "wood-test-2") return fail(err, "the clash did not make wood-test-2 in the mod");
        bool modOnly = false;
        for (const MaterialEntry &e : materialEntries(mod)) modOnly = modOnly || (!e.library && e.m.name == "wood-test-2" && e.inMod);
        if (!modOnly) return fail(err, "the mod's own material is not listed as in this mod");
        v->history.undo(*v);
        std::printf("studio: materials clash: another picture under the same name gets %s:wood-test-2, the mod's wood-test keeps its bytes; the mod's own material is listed as in this mod\n", mod.c_str());
    }
    std::string rwhy;
    AssetCell grass = assetCells(uf)[1];
    if (assetsRenameMaterial(grass, "wood-test", rwhy)) return fail(err, "renaming onto an existing name was accepted");
    if (!assetsRenameMaterial(grass, "meadow", rwhy)) return fail(err, "rename: " + rwhy);
    grass = assetCells(uf)[0].title == "meadow" ? assetCells(uf)[0] : assetCells(uf)[1];
    if (grass.title != "meadow") return fail(err, "the renamed material is not listed");
    if (!assetsEditMaterial(grass, 0, "stone", rwhy)) return fail(err, "edit: " + rwhy);
    for (const ArtMaterial &m : artMaterialsOf(kMaterialLibrary))
        if (m.name == "meadow" && (m.floor != 0 || m.category != "stone")) return fail(err, "the edit of floor and category was not saved");
    if (!assetsDeleteMaterial(grass, rwhy)) return fail(err, "delete: " + rwhy);
    if (artMaterialsOf(kMaterialLibrary).size() != 1) return fail(err, "after deleting meadow the library should hold only wood-test");
    std::printf("studio: materials library: rename (a taken name refused), edit floor 0 and category stone, delete: all in the library only\n");
    // deleting the library's material leaves the mod's copy and the stage valid
    if (!assetsDeleteMaterial(assetCells(uf)[0], rwhy)) return fail(err, "delete wood-test: " + rwhy);
    if (!artMaterialsOf(kMaterialLibrary).empty() || artMaterialsOf(mod).empty()) return fail(err, "deleting from the library touched the mod");
    CoreProblems pr2 = {};
    const int errors2 = coreStageValidate(&v->stage, &pr2);
    coreProblemsFree(&pr2);
    if (errors2 != 0) return fail(err, "the stage has errors after the library's material went");
    // the library gets a material back for the second mod's proof
    if (!importToLibrary("wood-test", wood, 16, "wood", "", why)) return fail(err, "putting a material back in the library: " + why);
    std::printf("studio: materials script ok\n");
    return true;
}

bool runMaterialsSecondModTest(std::unique_ptr<StageView> &pv, const std::string &mod, std::string &err) {
    StageView *v = pv.get();
    std::string why;
    if (v->readOnly || v->patch) return fail(err, "the second mod's stage must be editable");
    const std::vector<MaterialEntry> &before = materialEntries(mod);
    if (before.size() != 1 || !before[0].library || before[0].inMod) return fail(err, "the second mod does not see the library's material");
    if (!artMaterialsOf(mod).empty()) return fail(err, "the second mod already has materials");
    const Snap start = snap(*v);
    const int errorsStart = v->errors;
    TextureSource src;
    const std::string libRef = std::string(kMaterialLibrary) + ":wood-test";
    if (!textureSourceMaterial(libRef, src)) return fail(err, "the library's material cannot be a source");
    TextureStroke st;
    st.src = src;
    for (int cx = 1; cx <= 3; cx++) st.cells.emplace_back(cx, 1);
    std::unique_ptr<EditCommand> cmd = makeTextureStrokeCommand(*v, st, textureFloorOf(src), why);
    if (cmd == nullptr) return fail(err, "the stroke in the second mod gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    const std::string ref = modFolderName(mod) + ":wood-test";
    const std::vector<ArtMaterial> own = artMaterialsOf(mod);
    if (own.size() != 1 || own[0].ref != ref) return fail(err, "painting did not copy the material into " + mod + "/materials/");
    if (fileBytes(modFolder(mod) + "/materials/wood-test.png") != fileBytes(materialLibraryDir() + "/materials/wood-test.png")) return fail(err, "the second mod's copy is not the library's picture");
    if (!materialEntries(mod)[0].inMod) return fail(err, "the dock does not mark the material as in this mod");
    if (v->errors != errorsStart) return fail(err, "the stroke made the second mod's stage invalid: " + firstError(*v));
    const Snap painted = snap(*v);
    v->history.undo(*v);
    if (!same(snap(*v), start)) return fail(err, "undo did not take the paint away in the second mod");
    v->history.redo(*v);
    if (!same(snap(*v), painted)) return fail(err, "redo did not bring the paint back in the second mod");
    if (!smokeSaveView(*v, err) || !smokeReopen(pv, err)) return false;
    v = pv.get();
    CoreProblems pr = {};
    const int errors = coreStageValidate(&v->stage, &pr);
    coreProblemsFree(&pr);
    if (!same(snap(*v), painted) || errors != 0 || coreStageMaterial(&v->stage, ref.c_str()) == nullptr) return fail(err, "the second mod's stage is not valid after a save and reopen (" + std::to_string(errors) + " errors)");
    std::printf("studio: materials second mod: %s sees the library, painting copies wood-test into %s/materials/ (same bytes), undo and redo equal, the stage saves and reopens with %d errors\n", mod.c_str(), mod.c_str(), errors);
    std::printf("studio: materials second mod ok\n");
    return true;
}

