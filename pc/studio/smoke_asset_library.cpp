// The headless proof of the asset library recognised from the originals; see smoke_asset_library.h.
#include "smoke_asset_library.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "asset_grid.h"
#include "edit_commands.h"
#include "pieces.h"
#include "pieces_found.h"
#include "stage_browser.h"
#include "stage_view.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::vector<uint8_t> floorBytes(const StageView &v) {
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    if (f == nullptr) return {};
    return std::vector<uint8_t>(f->px, f->px + static_cast<size_t>(f->w) * f->h);
}

int numberMember(const CoreItem &it, const char *key, int def) {
    const ExtJson *m = extJsonGet(&it.rest, key);
    return m != nullptr && m->t == 0 ? static_cast<int>(m->num) : def;
}

} // namespace

bool runAssetLibraryTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView &v = *pv;
    if (v.readOnly || v.patch) return fail(err, "--studio-test-asset-library needs a mod stage (run it on a scratch copy of training-field:lower)");

    // ---- browse: every exported stage ----
    AssetFilter all;
    all.cat = AssetCat::Objects;
    all.objectStage = 0;
    const std::vector<AssetCell> cells = assetCells(all);
    std::set<int> stages;
    for (const AssetCell &c : cells) {
        stages.insert(c.stage);
        if (c.group.empty()) return fail(err, "a cell of the browse-all grid has no place name");
    }
    if (stages.size() < 200 || cells.size() < 3000) return fail(err, "browse-all shows " + std::to_string(cells.size()) + " frames of " + std::to_string(stages.size()) + " stages (expected the 294 exported stages)");
    AssetFilter one = all;
    one.objectStage = 330;
    const size_t of330 = assetCells(one).size();
    one.objectStage = 0;
    one.search = "s330";
    const size_t found = assetCells(one).size();
    if (found < of330 || found >= cells.size()) return fail(err, "searching \"s330\" gave " + std::to_string(found) + " cells (stage 330 alone has " + std::to_string(of330) + ")");
    std::printf("studio: asset library: browse-all %zu object frames of %zu stages, grouped by place; search \"s330\" keeps %zu (stage 330 alone %zu)\n", cells.size(), stages.size(), found, of330);

    // ---- footprints: measured once per variant, from the export ----
    int withFoot = 0, sorted = 0, probed = 0;
    long long cellsTotal = 0;
    const ObjectVariant *pick = nullptr;
    for (int s : {330, 331, 375, 345}) {
        for (const ObjectVariant &o : objectVariants(s)) {
            const ObjectFootprint &fp = objectFootprint(o);
            probed++;
            if (!fp.ok) return fail(err, "the footprint of frame " + std::to_string(o.frame) + " of stage " + std::to_string(s) + " could not be measured");
            if (s == 330 && o.frame == 0) std::printf("studio: asset library: the tower (stage 330, frame 0): sort offset %d, footprint %d cells in %zu row runs\n", o.sortOff, fp.cells, fp.runs.size());
            if (fp.cells > 0) {
                withFoot++;
                cellsTotal += fp.cells;
            }
            if (o.hasSortY) sorted++;
            if (pick == nullptr && fp.cells > 0 && o.hasSortY && s != 0) pick = &o;
        }
    }
    if (withFoot == 0 || pick == nullptr) return fail(err, "no object of stages 330/331/375/345 has a footprint and a sort line");
    std::printf("studio: asset library: %d variants probed (stages 330, 331, 375, 345): %d with a footprint (%lld closed cells), %d with a sort offset\n", probed, withFoot, cellsTotal, sorted);

    { // every variant of every stage: how many have a collision base (the numbers map-rules.md quotes)
        int n = 0, foot = 0, missing = 0;
        for (int s : objectStagesWithData())
            for (const ObjectVariant &o : objectVariants(s)) {
                const ObjectFootprint &fp = objectFootprint(o);
                n++;
                if (!fp.ok) missing++;
                else if (fp.cells > 0) foot++;
            }
        std::printf("studio: asset library: all %d variants measured: %d with a footprint, %d without, %d not measurable\n", n, foot, n - foot - missing, missing);
    }

    // ---- place one of ANOTHER stage's sheet on the mod stage ----
    const ObjectVariant o = *pick;
    const ObjectFootprint fp = objectFootprint(o);
    const std::vector<uint8_t> f0 = floorBytes(v);
    const int depth0 = v.history.undoDepth(), objects0 = v.stage.objects.n;
    const int mx = v.mapW / 2, my = v.mapH / 2;
    std::string why;
    if (!assetDrop(v, [&] { AssetCell c; c.cat = AssetCat::Objects; c.stage = o.stage; for (size_t i = 0; i < objectVariants(o.stage).size(); i++) if (&objectVariants(o.stage)[i] == pick) c.index = static_cast<int>(i); return c; }(), mx, my, why))
        return fail(err, "dropping frame " + std::to_string(o.frame) + " of stage " + std::to_string(o.stage) + ": " + why);
    if (v.history.undoDepth() != depth0 + 1 || v.stage.objects.n != objects0 + 1) return fail(err, "the placement was not ONE edit that adds one object");
    const CoreItem &it = v.stage.objects.v[v.stage.objects.n - 1];
    if (numberMember(it, "sheet", -1) != o.stage || numberMember(it, "frame", -1) != o.frame) return fail(err, "the placed object lost its sheet reference");
    if (numberMember(it, "sortY", 0) != it.y + o.sortOff) return fail(err, "the placed object lost its sort offset");
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    int mismatches = 0;
    long long checked = 0;
    for (const auto &r : fp.runs)
        for (int x = r[1]; x < r[2]; x++) {
            const int wx = it.x + x, wy = it.y + r[0];
            checked++;
            if (wx < 0 || wy < 0 || wx >= f->w || wy >= f->h || f->px[static_cast<size_t>(wy) * f->w + wx] != 0) mismatches++;
        }
    if (mismatches != 0 || checked != fp.cells) return fail(err, "the placed footprint has " + std::to_string(mismatches) + " cells that are not closed (of " + std::to_string(checked) + ")");
    const std::vector<uint8_t> f1 = floorBytes(v);
    long long changed = 0;
    for (size_t i = 0; i < f0.size(); i++) changed += f0[i] != f1[i];
    std::printf("studio: asset library: placed frame %d of stage %d (sheet, sortY y+%d) as one edit: %lld footprint cells checked against the source floor, %d mismatches; %lld floor cells changed\n", o.frame, o.stage, o.sortOff, checked, mismatches, changed);
    v.history.undo(v);
    if (floorBytes(v) != f0 || v.stage.objects.n != objects0) return fail(err, "undo did not give back the floor and the objects");
    v.history.redo(v);
    if (floorBytes(v) != f1) return fail(err, "redo did not stamp the footprint again");
    std::string rm;
    if (!pieceRemoveSelected(v, rm)) {
        // the record is not selected after a drop: select it by its place and remove it
        if (!pieceSelectAt(v, it.x, it.y, ItemRef()) || !pieceRemoveSelected(v, rm)) return fail(err, "Remove did not find the placed object's record: " + rm);
    }
    if (floorBytes(v) != f0 || v.stage.objects.n != objects0) return fail(err, "Remove did not give back the floor and the object byte for byte");
    v.history.undo(v);
    v.history.undo(v);
    if (floorBytes(v) != f0) return fail(err, "the history did not return to the start");
    std::printf("studio: asset library: undo, redo and Remove give the floor back byte for byte\n");
    // ---- slice B: "Found in the game" ----
    {
        const std::vector<PieceDef> &fp = piecesFound();
        int ladders = 0, drops = 0, withSlots = 0;
        std::set<std::string> ids;
        for (const PieceDef &p : fp) {
            (p.category == "ladders" ? ladders : drops)++;
            withSlots += p.slots.empty() ? 0 : 1;
            if (!ids.insert(p.id).second || !p.floorFromArt || !p.hasArt || p.builtin) return fail(err, "the found piece " + p.id + " is duplicated or not a floorFromArt piece");
        }
        if (ladders < 100 || drops < 20 || withSlots != static_cast<int>(fp.size())) return fail(err, "found in the game: " + std::to_string(ladders) + " ladders, " + std::to_string(drops) + " drops, " + std::to_string(withSlots) + " with slots");
        AssetFilter ff;
        ff.cat = AssetCat::Pieces;
        ff.group = 5;
        const size_t shown = assetCells(ff).size();
        ff.search = "ladder";
        const size_t narrowed = assetCells(ff).size();
        if (shown != fp.size() || narrowed == 0 || narrowed > shown) return fail(err, "the Found in the game grid shows " + std::to_string(shown) + " cells, search gives " + std::to_string(narrowed));
        std::printf("studio: asset library: found in the game: %zu candidates (%d ladders, %d drops), all with their slots; grid %zu cells, search \"ladder\" keeps %zu\n", fp.size(), ladders, drops, shown, narrowed);
        for (const char *kind : {"ladders", "drops"}) {
            const PieceDef *pick2 = nullptr;
            for (const PieceDef &p : fp) {
                std::string w;
                std::unique_ptr<EditCommand> probe = makePlacePieceCommand(v, p, v.mapW / 2, v.mapH / 2, w);
                if (p.category == kind && probe != nullptr) { pick2 = &p; break; }
            }
            if (pick2 == nullptr) return fail(err, std::string("no found piece of ") + kind + " fits the stage");
            PieceDef use;
            if (!pieceResolveFloor(*pick2, use, why)) return fail(err, why);
            const std::vector<uint8_t> g0 = floorBytes(v);
            const int slots0 = v.stage.slots.n, d0 = v.history.undoDepth();
            AssetCell cell;
            cell.cat = AssetCat::Pieces;
            cell.found = true;
            for (size_t i = 0; i < fp.size(); i++)
                if (&fp[i] == pick2) cell.index = static_cast<int>(i);
            if (!assetDrop(v, cell, mx, my, why)) return fail(err, "dropping " + pick2->id + ": " + why);
            if (v.history.undoDepth() != d0 + 1 || v.stage.slots.n != slots0 + static_cast<int>(pick2->slots.size())) return fail(err, pick2->id + ": not ONE edit or its slots did not come");
            // the copied floor equals the source floor under the art
            PngImage src = {};
            if (!stageReadOriginalFloor(pick2->artStage, src)) return fail(err, "no source floor");
            const PRect b = pieceBounds(*pick2);
            int bad = 0;
            long long cellsChecked = 0;
            const PngImage *fl = planeOf(v, LAYER_FLOOR);
            // the piece's origin on the map: where the record says
            const std::vector<PieceRecord> recs = pieceRecords(v);
            if (recs.empty()) return fail(err, "no piece record after the drop");
            const PieceRecord &rec = recs.back();
            for (int y = 0; y < pick2->art.h; y++)
                for (int x = 0; x < pick2->art.w; x++) {
                    const int sx = pick2->art.x + x, sy = pick2->art.y + y, dx = rec.x + b.x + x, dy = rec.y + b.y + y;
                    if (sx >= src.w || sy >= src.h || dx < 0 || dy < 0 || dx >= fl->w || dy >= fl->h) continue;
                    cellsChecked++;
                    bad += src.px[static_cast<size_t>(sy) * src.w + sx] != fl->px[static_cast<size_t>(dy) * fl->w + dx];
                }
            pngImageFree(&src);
            if (bad != 0) return fail(err, pick2->id + ": " + std::to_string(bad) + " floor cells differ from the original");
            std::printf("studio: asset library: placed %s \"%s\" (%zu slots came): %lld floor cells equal the original, %d mismatches\n", kind, pick2->name.c_str(), pick2->slots.size(), cellsChecked, bad);
            const std::vector<uint8_t> g1 = floorBytes(v);
            v.history.undo(v);
            if (floorBytes(v) != g0 || v.stage.slots.n != slots0) return fail(err, pick2->id + ": undo did not restore");
            v.history.redo(v);
            std::string rm2;
            if (!pieceSelectAt(v, rec.x + b.x + b.w / 2, rec.y + b.y + b.h / 2, ItemRef()) || !pieceRemoveSelected(v, rm2)) return fail(err, pick2->id + ": Remove failed: " + rm2);
            if (floorBytes(v) != g0 || v.stage.slots.n != slots0) return fail(err, pick2->id + ": Remove did not give the floor and slots back byte for byte");
            v.history.undo(v);
            v.history.undo(v);
            if (floorBytes(v) != g0) return fail(err, "history did not return to the start");
            (void)g1;
        }
        std::printf("studio: asset library: found pieces: undo and Remove give the floor and slots back byte for byte\n");
    }
    return true;
}
