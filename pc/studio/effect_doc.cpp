// The 2D effect document; see effect_doc.h.
#include "effect_doc.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "art_image.h"
#include "card_face.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
}

namespace fs = std::filesystem;

bool EffectDoc::create(const std::string &mod, const std::string &name, std::string &why) {
    closePreview();
    open_ = false;
    const std::string modDir = recordModDir(mod);
    if (modDir.empty()) {
        why = "no such mod";
        return false;
    }
    if (!extValidKey(name.c_str())) {
        why = "the name is 1 to 48 characters of a-z, 0-9, - and _";
        return false;
    }
    std::error_code ec;
    const std::string dir = modDir + "/effects/" + name;
    if (fs::exists(dir + "/effect.json", ec)) {
        why = "the mod already has an effect with that name";
        return false;
    }
    fs::create_directories(dir + "/frames", ec);
    if (ec) {
        why = "the folder " + dir + " cannot be made";
        return false;
    }
    mod_ = mod;
    name_ = name;
    dir_ = dir;
    spec_ = SfxmSpec();
    spec_.replaces = -1;
    undo_.clear();
    redo_.clear();
    open_ = true;
    dirty_ = true;
    changed();
    return true;
}

bool EffectDoc::open(const std::string &mod, const std::string &name, std::string &why) {
    closePreview();
    open_ = false;
    const std::string modDir = recordModDir(mod);
    const std::string dir = modDir + "/effects/" + name;
    const std::string text = recordReadFile(dir + "/effect.json");
    if (modDir.empty() || text.empty()) {
        why = dir + "/effect.json cannot be read";
        return false;
    }
    char w[240] = "";
    if (sfxmSpecParse(reinterpret_cast<const unsigned char *>(text.data()), text.size(), &spec_, w, sizeof w) != 0) {
        why = w;
        return false;
    }
    mod_ = mod;
    name_ = name;
    dir_ = dir;
    undo_.clear();
    redo_.clear();
    open_ = true;
    dirty_ = false;
    changed();
    return true;
}

void EffectDoc::changed() { revision_++; }

void EffectDoc::push() {
    undo_.push_back(spec_);
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    dirty_ = true;
}

bool EffectDoc::addFrame(const std::string &src, int ticks, std::string &why, std::string *note) {
    if (!open_) {
        why = "no effect is open";
        return false;
    }
    if (spec_.nframes >= SFXM_MAX_FRAMES) {
        why = "an effect has at most " + std::to_string(SFXM_MAX_FRAMES) + " frames";
        return false;
    }
    FaceSource face;
    if (!cardFaceLoadFile(src, face, why)) return false;
    if (face.w > SFXM_PAGE || face.h > SFXM_PAGE - 4) {
        why = "the picture is " + std::to_string(face.w) + "x" + std::to_string(face.h) + ": a frame is at most " + std::to_string(SFXM_PAGE) + "x" + std::to_string(SFXM_PAGE - 4);
        return false;
    }
    const int distinct = artDistinctColours(face);
    ArtTarget target;
    target.w = face.w;
    target.h = face.h;
    target.maxColours = SFXM_COLOURS + 1; // colour 0 is the transparent one
    target.crop = false;
    target.reserveClear = true;
    ArtImage img;
    if (!artReduce(face, target, img, why)) return false;
    std::vector<uint8_t> png;
    if (!artEncodePng(img, 4, png, why)) return false;
    // frames/f<NNN>.png: the first number not taken
    std::error_code ec;
    fs::create_directories(dir_ + "/frames", ec);
    int n = spec_.nframes;
    std::string rel;
    do {
        char b[40];
        std::snprintf(b, sizeof b, "frames/f%03d.png", n++);
        rel = b;
    } while (fs::exists(dir_ + "/" + rel, ec));
    if (!recordWriteWholeFile(dir_ + "/" + rel, std::string(png.begin(), png.end()), why)) return false;
    push();
    SfxmFrame &f = spec_.frames[spec_.nframes++];
    std::memset(&f, 0, sizeof f);
    std::snprintf(f.image, sizeof f.image, "%s", rel.c_str());
    f.ticks = std::max(1, std::min(600, ticks));
    f.scaleX = f.scaleY = 100;
    f.blend = -1;
    changed();
    if (note != nullptr) *note = distinct > SFXM_COLOURS ? "reduced from " + std::to_string(distinct) + " colours to " + std::to_string(SFXM_COLOURS) : std::string();
    return true;
}

void EffectDoc::removeFrame(int i) {
    if (!open_ || i < 0 || i >= spec_.nframes) return;
    push();
    for (int k = i; k + 1 < spec_.nframes; k++) spec_.frames[k] = spec_.frames[k + 1];
    spec_.nframes--;
    changed();
}

void EffectDoc::moveFrame(int i, int delta) {
    const int to = i + delta;
    if (!open_ || i < 0 || i >= spec_.nframes || to < 0 || to >= spec_.nframes || delta == 0) return;
    push();
    std::swap(spec_.frames[i], spec_.frames[to]);
    changed();
}

void EffectDoc::setTicks(int i, int ticks) {
    ticks = std::max(1, std::min(600, ticks));
    if (!open_ || i < 0 || i >= spec_.nframes || spec_.frames[i].ticks == ticks) return;
    push();
    spec_.frames[i].ticks = ticks;
    changed();
}

void EffectDoc::setOffset(int i, int x, int y) {
    x = std::max(-32768, std::min(32767, x));
    y = std::max(-32768, std::min(32767, y));
    if (!open_ || i < 0 || i >= spec_.nframes || (spec_.frames[i].offX == x && spec_.frames[i].offY == y)) return;
    push();
    spec_.frames[i].offX = x;
    spec_.frames[i].offY = y;
    changed();
}

void EffectDoc::setScale(int i, int sx, int sy) {
    sx = std::max(1, std::min(800, sx));
    sy = std::max(1, std::min(800, sy));
    if (!open_ || i < 0 || i >= spec_.nframes || (spec_.frames[i].scaleX == sx && spec_.frames[i].scaleY == sy)) return;
    push();
    spec_.frames[i].scaleX = sx;
    spec_.frames[i].scaleY = sy;
    changed();
}

void EffectDoc::setBlend(int i, int blend) {
    blend = std::max(-1, std::min(3, blend));
    if (!open_ || i < 0 || i >= spec_.nframes || spec_.frames[i].blend == blend) return;
    push();
    spec_.frames[i].blend = blend;
    changed();
}

void EffectDoc::setReplaces(int id) {
    id = id < 0 ? -1 : std::min(id, 32767);
    if (!open_ || spec_.replaces == id) return;
    push();
    spec_.replaces = id;
    changed();
}

void EffectDoc::undo() {
    if (undo_.empty()) return;
    redo_.push_back(spec_);
    spec_ = undo_.back();
    undo_.pop_back();
    dirty_ = true;
    changed();
}

void EffectDoc::redo() {
    if (redo_.empty()) return;
    undo_.push_back(spec_);
    spec_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    changed();
}

bool EffectDoc::build(SfxmBuilt &out, std::string &why) const {
    char w[300] = "";
    if (spec_.nframes < 1) {
        why = "the effect has no frame yet: add pictures";
        return false;
    }
    if (sfxmBuildFolder(dir_.c_str(), &spec_, &out, w, sizeof w) != 0) {
        why = w;
        return false;
    }
    return true;
}

void EffectDoc::closePreview() {
    sfxClose(preview_);
    preview_ = nullptr;
    previewRev_ = 0;
}

SfxFx *EffectDoc::preview(std::string &why) {
    if (!open_) return nullptr;
    if (previewRev_ != revision_) {
        sfxClose(preview_);
        preview_ = nullptr;
        previewRev_ = revision_;
        previewWhy_.clear();
        SfxmBuilt b;
        if (build(b, previewWhy_)) {
            char w[300] = "";
            if (sfxmOpenBuilt(&b, &preview_, w, sizeof w) != 0) previewWhy_ = w;
            sfxmBuiltFree(&b);
        }
    }
    why = previewWhy_;
    return preview_;
}

bool EffectDoc::save(std::string &why) {
    SfxmBuilt b;
    if (!open_ || !build(b, why)) return false;
    sfxmBuiltFree(&b);
    char *json = nullptr;
    size_t len = 0;
    if (sfxmSpecToJson(&spec_, &json, &len) != 0) {
        why = "out of memory";
        return false;
    }
    while (len > 0 && json[len - 1] == '\n') len--;
    const bool ok = recordWriteWholeFile(dir_ + "/effect.json", std::string(json, len), why);
    std::free(json);
    if (!ok) return false;
    dirty_ = false;
    sfxmLoad(); // the registry reads the folder: a new effect gets its id
    return true;
}

int EffectDoc::runtimeId() const {
    if (!open_) return -1;
    if (spec_.replaces >= 0) return sfxmFind(spec_.replaces) != nullptr ? spec_.replaces : -1;
    return sfxmIdOfName(fullName().c_str());
}
