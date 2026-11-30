// The texture brush's model; see texture_brush.h.
#include "texture_brush.h"
#include "material_library.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>

#include "edit_commands.h"
#include "art_import.h"
#include "i18n.h"
#include "pieces.h"

namespace {

const int kCell[] = {16, 32, 64, 128};

// The original backgrounds read so far (only their size is kept: the pixels are drawn by the palette).
std::map<int, std::pair<int, int>> gSizes;

bool sizeOf(int stage, int *w, int *h) {
    auto it = gSizes.find(stage);
    if (it == gSizes.end()) {
        PngImage im = {};
        std::pair<int, int> sz(0, 0);
        if (stageReadOriginalBackground(stage, im)) sz = {im.w, im.h};
        pngImageFree(&im);
        it = gSizes.emplace(stage, sz).first;
    }
    *w = it->second.first;
    *h = it->second.second;
    return *w > 0 && *h > 0;
}

struct Cover {
    int x, y, w, h;
};

bool inside(const Cover &a, const Cover &b) { return a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h; }

} // namespace

const std::vector<int> &textureCellSizes() {
    static const std::vector<int> sizes(std::begin(kCell), std::end(kCell));
    return sizes;
}

bool textureSourceAt(int stage, int px, int py, int cell, TextureSource &out) {
    int w, h;
    if (stage <= 0 || cell < 1 || !sizeOf(stage, &w, &h) || w < cell || h < cell) return false;
    const int cx = std::max(0, std::min(px / cell, w / cell - 1)), cy = std::max(0, std::min(py / cell, h / cell - 1));
    out.stage = stage;
    out.size = cell;
    out.fx = cx * cell;
    out.fy = cy * cell;
    return true;
}

bool textureSourceMaterial(const std::string &ref, TextureSource &out) {
    const size_t colon = ref.find(':');
    if (colon == std::string::npos) return false;
    const std::string modDir = artModDir(ref.substr(0, colon));
    if (modDir.empty()) return false;
    CoreMaterial m;
    if (coreMaterialReadAt(std::filesystem::path(modDir).parent_path().string().c_str(), ref.c_str(), &m) != 0 || m.size == 0) return false;
    out = TextureSource();
    out.material = ref;
    out.size = m.size;
    out.materialFloor = m.floor;
    return true;
}

int textureFloorOf(const TextureSource &src) {
    if (!src.material.empty()) return src.materialFloor;
    PngImage fl = {};
    if (!src.valid() || !stageReadOriginalFloor(src.stage, fl)) return -1;
    int count[256] = {0};
    for (int y = src.fy; y < src.fy + src.size && y < fl.h; y++)
        for (int x = src.fx; x < src.fx + src.size && x < fl.w; x++) count[fl.px[static_cast<size_t>(y) * fl.w + x]]++;
    pngImageFree(&fl);
    int best = -1, n = 0;
    for (int v = 0; v < 256; v++)
        if (count[v] > n) {
            n = count[v];
            best = v;
        }
    return best;
}

std::vector<BgPartSpec> textureParts(const TextureStroke &s, int mapW, int mapH) {
    std::vector<BgPartSpec> out;
    const int c = s.src.size;
    if (!s.src.valid() || c < 1 || mapW <= 0 || mapH <= 0) return out;
    std::set<std::pair<int, int>> full, edge; // (row, column): cells that fit whole, and the ones cut by the map's edge
    for (const auto &cell : s.cells) {
        const int cx = cell.first, cy = cell.second;
        if (cx < 0 || cy < 0 || cx * c >= mapW || cy * c >= mapH) continue;
        ((cx + 1) * c <= mapW && (cy + 1) * c <= mapH ? full : edge).insert({cy, cx});
    }
    std::set<std::pair<int, int>> used;
    for (const auto &rc : full) { // row by row: a run to the right, then as many rows below as repeat the same run
        if (used.count(rc)) continue;
        int n = 1;
        while (full.count({rc.first, rc.second + n}) && !used.count({rc.first, rc.second + n})) n++;
        int m = 1;
        for (;; m++) {
            bool rowOk = true;
            for (int k = 0; k < n && rowOk; k++) rowOk = full.count({rc.first + m, rc.second + k}) && !used.count({rc.first + m, rc.second + k});
            if (!rowOk) break;
        }
        for (int j = 0; j < m; j++)
            for (int k = 0; k < n; k++) used.insert({rc.first + j, rc.second + k});
        BgPartSpec p;
        p.stage = s.src.stage;
        p.material = s.src.material;
        p.fx = s.src.fx;
        p.fy = s.src.fy;
        p.fw = p.fh = c;
        p.tx = rc.second * c;
        p.ty = rc.first * c;
        p.rx = n;
        p.ry = m;
        out.push_back(p);
    }
    for (const auto &rc : edge) { // a cell the map's edge cuts: the part is as big as what fits
        BgPartSpec p;
        p.stage = s.src.stage;
        p.material = s.src.material;
        p.fx = s.src.fx;
        p.fy = s.src.fy;
        p.tx = rc.second * c;
        p.ty = rc.first * c;
        p.fw = std::min(c, mapW - p.tx);
        p.fh = std::min(c, mapH - p.ty);
        out.push_back(p);
    }
    return out;
}

std::unique_ptr<EditCommand> makeTextureStrokeCommand(const StageView &v, const TextureStroke &s, int floorValue, std::string &why) {
    if (v.readOnly || v.patch) {
        why = tr("The texture brush paints a mod stage: copy the original stage first (File > Copy as new stage...).");
        return nullptr;
    }
    const PngImage *floor = planeOf(v, LAYER_FLOOR);
    if (floor == nullptr || v.mapW <= 0) {
        why = tr("The stage has no floor to paint on.");
        return nullptr;
    }
    if (!s.src.valid()) {
        why = tr("Choose a texture in the palette first.");
        return nullptr;
    }
    const std::vector<BgPartSpec> added = textureParts(s, v.mapW, v.mapH);
    if (added.empty()) return nullptr; // the cursor is outside the map
    CoreBackgroundPart parts[CORE_PARTS_MAX];
    const int listed = coreStageBackgroundParts(&v.stage, parts, CORE_PARTS_MAX);
    std::vector<int> drop;
    if (listed <= CORE_PARTS_MAX) { // the entries that are now fully under the new picture (a malformed entry would shift the numbers: then nothing is dropped)
        const ExtJson *l = extJsonGet(&v.stage.other, "backgroundParts");
        if (l != nullptr && l->n == listed) {
            for (int i = 0; i < listed; i++) {
                if (parts[i].mask[0] != '\0') continue;
                const Cover old = {parts[i].tx, parts[i].ty, coreBackgroundPartWidth(&parts[i]), coreBackgroundPartHeight(&parts[i])};
                for (const BgPartSpec &a : added)
                    if (inside(old, Cover{a.tx, a.ty, a.fw * a.rx, a.fh * a.ry})) {
                        drop.push_back(i);
                        break;
                    }
            }
        }
    }
    if (listed - static_cast<int>(drop.size()) + static_cast<int>(added.size()) > CORE_PARTS_MAX) {
        why = tr("The stage would have more background parts than a stage takes (256): paint bigger areas at once (Shift+drag a rectangle) or a bigger cell.");
        return nullptr;
    }
    std::vector<BgPartSpec> placed = added;
    if (materialRefIsLibrary(s.src.material)) { // W16d: a library material goes into the stage's mod first, so the mod stays self-contained
        std::string ref;
        if (!materialPlaceInMod(v.mod, s.src.material, ref, why)) return nullptr;
        for (BgPartSpec &a : placed) a.material = ref;
    }
    const std::string label = tr("paint texture");
    std::vector<std::unique_ptr<EditCommand>> steps;
    std::unique_ptr<EditCommand> pc = makeBackgroundPartsCommand(v, drop, placed, label);
    if (pc == nullptr) {
        why = tr("The stage's background parts are not a list the Studio can add to.");
        return nullptr;
    }
    steps.push_back(std::move(pc));
    if (floorValue == kTextureFloorCopy && s.src.stage > 0) { // the exact cells of the original under each source square (floor and floor1), W10a
        PngImage ofl = {}, ofl1 = {};
        if (!stageReadOriginalFloor(s.src.stage, ofl)) {
            why = trf("The floor of stage %d is not in your exported game data, so the brush cannot copy its collision.", s.src.stage);
            return nullptr;
        }
        const bool has1 = stageReadOriginalFloor1(s.src.stage, ofl1);
        int x0 = v.mapW, y0 = v.mapH, x1 = 0, y1 = 0;
        for (const BgPartSpec &a : added) {
            x0 = std::min(x0, a.tx);
            y0 = std::min(y0, a.ty);
            x1 = std::max(x1, a.tx + a.fw * a.rx);
            y1 = std::max(y1, a.ty + a.fh * a.ry);
        }
        x1 = std::min(x1, floor->w);
        y1 = std::min(y1, floor->h);
        if (x1 > x0 && y1 > y0) {
            const int w = x1 - x0, h = y1 - y0;
            for (int plane = 0; plane < (has1 ? 2 : 1); plane++) {
                const LayerId layer = plane == 0 ? LAYER_FLOOR : LAYER_FLOOR1;
                const PngImage &src = plane == 0 ? ofl : ofl1;
                const PngImage *cur = planeOf(v, layer);
                std::vector<uint8_t> before(static_cast<size_t>(w) * h, 0);
                if (cur != nullptr)
                    for (int y = 0; y < h; y++) std::copy_n(&cur->px[static_cast<size_t>(y0 + y) * cur->w + x0], w, &before[static_cast<size_t>(y) * w]);
                std::vector<uint8_t> after = before;
                bool any = false;
                for (const BgPartSpec &a : added)
                    for (int y = a.ty; y < std::min(a.ty + a.fh * a.ry, y1); y++)
                        for (int x = a.tx; x < std::min(a.tx + a.fw * a.rx, x1); x++) {
                            const int sx = a.fx + (x - a.tx) % a.fw, sy = a.fy + (y - a.ty) % a.fh;
                            const uint8_t val = sx < src.w && sy < src.h ? src.px[static_cast<size_t>(sy) * src.w + sx] : 0;
                            after[static_cast<size_t>(y - y0) * w + (x - x0)] = val;
                            any = any || val != 0;
                        }
                if (after == before) continue;
                if (plane == 1 && cur == nullptr) {
                    if (!any) continue; // nothing on the second floor to copy and the stage has none
                    steps.push_back(makeAddFloor1Command(v, label));
                }
                steps.push_back(makePaintBufferCommand(layer, x0, y0, w, h, std::move(before), std::move(after), label));
            }
        }
        pngImageFree(&ofl);
        pngImageFree(&ofl1);
    } else if (floorValue >= 0) { // the floor under the cells, in one buffer over the box of the stroke
        int x0 = v.mapW, y0 = v.mapH, x1 = 0, y1 = 0;
        for (const BgPartSpec &a : added) {
            x0 = std::min(x0, a.tx);
            y0 = std::min(y0, a.ty);
            x1 = std::max(x1, a.tx + a.fw * a.rx);
            y1 = std::max(y1, a.ty + a.fh * a.ry);
        }
        x1 = std::min(x1, floor->w);
        y1 = std::min(y1, floor->h);
        if (x1 > x0 && y1 > y0) {
            const int w = x1 - x0, h = y1 - y0;
            std::vector<uint8_t> before(static_cast<size_t>(w) * h);
            for (int y = 0; y < h; y++) std::copy_n(&floor->px[static_cast<size_t>(y0 + y) * floor->w + x0], w, &before[static_cast<size_t>(y) * w]);
            std::vector<uint8_t> after = before;
            for (const BgPartSpec &a : added)
                for (int y = a.ty; y < std::min(a.ty + a.fh * a.ry, y1); y++)
                    for (int x = a.tx; x < std::min(a.tx + a.fw * a.rx, x1); x++) after[static_cast<size_t>(y - y0) * w + (x - x0)] = static_cast<uint8_t>(floorValue);
            if (after != before) steps.push_back(makePaintBufferCommand(LAYER_FLOOR, x0, y0, w, h, std::move(before), std::move(after), label));
        }
    }
    return makeCompoundCommand(std::move(steps), label);
}

// ---- the eraser ----------------------------------------------------------------------------------------------------------------------------

namespace {

bool overlaps(const PixelRect &a, int x, int y, int w, int h) { return a.x < x + w && x < a.x + a.w && a.y < y + h && y < a.y + a.h; }

// The sorted distinct cut lines inside (lo, hi) that the erased rectangles make on one axis, with lo and hi at the ends.
std::vector<int> cuts(int lo, int hi, const std::vector<PixelRect> &rects, bool horizontal) {
    std::set<int> s = {lo, hi};
    for (const PixelRect &r : rects) {
        const int a = horizontal ? r.x : r.y, b = a + (horizontal ? r.w : r.h);
        if (a > lo && a < hi) s.insert(a);
        if (b > lo && b < hi) s.insert(b);
    }
    return std::vector<int>(s.begin(), s.end());
}

bool covered(const std::vector<PixelRect> &rects, int x, int y) {
    for (const PixelRect &r : rects)
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return true;
    return false;
}

// What is left of one part after the erased rectangles: the untouched blocks of the repeat (as few repeat parts as possible), then the rectangles of each touched block that remain.
std::vector<BgPartSpec> splitPart(const CoreBackgroundPart &q, const std::vector<PixelRect> &rects) {
    std::vector<BgPartSpec> out;
    const int nx = std::max(q.rx, 1), ny = std::max(q.ry, 1);
    std::set<std::pair<int, int>> whole; // (row, column) of the blocks nothing touches
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            const int bx = q.tx + i * q.fw, by = q.ty + j * q.fh;
            bool hit = false;
            for (const PixelRect &r : rects) hit = hit || overlaps(r, bx, by, q.fw, q.fh);
            if (!hit) whole.insert({j, i});
        }
    std::set<std::pair<int, int>> used;
    for (const auto &rc : whole) { // the same rows-of-runs cut as a stroke's
        if (used.count(rc)) continue;
        int n = 1;
        while (whole.count({rc.first, rc.second + n}) && !used.count({rc.first, rc.second + n})) n++;
        int m = 1;
        for (;; m++) {
            bool rowOk = true;
            for (int k = 0; k < n && rowOk; k++) rowOk = whole.count({rc.first + m, rc.second + k}) && !used.count({rc.first + m, rc.second + k});
            if (!rowOk) break;
        }
        for (int j = 0; j < m; j++)
            for (int k = 0; k < n; k++) used.insert({rc.first + j, rc.second + k});
        BgPartSpec p;
        p.stage = q.stage;
        p.material = q.material;
        p.fx = q.fx;
        p.fy = q.fy;
        p.fw = q.fw;
        p.fh = q.fh;
        p.tx = q.tx + rc.second * q.fw;
        p.ty = q.ty + rc.first * q.fh;
        p.rx = n;
        p.ry = m;
        out.push_back(p);
    }
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            if (whole.count({j, i})) continue;
            const int bx = q.tx + i * q.fw, by = q.ty + j * q.fh;
            const std::vector<int> xs = cuts(bx, bx + q.fw, rects, true), ys = cuts(by, by + q.fh, rects, false);
            std::set<std::pair<int, int>> keep; // (row, column) of the cut cells that stay
            for (size_t b = 0; b + 1 < ys.size(); b++)
                for (size_t a = 0; a + 1 < xs.size(); a++)
                    if (!covered(rects, xs[a], ys[b])) keep.insert({static_cast<int>(b), static_cast<int>(a)});
            std::set<std::pair<int, int>> done;
            for (const auto &rc : keep) { // a run to the right, then the rows below that repeat it: a rectangle of the block, with the source of its own place
                if (done.count(rc)) continue;
                int n = 1;
                while (keep.count({rc.first, rc.second + n}) && !done.count({rc.first, rc.second + n})) n++;
                int m = 1;
                for (;; m++) {
                    bool rowOk = true;
                    for (int k = 0; k < n && rowOk; k++) rowOk = keep.count({rc.first + m, rc.second + k}) && !done.count({rc.first + m, rc.second + k});
                    if (!rowOk) break;
                }
                for (int jj = 0; jj < m; jj++)
                    for (int kk = 0; kk < n; kk++) done.insert({rc.first + jj, rc.second + kk});
                BgPartSpec p;
                p.stage = q.stage;
                p.material = q.material;
                p.tx = xs[static_cast<size_t>(rc.second)];
                p.ty = ys[static_cast<size_t>(rc.first)];
                p.fw = xs[static_cast<size_t>(rc.second + n)] - p.tx;
                p.fh = ys[static_cast<size_t>(rc.first + m)] - p.ty;
                p.fx = q.fx + (p.tx - bx);
                p.fy = q.fy + (p.ty - by);
                out.push_back(p);
            }
        }
    return out;
}

} // namespace

std::unique_ptr<EditCommand> makeTextureEraseRectsCommand(const StageView &v, const std::vector<PixelRect> &rects, std::string &why) {
    if (v.readOnly || v.patch) {
        why = tr("The texture brush paints a mod stage: copy the original stage first (File > Copy as new stage...).");
        return nullptr;
    }
    CoreBackgroundPart parts[CORE_PARTS_MAX];
    const int listed = coreStageBackgroundParts(&v.stage, parts, CORE_PARTS_MAX);
    const ExtJson *l = extJsonGet(&v.stage.other, "backgroundParts");
    if (listed > CORE_PARTS_MAX || l == nullptr || l->n != listed) return nullptr; // a malformed entry would shift the numbers: nothing is erased
    std::map<int, std::vector<BgPartSpec>> replace;
    int total = listed;
    for (int i = 0; i < listed; i++) {
        const CoreBackgroundPart &q = parts[i];
        if (q.mask[0] != '\0' || pieceOwnsPart(v, q)) continue;
        const int w = coreBackgroundPartWidth(&q), h = coreBackgroundPartHeight(&q);
        bool hit = false;
        for (const PixelRect &r : rects) hit = hit || overlaps(r, q.tx, q.ty, w, h);
        if (!hit) continue;
        std::vector<BgPartSpec> rest = splitPart(q, rects);
        total += static_cast<int>(rest.size()) - 1;
        replace[i] = std::move(rest);
    }
    if (replace.empty()) return nullptr; // nothing of the picture is under the stroke
    if (total > CORE_PARTS_MAX) {
        why = tr("Erasing there would cut the picture into more background parts than a stage takes (256): erase whole squares, or a bigger area at once.");
        return nullptr;
    }
    std::unique_ptr<EditCommand> c = makeBackgroundPartsSpliceCommand(v, replace, tr("erase texture"));
    if (c == nullptr) why = tr("The stage's background parts are not a list the Studio can change.");
    return c;
}

std::unique_ptr<EditCommand> makeTextureEraseCommand(const StageView &v, const std::vector<std::pair<int, int>> &cells, int cell, std::string &why) {
    std::set<std::pair<int, int>> once(cells.begin(), cells.end());
    std::vector<PixelRect> rects;
    for (const auto &c : once)
        if (c.first >= 0 && c.second >= 0) rects.push_back({c.first * cell, c.second * cell, cell, cell});
    return makeTextureEraseRectsCommand(v, rects, why);
}

bool textureSquareAt(const StageView &v, int mx, int my, PixelRect *block, int *partIndex) {
    CoreBackgroundPart parts[CORE_PARTS_MAX];
    const int n = std::min(coreStageBackgroundParts(&v.stage, parts, CORE_PARTS_MAX), static_cast<int>(CORE_PARTS_MAX));
    for (int i = n - 1; i >= 0; i--) { // the last part is drawn on top
        const CoreBackgroundPart &q = parts[i];
        if (mx < q.tx || my < q.ty || mx >= q.tx + coreBackgroundPartWidth(&q) || my >= q.ty + coreBackgroundPartHeight(&q)) continue;
        if (q.mask[0] != '\0' || pieceOwnsPart(v, q)) continue;
        const int bi = (mx - q.tx) / q.fw, bj = (my - q.ty) / q.fh;
        if (block != nullptr) *block = {q.tx + bi * q.fw, q.ty + bj * q.fh, q.fw, q.fh};
        if (partIndex != nullptr) *partIndex = i;
        return true;
    }
    return false;
}
