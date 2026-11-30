// The floor and area brushes: see tool_input.h.
#include <algorithm>
#include <cstring>
#include <vector>

#include "edit_commands.h"
#include "i18n.h"
#include "tool_input.h"
#include "tools.h"

namespace {

const int kBlock = 8; // the snap of a stroke: the cell of the game's pixel blocks

struct Rect {
    int x0, y0, x1, y1; // x1, y1 exclusive
    bool empty() const { return x1 <= x0 || y1 <= y0; }
};

int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
int ceilDiv(int a, int b) { return -floorDiv(-a, b); }

int &valueOf(LayerId layer) { return layer == LAYER_FLOOR ? toolState().floorValue : toolState().areaValue; }

// The square the brush covers when its centre is on map pixel (cx, cy).
Rect brushRect(int cx, int cy) {
    const ToolState &t = toolState();
    int x0 = cx - t.brushSize / 2, y0 = cy - t.brushSize / 2;
    Rect r = {x0, y0, x0 + t.brushSize, y0 + t.brushSize};
    if (!t.pixelPaint) r = {floorDiv(r.x0, kBlock) * kBlock, floorDiv(r.y0, kBlock) * kBlock, ceilDiv(r.x1, kBlock) * kBlock, ceilDiv(r.y1, kBlock) * kBlock};
    return r;
}

// The rectangle between two corners, both included; snapped to blocks unless "pixel" is on.
Rect cornersRect(int ax, int ay, int bx, int by) {
    Rect r = {std::min(ax, bx), std::min(ay, by), std::max(ax, bx) + 1, std::max(ay, by) + 1};
    if (!toolState().pixelPaint) r = {floorDiv(r.x0, kBlock) * kBlock, floorDiv(r.y0, kBlock) * kBlock, ceilDiv(r.x1, kBlock) * kBlock, ceilDiv(r.y1, kBlock) * kBlock};
    return r;
}

Rect clip(Rect r, const PngImage &img) { return {std::max(r.x0, 0), std::max(r.y0, 0), std::min(r.x1, img.w), std::min(r.y1, img.h)}; }

// A stroke in progress: the plane is painted live and `base` keeps how it was, so the release can make ONE command
// with the before and after of the rectangle the stroke touched.
struct Stroke {
    bool active = false, rectangle = false;
    LayerId layer = LAYER_FLOOR;
    int value = 0;
    std::vector<uint8_t> base;
    Rect touched = {0, 0, 0, 0};
    int lastX = 0, lastY = 0;       // the last cursor pixel stamped
    int cornerX = 0, cornerY = 0;   // where a rectangle began
} gStroke;

void touch(Rect r) {
    if (r.empty()) return;
    if (gStroke.touched.empty()) gStroke.touched = r;
    else gStroke.touched = {std::min(gStroke.touched.x0, r.x0), std::min(gStroke.touched.y0, r.y0), std::max(gStroke.touched.x1, r.x1), std::max(gStroke.touched.y1, r.y1)};
}

void stamp(StageView &v, Rect r) {
    PngImage *img = planeMutable(v, gStroke.layer);
    if (img == nullptr) return;
    r = clip(r, *img);
    if (r.empty()) return;
    for (int y = r.y0; y < r.y1; y++) std::memset(&img->px[static_cast<size_t>(y) * img->w + r.x0], gStroke.value, static_cast<size_t>(r.x1 - r.x0));
    touch(r);
    stagePlaneChanged(v, gStroke.layer, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, false);
}

// Stamps along the line from the last cursor pixel to this one, so a fast drag leaves no gaps.
void stampLine(StageView &v, int x, int y) {
    int dx = x - gStroke.lastX, dy = y - gStroke.lastY;
    int spacing = toolState().pixelPaint ? 1 : kBlock / 2;
    int steps = std::max(1, std::max(std::abs(dx), std::abs(dy)) / spacing);
    for (int i = 1; i <= steps; i++) stamp(v, brushRect(gStroke.lastX + dx * i / steps, gStroke.lastY + dy * i / steps));
    gStroke.lastX = x;
    gStroke.lastY = y;
}

std::vector<uint8_t> crop(const std::vector<uint8_t> &plane, int stride, Rect r) {
    std::vector<uint8_t> out(static_cast<size_t>(r.x1 - r.x0) * (r.y1 - r.y0));
    for (int y = r.y0; y < r.y1; y++)
        std::memcpy(&out[static_cast<size_t>(y - r.y0) * (r.x1 - r.x0)], &plane[static_cast<size_t>(y) * stride + r.x0], static_cast<size_t>(r.x1 - r.x0));
    return out;
}

// The stroke ends: the plane goes back to `base` over the touched rectangle and ONE command paints it again.
void finishStroke(StageView &v) {
    Stroke s = gStroke;
    gStroke = Stroke();
    PngImage *img = planeMutable(v, s.layer);
    if (img == nullptr || s.touched.empty()) return;
    int w = s.touched.x1 - s.touched.x0, h = s.touched.y1 - s.touched.y0;
    std::vector<uint8_t> after(img->px, img->px + static_cast<size_t>(img->w) * img->h);
    std::vector<uint8_t> before = crop(s.base, img->w, s.touched), painted = crop(after, img->w, s.touched);
    if (before == painted) {
        stagePlaneChanged(v, s.layer, s.touched.x0, s.touched.y0, w, h, true);
        return;
    }
    for (int y = 0; y < h; y++) std::memcpy(&img->px[static_cast<size_t>(s.touched.y0 + y) * img->w + s.touched.x0], &before[static_cast<size_t>(y) * w], static_cast<size_t>(w));
    std::unique_ptr<EditCommand> cmd = makePaintBufferCommand(s.layer, s.touched.x0, s.touched.y0, w, h, std::move(before), std::move(painted),
                                                              trf("paint %s", layerName(s.layer)));
    if (s.layer == LAYER_AREAS) cmd = makePaintAreaCommand(v, std::move(cmd), s.value); // "+ new area" adds its battle entry too
    v.history.run(v, std::move(cmd));
}

void beginStroke(StageView &v, const MapMouse &m, LayerId layer) {
    const PngImage *img = planeOf(v, layer);
    if (img == nullptr) return;
    gStroke = Stroke();
    gStroke.active = true;
    gStroke.layer = layer;
    gStroke.value = valueOf(layer);
    gStroke.base.assign(img->px, img->px + static_cast<size_t>(img->w) * img->h);
    gStroke.rectangle = ImGui::GetIO().KeyShift;
    gStroke.lastX = gStroke.cornerX = m.px();
    gStroke.lastY = gStroke.cornerY = m.py();
    if (!gStroke.rectangle) stamp(v, brushRect(m.px(), m.py()));
}

// The eyedropper: Alt+click, or a right click (a press and release without dragging, so the right-drag pan still works), picks the value under
// the cursor. True when the left click was an Alt+click: it picks and does not start a stroke.
bool eyedropper(const StageView &v, const MapMouse &m, LayerId layer) {
    ImGuiIO &io = ImGui::GetIO();
    if (!m.hovered) return false;
    const bool alt = io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool right = ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= 16.0f;
    if (!alt && !right) return false;
    int value = planeValue(v, layer, m.px(), m.py());
    if (value >= 0) valueOf(layer) = value;
    return alt;
}

} // namespace

void brushToolInput(StageView &v, const MapMouse &m, LayerId layer) {
    const bool picked = eyedropper(v, m, layer);
    if (!gStroke.active) {
        if (!picked && m.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) beginStroke(v, m, layer);
        return;
    }
    if (gStroke.layer != layer || planeOf(v, layer) == nullptr) { // the tool changed in the middle of the stroke
        finishStroke(v);
        return;
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (!gStroke.rectangle) stampLine(v, m.px(), m.py());
        return;
    }
    if (gStroke.rectangle) stamp(v, cornersRect(gStroke.cornerX, gStroke.cornerY, m.px(), m.py()));
    finishStroke(v);
}

void brushToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m, LayerId layer) {
    if (planeOf(v, layer) == nullptr) return;
    Rect r;
    bool shiftRect = gStroke.active ? gStroke.rectangle : ImGui::GetIO().KeyShift;
    if (gStroke.active && gStroke.rectangle) r = cornersRect(gStroke.cornerX, gStroke.cornerY, m.px(), m.py());
    else if (m.hovered) r = shiftRect ? cornersRect(m.px(), m.py(), m.px(), m.py()) : brushRect(m.px(), m.py());
    else return;
    ImU32 col = IM_COL32(255, 255, 255, 230);
    dl->AddRect(m.toScreen(static_cast<float>(r.x0), static_cast<float>(r.y0)), m.toScreen(static_cast<float>(r.x1), static_cast<float>(r.y1)), col, 0.0f, 0, 2.0f);
}
