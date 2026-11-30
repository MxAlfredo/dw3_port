// The framebuffer as a PNG; see screenshot.h.
#include "screenshot.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" {
#include "../core/png_write.h"
}

bool saveFramebufferPng(const char *path, int width, int height) {
    if (width <= 0 || height <= 0) return false;
    size_t row = static_cast<size_t>(width) * 3;
    std::vector<uint8_t> bottomUp(row * height), topDown(row * height);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, bottomUp.data());
    for (int y = 0; y < height; y++) // OpenGL counts rows from the bottom, a PNG from the top
        std::copy(bottomUp.begin() + (height - 1 - y) * row, bottomUp.begin() + (height - y) * row, topDown.begin() + y * row);

    uint8_t *png = nullptr;
    size_t len = 0;
    if (pngWriteRgb(topDown.data(), width, height, &png, &len) != 0) return false;
    FILE *f = std::fopen(path, "wb");
    bool ok = f != nullptr && std::fwrite(png, 1, len, f) == len;
    if (f != nullptr && std::fclose(f) != 0) ok = false;
    std::free(png);
    return ok;
}
