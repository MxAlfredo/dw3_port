// The headless proof of the pixel selection and the capture; see smoke_piece_capture.h.
#include "smoke_piece_capture.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>

#include "asset_grid.h"
#include "i18n.h"
#include "edit_commands.h"
#include "pieces.h"
#include "pieces_select.h"
#include "pieces_select_ui.h"
#include "pieces_ui.h"
#include "places.h"
#include "smoke_edit.h"
#include "stage_browser.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

struct Snap {
    std::vector<uint8_t> floor, background;
    int slots = 0, objects = 0, spots = 0, actors = 0, parts = 0;
};

Snap snap(const StageView &v) {
    Snap s;
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    if (f != nullptr) s.floor.assign(f->px, f->px + static_cast<size_t>(f->w) * f->h);
    if (v.borrowedBackground.rgbPx != nullptr) s.background.assign(v.borrowedBackground.rgbPx, v.borrowedBackground.rgbPx + static_cast<size_t>(v.mapW) * v.mapH * 3);
    else if (v.stage.background.px != nullptr) { // the stage's own picture, through its palette (what the map shows while no part is placed)
        const PngImage &b = v.stage.background;
        s.background.resize(static_cast<size_t>(b.w) * b.h * 3);
        for (size_t i = 0; i < static_cast<size_t>(b.w) * b.h; i++) std::memcpy(&s.background[i * 3], &b.rgb[(b.px[i] < b.nPal ? b.px[i] : 0) * 3], 3);
    }
    s.slots = v.stage.slots.n;
    s.objects = v.stage.objects.n;
    s.spots = v.stage.hiddenSpots.n;
    s.actors = v.stage.actors.n;
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    s.parts = static_cast<int>(parts.size());
    return s;
}

bool same(const Snap &a, const Snap &b) { return a.floor == b.floor && a.background == b.background && a.slots == b.slots && a.objects == b.objects && a.spots == b.spots && a.actors == b.actors && a.parts == b.parts; }

int numberMember(const CoreItem &it, const char *key, int def) {
    const ExtJson *j = extJsonGet(&it.rest, key);
    return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : def;
}

// The floor a piece's rectangle stamps give over its art box (-1 where nothing stamps).
std::vector<int> stampedFloor(const PieceDef &p) {
    std::vector<int> out(static_cast<size_t>(p.art.w) * p.art.h, -1);
    for (const PieceStamp &s : p.floor)
        for (int y = s.r.y; y < s.r.y + s.r.h; y++)
            for (int x = s.r.x; x < s.r.x + s.r.w; x++)
                if (x >= 0 && y >= 0 && x < p.art.w && y < p.art.h) out[static_cast<size_t>(y) * p.art.w + x] = s.value;
    return out;
}

} // namespace

bool runPieceCaptureTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-piece-capture needs a mod stage (run it on a scratch copy of training-field:lower)");
    const char *user = std::getenv("DW3_USER_DIR");
    if (user == nullptr || user[0] != '/') return fail(err, "--studio-test-piece-capture needs DW3_USER_DIR set to a scratch folder: saving a piece writes the user's piece file");
    const std::string folder = originalStageFolder("s330");
    if (folder.empty()) {
        std::printf("studio: piece capture skipped: stage 330 is not exported in this data folder\n");
        return true;
    }
    // ---- W15f: the dock offers "New piece..." where pieces show, and the empty Mine says how to make one ----
    for (Mode m : {Mode::Objects})
        if (!assetsOffersNewPiece(m)) return fail(err, std::string("the Assets dock has no \"New piece...\" in the ") + modeName(m) + " mode");
    for (Mode m : {Mode::Terrain, Mode::Events, Mode::Story, Mode::Test}) // W17: pieces belong to Objects only
        if (assetsOffersNewPiece(m)) return fail(err, std::string("the Assets dock offers \"New piece...\" in the ") + modeName(m) + " mode, where no pieces show");
    {
        AssetFilter mine;
        mine.cat = AssetCat::Pieces;
        mine.group = 4;
        if (!assetCells(mine).empty() || !assetsShowsMineEmptyState(mine)) return fail(err, "an empty Mine does not show its empty state (a fresh DW3_USER_DIR has no pieces)");
        mine.group = 0;
        if (assetsShowsMineEmptyState(mine)) return fail(err, "the All chip shows the empty state of Mine");
        std::printf("studio: piece capture: \"New piece...\" is offered in Objects only; an empty Mine shows its empty state\n");
    }
    std::string e2, why;
    std::unique_ptr<StageView> orig = openOriginalStageView("s330", folder, e2);
    if (orig == nullptr) return fail(err, "cannot open the original stage 330: " + e2);
    PngImage bg = {};
    if (!stageReadOriginalBackground(330, bg) || bg.rgbPx == nullptr) return fail(err, "the background of stage 330 cannot be read");

    // ---- the selection: a region of the arena, cut with a lasso, grown with the wand and the brush, trimmed by a subtract ----
    const int RX = 690, RY = 170, RW = 290, RH = 250;
    SelPixels img;
    img.w = RW;
    img.h = RH;
    img.rgb.resize(static_cast<size_t>(RW) * RH * 3);
    for (int y = 0; y < RH; y++)
        std::memcpy(&img.rgb[static_cast<size_t>(y) * RW * 3], &bg.rgbPx[(static_cast<size_t>(RY + y) * bg.w + RX) * 3], static_cast<size_t>(RW) * 3);
    PixelSelection sel;
    sel.reset(RW, RH);
    if (sel.count() != 0) return fail(err, "a new selection is not empty");
    sel.polygon({{28, 52}, {76, 48}, {78, 6}, {146, 6}, {146, 34}, {206, 42}, {268, 48}, {276, 106}, {279, 206}, {268, 220}, {206, 232}, {166, 242}, {60, 168}, {46, 131}, {28, 110}}, SelMode::Replace);
    const size_t lasso = sel.count();
    if (lasso < 5000) return fail(err, "the lasso selected only " + std::to_string(lasso) + " pixels");
    sel.dab(150, 120, 6, false); // the brush erases a dab
    if (sel.at(150, 120) || sel.count() >= lasso) return fail(err, "the erasing brush did not take pixels out");
    sel.dab(150, 120, 6, true);
    if (sel.count() != lasso) return fail(err, "the adding brush did not put them back");
    sel.wand(img, 150, 120, 10, true, SelMode::Subtract); // the wand finds the colour under the cursor and takes it out
    const size_t afterWand = sel.count();
    if (afterWand >= lasso) return fail(err, "the magic wand (subtract) took nothing out");
    if (!sel.undo() || sel.count() != lasso) return fail(err, "undo inside the editor did not bring the selection back");
    if (!sel.redo() || sel.count() != afterWand) return fail(err, "redo inside the editor failed");
    PixelSelection a = sel;
    a.wand(img, 150, 120, 10, false, SelMode::Replace); // not contiguous: every pixel of that colour in the region
    PixelSelection b = sel;
    b.wand(img, 150, 120, 10, true, SelMode::Replace);
    if (a.count() < b.count() || b.count() == 0) return fail(err, "the non-contiguous wand selected fewer pixels than the contiguous one");
    sel.invert();
    sel.invert();
    if (sel.count() != afterWand) return fail(err, "invert twice is not the same selection");
    std::printf("studio: piece capture selection: lasso %zu px, wand took %zu out (non-contiguous colour match %zu vs %zu connected), brush erase/add, undo/redo/invert ok\n", lasso, lasso - afterWand, a.count(), b.count());

    // ---- W15h: the wand limited to an area (rectangle, lasso) or to the current selection ----
    {
        PixelSelection base;
        base.reset(RW, RH);
        base.wand(img, 150, 120, 60, true, SelMode::Replace);
        PRect full;
        if (!base.bounds(full) || full.w < 70 || full.h < 50) return fail(err, "limit proof: the colour under (150,120) is too small to test (" + std::to_string(full.w) + "x" + std::to_string(full.h) + ")");
        const int lx0 = 120, ly0 = 100, lx1 = 180, ly1 = 140;
        const std::vector<uint8_t> box = base.rectShape(lx0, ly0, lx1, ly1);
        auto allInside = [&](const PixelSelection &s, const std::vector<uint8_t> &lim) {
            for (int y = 0; y < RH; y++)
                for (int x = 0; x < RW; x++)
                    if (s.at(x, y) && !lim[static_cast<size_t>(y) * RW + x]) return false;
            return true;
        };
        PixelSelection ra;
        ra.reset(RW, RH);
        ra.wand(img, 150, 120, 60, true, SelMode::Replace, &box);
        if (ra.count() == 0 || ra.count() >= base.count() || !allInside(ra, box)) return fail(err, "limit proof: a wand click limited to a rectangle must select only pixels inside it though the colour continues outside");
        PixelSelection rg;
        rg.reset(RW, RH);
        rg.wand(img, 150, 120, 60, false, SelMode::Replace, &box);
        if (rg.count() == 0 || !allInside(rg, box)) return fail(err, "limit proof: the non-contiguous wand left the rectangle");
        const std::vector<uint8_t> tri = base.polygonShape({{100, 90}, {200, 90}, {150, 150}});
        PixelSelection rl;
        rl.reset(RW, RH);
        rl.wand(img, 150, 100, 60, true, SelMode::Replace, &tri);
        if (rl.count() == 0 || rl.count() >= base.count() || !allInside(rl, tri)) return fail(err, "limit proof: a wand click limited to a lasso must select only pixels inside it");
        PixelSelection out;
        out.reset(RW, RH);
        out.wand(img, 150, 120, 60, true, SelMode::Replace, &box);
        out.wand(img, 20, 20, 60, true, SelMode::Replace, &box); // the click is outside the limit: nothing changes
        if (out.count() != ra.count()) return fail(err, "limit proof: a click outside the limit must change nothing");
        // Current selection + Subtract: carve only inside what is selected now
        PixelSelection cur = base;
        const size_t before = cur.count();
        const PixelSelection roi = [&] { PixelSelection r; r.reset(RW, RH); r.rect(lx0, ly0, lx1, ly1, SelMode::Replace); return r; }();
        cur.wand(img, 150, 120, 60, true, SelMode::Subtract, &roi.bits());
        for (int y = 0; y < RH; y++)
            for (int x = 0; x < RW; x++)
                if (base.at(x, y) && !roi.at(x, y) && !cur.at(x, y)) return fail(err, "limit proof: Subtract limited to the selection removed a pixel outside it");
        if (cur.count() >= before || cur.count() + ra.count() != before) return fail(err, "limit proof: Subtract limited to the selection removed the wrong amount");
        const size_t removed = before - cur.count();
        if (!cur.undo() || cur.count() != before) return fail(err, "limit proof: undo of a limited wand is not one step");
        // Add inside a rough box grows only inside it
        PixelSelection grow;
        grow.reset(RW, RH);
        grow.wand(img, 150, 120, 60, true, SelMode::Add, &box);
        if (grow.count() != ra.count()) return fail(err, "limit proof: Add limited to a box differs from Replace");
        std::printf("studio: piece capture wand limit: rectangle %zu of %zu px, lasso %zu px, subtract inside the selection %zu, non-contiguous inside %zu, undo ok\n", ra.count(), base.count(), rl.count(),
                    removed, rg.count());
    }

    // ---- the capture ----
    PieceDef def;
    CaptureSummary sum;
    if (!pieceCapture(*orig, RX, RY, sel, "Arena cut", "buildings", CaptureKinds(), def, sum, why)) return fail(err, "capture failed: " + why);
    PRect box;
    sel.bounds(box);
    if (def.artStage != 330 || def.art.x != RX + box.x || def.art.y != RY + box.y || def.art.w != box.w || def.art.h != box.h) return fail(err, "the art rectangle is not the selection's bounds");
    if (!def.hasMask() || def.maskRows.empty()) return fail(err, "the piece has no mask rows");
    const std::vector<uint8_t> px = pieceMaskPixels(def);
    for (int y = 0; y < box.h; y++)
        for (int x = 0; x < box.w; x++)
            if ((px[static_cast<size_t>(y) * box.w + x] != 0) != sel.at(box.x + x, box.y + y)) return fail(err, "the mask is not the selection at " + std::to_string(x) + "," + std::to_string(y));
    const std::vector<int> stamped = stampedFloor(def);
    long cells = 0;
    for (int y = 0; y < box.h; y++)
        for (int x = 0; x < box.w; x++) {
            const int got = stamped[static_cast<size_t>(y) * box.w + x];
            const bool on = sel.at(box.x + x, box.y + y);
            const int want = on ? planeValue(*orig, LAYER_FLOOR, def.art.x + x, def.art.y + y) : -1;
            if (got != want) return fail(err, "the floor stamp at " + std::to_string(x) + "," + std::to_string(y) + " is " + std::to_string(got) + ", the original's selected cell is " + std::to_string(want));
            cells += got >= 0;
        }
    if (cells != sum.floorCells || cells < 1000) return fail(err, "the floor cell count is " + std::to_string(cells) + " (summary " + std::to_string(sum.floorCells) + ")");
    int wantSlots = 0, wantObjects = 0, wantActors = 0, wantSpots = 0;
    for (int i = 0; i < orig->stage.slots.n; i++) {
        int x0, y0, x1, y1;
        const PlaceKind k = placeKindOf(orig->stage.slots.v[i]);
        if (slotRect(*orig, i, &x0, &y0, &x1, &y1) && x0 >= def.art.x && y0 >= def.art.y && x1 <= def.art.x + def.art.w && y1 <= def.art.y + def.art.h &&
            (k == PlaceKind::Exit || k == PlaceKind::Drop || k == PlaceKind::ClimbUp || k == PlaceKind::ClimbDown))
            wantSlots++;
    }
    auto in = [&](const CoreItem &it) { return it.hasX && it.hasY && it.x >= def.art.x && it.y >= def.art.y && it.x < def.art.x + def.art.w && it.y < def.art.y + def.art.h; };
    for (int i = 0; i < orig->stage.objects.n; i++) wantObjects += in(orig->stage.objects.v[i]) && !isKickTreeObject(orig->stage.objects.v[i]);
    for (int i = 0; i < orig->stage.actors.n; i++) wantActors += in(orig->stage.actors.v[i]);
    for (int i = 0; i < orig->stage.hiddenSpots.n; i++) wantSpots += in(orig->stage.hiddenSpots.v[i]);
    if (static_cast<int>(def.slots.size()) != wantSlots || static_cast<int>(def.objects.size()) != wantObjects || static_cast<int>(def.actors.size()) != wantActors || static_cast<int>(def.hiddenSpots.size()) != wantSpots)
        return fail(err, "captured " + std::to_string(def.slots.size()) + " slots, " + std::to_string(def.objects.size()) + " objects, " + std::to_string(def.actors.size()) + " actors, " + std::to_string(def.hiddenSpots.size()) +
                             " spots; the original has " + std::to_string(wantSlots) + ", " + std::to_string(wantObjects) + ", " + std::to_string(wantActors) + ", " + std::to_string(wantSpots) + " inside");
    if (wantSlots + wantObjects + wantActors + wantSpots < 2) return fail(err, "the chosen region holds too little of stage 330 to prove the capture");
    for (const PieceObject &o : def.objects) {
        bool found = false;
        for (int i = 0; i < orig->stage.objects.n; i++) {
            const CoreItem &it = orig->stage.objects.v[i];
            if (in(it) && it.x - def.art.x == o.dx && it.y - def.art.y == o.dy && numberMember(it, "frame", 0) == o.frame && numberMember(it, "depth", 4) == o.depth && numberMember(it, "sortY", 0) == (o.hasSortY ? def.art.y + o.sortY : 0)) found = true;
        }
        if (!found) return fail(err, "a captured object is not at its original relative place with its frame, depth and sortY");
    }
    std::printf("studio: piece capture: art [%d,%d,%d,%d] of stage 330, %d mask rows, %ld floor cells = the original's cells under the selection, %zu stamps; %d slots (%d drops, %d climbs, %d doors), %d objects, %d kick trees, %d actors (%d talks, %d with text references); not copied: %d battle-zone px, %d second-floor px, %d other slots\n",
                def.art.x, def.art.y, def.art.w, def.art.h, static_cast<int>(def.maskRows.size()), cells, def.floor.size(), wantSlots, sum.drops, sum.climbs, sum.exits, wantObjects, wantSpots, wantActors, sum.talks, sum.textRefs,
                sum.areaCells, sum.floor1Cells, sum.otherSlots);

    // kinds off: the checkboxes
    {
        CaptureKinds none;
        none.floor = none.slots = none.objects = none.spots = none.actors = false;
        PieceDef bare;
        CaptureSummary s2;
        if (!pieceCapture(*orig, RX, RY, sel, "Arena cut", "buildings", none, bare, s2, why) || !bare.floor.empty() || !bare.slots.empty() || !bare.objects.empty() || !bare.actors.empty() || !bare.hiddenSpots.empty() || s2.floorCells != sum.floorCells)
            return fail(err, "with every checkbox off the piece must keep only the art and the mask, and the summary the same counts");
    }

    // ---- the format round-trips ----
    {
        std::vector<PieceDef> list{def}, back;
        const std::string text = piecesToJson(list);
        if (text.find("\"rows\"") == std::string::npos || !piecesParse(text, back, why) || back.size() != 1) return fail(err, "the piece does not parse back: " + why);
        const PieceDef &q = back[0];
        if (piecesToJson(back) != text) {
            const std::string t2 = piecesToJson(back);
            size_t i = 0;
            while (i < text.size() && i < t2.size() && text[i] == t2[i]) i++;
            std::string a1 = text.substr(i > 20 ? i - 20 : 0, 200), a2 = t2.substr(i > 20 ? i - 20 : 0, 200);
            for (std::string *q : {&a1, &a2})
                for (char &ch : *q)
                    if (ch == '\n') ch = '~';
            return fail(err, "the JSON changed in a save and load at byte " + std::to_string(i) + ": <" + a1 + "> vs <" + a2 + ">");
        }
        if ( q.maskRows.size() != def.maskRows.size() || q.floor.size() != def.floor.size() || q.slots.size() != def.slots.size() || q.objects.size() != def.objects.size() ||
            q.actors.size() != def.actors.size() || pieceMaskPixels(q) != pieceMaskPixels(def))
            return fail(err, "the mask rows, floor stamps, slots, objects or actors changed in a save and load");
        std::printf("studio: piece capture format: %zu bytes of numbers, no pixels; the mask rows, %zu floor stamps, slots, objects and actors survive a save and load\n", text.size(), def.floor.size());
    }

    // ---- save as a piece of your own, then place it on the mod stage ----
    if (!pieceSaveUser(def, why)) return fail(err, "saving the piece failed: " + why);
    const PieceDef *mine = pieceFind(def.id);
    if (mine == nullptr || mine->builtin || mine->maskRows.size() != def.maskRows.size()) return fail(err, "the saved piece is not in your pieces (Mine)");
    const Snap before = snap(*v);
    int ox = 0, oy = 0;
    {
        const PRect pb = pieceBounds(*mine);
        pieceFitOrigin(*v, *mine, 40, 40, &ox, &oy);
        if (pb.w > v->mapW || pb.h > v->mapH) return fail(err, "the piece does not fit the test stage");
    }
    std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *mine, ox, oy, why);
    if (c == nullptr) return fail(err, "placing the captured piece gave no command: " + why);
    v->history.run(*v, std::move(c));
    const Snap placed = snap(*v);
    const PngImage *fl = planeOf(*v, LAYER_FLOOR);
    int wrongFloor = 0, changedOutside = 0, changedInside = 0;
    const std::vector<uint8_t> mpx = pieceMaskPixels(*mine);
    const std::vector<int> st2 = stampedFloor(*mine);
    for (int y = 0; y < mine->art.h; y++)
        for (int x = 0; x < mine->art.w; x++) {
            const size_t mi = static_cast<size_t>(y) * mine->art.w + x;
            if (st2[mi] >= 0 && fl->px[static_cast<size_t>(oy + y) * fl->w + ox + x] != st2[mi]) wrongFloor++;
            if (st2[mi] < 0 && !before.floor.empty() && fl->px[static_cast<size_t>(oy + y) * fl->w + ox + x] != before.floor[static_cast<size_t>(oy + y) * fl->w + ox + x]) wrongFloor++;
            if (!placed.background.empty() && !before.background.empty()) {
                const size_t bi = (static_cast<size_t>(oy + y) * v->mapW + ox + x) * 3;
                const bool diff = std::memcmp(&before.background[bi], &placed.background[bi], 3) != 0;
                if (!mpx[mi]) changedOutside += diff;
                else changedInside += diff;
            }
        }
    if (wrongFloor != 0) return fail(err, "after placing, " + std::to_string(wrongFloor) + " floor cells differ from the captured ones");
    if (changedOutside != 0 || (!placed.background.empty() && changedInside == 0)) return fail(err, "the picture changed at " + std::to_string(changedOutside) + " pixels outside the mask (and " + std::to_string(changedInside) + " inside)");
    if (placed.slots != before.slots + static_cast<int>(mine->slots.size()) || placed.objects != before.objects + static_cast<int>(mine->objects.size()) || placed.actors != before.actors + static_cast<int>(mine->actors.size()) ||
        placed.spots != before.spots + static_cast<int>(mine->hiddenSpots.size()) || placed.parts != before.parts + 1)
        return fail(err, "the placed piece did not recreate its slots, objects, kick trees and characters");
    const std::vector<PieceRecord> recs = pieceRecords(*v);
    if (recs.empty() || recs.back().slots.size() != mine->slots.size() || recs.back().objects.size() != mine->objects.size() || recs.back().actors.size() != mine->actors.size()) return fail(err, "the record does not list the items it placed");
    for (size_t i = 0; i < mine->slots.size(); i++) { // a door keeps its destination, a climb or drop its arg
        const PieceSlot &s = mine->slots[i];
        int idx = -1;
        for (int k = 0; k < v->stage.slots.n; k++)
            if (v->stage.slots.v[k].id != nullptr && recs.back().slots[i] == v->stage.slots.v[k].id) idx = k;
        if (idx < 0) return fail(err, "a placed slot is missing");
        const CoreItem &it = v->stage.slots.v[idx];
        if (it.area.x != ox + s.rect.x || it.area.y != oy + s.rect.y || (s.hasArg && numberMember(it, "arg", -1) != s.arg) || (s.hasDest && (it.x != s.destX || it.y != s.destY)))
            return fail(err, "a placed slot is not where or what the captured one was");
    }
    for (size_t i = 0; i < mine->actors.size(); i++) {
        int idx = -1;
        for (int k = 0; k < v->stage.actors.n; k++)
            if (v->stage.actors.v[k].id != nullptr && recs.back().actors[i] == v->stage.actors.v[k].id) idx = k;
        if (idx < 0 || v->stage.actors.v[idx].x != ox + mine->actors[i].dx || v->stage.actors.v[idx].y != oy + mine->actors[i].dy) return fail(err, "a placed actor is not at its relative place");
    }
    if (!mine->actors.empty() && numberMember(v->stage.actors.v[v->stage.actors.n - 1], "character", -1) < 0 && numberMember(v->stage.actors.v[v->stage.actors.n - 1], "kind", -1) < 0 && v->stage.actors.v[v->stage.actors.n - 1].rest.n < 1)
        return fail(err, "a placed actor lost its members");
    std::printf("studio: piece capture place: %zu slots, %zu objects, %zu actors, %zu kick trees recreated at (%d,%d); floor equals the captured cells; the picture is unchanged at all %d pixels outside the mask (%d inside drawn)\n", mine->slots.size(),
                mine->objects.size(), mine->actors.size(), mine->hiddenSpots.size(), ox, oy, changedOutside, changedInside);
    v->history.undo(*v);
    if (!same(snap(*v), before)) return fail(err, "one undo did not take the whole captured piece away");
    v->history.redo(*v);
    if (!same(snap(*v), placed)) return fail(err, "redo did not bring the captured piece back");
    // move and remove act on the record
    {
        std::unique_ptr<EditCommand> mv = makeMovePieceCommand(*v, recs.back().id, 10, 6, why);
        if (mv == nullptr) return fail(err, "moving the placed captured piece gave no command: " + why);
        v->history.run(*v, std::move(mv));
        if (!mine->actors.empty()) {
            const PieceRecord moved = pieceRecords(*v).back();
            for (size_t i = 0; i < mine->actors.size(); i++)
                for (int k = 0; k < v->stage.actors.n; k++)
                    if (v->stage.actors.v[k].id != nullptr && moved.actors[i] == v->stage.actors.v[k].id && (v->stage.actors.v[k].x != ox + 10 + mine->actors[i].dx || v->stage.actors.v[k].y != oy + 6 + mine->actors[i].dy))
                        return fail(err, "moving the piece did not move its actors");
        }
        v->history.undo(*v);
        std::unique_ptr<EditCommand> rm = makeRemovePieceCommand(*v, recs.back().id, why);
        if (rm == nullptr) return fail(err, "removing the captured piece gave no command: " + why);
        v->history.run(*v, std::move(rm));
        if (!same(snap(*v), before)) return fail(err, "removing the record left something of the captured piece");
        v->history.undo(*v);
        if (!same(snap(*v), placed)) return fail(err, "undoing the removal did not bring the captured piece back");
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "the stage is not back to its start");
    }
    std::string e3;
    if (!smokeSaveView(*v, e3)) return fail(err, "saving the stage: " + e3);
    std::printf("studio: piece capture undo/redo/move/remove: one edit each, the stage returns to its start\n");

    // ---- "Edit cut-out": your own piece with a new mask ----
    {
        PixelSelection cut;
        cut.reset(mine->art.w, mine->art.h);
        cut.rect(0, 0, mine->art.w / 2, mine->art.h, SelMode::Replace);
        PieceDef edited;
        if (!pieceWithCutout(*mine, cut, 0, 0, edited, why)) return fail(err, "editing the cut-out failed: " + why);
        const std::vector<uint8_t> ep = pieceMaskPixels(edited);
        size_t on = 0;
        for (uint8_t bte : ep) on += bte;
        if (on != static_cast<size_t>(mine->art.w / 2) * mine->art.h || edited.id != mine->id || edited.floor.size() != mine->floor.size()) return fail(err, "the new cut-out is not the left half, or the piece lost its other parts");
        if (!pieceSaveUser(edited, why)) return fail(err, "saving the edited cut-out failed: " + why);
        const PieceDef *again = pieceFind(mine->id);
        if (again == nullptr || again->builtin || pieceMaskPixels(*again) != ep) return fail(err, "the saved cut-out was not stored in your piece");
        std::printf("studio: piece capture cut-out: your own piece \"%s\" saved with a new cut-out (%zu of %d px)\n", again->id.c_str(), on, mine->art.w * mine->art.h);
    }
    // ---- W15f: New piece... -> stage picker -> the editor on the WHOLE stage; right-click -> a starting rectangle; Save -> Mine with the piece chosen ----
    {
        assetsNewPiece();
        if (!pieceEditorPickerOpen() || pieceEditorIsOpen()) return fail(err, "\"New piece...\" did not open the stage picker alone");
        if (!pieceEditorPickStage(330, why)) return fail(err, "picking stage 330 in the picker: " + why);
        PieceEditorState st = pieceEditorState();
        if (pieceEditorPickerOpen() || !st.open || st.cutout || st.stage != 330) return fail(err, "picking stage 330 did not open the editor on it");
        if (st.w != bg.w || st.h != bg.h || st.region.x != 0 || st.region.y != 0) return fail(err, "the editor does not hold the whole stage: " + std::to_string(st.w) + "x" + std::to_string(st.h) + " against the background " + std::to_string(bg.w) + "x" + std::to_string(bg.h));
        if (st.selCount != 0) return fail(err, "a stage picked from the picker starts with a selection");
        pieceEditorClose();
        const PRect start = pieceEditorRectAround(330, 840, 300);
        if (start.w != 192 || start.h != 192 || start.x != 840 - 96 || start.y != 300 - 96) return fail(err, "the starting rectangle around (840,300) is not 192x192 centred there");
        if (!pieceEditorOpenStage(330, &start, why)) return fail(err, "right-click \"Create a piece from here\": " + why);
        st = pieceEditorState();
        PRect sb;
        if (!st.open || st.w != bg.w || st.h != bg.h || !st.hasSel || st.selCount != 192u * 192u) return fail(err, "the right-click editor does not hold the whole stage with a 192x192 selection");
        sb = st.selBounds;
        if (sb.x != start.x || sb.y != start.y || sb.w != 192 || sb.h != 192) return fail(err, "the starting selection is not the rectangle around the point");
        pieceEditorSetName("W15f piece", 4);
        std::string saveErr;
        std::string newId;
        if (!pieceEditorSave(saveErr, &newId)) return fail(err, "saving from the editor: " + saveErr);
        const PieceDef *saved = pieceFind(newId);
        if (saved == nullptr || saved->builtin || saved->art.x != start.x || saved->art.y != start.y || saved->art.w != 192 || saved->art.h != 192) return fail(err, "the saved piece is not the 192x192 selection of the starting rectangle");
        AssetFilter mine;
        mine.cat = AssetCat::Pieces;
        mine.group = 4;
        bool listed = false;
        for (const AssetCell &c : assetCells(mine)) listed = listed || pieceCatalogue()[static_cast<size_t>(c.index)].id == newId;
        if (assetsGroup() != 4 || !listed || piecesToolChosenPiece() != newId || pieceEditorIsOpen()) return fail(err, "after Save the dock is not on Mine with the new piece chosen and the editor closed");
        if (assetsLastNotice() != trf("Saved \"%s\" under Mine. Drag it onto a stage of your mod to place it.", "W15f piece")) return fail(err, "the notice after Save does not say the piece can be dragged: \"" + assetsLastNotice() + "\"");
        std::printf("studio: piece capture W15f: New piece... -> picker -> editor on the whole stage %dx%d; right-click at (840,300) -> 192x192 selection; Save -> piece \"%s\" in Mine, chosen\n", st.w, st.h, newId.c_str());
    }
    // ---- W15g: delete / rename a piece of Mine; the starter pieces refuse; a placed copy of a deleted piece still selects, moves and removes from its record ----
    {
        const PieceDef *keep = pieceFind(def.id);
        if (keep == nullptr || keep->builtin) return fail(err, "W15g: the captured piece is not in Mine");
        const std::string id = keep->id;
        const size_t catalogueBefore = pieceCatalogue().size();
        const PieceDef starter = pieceCatalogue().front();
        if (!starter.builtin) return fail(err, "W15g: the first piece of the catalogue is not a starter piece");
        if (assetsDeletePiece(starter.id, why) || why.empty() || pieceFind(starter.id) == nullptr || pieceCatalogue().size() != catalogueBefore) return fail(err, "W15g: a starter piece could be deleted (or refused with no reason)");
        why.clear();
        if (assetsRenamePiece(starter.id, "Mine now", why) || why.empty() || pieceName(*pieceFind(starter.id)) == "Mine now") return fail(err, "W15g: a starter piece could be renamed");
        why.clear();
        if (assetsDeletePiece("no-such-piece", why) || why.empty()) return fail(err, "W15g: deleting an unknown piece was accepted");
        why.clear();
        if (assetsRenamePiece(id, "   ", why) || why.empty()) return fail(err, "W15g: an empty name was accepted");
        why.clear();
        if (!assetsRenamePiece(id, "Deleted soon", why) || pieceName(*pieceFind(id)) != "Deleted soon") return fail(err, "W15g: renaming a piece of Mine failed: " + why);
        std::printf("studio: piece capture W15g: starter pieces refuse Delete and Rename; an unknown id and an empty name are refused; Mine renames\n");

        const Snap base = snap(*v);
        const PieceDef copy = *pieceFind(id);
        int px = 0, py = 0;
        pieceFitOrigin(*v, copy, 60, 60, &px, &py);
        std::unique_ptr<EditCommand> pc = makePlacePieceCommand(*v, copy, px, py, why);
        if (pc == nullptr) return fail(err, "W15g: placing the piece to delete gave no command: " + why);
        v->history.run(*v, std::move(pc));
        const Snap withPiece = snap(*v);
        const PieceUse use1 = pieceUserUse(id, v);
        if (use1.inOpen != 1) return fail(err, "W15g: the open stage holds " + std::to_string(use1.inOpen) + " copies, expected 1 (unsaved ones count)");
        std::string e3;
        if (!smokeSaveView(*v, e3)) return fail(err, "W15g: saving the stage: " + e3);
        const PieceUse use2 = pieceUserUse(id, nullptr);
        if (use2.inOthers != 1 || use2.stages.size() != 1) return fail(err, "W15g: the mods' stages hold " + std::to_string(use2.inOthers) + " copies on disk, expected 1");
        const std::string msg = assetsDeleteMessage(id, v);
        if (msg.find("Deleted soon") == std::string::npos || msg.find(trf("It is placed %d time(s) in the open stage and %d time(s) in other stages of your mods.", 1, 0)) == std::string::npos) return fail(err, "W15g: the confirmation does not name the piece and its copies: " + msg);
        std::printf("studio: piece capture W15g: the confirmation counts 1 placed copy in the open stage and 1 on disk (%s)\n", use2.stages[0].c_str());

        size_t mineBefore = 0;
        {
            AssetFilter mf;
            mf.cat = AssetCat::Pieces;
            mf.group = 4;
            mineBefore = assetCells(mf).size();
        }
        if (!assetsDeletePiece(id, why)) return fail(err, "W15g: deleting a piece of Mine failed: " + why);
        if (pieceFind(id) != nullptr || pieceCatalogue().size() + 1 != catalogueBefore) return fail(err, "W15g: the deleted piece is still in the catalogue");
        {
            std::ifstream uf(pieceUserFile(), std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(uf)), std::istreambuf_iterator<char>());
            if (text.find("\"" + id + "\"") != std::string::npos) return fail(err, "W15g: the deleted piece is still in studio-pieces.json");
            AssetFilter mf;
            mf.cat = AssetCat::Pieces;
            mf.group = 4;
            if (assetCells(mf).size() + 1 != mineBefore) return fail(err, "W15g: the Mine tab still lists the deleted piece");
        }
        std::printf("studio: piece capture W15g: deleted from studio-pieces.json and from the Mine tab; the starter pieces are all still there\n");
        // the placed copy: the record alone is enough
        const std::vector<PieceRecord> orphans = pieceRecords(*v);
        if (orphans.empty() || orphans.back().piece != id || pieceRecordDef(orphans.back()) != nullptr) return fail(err, "W15g: the placed copy lost its record or still finds its piece");
        std::vector<std::pair<std::string, std::string>> warns;
        pieceRecordWarnings(*v, warns);
        if (warns.size() != 1) return fail(err, "W15g: the unknown piece did not show as one warning");
        if (!same(snap(*v), withPiece)) return fail(err, "W15g: deleting the piece changed the placed copy");
        const PieceRecord orec = orphans.back();
        v->selected = ItemRef();
        pieceSelectRecord(*v, orec.id);
        PieceRecord sel;
        if (pieceSelection(*v, &sel) < 0 || sel.id != orec.id) return fail(err, "W15g: the placed copy of a deleted piece cannot be selected");
        if (!pieceMoveSelected(*v, 10, 6, why)) return fail(err, "W15g: the placed copy of a deleted piece cannot move: " + why);
        PieceRecord moved;
        if (pieceSelection(*v, &moved) < 0 || moved.x != orec.x + 10 || moved.y != orec.y + 6) return fail(err, "W15g: the moved copy is not 10,6 away");
        v->history.undo(*v);
        if (!same(snap(*v), withPiece)) return fail(err, "W15g: undoing the move did not bring the copy back");
        const int pickAt = pieceRecordAt(*v, orec.bounds.x + orec.bounds.w / 2, orec.bounds.y + orec.bounds.h / 2) == orec.id ? 1 : 0;
        if (!pickAt) return fail(err, "W15g: the click point of the copy does not find its record");
        pieceSelectRecord(*v, orec.id);
        if (!pieceRemoveSelected(*v, why)) return fail(err, "W15g: the placed copy of a deleted piece cannot be removed: " + why);
        if (!same(snap(*v), base) || !pieceRecords(*v).empty()) return fail(err, "W15g: removing the copy left something behind");
        v->history.undo(*v);
        if (!same(snap(*v), withPiece)) return fail(err, "W15g: undoing the removal did not bring the copy back");
        v->history.undo(*v);
        if (!same(snap(*v), base)) return fail(err, "W15g: the stage is not back to its start");
        if (!smokeSaveView(*v, e3)) return fail(err, "W15g: saving the stage: " + e3);
        std::printf("studio: piece capture W15g: the placed copy of the deleted piece selects, moves and removes from its record alone (1 warning), undo restores it\n");
    }
    pngImageFree(&bg);
    std::printf("studio: piece capture ok\n");
    return true;
}
