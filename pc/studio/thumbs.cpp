// The thumbnail cache; see thumbs.h.
#include "thumbs.h"

#include <SDL_opengl.h>

#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

extern "C" {
#include "../core/png_read.h"
}

namespace {

std::map<std::string, Thumb> gCache;
int gBudget = 0, gPending = 0;
const int kPerFrame = 12; // pictures read in one frame: the list stays smooth while a screenful comes in

bool load(const std::string &path, Thumb &t) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string bytes = ss.str();
    PngImage img{};
    char why[64];
    if (pngReadIndexed(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), &img, why, sizeof why) != 0 &&
        pngReadPicture(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), &img, why, sizeof why) != 0)
        return false;
    std::vector<uint8_t> rgba(static_cast<size_t>(img.w) * img.h * 4);
    for (int i = 0; i < img.w * img.h; i++) {
        uint8_t *o = &rgba[static_cast<size_t>(i) * 4];
        if (img.px != nullptr) {
            int idx = img.px[i];
            o[0] = img.rgb[idx * 3];
            o[1] = img.rgb[idx * 3 + 1];
            o[2] = img.rgb[idx * 3 + 2];
            o[3] = idx < img.nAlpha ? img.alpha[idx] : 255;
        } else {
            o[0] = img.rgbPx[i * 3];
            o[1] = img.rgbPx[i * 3 + 1];
            o[2] = img.rgbPx[i * 3 + 2];
            o[3] = 255;
        }
    }
    t.w = img.w;
    t.h = img.h;
    glGenTextures(1, &t.tex);
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); // sprites stay crisp
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    pngImageFree(&img);
    return true;
}

} // namespace

void thumbsBeginFrame() {
    gBudget = kPerFrame;
    gPending = 0;
}

const Thumb *thumbGet(const std::string &path) {
    if (path.empty()) return nullptr;
    auto it = gCache.find(path);
    if (it != gCache.end()) return it->second.failed ? nullptr : &it->second;
    if (gBudget <= 0) {
        gPending++;
        return nullptr;
    }
    gBudget--;
    Thumb t;
    t.failed = !load(path, t);
    Thumb &slot = gCache[path] = t;
    return slot.failed ? nullptr : &slot;
}

int thumbsPending() { return gPending; }
int thumbsLoaded() { return static_cast<int>(gCache.size()); }

void thumbsFree() {
    for (auto &kv : gCache)
        if (kv.second.tex != 0) glDeleteTextures(1, &kv.second.tex);
    gCache.clear();
}
