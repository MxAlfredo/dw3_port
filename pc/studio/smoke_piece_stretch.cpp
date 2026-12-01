// The headless proof of the resizable movement pieces; see smoke_piece_stretch.h.
#include "smoke_piece_stretch.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "edit_commands.h"
#include "pieces.h"
#include "smoke_edit.h"
#include "stage_browser.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// A ladder of stage 330 (the vertical middle segment is the 40 rows from y 40: the rungs repeat) and the flight of stairs of stage 375 (a diagonal middle segment); both saved as the
// modder's own pieces. The "rail" strip of the ladder touches the middle, so it must grow; the two ends are the start and the end of the climb. "prop-plain" cannot stretch.
const char *const kFixtures = R"FX(
{"format":"pieces-v1","pieces":[
 {"id":"ladder-s","name":"ladder-s","category":"ladders","art":{"stage":330,"rect":[776,258,72,136],"mask":{"add":[[[26,18],[48,18],[48,100],[46,118],[16,118],[16,106],[26,100]]]}},"floor":[{"rect":[4,0,64,34],"value":1},{"rect":[4,34,64,73],"value":0},{"rect":[4,107,64,29],"value":1}],"slots":[{"name":"down","type":"climb-down","arg":5,"rect":[24,14,40,21],"facing":1},{"name":"up","type":"climb-up","arg":5,"rect":[8,101,38,20],"facing":5},{"name":"rail","type":"climb-up","arg":5,"rect":[24,30,40,76],"facing":1}],"stretch":{"step":[0,40],"from":[0,40]}},
 {"id":"stairs-s","name":"stairs-s","category":"stairs","art":{"stage":375,"rect":[720,330,200,180],"mask":{"add":[[[141,0],[200,0],[200,2],[62,174],[10,164]]]}},"floor":[{"rect":[0,0,200,180],"value":0},{"poly":[[119,28],[164,28],[58,160],[13,160]],"value":6},{"rect":[119,8,45,20],"value":1},{"rect":[13,160,45,20],"value":1}],"stretch":{"step":[32,-28],"from":[60,100]}},
 {"id":"prop-plain","name":"prop-plain","category":"props","art":{"stage":330,"rect":[776,258,72,136]},"floor":[{"rect":[4,100,64,20],"value":0}]}
]}
)FX";

struct Snap {
    std::vector<uint8_t> floor, background;
    std::vector<int> slots; // x, y, w, h of every slot's strip
    int objects = 0, parts = 0;
    std::string pieces;
};

std::string piecesText(const StageView &v) {
    const ExtJson *l = extJsonGet(&v.stage.other, "pieces");
    char *text = nullptr;
    size_t len = 0;
    std::string out;
    if (l != nullptr && extJsonWrite(l, &text, &len) == 0) out.assign(text, len);
    std::free(text);
    return out;
}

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
    for (int i = 0; i < v.stage.slots.n; i++) {
        const CoreItem &it = v.stage.slots.v[i];
        for (int q : {it.area.x, it.area.y, it.area.w, it.area.h}) s.slots.push_back(it.hasArea ? q : -1);
    }
    s.objects = v.stage.objects.n;
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    s.parts = static_cast<int>(parts.size());
    s.pieces = piecesText(v);
    return s;
}

bool same(const Snap &a, const Snap &b) { return a.floor == b.floor && a.background == b.background && a.slots == b.slots && a.objects == b.objects && a.parts == b.parts && a.pieces == b.pieces; }

long long floorDiv(long long a, long long b) {
    long long q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
    return q;
}

// The model, written again here on purpose (not the code under test): the piece's own picture and floor, and where each pixel lands when the middle segment is repeated n times.
struct Model {
    const PieceDef &p;
    PngImage &bg;
    std::vector<uint8_t> mask;
    long long D;
    explicit Model(const PieceDef &def, PngImage &image) : p(def), bg(image), mask(pieceMaskPixels(def)), D(static_cast<long long>(def.stretch.sx) * def.stretch.sx + static_cast<long long>(def.stretch.sy) * def.stretch.sy) {}
    long long band(int x, int y) const { return floorDiv(static_cast<long long>(x - p.stretch.fx) * p.stretch.sx + static_cast<long long>(y - p.stretch.fy) * p.stretch.sy, D); }
    // The picture over `base` for n segments with the piece's origin at (ox, oy).
    std::vector<uint8_t> picture(std::vector<uint8_t> base, int n, int ox, int oy, int mapW) const {
        for (int y = 0; y < p.art.h; y++)
            for (int x = 0; x < p.art.w; x++) {
                if (mask[static_cast<size_t>(y) * p.art.w + x] == 0) continue;
                const long long k = band(x, y);
                const int from = k < 0 ? 0 : k == 0 ? 0 : n - 1, to = k < 0 ? 0 : k == 0 ? n - 1 : n - 1;
                for (int m = from; m <= to; m++) {
                    const size_t di = (static_cast<size_t>(oy + y + m * p.stretch.sy) * mapW + ox + x + m * p.stretch.sx) * 3, si = (static_cast<size_t>(p.art.y + y) * bg.w + p.art.x + x) * 3;
                    std::memcpy(&base[di], &bg.rgbPx[si], 3);
                }
            }
        return base;
    }
    // The value the plain piece stamps at (x, y) of its own coordinates (-1: none); the last stamp wins.
    int stamp(int x, int y) const {
        int out = -1;
        for (const PieceStamp &s : p.floor) {
            if (!s.isPoly) {
                if (x >= s.r.x && y >= s.r.y && x < s.r.x + s.r.w && y < s.r.y + s.r.h) out = s.value;
                continue;
            }
            bool in = false; // even-odd on the pixel's centre
            const double cy = y + 0.5, cx = x + 0.5;
            for (size_t i = 0, j = s.poly.size() - 1; i < s.poly.size(); j = i++) {
                const auto &a = s.poly[i], &b = s.poly[j];
                if ((a.second > cy) != (b.second > cy) && cx < (b.first - a.first) * (cy - a.second) / static_cast<double>(b.second - a.second) + a.first) in = !in;
            }
            if (in) out = s.value;
        }
        return out;
    }
    std::vector<uint8_t> floorOver(std::vector<uint8_t> base, int n, int ox, int oy, int mapW, int mapH) const {
        for (int y = 0; y < mapH; y++)
            for (int x = 0; x < mapW; x++) {
                const int px = x - ox, py = y - oy;
                const long long k = band(px, py);
                const int m = k < 0 ? 0 : k < n ? static_cast<int>(k) : n - 1;
                const int v = stamp(px - m * p.stretch.sx, py - m * p.stretch.sy);
                if (v >= 0) base[static_cast<size_t>(y) * mapW + x] = static_cast<uint8_t>(v);
            }
        return base;
    }
};

int slotAt(const StageView &v, const std::string &prefix) {
    for (int i = 0; i < v.stage.slots.n; i++)
        if (v.stage.slots.v[i].id != nullptr && std::strncmp(v.stage.slots.v[i].id, prefix.c_str(), prefix.size()) == 0) return i;
    return -1;
}

int numberMember(const CoreItem &it, const char *key, int def) {
    const ExtJson *j = extJsonGet(&it.rest, key);
    return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : def;
}

std::string maskNamesLeft(const StageView &v, const PieceRecord &r) {
    std::vector<std::string> names{r.part.mask};
    for (const BgPartSpec &b : r.more) names.push_back(b.mask);
    for (const std::string &n : names)
        if (!n.empty() && coreStageFileGet(&v.stage, n.c_str()) != nullptr) return n;
    return "";
}

// One piece: placed, stretched to n, one undo, redo, back to 1, save and reopen, move, remove.
bool proveOne(std::unique_ptr<StageView> &pv, const PieceDef &def, PngImage &bg, int OX, int OY, int n, std::string &err) {
    StageView *v = pv.get();
    const Model model(def, bg);
    const std::string id = def.id;
    const Snap base = snap(*v);
    const int depth0 = v->history.undoDepth();
    std::string why;
    std::unique_ptr<EditCommand> cmd = makePlacePieceCommand(*v, def, OX, OY, why);
    if (cmd == nullptr) return fail(err, "placing " + id + " gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    std::vector<PieceRecord> recs = pieceRecords(*v);
    if (recs.empty() || recs.back().piece != id || recs.back().stretch != 1) return fail(err, "the record of " + id + " does not hold stretch 1 after placing");
    const std::string rid = recs.back().id;
    const int ox = recs.back().x, oy = recs.back().y;
    const Snap placed = snap(*v);
    if (placed.background != model.picture(base.background, 1, ox, oy, v->mapW)) return fail(err, id + ": at one segment the picture is not the piece's art");
    if (placed.floor != model.floorOver(base.floor, 1, ox, oy, v->mapW, v->mapH)) return fail(err, id + ": at one segment the floor is not the piece's stamps");

    // ---- stretch to n ----
    cmd = makeStretchPieceCommand(*v, rid, n, why);
    if (cmd == nullptr) return fail(err, "stretching " + id + " to " + std::to_string(n) + " gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    if (v->history.undoDepth() != depth0 + 2) return fail(err, "stretching " + id + " is not ONE undo step");
    recs = pieceRecords(*v);
    const PieceRecord *rec = pieceRecordFind(recs, rid);
    if (rec == nullptr || rec->stretch != n || rec->piece != id) return fail(err, "the record of " + id + " does not hold stretch " + std::to_string(n));
    const Snap grown = snap(*v);
    // the parts: the start, the middle (a repeat for an axis, copies for a diagonal) and the end
    int wantParts = 0;
    {
        bool has[3] = {false, false, false};
        for (int y = 0; y < def.art.h; y++)
            for (int x = 0; x < def.art.w; x++)
                if (model.mask[static_cast<size_t>(y) * def.art.w + x] != 0) has[std::max(-1LL, std::min(1LL, model.band(x, y))) + 1] = true;
        const bool axis = def.stretch.sx == 0 || def.stretch.sy == 0;
        wantParts = (has[0] ? 1 : 0) + (has[2] ? 1 : 0) + (has[1] ? (axis ? 1 : n) : 0);
    }
    if (grown.parts != base.parts + wantParts || 1 + static_cast<int>(rec->more.size()) != wantParts) return fail(err, id + ": " + std::to_string(grown.parts - base.parts) + " background parts at " + std::to_string(n) + " segments, expected " + std::to_string(wantParts));
    if (def.stretch.sx == 0 || def.stretch.sy == 0) {
        bool rep = false;
        for (const BgPartSpec &b : rec->more) rep = rep || b.rx == n || b.ry == n;
        if (!rep && !(rec->part.rx == n || rec->part.ry == n)) return fail(err, id + ": the middle segment is not ONE part repeated " + std::to_string(n) + " times");
    }
    if (grown.background != model.picture(base.background, n, rec->x, rec->y, v->mapW)) return fail(err, id + ": the picture at " + std::to_string(n) + " segments is not start + middle x " + std::to_string(n) + " + end");
    if (grown.floor != model.floorOver(base.floor, n, rec->x, rec->y, v->mapW, v->mapH)) return fail(err, id + ": the floor at " + std::to_string(n) + " segments is not the band pattern repeated");
    if (v->errors != 0) {
        for (int i = 0; i < v->problems.n; i++)
            if (!v->problems.v[i].warning) return fail(err, std::string(id + ": stretching made the stage invalid: ") + v->problems.v[i].path + ": " + v->problems.v[i].message);
    }
    std::printf("studio: piece stretch %s: placed at (%d,%d), stretched to %d: %d parts (start, middle %s, end), picture = start + middle x %d + end, floor = the band pattern repeated, 1 undo step\n", id.c_str(), ox, oy, n, wantParts,
                (def.stretch.sx == 0 || def.stretch.sy == 0) ? "as one repeat" : "as copies", n);

    // ---- one undo and a redo ----
    v->history.undo(*v);
    if (!same(snap(*v), placed)) return fail(err, "one undo did not bring " + id + " back to one segment");
    v->history.redo(*v);
    if (!same(snap(*v), grown)) return fail(err, "redo did not bring " + id + " back to " + std::to_string(n) + " segments");

    // ---- save, reopen ----
    if (!smokeSaveView(*v, err) || !smokeReopen(pv, err)) return false;
    v = pv.get();
    if (!same(snap(*v), grown)) return fail(err, id + " is not the same after a save and reopen");
    recs = pieceRecords(*v);
    rec = pieceRecordFind(recs, rid);
    if (rec == nullptr || rec->stretch != n) return fail(err, "the record of " + id + " lost its stretch in a save and reopen");

    // ---- move takes every part; back to 1 gives the one-segment state again ----
    const Snap grown2 = snap(*v);
    cmd = makeMovePieceCommand(*v, rid, 8, 6, why);
    if (cmd == nullptr) return fail(err, "moving the stretched " + id + " gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    {
        const PieceRecord m = *pieceRecordFind(pieceRecords(*v), rid);
        const Snap moved = snap(*v);
        if (m.x != ox + 8 || m.y != oy + 6 || moved.background != model.picture(base.background, n, m.x, m.y, v->mapW)) return fail(err, "moving the stretched " + id + " did not move every part");
        if (moved.floor != model.floorOver(base.floor, n, m.x, m.y, v->mapW, v->mapH)) return fail(err, "moving the stretched " + id + " did not move its floor");
    }
    v->history.undo(*v);
    if (!same(snap(*v), grown2)) return fail(err, "undoing the move of the stretched " + id + " did not restore it");
    cmd = makeStretchPieceCommand(*v, rid, 1, why);
    if (cmd == nullptr) return fail(err, "stretching " + id + " back to 1 gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    {
        Snap back = snap(*v);
        if (back.background != placed.background || back.floor != placed.floor || back.slots != placed.slots || back.parts != placed.parts || back.pieces != placed.pieces)
            return fail(err, "stretching " + id + " back to 1 is not the piece as it was placed");
    }
    v->history.undo(*v);
    if (!same(snap(*v), grown2)) return fail(err, "undo of the shrink did not bring the " + std::to_string(n) + " segments back");
    std::printf("studio: piece stretch %s: undo and redo restore each step, saved and reopened with stretch %d, move takes all the parts, back to 1 equals the piece as placed\n", id.c_str(), n);

    // ---- remove takes everything, masks included ----
    const PieceRecord last = *pieceRecordFind(pieceRecords(*v), rid);
    cmd = makeRemovePieceCommand(*v, rid, why);
    if (cmd == nullptr) return fail(err, "removing the stretched " + id + " gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    const Snap gone = snap(*v);
    if (gone.background != base.background || gone.floor != base.floor || gone.parts != base.parts || gone.slots != base.slots || gone.objects != base.objects)
        return fail(err, "removing the stretched " + id + " did not leave the stage as it was");
    if (!maskNamesLeft(*v, last).empty()) return fail(err, "removing the stretched " + id + " left the cut-out " + maskNamesLeft(*v, last) + " in the stage");
    v->history.undo(*v);
    if (!same(snap(*v), grown2)) return fail(err, "undo of the removal did not bring the stretched " + id + " back");
    cmd = makeRemovePieceCommand(*v, rid, why); // leave the stage as it started for the next piece
    if (cmd == nullptr) return fail(err, "removing the stretched " + id + " again gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    if (!same(snap(*v), gone)) return fail(err, "the second removal of " + id + " did not leave the stage as it was");
    std::printf("studio: piece stretch %s: remove leaves the stage as it was (no cut-out file stays), undo brings the %d segments back\n", id.c_str(), n);
    return true;
}

} // namespace

bool smokeRegisterStretchPieces(std::string &err) {
    std::vector<PieceDef> list;
    std::string e;
    if (!piecesParse(kFixtures, list, e)) return fail(err, "the stretch fixtures do not parse: " + e);
    for (const PieceDef &p : list) {
        std::string why;
        if (pieceFind(p.id) == nullptr && !pieceSaveUser(p, why)) return fail(err, "registering the fixture " + p.id + ": " + why);
    }
    return true;
}

bool runPieceStretchTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-piece-stretch needs a mod stage (run it on a scratch copy of training-field:lower)");
    const char *user = std::getenv("DW3_USER_DIR");
    if (user == nullptr || user[0] != '/') return fail(err, "--studio-test-piece-stretch needs DW3_USER_DIR set to a scratch folder: saving a piece writes the user's piece file");
    PngImage bg330 = {}, bg375 = {};
    if (!stageReadOriginalBackground(330, bg330) || bg330.rgbPx == nullptr || !stageReadOriginalBackground(375, bg375) || bg375.rgbPx == nullptr) {
        std::printf("studio: piece stretch skipped: stages 330 and 375 are not exported in this data folder\n");
        return true;
    }
    std::vector<PieceDef> list;
    std::string e;
    if (!piecesParse(kFixtures, list, e)) return fail(err, "the stretch fixtures do not parse: " + e);
    if (list.size() != 3 || !list[0].stretch.on || !list[1].stretch.on || list[2].stretch.on) return fail(err, "the fixtures do not carry their stretch");
    for (const PieceDef &p : list) {
        std::string why;
        if (!pieceSaveUser(p, why)) return fail(err, "registering " + p.id + ": " + why);
    }
    // the file format round-trips the stretch
    {
        std::vector<PieceDef> back;
        if (!piecesParse(piecesToJson(list), back, e) || back.size() != 3 || back[0].stretch.sy != 40 || back[1].stretch.sx != 32 || back[1].stretch.sy != -28 || back[1].stretch.fx != 60) return fail(err, "the stretch does not round-trip through pieces-v1: " + e);
    }
    // a prop (or any other category) refuses a stretch: in the file and when saving
    {
        std::vector<PieceDef> bad;
        const char *propStretch = R"({"format":"pieces-v1","pieces":[{"id":"tree-s","category":"props","art":{"stage":330,"rect":[776,258,72,136]},"stretch":{"step":[0,40],"from":[0,40]}}]})";
        if (piecesParse(propStretch, bad, e) || e.find("stretch") == std::string::npos) return fail(err, "a prop piece with a stretch was accepted: " + e);
        PieceDef prop = list[2];
        prop.id = "prop-with-stretch";
        prop.stretch.on = true;
        prop.stretch.sy = 40;
        std::string why;
        if (pieceSaveUser(prop, why) || why.empty()) return fail(err, "saving a prop with a stretch was accepted");
        std::printf("studio: piece stretch: a prop refuses a stretch (\"%s\"; saving says \"%s\"), only stairs, ladders, bridges and drops take one\n", e.c_str(), why.c_str());
    }
    const PieceDef *ladder = pieceFind("ladder-s"), *stairs = pieceFind("stairs-s"), *prop = pieceFind("prop-plain");
    if (ladder == nullptr || stairs == nullptr || prop == nullptr) return fail(err, "the registered fixtures are not in the catalogue");
    // n = 1 is the piece itself; a piece with no stretch is never changed
    if (pieceStretched(*ladder, 1).artParts.size() != 0 || pieceStretched(*prop, 3).artParts.size() != 0 || pieceBoundsStretched(*prop, 3).h != pieceBounds(*prop).h) return fail(err, "stretching to 1 or a prop must give the piece as it is");
    if (pieceBoundsStretched(*ladder, 3).h != pieceBounds(*ladder).h + 80) return fail(err, "the box of the ladder at 3 segments is not 80 px taller");

    // ---- a prop on the map has no stretch to change ----
    {
        std::string why;
        const Snap base = snap(*v);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *prop, 300, 100, why);
        if (c == nullptr) return fail(err, "placing the prop gave no command: " + why);
        v->history.run(*v, std::move(c));
        const std::vector<PieceRecord> recs = pieceRecords(*v);
        if (recs.empty() || recs.back().stretch != 0) return fail(err, "a prop's record holds a stretch");
        if (makeStretchPieceCommand(*v, recs.back().id, 2, why) != nullptr || why.empty()) return fail(err, "a placed prop took a stretch");
        v->history.undo(*v);
        if (!same(snap(*v), base)) return fail(err, "undo did not take the prop away");
    }

    // ---- the ladder: the middle is a repeat; the rail strip grows by two segments ----
    if (!proveOne(pv, *ladder, bg330, 300, 100, 3, err)) return false;
    v = pv.get();
    {
        std::string why;
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *ladder, 300, 100, why);
        if (c == nullptr) return fail(err, why);
        v->history.run(*v, std::move(c));
        const std::string rid = pieceRecords(*v).back().id;
        const int railIdx0 = slotAt(*v, "ladder-s-rail"), downIdx0 = slotAt(*v, "ladder-s-down"), upIdx0 = slotAt(*v, "ladder-s-up");
        if (railIdx0 < 0 || downIdx0 < 0 || upIdx0 < 0) return fail(err, "the ladder's slots are not there after placing");
        const CoreItem rail0 = v->stage.slots.v[railIdx0], up0 = v->stage.slots.v[upIdx0], down0 = v->stage.slots.v[downIdx0];
        const int slots0 = v->stage.slots.n;
        c = makeStretchPieceCommand(*v, rid, 3, why);
        if (c == nullptr) return fail(err, why);
        v->history.run(*v, std::move(c));
        const int railIdx = slotAt(*v, "ladder-s-rail"), downIdx = slotAt(*v, "ladder-s-down"), upIdx = slotAt(*v, "ladder-s-up");
        if (v->stage.slots.n != slots0 || railIdx < 0 || downIdx < 0 || upIdx < 0) return fail(err, "stretching changed how many slots the ladder has (a climb is lengthened, never copied)");
        const CoreItem &rail = v->stage.slots.v[railIdx], &up = v->stage.slots.v[upIdx], &down = v->stage.slots.v[downIdx];
        const ExtJson *ty = extJsonGet(&rail.rest, "type");
        if (rail.area.h != rail0.area.h + 2 * 40 || rail.area.y != rail0.area.y || rail.area.x != rail0.area.x || rail.area.w != rail0.area.w) return fail(err, "the climb strip is " + std::to_string(rail.area.h) + " px tall, expected " + std::to_string(rail0.area.h + 80));
        if (ty == nullptr || ty->t != 1 || std::strcmp(ty->str, "climb-up") != 0 || numberMember(rail, "arg", -1) != 5) return fail(err, "the lengthened climb strip lost its type or its arg");
        if (rail.hasX && rail.hasY && rail.y != rail.area.y + rail.area.h / 2) return fail(err, "the climb strip's centre does not follow its length");
        if (down.area.y != down0.area.y || down.area.h != down0.area.h) return fail(err, "the strip at the start of the ladder changed");
        if (up.area.y != up0.area.y + 80 || up.area.h != up0.area.h) return fail(err, "the strip at the end of the ladder did not move by two segments");
        std::printf("studio: piece stretch ladder-s: the climb strip grows from %d to %d px (type climb-up, arg 5 kept), the strip at the end moves 80 px, still %d slots\n", rail0.area.h, rail.area.h, v->stage.slots.n);
        v->history.undo(*v);
        v->history.undo(*v);
    }
    // ---- the stairs: a diagonal middle, copies moved by the step ----
    if (!proveOne(pv, *stairs, bg375, 200, 300, 3, err)) return false;
    pngImageFree(&bg330);
    pngImageFree(&bg375);
    std::printf("studio: piece stretch ok\n");
    return true;
}
