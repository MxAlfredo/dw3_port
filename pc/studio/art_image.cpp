// The picture reducer; see art_image.h.
#include "art_image.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>

#include "i18n.h"

extern "C" {
#include "../core/png_write.h"
}

namespace {

struct Box {
    std::vector<std::pair<int, long>> colours; // 15-bit key, count
    long total = 0;
};

int chan(int key, int c) { return (key >> (5 * c)) & 31; } // 0 red, 1 green, 2 blue

void splitBox(Box &box, Box &other) {
    int lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
    for (const auto &c : box.colours)
        for (int k = 0; k < 3; k++) {
            lo[k] = std::min(lo[k], chan(c.first, k));
            hi[k] = std::max(hi[k], chan(c.first, k));
        }
    int axis = 0;
    for (int k = 1; k < 3; k++)
        if (hi[k] - lo[k] > hi[axis] - lo[axis]) axis = k;
    std::sort(box.colours.begin(), box.colours.end(), [axis](const auto &a, const auto &b) { return chan(a.first, axis) < chan(b.first, axis); });
    long run = 0;
    size_t cut = 1;
    for (size_t i = 0; i + 1 < box.colours.size(); i++) {
        run += box.colours[i].second;
        cut = i + 1;
        if (run * 2 >= box.total) break;
    }
    other.colours.assign(box.colours.begin() + static_cast<long>(cut), box.colours.end());
    box.colours.resize(cut);
    box.total = other.total = 0;
    for (const auto &c : box.colours) box.total += c.second;
    for (const auto &c : other.colours) other.total += c.second;
}

int key15(int r, int g, int b) { return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10); }
uint8_t expand5(int v) { return static_cast<uint8_t>((v << 3) | (v >> 2)); } // 5 bits to 8, which the game's >> 3 reads back unchanged

} // namespace

int artDistinctColours(const FaceSource &src) {
    std::set<int> seen;
    for (size_t i = 0; i + 3 < src.rgba.size(); i += 4)
        if (src.rgba[i + 3] >= 128) seen.insert(key15(src.rgba[i], src.rgba[i + 1], src.rgba[i + 2]));
    return static_cast<int>(seen.size());
}

bool artReduce(const FaceSource &src, const ArtTarget &t, ArtImage &out, std::string &why) {
    out = ArtImage();
    if (src.w < 1 || src.h < 1 || src.rgba.size() < static_cast<size_t>(src.w) * src.h * 4) {
        why = tr("The picture is empty.");
        return false;
    }
    if (t.w < 1 || t.h < 1 || t.maxColours < 2) {
        why = tr("The target size is empty.");
        return false;
    }
    const int tw = t.w, th = t.h;
    // the window of the source that is resized: the whole picture, or a centred cut with the target's proportions
    int cw = src.w, ch = src.h;
    if (t.crop) {
        if (static_cast<long>(src.w) * th > static_cast<long>(src.h) * tw) cw = std::max(1, static_cast<int>(static_cast<long>(src.h) * tw / th));
        else ch = std::max(1, static_cast<int>(static_cast<long>(src.w) * th / tw));
    }
    const int ox = (src.w - cw) / 2, oy = (src.h - ch) / 2;
    out.w = tw;
    out.h = th;
    out.srcW = src.w;
    out.srcH = src.h;
    out.cropped = cw != src.w || ch != src.h;
    out.resized = cw != tw || ch != th;
    // resize the window to tw x th: the average of the source pixels a target pixel covers (nearest when the picture is smaller)
    const size_t total = static_cast<size_t>(tw) * th;
    std::vector<int> r(total), g(total), b(total);
    std::vector<char> clear(total, 0);
    bool anyClear = t.reserveClear;
    out.resizedRgba.assign(total * 4, 0);
    for (int ty = 0; ty < th; ty++)
        for (int tx = 0; tx < tw; tx++) {
            const int x0 = tx * cw / tw, x1 = std::max(x0 + 1, (tx + 1) * cw / tw);
            const int y0 = ty * ch / th, y1 = std::max(y0 + 1, (ty + 1) * ch / th);
            long sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) {
                    const uint8_t *p = &src.rgba[(static_cast<size_t>(oy + y) * src.w + ox + x) * 4];
                    sr += p[0] * p[3];
                    sg += p[1] * p[3];
                    sb += p[2] * p[3];
                    sa += p[3];
                    cnt++;
                }
            const size_t at = static_cast<size_t>(ty) * tw + tx;
            if (sa * 2 < cnt * 255) { // mostly transparent
                clear[at] = 1;
                anyClear = true;
            } else {
                r[at] = static_cast<int>(sr / sa);
                g[at] = static_cast<int>(sg / sa);
                b[at] = static_cast<int>(sb / sa);
                out.resizedRgba[at * 4] = static_cast<uint8_t>(r[at]);
                out.resizedRgba[at * 4 + 1] = static_cast<uint8_t>(g[at]);
                out.resizedRgba[at * 4 + 2] = static_cast<uint8_t>(b[at]);
                out.resizedRgba[at * 4 + 3] = 255;
            }
        }
    // the colours the game keeps: 5 bits a channel
    std::map<int, long> hist;
    for (size_t i = 0; i < total; i++)
        if (!clear[i]) hist[key15(r[i], g[i], b[i])]++;
    out.sourceColors = static_cast<int>(hist.size());
    out.transparent = anyClear;
    const int budget = t.maxColours - (anyClear ? 1 : 0);
    std::vector<int> pal; // 15-bit keys, entry i (+1 when transparent)
    if (static_cast<int>(hist.size()) <= budget) {
        for (const auto &h : hist) pal.push_back(h.first);
    } else {
        std::vector<Box> boxes(1);
        for (const auto &h : hist) {
            boxes[0].colours.push_back({h.first, h.second});
            boxes[0].total += h.second;
        }
        while (static_cast<int>(boxes.size()) < budget) {
            size_t pick = boxes.size();
            long best = -1;
            for (size_t i = 0; i < boxes.size(); i++)
                if (boxes[i].colours.size() > 1 && boxes[i].total > best) {
                    best = boxes[i].total;
                    pick = i;
                }
            if (pick == boxes.size()) break;
            Box other;
            splitBox(boxes[pick], other);
            boxes.push_back(other);
        }
        for (const Box &bx : boxes) {
            double sr = 0, sg = 0, sb = 0;
            for (const auto &c : bx.colours) {
                sr += static_cast<double>(chan(c.first, 0)) * c.second;
                sg += static_cast<double>(chan(c.first, 1)) * c.second;
                sb += static_cast<double>(chan(c.first, 2)) * c.second;
            }
            const double n = static_cast<double>(bx.total);
            pal.push_back(static_cast<int>(sr / n + 0.5) | (static_cast<int>(sg / n + 0.5) << 5) | (static_cast<int>(sb / n + 0.5) << 10));
        }
    }
    const int first = anyClear ? 1 : 0;
    out.colors = static_cast<int>(pal.size()) + first;
    out.rgb.assign(static_cast<size_t>(out.colors) * 3, 0);
    for (size_t i = 0; i < pal.size(); i++) {
        out.rgb[(i + first) * 3] = expand5(chan(pal[i], 0));
        out.rgb[(i + first) * 3 + 1] = expand5(chan(pal[i], 1));
        out.rgb[(i + first) * 3 + 2] = expand5(chan(pal[i], 2));
    }
    out.px.assign(total, 0);
    for (size_t i = 0; i < total; i++) {
        if (clear[i]) continue;
        int best = 0;
        long bestD = -1;
        for (size_t p = 0; p < pal.size(); p++) {
            const long dr = r[i] - out.rgb[(p + first) * 3], dg = g[i] - out.rgb[(p + first) * 3 + 1], db = b[i] - out.rgb[(p + first) * 3 + 2];
            const long d = dr * dr + dg * dg + db * db;
            if (bestD < 0 || d < bestD) {
                bestD = d;
                best = static_cast<int>(p);
            }
        }
        out.px[i] = static_cast<uint8_t>(best + first);
    }
    return true;
}

bool artEncodePng(const ArtImage &f, int depth, std::vector<uint8_t> &png, std::string &why) {
    if (f.px.size() != static_cast<size_t>(f.w) * f.h || f.px.empty() || f.colors < 1 || f.colors > 256 || (depth == 4 && f.colors > 16) || (depth != 4 && depth != 8)) {
        why = tr("There is no reduced picture to save.");
        return false;
    }
    const uint8_t clear = 0;
    uint8_t *out = nullptr;
    size_t len = 0;
    if (pngWriteIndexed(f.px.data(), f.w, f.h, depth, f.rgb.data(), f.colors, f.transparent ? &clear : nullptr, f.transparent ? 1 : 0, &out, &len) != 0) {
        why = tr("out of memory");
        return false;
    }
    png.assign(out, out + len);
    std::free(out);
    return true;
}

std::vector<uint8_t> artRgba(const ArtImage &f) {
    std::vector<uint8_t> o(static_cast<size_t>(f.w) * f.h * 4, 0);
    for (size_t i = 0; i < f.px.size() && i * 4 + 3 < o.size(); i++) {
        const int idx = f.px[i];
        if (f.transparent && idx == 0) continue;
        o[i * 4] = f.rgb[static_cast<size_t>(idx) * 3];
        o[i * 4 + 1] = f.rgb[static_cast<size_t>(idx) * 3 + 1];
        o[i * 4 + 2] = f.rgb[static_cast<size_t>(idx) * 3 + 2];
        o[i * 4 + 3] = 255;
    }
    return o;
}
