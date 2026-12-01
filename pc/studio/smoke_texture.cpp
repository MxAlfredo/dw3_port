// The headless proof of the texture brush; see smoke_texture.h.
#include "smoke_texture.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "edit_commands.h"
#include "smoke_edit.h"
#include "texture_brush.h"

namespace {

struct Snap {
    std::vector<CoreBackgroundPart> parts;
    int partCount = 0;
    std::vector<uint8_t> floor, picture;
    int errors = 0;
};

Snap snap(const StageView &v) {
    Snap s;
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    s.partCount = static_cast<int>(parts.size());
    s.parts = parts;
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    if (f != nullptr) s.floor.assign(f->px, f->px + static_cast<size_t>(f->w) * f->h);
    if (v.borrowedBackground.rgbPx != nullptr) s.picture.assign(v.borrowedBackground.rgbPx, v.borrowedBackground.rgbPx + static_cast<size_t>(v.borrowedBackground.w) * v.borrowedBackground.h * 3);
    s.errors = v.errors;
    return s;
}

bool same(const Snap &a, const Snap &b) {
    return a.partCount == b.partCount && a.parts.size() == b.parts.size() && (a.parts.empty() || std::memcmp(a.parts.data(), b.parts.data(), a.parts.size() * sizeof(CoreBackgroundPart)) == 0) &&
           a.floor == b.floor && a.picture == b.picture;
}

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string firstError(const StageView &v) {
    for (int i = 0; i < v.problems.n; i++)
        if (!v.problems.v[i].warning) return std::string(v.problems.v[i].path) + ": " + v.problems.v[i].message;
    return "";
}

int floorAt(const StageView &v, int x, int y) { return planeValue(v, LAYER_FLOOR, x, y); }

// The first cell (of `size` px) of stage `stage` whose floor is most of `value`; false when there is none.
bool findCell(int stage, int size, int value, TextureSource &out) {
    PngImage bg = {};
    if (!stageReadOriginalBackground(stage, bg)) return false;
    const int w = bg.w, h = bg.h;
    pngImageFree(&bg);
    for (int y = 0; y + size <= h; y += size)
        for (int x = 0; x + size <= w; x += size) {
            TextureSource s;
            if (textureSourceAt(stage, x, y, size, s) && textureFloorOf(s) == value) {
                out = s;
                return true;
            }
        }
    return false;
}

} // namespace

bool runTextureTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-texture-brush needs a mod stage (run it on a scratch copy of training-field:lower)");
    const int C = 32;
    PngImage probe = {};
    if (!stageReadOriginalBackground(330, probe)) {
        std::printf("studio: texture brush skipped: stage 330 is not exported in this data folder (run with DW3_DATA=1)\n");
        return true;
    }
    const int srcW = probe.w;
    pngImageFree(&probe);

    // ---- the source and the floor it has in the original ----
    TextureSource closedSrc, flatSrc;
    if (!findCell(330, C, 0, closedSrc) || !findCell(330, C, 1, flatSrc)) return fail(err, "stage 330 has no 32 px cell of closed floor or of flat floor");
    TextureSource clamped;
    if (!textureSourceAt(330, srcW + 500, 10, C, clamped) || clamped.fx + C > srcW || clamped.fx % C != 0) return fail(err, "a point outside the picture does not pick the last cell");
    if (textureFloorOf(closedSrc) != 0 || textureFloorOf(flatSrc) != 1) return fail(err, "the floor of a source cell is not the value most of the original has");
    std::printf("studio: texture brush source: s330 cell %d,%d (floor 0, closed) and %d,%d (floor 1, flat), a point past the edge picks the last cell %d\n", closedSrc.fx, closedSrc.fy, flatSrc.fx, flatSrc.fy, clamped.fx);

    // ---- a stroke: a block of 3 x 2 cells and a stray cell ----
    PngImage bg330 = {};
    stageReadOriginalBackground(330, bg330);
    const Snap start = snap(*v);
    const int depth0 = v->history.undoDepth();
    const int fv = textureFloorOf(closedSrc);
    TextureStroke st;
    st.src = closedSrc;
    for (int cy = 3; cy <= 4; cy++)
        for (int cx = 2; cx <= 4; cx++) st.cells.emplace_back(cx, cy);
    st.cells.emplace_back(8, 8);
    st.cells.emplace_back(3, 3); // twice: a duplicate is the same cell
    const std::vector<BgPartSpec> specs = textureParts(st, v->mapW, v->mapH);
    if (specs.size() != 2) return fail(err, "7 cells (a 3 x 2 block and a stray one) are " + std::to_string(specs.size()) + " parts, expected 2");
    std::string why;
    std::unique_ptr<EditCommand> cmd = makeTextureStrokeCommand(*v, st, fv, why);
    if (cmd == nullptr) return fail(err, "the stroke gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    if (v->history.undoDepth() != depth0 + 1) return fail(err, "a stroke is not ONE undo step");
    const Snap painted = snap(*v);
    if (painted.partCount != start.partCount + 2) return fail(err, "the stroke did not add exactly two backgroundParts");
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v->stage);
    static_cast<int>(parts.size());
    const CoreBackgroundPart &blk = parts[painted.partCount - 2], &one = parts[painted.partCount - 1];
    if (blk.stage != 330 || blk.fx != closedSrc.fx || blk.fy != closedSrc.fy || blk.fw != C || blk.fh != C || blk.tx != 2 * C || blk.ty != 3 * C || blk.rx != 3 || blk.ry != 2)
        return fail(err, "the block is not [fx,fy,32,32] -> (64,96) repeat [3,2]");
    if (one.tx != 8 * C || one.ty != 8 * C || one.rx != 1 || one.ry != 1) return fail(err, "the stray cell is not at (256,256)");
    // the floor: every pixel of the six cells and the stray one has the original's value; nothing else changed
    for (int y = 0; y < v->mapH; y++)
        for (int x = 0; x < v->mapW; x++) {
            const bool in = (x >= 2 * C && x < 5 * C && y >= 3 * C && y < 5 * C) || (x >= 8 * C && x < 9 * C && y >= 8 * C && y < 9 * C);
            const int want = in ? fv : start.floor[static_cast<size_t>(y) * v->mapW + x];
            if (floorAt(*v, x, y) != want) return fail(err, "the floor at " + std::to_string(x) + "," + std::to_string(y) + " is " + std::to_string(floorAt(*v, x, y)) + ", expected " + std::to_string(want));
        }
    // the picture the map shows: each of the six cells is the source cell, pixel for pixel
    const PngImage &pic = v->borrowedBackground;
    if (pic.rgbPx == nullptr || pic.w != v->mapW) return fail(err, "the map has no composed picture after the stroke");
    for (int cy = 3; cy <= 4; cy++)
        for (int cx = 2; cx <= 4; cx++)
            for (int y = 0; y < C; y++)
                for (int x = 0; x < C; x++)
                    if (std::memcmp(&pic.rgbPx[(static_cast<size_t>(cy * C + y) * pic.w + cx * C + x) * 3], &bg330.rgbPx[(static_cast<size_t>(closedSrc.fy + y) * bg330.w + closedSrc.fx + x) * 3], 3) != 0)
                        return fail(err, "the picture of cell " + std::to_string(cx) + "," + std::to_string(cy) + " is not the original's square");
    if (v->errors != start.errors) return fail(err, "the stroke made the stage invalid: " + firstError(*v));
    std::printf("studio: texture brush stroke: 7 cells -> 2 parts ([%d,%d,32,32] -> (64,96) repeat [3,2], and (256,256)), floor %d under all 7, picture = the original's square, %d errors\n", closedSrc.fx, closedSrc.fy, fv,
                v->errors);

    v->history.undo(*v);
    if (!same(snap(*v), start)) return fail(err, "one undo did not take the whole stroke away (parts, floor, picture)");
    v->history.redo(*v);
    if (!same(snap(*v), painted)) return fail(err, "redo did not bring the whole stroke back");
    std::printf("studio: texture brush undo equals the start (parts, floor, picture); redo puts the stroke back\n");

    if (!smokeSaveView(*v, err) || !smokeReopen(pv, err)) return false;
    v = pv.get();
    if (!same(snap(*v), painted) || v->errors != start.errors) return fail(err, "the stroke is not the same after a save and reopen: " + firstError(*v));
    std::printf("studio: texture brush saved and reopened: the parts (with their repeat), the floor and the picture are there, %d errors\n", v->errors);

    // ---- painting over: a part fully under a new one goes ----
    {
        TextureStroke over;
        over.src = flatSrc;
        for (int cy = 2; cy <= 5; cy++)
            for (int cx = 1; cx <= 5; cx++) over.cells.emplace_back(cx, cy);
        const Snap before = snap(*v);
        std::unique_ptr<EditCommand> c = makeTextureStrokeCommand(*v, over, textureFloorOf(flatSrc), why);
        if (c == nullptr) return fail(err, "the stroke over the first one gave no command: " + why);
        v->history.run(*v, std::move(c));
        const Snap after = snap(*v);
        if (after.partCount != before.partCount) return fail(err, "painting a rectangle over a block did not take the block's part away (" + std::to_string(before.partCount) + " -> " + std::to_string(after.partCount) + ")");
        if (floorAt(*v, 3 * C, 3 * C) != 1) return fail(err, "the floor under the new texture is not flat");
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "undo of the stroke over did not bring the block back");
        std::printf("studio: texture brush over the same place: the part under the new one goes (%d parts stay %d), undo brings it back\n", before.partCount, after.partCount);
    }

    // ---- paint floor too off, and the edge of the map ----
    {
        const Snap before = snap(*v);
        TextureStroke s2;
        s2.src = flatSrc;
        s2.cells.emplace_back(12, 12);
        std::unique_ptr<EditCommand> c = makeTextureStrokeCommand(*v, s2, -1, why);
        if (c == nullptr) return fail(err, "a stroke with the floor off gave no command: " + why);
        v->history.run(*v, std::move(c));
        if (snap(*v).floor != before.floor || snap(*v).partCount != before.partCount + 1) return fail(err, "with 'paint floor too' off the floor changed or the part is missing");
        v->history.undo(*v);
        { // the edge of a map that is not a multiple of the cell: the model cuts the cell to fit (the training-field map is a multiple of every size)
            TextureStroke s3;
            s3.src = flatSrc;
            s3.cells = {{31, 2}, {31, 3}, {0, 23}};
            const std::vector<BgPartSpec> sp = textureParts(s3, 1000, 760);
            if (sp.size() != 3 || sp[0].fw != 8 || sp[0].fh != 32 || sp[0].tx != 992 || sp[0].rx != 1 || sp[1].ty != 96 || sp[2].fh != 24 || sp[2].fw != 32 || sp[2].ty != 736)
                return fail(err, "the cells at the edge of a 1000 x 760 map are not cut to fit");
            std::printf("studio: texture brush floor off keeps the floor; at the edge of a 1000 x 760 map a 32 px cell is cut to 8 x 32 and 32 x 24\n");
        }
        if (!same(snap(*v), before)) return fail(err, "the stage is not back at its state after those strokes");
    }

    // ---- a stage takes as many parts as it likes: 600 separate cells are 600 parts, in one undo step ----
    {
        TextureStroke many;
        textureSourceAt(330, flatSrc.fx, flatSrc.fy, 16, many.src);
        for (int i = 0; i < 600; i++) many.cells.emplace_back((i % 32) * 2, (i / 32) * 2); // 16 px cells, one in every two: no two touch (1024 x 768 map)
        const Snap before = snap(*v);
        std::unique_ptr<EditCommand> c = makeTextureStrokeCommand(*v, many, -1, why);
        if (c == nullptr) return fail(err, "600 separate cells were refused: " + why);
        v->history.run(*v, std::move(c));
        const Snap after = snap(*v);
        if (after.partCount < before.partCount + 600) return fail(err, "600 separate cells did not add 600 parts (" + std::to_string(before.partCount) + " -> " + std::to_string(after.partCount) + ")");
        if (v->errors != before.errors) return fail(err, "600 parts made the stage invalid: " + firstError(*v));
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "undo of the 600 parts did not bring the stage back");
        std::printf("studio: texture brush takes %d parts in one stroke (a stage has no limit), undo brings the stage back\n", after.partCount - before.partCount);
    }
    pngImageFree(&bg330);
    // ---- W10a: a square of an original brings its EXACT floor.png and floor1.png cells ----
    {
        long long checked = 0, checked1 = 0;
        int tried = 0;
        for (int stage : {330, 375}) {
            PngImage ofl = {}, ofl1 = {};
            if (!stageReadOriginalFloor(stage, ofl)) continue;
            const bool has1 = stageReadOriginalFloor1(stage, ofl1);
            TextureSource pick; // the first square whose floor is not one value (a slope, a lip...), and with something on the second floor when the stage has one
            bool found = false;
            for (int y = 0; y + C <= ofl.h && !found; y += C)
                for (int x = 0; x + C <= ofl.w && !found; x += C) {
                    int lo = 255, hi = 0, on1 = 0;
                    for (int yy = 0; yy < C; yy++)
                        for (int xx = 0; xx < C; xx++) {
                            const int c0 = ofl.px[static_cast<size_t>(y + yy) * ofl.w + x + xx];
                            lo = std::min(lo, c0);
                            hi = std::max(hi, c0);
                            if (has1 && ofl1.px[static_cast<size_t>(y + yy) * ofl1.w + x + xx] != 0) on1++;
                        }
                    if (hi != lo && (!has1 || on1 > 0) && textureSourceAt(stage, x, y, C, pick)) found = true;
                }
            if (!found) {
                pngImageFree(&ofl);
                pngImageFree(&ofl1);
                continue;
            }
            const std::vector<uint8_t> f0 = v->stage.floor.px != nullptr ? std::vector<uint8_t>(v->stage.floor.px, v->stage.floor.px + static_cast<size_t>(v->mapW) * v->mapH) : std::vector<uint8_t>();
            const bool had1 = planeOf(*v, LAYER_FLOOR1) != nullptr;
            const Snap before = snap(*v);
            TextureStroke ts;
            ts.src = pick;
            for (int cy = 6; cy <= 7; cy++)
                for (int cx = 6; cx <= 8; cx++) ts.cells.emplace_back(cx, cy);
            ts.cells.emplace_back(12, 3);
            std::unique_ptr<EditCommand> c = makeTextureStrokeCommand(*v, ts, kTextureFloorCopy, why);
            if (c == nullptr) return fail(err, "the copy stroke of stage " + std::to_string(stage) + " gave no command: " + why);
            const int d = v->history.undoDepth();
            v->history.run(*v, std::move(c));
            if (v->history.undoDepth() != d + 1) return fail(err, "the copy stroke is not ONE undo step");
            const PngImage *nf = planeOf(*v, LAYER_FLOOR), *nf1 = planeOf(*v, LAYER_FLOOR1);
            long long bad = 0;
            for (const auto &cell : ts.cells)
                for (int yy = 0; yy < C; yy++)
                    for (int xx = 0; xx < C; xx++) {
                        const int mx = cell.first * C + xx, my = cell.second * C + yy;
                        if (mx >= v->mapW || my >= v->mapH) continue;
                        const size_t si = static_cast<size_t>(pick.fy + yy) * ofl.w + pick.fx + xx;
                        checked++;
                        if (nf->px[static_cast<size_t>(my) * nf->w + mx] != ofl.px[si]) bad++;
                        if (has1 && nf1 != nullptr) {
                            checked1++;
                            if (nf1->px[static_cast<size_t>(my) * nf1->w + mx] != ofl1.px[si]) bad++;
                        }
                    }
            if (bad != 0) return fail(err, "the copy stroke of stage " + std::to_string(stage) + " left " + std::to_string(bad) + " cells that differ from the export");
            if (has1 && nf1 == nullptr) return fail(err, "stage " + std::to_string(stage) + " has a second floor but the stroke did not bring it");
            v->history.undo(*v);
            const std::vector<uint8_t> f1b = v->stage.floor.px != nullptr ? std::vector<uint8_t>(v->stage.floor.px, v->stage.floor.px + static_cast<size_t>(v->mapW) * v->mapH) : std::vector<uint8_t>();
            if (!same(snap(*v), before) || f1b != f0 || (planeOf(*v, LAYER_FLOOR1) != nullptr) != had1) return fail(err, "undo of the copy stroke did not give the floor back byte for byte");
            pngImageFree(&ofl);
            pngImageFree(&ofl1);
            tried++;
        }
        if (tried < 1) return fail(err, "no original square with a mixed floor was found: the exact-copy proof did not run");
        std::printf("studio: texture brush exact floor: %d original stage(s), %lld floor cells and %lld floor1 cells equal the export under the source squares, 0 mismatches; undo gives the floor back byte for byte\n", tried, checked, checked1);
    }

    std::printf("studio: texture brush script ok\n");
    return true;
}
