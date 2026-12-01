// The open stage: loading, texture upload and item lookups. See stage_view.h.
#include "stage_view.h"
#include "pieces.h"
#include "i18n.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

#include "behaviour.h"
#include "catalogue.h"
#include "layer_colors.h"
#include "pickers.h"
#include "talk_text.h"
#include "places.h"
#include "stage_browser.h"

extern "C" {
#include "../shim/stage_art.h"
}

namespace {

const int kTileSize = 2048; // pixels of a texture tile each way: below every GPU's limit

const PngImage *planeOf(const CoreStage &s, LayerId id) {
    const PngImage *p = id == LAYER_BACKGROUND ? &s.background
                      : id == LAYER_FLOOR      ? &s.floor
                      : id == LAYER_FLOOR1     ? &s.floor1
                      : id == LAYER_AREAS      ? &s.areas
                                               : &s.triggers;
    return p->px != nullptr ? p : nullptr;
}

// The pictures to put in a texture: the planes, and the truecolour background of an original stage (it has no indices).
const PngImage *pictureOf(const CoreStage &s, const PngImage &borrowed, LayerId id) {
    if (id == LAYER_BACKGROUND && borrowed.rgbPx != nullptr) return &borrowed; // a borrowed picture, or the stage's own with parts drawn over it (ADR-021)
    if (id == LAYER_BACKGROUND && s.background.px == nullptr && s.background.rgbPx != nullptr) return &s.background;
    if (id == LAYER_BACKGROUND && s.background.px == nullptr && (borrowed.px != nullptr || borrowed.rgbPx != nullptr)) return &borrowed;
    return planeOf(s, id);
}

// The RGBA of one pixel of a layer: the background through its palette, the others in false colour.
Rgba pixelColor(LayerId id, const PngImage &img, int value) {
    if (id != LAYER_BACKGROUND) return layerColor(id, value);
    if (value >= img.nPal) return {0, 0, 0, 255};
    uint8_t a = value < img.nAlpha ? img.alpha[value] : 255;
    return {img.rgb[value * 3], img.rgb[value * 3 + 1], img.rgb[value * 3 + 2], a};
}

Rgba rgbColor(const PngImage &img, size_t at) {
    return {img.rgbPx[at * 3], img.rgbPx[at * 3 + 1], img.rgbPx[at * 3 + 2], 255};
}

void findPresent(const PngImage &img, LayerTexture &out) {
    bool seen[256] = {};
    for (long i = 0, n = static_cast<long>(img.w) * img.h; i < n; i++) seen[img.px[i]] = true;
    out.present.clear();
    for (int v = 0; v < 256; v++)
        if (seen[v]) out.present.push_back(v);
}

void uploadLayer(const CoreStage &s, const PngImage &borrowed, LayerId id, LayerTexture &out) {
    const PngImage *img = pictureOf(s, borrowed, id);
    if (img == nullptr) return;
    if (img->px != nullptr) findPresent(*img, out);

    std::vector<Rgba> buf;
    for (int ty = 0; ty < img->h; ty += kTileSize) {
        for (int tx = 0; tx < img->w; tx += kTileSize) {
            int w = std::min(kTileSize, img->w - tx), h = std::min(kTileSize, img->h - ty);
            buf.resize(static_cast<size_t>(w) * h);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    buf[static_cast<size_t>(y) * w + x] = img->px != nullptr
                        ? pixelColor(id, *img, img->px[static_cast<size_t>(ty + y) * img->w + tx + x])
                        : rgbColor(*img, static_cast<size_t>(ty + y) * img->w + tx + x);
            LayerTexture::Tile t = {0, tx, ty, w, h};
            glGenTextures(1, &t.id);
            glBindTexture(GL_TEXTURE_2D, t.id);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); // map pixels stay square when zoomed
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
            out.tiles.push_back(t);
        }
    }
}

const CoreItemList &listOf(const CoreStage &s, ItemKind k) {
    static const CoreItemList none = {nullptr, 0};
    switch (k) {
    case ItemKind::Spawn: return s.spawns;
    case ItemKind::Slot: return s.slots;
    case ItemKind::Actor: return s.actors;
    case ItemKind::Event: return s.events;
    case ItemKind::Battle: return s.battles;
    case ItemKind::Object: return s.objects;
    case ItemKind::HiddenSpot: return s.hiddenSpots;
    default: return none;
    }
}


void computeBattleBoxes(StageView &v) {
    v.battleBoxes.assign(v.stage.battles.n, BattleBox());
    if (v.stage.areas.px == nullptr) return;
    for (int i = 0; i < v.stage.battles.n; i++) {
        int n = battleAreaNumber(v.stage.battles.v[i]);
        BattleBox &b = v.battleBoxes[i];
        if (n <= 0) continue;
        for (int y = 0; y < v.stage.areas.h; y++)
            for (int x = 0; x < v.stage.areas.w; x++) {
                if (v.stage.areas.px[static_cast<size_t>(y) * v.stage.areas.w + x] != n) continue;
                if (!b.valid) {
                    b.valid = true;
                    b.x0 = x; b.y0 = y; b.x1 = x + 1; b.y1 = y + 1;
                } else {
                    b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y);
                    b.x1 = std::max(b.x1, x + 1); b.y1 = std::max(b.y1, y + 1);
                }
            }
    }
}

} // namespace

// The number a battle names in areas.png ("area": 2); 0 when it has none.
int battleAreaNumber(const CoreItem &b) {
    const ExtJson *a = extJsonGet(&b.rest, "area");
    return a != nullptr && a->t == 0 ? static_cast<int>(a->num) : 0;
}

StageView::StageView() { coreStageInit(&stage); }

StageView::~StageView() {
    for (LayerTexture &l : layers)
        for (const LayerTexture::Tile &t : l.tiles) glDeleteTextures(1, &t.id);
    coreProblemsFree(&problems);
    coreStageFree(&stage);
    pngImageFree(&borrowedBackground);
    extJsonFree(&patchRaw);
}

const char *layerName(LayerId id) {
    static const char *const names[LAYER_COUNT] = {TR_NOOP("Background"), TR_NOOP("Floor"), TR_NOOP("Floor 1"), TR_NOOP("Battle zones"), TR_NOOP("Exit cells")};
    return tr(names[id]);
}

const char *kindName(ItemKind k) {
    switch (k) {
    case ItemKind::Spawn: return "spawn";
    case ItemKind::Slot: return "slot";
    case ItemKind::Actor: return "actor";
    case ItemKind::Event: return "event";
    case ItemKind::Battle: return "battle";
    case ItemKind::Object: return "object";
    case ItemKind::HiddenSpot: return "hidden-spot";
    default: return "none";
    }
}

const char *kindLabel(ItemKind k) {
    switch (k) {
    case ItemKind::Spawn: return tr("spawn point");
    case ItemKind::Slot: return tr("exit");
    case ItemKind::Actor: return tr("actor");
    case ItemKind::Event: return tr("event");
    case ItemKind::Battle: return tr("battle zone");
    case ItemKind::Object: return tr("map element");
    case ItemKind::HiddenSpot: return tr("kick tree");
    default: return tr("none");
    }
}

const char *kindPlural(ItemKind k) {
    switch (k) {
    case ItemKind::Spawn: return tr("Spawn points");
    case ItemKind::Slot: return tr("Exits");
    case ItemKind::Actor: return tr("Actors");
    case ItemKind::Event: return tr("Events");
    case ItemKind::Battle: return tr("Battle zones");
    case ItemKind::Object: return tr("Map elements");
    case ItemKind::HiddenSpot: return tr("Kick trees");
    default: return tr("None");
    }
}

const char *const kOriginalMod = "original";
const int kObjectsShownAtFirst = 40;

namespace {

// Reads the exported background.png of original stage `n` (truecolour) into `out`. False when the data is not exported (the stage is then drawn without it).
bool readOriginalBackground(int n, PngImage &out) {
    char name[16];
    std::snprintf(name, sizeof name, "s%03d", n);
    std::string path = originalStageFolder(name);
    if (path.empty()) return false;
    path += "/background.png";
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    std::vector<uint8_t> data;
    uint8_t buf[4096];
    while (size_t got = std::fread(buf, 1, sizeof buf, f)) data.insert(data.end(), buf, buf + got);
    std::fclose(f);
    char why[200];
    if (pngReadPicture(data.data(), data.size(), &out, why, sizeof why) != 0 || out.rgbPx == nullptr) {
        pngImageFree(&out);
        return false;
    }
    return true;
}

// A material of a mod (mods/<mod>/materials/<name>.png, found from the stage's folder) as a truecolor picture the composer can copy from. False when it is not there or not a usable tile.
bool readMaterialPicture(const StageView &v, const char *ref, PngImage &out) {
    char base[1500];
    if (v.dir.empty() || coreMaterialPath(v.dir.c_str(), ref, base, sizeof base) != 0) return false;
    std::ifstream f(std::string(base) + ".png", std::ios::binary);
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    PngImage idx = {};
    char why[80];
    if (data.empty() || pngReadIndexed(data.data(), data.size(), &idx, why, sizeof why) != 0 || !coreMaterialSizeOk(idx.w, idx.h)) {
        pngImageFree(&idx);
        return false;
    }
    out = PngImage();
    out.w = idx.w;
    out.h = idx.h;
    out.rgbPx = static_cast<uint8_t *>(std::malloc(static_cast<size_t>(idx.w) * idx.h * 3));
    if (out.rgbPx == nullptr) {
        pngImageFree(&idx);
        return false;
    }
    for (size_t i = 0; i < static_cast<size_t>(idx.w) * idx.h; i++) std::memcpy(&out.rgbPx[i * 3], &idx.rgb[(idx.px[i] < idx.nPal ? idx.px[i] : 0) * 3], 3);
    pngImageFree(&idx);
    return true;
}

// The picture the map shows when the stage's background is not its own plain background.png (it is only drawn; never part of the stage and never saved):
//  - "background": {"stage": N}: the original's exported background.png (ADR-019);
//  - "backgroundParts" (ADR-021): the stage's picture (its own, or the original's) with each part's rectangle of an original's exported background drawn over it, in list
//    order, through its mask. The same composition the game does at load (shim/stage_art.c), here in 8-bit colour from the player's exported data.
// A part whose source stage is not exported stays empty.
void loadBorrowedBackground(StageView &v) {
    coreStageResolveMaterials(&v.stage, v.dir.c_str()); // a part that names a material finds its tile
    const int n = coreStageBackgroundStage(&v.stage);
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    const int nParts = static_cast<int>(parts.size());
    if (nParts == 0) {
        if (n != 0 && v.stage.background.px == nullptr) readOriginalBackground(n, v.borrowedBackground);
        return;
    }
    const int w = v.stage.floor.w, h = v.stage.floor.h;
    if (w <= 0 || h <= 0) return;
    PngImage base = {};
    if (v.stage.background.px == nullptr && (n == 0 || !readOriginalBackground(n, base))) return; // a borrowed picture that is not exported: nothing to put the parts on
    PngImage &out = v.borrowedBackground;
    out = PngImage();
    out.w = w;
    out.h = h;
    out.rgbPx = static_cast<uint8_t *>(std::calloc(static_cast<size_t>(w) * h, 3));
    if (out.rgbPx == nullptr) {
        pngImageFree(&base);
        return;
    }
    if (v.stage.background.px != nullptr) { // the stage's own picture, through its palette
        const PngImage &b = v.stage.background;
        for (size_t i = 0; i < static_cast<size_t>(w) * h && b.w == w && b.h == h; i++) {
            const int c = b.px[i] < b.nPal ? b.px[i] : 0;
            std::memcpy(&out.rgbPx[i * 3], &b.rgb[c * 3], 3);
        }
    } else if (base.w == w && base.h == h) {
        std::memcpy(out.rgbPx, base.rgbPx, static_cast<size_t>(w) * h * 3);
    }
    pngImageFree(&base);
    std::map<std::string, PngImage> sources; // by "s<stage>" or the material's "<mod>:<name>"
    for (int p = 0; p < nParts; p++) {
        const CoreBackgroundPart &q = parts[p];
        const std::string key = q.material[0] != '\0' ? std::string(q.material) : "s" + std::to_string(q.stage);
        auto it = sources.find(key);
        if (it == sources.end()) {
            PngImage im = {};
            if (q.material[0] != '\0' ? !readMaterialPicture(v, q.material, im) : !readOriginalBackground(q.stage, im)) im = PngImage();
            it = sources.emplace(key, im).first;
        }
        const PngImage &src = it->second;
        if (src.rgbPx == nullptr || q.fw < 1 || q.fh < 1 || q.fx + q.fw > src.w || q.fy + q.fh > src.h) continue;
        PngImage mask = {};
        if (q.mask[0] != '\0') {
            std::vector<uint8_t> data;
            if (const CoreStageFile *held = coreStageFileGet(&v.stage, q.mask)) { // a mask an edit just made is in memory until the stage is saved
                data.assign(held->data, held->data + held->len);
            } else {
                std::ifstream f(v.dir + "/" + q.mask, std::ios::binary);
                data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            }
            char why[80];
            if (pngReadIndexed(data.data(), data.size(), &mask, why, sizeof why) != 0 || mask.w != q.fw || mask.h != q.fh) {
                pngImageFree(&mask);
                continue;
            }
        }
        const int cw = coreBackgroundPartWidth(&q), ch = coreBackgroundPartHeight(&q); // "repeat": the rectangle drawn rx x ry times
        for (int y = 0; y < ch; y++)
            for (int x = 0; x < cw; x++) {
                const int sx = x % q.fw, sy = y % q.fh;
                if (q.tx + x >= w || q.ty + y >= h || (mask.px != nullptr && mask.px[static_cast<size_t>(sy) * q.fw + sx] == 0)) continue;
                std::memcpy(&out.rgbPx[(static_cast<size_t>(q.ty + y) * w + q.tx + x) * 3], &src.rgbPx[(static_cast<size_t>(q.fy + sy) * src.w + q.fx + sx) * 3], 3);
            }
        pngImageFree(&mask);
    }
    for (auto &kv : sources) pngImageFree(&kv.second);
}

// A map with a thicket of objects starts with their markers hidden.
void setOverlayDefaults(StageView &v) {
    v.showOverlay[static_cast<int>(ItemKind::Object)] = plainObjectCount(v) <= kObjectsShownAtFirst;
}

} // namespace

bool stageReadOriginalBackground(int n, PngImage &out) { return readOriginalBackground(n, out); }

static bool readOriginalPlane(int n, const char *file, PngImage &out) {
    char name[16];
    std::snprintf(name, sizeof name, "s%03d", n);
    std::string path = originalStageFolder(name);
    if (path.empty()) return false;
    path += file;
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    char why[200];
    out = PngImage();
    if (pngReadIndexed(data.data(), data.size(), &out, why, sizeof why) != 0 || out.px == nullptr) {
        pngImageFree(&out);
        out = PngImage();
        return false;
    }
    return true;
}

bool stageReadOriginalFloor(int n, PngImage &out) { return readOriginalPlane(n, "/floor.png", out); }

bool stageReadOriginalFloor1(int n, PngImage &out) { return readOriginalPlane(n, "/floor1.png", out); }

bool stageReadOriginalTriggers(int n, PngImage &out) { return readOriginalPlane(n, "/triggers.png", out); }

void stageBackgroundChanged(StageView &v) {
    pngImageFree(&v.borrowedBackground);
    v.borrowedBackground = PngImage();
    loadBorrowedBackground(v);
    if (!v.texturesUploaded) return;
    LayerTexture &l = v.layers[LAYER_BACKGROUND];
    for (const LayerTexture::Tile &t : l.tiles) glDeleteTextures(1, &t.id);
    l.tiles.clear();
    uploadLayer(v.stage, v.borrowedBackground, LAYER_BACKGROUND, l);
}

std::unique_ptr<StageView> openStageView(const std::string &mod, const std::string &name, const std::string &dir,
                                         std::string &err) {
    std::unique_ptr<StageView> v(new StageView());
    char why[256] = "";
    if (coreStageLoad(&v->stage, dir.c_str(), why, sizeof why) != 0) {
        err = why;
        return nullptr;
    }
    v->mod = mod;
    v->name = name;
    v->dir = dir;
    if (!modTextsLoad(v->texts, modDirOfStage(*v), err)) return nullptr;
    v->savedTexts = v->texts;
    {
        char fe[300] = "";
        int drawn = 0;
        std::string notes;
        const int rc = coreStageComposeFloor(&v->stage, catalogue().dataDir.c_str(), nullptr,
                                             [](void *ud, const char *line) { std::string &s = *static_cast<std::string *>(ud); s += s.empty() ? "" : " "; s += line; }, &notes, &drawn, fe, sizeof fe);
        v->floorError = rc != 0 ? fe : "";
        v->floorNote = notes;
    }
    revalidateStage(*v);
    v->mapW = v->stage.floor.w;
    v->mapH = v->stage.floor.h;
    computeBattleBoxes(*v);
    loadBorrowedBackground(*v);
    setOverlayDefaults(*v);
    // Different default opacities so the stacked layers can all be told apart.
    v->layers[LAYER_BACKGROUND].opacity = 1.0f;
    v->layers[LAYER_FLOOR].opacity = 0.45f;
    v->layers[LAYER_FLOOR1].opacity = 0.45f;
    v->layers[LAYER_FLOOR1].visible = false; // it lies over the first floor: shown when asked
    v->layers[LAYER_AREAS].opacity = 0.45f;
    v->layers[LAYER_TRIGGERS].opacity = 0.65f;
    return v;
}

std::unique_ptr<StageView> openOriginalStageView(const std::string &name, const std::string &dir, std::string &err) {
    std::unique_ptr<StageView> v(new StageView());
    char why[256] = "";
    if (coreStageFromOriginal(dir.c_str(), &v->stage, why, sizeof why) != 0) {
        err = why;
        return nullptr;
    }
    v->mod = kOriginalMod;
    v->name = name;
    v->dir = dir;
    v->readOnly = true;
    const ExtJson *orig = extJsonGet(&v->stage.other, "original");
    const ExtJson *n = orig != nullptr ? extJsonGet(orig, "name") : nullptr;
    if (n != nullptr && n->t == 1 && n->str != nullptr) v->originalName = n->str;
    v->mapW = v->stage.floor.w;
    v->mapH = v->stage.floor.h;
    computeBattleBoxes(*v);
    setOverlayDefaults(*v);
    v->layers[LAYER_BACKGROUND].opacity = 1.0f;
    v->layers[LAYER_FLOOR].opacity = 0.45f;
    v->layers[LAYER_FLOOR1].opacity = 0.45f;
    v->layers[LAYER_FLOOR1].visible = false;
    v->layers[LAYER_AREAS].opacity = 0.45f;
    v->layers[LAYER_TRIGGERS].opacity = 0.65f;
    return v;
}

// The patch file's text, or false.
static bool readTextFile(const std::string &path, std::string &out) {
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    char buf[4096];
    out.clear();
    while (size_t n = std::fread(buf, 1, sizeof buf, f)) out.append(buf, n);
    std::fclose(f);
    return true;
}

// Appends the items of the patch's <list>.add to the stage's list of `kind`; false with a reason in err.
static bool appendPatchItems(StageView &v, ItemKind kind, std::string &err) {
    const char *key = kind == ItemKind::Actor ? "actors" : kind == ItemKind::Slot ? "slots" : kind == ItemKind::Event ? "events" : kind == ItemKind::Object ? "objects" : "battles";
    const ExtJson *sect = extJsonGet(&v.patchRaw, key);
    const ExtJson *add = sect != nullptr ? extJsonGet(sect, "add") : nullptr;
    if (add == nullptr) return true;
    if (add->t != 4) {
        err = trf("\"%s\".\"add\" must be a list", key);
        return false;
    }
    CoreItemList *l = listOfMutable(v, kind);
    for (int i = 0; i < add->n; i++) {
        CoreItem item;
        if (coreItemFromPatch(&add->v[i], &item) != 0) {
            err = trf("\"%s\".\"add\" item %d is not an object", key, i);
            return false;
        }
        CoreItem *nv = static_cast<CoreItem *>(std::realloc(l->v, sizeof(CoreItem) * static_cast<size_t>(l->n + 1)));
        if (nv == nullptr) {
            coreItemFree(&item);
            err = tr("out of memory");
            return false;
        }
        l->v = nv;
        l->v[l->n++] = item;
    }
    return true;
}

std::unique_ptr<StageView> openPatchStageView(const std::string &mod, const std::string &name, const std::string &dir, std::string &err) {
    std::string original = originalStageFolder(name);
    if (original.empty()) {
        err = tr("the data folder is unknown");
        return nullptr;
    }
    std::string text;
    if (!readTextFile(dir + "/" + CORE_STAGE_FILE, text)) {
        err = trf("cannot read %s/%s", dir.c_str(), CORE_STAGE_FILE);
        return nullptr;
    }
    std::unique_ptr<StageView> v = openOriginalStageView(name, original, err); // the original stage first
    if (v == nullptr) return nullptr;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &v->patchRaw) != 0) {
        err = tr("the patch file is not a JSON object");
        return nullptr;
    }
    const ExtJson *format = extJsonGet(&v->patchRaw, "format");
    if (format == nullptr || format->t != 1 || format->str == nullptr || std::strcmp(format->str, "stage-patch-v1") != 0) {
        err = tr("the file is not a stage patch");
        return nullptr;
    }
    v->mod = mod;
    v->dir = dir;
    v->readOnly = false;
    v->patch = true;
    const ItemKind kinds[] = {ItemKind::Spawn, ItemKind::Slot, ItemKind::Actor, ItemKind::Event, ItemKind::Battle, ItemKind::Object, ItemKind::HiddenSpot};
    for (ItemKind k : kinds) v->patchOriginal[static_cast<int>(k)] = itemCount(*v, k);
    for (ItemKind k : {ItemKind::Actor, ItemKind::Slot, ItemKind::Object, ItemKind::Battle}) { // what the original had, before the patch's own changes
        std::vector<std::string> &base = v->patchBase[static_cast<int>(k)];
        for (int i = 0; i < v->patchOriginal[static_cast<int>(k)]; i++) base.push_back(patchItemText(*itemOf(*v, ItemRef{k, i})));
    }
    applyPatchEntries(*v); // the view shows the patched stage
    if (const ExtJson *spots = extJsonGet(&v->patchRaw, "hiddenSpots")) { // the points the patch adds, and its prize table
        const int rc = coreStageSpotsRead(&v->stage, spots, v->stage.other.n);
        if (rc < 0) {
            err = tr("out of memory");
            return nullptr;
        }
    }
    for (ItemKind k : {ItemKind::Actor, ItemKind::Slot, ItemKind::Event, ItemKind::Battle, ItemKind::Object})
        if (!appendPatchItems(*v, k, err)) return nullptr;
    for (int i = v->patchOriginal[static_cast<int>(ItemKind::Object)]; i < v->stage.objects.n; i++) { // an object a patch adds may have no "key": the view needs an id
        CoreItem &obj = v->stage.objects.v[i];
        if (obj.id != nullptr) continue;
        const std::string id = uniqueItemId(*v, "obj", ItemKind::Object);
        obj.id = static_cast<char *>(std::malloc(id.size() + 1));
        if (obj.id != nullptr) std::memcpy(obj.id, id.c_str(), id.size() + 1);
    }
    for (int i = v->patchOriginal[static_cast<int>(ItemKind::Battle)]; i < v->stage.battles.n; i++) { // a battle zone a patch adds is named by its area in the file (no "key"): the view needs an id
        CoreItem &zone = v->stage.battles.v[i];
        if (zone.id != nullptr) continue;
        const std::string id = "area-" + std::to_string(battleAreaNumber(zone));
        zone.id = static_cast<char *>(std::malloc(id.size() + 1));
        if (zone.id != nullptr) std::memcpy(zone.id, id.c_str(), id.size() + 1);
    }
    computeBattleBoxes(*v);
    if (!modTextsLoad(v->texts, modDirOfStage(*v), err)) return nullptr;
    v->savedTexts = v->texts;
    revalidateStage(*v);
    return v;
}

static void addWarning(StageView &v, const char *path, const char *message) {
    CoreProblems &p = v.problems;
    if (p.n == p.cap) {
        int cap = p.cap == 0 ? 16 : p.cap * 2;
        CoreProblem *nv = static_cast<CoreProblem *>(std::realloc(p.v, sizeof(CoreProblem) * cap));
        if (nv == nullptr) return;
        p.v = nv;
        p.cap = cap;
    }
    CoreProblem &q = p.v[p.n++];
    q.warning = 1;
    std::snprintf(q.path, sizeof q.path, "%s", path);
    std::snprintf(q.message, sizeof q.message, "%s", message);
}

static void addProblem(StageView &v, const char *path, const char *message) {
    CoreProblems &p = v.problems;
    if (p.n == p.cap) {
        int cap = p.cap == 0 ? 16 : p.cap * 2;
        CoreProblem *nv = static_cast<CoreProblem *>(std::realloc(p.v, sizeof(CoreProblem) * cap));
        if (nv == nullptr) return;
        p.v = nv;
        p.cap = cap;
    }
    CoreProblem &q = p.v[p.n++];
    q.warning = 0;
    std::snprintf(q.path, sizeof q.path, "%s", path);
    std::snprintf(q.message, sizeof q.message, "%s", message);
    v.errors++;
}

// What the core does not check: an exit has to lead somewhere ("stage" or "event"), or the game refuses the stage. `first` is the first slot to check (a patch checks only its added ones).
static void addExitTargetProblems(StageView &v, int first) {
    for (int i = first; i < v.stage.slots.n; i++) {
        const ExtJson &rest = v.stage.slots.v[i].rest;
        if (extJsonGet(&rest, "stage") != nullptr || extJsonGet(&rest, "event") != nullptr || extJsonGet(&rest, "arg") != nullptr) continue;
        char path[96];
        std::snprintf(path, sizeof path, "/slots/%d/stage", i);
        addProblem(v, path, tr("the exit has no target: set its \"stage\" (a stage number or \"<mod>:<name>\")"));
    }
}

// A patch is not validated as a whole stage (the original is the game's own data): only the items it adds are checked, for a unique id among every item of the stage and for exits that lead somewhere.
static void addPatchProblems(StageView &v) {
    const ItemKind kinds[] = {ItemKind::Actor, ItemKind::Slot, ItemKind::Event, ItemKind::Battle, ItemKind::Object};
    for (ItemKind k : kinds) {
        const CoreItemList *l = listOfMutable(v, k);
        for (int i = v.patchOriginal[static_cast<int>(k)]; i < l->n; i++) {
            char path[96];
            std::snprintf(path, sizeof path, "/%ss/%d/id", kindName(k), i);
            const char *id = l->v[i].id;
            if (id == nullptr || id[0] == '\0') addProblem(v, path, tr("an added item needs an id (its \"key\" in the patch file)"));
            else if (itemIdTaken(v, id, ItemRef{k, i})) addProblem(v, path, tr("another item of the stage has this id"));
        }
    }
    addExitTargetProblems(v, v.patchOriginal[static_cast<int>(ItemKind::Slot)]);
    if (v.stage.objects.n - v.patchOriginal[static_cast<int>(ItemKind::Object)] > 256) addProblem(v, "/objects/add", tr("the patch adds more than 256 objects; the game admits 256"));
    const CoreItemList &spots = v.stage.hiddenSpots; // a patch's hidden spots are all added ones (the game admits 64)
    if (spots.n > 64) addProblem(v, "/hiddenSpots/add", tr("the patch adds more than 64 kick trees; the game admits 64"));
    for (int i = 0; i < spots.n; i++) {
        const CoreItem &sp = spots.v[i];
        char path[96];
        std::snprintf(path, sizeof path, "/hiddenSpots/add/%d", i);
        if (!sp.hasX || !sp.hasY) addProblem(v, path, tr("a kick tree needs \"x\" and \"y\" (map pixels)"));
        else if (sp.x < 0 || sp.x > 32767 || sp.y < 1 || sp.y > 32767) addProblem(v, path, tr("x must be from 0 to 32767 and y from 1 to 32767"));
    }
}

// What the core cannot check: a stage whose objects draw frames of two or more original sheets gets ONE merged sheet the game builds when it loads the stage (ADR-021, shim/stage_art.c
// saMergeSheets). Its pictures must fit the 3 VRAM pages and the 16 palette rows the objects have; the pictures come from the player's data, so the only honest check is to build the
// sheet. The build is the game's own function, run here without keeping the result; it is repeated only when the pictures the objects draw change (a move or a rename draws the same).
// The count of the pictures themselves (254) is the core's check.
static void addObjectSheetProblems(StageView &v) {
    int sheets[CORE_OBJECT_SHEETS_MAX + 1];
    static std::string lastKey, lastError; // the last stage checked: its pictures and what the game said
    const int n = coreStageSheets(&v.stage, sheets, CORE_OBJECT_SHEETS_MAX + 1);
    if (n < 2 || n > CORE_OBJECT_SHEETS_MAX || coreStageObjectPictures(&v.stage) > CORE_OBJECT_PICTURES_MAX) return; // one sheet is the original's own; the core reports the counts
    std::string key = catalogue().dataDir;
    for (int i = 0; i < v.stage.objects.n; i++) {
        const CoreItem &it = v.stage.objects.v[i];
        char buf[160];
        std::snprintf(buf, sizeof buf, "|%d:%ld:%ld:%ld:%ld:%ld:%ld", coreObjectSheet(&v.stage, &it), static_cast<long>(extJsonGet(&it.rest, "frame") != nullptr ? extJsonGet(&it.rest, "frame")->num : -1),
                      static_cast<long>(extJsonGet(&it.rest, "cycle") != nullptr ? extJsonGet(&it.rest, "cycle")->num : 0), static_cast<long>(extJsonGet(&it.rest, "cycleFirst") != nullptr ? extJsonGet(&it.rest, "cycleFirst")->num : 0),
                      static_cast<long>(extJsonGet(&it.rest, "cycleLast") != nullptr ? extJsonGet(&it.rest, "cycleLast")->num : 0), static_cast<long>(extJsonGet(&it.rest, "anim") != nullptr ? extJsonGet(&it.rest, "anim")->num : 0));
        key += buf;
    }
    if (key != lastKey) {
        SaSheets merged;
        char err[400] = "";
        const int rc = saMergeSheets(catalogue().dataDir.c_str(), &v.stage, nullptr, &merged, nullptr, nullptr, err, sizeof err);
        saSheetsFree(&merged);
        lastKey = key;
        lastError = rc == 0 ? "" : err;
    }
    if (lastError.empty()) return;
    // the game's words, in the Studio's language when it is one of the limits
    std::string text = lastError;
    if (lastError.find("do not fit the") != std::string::npos) text = tr("the pictures the objects draw do not fit the 3 pages of video memory the objects have (64 x 256 halfwords each): use fewer or smaller pieces");
    else if (lastError.find("more than 16 palettes") != std::string::npos) text = tr("the 8-bit pictures the objects draw need more than 16 palettes of 256 colours (the game keeps 16 rows for the objects): use fewer different pieces");
    else if (lastError.find("no room left for the 4-bit palettes") != std::string::npos) text = tr("the 4-bit pictures the objects draw leave no room for their palettes in video memory: use fewer or smaller pieces");
    addProblem(v, "/objects", text.c_str());
}

void revalidateStage(StageView &v) {
    if (v.readOnly) return; // the game's own data: nothing to fix
    coreProblemsFree(&v.problems);
    v.problems = CoreProblems();
    v.errors = 0;
    if (v.patch) {
        addPatchProblems(v);
        return;
    }
    v.errors = coreStageValidate(&v.stage, &v.problems);
    addObjectSheetProblems(v);
    if (!v.floorError.empty()) addProblem(v, "/floorParts", v.floorError.c_str());
    if (!v.floorNote.empty()) addWarning(v, "/floorParts", v.floorNote.c_str());
    addExitTargetProblems(v, 0);
    std::vector<std::pair<std::string, std::string>> pieceWarnings;
    pieceRecordWarnings(v, pieceWarnings);
    for (const auto &w : pieceWarnings) addWarning(v, w.first.c_str(), w.second.c_str());
}

bool itemIsOriginal(const StageView &v, ItemRef r) {
    return v.patch && r.kind != ItemKind::None && r.index >= 0 && r.index < v.patchOriginal[static_cast<int>(r.kind)];
}

bool itemLocked(const StageView &v, ItemRef r) {
    if (v.readOnly) return true;
    if (!v.patch) return false;
    if (r.kind == ItemKind::None) return true;
    if (!itemIsOriginal(v, r)) return false;
    return !(r.kind == ItemKind::Actor || r.kind == ItemKind::Slot || r.kind == ItemKind::Object || r.kind == ItemKind::Battle); // a patch changes those by "index" (a battle zone by its area)
}

bool itemDeletable(const StageView &v, ItemRef r) {
    if (v.readOnly || r.kind == ItemKind::None) return false;
    return !v.patch || !itemIsOriginal(v, r);
}

bool battleZoneFixed(const StageView &v, ItemRef r) { return v.patch && r.kind == ItemKind::Battle && itemIsOriginal(v, r); }

bool nextBattleAreaOnMap(const StageView &v) {
    if (!v.patch || v.stage.battles.n >= 16) return false;
    int last = 0;
    for (int i = 0; i < v.stage.battles.n; i++) last = std::max(last, battleAreaNumber(v.stage.battles.v[i]));
    const PngImage *img = planeOf(v, LAYER_AREAS);
    if (img == nullptr) return false;
    for (int i = 0; i < img->w * img->h; i++)
        if (img->px[static_cast<size_t>(i)] == last + 1) return true; // the original's map has cells of the next number: the game would look it up in battles[]
    return false;
}

bool kindAddable(const StageView &v, ItemKind k) {
    if (!v.patch) return true;
    if (k == ItemKind::Battle) return nextBattleAreaOnMap(v); // only for a number the original's map already paints
    return k == ItemKind::Actor || k == ItemKind::Slot || k == ItemKind::Event || k == ItemKind::HiddenSpot || k == ItemKind::Object; // an object: a frame of the stage's own sheet, static, no collision
}

void uploadStageTextures(StageView &v) {
    for (int i = 0; i < LAYER_COUNT; i++) uploadLayer(v.stage, v.borrowedBackground, static_cast<LayerId>(i), v.layers[i]);
    v.texturesUploaded = true;
    v.framesDrawn = 0;
}

int planeValue(const StageView &v, LayerId layer, int x, int y) {
    const PngImage *img = planeOf(v.stage, layer);
    if (img == nullptr || x < 0 || y < 0 || x >= img->w || y >= img->h) return -1;
    return img->px[static_cast<size_t>(y) * img->w + x];
}

int itemCount(const StageView &v, ItemKind k) { return listOf(v.stage, k).n; }

bool isKickTreeObject(const CoreItem &item) {
    const ExtJson *k = extJsonGet(&item.rest, "kind");
    return k != nullptr && k->t == 1 && k->str != nullptr && std::strcmp(k->str, "hidden-spot") == 0;
}

bool isKickTreeRef(const StageView &v, ItemRef r) {
    if (r.kind == ItemKind::HiddenSpot) return true;
    const CoreItem *it = r.kind == ItemKind::Object ? itemOf(v, r) : nullptr;
    return it != nullptr && isKickTreeObject(*it);
}

int kickTreeCount(const StageView &v) {
    int n = v.stage.hiddenSpots.n;
    for (int i = 0; i < v.stage.objects.n; i++) n += isKickTreeObject(v.stage.objects.v[i]) ? 1 : 0;
    return n;
}

int plainObjectCount(const StageView &v) {
    int n = 0;
    for (int i = 0; i < v.stage.objects.n; i++) n += isKickTreeObject(v.stage.objects.v[i]) ? 0 : 1;
    return n;
}

const char *itemKindLabel(const StageView &v, ItemRef r) {
    if (r.kind == ItemKind::Slot) { // a slot is named for the kind of place it is (places.h)
        const CoreItem *it = itemOf(v, r);
        if (it != nullptr) return placeInfo(*it).label;
    }
    return isKickTreeRef(v, r) ? kindLabel(ItemKind::HiddenSpot) : kindLabel(r.kind);
}

const CoreItem *itemOf(const StageView &v, ItemRef r) {
    const CoreItemList &l = listOf(v.stage, r.kind);
    return r.index >= 0 && r.index < l.n ? &l.v[r.index] : nullptr;
}

CoreItem *itemOfMutable(StageView &v, ItemRef r) { return const_cast<CoreItem *>(itemOf(v, r)); }

bool slotRect(const StageView &v, int i, int *x0, int *y0, int *x1, int *y1) {
    if (i < 0 || i >= v.stage.slots.n) return false;
    const CoreItem &it = v.stage.slots.v[i];
    if (it.hasArea) {
        *x0 = it.area.x;
        *y0 = it.area.y;
        *x1 = it.area.x + it.area.w;
        *y1 = it.area.y + it.area.h;
        return true;
    }
    const PngImage &t = v.stage.triggers;
    if (t.px == nullptr) return false;
    if (v.slotBoxesFor != v.stage.slots.n || v.slotBoxesPlane != t.px) { // the cell of a trigger is direction << 5 | slot (core/stage.c), 0 is none
        v.slotBoxes.assign(static_cast<size_t>(v.stage.slots.n), BattleBox());
        for (int y = 0; y < t.h; y++)
            for (int x = 0; x < t.w; x++) {
                const unsigned c = t.px[static_cast<size_t>(y) * t.w + x];
                if (c == 0 || static_cast<int>(c & 0x1F) >= v.stage.slots.n) continue;
                BattleBox &b = v.slotBoxes[c & 0x1F];
                if (!b.valid) {
                    b.valid = true;
                    b.x0 = x; b.y0 = y; b.x1 = x + 1; b.y1 = y + 1;
                } else {
                    b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y);
                    b.x1 = std::max(b.x1, x + 1); b.y1 = std::max(b.y1, y + 1);
                }
            }
        v.slotBoxesFor = v.stage.slots.n;
        v.slotBoxesPlane = t.px;
    }
    const BattleBox &b = v.slotBoxes[static_cast<size_t>(i)];
    if (!b.valid) return false;
    *x0 = b.x0; *y0 = b.y0; *x1 = b.x1; *y1 = b.y1;
    return true;
}

bool itemCentre(const StageView &v, ItemRef r, float *x, float *y) {
    const CoreItem *it = itemOf(v, r);
    if (it == nullptr) return false;
    if (r.kind == ItemKind::Battle) {
        const BattleBox &b = v.battleBoxes[r.index];
        if (!b.valid) return false;
        *x = (b.x0 + b.x1) * 0.5f;
        *y = (b.y0 + b.y1) * 0.5f;
        return true;
    }
    if (r.kind == ItemKind::Slot) {
        int x0, y0, x1, y1;
        if (!slotRect(v, r.index, &x0, &y0, &x1, &y1)) return false; // a slot's x and y are where it leads, not a place here
        *x = (x0 + x1) * 0.5f;
        *y = (y0 + y1) * 0.5f;
        return true;
    }
    if (!it->hasX || !it->hasY) return false; // a slot's x and y are where it leads, not a place here
    *x = static_cast<float>(it->x);
    *y = static_cast<float>(it->y);
    return true;
}

// The export's own ids: "actor-3", "event-12" (the kind, a dash and the number in the list).
static bool isNumberedId(const CoreItem &it, const char *kind) {
    const size_t n = std::strlen(kind);
    if (it.id == nullptr || std::strncmp(it.id, kind, n) != 0 || it.id[n] != '-' || it.id[n + 1] == '\0') return false;
    for (const char *p = it.id + n + 1; *p != '\0'; p++)
        if (*p < '0' || *p > '9') return false;
    return true;
}

std::string itemName(const StageView &v, ItemRef r, bool withTalks) {
    const CoreItem *it = itemOf(v, r);
    if (it == nullptr) return "";
    if (r.kind == ItemKind::Actor && isNumberedId(*it, "actor")) {
        std::string name = actorCharacterName(*it, v.mod);
        if (name.empty() && withTalks) {
            const Behaviour b = behaviourOf(*it);
            const std::string words = b.talks.empty() ? std::string() : talkWordsOf(v, b.talks[0], 30);
            if (!words.empty()) name = "\"" + words + "\"";
        }
        return name;
    }
    if (r.kind == ItemKind::Event && withTalks && isNumberedId(*it, "event")) {
        const ExtJson *text = extJsonGet(&it->rest, "text");
        const ExtJson *file = text != nullptr ? extJsonGet(text, "file") : nullptr, *entry = text != nullptr ? extJsonGet(text, "entry") : nullptr;
        if (file != nullptr && file->t == 0 && entry != nullptr && entry->t == 0) {
            const std::string words = talkWords(gameTalkLine(static_cast<int>(file->num), static_cast<int>(entry->num)), 30);
            if (!words.empty()) return "\"" + words + "\"";
        }
    }
    if (r.kind == ItemKind::Object) { // a stage object whose picture is a catalogue piece's reads as that piece
        const ExtJson *sheet = extJsonGet(&it->rest, "sheet"), *frame = extJsonGet(&it->rest, "frame");
        if (sheet != nullptr && sheet->t == 0 && frame != nullptr && frame->t == 0) return pieceNameForObject(static_cast<int>(sheet->num), static_cast<int>(frame->num));
    }
    return "";
}

std::string itemTitle(const StageView &v, ItemRef r) {
    const CoreItem *it = itemOf(v, r);
    if (it == nullptr) return "";
    char buf[160];
    const std::string name = itemName(v, r);
    if (!name.empty()) return name + " (" + it->id + ")"; // the number stays as a hint
    if (r.kind == ItemKind::HiddenSpot) std::snprintf(buf, sizeof buf, "%s %d", kindLabel(r.kind), r.index + 1); // a spot has no id: its number in the list
    else if (it->id != nullptr) std::snprintf(buf, sizeof buf, "%s %s", itemKindLabel(v, r), it->id);
    else std::snprintf(buf, sizeof buf, tr("%s #%d (no id)"), itemKindLabel(v, r), r.index);
    return buf;
}

ItemRef itemFromPath(const char *path) {
    static const struct { const char *prefix; ItemKind kind; } lists[] = {
        {"/spawns/", ItemKind::Spawn}, {"/slots/", ItemKind::Slot},   {"/actors/", ItemKind::Actor},
        {"/events/", ItemKind::Event}, {"/battles/", ItemKind::Battle}, {"/objects/", ItemKind::Object}, {"/hiddenSpots/add/", ItemKind::HiddenSpot},
    };
    for (const auto &l : lists) {
        size_t n = std::strlen(l.prefix);
        if (std::strncmp(path, l.prefix, n) != 0 || path[n] < '0' || path[n] > '9') continue;
        ItemRef r;
        r.kind = l.kind;
        r.index = std::atoi(path + n);
        return r;
    }
    return ItemRef();
}

CoreItemList *listOfMutable(StageView &v, ItemKind k) { return const_cast<CoreItemList *>(&listOf(v.stage, k)); }

const PngImage *planeOf(const StageView &v, LayerId layer) { return planeOf(v.stage, layer); }

PngImage *planeMutable(StageView &v, LayerId layer) { return const_cast<PngImage *>(planeOf(v.stage, layer)); }

void stagePlaneChanged(StageView &v, LayerId layer, int x, int y, int w, int h, bool settled) {
    const PngImage *img = planeOf(v.stage, layer);
    if (img == nullptr) return;
    if (settled) {
        findPresent(*img, v.layers[layer]);
        if (layer == LAYER_AREAS) computeBattleBoxes(v);
    }
    if (!v.texturesUploaded) return;
    std::vector<Rgba> buf;
    for (const LayerTexture::Tile &t : v.layers[layer].tiles) { // only the tiles the rectangle touches
        int x0 = std::max(x, t.x), y0 = std::max(y, t.y), x1 = std::min(x + w, t.x + t.w), y1 = std::min(y + h, t.y + t.h);
        if (x1 <= x0 || y1 <= y0) continue;
        buf.resize(static_cast<size_t>(x1 - x0) * (y1 - y0));
        for (int yy = y0; yy < y1; yy++)
            for (int xx = x0; xx < x1; xx++)
                buf[static_cast<size_t>(yy - y0) * (x1 - x0) + (xx - x0)] = pixelColor(layer, *img, img->px[static_cast<size_t>(yy) * img->w + xx]);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x0 - t.x, y0 - t.y, x1 - x0, y1 - y0, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
    }
}

void stageFloor1Changed(StageView &v) {
    LayerTexture &l = v.layers[LAYER_FLOOR1];
    for (const LayerTexture::Tile &t : l.tiles) glDeleteTextures(1, &t.id);
    l.tiles.clear();
    l.present.clear();
    if (planeOf(v.stage, LAYER_FLOOR1) != nullptr && v.texturesUploaded) uploadLayer(v.stage, v.borrowedBackground, LAYER_FLOOR1, l);
}

void stageBattlesChanged(StageView &v) { computeBattleBoxes(v); }

bool itemIdTaken(const StageView &v, const char *id, ItemRef except) {
    const ItemKind kinds[] = {ItemKind::Spawn, ItemKind::Slot, ItemKind::Actor, ItemKind::Event, ItemKind::Battle, ItemKind::Object};
    for (ItemKind k : kinds) {
        const CoreItemList &l = listOf(v.stage, k);
        for (int i = 0; i < l.n; i++) {
            if (k == except.kind && i == except.index) continue;
            if (l.v[i].id != nullptr && std::strcmp(l.v[i].id, id) == 0) return true;
        }
    }
    return false;
}

std::string uniqueItemId(const StageView &v, const char *prefix, ItemKind kind) {
    for (int n = listOf(v.stage, kind).n + 1;; n++) {
        std::string id = std::string(prefix) + "-" + std::to_string(n);
        if (!itemIdTaken(v, id.c_str(), ItemRef())) return id;
    }
}
