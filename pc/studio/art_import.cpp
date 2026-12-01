// The image import flow; see art_import.h.
#include "art_import.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "i18n.h"
#include "material_library.h"

extern "C" {
#include "../core/json.h"
#include "../core/png_read.h"
#include "../core/stage.h"
#include "../shim/lab_chart.h"
#include "../shim/mods.h"
#include "../shim/partner_art.h"
#include "../shim/sprite_data.h"
}

namespace fs = std::filesystem;

namespace {

// The numbers below that the shim has no constant for are the literals of the loader's own check:
//   training sprite: at most one page, 256x256, up to 256 colours (shim/partner_train.c PAGE_W/PAGE_H, parseFrames);
//   object piece: 256x256 and 16 colours, or 128x256 and 256 colours when the object says "8bit" (shim/stage_art.c, the "does not fit a page" check);
//   stage background: width and height multiples of 128, at most 255 tiles of 128x128, up to 256 colours (docs/modding/README.en.md 6.11b; shim/stage_new.c);
//   card face: 32x32, up to 256 colours (shim/card_ext.c loadArt/timFromPng);
//   menu piece: the size of the disc's piece, 16 colours (256 for the 8-bit ones) (shim/menu_pack.c decodePiece).
constexpr int kTrainMax = 256;
constexpr int kObjectMax4W = 256, kObjectMax8W = 128, kObjectMaxH = 256;
constexpr int kTile = 128, kMaxTiles = 255;

const ArtKindInfo kInfo[kArtKinds] = {
    {ArtKind::Portrait, "portrait", TR_NOOP("Partner portrait"), "partners/<key>/portrait.png",
     TR_NOOP("32 pixels high and 1 to 8 cells of 32 wide, up to 16 colours, colour 0 transparent (shim/partner_art.c). An original partner keeps the 3 or 4 cells it has.")},
    {ArtKind::Icon, "icon", TR_NOOP("Partner memory card icon"), "partners/<key>/icon.png",
     TR_NOOP("Exactly 44x28 pixels, up to 16 colours, colour 0 transparent (shim/partner_art.c).")},
    {ArtKind::FieldSprite, "sprite", TR_NOOP("Field sprite frame"), "sprites/<name>/<EEE>.png",
     TR_NOOP("Up to 256x224 pixels and 16 colours, colour 0 transparent (shim/sprite_data.c: a frame's palette is 16 and a page is 256 wide).")},
    {ArtKind::Training, "training", TR_NOOP("Gym training sprite"), "partners/<key>/training/<training>/<NNN>.png",
     TR_NOOP("Up to 256x256 pixels (one page) and 256 colours, colour 0 transparent (shim/partner_train.c).")},
    {ArtKind::CardFace, "card", TR_NOOP("Card face"), "cards/<key>/face.png",
     TR_NOOP("Exactly 32x32 pixels, up to 256 colours (shim/card_ext.c).")},
    {ArtKind::ObjectPiece, "object", TR_NOOP("Map element piece"), "stages/<stage>/objects/<piece>.png",
     TR_NOOP("Up to 256x256 pixels and 16 colours, or up to 128x256 and 256 colours for an 8-bit object (shim/stage_art.c).")},
    {ArtKind::MenuPiece, "menu", TR_NOOP("Menu piece"), "menus/<screen>/<piece>.png",
     TR_NOOP("The size of the piece on the disc, up to 16 colours (256 for the 8-bit ones), colour 0 transparent (shim/menu_pack.c). Take the size from the piece you replace.")},
    {ArtKind::StageBackground, "background", TR_NOOP("Stage background"), "stages/<stage>/background.png",
     TR_NOOP("Width and height multiples of 128, at most 255 tiles of 128x128, up to 256 colours (docs/modding/README.en.md 6.11b).")},
    {ArtKind::Material, "material", TR_NOOP("Material (a texture to paint with)"), "materials/<name>.png + materials/<name>.json",
     TR_NOOP("A square tile of 8, 16, 32, 64 or 128 pixels (a divisor of the 128 px background tiles, so a painted square never crosses a tile border), up to 256 colours; it comes with the floor value it gets when painted (core/stage.c, docs/modding/README.md, Materials).")},
    {ArtKind::LabPicture, "lab", TR_NOOP("Digimon Lab picture of a form"), "digimon/<key>/lab.png",
     TR_NOOP("Exactly 32x32 pixels, up to 16 colours, colour 0 transparent (shim/partner_art.c paLabFromPngFit). The lab draws it in a 40x46 frame of its chart, and a partner's first form's also as the big picture beside the chart.")},
    {ArtKind::PartnerField, "partnerfield", TR_NOOP("Partner field sprite frame"), "partners/<key>/field/<EEE>.png",
     TR_NOOP("Up to 256x224 pixels and 16 colours, colour 0 transparent (the partner's follower in the field: shim/sprite_data.c, as any field sprite).")},
    {ArtKind::GameImage, "gameimage", TR_NOOP("Game picture (logos, title, country window, world map, stage backgrounds...)"), "images/<folder>/<file>/<NN>_<MM>.png",
     TR_NOOP("Exactly the original's size, with at most its colours (16, or 256 for the 8-bit pages); the picture's own palette replaces the game's (shim/image_data.c imgSubstitute). Take the picture from the export's list.")},
};

void add(ArtPlan &p, bool error, const std::string &text) {
    ArtIssue i;
    i.error = error;
    i.text = text;
    p.issues.push_back(i);
    if (error) p.ok = false;
}

bool nameOk(ArtPlan &p, const std::string &value, const char *what) {
    if (value.empty()) {
        add(p, true, trf("Write the %s.", what));
        return false;
    }
    if (!extValidKey(value.c_str())) {
        add(p, true, trf("The %s \"%s\" is not valid: use only a-z, 0-9, - and _ (1 to 48 characters).", what, value.c_str()));
        return false;
    }
    return true;
}

// The size must be exactly tw x th; with `fit` the picture is cut and resized to it (a note), else it blocks.
void exactSize(ArtPlan &p, const ArtRequest &r, int sw, int sh, int tw, int th) {
    p.target.w = tw;
    p.target.h = th;
    if (sw == tw && sh == th) return;
    if (r.fit) add(p, false, trf("The picture is %dx%d: it will be cut to the proportions of %dx%d and resized.", sw, sh, tw, th));
    else add(p, true, trf("%dx%d expected, got %dx%d. Resize the picture, or tick \"Fit the picture to the size\".", tw, th, sw, sh));
}

// A size up to maxW x maxH: its own when it fits; else it blocks, or with `fit` it is scaled down keeping the proportions.
void maxSize(ArtPlan &p, const ArtRequest &r, int sw, int sh, int maxW, int maxH) {
    p.target.crop = false;
    p.target.w = sw;
    p.target.h = sh;
    if (sw <= maxW && sh <= maxH) return;
    if (!r.fit) {
        add(p, true, trf("%dx%d is too big: at most %dx%d. Make the picture smaller, or tick \"Fit the picture to the size\".", sw, sh, maxW, maxH));
        return;
    }
    const double k = std::min(static_cast<double>(maxW) / sw, static_cast<double>(maxH) / sh);
    p.target.w = std::max(1, std::min(maxW, static_cast<int>(sw * k)));
    p.target.h = std::max(1, std::min(maxH, static_cast<int>(sh * k)));
    add(p, false, trf("The picture is %dx%d: it will be scaled down to %dx%d.", sw, sh, p.target.w, p.target.h));
}

bool materialSizeOk(int side) { return coreMaterialSizeOk(side, side); }

int nearestMultiple(int v) { return std::max(kTile, (v + kTile / 2) / kTile * kTile); }

} // namespace

const ArtKindInfo &artKindInfo(ArtKind k) { return kInfo[static_cast<int>(k)]; }

bool artKindFromId(const std::string &id, ArtKind &out) {
    for (const ArtKindInfo &i : kInfo)
        if (id == i.id) {
            out = i.kind;
            return true;
        }
    return false;
}

ArtPlan artPlan(const ArtRequest &r, int sw, int sh) {
    ArtPlan p;
    p.target.maxColours = 256;
    p.target.crop = true;
    char buf[160];
    std::string rel;
    if (sw < 1 || sh < 1) add(p, true, tr("There is no picture yet."));
    switch (r.kind) {
    case ArtKind::Portrait:
    case ArtKind::Icon: {
        const bool icon = r.kind == ArtKind::Icon;
        p.target.maxColours = 16;
        p.target.reserveClear = true;
        p.depth = 4;
        const bool name = nameOk(p, r.key, tr("partner's folder"));
        if (!icon && (r.cells < 1 || r.cells > PA_CELLS_MAX)) add(p, true, trf("A portrait has 1 to %d cells, not %d.", PA_CELLS_MAX, r.cells));
        else if (sw >= 1) exactSize(p, r, sw, sh, icon ? PA_ICON_W : PA_CELL * r.cells, icon ? PA_ICON_H : PA_CELL);
        if (name) rel = "partners/" + r.key + (icon ? "/icon.png" : "/portrait.png");
        break;
    }
    case ArtKind::FieldSprite: {
        p.target.maxColours = 16;
        p.target.reserveClear = true;
        p.depth = 4;
        const bool name = nameOk(p, r.key, tr("sprite's folder"));
        if (r.number < 0 || r.number > 999) add(p, true, tr("The frame number is 0 to 999."));
        else if (name) {
            std::snprintf(buf, sizeof buf, "sprites/%s/%03d.png", r.key.c_str(), r.number);
            rel = buf;
        }
        if (sw >= 1) maxSize(p, r, sw, sh, SPR_SLOT_MAX_W, SPR_SLOT_MAX_H);
        break;
    }
    case ArtKind::PartnerField: {
        p.target.maxColours = 16;
        p.target.reserveClear = true;
        p.depth = 4;
        const bool name = nameOk(p, r.key, tr("partner's folder"));
        if (r.number < 0 || r.number > 999) add(p, true, tr("The frame number is 0 to 999."));
        else if (name) {
            std::snprintf(buf, sizeof buf, "partners/%s/field/%03d.png", r.key.c_str(), r.number);
            rel = buf;
        }
        if (sw >= 1) maxSize(p, r, sw, sh, SPR_SLOT_MAX_W, SPR_SLOT_MAX_H);
        break;
    }
    case ArtKind::GameImage: {
        p.target.maxColours = r.eightBit ? 256 : 16;
        p.target.reserveClear = r.gameClear;
        p.depth = r.eightBit ? 8 : 4;
        bool segs = !r.key.empty() && !r.sub.empty();
        size_t from = 0;
        while (segs && from <= r.key.size()) { // every folder of the path is a plain lower-case name
            size_t to = r.key.find('/', from);
            if (to == std::string::npos) to = r.key.size();
            const std::string seg = r.key.substr(from, to - from);
            if (seg.empty() || seg.size() > 48 || seg.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos) segs = false;
            from = to + 1;
        }
        if (segs) segs = r.sub.size() <= 48 && r.sub.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos;
        if (!segs) add(p, true, tr("Pick the game picture to replace from the list."));
        else rel = "images/" + r.key + "/" + r.sub + ".png";
        if (segs && (r.menuW < 1 || r.menuH < 1)) add(p, true, tr("The export has no picture there, so its size is not known: export the game's data first (File > Export the game's data...)."));
        else if (segs && sw >= 1) exactSize(p, r, sw, sh, r.menuW, r.menuH);
        break;
    }
    case ArtKind::Training: {
        p.target.reserveClear = true;
        const bool a = nameOk(p, r.key, tr("partner's folder"));
        const bool b = nameOk(p, r.sub, tr("training's folder"));
        if (r.number < 0 || r.number > 999) add(p, true, tr("The sprite number is 0 to 999."));
        else if (a && b) {
            std::snprintf(buf, sizeof buf, "/%03d.png", r.number);
            rel = "partners/" + r.key + "/training/" + r.sub + buf;
        }
        if (sw >= 1) maxSize(p, r, sw, sh, kTrainMax, kTrainMax);
        break;
    }
    case ArtKind::LabPicture: {
        p.target.maxColours = 16;
        p.target.reserveClear = true;
        p.depth = 4;
        const bool name = nameOk(p, r.key, tr("form's folder"));
        if (sw >= 1) exactSize(p, r, sw, sh, PA_LAB_SIDE, PA_LAB_SIDE);
        if (name) rel = "digimon/" + r.key + "/lab.png";
        break;
    }
    case ArtKind::CardFace: {
        const bool name = nameOk(p, r.key, tr("card's key"));
        if (sw >= 1) exactSize(p, r, sw, sh, 32, 32);
        if (name) rel = "cards/" + r.key + "/face.png";
        break;
    }
    case ArtKind::ObjectPiece: {
        p.target.maxColours = r.eightBit ? 256 : 16;
        p.target.reserveClear = true;
        p.depth = r.eightBit ? 8 : 4;
        const bool a = nameOk(p, r.key, tr("stage's folder"));
        const bool b = nameOk(p, r.sub, tr("piece's name"));
        if (a && b) rel = "stages/" + r.key + "/objects/" + r.sub + ".png";
        if (sw >= 1) maxSize(p, r, sw, sh, r.eightBit ? kObjectMax8W : kObjectMax4W, kObjectMaxH);
        break;
    }
    case ArtKind::MenuPiece: {
        p.target.maxColours = r.eightBit ? 256 : 16;
        p.target.reserveClear = true;
        p.depth = r.eightBit ? 8 : 4;
        const bool a = nameOk(p, r.key, tr("screen's name"));
        const bool b = nameOk(p, r.sub, tr("piece's name"));
        if (a && b) rel = "menus/" + r.key + "/" + r.sub + ".png";
        if (r.menuW < 1 || r.menuH < 1) add(p, true, tr("Write the size of the piece you replace (the disc fixes it)."));
        else if (sw >= 1) exactSize(p, r, sw, sh, r.menuW, r.menuH);
        break;
    }
    case ArtKind::Material: {
        const bool name = nameOk(p, r.key, tr("material's name"));
        if (name) rel = "materials/" + r.key + ".png";
        if (!materialSizeOk(r.materialSize)) add(p, true, trf("A material is a square of 8, 16, 32, 64 or 128 pixels, not %d.", r.materialSize));
        else if (sw >= 1) exactSize(p, r, sw, sh, r.materialSize, r.materialSize);
        if (!coreMaterialFloorOk(r.floor)) add(p, true, trf("The floor value %d is not one the floor uses: 0 closed, 1 flat, 2 to 7 or 16 to 23 ramps.", r.floor));
        break;
    }
    case ArtKind::StageBackground: {
        const bool name = nameOk(p, r.key, tr("stage's folder"));
        if (name) rel = "stages/" + r.key + "/background.png";
        if (sw < 1) break;
        p.target.crop = false;
        int tw = sw, th = sh;
        if (sw % kTile != 0 || sh % kTile != 0) {
            tw = nearestMultiple(sw);
            th = nearestMultiple(sh);
            if (!r.fit) add(p, true, trf("%dx%d: the width and the height must be multiples of 128 (the nearest is %dx%d). Resize the picture, or tick \"Fit the picture to the size\".", sw, sh, tw, th));
        }
        if ((tw / kTile) * (th / kTile) > kMaxTiles) {
            if (!r.fit) add(p, true, trf("%d tiles of 128x128: at most %d. Make the picture smaller, or tick \"Fit the picture to the size\".", (tw / kTile) * (th / kTile), kMaxTiles));
            while ((tw / kTile) * (th / kTile) > kMaxTiles) {
                if (tw >= th && tw > kTile) tw -= kTile;
                else if (th > kTile) th -= kTile;
                else break;
            }
        }
        p.target.w = tw;
        p.target.h = th;
        if ((tw != sw || th != sh) && r.fit) add(p, false, trf("The picture is %dx%d: it will be resized to %dx%d (%d tiles).", sw, sh, tw, th, (tw / kTile) * (th / kTile)));
        break;
    }
    }
    p.relPath = rel;
    return p;
}

bool artImport(const ArtRequest &req, const FaceSource &src, ArtPlan &plan, ArtImage &out) {
    plan = artPlan(req, src.w, src.h);
    out = ArtImage();
    if (!plan.ok) return false;
    std::string why;
    if (!artReduce(src, plan.target, out, why)) {
        add(plan, true, why);
        return false;
    }
    const int room = plan.target.maxColours - (out.transparent ? 1 : 0);
    if (out.sourceColors > room) add(plan, false, trf("%d colours reduced to %d (the loader holds %d).", out.sourceColors, room, plan.target.maxColours));
    return true;
}

std::string artOriginalFile(const std::string &dataDir, const std::string &relPath) {
    if (dataDir.empty() || relPath.empty()) return "";
    const fs::path p = fs::path(dataDir) / relPath;
    std::error_code ec;
    return fs::is_regular_file(p, ec) ? p.string() : "";
}

namespace {

// <data>/menus/<screen>/menu.json as the exporter wrote it (shim/menu_export.c); false with the reason.
bool readMenuJson(const std::string &dataDir, const std::string &screen, ExtJson &root, std::string &why) {
    root = ExtJson();
    root.t = 2;
    if (dataDir.empty()) {
        why = tr("The game's data is not exported yet (File > Export the game's data).");
        return false;
    }
    if (!extValidKey(screen.c_str())) {
        why = trf("The screen \"%s\" is not valid: use only a-z, 0-9, - and _ (1 to 48 characters).", screen.c_str());
        return false;
    }
    const fs::path path = fs::path(dataDir) / "menus" / screen / "menu.json";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        why = trf("The export has no menu.json for the screen \"%s\".", screen.c_str());
        return false;
    }
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (extJsonParse(bytes.data(), bytes.size(), &root) != 0) {
        root = ExtJson();
        root.t = 2;
        why = trf("%s is not a JSON object.", path.string().c_str());
        return false;
    }
    const ExtJson *pieces = extJsonGet(&root, "pieces");
    if (pieces == nullptr || pieces->t != 4) {
        extJsonFree(&root);
        root = ExtJson();
        root.t = 2;
        why = trf("%s has no \"pieces\" list.", path.string().c_str());
        return false;
    }
    return true;
}

// One piece of the list when it has a PNG and a size (the exporter lists a piece without a PNG with "file": null).
bool menuPieceAt(const ExtJson &p, ArtMenuPiece &out) {
    const ExtJson *file = extJsonGet(&p, "file"), *w = extJsonGet(&p, "w"), *h = extJsonGet(&p, "h"), *mode = extJsonGet(&p, "mode");
    if (file == nullptr || file->t != 1 || w == nullptr || w->t != 0 || h == nullptr || h->t != 0 || w->num < 1 || h->num < 1) return false;
    out.file = file->str;
    out.w = static_cast<int>(w->num);
    out.h = static_cast<int>(h->num);
    out.eightBit = mode != nullptr && mode->t == 1 && std::string(mode->str) == "8bit";
    return true;
}

} // namespace

std::vector<std::string> artMenuScreens(const std::string &dataDir) {
    std::vector<std::string> out;
    std::error_code ec;
    if (dataDir.empty()) return out;
    for (const auto &e : fs::directory_iterator(fs::path(dataDir) / "menus", ec))
        if (e.is_directory(ec) && fs::exists(e.path() / "menu.json", ec)) out.push_back(e.path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}

bool artMenuPieces(const std::string &dataDir, const std::string &screen, std::vector<ArtMenuPiece> &out, std::string &why) {
    out.clear();
    ExtJson root;
    if (!readMenuJson(dataDir, screen, root, why)) return false;
    const ExtJson *pieces = extJsonGet(&root, "pieces");
    for (int i = 0; i < pieces->n; i++) {
        ArtMenuPiece mp;
        if (menuPieceAt(pieces->v[i], mp)) out.push_back(mp);
    }
    extJsonFree(&root);
    return true;
}

bool artMenuFill(const std::string &dataDir, ArtRequest &req, std::string &why) {
    std::vector<ArtMenuPiece> pieces;
    if (!artMenuPieces(dataDir, req.key, pieces, why)) return false;
    const std::string file = req.sub + ".png";
    for (const ArtMenuPiece &p : pieces)
        if (p.file == file) {
            req.menuW = p.w;
            req.menuH = p.h;
            req.eightBit = p.eightBit;
            return true;
        }
    why = trf("The export lists no piece \"%s\" for the screen \"%s\" (or it has no PNG).", req.sub.c_str(), req.key.c_str());
    return false;
}

std::vector<std::string> artGameImages(const std::string &dataDir) {
    std::vector<std::string> out;
    if (dataDir.empty()) return out;
    const fs::path root = fs::path(dataDir) / "images";
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return out;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".png") continue;
        std::string rel = fs::relative(it->path(), root, ec).generic_string();
        rel.resize(rel.size() - 4);
        if (rel.find('/') != std::string::npos) out.push_back(rel);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool artGameImageFill(const std::string &dataDir, ArtRequest &req, std::string &why) {
    const std::string path = artOriginalFile(dataDir, "images/" + req.key + "/" + req.sub + ".png");
    if (path.empty()) {
        why = trf("The export has no picture images/%s/%s.png.", req.key.c_str(), req.sub.c_str());
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    PngImage p;
    char reason[200];
    if (pngReadIndexed(bytes.data(), bytes.size(), &p, reason, sizeof reason) != 0) {
        why = trf("The export's picture is not an indexed PNG: %s", reason);
        return false;
    }
    req.menuW = p.w;
    req.menuH = p.h;
    req.eightBit = p.nPal > 16;
    req.gameClear = p.nAlpha > 0 && p.alpha[0] == 0;
    pngImageFree(&p);
    return true;
}

std::string artModDir(const std::string &mod) {
    if (mod == kMaterialLibrary) return materialLibraryDir();
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name && modsReportAt(i)->dir[0] != 0) {
            std::string dir = modsReportAt(i)->dir;
            while (dir.size() > 1 && dir.back() == '/') dir.pop_back(); // "<mods>/<mod>/": the folder's name is the mod's key in a material's reference
            return dir;
        }
    return "";
}

bool artWrite(const ArtRequest &req, const ArtPlan &plan, const ArtImage &img, std::string &written, std::string &why) {
    if (!plan.ok || plan.relPath.empty()) {
        why = plan.issues.empty() ? tr("There is nothing to write.") : plan.issues.front().text;
        return false;
    }
    const std::string dir = artModDir(req.mod);
    if (dir.empty()) {
        why = tr("Pick the mod that gets the picture.");
        return false;
    }
    std::vector<uint8_t> png;
    if (!artEncodePng(img, plan.depth, png, why)) return false;
    const fs::path path = fs::path(dir) / plan.relPath;
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f) {
            why = trf("could not write %s", path.string().c_str());
            return false;
        }
        f.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
        if (!f) {
            why = trf("could not write %s", path.string().c_str());
            return false;
        }
    }
    written = path.string();
    // read it back as the loader does
    std::ifstream in(path, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    PngImage back{};
    char w[160] = "";
    if (pngReadIndexed(bytes.data(), bytes.size(), &back, w, sizeof w) != 0) {
        why = trf("The file was written but cannot be read back: %s", w);
        return false;
    }
    const bool same = back.w == img.w && back.h == img.h && back.nPal == img.colors;
    pngImageFree(&back);
    if (!same) {
        why = tr("The file read back is not the picture that was written.");
        return false;
    }
    if (req.kind == ArtKind::Material) { // the picture's companion: the floor value the brush paints under it
        const std::string json = materialJson(req.floor, req.category, req.about);
        const fs::path jpath = fs::path(dir) / "materials" / (req.key + ".json");
        {
            std::ofstream jf(jpath, std::ios::binary | std::ios::trunc);
            jf << json;
            jf.close();
            if (!jf) {
                why = trf("could not write %s", jpath.string().c_str());
                return false;
            }
        }
        char ref[CORE_MATERIAL_MAX];
        CoreMaterial m;
        std::snprintf(ref, sizeof ref, "%s:%s", fs::path(dir).filename().string().c_str(), req.key.c_str());
        if (coreMaterialReadAt(fs::path(dir).parent_path().string().c_str(), ref, &m) != 0 || m.size != req.materialSize || m.floor != req.floor) {
            why = tr("The material was written but the game's reader does not see the size and the floor that were asked for.");
            return false;
        }
        materialsChanged();
    }
    if (req.kind == ArtKind::LabPicture) { // the game's own loader of the lab picture
        PaArt art{};
        int reduced = 0;
        if (paLabFromPngFit(bytes.data(), bytes.size(), &art, &reduced, w, sizeof w) != 0) {
            why = trf("The game's loader refuses it: %s", w);
            return false;
        }
        paFree(&art);
        if (reduced != 0) {
            why = trf("The game's loader would still reduce it (%d colours).", reduced);
            return false;
        }
    }
    if (req.kind == ArtKind::Portrait || req.kind == ArtKind::Icon) { // the game's own loader of both
        PaArt art{};
        int reduced = 0;
        if (paFromPngFit(bytes.data(), bytes.size(), req.kind == ArtKind::Icon ? 1 : 0, &art, &reduced, w, sizeof w) != 0) {
            why = trf("The game's loader refuses it: %s", w);
            return false;
        }
        paFree(&art);
        if (reduced != 0) {
            why = trf("The game's loader would still reduce it (%d colours).", reduced);
            return false;
        }
    }
    return true;
}

// ---- what exists, for the target fields ----

namespace {

std::vector<std::string> subdirsWith(const fs::path &dir, const char *file) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(dir, ec))
        if (e.is_directory(ec) && (file == nullptr || fs::exists(e.path() / file, ec))) out.push_back(e.path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}

// "sNNN": a patch of an original stage, not a stage of the mod's own
bool patchName(const std::string &n) { return n.size() == 4 && n[0] == 's' && std::isdigit(static_cast<unsigned char>(n[1])) && std::isdigit(static_cast<unsigned char>(n[2])) && std::isdigit(static_cast<unsigned char>(n[3])); }

std::vector<std::string> pngStems(const fs::path &dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file(ec) && e.path().extension() == ".png") out.push_back(e.path().stem().string());
    return out;
}

void addUnique(std::vector<std::string> &to, const std::vector<std::string> &from) {
    for (const std::string &n : from)
        if (std::find(to.begin(), to.end(), n) == to.end()) to.push_back(n);
}

} // namespace

std::vector<std::string> artModStages(const std::string &mod) {
    const std::string dir = artModDir(mod);
    std::vector<std::string> out;
    if (dir.empty()) return out;
    for (const std::string &n : subdirsWith(fs::path(dir) / "stages", "stage.json"))
        if (!patchName(n)) out.push_back(n);
    return out;
}

std::vector<std::string> artPartnerTargets(const std::string &mod, const std::string &dataDir) {
    std::vector<std::string> out;
    const std::string dir = artModDir(mod);
    if (!dir.empty()) out = subdirsWith(fs::path(dir) / "partners", "partner.json");
    if (!dataDir.empty()) addUnique(out, subdirsWith(fs::path(dataDir) / "partners", "partner.json"));
    return out;
}

std::vector<std::string> artFormTargets(const std::string &mod) {
    std::vector<std::string> out;
    const std::string dir = artModDir(mod);
    if (dir.empty()) return out;
    for (const std::string &n : subdirsWith(fs::path(dir) / "digimon", "digimon.json"))
        if (!(n.size() == 4 && n[0] == 'd' && std::isdigit(static_cast<unsigned char>(n[1])) && std::isdigit(static_cast<unsigned char>(n[2])) && std::isdigit(static_cast<unsigned char>(n[3])))) out.push_back(n);
    return out;
}

std::vector<std::string> artLabFormTargets(const std::string &mod) {
    std::vector<std::string> out = artFormTargets(mod);
    if (artModDir(mod).empty()) return out;
    std::vector<std::string> originals; // the originals the lab's chart draws, d<nnn>: a mod patches their picture (W35b)
    for (int i = 0; i < labChartFrameCount(); i++) {
        int id = 0;
        char name[8];
        labChartFrameAt(i, &id);
        std::snprintf(name, sizeof name, "d%03d", id);
        originals.push_back(name);
    }
    std::sort(originals.begin(), originals.end());
    originals.erase(std::unique(originals.begin(), originals.end()), originals.end());
    out.insert(out.end(), originals.begin(), originals.end());
    return out;
}

std::vector<std::string> artCardTargets(const std::string &mod) {
    std::vector<std::string> out;
    const std::string dir = artModDir(mod);
    if (!dir.empty()) out = subdirsWith(fs::path(dir) / "cards", "card.json");
    char name[8];
    for (int i = 1; i <= 316; i++) {
        std::snprintf(name, sizeof name, "c%03d", i);
        out.push_back(name);
    }
    return out;
}

const std::vector<std::string> &artTrainingNames() {
    static const std::vector<std::string> names = {"punch", "defense", "yoga", "study", "jump-rope", "heat-tolerance", "water-tolerance", "ice-tolerance", "wind-tolerance", "thunder-defense", "missile-defense", "haunting"};
    return names;
}

std::vector<std::string> artObjectStages(const std::string &mod, const std::string &dataDir) {
    std::vector<std::string> out;
    const std::string dir = artModDir(mod);
    if (!dir.empty())
        for (const std::string &n : artModStages(mod))
            if (!artObjectPieces(mod, dataDir, n).empty()) out.push_back(n);
    if (!dataDir.empty())
        for (const std::string &n : subdirsWith(fs::path(dataDir) / "stages", "objects"))
            if (patchName(n)) out.push_back(n);
    return out;
}

std::vector<std::string> artObjectPieces(const std::string &mod, const std::string &dataDir, const std::string &stage) {
    std::vector<std::string> out;
    const std::string dir = artModDir(mod);
    if (!dataDir.empty() && patchName(stage)) out = pngStems(fs::path(dataDir) / "stages" / stage / "objects");
    if (!dir.empty()) {
        const fs::path own = fs::path(dir) / "stages" / stage;
        addUnique(out, pngStems(own / "objects"));
        if (!patchName(stage) && !dataDir.empty()) { // a stage of the mod draws its objects from the original sheets it names
            CoreStage s;
            char why[200] = "";
            if (coreStageLoad(&s, own.string().c_str(), why, sizeof why) == 0) {
                int sheets[64];
                const int n = coreStageSheets(&s, sheets, 64);
                for (int i = 0; i < n; i++) {
                    char name[16];
                    std::snprintf(name, sizeof name, "s%03d", sheets[i]);
                    addUnique(out, pngStems(fs::path(dataDir) / "stages" / name / "objects"));
                }
                coreStageFree(&s);
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<ArtMaterial> artMaterialsOf(const std::string &mod) {
    std::vector<ArtMaterial> out;
    const std::string dir = artModDir(mod);
    if (dir.empty()) return out;
    const std::string folder = fs::path(dir).filename().string(), modsDir = fs::path(dir).parent_path().string();
    std::vector<std::string> names = pngStems(fs::path(dir) / "materials");
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        ArtMaterial m;
        m.name = n;
        m.ref = folder + ":" + n;
        CoreMaterial c;
        if (coreMaterialReadAt(modsDir.c_str(), m.ref.c_str(), &c) != 0) continue; // a name the format does not allow is not a material
        m.size = c.size;
        m.floor = c.floor;
        std::ifstream f(fs::path(dir) / "materials" / (n + ".json"), std::ios::binary);
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        ExtJson root;
        if (!bytes.empty() && extJsonParse(bytes.data(), bytes.size(), &root) == 0) {
            const ExtJson *a = extJsonGet(&root, "about");
            if (root.t == 2 && a != nullptr && a->t == 1 && a->str != nullptr) m.about = a->str;
            const ExtJson *cat = extJsonGet(&root, "category");
            if (root.t == 2 && cat != nullptr && cat->t == 1 && cat->str != nullptr) m.category = cat->str;
            extJsonFree(&root);
        }
        out.push_back(m);
    }
    return out;
}

bool artMaterialRgba(const ArtMaterial &m, std::vector<uint8_t> &rgba) {
    const size_t colon = m.ref.find(':');
    const std::string dir = colon == std::string::npos ? "" : artModDir(m.ref.substr(0, colon));
    if (dir.empty()) return false;
    std::ifstream f(fs::path(dir) / "materials" / (m.name + ".png"), std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    PngImage im = {};
    char why[80];
    if (bytes.empty() || pngReadIndexed(bytes.data(), bytes.size(), &im, why, sizeof why) != 0) {
        pngImageFree(&im);
        return false;
    }
    rgba.assign(static_cast<size_t>(im.w) * im.h * 4, 255);
    for (size_t i = 0; i < static_cast<size_t>(im.w) * im.h; i++) {
        const int c = im.px[i] < im.nPal ? im.px[i] : 0;
        rgba[i * 4] = im.rgb[c * 3];
        rgba[i * 4 + 1] = im.rgb[c * 3 + 1];
        rgba[i * 4 + 2] = im.rgb[c * 3 + 2];
    }
    pngImageFree(&im);
    return true;
}
