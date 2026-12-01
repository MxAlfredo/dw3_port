// The headless proof of the piece library; see smoke_pieces.h.
#include "smoke_pieces.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "../core/png_read.h"
#include "catalogue.h"
#include "edit_commands.h"
#include "i18n.h"
#include "kick_tree.h"
#include "pieces.h"
#include "smoke_edit.h"
#include "stage_browser.h"

namespace {

// What a piece changes, to compare states: the parts, the floor and the counts.
struct Snap {
    std::vector<CoreBackgroundPart> parts;
    int partCount = 0;
    std::vector<uint8_t> floor;
    int slots = 0, objects = 0, spots = 0, errors = 0;
};

Snap snap(const StageView &v) {
    Snap s;
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    s.partCount = static_cast<int>(parts.size());
    s.parts = parts;
    const PngImage *f = planeOf(v, LAYER_FLOOR);
    if (f != nullptr) s.floor.assign(f->px, f->px + static_cast<size_t>(f->w) * f->h);
    s.slots = v.stage.slots.n;
    s.objects = v.stage.objects.n;
    s.spots = v.stage.hiddenSpots.n;
    s.errors = v.errors;
    return s;
}

bool same(const Snap &a, const Snap &b) {
    return a.partCount == b.partCount && a.parts.size() == b.parts.size() && (a.parts.empty() || std::memcmp(a.parts.data(), b.parts.data(), a.parts.size() * sizeof(CoreBackgroundPart)) == 0) &&
           a.floor == b.floor && a.slots == b.slots && a.objects == b.objects && a.spots == b.spots;
}

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// The first problem path that is an error, to name what went wrong.
std::string firstError(const StageView &v) {
    for (int i = 0; i < v.problems.n; i++)
        if (!v.problems.v[i].warning) return std::string(v.problems.v[i].path) + ": " + v.problems.v[i].message;
    return "";
}

int slotNamed(const StageView &v, const std::string &prefix) {
    for (int i = 0; i < v.stage.slots.n; i++)
        if (v.stage.slots.v[i].id != nullptr && std::strncmp(v.stage.slots.v[i].id, prefix.c_str(), prefix.size()) == 0) return i;
    return -1;
}

int numberMember(const CoreItem &it, const char *key, int def) {
    const ExtJson *j = extJsonGet(&it.rest, key);
    return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : def;
}

bool placedState(const StageView &v, const PieceDef &p, int ox, int oy, std::string &err) {
    const std::vector<CoreBackgroundPart> parts = backgroundParts(v.stage);
    const int n = static_cast<int>(parts.size());
    if (n < 1) return fail(err, "no background part after placing");
    const CoreBackgroundPart &q = parts[n - 1];
    if (q.stage != p.artStage || q.fx != p.art.x || q.fy != p.art.y || q.fw != p.art.w || q.fh != p.art.h || q.tx != ox || q.ty != oy)
        return fail(err, "the background part is not the piece's art at its place");
    return true;
}

// The nine background cut-outs the built-in catalogue held until W15c (L70), kept only as test fixtures: the art-piece machinery (parts, masks, slots, floor generated from the dimensions)
// is still the modder's own pieces' path, so the tests register these as the user's pieces.
const char *const kArtFixtures = R"FX(
{"format":"pieces-v1","pieces":[
 {"id":"cliff-drop-22","name":"cliff-drop-22","category":"drops","art":{"stage":405,"rect":[496,856,144,360],"mask":{"add":[[[30,8],[56,8],[66,22],[64,32],[34,28],[30,20]]]}},"floor":[{"rect":[16,0,112,21],"value":1},{"rect":[16,21,112,335],"value":0},{"rect":[16,356,112,4],"value":1}],"slots":[{"name":"drop","type":"drop","arg":22,"rect":[32,0,48,24],"facing":1}]},
 {"id":"ledge-drop-6","name":"ledge-drop-6","category":"drops","art":{"stage":375,"rect":[940,262,140,130],"mask":{"add":[[[50,18],[72,16],[88,34],[86,46],[68,44],[50,30]]]}},"floorFromArt":true,"slots":[{"name":"drop","type":"drop","arg":6,"rect":[52,18,44,16],"facing":1}]},
 {"id":"ladder-3","name":"ladder-3","category":"ladders","art":{"stage":330,"rect":[686,216,80,100],"mask":{"add":[[[32,22],[53,22],[53,65],[32,65]]]}},"floor":[{"rect":[6,0,64,32],"value":1},{"rect":[6,32,64,41],"value":0},{"rect":[6,73,64,27],"value":1}],"slots":[{"name":"down","type":"climb-down","arg":3,"rect":[34,16,32,17],"facing":1},{"name":"up","type":"climb-up","arg":3,"rect":[10,67,36,19],"facing":5}]},
 {"id":"ladder-5","name":"ladder-5","category":"ladders","art":{"stage":330,"rect":[776,258,72,136],"mask":{"add":[[[26,18],[48,18],[48,100],[46,118],[16,118],[16,106],[26,100]]]}},"floor":[{"rect":[4,0,64,34],"value":1},{"rect":[4,34,64,73],"value":0},{"rect":[4,107,64,29],"value":1}],"slots":[{"name":"down","type":"climb-down","arg":5,"rect":[24,14,40,21],"facing":1},{"name":"up","type":"climb-up","arg":5,"rect":[8,101,38,20],"facing":5}]},
 {"id":"ladder-6","name":"ladder-6","category":"ladders","art":{"stage":405,"rect":[420,1100,80,140],"mask":{"add":[[[26,24],[44,13],[52,118],[30,126]]]}},"floor":[{"rect":[8,0,64,30],"value":1},{"rect":[8,30,64,89],"value":0},{"rect":[8,119,64,21],"value":1}],"slots":[{"name":"down","type":"climb-down","arg":6,"rect":[12,12,35,19],"facing":7},{"name":"up","type":"climb-up","arg":6,"rect":[32,111,36,20],"facing":3}]},
 {"id":"ladder-15","name":"ladder-15","category":"ladders","art":{"stage":405,"rect":[400,796,80,288],"mask":{"add":[[[28,16],[52,16],[53,200],[50,266],[22,268],[25,200]]]}},"floor":[{"rect":[8,0,60,29],"value":1},{"rect":[8,29,60,233],"value":0},{"rect":[8,262,60,26],"value":1}],"slots":[{"name":"down","type":"climb-down","arg":15,"rect":[30,12,34,18],"facing":1},{"name":"up","type":"climb-up","arg":15,"rect":[12,255,36,21],"facing":5}]},
 {"id":"stairs-48","name":"stairs-48","category":"stairs","art":{"stage":375,"rect":[720,330,200,180],"mask":{"add":[[[141,0],[200,0],[200,2],[62,174],[10,164]]]}},"floorFromArt":true,"slots":[]},
 {"id":"bridge-slope","name":"bridge-slope","category":"bridges","art":{"stage":330,"rect":[1150,180,514,330],"mask":{"add":[[[22,164],[100,166],[131,158],[200,105],[280,50],[325,12],[350,0],[514,0],[514,150],[440,190],[340,250],[250,300],[210,330],[150,330],[40,290]]],"subtract":[[[72,244],[106,244],[106,314],[72,314]]]}},"floorFromArt":true,"slots":[]},
 {"id":"arena-building","name":"arena-building","category":"buildings","art":{"stage":330,"rect":[696,176,276,240],"mask":{"add":[[[22,46],[70,42],[72,0],[140,0],[140,28],[200,36],[262,42],[270,100],[273,200],[262,214],[200,226],[160,236],[54,162],[40,125],[22,104]]]}},"floorFromArt":true,"slots":[{"name":"door","type":"exit","rect":[206,192,50,30],"facing":1}]}
]}
)FX";

} // namespace

bool smokeRegisterArtPieces(std::string &err) {
    std::vector<PieceDef> list;
    std::string e;
    if (!piecesParse(kArtFixtures, list, e)) return fail(err, "the art piece fixtures do not parse: " + e);
    for (const PieceDef &p : list) {
        std::string why;
        if (pieceFind(p.id) == nullptr && !pieceSaveUser(p, why)) return fail(err, "registering the fixture " + p.id + ": " + why);
    }
    return true;
}

// The cells of floor.png / floor1.png of the stage's own planes, as they are (empty: the plane is absent).
std::vector<uint8_t> planeBytes(const StageView &v, LayerId layer) {
    const PngImage *im = planeOf(v, layer);
    return im == nullptr ? std::vector<uint8_t>() : std::vector<uint8_t>(im->px, im->px + static_cast<size_t>(im->w) * im->h);
}

// A plane that is absent counts as all 0 (a floor1 the piece created and Remove left all 0 is the same as none).
bool samePlane(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
    if (a.empty() || b.empty()) {
        const std::vector<uint8_t> &x = a.empty() ? b : a;
        return std::all_of(x.begin(), x.end(), [](uint8_t c) { return c == 0; });
    }
    return a == b;
}

bool runCopiedFloorTest(StageView &v, std::string &err) {
    std::string why;
    int placed = 0;
    long long cellsChecked = 0, floor1Checked = 0;
    for (const char *id : {"ledge-drop-6", "stairs-48", "bridge-slope", "arena-building"}) {
        const PieceDef *p = pieceFind(id);
        if (p == nullptr || !p->floorFromArt || !p->floor.empty()) return fail(err, std::string(id) + " is not a piece that copies its floor (floorFromArt, no generated stamps)");
        PieceDef res;
        if (!pieceResolveFloor(*p, res, why)) return fail(err, std::string(id) + ": " + why);
        if (res.floor.empty()) return fail(err, std::string(id) + ": resolving gave no floor cells");
        PngImage ofl = {}, ofl1 = {};
        if (!stageReadOriginalFloor(p->artStage, ofl)) return fail(err, "the export of stage " + std::to_string(p->artStage) + " has no floor.png");
        const bool has1 = stageReadOriginalFloor1(p->artStage, ofl1);
        const std::vector<uint8_t> mask = pieceMaskPixels(*p);
        const std::vector<uint8_t> f0 = planeBytes(v, LAYER_FLOOR), f10 = planeBytes(v, LAYER_FLOOR1);
        const Snap base = snap(v);
        const int OX = 100, OY = 60;
        int ox = 0, oy = 0;
        pieceFitOrigin(v, *p, OX, OY, &ox, &oy);
        if (pieceBounds(*p).w > v.mapW || pieceBounds(*p).h > v.mapH) {
            pngImageFree(&ofl);
            pngImageFree(&ofl1);
            continue; // the map cannot hold it
        }
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(v, *p, ox, oy, why);
        if (c == nullptr) return fail(err, std::string("placing ") + id + " gave no command: " + why);
        const int depth = v.history.undoDepth();
        v.history.run(v, std::move(c));
        if (v.history.undoDepth() != depth + 1) return fail(err, std::string("placing ") + id + " is not ONE undo step");
        const PieceRecord rec = pieceRecords(v).back();
        if (!rec.copiedFloor || !rec.hasFloor || rec.stamp.empty()) return fail(err, std::string("the record of ") + id + " does not say its floor was copied");
        const std::vector<uint8_t> f1 = planeBytes(v, LAYER_FLOOR), f11 = planeBytes(v, LAYER_FLOOR1);
        long long bad = 0;
        for (int y = 0; y < p->art.h; y++)
            for (int x = 0; x < p->art.w; x++) {
                const size_t at = static_cast<size_t>(oy + y) * v.mapW + ox + x;
                const bool inside = mask[static_cast<size_t>(y) * p->art.w + x] != 0;
                const uint8_t src = ofl.px[static_cast<size_t>(p->art.y + y) * ofl.w + p->art.x + x];
                if (inside ? f1[at] != src : f1[at] != f0[at]) bad++;
                cellsChecked += inside ? 1 : 0;
                if (has1 && inside && !f11.empty()) {
                    floor1Checked++;
                    if (f11[at] != ofl1.px[static_cast<size_t>(p->art.y + y) * ofl1.w + p->art.x + x]) bad++;
                }
            }
        if (bad != 0) return fail(err, std::string(id) + ": " + std::to_string(bad) + " placed cells differ from the export's floor under the art");
        std::string e2;
        const std::vector<PieceRecord> back = pieceRecords(v);
        if (back.empty() || back.back().stamp != rec.stamp || back.back().copiedFloor != rec.copiedFloor || back.back().hasFloor1 != rec.hasFloor1 || back.back().stamp1 != rec.stamp1) return fail(err, "the record does not round-trip its floor windows");
        std::unique_ptr<EditCommand> rm = makeRemovePieceCommand(v, rec.id, why);
        if (rm == nullptr) return fail(err, std::string("removing ") + id + " gave no command: " + why);
        v.history.run(v, std::move(rm));
        if (!samePlane(planeBytes(v, LAYER_FLOOR), f0) || planeBytes(v, LAYER_FLOOR) != f0 || !samePlane(planeBytes(v, LAYER_FLOOR1), f10) || !same(snap(v), base)) return fail(err, std::string("Remove did not give back the floor of ") + id + " byte for byte");
        v.history.undo(v); // the removal
        if (planeBytes(v, LAYER_FLOOR) != f1) return fail(err, std::string("undoing the removal of ") + id + " did not bring the copied floor back");
        v.history.undo(v); // the placing
        if (planeBytes(v, LAYER_FLOOR) != f0 || !samePlane(planeBytes(v, LAYER_FLOOR1), f10)) return fail(err, std::string("undo did not give back the floor of ") + id);
        pngImageFree(&ofl);
        pngImageFree(&ofl1);
        placed++;
    }
    if (placed < 3) return fail(err, "fewer than three of the four fixed pieces fit the map: the proof did not run (" + std::to_string(placed) + ")");
    { // a stretchable piece that copies its floor: the copied cells repeat with the middle segment, and Remove still gives the floor back
        PieceDef st = *pieceFind("stairs-48");
        st.id = "stairs-48-long";
        st.name = "stairs-48-long";
        st.stretch.on = true;
        st.stretch.sx = 0;
        st.stretch.sy = 20;
        st.stretch.fx = 0;
        st.stretch.fy = 60;
        if (!pieceSaveUser(st, why)) return fail(err, "saving the stretchable copy: " + why);
        const PieceDef *use = pieceFind(st.id);
        const std::vector<uint8_t> f0 = planeBytes(v, LAYER_FLOOR);
        const Snap base = snap(v);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(v, *use, 100, 40, why);
        if (c == nullptr) return fail(err, "placing the stretchable stairs gave no command: " + why);
        v.history.run(v, std::move(c));
        const PieceRecord r1 = pieceRecords(v).back();
        std::unique_ptr<EditCommand> sc = makeStretchPieceCommand(v, r1.id, 3, why);
        if (sc == nullptr) return fail(err, "stretching the copied-floor stairs gave no command: " + why);
        v.history.run(v, std::move(sc));
        const PieceRecord r3 = pieceRecords(v).back();
        if (!r3.copiedFloor || !r3.hasFloor || r3.win.h <= r1.win.h) return fail(err, "the stretched piece's floor window did not grow with the piece (" + std::to_string(r1.win.h) + " -> " + std::to_string(r3.win.h) + ")");
        std::unique_ptr<EditCommand> rm = makeRemovePieceCommand(v, r3.id, why);
        if (rm == nullptr) return fail(err, "removing the stretched piece gave no command: " + why);
        v.history.run(v, std::move(rm));
        if (planeBytes(v, LAYER_FLOOR) != f0 || !same(snap(v), base)) return fail(err, "Remove did not give back the floor of the stretched piece byte for byte");
        v.history.undo(v);
        v.history.undo(v);
        v.history.undo(v);
        if (planeBytes(v, LAYER_FLOOR) != f0) return fail(err, "undo did not give back the floor of the stretched piece");
        std::string e3;
        if (!pieceDeleteUser(st.id, e3)) return fail(err, "deleting the stretchable copy: " + e3);
    }
    // an object library variant keeps the original's y-sort offset (the tower of stage 330 is sorted at 93 under its y)
    const std::vector<ObjectVariant> &vars = objectVariants(330);
    bool sorted = false;
    for (const ObjectVariant &o : vars) sorted = sorted || (o.hasSortY && o.frame == 0 && o.sortOff == 93);
    if (!vars.empty() && !sorted) return fail(err, "the object variants of stage 330 lost the y-sort offset of the tower (93)");
    for (const ObjectVariant &o : vars) {
        if (!o.hasSortY || o.frame != 0 || o.sortOff != 93) continue;
        const Snap before = snap(v);
        std::unique_ptr<EditCommand> c = makePlaceObjectCommand(v, o, 300, 300, why);
        if (c == nullptr) return fail(err, "placing the tower variant gave no command: " + why);
        v.history.run(v, std::move(c));
        const CoreItem &it = v.stage.objects.v[v.stage.objects.n - 1];
        if (numberMember(it, "sortY", 0) != it.y + 93) return fail(err, "the placed tower does not keep its y-sort offset");
        v.history.undo(v);
        if (!same(snap(v), before)) return fail(err, "undo did not take the tower away");
        break;
    }
    std::printf("studio: pieces copied floor: %d pieces (ledge, stairs, bridge, arena) placed: %lld floor cells and %lld floor1 cells equal the export under the art, 0 mismatches; Remove and undo give the floor back byte for byte\n", placed, cellsChecked, floor1Checked);
    return true;
}

bool runPiecesTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView *v = pv.get();
    if (v->readOnly || v->patch) return fail(err, "--studio-test-pieces needs a mod stage (run it on a scratch copy of training-field:lower)");
    const std::vector<PieceDef> &cat = pieceCatalogue();
    int builtin = 0;
    for (const PieceDef &p : cat) builtin += p.builtin ? 1 : 0;
    // W15c (L70): the built-in catalogue is standalone sprites only; a cut-out of the scenery is the modder's own work. The one exception (W26, L181) is the
    // game's own marks of a dig hole and a Submarimon port, which the Place tool adds under the slot it makes.
    for (const PieceDef &p : cat)
        if (p.builtin && p.hasArt && p.id != "dig-hole-mark" && p.id != "submarimon-port-mark") return fail(err, "the starter catalogue still holds the background cut-out " + p.id + ": only pieces that have their own picture stay");
    if (builtin != 98) return fail(err, "the starter catalogue has " + std::to_string(builtin) + " pieces, expected the 96 sprite pieces (27 of W15c + 69 of W15e) and the 2 marks (W26)");
    {
        const PieceDef *tower = pieceFind("launch-tower"); // W15e: the tower now has its real foot (63x31 closed cells from the original's floor)
        if (tower == nullptr || tower->floor.empty() || tower->objects.empty() || !tower->objects[0].hasSortY) return fail(err, "studio: the launch tower has no foot: its closed cells and y-sort line from the original's floor are missing");
        for (const PieceDef &p : cat) // a backdrop (depth 2) and a decal never block
            if (p.builtin && !p.objects.empty() && p.objects[0].depth == 2 && !p.floor.empty()) return fail(err, "studio: " + p.id + " is drawn at depth 2 but has closed cells");
    }
    for (const char *id : {"palm-tree", "launch-tower", "net-panels"})
        if (pieceFind(id) == nullptr) return fail(err, std::string("the starter catalogue lacks ") + id);
    { // the file format round-trips every piece (numbers only: no name or text of the game is in it)
        std::vector<PieceDef> back;
        std::string e;
        if (!piecesParse(piecesToJson(cat), back, e) || back.size() != cat.size()) return fail(err, "the catalogue does not round-trip through pieces-v1: " + e);
        for (size_t i = 0; i < back.size(); i++)
            if (back[i].id != cat[i].id || back[i].floor.size() != cat[i].floor.size() || back[i].slots.size() != cat[i].slots.size() || back[i].art.w != cat[i].art.w) return fail(err, "the piece " + cat[i].id + " changed in a round trip");
    }
    std::printf("studio: pieces catalogue: %d starter pieces (no background art among them), pieces-v1 round-trips\n", builtin);
    for (const PieceDef &p : cat) { // every starter piece is made of objects: its sheet and frames exist in the export, and a prop that blocks has closed cells at its foot
        if (!p.builtin || p.objects.empty()) continue;
        for (const PieceObject &o : p.objects) {
            const std::string folder = originalStageFolder("s" + std::string(o.sheet < 100 ? "0" : "") + std::to_string(o.sheet));
            std::ifstream f(folder + "/objects/objects.json", std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            const int last = o.hasCycle ? o.cycleLast : o.frame;
            for (int fr = o.hasCycle ? o.cycleFirst : o.frame; fr <= last; fr++)
                if (folder.empty() || text.find("\"frame\": " + std::to_string(fr) + ",") == std::string::npos) return fail(err, p.id + ": frame " + std::to_string(fr) + " is not in the exported sheet of stage " + std::to_string(o.sheet));
        }
    }
    // ---- a frame the game blends draws without its black ground (L118): the lettered banner of stage 385 is drawn "add", where black adds nothing ----
    {
        KickTreeImage im;
        std::string cwhy;
        if (!stageFrameCompose(catalogue().dataDir, 385, 71, im, cwhy)) return fail(err, "the banner frame 71 of stage 385 cannot be composed: " + cwhy);
        int black = 0, lit = 0;
        for (size_t i = 0; i + 3 < im.rgba.size(); i += 4) {
            if (im.rgba[i + 3] == 0) continue;
            if (std::max(im.rgba[i], std::max(im.rgba[i + 1], im.rgba[i + 2])) == 0) black++;
            else lit++;
        }
        const int total = im.w * im.h;
        std::printf("studio: pieces blended frame 385:71 (add): %d of %d px are black and opaque (the game adds nothing there), %d carry the lettering\n", black, total, lit);
        if (black != 0 || lit == 0) return fail(err, "the 'add' frame 385:71 still draws its black ground (" + std::to_string(black) + " opaque black px) or lost its lettering (" + std::to_string(lit) + " px)");
    }

    // ---- the foot of a prop sits under its drawing (L118): the closed cells against the lowest opaque rows and the span of the bottom ones ----
    {
        int checked = 0, exact = 0;
        double worstX = 0, worstY = 0, sumX = 0, sumY = 0;
        std::string worstId;
        for (const PieceDef &p : cat) {
            if (!p.builtin || p.objects.empty() || p.floor.empty()) continue;
            int fx0 = 1 << 20, fx1 = -(1 << 20), fy1 = -(1 << 20);
            for (const PieceStamp &st : p.floor) {
                if (st.isPoly || st.isRuns || st.value != 0) continue;
                fx0 = std::min(fx0, st.r.x);
                fx1 = std::max(fx1, st.r.x + st.r.w);
                fy1 = std::max(fy1, st.r.y + st.r.h);
            }
            if (fx1 < fx0) continue;
            int by = -(1 << 20);
            std::vector<std::pair<int, int>> px; // opaque pixels in piece coordinates
            for (const PieceObject &o : p.objects) {
                KickTreeImage im;
                std::string cwhy;
                if (!stageFrameCompose(catalogue().dataDir, o.sheet, o.frame, im, cwhy)) return fail(err, p.id + ": its frame cannot be composed: " + cwhy);
                for (int y = 0; y < im.h; y++)
                    for (int x = 0; x < im.w; x++)
                        if (im.rgba[(static_cast<size_t>(y) * im.w + x) * 4 + 3] != 0) {
                            px.push_back({o.dx - im.originX + x, o.dy - im.originY + y});
                            by = std::max(by, o.dy - im.originY + y + 1);
                        }
            }
            int sx0 = 1 << 20, sx1 = -(1 << 20);
            for (const auto &q : px)
                if (q.second >= by - 10) {
                    sx0 = std::min(sx0, q.first);
                    sx1 = std::max(sx1, q.first + 1);
                }
            const double ex = (fx0 + fx1) / 2.0 - (sx0 + sx1) / 2.0, ey = fy1 - by;
            checked++;
            exact += std::fabs(ex) <= 0.5 && ey == 1 ? 1 : 0; // the rule of the synthesized feet: the centre of the base, the bottom one pixel under it
            sumX += std::fabs(ex);
            sumY += std::fabs(ey);
            if (std::fabs(ex) + std::fabs(ey) > worstX + worstY) {
                worstX = std::fabs(ex);
                worstY = std::fabs(ey);
                worstId = p.id;
            }
            // the original's own feet are fused with their neighbours (up to 4.5 px off in x, from 1 above to 6 under the base); a foot made for a piece must do better than that
            if (std::fabs(ex) > 4.5 || ey < -2 || ey > 6) return fail(err, p.id + ": its foot is " + std::to_string(ex) + " px off the centre of the drawing's base and " + std::to_string(ey) + " px under its lowest row (allowed: 4.5 and -2 to 6)");
        }
        std::printf("studio: pieces feet: %d props, centre error mean %.2f px, base error mean %.2f px; worst %s (%.1f, %.1f); %d sit on the rule\n", checked, sumX / std::max(checked, 1), sumY / std::max(checked, 1), worstId.c_str(), worstX, worstY, exact);
        if (exact < 38) return fail(err, "only " + std::to_string(exact) + " starter props have the foot the rule gives (centre of the base within half a pixel, bottom one pixel under it), expected the 38 synthesized ones");
        if (checked < 60) return fail(err, "only " + std::to_string(checked) + " starter props have a foot to measure, expected at least 60");
    }
    if (!smokeRegisterArtPieces(err)) return false;

    // ---- the s405 drop piece on training-field:lower ----
    const PieceDef *drop = pieceFind("cliff-drop-22");
    const int wall = 16 * 22 - 17; // 335 px: map-rules.md rule 3.2
    const Snap start = snap(*v);
    const int depth0 = v->history.undoDepth();
    const int OX = 400, OY = 40;
    std::string why;
    std::unique_ptr<EditCommand> cmd = makePlacePieceCommand(*v, *drop, OX, OY, why);
    if (cmd == nullptr) return fail(err, "placing the drop piece gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    if (v->history.undoDepth() != depth0 + 1) return fail(err, "placing the piece is not ONE undo step");
    const Snap placed = snap(*v);
    if (placed.partCount != start.partCount + 1) return fail(err, "the piece did not add exactly one backgroundPart");
    if (!placedState(*v, *drop, OX, OY, err)) return false;
    const PngImage *fl = planeOf(*v, LAYER_FLOOR);
    // the wall: 335 px of closed floor under the lip, exactly (the lip above and the landing below are flat)
    const int wy = 21, wx = 16 + 40;
    int run = 0;
    for (int y = OY + wy; y < OY + wy + wall + 20 && y < v->mapH; y++) {
        if (fl->px[static_cast<size_t>(y) * fl->w + OX + wx] == 0) run++;
        else if (run > 0) break;
    }
    if (run != wall) return fail(err, "the wall is " + std::to_string(run) + " px high, expected " + std::to_string(wall));
    if (fl->px[static_cast<size_t>(OY + wy - 1) * fl->w + OX + wx] != 1 || fl->px[static_cast<size_t>(OY + wy + wall) * fl->w + OX + wx] != 1) return fail(err, "the lip above or the landing below the wall is not flat");
    for (int x = OX + 16; x < OX + 16 + 112; x++)
        if (fl->px[static_cast<size_t>(OY + wy + 5) * fl->w + x] != 0 || fl->px[static_cast<size_t>(OY + wy + wall - 1) * fl->w + x] != 0) return fail(err, "the wall does not cover its whole width");
    const int si = slotNamed(*v, "cliff-drop-22-drop");
    if (si < 0 || v->stage.slots.n != start.slots + 1) return fail(err, "the drop slot is missing");
    const CoreItem &sl = v->stage.slots.v[si];
    const ExtJson *ty = extJsonGet(&sl.rest, "type");
    if (ty == nullptr || ty->t != 1 || std::strcmp(ty->str, "drop") != 0 || numberMember(sl, "arg", -1) != 22) return fail(err, "the slot is not a drop with arg 22");
    if (!sl.hasArea || sl.area.x != OX + 32 || sl.area.y != OY || sl.area.w != 48 || sl.area.h != 24 || sl.area.facing != 1) return fail(err, "the trigger strip of the drop is not at the piece's place");
    for (int y = sl.area.y; y < sl.area.y + wy; y++) // the strip stands on flat floor (map-rules.md section 3: over floor 1)
        for (int x = sl.area.x; x < sl.area.x + sl.area.w; x++)
            if (fl->px[static_cast<size_t>(y) * fl->w + x] != 1) return fail(err, "the trigger strip is not on flat floor");
    if (v->errors != start.errors) return fail(err, "placing the piece made the stage invalid: " + firstError(*v));
    std::printf("studio: pieces placed cliff-drop-22 at (%d,%d): 1 backgroundPart [%d,%d,%d,%d] of stage 405, wall %d px (16 x 22 - 17) of closed floor, strip %dx%d at (%d,%d) facing 1, slot drop arg 22, %d errors\n", OX, OY,
                drop->art.x, drop->art.y, drop->art.w, drop->art.h, run, sl.area.w, sl.area.h, sl.area.x, sl.area.y, v->errors);

    v->history.undo(*v);
    if (!same(snap(*v), start) || v->history.canUndo() != (depth0 > 0)) return fail(err, "one undo did not take the whole piece away (parts, floor, slots)");
    v->history.redo(*v);
    if (!same(snap(*v), placed)) return fail(err, "redo did not bring the whole piece back");
    std::printf("studio: pieces undo removes the part, the floor cells and the slot (equal to the start); redo puts them back\n");

    if (!smokeSaveView(*v, err) || !smokeReopen(pv, err)) return false;
    v = pv.get();
    if (!same(snap(*v), placed) || v->errors != start.errors) return fail(err, "the piece is not the same after a save and reopen");
    std::printf("studio: pieces saved and reopened: the part, the wall and the slot are there, %d errors\n", v->errors);

    // ---- removing a placed piece is one edit ----
    const std::string recId = pieceRecordAt(*v, OX + 60, OY + 100);
    const std::vector<PieceRecord> recsNow = pieceRecords(*v);
    const PieceRecord *recNow = pieceRecordFind(recsNow, recId);
    if (recNow == nullptr || recNow->piece != "cliff-drop-22") return fail(err, "the placed piece is not found under the cursor");
    const int depth1 = v->history.undoDepth();
    cmd = makeRemovePieceCommand(*v, recId, why);
    if (cmd == nullptr) return fail(err, "removing the piece gave no command: " + why);
    v->history.run(*v, std::move(cmd));
    const Snap removed = snap(*v);
    if (v->history.undoDepth() != depth1 + 1 || removed.partCount != start.partCount || removed.slots != start.slots || slotNamed(*v, "cliff-drop-22-") >= 0) return fail(err, "removing the piece is not one edit that takes its part and slot");
    fl = planeOf(*v, LAYER_FLOOR); // the view was reopened: its planes are new
    for (int y = OY + wy; y < OY + wy + wall; y++)
        if (fl->px[static_cast<size_t>(y) * fl->w + OX + wx] != start.floor[static_cast<size_t>(y) * fl->w + OX + wx]) return fail(err, "the wall cells are not what they were before the piece");
    v->history.undo(*v);
    if (!same(snap(*v), placed)) return fail(err, "undo of the removal did not bring the piece back");
    std::printf("studio: pieces removing the placed piece is one edit (part, slot, floor back to flat); undo restores it\n");
    v->history.undo(*v);

    // ---- W13: a placed piece is a record of "pieces" in stage.json ----
    {
        auto recCount = [&]() {
            const ExtJson *l = extJsonGet(&v->stage.other, "pieces");
            return l != nullptr && l->t == 4 ? l->n : 0;
        };
        const int before0 = recCount();
        const Snap s0 = snap(*v);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *drop, OX, OY, why);
        if (c == nullptr) return fail(err, "placing the drop piece for the record gave no command: " + why);
        v->history.run(*v, std::move(c));
        if (recCount() != before0 + 1) return fail(err, "placing a piece left no record in \"pieces\"");
        std::vector<PieceRecord> recs = pieceRecords(*v);
        const PieceRecord &r = recs.back();
        if (r.piece != "cliff-drop-22" || r.x != OX || r.y != OY || !r.hasPart || !r.hasFloor || r.slots.size() != 1 || !r.objects.empty() || r.bounds.w < drop->art.w) return fail(err, "the record does not say what the piece generated");
        const std::string rid = r.id;
        const Snap placedS = snap(*v);
        if (!smokeSaveView(*v, err) || !smokeReopen(pv, err)) return false; // the record is a member of stage.json: it survives a save and a reopen
        v = pv.get();
        const std::vector<PieceRecord> back = pieceRecords(*v);
        if (back.size() != recs.size() || back.back().id != r.id || back.back().stamp != r.stamp || back.back().before != r.before || back.back().slots != r.slots || !same(snap(*v), placedS) || v->errors != start.errors)
            return fail(err, "the record is not the same after a save and reopen: " + firstError(*v));
        // select by clicking inside its bounds, also where no art or strip stands
        if (!pieceSelectAt(*v, r.bounds.x + r.bounds.w - 2, r.bounds.y + r.bounds.h - 2, ItemRef()) || v->pieceSelId != rid) return fail(err, "a click inside the record's bounds did not select the piece");
        PieceRecord sel;
        if (pieceSelection(*v, &sel) < 0 || sel.id != rid) return fail(err, "the selection does not give the record");
        // move: everything it generated moves, in one edit
        const PngImage *fl2 = planeOf(*v, LAYER_FLOOR);
        const int slotBefore = slotNamed(*v, r.slots[0]);
        const int ax = v->stage.slots.v[slotBefore].area.x, ay = v->stage.slots.v[slotBefore].area.y;
        const int d1 = v->history.undoDepth();
        const int DX = 24, DY = 8;
        if (!pieceMoveSelected(*v, DX, DY, why)) return fail(err, "moving the piece failed: " + why);
        if (v->history.undoDepth() != d1 + 1) return fail(err, "moving the piece is not ONE undo step");
        const std::vector<PieceRecord> moved = pieceRecords(*v);
        const PieceRecord *mr = pieceRecordFind(moved, rid);
        const int si2 = slotNamed(*v, r.slots[0]);
        if (mr == nullptr || mr->x != OX + DX || mr->y != OY + DY || mr->bounds.x != r.bounds.x + DX || si2 < 0 || v->stage.slots.v[si2].area.x != ax + DX || v->stage.slots.v[si2].area.y != ay + DY) return fail(err, "moving the piece did not move the record and its strip: " + std::to_string(mr != nullptr ? mr->x : -1) + "," + std::to_string(mr != nullptr ? mr->bounds.x : -1) + " slot " + std::to_string(si2) + " area " + std::to_string(si2 >= 0 ? v->stage.slots.v[si2].area.x : -1) + " want " + std::to_string(ax + DX) + " slots " + std::to_string(mr != nullptr ? mr->slots.size() : 99) + " first " + (mr != nullptr && !mr->slots.empty() ? mr->slots[0] : std::string("-")) + " id " + (si2 >= 0 ? v->stage.slots.v[si2].id : "-"));
        const std::vector<CoreBackgroundPart> pq = backgroundParts(v->stage);
        const int pn = static_cast<int>(pq.size());
        if (pq[pn - 1].tx != OX + DX || pq[pn - 1].ty != OY + DY || pn != placedS.partCount) return fail(err, "moving the piece did not move its part (in the same place of the list)");
        fl2 = planeOf(*v, LAYER_FLOOR);
        const int wx2 = OX + DX + wx, wy2 = OY + DY + wy;
        if (fl2->px[static_cast<size_t>(wy2 + 5) * fl2->w + wx2] != 0 || fl2->px[static_cast<size_t>(wy2 - 1) * fl2->w + wx2] != 1) return fail(err, "the wall did not move with the piece");
        if (v->errors != start.errors) return fail(err, "moving the piece made the stage invalid: " + firstError(*v));
        v->history.undo(*v);
        if (!same(snap(*v), placedS)) return fail(err, "undo of the move did not leave the piece where it was");
        v->history.redo(*v);
        // remove: the floor, parts, slots and objects equal the state before placing, byte for byte
        const int d2 = v->history.undoDepth();
        std::string rm;
        if (!pieceRemoveSelected(*v, rm)) return fail(err, "removing the piece failed: " + rm);
        if (v->history.undoDepth() != d2 + 1) return fail(err, "removing the piece is not ONE undo step");
        if (!same(snap(*v), s0) || recCount() != before0) return fail(err, "after removing the moved piece the stage is not what it was before placing it (floor, parts, slots)");
        v->history.undo(*v); // the removal
        v->history.undo(*v); // the move (the history starts again at the reopen: the placing is before it)
        if (!same(snap(*v), placedS) || recCount() != before0 + 1) return fail(err, "undoing the removal and the move did not bring the piece back where it was placed");
        v->history.redo(*v);
        v->history.redo(*v);
        if (!same(snap(*v), s0) || recCount() != before0) return fail(err, "redoing the move and the removal did not leave the start state");
        std::printf("studio: pieces record: one record per piece (%d slot, part, floor window %dx%d), selected by its bounds, moved by (%d,%d) as one edit with the part, strip and wall, removed back to the exact start, undo/redo ok\n",
                    static_cast<int>(r.slots.size()), r.win.w, r.win.h, DX, DY);
    }
    { // a piece with no art (objects and a kick tree only) selects, moves and removes too, and an old baked part with no record stays plain texture
        const PieceDef *palm = pieceFind("palm-tree");
        const PieceDef *tower = pieceFind("launch-tower");
        if (palm == nullptr || tower == nullptr) return fail(err, "the starter catalogue lacks palm-tree or launch-tower");
        for (const PieceDef *pd : {palm, tower}) {
            const Snap s1 = snap(*v);
            std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *pd, 300, 300, why);
            if (c == nullptr) return fail(err, "placing " + pd->id + " gave no command: " + why);
            v->history.run(*v, std::move(c));
            const std::vector<PieceRecord> rs = pieceRecords(*v);
            if (rs.empty() || rs.back().hasPart) return fail(err, pd->id + " has no art: its record must not have a part");
            const PieceRecord rr = rs.back();
            if (!pieceSelectAt(*v, rr.bounds.x, rr.bounds.y, ItemRef())) return fail(err, "a piece with no art could not be selected");
            if (!pieceMoveSelected(*v, 10, 10, why)) return fail(err, "a piece with no art could not move: " + why);
            const Snap s2 = snap(*v);
            if (s2.objects != s1.objects + static_cast<int>(pd->objects.size()) || s2.spots != s1.spots + static_cast<int>(pd->hiddenSpots.size())) return fail(err, "moving changed how many items there are");
            if (!pieceRemoveSelected(*v, why)) return fail(err, "a piece with no art could not be removed: " + why);
            if (!same(snap(*v), s1)) return fail(err, "removing " + pd->id + " left something behind");
            v->history.undo(*v);
            v->history.undo(*v);
            v->history.undo(*v);
            if (!same(snap(*v), s1)) return fail(err, "undo did not take " + pd->id + " away");
        }
        std::printf("studio: pieces record without art: the palm tree and the launch tower select, move and remove as records\n");
    }
    { // an unknown piece id and a missing generated item are flagged; the record still removes what it names
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *drop, OX, OY, why);
        v->history.run(*v, std::move(c));
        const std::string rid = pieceRecords(*v).back().id;
        std::unique_ptr<EditCommand> rn = makeSetStageMemberCommand(*v, "pieces", [&]() {
            char *text = nullptr;
            size_t len = 0;
            extJsonWrite(extJsonGet(&v->stage.other, "pieces"), &text, &len);
            std::string t(text, len);
            std::free(text);
            for (size_t at; (at = t.find("\"cliff-drop-22\"")) != std::string::npos;) t.replace(at, 15, "\"no-such-piece\"");
            return t;
        }(), "rename the piece");
        v->history.run(*v, std::move(rn));
        revalidateStage(*v);
        bool unknown = false;
        for (int i = 0; i < v->problems.n; i++) unknown = unknown || std::string(v->problems.v[i].message) == trf("the piece \"%s\" is not in your piece library: the record still moves and removes what it placed", "no-such-piece");
        if (!unknown) return fail(err, "a record of an unknown piece was not flagged");
        const int si = slotNamed(*v, "cliff-drop-22-drop");
        std::unique_ptr<EditCommand> del = makeDeleteItemCommand(*v, ItemRef{ItemKind::Slot, si});
        v->history.run(*v, std::move(del));
        revalidateStage(*v);
        bool missing = false;
        for (int i = 0; i < v->problems.n; i++) missing = missing || (std::string(v->problems.v[i].path).rfind("/pieces/", 0) == 0 && std::string(v->problems.v[i].message).find("slot") != std::string::npos);
        if (!missing) return fail(err, "a record whose slot is missing was not flagged");
        if (!pieceSelectAt(*v, OX + 60, OY + 100, ItemRef()) || !pieceRemoveSelected(*v, why)) return fail(err, "a damaged record could not be removed: " + why);
        revalidateStage(*v);
        for (int i = 0; i < 4; i++) v->history.undo(*v);
        std::printf("studio: pieces record validation: an unknown piece id and a missing slot are flagged; a damaged record still removes\n");
    }

    // ---- every starter piece: places, validates and comes back out with one undo ----
    int tried = 0, sprites = 0;
    for (const PieceDef &p : std::vector<PieceDef>(pieceCatalogue())) {
        if (!p.builtin) continue;
        const Snap before = snap(*v);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, p, 100, 100, why);
        if (c == nullptr) return fail(err, "placing " + p.id + " gave no command: " + why);
        v->history.run(*v, std::move(c));
        const bool door = !p.slots.empty() && p.slots[0].type == "exit"; // an exit has no target stage until the Inspector gives it one
        if (!door && v->errors != before.errors) return fail(err, "placing " + p.id + " made the stage invalid: " + firstError(*v));
        if (p.hasArt && snap(*v).partCount != before.partCount + 1) return fail(err, p.id + " did not add one part");
        if (p.slots.size() > 0 && snap(*v).slots != before.slots + static_cast<int>(p.slots.size())) return fail(err, p.id + " did not add its slots");
        if (!p.objects.empty() && snap(*v).objects != before.objects + static_cast<int>(p.objects.size())) return fail(err, p.id + " did not add its objects");
        if (!p.hiddenSpots.empty() && snap(*v).spots != before.spots + static_cast<int>(p.hiddenSpots.size())) return fail(err, p.id + " did not add its hidden spots");
        if (!p.objects.empty()) { // a sprite piece: its objects carry the original's sheet, frame, depth, margin, cycle and y-sort line (an offset from the origin), and a prop's foot is closed floor
            int ox = 0, oy = 0;
            pieceFitOrigin(*v, p, 100, 100, &ox, &oy);
            const PngImage *ff = planeOf(*v, LAYER_FLOOR);
            for (const PieceObject &po : p.objects) {
                bool found = false;
                for (int i = 0; i < v->stage.objects.n; i++) {
                    const CoreItem &it = v->stage.objects.v[i];
                    if (it.id == nullptr || std::strncmp(it.id, (p.id + "-").c_str(), p.id.size() + 1) != 0 || numberMember(it, "frame", -1) != po.frame || it.x != ox + po.dx || it.y != oy + po.dy) continue;
                    found = numberMember(it, "sheet", 0) == po.sheet && numberMember(it, "depth", 0) == po.depth && numberMember(it, "margin", 0) == po.margin &&
                            numberMember(it, "sortY", 0) == (po.hasSortY ? oy + po.sortY : 0) && numberMember(it, "cycleFirst", 0) == (po.hasCycle ? po.cycleFirst : 0) &&
                            numberMember(it, "cycleLast", 0) == (po.hasCycle ? po.cycleLast : 0) && numberMember(it, "cycleDelay", 0) == (po.hasCycle ? po.cycleDelay : 0);
                }
                if (!found) return fail(err, p.id + ": the placed object does not carry the piece's sheet, frame, depth, margin, cycle and sortY");
            }
            for (const PieceStamp &st : p.floor)
                for (int y = st.r.y; y < st.r.y + st.r.h; y++)
                    for (int x = st.r.x; x < st.r.x + st.r.w; x++)
                        if (ff->px[static_cast<size_t>(oy + y) * ff->w + ox + x] != st.value) return fail(err, p.id + ": the foot cell " + std::to_string(x) + "," + std::to_string(y) + " is not the piece's closed value");
            const bool blocks = p.category == "props" && !p.hiddenSpots.size();
            if (blocks != !p.floor.empty() && p.category != "buildings" && p.id != "launch-tower" && p.id != "net-panels") return fail(err, p.id + ": a prop that blocks must have foot cells and a decal must have none");
            sprites++;
        }
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "one undo did not take " + p.id + " away");
        tried++;
    }
    std::printf("studio: pieces all %d starter pieces place (%d sprite pieces with their sheet, frame, depth, cycle, sortY and foot cells), validate and undo as one edit\n", tried, sprites);

    { // the y-sort line is an offset from the origin: it moves with the piece
        const PieceDef *cactus = pieceFind("cactus-tall-a");
        const Snap before = snap(*v);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *cactus, 300, 300, why);
        if (c == nullptr) return fail(err, "placing the cactus gave no command: " + why);
        v->history.run(*v, std::move(c));
        const PieceRecord rr = pieceRecords(*v).back();
        const int sort0 = numberMember(v->stage.objects.v[v->stage.objects.n - 1], "sortY", 0);
        if (!pieceSelectAt(*v, rr.x + 2, rr.y + 2, ItemRef()) || !pieceMoveSelected(*v, 12, 20, why)) return fail(err, "the cactus could not move: " + why);
        const int sort1 = numberMember(v->stage.objects.v[v->stage.objects.n - 1], "sortY", 0);
        if (sort0 != rr.y + cactus->objects[0].sortY || sort1 != sort0 + 20) return fail(err, "the y-sort line did not follow the moved piece (" + std::to_string(sort0) + " -> " + std::to_string(sort1) + ")");
        v->history.undo(*v);
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "undo did not take the cactus away");
        std::printf("studio: pieces sortY: the cactus foot line %d moved to %d with the piece (+20)\n", sort0, sort1);
    }

    // ---- an object from the sheet of stage 330 ----
    const std::vector<ObjectVariant> &vars = objectVariants(330);
    if (vars.empty()) {
        std::printf("studio: pieces object library skipped: stage 330 has no exported objects in this data folder\n");
    } else {
        const Snap before = snap(*v);
        std::unique_ptr<EditCommand> c = makePlaceObjectCommand(*v, vars[0], 300, 300, why);
        if (c == nullptr) return fail(err, "placing an object gave no command: " + why);
        v->history.run(*v, std::move(c));
        const CoreItem &o = v->stage.objects.v[v->stage.objects.n - 1];
        if (v->stage.objects.n != before.objects + 1 || numberMember(o, "sheet", 0) != 330 || numberMember(o, "frame", -1) != vars[0].frame || v->errors != before.errors) return fail(err, "the object is not an object of sheet 330: " + firstError(*v));
        std::printf("studio: pieces object library: stage 330 has %d variants; placed frame %d%s as an object with sheet 330, %d errors\n", static_cast<int>(vars.size()), vars[0].frame,
                    vars[0].animated() ? " (animated)" : "", v->errors);
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "undo did not take the object away");
    }

    // ---- Save as piece: a region of the original stage 405 ----
    const std::string folder = originalStageFolder("s405");
    const char *user = std::getenv("DW3_USER_DIR");
    if (folder.empty()) {
        std::printf("studio: pieces save-as-piece skipped: stage 405 is not exported in this data folder\n");
    } else if (user == nullptr || user[0] != '/') {
        return fail(err, "--studio-test-pieces needs DW3_USER_DIR set to a scratch folder: Save as piece writes the user's piece file");
    } else {
        std::string e2;
        std::unique_ptr<StageView> orig = openOriginalStageView("s405", folder, e2);
        if (orig == nullptr) return fail(err, "cannot open the original stage 405: " + e2);
        PieceDef mine;
        if (!pieceFromOriginal(*orig, PRect{496, 856, 144, 360}, "My cliff", "drops", mine, why)) return fail(err, "Save as piece failed: " + why);
        if (mine.artStage != 405 || mine.slots.size() != 1 || mine.slots[0].type != "drop" || mine.slots[0].arg != 22) return fail(err, "the saved piece did not find the drop 22 of stage 405");
        if (!mine.floorFromArt || !mine.floor.empty()) return fail(err, "Save as piece must record the region so the original's floor is copied (floorFromArt), not generate a wall");
        if (!pieceSaveUser(mine, why)) return fail(err, "saving the piece failed: " + why);
        const PieceDef *back = pieceFind(mine.id);
        if (back == nullptr || back->builtin || !std::filesystem::exists(pieceUserFile())) return fail(err, "the saved piece is not in the catalogue or its file is missing");
        const Snap before = snap(*v);
        std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, *back, OX, OY, why);
        if (c == nullptr) return fail(err, "placing the saved piece gave no command: " + why);
        v->history.run(*v, std::move(c));
        const Snap mineSnap = snap(*v);
        const PngImage *f2 = planeOf(*v, LAYER_FLOOR);
        int run2 = 0, runOrig = 0; // the wall under the lip is the original's own: the same run of closed cells as in the export
        PngImage ofl = {};
        if (!stageReadOriginalFloor(405, ofl)) return fail(err, "the export of stage 405 has no floor.png");
        for (int y = OY; y < v->mapH; y++)
            if (f2->px[static_cast<size_t>(y) * f2->w + OX + 50] == 0) run2++;
            else if (run2 > 0) break;
        for (int y = 856; y < ofl.h; y++)
            if (ofl.px[static_cast<size_t>(y) * ofl.w + 496 + 50] == 0) runOrig++;
            else if (runOrig > 0) break;
        pngImageFree(&ofl);
        const int sj = slotNamed(*v, back->id + "-drop");
        if (mineSnap.slots != before.slots + 1 || sj < 0 || numberMember(v->stage.slots.v[sj], "arg", -1) != 22 || run2 != runOrig || run2 < 100) return fail(err, "your own piece, placed, does not give the drop 22 and the original's own wall");
        v->history.undo(*v);
        if (!same(snap(*v), before)) return fail(err, "undo did not take your piece away");
        std::string text;
        {
            std::ifstream f(pieceUserFile(), std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
        if (text.find("\"stage\": 405") == std::string::npos || text.find("\"name\": \"My cliff\"") == std::string::npos) return fail(err, "the user piece file does not hold the numbers");
        std::printf("studio: pieces save-as-piece: region [496,856,144,360] of stage 405 -> \"My cliff\" (drop arg 22, floor copied from the export when placed); in %s; placing it gives the drop 22 and the original's wall (%d px)\n", pieceUserFile().c_str(), run2);
    }

    // ---- W15a: a piece with art is only the object: its mask is our own polygons, rasterized into a PNG of the stage's folder when the piece is placed ----
    {
        int arts = 0;
        std::vector<PieceDef> fixtures;
        for (const char *id : {"cliff-drop-22", "ledge-drop-6", "ladder-3", "ladder-5", "ladder-6", "ladder-15", "stairs-48", "bridge-slope", "arena-building"}) fixtures.push_back(*pieceFind(id));
        for (const PieceDef &p : fixtures)
            {
                arts++;
                if (!p.hasMask()) return fail(err, "the art piece " + p.id + " has no mask: it would show the scenery around it");
                const std::vector<uint8_t> px = pieceMaskPixels(p);
                size_t on = 0;
                for (uint8_t b : px) on += b;
                if (on == 0 || on == px.size()) return fail(err, "the mask of " + p.id + " keeps " + std::to_string(on) + " of " + std::to_string(px.size()) + " pixels: it cuts nothing or everything");
            }
        const Snap base = snap(*v);
        int checked = 0;
        for (const PieceDef &p : fixtures) {
            if (pieceBounds(p).w > v->mapW || pieceBounds(p).h > v->mapH) continue; // a piece the map cannot hold
            const std::vector<uint8_t> before = v->borrowedBackground.rgbPx != nullptr ? std::vector<uint8_t>(v->borrowedBackground.rgbPx, v->borrowedBackground.rgbPx + static_cast<size_t>(v->mapW) * v->mapH * 3) : std::vector<uint8_t>();
            std::unique_ptr<EditCommand> c = makePlacePieceCommand(*v, p, 300, 100, why);
            if (c == nullptr) return fail(err, "placing " + p.id + " gave no command: " + why);
            v->history.run(*v, std::move(c));
            const std::vector<PieceRecord> recs = pieceRecords(*v);
            if (recs.empty() || !recs.back().hasPart || recs.back().part.mask != pieceMaskFileName(recs.back().id)) return fail(err, "the record of " + p.id + " does not name its mask file");
            const PieceRecord rec = recs.back();
            const CoreStageFile *held = coreStageFileGet(&v->stage, rec.part.mask.c_str());
            if (held == nullptr) return fail(err, "placing " + p.id + " did not put " + rec.part.mask + " into the stage");
            PngImage im = {};
            char pw[80];
            if (pngReadIndexed(held->data, held->len, &im, pw, sizeof pw) != 0 || im.w != p.art.w || im.h != p.art.h) {
                pngImageFree(&im);
                return fail(err, "the mask of " + p.id + " is not an indexed PNG of the part's size");
            }
            const std::vector<uint8_t> want = pieceMaskPixels(p);
            const bool sameMask = std::equal(want.begin(), want.end(), im.px);
            pngImageFree(&im);
            if (!sameMask) return fail(err, "the mask PNG of " + p.id + " is not the rasterized polygons");
            const std::vector<CoreBackgroundPart> parts = backgroundParts(v->stage);
            const int np = static_cast<int>(parts.size());
            if (np < 1 || std::strcmp(parts[np - 1].mask, rec.part.mask.c_str()) != 0) return fail(err, "the background part of " + p.id + " does not reference the mask");
            for (int i = 0; i < v->problems.n; i++) // the door of a building has no target yet: that is not about the art
                if (!v->problems.v[i].warning && std::strstr(v->problems.v[i].path, "/backgroundParts") != nullptr) return fail(err, "placing " + p.id + " with its mask made the parts invalid: " + firstError(*v));
            if (!before.empty() && v->borrowedBackground.rgbPx != nullptr) { // outside the polygon the picture is what it was; inside it the art arrived
                int outside = 0, changedOutside = 0, changedInside = 0;
                const uint8_t *now = v->borrowedBackground.rgbPx;
                for (int y = 0; y < p.art.h; y++)
                    for (int x = 0; x < p.art.w; x++) {
                        const size_t i = (static_cast<size_t>(rec.part.ty + y) * v->mapW + rec.part.tx + x) * 3;
                        const bool diff = std::memcmp(&before[i], &now[i], 3) != 0;
                        if (!want[static_cast<size_t>(y) * p.art.w + x]) {
                            outside++;
                            changedOutside += diff ? 1 : 0;
                        } else {
                            changedInside += diff ? 1 : 0;
                        }
                    }
                if (changedOutside != 0 || outside == 0) return fail(err, "the picture changed at " + std::to_string(changedOutside) + " pixels outside the polygon of " + p.id);
                if (changedInside == 0) return fail(err, "the art of " + p.id + " did not draw inside its polygon");
            }
            std::string e2;
            if (!smokeSaveView(*v, e2)) return fail(err, "saving after placing " + p.id + ": " + e2);
            const std::string onDisk = v->dir + "/" + rec.part.mask;
            if (!std::filesystem::exists(onDisk) || std::filesystem::file_size(onDisk) != held->len) return fail(err, "the mask file of " + p.id + " was not saved into the stage's folder");
            v->history.undo(*v);
            if (coreStageFileGet(&v->stage, rec.part.mask.c_str()) != nullptr || !same(snap(*v), base)) return fail(err, "undo did not take the mask of " + p.id + " away with the piece");
            if (!smokeSaveView(*v, e2)) return fail(err, "saving after undoing " + p.id + ": " + e2);
            if (std::filesystem::exists(onDisk)) return fail(err, "the mask file of " + p.id + " stayed in the folder after the piece was removed");
            v->history.redo(*v);
            if (coreStageFileGet(&v->stage, rec.part.mask.c_str()) == nullptr) return fail(err, "redo did not bring the mask of " + p.id + " back");
            std::unique_ptr<EditCommand> rm = makeRemovePieceCommand(*v, rec.id, why);
            if (rm == nullptr) return fail(err, "removing " + p.id + " gave no command: " + why);
            v->history.run(*v, std::move(rm));
            if (coreStageFileGet(&v->stage, rec.part.mask.c_str()) != nullptr || !same(snap(*v), base)) return fail(err, "removing the record of " + p.id + " left its mask in the stage");
            v->history.undo(*v); // the removal
            if (coreStageFileGet(&v->stage, rec.part.mask.c_str()) == nullptr) return fail(err, "undoing the removal of " + p.id + " did not bring its mask back");
            v->history.undo(*v); // the placing
            v->history.redo(*v);
            v->history.undo(*v);
            if (!same(snap(*v), base)) return fail(err, "the stage is not back to its start after " + p.id);
            if (!smokeSaveView(*v, e2)) return fail(err, "final save after " + p.id + ": " + e2);
            checked++;
        }
        if (checked < 1) return fail(err, "no art piece fits the map: the mask proof did not run");
        std::printf("studio: pieces masks: %d art pieces all with a polygon mask; %d placed: PNG of the part's size in the stage folder, referenced by the part, picture unchanged outside the polygon, remove/undo/redo keep the files consistent, 0 errors\n", arts, checked);
    }

    // ---- W10a: collision travels with the art: the placed floor is the export's own, and Remove gives it back byte for byte ----
    if (!runCopiedFloorTest(*v, err)) return false;

    std::printf("studio: pieces script ok\n");
    return true;
}
