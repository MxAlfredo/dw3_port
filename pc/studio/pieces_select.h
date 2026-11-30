// The pixel selection of "Save as piece" (W15b): choose pixels of an original stage's background (rectangle, lasso, brush, magic wand) and turn them into a piece with everything that
// stands inside them. This file is the logic (no ImGui, so the headless test drives it); the window is pieces_select_ui.cpp.
//
// A piece stays numbers only (ADR-001): the selection is saved as "rows" of the piece's mask (docs/stages.md), the floor cells as rectangles with their value, the rest as the numbers
// and members of the items. The floor is read from the player's own export, as ADR-021 amendment 1 says (the collision travels with the art).
#ifndef DW3_STUDIO_PIECES_SELECT_H
#define DW3_STUDIO_PIECES_SELECT_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "pieces.h"
#include "stage_view.h"

// The pixels of the region being edited (RGB, row by row), for the magic wand.
struct SelPixels {
    int w = 0, h = 0;
    std::vector<uint8_t> rgb;
};

enum class SelMode { Replace, Add, Subtract };

// A bitmap over a w x h region: 1 = selected. Every change goes through a method that can be undone with undo().
class PixelSelection {
public:
    void reset(int w, int h);
    int width() const { return w_; }
    int height() const { return h_; }
    const std::vector<uint8_t> &bits() const { return bits_; }
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < w_ && y < h_ && bits_[static_cast<size_t>(y) * w_ + x] != 0; }
    size_t count() const;
    // The smallest rectangle around the selected pixels; false when none.
    bool bounds(PRect &out) const;
    unsigned version() const { return version_; } // changes with every edit, so a view knows when to redraw

    void selectAll();
    void clear();
    void invert();
    // The rectangle [x0, x1) x [y0, y1) (any corner order).
    void rect(int x0, int y0, int x1, int y1, SelMode mode);
    // The polygon (even-odd, a pixel is inside when its centre is).
    void polygon(const std::vector<std::pair<int, int>> &pts, SelMode mode);
    // A round brush dab of this radius, selecting or erasing; the caller calls checkpoint() when a stroke starts.
    void dab(int cx, int cy, int radius, bool add);
    // The pixels whose colour is within `tolerance` (the largest difference of a channel, 0-255) of the pixel at (x, y): the connected ones, or all of them in the region.
    // W15h: with `limit` (a bitmap of this region, 1 = allowed: from rectShape, polygonShape or another selection's bits()) the fill never visits a pixel outside it; a click outside the limit
    // changes nothing (and records no undo step).
    void wand(const SelPixels &img, int x, int y, int tolerance, bool contiguous, SelMode mode, const std::vector<uint8_t> *limit = nullptr);
    // The bitmaps rect() and polygon() select, to use as a wand limit (the same rasterization).
    std::vector<uint8_t> rectShape(int x0, int y0, int x1, int y1) const;
    std::vector<uint8_t> polygonShape(const std::vector<std::pair<int, int>> &pts) const;
    // Undo: checkpoint() keeps the state before a change (the methods above call it themselves, except dab()).
    void checkpoint();
    bool undo();
    bool redo();
    // The selection as the row runs of a piece's mask, relative to `box`.
    std::vector<MaskRun> runs(const PRect &box) const;
    // Loads a piece's mask (its pixels over its art rectangle) into a region whose top left is (ox, oy) of the art.
    void load(const std::vector<uint8_t> &maskPx, int mw, int mh, int ox, int oy);

private:
    void apply(const std::vector<uint8_t> &shape, SelMode mode);
    int w_ = 0, h_ = 0;
    std::vector<uint8_t> bits_;
    std::vector<std::vector<uint8_t>> undo_, redo_;
    unsigned version_ = 0;
};

// What to take with the pixels.
struct CaptureKinds {
    bool floor = true, slots = true, objects = true, spots = true, actors = true;
};

// What a capture found inside the selection, for the summary the Studio shows before saving, and what it cannot take along.
struct CaptureSummary {
    int floorCells = 0;                          // selected pixels with a floor value (all of them when the floor exists)
    int drops = 0, climbs = 0, exits = 0;        // slots inside the box
    int objects = 0, spots = 0, actors = 0;      // objects, kick trees and characters inside the box
    int talks = 0;                               // talks of those characters (they keep the text references of the original)
    int areaCells = 0;                           // selected pixels in a battle zone (areas.png): not copied
    int otherSlots = 0;                          // slots inside the box that are neither a drop, a climb nor an exit: not copied
    int floor1Cells = 0;                         // selected pixels with a value on the second floor: not copied
    int textRefs = 0;                            // characters whose talks or events name text entries of the original stage
};

// A piece from the selection `sel` of a region of the ORIGINAL stage `orig` whose top left is (region.x, region.y) of the map. The art is the smallest rectangle around the selection; the
// mask is the selection as row runs (none when the selection is the whole rectangle). Floor cells: one rectangle stamp per run of equal value under the selected pixels (the exact cells of
// the original). Slots, objects, kick trees and characters whose position is inside that rectangle come with their position relative to it. False with a reason when the stage is not an
// original, the selection is empty, or the box is under 8 x 8 px.
bool pieceCapture(const StageView &orig, int regionX, int regionY, const PixelSelection &sel, const std::string &name, const std::string &category, const CaptureKinds &kinds, PieceDef &out,
                  CaptureSummary &sum, std::string &why);

// "Edit cut-out" of the modder's own piece: the piece with its mask replaced by the selection (a region of its art, top left (ox, oy) of the art; the rest of the piece stays).
bool pieceWithCutout(const PieceDef &p, const PixelSelection &sel, int ox, int oy, PieceDef &out, std::string &why);

#endif
