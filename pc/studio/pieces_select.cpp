// The pixel selection and the capture of "Save as piece"; see pieces_select.h.
#include "pieces_select.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>

#include "../core/json.h"
#include "i18n.h"
#include "places.h"

// ---- the selection --------------------------------------------------------------------------------------------------------------------------

void PixelSelection::reset(int w, int h) {
    w_ = std::max(w, 0);
    h_ = std::max(h, 0);
    bits_.assign(static_cast<size_t>(w_) * h_, 0);
    undo_.clear();
    redo_.clear();
    version_++;
}

size_t PixelSelection::count() const {
    size_t n = 0;
    for (uint8_t b : bits_) n += b != 0;
    return n;
}

bool PixelSelection::bounds(PRect &out) const {
    int x0 = w_, y0 = h_, x1 = -1, y1 = -1;
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++)
            if (bits_[static_cast<size_t>(y) * w_ + x]) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
            }
    if (x1 < 0) return false;
    out = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    return true;
}

void PixelSelection::checkpoint() {
    undo_.push_back(bits_);
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}

bool PixelSelection::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(bits_);
    bits_ = undo_.back();
    undo_.pop_back();
    version_++;
    return true;
}

bool PixelSelection::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(bits_);
    bits_ = redo_.back();
    redo_.pop_back();
    version_++;
    return true;
}

void PixelSelection::selectAll() {
    checkpoint();
    std::fill(bits_.begin(), bits_.end(), 1);
    version_++;
}

void PixelSelection::clear() {
    checkpoint();
    std::fill(bits_.begin(), bits_.end(), 0);
    version_++;
}

void PixelSelection::invert() {
    checkpoint();
    for (uint8_t &b : bits_) b = b ? 0 : 1;
    version_++;
}

void PixelSelection::apply(const std::vector<uint8_t> &shape, SelMode mode) {
    checkpoint();
    for (size_t i = 0; i < bits_.size(); i++) {
        if (mode == SelMode::Replace) bits_[i] = shape[i];
        else if (mode == SelMode::Add) bits_[i] = bits_[i] | shape[i];
        else bits_[i] = shape[i] ? 0 : bits_[i];
    }
    version_++;
}

std::vector<uint8_t> PixelSelection::rectShape(int x0, int y0, int x1, int y1) const {
    if (x1 < x0) std::swap(x0, x1);
    if (y1 < y0) std::swap(y0, y1);
    std::vector<uint8_t> shape(bits_.size(), 0);
    for (int y = std::max(y0, 0); y < std::min(y1, h_); y++)
        for (int x = std::max(x0, 0); x < std::min(x1, w_); x++) shape[static_cast<size_t>(y) * w_ + x] = 1;
    return shape;
}

void PixelSelection::rect(int x0, int y0, int x1, int y1, SelMode mode) { apply(rectShape(x0, y0, x1, y1), mode); }

std::vector<uint8_t> PixelSelection::polygonShape(const std::vector<std::pair<int, int>> &pts) const {
    std::vector<uint8_t> shape(bits_.size(), 0);
    const size_t n = pts.size();
    if (n >= 3) {
        for (int y = 0; y < h_; y++) { // the centre of each pixel row against the edges (even-odd), like the mask polygons of a piece
            const double yc = y + 0.5;
            std::vector<double> xs;
            for (size_t i = 0; i < n; i++) {
                const auto &a = pts[i], &b = pts[(i + 1) % n];
                if ((a.second <= yc) == (b.second <= yc)) continue;
                xs.push_back(a.first + (yc - a.second) * (b.first - a.first) / static_cast<double>(b.second - a.second));
            }
            std::sort(xs.begin(), xs.end());
            for (size_t i = 0; i + 1 < xs.size(); i += 2)
                for (int x = std::max(0, static_cast<int>(std::ceil(xs[i] - 0.5))); x < std::min(w_, static_cast<int>(std::ceil(xs[i + 1] - 0.5))); x++) shape[static_cast<size_t>(y) * w_ + x] = 1;
        }
    }
    return shape;
}

void PixelSelection::polygon(const std::vector<std::pair<int, int>> &pts, SelMode mode) { apply(polygonShape(pts), mode); }

void PixelSelection::dab(int cx, int cy, int radius, bool add) {
    const int r = std::max(radius, 1);
    for (int y = std::max(cy - r, 0); y <= std::min(cy + r, h_ - 1); y++)
        for (int x = std::max(cx - r, 0); x <= std::min(cx + r, w_ - 1); x++)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) bits_[static_cast<size_t>(y) * w_ + x] = add ? 1 : 0;
    version_++;
}

void PixelSelection::wand(const SelPixels &img, int x, int y, int tolerance, bool contiguous, SelMode mode, const std::vector<uint8_t> *limit) {
    std::vector<uint8_t> shape(bits_.size(), 0);
    if (limit != nullptr && limit->size() != bits_.size()) return;
    auto allowed = [&](int px, int py) { return limit == nullptr || (*limit)[static_cast<size_t>(py) * w_ + px] != 0; };
    if (img.w == w_ && img.h == h_ && x >= 0 && y >= 0 && x < w_ && y < h_) {
        if (!allowed(x, y)) return; // the click is outside the limit: nothing to do
        const uint8_t *seed = &img.rgb[(static_cast<size_t>(y) * w_ + x) * 3];
        auto like = [&](int px, int py) {
            const uint8_t *c = &img.rgb[(static_cast<size_t>(py) * w_ + px) * 3];
            return std::abs(c[0] - seed[0]) <= tolerance && std::abs(c[1] - seed[1]) <= tolerance && std::abs(c[2] - seed[2]) <= tolerance;
        };
        if (!contiguous) {
            for (int py = 0; py < h_; py++)
                for (int px = 0; px < w_; px++) shape[static_cast<size_t>(py) * w_ + px] = allowed(px, py) && like(px, py);
        } else {
            std::deque<std::pair<int, int>> q;
            q.push_back({x, y});
            shape[static_cast<size_t>(y) * w_ + x] = 1;
            while (!q.empty()) {
                const auto [cx, cy] = q.front();
                q.pop_front();
                const int nx[4] = {cx + 1, cx - 1, cx, cx}, ny[4] = {cy, cy, cy + 1, cy - 1};
                for (int k = 0; k < 4; k++) {
                    if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w_ || ny[k] >= h_ || shape[static_cast<size_t>(ny[k]) * w_ + nx[k]] || !allowed(nx[k], ny[k]) || !like(nx[k], ny[k])) continue;
                    shape[static_cast<size_t>(ny[k]) * w_ + nx[k]] = 1;
                    q.push_back({nx[k], ny[k]});
                }
            }
        }
    }
    apply(shape, mode);
}

std::vector<MaskRun> PixelSelection::runs(const PRect &box) const {
    std::vector<MaskRun> out;
    for (int y = box.y; y < box.y + box.h; y++)
        for (int x = box.x; x < box.x + box.w;) {
            if (!at(x, y)) {
                x++;
                continue;
            }
            int e = x;
            while (e < box.x + box.w && at(e, y)) e++;
            out.push_back({y - box.y, x - box.x, e - box.x});
            x = e;
        }
    return out;
}

void PixelSelection::load(const std::vector<uint8_t> &maskPx, int mw, int mh, int ox, int oy) {
    checkpoint();
    std::fill(bits_.begin(), bits_.end(), 0);
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++) {
            const int ax = x + ox, ay = y + oy;
            if (ax >= 0 && ay >= 0 && ax < mw && ay < mh && maskPx[static_cast<size_t>(ay) * mw + ax]) bits_[static_cast<size_t>(y) * w_ + x] = 1;
        }
    version_++;
}

// ---- the capture ----------------------------------------------------------------------------------------------------------------------------

namespace {

int numberMember(const CoreItem &it, const char *key, int def) {
    const ExtJson *j = extJsonGet(&it.rest, key);
    return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : def;
}

bool insideBox(int x0, int y0, int x1, int y1, const PRect &r) { return x0 >= r.x && y0 >= r.y && x1 <= r.x + r.w && y1 <= r.y + r.h; }

// The floor under the selected pixels as rectangle stamps: a run of equal value on a row is a stamp one pixel tall, and the same run on the next row grows it.
void floorStamps(const StageView &orig, const PixelSelection &sel, int regionX, int regionY, const PRect &box, PieceDef &p, CaptureSummary &sum) {
    std::vector<PieceStamp> open, done;
    for (int y = 0; y < box.h; y++) {
        std::vector<PieceStamp> row;
        for (int x = 0; x < box.w;) {
            const int sx = box.x + x, sy = box.y + y;
            const int val = sel.at(sx, sy) ? planeValue(orig, LAYER_FLOOR, regionX + sx, regionY + sy) : -1;
            if (val < 0) {
                x++;
                continue;
            }
            int e = x;
            while (e < box.w && sel.at(box.x + e, sy) && planeValue(orig, LAYER_FLOOR, regionX + box.x + e, regionY + sy) == val) e++;
            PieceStamp st;
            st.r = {x, y, e - x, 1};
            st.value = val;
            row.push_back(st);
            sum.floorCells += e - x;
            x = e;
        }
        std::vector<PieceStamp> next;
        for (PieceStamp &r : row) { // the same run as one that ended on the row above: it grows
            bool grown = false;
            for (PieceStamp &o : open)
                if (o.r.y + o.r.h == y && o.r.x == r.r.x && o.r.w == r.r.w && o.value == r.value) {
                    o.r.h++;
                    next.push_back(o);
                    o.r.h = -1; // taken
                    grown = true;
                    break;
                }
            if (!grown) next.push_back(r);
        }
        for (PieceStamp &o : open)
            if (o.r.h > 0) done.push_back(o);
        open = std::move(next);
    }
    for (PieceStamp &o : open) done.push_back(o);
    for (PieceStamp &s : done) p.floor.push_back(s);
}

} // namespace

bool pieceCapture(const StageView &orig, int regionX, int regionY, const PixelSelection &sel, const std::string &name, const std::string &category, const CaptureKinds &kinds, PieceDef &out,
                  CaptureSummary &sum, std::string &why) {
    const int stage = coreStageOriginalNumber(&orig.stage);
    if (!orig.readOnly || stage < 1) {
        why = tr("Save as piece works on an original stage.");
        return false;
    }
    PRect box;
    if (!sel.bounds(box)) {
        why = tr("Select some pixels first.");
        return false;
    }
    if (box.w < 8 || box.h < 8) {
        why = tr("The selection is too small: at least 8 x 8 px.");
        return false;
    }
    sum = CaptureSummary();
    PieceDef p;
    p.name = name;
    p.id = pieceMakeId(name);
    p.category = category;
    p.hasArt = true;
    p.artStage = stage;
    p.art = {regionX + box.x, regionY + box.y, box.w, box.h};
    if (sel.count() != static_cast<size_t>(box.w) * box.h) p.maskRows = sel.runs(box); // a full rectangle needs no cut-out
    const PRect abs = p.art;
    auto inBox = [&](int x, int y) { return x >= abs.x && y >= abs.y && x < abs.x + abs.w && y < abs.y + abs.h; };
    for (int y = 0; y < box.h; y++)
        for (int x = 0; x < box.w; x++) {
            if (!sel.at(box.x + x, box.y + y)) continue;
            if (planeValue(orig, LAYER_AREAS, abs.x + x, abs.y + y) > 0) sum.areaCells++;
            if (planeValue(orig, LAYER_FLOOR1, abs.x + x, abs.y + y) > 0) sum.floor1Cells++;
        }
    floorStamps(orig, sel, regionX, regionY, box, p, sum); // counted always, so the summary shows what a checkbox would add
    if (!kinds.floor) p.floor.clear();
    // slots: a drop, a climb or a door whose strip is inside the box
    std::vector<PieceSlot> slots;
    for (int i = 0; i < orig.stage.slots.n; i++) {
        const CoreItem &it = orig.stage.slots.v[i];
        int x0, y0, x1, y1;
        if (!slotRect(orig, i, &x0, &y0, &x1, &y1) || !insideBox(x0, y0, x1, y1, abs)) continue;
        const PlaceKind k = placeKindOf(it);
        if (k != PlaceKind::ClimbUp && k != PlaceKind::ClimbDown && k != PlaceKind::Drop && k != PlaceKind::Exit) {
            sum.otherSlots++;
            continue;
        }
        PieceSlot s;
        s.type = placeTypeName(k);
        s.rect = {x0 - abs.x, y0 - abs.y, x1 - x0, y1 - y0};
        const int cell = planeValue(orig, LAYER_TRIGGERS, (x0 + x1) / 2, (y0 + y1) / 2);
        s.facing = cell > 0 ? (cell >> 5) & 7 : -1;
        const ExtJson *a = extJsonGet(&it.rest, "arg");
        if (k != PlaceKind::Exit && (a == nullptr || a->t != 0)) {
            sum.otherSlots++;
            continue;
        }
        if (a != nullptr && a->t == 0) {
            s.hasArg = true;
            s.arg = static_cast<int>(a->num);
        }
        if (k == PlaceKind::Exit) {
            if (it.hasX && it.hasY) {
                s.hasDest = true;
                s.destX = it.x;
                s.destY = it.y;
                s.destDir = it.hasDir ? it.dir : 0;
            }
            for (int q = 0; q < it.rest.n; q++) {
                const char *key = it.rest.keys[q];
                if (it.rest.v[q].t == 0 && std::strcmp(key, "arg") != 0 && std::strcmp(key, "x") != 0 && std::strcmp(key, "y") != 0 && std::strcmp(key, "dir") != 0 && std::strcmp(key, "index") != 0)
                    s.extra.push_back({key, static_cast<int>(it.rest.v[q].num)});
            }
            sum.exits++;
        } else if (k == PlaceKind::Drop) {
            sum.drops++;
        } else {
            sum.climbs++;
        }
        slots.push_back(s);
    }
    if (kinds.slots) {
        int nDrop = 0, nDoor = 0, nUp = 0, nDown = 0;
        for (PieceSlot &s : slots) {
            const int n = s.type == "drop" ? ++nDrop : s.type == "exit" ? ++nDoor : s.type == "climb-up" ? ++nUp : ++nDown;
            const char *base = s.type == "drop" ? "drop" : s.type == "exit" ? "door" : s.type == "climb-up" ? "up" : "down";
            s.name = base + std::string(n > 1 ? std::to_string(n) : "");
            p.slots.push_back(s);
        }
    }
    // objects (not kick trees: their spots are below), kick trees, characters
    for (int i = 0; i < orig.stage.objects.n; i++) {
        const CoreItem &it = orig.stage.objects.v[i];
        if (!it.hasX || !it.hasY || !inBox(it.x, it.y) || isKickTreeObject(it)) continue;
        sum.objects++;
        PieceObject o;
        o.sheet = numberMember(it, "sheet", stage);
        o.frame = numberMember(it, "frame", 0);
        o.dx = it.x - abs.x;
        o.dy = it.y - abs.y;
        o.depth = numberMember(it, "depth", 4);
        o.margin = numberMember(it, "margin", 100);
        const int sortAbs = numberMember(it, "sortY", 0);
        o.hasSortY = sortAbs != 0;
        o.sortY = sortAbs != 0 ? sortAbs - abs.y : 0; // an offset from the piece's origin
        o.anim = numberMember(it, "anim", 0);
        if (numberMember(it, "cycle", 0) == 1) {
            o.hasCycle = true;
            o.cycleFirst = numberMember(it, "cycleFirst", 0);
            o.cycleLast = numberMember(it, "cycleLast", 0);
            o.cycleDelay = numberMember(it, "cycleDelay", 0);
        }
        if (kinds.objects) p.objects.push_back(o);
    }
    for (int i = 0; i < orig.stage.hiddenSpots.n; i++) {
        const CoreItem &it = orig.stage.hiddenSpots.v[i];
        if (!it.hasX || !it.hasY || !inBox(it.x, it.y)) continue;
        sum.spots++;
        if (kinds.spots) p.hiddenSpots.push_back({it.x - abs.x, it.y - abs.y});
    }
    for (int i = 0; i < orig.stage.actors.n; i++) {
        const CoreItem &it = orig.stage.actors.v[i];
        if (!it.hasX || !it.hasY || !inBox(it.x, it.y)) continue;
        sum.actors++;
        const ExtJson *talks = extJsonGet(&it.rest, "talks");
        if (talks != nullptr && talks->t == 4) sum.talks += talks->n;
        bool refs = false;
        for (int t = 0; talks != nullptr && talks->t == 4 && t < talks->n; t++)
            if (extJsonGet(&talks->v[t], "entry") != nullptr || extJsonGet(&talks->v[t], "text") != nullptr) refs = true;
        if (refs) sum.textRefs++;
        if (!kinds.actors) continue;
        PieceActor a;
        a.dx = it.x - abs.x;
        a.dy = it.y - abs.y;
        a.hasDir = it.hasDir != 0;
        a.dir = it.dir;
        ExtJson copy = it.rest; // a shallow read: write it without the members the loader owns ("index", x, y, dir are not in rest)
        char *text = nullptr;
        size_t len = 0;
        if (extJsonWrite(&copy, &text, &len) == 0) a.rest.assign(text, len);
        std::free(text);
        // "index" belongs to the original stage's actor order: a mod stage gives its own. The text is written in the one canonical layout the piece file keeps (parse, then write).
        ExtJson parsed = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(a.rest.data()), a.rest.size(), &parsed) == 0) {
            std::string compact = "{";
            bool first = true;
            for (int q = 0; q < parsed.n; q++) {
                if (std::strcmp(parsed.keys[q], "index") == 0) continue;
                char *t2 = nullptr;
                size_t l2 = 0;
                if (extJsonWrite(&parsed.v[q], &t2, &l2) != 0) continue;
                compact += std::string(first ? "" : ",") + "\"" + parsed.keys[q] + "\":" + std::string(t2, l2);
                first = false;
                std::free(t2);
            }
            compact += "}";
            extJsonFree(&parsed);
            ExtJson again = ExtJson();
            if (extJsonParse(reinterpret_cast<const uint8_t *>(compact.data()), compact.size(), &again) == 0) {
                char *t3 = nullptr;
                size_t l3 = 0;
                if (extJsonWrite(&again, &t3, &l3) == 0) a.rest.assign(t3, l3);
                std::free(t3);
                extJsonFree(&again);
            }
        }
        p.actors.push_back(std::move(a));
    }
    out = std::move(p);
    return true;
}

bool pieceWithCutout(const PieceDef &p, const PixelSelection &sel, int ox, int oy, PieceDef &out, std::string &why) {
    if (!p.hasArt) {
        why = tr("This piece has no picture to cut out.");
        return false;
    }
    if (sel.count() == 0) {
        why = tr("Select some pixels first.");
        return false;
    }
    PieceDef q = p;
    q.maskAdd.clear();
    q.maskSub.clear();
    q.maskRows.clear();
    if (sel.count() != static_cast<size_t>(p.art.w) * p.art.h || sel.width() != p.art.w || sel.height() != p.art.h) {
        for (int y = 0; y < p.art.h; y++)
            for (int x = 0; x < p.art.w;) {
                if (!sel.at(x - ox, y - oy)) {
                    x++;
                    continue;
                }
                int e = x;
                while (e < p.art.w && sel.at(e - ox, y - oy)) e++;
                q.maskRows.push_back({y, x, e});
                x = e;
            }
    }
    out = std::move(q);
    return true;
}
