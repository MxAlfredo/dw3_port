// The card face import; see card_face.h.
#include "card_face.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "i18n.h"

extern "C" {
#include "../core/png_read.h"
#include "../core/png_write.h"
}



bool cardFaceReadPng(const std::vector<uint8_t> &bytes, FaceSource &out, std::string &why) {
    PngImage img{};
    char w[96] = "";
    if (pngReadPicture(bytes.data(), bytes.size(), &img, w, sizeof w) != 0) {
        why = std::string(tr("This is not a PNG the Studio can read (8-bit colour, or a palette):")) + " " + w;
        return false;
    }
    if (img.w < 1 || img.h < 1 || img.w > 8192 || img.h > 8192) {
        pngImageFree(&img);
        why = tr("The picture is empty or larger than 8192 pixels.");
        return false;
    }
    out.w = img.w;
    out.h = img.h;
    out.rgba.assign(static_cast<size_t>(img.w) * img.h * 4, 255);
    for (int i = 0; i < img.w * img.h; i++) {
        uint8_t *o = &out.rgba[static_cast<size_t>(i) * 4];
        if (img.px != nullptr) {
            const int idx = img.px[i];
            o[0] = img.rgb[idx * 3];
            o[1] = img.rgb[idx * 3 + 1];
            o[2] = img.rgb[idx * 3 + 2];
            o[3] = idx < img.nAlpha ? img.alpha[idx] : 255;
        } else {
            o[0] = img.rgbPx[i * 3];
            o[1] = img.rgbPx[i * 3 + 1];
            o[2] = img.rgbPx[i * 3 + 2];
        }
    }
    pngImageFree(&img);
    return true;
}

bool cardFaceLoadFile(const std::string &path, FaceSource &out, std::string &why) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        why = trf("could not read %s", path.c_str());
        return false;
    }
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return cardFaceReadPng(bytes, out, why);
}

bool cardFaceReduce(const FaceSource &src, CardFace &out, std::string &why) {
    out = CardFace();
    ArtTarget t;
    t.w = t.h = kCardFaceSize;
    t.maxColours = kCardFaceColors;
    ArtImage img;
    if (!artReduce(src, t, img, why)) return false;
    out.px = img.px;
    out.rgb = img.rgb;
    out.transparent = img.transparent;
    out.colors = img.colors;
    out.sourceColors = img.sourceColors;
    out.srcW = img.srcW;
    out.srcH = img.srcH;
    out.cropped = img.cropped;
    out.resized = img.resized;
    return true;
}

static ArtImage asArt(const CardFace &f) {
    ArtImage a;
    a.w = a.h = kCardFaceSize;
    a.px = f.px;
    a.rgb = f.rgb;
    a.transparent = f.transparent;
    a.colors = f.colors;
    return a;
}

bool cardFaceEncodePng(const CardFace &f, std::vector<uint8_t> &png, std::string &why) {
    if (f.colors > kCardFaceColors) {
        why = tr("There is no reduced picture to save.");
        return false;
    }
    return artEncodePng(asArt(f), 8, png, why);
}

std::vector<uint8_t> cardFaceRgba(const CardFace &f) { return artRgba(asArt(f)); }

unsigned cardFaceTexture(unsigned tex, const uint8_t *rgba, int w, int h) {
    if (tex == 0) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return tex;
}

void cardFaceFreeTexture(unsigned &tex) {
    if (tex != 0) glDeleteTextures(1, &tex);
    tex = 0;
}
