// The selection editor window; see pieces_select_ui.h.
#include "pieces_select_ui.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "asset_grid.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "pieces_select.h"
#include "pieces_ui.h"
#include "stage_browser.h"
#include "theme.h"
#include "ui_widgets.h"

namespace {

enum class SelTool { Rect, Lasso, Brush, Eraser, Wand };

constexpr float kMaxZoom = 32.0f; // close enough to pick single pixels with the brush or the wand

struct Editor {
    bool open = false, wantOpen = false;
    bool cutout = false; // editing the cut-out of one of your own pieces
    std::string pieceId; // the piece, in cutout mode
    int stage = 0;
    PRect region;       // on the original's map (capture) or the piece's art (cutout: 0,0,w,h)
    SelPixels img;
    PixelSelection sel;
    unsigned viewTex = 0, prevTex = 0, texVersion = 0xffffffffu;
    int texW = 0, texH = 0;
    SelTool tool = SelTool::Rect;
    int mode = 0; // 0 replace, 1 add, 2 subtract
    int brush = 8, tolerance = 24;
    bool contiguous = true;
    // W15h: what the wand may not leave: 0 none, 1 an area drawn here, 2 the current selection
    int limitKind = 0;
    int limitDraw = 0;                              // 0 not drawing, 1 the next drag is a box, 2 the next drag or clicks are a lasso (that is the limit, not the selection)
    std::vector<uint8_t> limitBits;                 // the area, region-sized (empty: none drawn yet)
    std::vector<std::pair<int, int>> limitPoly;     // its outline in region pixels, for the dashed line
    float zoom = 0.0f; // 0 = fit on the next frame
    bool down = false, moved = false;
    ImVec2 downAt;
    int ax = 0, ay = 0, lastX = 0, lastY = 0; // the press point in region pixels, the brush's last dab
    std::vector<std::pair<int, int>> pend;    // the lasso being drawn
    CaptureKinds kinds;
    char name[64] = "";
    int category = 4; // buildings
    // the summary cache
    unsigned sumVersion = 0xffffffffu;
    int sumKinds = -1;
    PieceDef sumDef;
    CaptureSummary sum;
    bool sumOk = false;
    std::string sumWhy;
    std::string notice;
    bool noticeBad = false;
    const char *shot = nullptr;
    // The stretch (W15d): the two lines of the middle segment, as points of the original's background (stage pixels), and which one is being dragged
    bool stretchOn = false;
    int axis = 0; // 0 vertical (horizontal lines), 1 horizontal (vertical lines), 2 diagonal (a step from one point to the other)
    int st[4] = {0, 0, 0, 0}; // x0, y0, x1, y1
    int dragLine = -1;
    // W15f: the stage the capture reads (its own copy of the original), the view's scroll request and the picker
    std::unique_ptr<StageView> src;
    bool focusPending = false;
    float focusX = 0, focusY = 0; // stage pixel to bring to the middle of the canvas
    bool pickerWant = false, pickerOpen = false, pickerFocus = false;
    char pickSearch[64] = "";
    std::string pickerWhy;
    int frames = 0;
} gE;

const char *const kCats[] = {"drops", "ladders", "stairs", "bridges", "buildings", "props", "decals"};

const char *catLabel(int i) {
    static const char *const l[] = {TR_NOOP("Drops"), TR_NOOP("Ladders"), TR_NOOP("Stairs"), TR_NOOP("Bridges"), TR_NOOP("Buildings"), TR_NOOP("Props"), TR_NOOP("Decals")};
    return tr(l[i]);
}

// A piece of these categories can declare a stretch (stairs, ladders, bridges, drops).
bool stretchAllowedHere() { return gE.cutout ? pieceStretchAllowed(pieceFind(gE.pieceId) != nullptr ? pieceFind(gE.pieceId)->category : "") : pieceStretchAllowed(kCats[gE.category]); }

// The two lines of a new stretch: the middle third of the region (a diagonal: a step up and to the right at its centre).
void stretchDefaults() {
    PRect r = gE.region;
    PRect box;
    if (!gE.cutout && gE.sel.bounds(box)) r = {gE.region.x + box.x, gE.region.y + box.y, box.w, box.h}; // the whole stage is the region: the lines go inside what is selected
    const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (gE.axis == 0) {
        gE.st[0] = cx;
        gE.st[1] = r.y + r.h / 3;
        gE.st[2] = cx;
        gE.st[3] = r.y + 2 * r.h / 3;
    } else if (gE.axis == 1) {
        gE.st[0] = r.x + r.w / 3;
        gE.st[1] = cy;
        gE.st[2] = r.x + 2 * r.w / 3;
        gE.st[3] = cy;
    } else {
        gE.st[0] = cx - r.w / 8;
        gE.st[1] = cy + r.h / 8;
        gE.st[2] = cx + r.w / 8;
        gE.st[3] = cy - r.h / 8;
    }
}

// The stretch as the piece keeps it: in the art's coordinates (the art's top left is (artX, artY) of the background).
PieceStretch stretchFor(int artX, int artY) {
    PieceStretch s;
    s.on = true;
    s.fx = gE.st[0] - artX;
    s.fy = gE.st[1] - artY;
    s.sx = gE.axis == 0 ? 0 : gE.st[2] - gE.st[0];
    s.sy = gE.axis == 1 ? 0 : gE.st[3] - gE.st[1];
    return s;
}

// Why the stretch cannot be saved (empty when it can).
std::string stretchProblem(const PRect &art) {
    const PieceStretch s = stretchFor(art.x, art.y);
    if (s.sx == 0 && s.sy == 0) return tr("The two lines are on top of each other: drag one away from the other.");
    if (std::abs(s.sx) > art.w || std::abs(s.sy) > art.h) return tr("The middle segment is longer than the piece: bring the lines closer.");
    return "";
}

void freeTex() {
    if (gE.viewTex != 0) glDeleteTextures(1, &gE.viewTex);
    if (gE.prevTex != 0) glDeleteTextures(1, &gE.prevTex);
    gE.viewTex = gE.prevTex = 0;
    gE.texVersion = 0xffffffffu;
}

void upload(unsigned &tex, const std::vector<uint8_t> &rgba, int w, int h) {
    if (tex == 0) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
}

// The canvas texture (selected pixels opaque, the rest faint) and the preview texture (only the selected pixels: what the piece will draw).
void refreshTextures() {
    if (gE.texVersion == gE.sel.version() && gE.viewTex != 0) return;
    const int w = gE.img.w, h = gE.img.h;
    std::vector<uint8_t> view(static_cast<size_t>(w) * h * 4), prev = view;
    for (size_t i = 0; i < static_cast<size_t>(w) * h; i++) {
        const bool on = gE.sel.bits()[i] != 0;
        for (int c = 0; c < 3; c++) view[i * 4 + c] = prev[i * 4 + c] = gE.img.rgb[i * 3 + c];
        view[i * 4 + 3] = on ? 255 : 70;
        prev[i * 4 + 3] = on ? 255 : 0;
    }
    upload(gE.viewTex, view, w, h);
    upload(gE.prevTex, prev, w, h);
    gE.texVersion = gE.sel.version();
}

void checker(ImDrawList *dl, ImVec2 a, ImVec2 b, float tile) {
    const ImVec2 cmin = dl->GetClipRectMin(), cmax = dl->GetClipRectMax();
    const float x0 = std::max(a.x, cmin.x), y0 = std::max(a.y, cmin.y), x1 = std::min(b.x, cmax.x), y1 = std::min(b.y, cmax.y);
    if (x1 <= x0 || y1 <= y0) return;
    const ImU32 c1 = IM_COL32(58, 58, 62, 255), c2 = IM_COL32(86, 86, 92, 255);
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), c1);
    const int i0 = static_cast<int>((x0 - a.x) / tile), j0 = static_cast<int>((y0 - a.y) / tile);
    for (int j = j0; a.y + j * tile < y1; j++)
        for (int i = i0; a.x + i * tile < x1; i++)
            if (((i + j) & 1) != 0) dl->AddRectFilled(ImVec2(std::max(a.x + i * tile, x0), std::max(a.y + j * tile, y0)), ImVec2(std::min(a.x + (i + 1) * tile, x1), std::min(a.y + (j + 1) * tile, y1)), c2);
}

bool loadRegion(int stage, const PRect &r) {
    PngImage bg = {};
    if (!stageReadOriginalBackground(stage, bg) || bg.rgbPx == nullptr) return false;
    PRect c = r;
    c.x = std::max(c.x, 0);
    c.y = std::max(c.y, 0);
    c.w = std::min(c.w, bg.w - c.x);
    c.h = std::min(c.h, bg.h - c.y);
    if (c.w < 8 || c.h < 8) {
        pngImageFree(&bg);
        return false;
    }
    gE.region = c;
    gE.img.w = c.w;
    gE.img.h = c.h;
    gE.img.rgb.resize(static_cast<size_t>(c.w) * c.h * 3);
    for (int y = 0; y < c.h; y++) std::memcpy(&gE.img.rgb[static_cast<size_t>(y) * c.w * 3], &bg.rgbPx[(static_cast<size_t>(c.y + y) * bg.w + c.x) * 3], static_cast<size_t>(c.w) * 3);
    pngImageFree(&bg);
    gE.sel.reset(c.w, c.h);
    gE.limitBits.clear();
    gE.limitPoly.clear();
    gE.limitDraw = 0;
    gE.pend.clear();
    gE.down = false;
    gE.zoom = 0.0f;
    freeTex();
    gE.sumVersion = 0xffffffffu;
    gE.notice.clear();
    return true;
}

SelMode currentMode() {
    const ImGuiIO &io = ImGui::GetIO();
    if (io.KeyShift) return SelMode::Add;
    if (io.KeyAlt) return SelMode::Subtract;
    return gE.mode == 1 ? SelMode::Add : gE.mode == 2 ? SelMode::Subtract : SelMode::Replace;
}

// What the drag or clicks draw: the tool chosen, or the limit's box or lasso while one is being drawn.
SelTool editorTool() { return gE.limitDraw == 1 ? SelTool::Rect : gE.limitDraw == 2 ? SelTool::Lasso : gE.tool; }

void setLimitArea(const std::vector<std::pair<int, int>> &outline) {
    gE.limitBits = gE.sel.polygonShape(outline);
    gE.limitPoly = outline;
    gE.limitDraw = 0;
}

void commitLasso() {
    if (gE.pend.size() >= 3) {
        if (gE.limitDraw != 0) setLimitArea(gE.pend);
        else gE.sel.polygon(gE.pend, currentMode());
    }
    gE.pend.clear();
}

// Mouse work on the canvas: `at` is the top left of the picture on screen.
void canvasInput(ImVec2 at, float z) {
    ImGuiIO &io = ImGui::GetIO();
    const ImVec2 mp = io.MousePos;
    const int px = static_cast<int>(std::floor((mp.x - at.x) / z)), py = static_cast<int>(std::floor((mp.y - at.y) / z));
    const bool hovered = ImGui::IsItemHovered();
    const SelTool tool = editorTool();
    if (gE.stretchOn && stretchAllowedHere()) { // the lines of the stretch are dragged before anything else
        auto spot = [&](int i) { return ImVec2(at.x + (gE.st[i * 2] - gE.region.x + 0.5f) * z, at.y + (gE.st[i * 2 + 1] - gE.region.y + 0.5f) * z); };
        if (gE.dragLine < 0 && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            int best = -1;
            float bestD = 9.0f;
            for (int i = 0; i < 2; i++) {
                const ImVec2 q = spot(i);
                const float d = gE.axis == 0 ? std::abs(mp.y - q.y) : gE.axis == 1 ? std::abs(mp.x - q.x) : std::hypot(mp.x - q.x, mp.y - q.y);
                if (d < bestD) {
                    bestD = d;
                    best = i;
                }
            }
            if (best >= 0) gE.dragLine = best;
        }
        if (gE.dragLine >= 0) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const int ax = std::max(0, std::min(gE.img.w - 1, px)) + gE.region.x, ay = std::max(0, std::min(gE.img.h - 1, py)) + gE.region.y;
                const int i = gE.dragLine;
                if (gE.axis != 1) gE.st[i * 2 + 1] = ay;
                if (gE.axis != 0) gE.st[i * 2] = ax;
                if (gE.axis == 0) gE.st[0] = gE.st[2] = gE.region.x + gE.region.w / 2;
                if (gE.axis == 1) gE.st[1] = gE.st[3] = gE.region.y + gE.region.h / 2;
            } else {
                gE.dragLine = -1;
            }
            return;
        }
    }
    if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyDown(ImGuiKey_Space)) { // Space + drag is the hand, not a selection
        gE.down = false;
        return;
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        gE.down = true;
        gE.moved = false;
        gE.downAt = mp;
        gE.ax = px;
        gE.ay = py;
        if (tool == SelTool::Lasso && gE.pend.size() >= 3) {
            const ImVec2 f(at.x + gE.pend[0].first * z, at.y + gE.pend[0].second * z);
            if (std::abs(f.x - mp.x) < 7 && std::abs(f.y - mp.y) < 7) { // a click on the first point closes it
                commitLasso();
                gE.down = false;
            }
        }
        if (gE.down && (gE.tool == SelTool::Brush || gE.tool == SelTool::Eraser)) {
            gE.sel.checkpoint();
            gE.sel.dab(px, py, gE.brush, gE.tool == SelTool::Brush);
            gE.lastX = px;
            gE.lastY = py;
        }
        if (gE.down && tool == SelTool::Wand) { // not while the limit's box or lasso is being drawn: that drag is the area
            const std::vector<uint8_t> *lim = gE.limitKind == 1 ? &gE.limitBits : gE.limitKind == 2 ? &gE.sel.bits() : nullptr;
            if (gE.limitKind == 1 && gE.limitBits.empty()) gE.notice = tr("Draw the area first (Box or Lasso), then click with the wand."), gE.noticeBad = false;
            else gE.sel.wand(gE.img, px, py, gE.tolerance, gE.contiguous, currentMode(), lim);
            gE.down = false;
        }
        if (gE.down && tool == SelTool::Lasso && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            commitLasso();
            gE.down = false;
        }
    }
    if (!gE.down) return;
    if (std::abs(mp.x - gE.downAt.x) > 3 || std::abs(mp.y - gE.downAt.y) > 3) gE.moved = true;
    if (tool == SelTool::Lasso && gE.moved && ImGui::IsMouseDown(ImGuiMouseButton_Left)) { // freehand: points while the button is down
        if (gE.pend.empty() || std::abs(gE.pend.back().first - px) + std::abs(gE.pend.back().second - py) >= 2) {
            if (gE.pend.empty()) gE.pend.push_back({gE.ax, gE.ay});
            gE.pend.push_back({px, py});
        }
    }
    if ((gE.tool == SelTool::Brush || gE.tool == SelTool::Eraser) && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const int steps = std::max(std::abs(px - gE.lastX), std::abs(py - gE.lastY));
        for (int i = 1; i <= steps; i++) gE.sel.dab(gE.lastX + (px - gE.lastX) * i / steps, gE.lastY + (py - gE.lastY) * i / steps, gE.brush, gE.tool == SelTool::Brush);
        gE.lastX = px;
        gE.lastY = py;
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        gE.down = false;
        if (tool == SelTool::Rect && gE.moved) {
            if (gE.limitDraw != 0) setLimitArea({{std::min(gE.ax, px), std::min(gE.ay, py)}, {std::max(gE.ax, px) + 1, std::min(gE.ay, py)}, {std::max(gE.ax, px) + 1, std::max(gE.ay, py) + 1}, {std::min(gE.ax, px), std::max(gE.ay, py) + 1}});
            else gE.sel.rect(gE.ax, gE.ay, px + 1, py + 1, currentMode());
        }
        else if (tool == SelTool::Lasso) {
            if (gE.moved) commitLasso(); // dragged: a freehand loop
            else gE.pend.push_back({px, py}); // clicked: a corner of the polygon
        }
    }
}

// The wand's "Limit": None, Area (drawn here) or the Current selection, as a small segmented control with a hover each.
void limitControls() {
    ImGui::TextDisabled("%s", tr("Limit"));
    const char *names[3] = {tr("None"), tr("Area"), tr("Selection")};
    const char *tips[3] = {tr("The wand spreads over the whole picture."), tr("The wand never leaves an area you draw (a box or a lasso), shown with a dashed line."), tr("The wand never leaves what is selected now: carve with Subtract, or grow inside a rough box with Add.")};
    const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3.0f;
    for (int i = 0; i < 3; i++) {
        if (i > 0) ImGui::SameLine();
        const bool on = gE.limitKind == i;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button((std::string(names[i]) + "##lim" + std::to_string(i)).c_str(), ImVec2(w, 0))) {
            gE.limitKind = i;
            if (i != 1) gE.limitDraw = 0;
        }
        if (on) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tips[i]);
    }
    if (gE.limitKind == 1) {
        const float h = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3.0f;
        const struct { const char *label, *tip; int draw; } b[2] = {{tr("Box"), tr("Drag a rectangle: that is the area."), 1}, {tr("Lasso"), tr("Drag a loop or click corners (double click or Enter closes it): that is the area."), 2}};
        for (int i = 0; i < 2; i++) {
            if (i > 0) ImGui::SameLine();
            const bool on = gE.limitDraw == b[i].draw;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button((std::string(b[i].label) + "##limdraw" + std::to_string(i)).c_str(), ImVec2(h, 0))) {
                gE.limitDraw = on ? 0 : b[i].draw;
                gE.pend.clear();
            }
            if (on) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", b[i].tip);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(gE.limitBits.empty());
        if (ImGui::Button((std::string(tr("Clear")) + "##limclear").c_str(), ImVec2(h, 0))) {
            gE.limitBits.clear();
            gE.limitPoly.clear();
            gE.limitDraw = 0;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Remove the area."));
    }
}

void toolButton(const char *label, SelTool t, const char *tip) {
    const bool on = gE.tool == t;
    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    if (ImGui::Button(label, ImVec2(-1, 0))) {
        if (gE.tool == SelTool::Lasso && t != SelTool::Lasso) gE.pend.clear();
        gE.tool = t;
        gE.limitDraw = 0;
    }
    if (on) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
}

int kindsKey() { return (gE.kinds.floor ? 1 : 0) | (gE.kinds.slots ? 2 : 0) | (gE.kinds.objects ? 4 : 0) | (gE.kinds.spots ? 8 : 0) | (gE.kinds.actors ? 16 : 0) | (gE.category << 8); }

void refreshSummary() {
    if (gE.cutout || gE.src == nullptr) return;
    if (gE.sumVersion == gE.sel.version() && gE.sumKinds == kindsKey()) return;
    gE.sumVersion = gE.sel.version();
    gE.sumKinds = kindsKey();
    gE.sumWhy.clear();
    gE.sumOk = pieceCapture(*gE.src, gE.region.x, gE.region.y, gE.sel, gE.name[0] != '\0' ? gE.name : "piece", kCats[gE.category], gE.kinds, gE.sumDef, gE.sum, gE.sumWhy);
}

void summaryPanel() {
    refreshSummary();
    ImGui::TextUnformatted(tr("What comes with the pixels"));
    if (!gE.sumOk) {
        ImGui::TextColored(themeWarn(), "%s", gE.sumWhy.c_str());
        return;
    }
    const CaptureSummary &s = gE.sum;
    ImGui::Checkbox(trf("%d floor cells (the original's collision)", s.floorCells).c_str(), &gE.kinds.floor);
    std::string slots;
    if (s.drops > 0) slots += trf("%d drops", s.drops) + " ";
    if (s.climbs > 0) slots += trf("%d climbs", s.climbs) + " ";
    if (s.exits > 0) slots += trf("%d exits", s.exits) + " ";
    while (!slots.empty() && slots.back() == ' ') slots.pop_back();
    ImGui::Checkbox((trf("%d slots", s.drops + s.climbs + s.exits) + (slots.empty() ? "" : " (" + slots + ")")).c_str(), &gE.kinds.slots);
    ImGui::Checkbox(trf("%d objects", s.objects).c_str(), &gE.kinds.objects);
    ImGui::Checkbox(trf("%d kick trees", s.spots).c_str(), &gE.kinds.spots);
    ImGui::Checkbox(trf("%d characters", s.actors).c_str(), &gE.kinds.actors);
    if (s.actors > 0 && s.talks > 0) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", trf("Their %d talks keep the text numbers of the original stage: write the texts again in your stage, and the story flags they ask for must exist in your game.", s.talks).c_str());
        ImGui::PopTextWrapPos();
    }
    std::string left;
    if (s.areaCells > 0) left += trf("battle zones (%d px)", s.areaCells) + ", ";
    if (s.floor1Cells > 0) left += trf("second floor (%d px)", s.floor1Cells) + ", ";
    if (s.otherSlots > 0) left += trf("%d other slots", s.otherSlots) + ", ";
    left += tr("events and story scripts");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", (std::string(tr("Does not travel: ")) + left + ".").c_str());
    ImGui::PopTextWrapPos();
}

void setupShot(const char *phase) {
    const int stage = 330;
    std::string why;
    if (std::strcmp(phase, "picker") == 0) {
        pieceEditorOpenPicker();
        return;
    }
    if (std::strcmp(phase, "full") == 0) { // the whole stage, nothing selected: what "New piece..." opens
        pieceEditorOpenStage(stage, nullptr, why);
        return;
    }
    if (std::strcmp(phase, "here") == 0) { // right-click "Create a piece from here...": the rectangle around the point is the start
        const PRect r = pieceEditorRectAround(stage, 840, 300);
        pieceEditorOpenStage(stage, &r, why);
        return;
    }
    if (std::strcmp(phase, "stretch") == 0) { // a ladder of stage 330 cut out, with the two lines of its middle segment (W15d)
        pieceEditorOpenCapture(stage, PRect{776, 258, 72, 136});
        if (!gE.open && !gE.wantOpen) return;
        const int ox = 776 - gE.region.x, oy = 258 - gE.region.y;
        gE.sel.clear();
        gE.sel.polygon({{ox + 26, oy + 18}, {ox + 48, oy + 18}, {ox + 48, oy + 100}, {ox + 46, oy + 118}, {ox + 16, oy + 118}, {ox + 16, oy + 106}, {ox + 26, oy + 100}}, SelMode::Replace);
        std::snprintf(gE.name, sizeof gE.name, "Ladder");
        gE.category = 1;
        gE.stretchOn = true;
        gE.axis = 0;
        stretchDefaults();
        gE.st[1] = 258 + 40;
        gE.st[3] = 258 + 80;
        gE.zoom = 4.0f;
        gE.focusPending = true;
        gE.focusX = 812;
        gE.focusY = 326;
        return;
    }
    pieceEditorOpenCapture(stage, PRect{672, 150, 336, 290});
    if (!gE.open && !gE.wantOpen) return;
    gE.zoom = 2.0f;
    gE.focusPending = true;
    gE.focusX = 840;
    gE.focusY = 295;
    if (std::strcmp(phase, "selection") == 0 || std::strcmp(phase, "summary") == 0 || std::strcmp(phase, "limit") == 0) {
        const int ox = 696 - gE.region.x, oy = 176 - gE.region.y;
        gE.sel.polygon({{ox + 22, oy + 46}, {ox + 70, oy + 42}, {ox + 72, oy}, {ox + 140, oy}, {ox + 140, oy + 28}, {ox + 200, oy + 36}, {ox + 262, oy + 42}, {ox + 270, oy + 100}, {ox + 273, oy + 200}, {ox + 262, oy + 214}, {ox + 200, oy + 226}, {ox + 160, oy + 236}, {ox + 54, oy + 162}, {ox + 40, oy + 125}, {ox + 22, oy + 104}}, SelMode::Replace);
        std::snprintf(gE.name, sizeof gE.name, "Arena building");
        if (std::strcmp(phase, "limit") == 0) { // W15h: the wand limited to a drawn area, and its result
            gE.sel.clear();
            gE.tool = SelTool::Wand;
            gE.limitKind = 1;
            const int lx = 720 - gE.region.x, ly = 200 - gE.region.y;
            setLimitArea({{lx, ly}, {lx + 150, ly}, {lx + 150, ly + 110}, {lx + 40, ly + 160}, {lx, ly + 110}});
            gE.sel.wand(gE.img, lx + 70, ly + 60, 30, true, SelMode::Replace, &gE.limitBits);
        }
        if (std::strcmp(phase, "summary") == 0) { // the same selection with the wand chosen and the characters unticked
            gE.tool = SelTool::Wand;
            gE.kinds.actors = false;
        }
    }
}

} // namespace

bool pieceEditorOpenStage(int stage, const PRect *start, std::string &why) {
    char name[16];
    std::snprintf(name, sizeof name, "s%03d", stage);
    const std::string dir = originalStageFolder(name);
    std::string e;
    gE.src.reset();
    std::unique_ptr<StageView> src = dir.empty() ? nullptr : openOriginalStageView(name, dir, e);
    if (src == nullptr || !loadRegion(stage, PRect{0, 0, 1 << 20, 1 << 20})) {
        why = tr("The picture of this stage is not available: it comes from your disc.");
        gE.notice = why;
        gE.noticeBad = true;
        return false;
    }
    GLint maxTex = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTex);
    if (gE.img.w > maxTex || gE.img.h > maxTex) {
        why = tr("This stage's picture is larger than the graphics card can show in the editor.");
        gE.notice = why;
        gE.noticeBad = true;
        return false;
    }
    gE.src = std::move(src);
    gE.cutout = false;
    gE.stage = stage;
    gE.pieceId.clear();
    gE.kinds = CaptureKinds();
    gE.stretchOn = false;
    gE.axis = 0;
    gE.dragLine = -1;
    gE.pickerWant = gE.pickerOpen = false;
    gE.zoom = 0.0f; // the whole stage fits
    if (start != nullptr) {
        const int x0 = std::max(0, start->x), y0 = std::max(0, start->y), x1 = std::min(gE.img.w, start->x + start->w), y1 = std::min(gE.img.h, start->y + start->h);
        if (x1 > x0 && y1 > y0) {
            gE.sel.rect(x0, y0, x1, y1, SelMode::Replace);
            gE.zoom = 2.0f;
            gE.focusPending = true;
            gE.focusX = (x0 + x1) * 0.5f;
            gE.focusY = (y0 + y1) * 0.5f;
        }
    }
    stretchDefaults();
    gE.wantOpen = true;
    return true;
}

void pieceEditorOpenCapture(int stage, const PRect &region) {
    std::string why;
    pieceEditorOpenStage(stage, &region, why);
}

PRect pieceEditorRectAround(int stage, int x, int y) {
    const int side = 192;
    PngImage bg = {};
    int w = 1 << 20, h = 1 << 20;
    if (stageReadOriginalBackground(stage, bg) && bg.rgbPx != nullptr) {
        w = bg.w;
        h = bg.h;
    }
    pngImageFree(&bg);
    return PRect{std::max(0, std::min(w - side, x - side / 2)), std::max(0, std::min(h - side, y - side / 2)), side, side};
}

void pieceEditorOpenPicker() {
    gE.pickerWant = true;
    gE.pickerWhy.clear();
}

bool pieceEditorPickerOpen() { return gE.pickerWant || gE.pickerOpen; }

bool pieceEditorPickStage(int stage, std::string &why) {
    if (!pieceEditorOpenStage(stage, nullptr, why)) {
        gE.pickerWhy = why;
        return false;
    }
    return true;
}

void pieceEditorClose() {
    gE.open = gE.wantOpen = false;
    gE.pend.clear();
    gE.src.reset();
}

void pieceEditorSetName(const char *name, int category) {
    std::snprintf(gE.name, sizeof gE.name, "%s", name);
    gE.category = std::max(0, std::min(5, category));
}

PieceEditorState pieceEditorState() {
    PieceEditorState st;
    st.open = gE.open || gE.wantOpen;
    st.cutout = gE.cutout;
    st.stage = gE.stage;
    st.w = gE.img.w;
    st.h = gE.img.h;
    st.region = gE.region;
    st.selCount = gE.sel.count();
    PRect b;
    if (gE.sel.bounds(b)) {
        st.hasSel = true;
        st.selBounds = {gE.region.x + b.x, gE.region.y + b.y, b.w, b.h};
    }
    return st;
}

bool pieceEditorSave(std::string &err, std::string *newId) {
    PieceDef out;
    bool ok = true;
    if (gE.cutout) {
        const PieceDef *mine = pieceFind(gE.pieceId);
        ok = mine != nullptr && pieceWithCutout(*mine, gE.sel, 0, 0, out, err);
        if (ok) out.stretch = gE.stretchOn && stretchAllowedHere() ? stretchFor(out.art.x, out.art.y) : PieceStretch();
        ok = ok && pieceSaveUser(out, err);
    } else {
        refreshSummary();
        out = gE.sumDef;
        out.stretch = gE.stretchOn && stretchAllowedHere() ? stretchFor(out.art.x, out.art.y) : PieceStretch();
        ok = gE.sumOk && pieceSaveUser(out, gE.sumOk ? err : gE.sumWhy);
        if (!gE.sumOk) err = gE.sumWhy;
    }
    if (!ok) return false;
    piecesForgetThumb(out.id);
    piecesToolChoosePiece(out.id);
    assetsShowMine(out.id, out.name);
    if (newId != nullptr) *newId = out.id;
    pieceEditorClose();
    return true;
}

bool pieceEditorOpenCutout(const PieceDef &mine, std::string &why) {
    if (mine.builtin || !mine.hasArt) {
        why = tr("Only the pieces you saved yourself have a cut-out to edit.");
        return false;
    }
    if (!loadRegion(mine.artStage, mine.art) || gE.region.w != mine.art.w || gE.region.h != mine.art.h) {
        why = tr("The picture of this piece is not available: it comes from your disc.");
        return false;
    }
    gE.cutout = true;
    gE.stage = mine.artStage;
    gE.pieceId = mine.id;
    const std::vector<uint8_t> px = pieceMaskPixels(mine);
    gE.sel.load(px, mine.art.w, mine.art.h, 0, 0);
    gE.dragLine = -1;
    gE.stretchOn = mine.stretch.on;
    gE.axis = mine.stretch.sx == 0 ? 0 : mine.stretch.sy == 0 ? 1 : 2;
    stretchDefaults();
    if (mine.stretch.on) {
        gE.st[0] = mine.art.x + mine.stretch.fx;
        gE.st[1] = mine.art.y + mine.stretch.fy;
        gE.st[2] = gE.st[0] + mine.stretch.sx;
        gE.st[3] = gE.st[1] + mine.stretch.sy;
        if (gE.axis == 0) gE.st[0] = gE.st[2] = gE.region.x + gE.region.w / 2;
        if (gE.axis == 1) gE.st[1] = gE.st[3] = gE.region.y + gE.region.h / 2;
    }
    std::snprintf(gE.name, sizeof gE.name, "%s", mine.name.c_str());
    gE.wantOpen = true;
    return true;
}

bool pieceEditorIsOpen() { return gE.open || gE.wantOpen; }

std::string pieceEditorTakeNotice(bool *bad) {
    std::string n;
    n.swap(gE.notice);
    if (bad != nullptr) *bad = gE.noticeBad;
    return n;
}

void pieceEditorShot(const char *phase) { gE.shot = phase; }

void pieceEditorFree() {
    freeTex();
    gE.img = SelPixels();
    gE.open = gE.wantOpen = false;
}

// The stage picker of "New piece...": the original stages, with a search; a click opens the editor on that stage.
static void drawPicker() {
    if (gE.pickerWant) {
        ImGui::OpenPopup("##piecepick");
        gE.pickerWant = false;
        gE.pickerOpen = true;
        gE.pickerFocus = true;
        gE.pickSearch[0] = '\0';
    }
    if (!gE.pickerOpen) return;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(fs * 34, vp->WorkSize.x * 0.9f), std::min(fs * 30, vp->WorkSize.y * 0.85f)), ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("##piecepick", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        gE.pickerOpen = false;
        return;
    }
    ImGui::TextUnformatted(ICON_PLUS);
    ImGui::SameLine();
    ImGui::TextUnformatted(tr("New piece: pick the original stage that has it"));
    ImGui::SameLine();
    uiHelpMarker(tr("Next you choose the pixels of the object on the stage's whole picture; the floor, slots, objects and characters inside them come along."));
    if (gE.pickerFocus) {
        ImGui::SetKeyboardFocusHere();
        gE.pickerFocus = false;
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##pickstage", (std::string(ICON_SEARCH "  ") + tr("Search by number, place or area...")).c_str(), gE.pickSearch, sizeof gE.pickSearch);
    std::string q = gE.pickSearch;
    for (char &c : q) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    ImGui::BeginChild("##pickstages", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * (gE.pickerWhy.empty() ? 1.0f : 2.2f)), ImGuiChildFlags_Borders);
    int shown = 0, chosen = 0;
    for (const OriginalStage &o : knownOriginalStages()) {
        const int n = o.name.size() >= 2 ? std::atoi(o.name.c_str() + 1) : 0;
        if (n <= 0 || !isOriginalStageName(o.name.c_str())) continue;
        std::string hay = o.name + " " + o.title + " " + o.area;
        for (char &c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!q.empty() && hay.find(q) == std::string::npos) continue;
        shown++;
        const std::string label = "s" + std::to_string(n) + "   " + (o.title.empty() ? o.name : o.title) + "###pick" + std::to_string(n);
        if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) && chosen == 0) chosen = n;
        if (!o.area.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("  %s", o.area.c_str());
        }
    }
    if (shown == 0) ImGui::TextDisabled("%s", knownOriginalStages().empty() ? tr("No original stages: export the game's data first (File > Export the game's data...).") : tr("No stage matches."));
    ImGui::EndChild();
    if (!gE.pickerWhy.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(themeWarn(), "%s", gE.pickerWhy.c_str());
        ImGui::PopTextWrapPos();
    }
    if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        gE.pickerOpen = false;
        ImGui::CloseCurrentPopup();
    }
    if (chosen > 0) {
        std::string why;
        if (pieceEditorPickStage(chosen, why)) {
            gE.pickerOpen = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

void pieceEditorDraw(const StageView *v) {
    gE.frames++;
    if (gE.shot != nullptr && gE.frames >= 3 && (v == nullptr || v->framesDrawn >= 2) && !gE.open && !gE.wantOpen && !gE.pickerOpen && !gE.pickerWant) {
        const char *ph = gE.shot;
        gE.shot = nullptr;
        setupShot(ph);
    }
    drawPicker();
    if (gE.wantOpen) {
        ImGui::OpenPopup("##piececut");
        gE.wantOpen = false;
        gE.open = true;
    }
    if (!gE.open) return;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.92f, vp->WorkSize.y * 0.9f), ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("##piececut", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        pieceEditorClose();
        return;
    }
    refreshTextures();
    ImGui::TextUnformatted(gE.cutout ? tr("Edit cut-out") : tr("Save as piece: select the pixels"));
    ImGui::SameLine();
    uiHelpMarker(tr("Choose the pixels that are the object (the rest of the picture stays when you place it). Shift adds, Alt subtracts. The wheel zooms, the middle button (or Space + drag) moves the picture, Ctrl+Z undoes inside this window."));
    ImGui::Separator();
    const float fs = ImGui::GetFontSize();
    // left: the tools
    ImGui::BeginChild("##seltools", ImVec2(fs * 14, 0), ImGuiChildFlags_Borders);
    toolButton(tr("Rectangle"), SelTool::Rect, tr("Drag a rectangle."));
    toolButton(tr("Lasso"), SelTool::Lasso, tr("Drag a freehand loop, or click the corners (double click, Enter or the first point closes it)."));
    toolButton(tr("Brush: add"), SelTool::Brush, tr("Paint pixels into the selection."));
    toolButton(tr("Brush: erase"), SelTool::Eraser, tr("Paint pixels out of the selection."));
    toolButton(tr("Magic wand"), SelTool::Wand, tr("Select the pixels of the colour you click."));
    ImGui::Separator();
    ImGui::TextDisabled("%s", tr("Combine"));
    ImGui::RadioButton(tr("Replace"), &gE.mode, 0);
    ImGui::RadioButton(tr("Add (Shift)"), &gE.mode, 1);
    ImGui::RadioButton(tr("Subtract (Alt)"), &gE.mode, 2);
    ImGui::Separator();
    if (gE.tool == SelTool::Brush || gE.tool == SelTool::Eraser) {
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderInt("##brush", &gE.brush, 1, 40, tr("size %d"));
    }
    if (gE.tool == SelTool::Wand) {
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderInt("##tol", &gE.tolerance, 0, 120, tr("tolerance %d"));
        ImGui::Checkbox(tr("Contiguous"), &gE.contiguous);
        limitControls();
    }
    ImGui::Separator();
    const float half0 = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button(tr("All"), ImVec2(half0, 0))) gE.sel.selectAll();
    ImGui::SameLine();
    if (ImGui::Button(tr("None"), ImVec2(half0, 0))) gE.sel.clear();
    if (ImGui::Button(tr("Invert"), ImVec2(-1, 0))) gE.sel.invert();
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button(tr("Undo"), ImVec2(half, 0))) gE.sel.undo();
    ImGui::SameLine();
    if (ImGui::Button(tr("Redo"), ImVec2(half, 0))) gE.sel.redo();
    float zoomNow = gE.zoom;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##zoom", &zoomNow, 0.1f, kMaxZoom, tr("zoom %.1fx"), ImGuiSliderFlags_Logarithmic)) gE.zoom = zoomNow;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", trf("%d selected of %d x %d", static_cast<int>(gE.sel.count()), gE.img.w, gE.img.h).c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::SameLine();
    // centre: the canvas
    const float rightW = fs * 22;
    ImGui::BeginChild("##selcanvas", ImVec2(-rightW - ImGui::GetStyle().ItemSpacing.x, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGuiIO &cio = ImGui::GetIO();
        if (gE.zoom <= 0.0f) gE.zoom = std::max(0.1f, std::min(kMaxZoom, std::min(avail.x / gE.img.w, avail.y / gE.img.h)));
        const ImVec2 at0 = ImGui::GetCursorScreenPos();
        const bool canvasHot = ImGui::IsWindowHovered();
        if (canvasHot && cio.MouseWheel != 0.0f) { // the wheel zooms around the cursor
            const float z0 = gE.zoom, z1 = std::max(0.1f, std::min(kMaxZoom, cio.MouseWheel > 0 ? z0 * 1.25f : z0 / 1.25f));
            const float ix = (cio.MousePos.x - at0.x) / z0, iy = (cio.MousePos.y - at0.y) / z0;
            gE.zoom = z1;
            ImGui::SetScrollX(ImGui::GetScrollX() + ix * (z1 - z0));
            ImGui::SetScrollY(ImGui::GetScrollY() + iy * (z1 - z0));
        }
        if (canvasHot && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (!cio.WantTextInput && ImGui::IsKeyDown(ImGuiKey_Space) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)))) { // the hand: middle button, or Space + drag
            ImGui::SetScrollX(ImGui::GetScrollX() - cio.MouseDelta.x);
            ImGui::SetScrollY(ImGui::GetScrollY() - cio.MouseDelta.y);
        }
        if (gE.focusPending) { // bring a point of the stage to the middle
            gE.focusPending = false;
            const ImGuiStyle &st = ImGui::GetStyle();
            ImGui::SetScrollX(st.WindowPadding.x + (gE.focusX - gE.region.x) * gE.zoom - avail.x * 0.5f);
            ImGui::SetScrollY(st.WindowPadding.y + (gE.focusY - gE.region.y) * gE.zoom - avail.y * 0.5f);
        }
        const float z = gE.zoom;
        const ImVec2 at = ImGui::GetCursorScreenPos(), size(gE.img.w * z, gE.img.h * z);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        checker(dl, at, ImVec2(at.x + size.x, at.y + size.y), 8.0f);
        dl->AddImage(static_cast<ImTextureID>(gE.viewTex), at, ImVec2(at.x + size.x, at.y + size.y));
        ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft);
        canvasInput(at, z);
        if (!gE.pend.empty()) { // the lasso being drawn
            for (size_t i = 0; i < gE.pend.size(); i++) {
                const ImVec2 p(at.x + (gE.pend[i].first + 0.5f) * z, at.y + (gE.pend[i].second + 0.5f) * z);
                if (i > 0) dl->AddLine(ImVec2(at.x + (gE.pend[i - 1].first + 0.5f) * z, at.y + (gE.pend[i - 1].second + 0.5f) * z), p, themeU32(themeAccent()), 2.0f);
                if (i == 0) dl->AddCircleFilled(p, 4.0f, themeU32(themeWarn()));
            }
            dl->AddLine(ImVec2(at.x + (gE.pend.back().first + 0.5f) * z, at.y + (gE.pend.back().second + 0.5f) * z), ImGui::GetIO().MousePos, themeU32(themeAccent(), 0.6f), 1.0f);
        }
        if (gE.limitKind == 1 && gE.limitPoly.size() >= 3) { // the wand's area, as a dashed line
            for (size_t i = 0; i < gE.limitPoly.size(); i++) {
                const auto &a = gE.limitPoly[i], &b = gE.limitPoly[(i + 1) % gE.limitPoly.size()];
                const ImVec2 p0(at.x + a.first * z, at.y + a.second * z), p1(at.x + b.first * z, at.y + b.second * z);
                const float len = std::max(std::hypot(p1.x - p0.x, p1.y - p0.y), 0.001f);
                for (float t = 0; t < len; t += 10.0f) {
                    const float t1 = std::min(t + 5.0f, len);
                    dl->AddLine(ImVec2(p0.x + (p1.x - p0.x) * t / len, p0.y + (p1.y - p0.y) * t / len), ImVec2(p0.x + (p1.x - p0.x) * t1 / len, p0.y + (p1.y - p0.y) * t1 / len), themeU32(themeWarn()), 2.0f);
                }
            }
        }
        if (gE.down && editorTool() == SelTool::Rect && gE.moved) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            dl->AddRect(ImVec2(at.x + gE.ax * z, at.y + gE.ay * z), m, themeU32(themeAccent()), 0.0f, 0, 2.0f);
        }
        if (ImGui::IsItemHovered() && (gE.tool == SelTool::Brush || gE.tool == SelTool::Eraser)) dl->AddCircle(ImGui::GetIO().MousePos, gE.brush * z, themeU32(themeAccent()), 24, 1.5f);
        if (gE.stretchOn && stretchAllowedHere()) { // the two lines that bound the middle segment, and what lies between them
            const ImVec2 q0(at.x + (gE.st[0] - gE.region.x + 0.5f) * z, at.y + (gE.st[1] - gE.region.y + 0.5f) * z), q1(at.x + (gE.st[2] - gE.region.x + 0.5f) * z, at.y + (gE.st[3] - gE.region.y + 0.5f) * z);
            const ImU32 col = themeU32(themeWarn());
            const float L = std::max(size.x, size.y) * 2.0f;
            ImVec2 dir(0, 1); // the way the lines run, at right angles to the step
            if (gE.axis == 0) dir = ImVec2(1, 0);
            else if (gE.axis == 1) dir = ImVec2(0, 1);
            else {
                const float sx = q1.x - q0.x, sy = q1.y - q0.y, n = std::max(std::hypot(sx, sy), 1.0f);
                dir = ImVec2(-sy / n, sx / n);
            }
            ImVec2 corners[4] = {ImVec2(q0.x - dir.x * L, q0.y - dir.y * L), ImVec2(q0.x + dir.x * L, q0.y + dir.y * L), ImVec2(q1.x + dir.x * L, q1.y + dir.y * L), ImVec2(q1.x - dir.x * L, q1.y - dir.y * L)};
            dl->PushClipRect(at, ImVec2(at.x + size.x, at.y + size.y), true);
            dl->AddConvexPolyFilled(corners, 4, themeU32(themeWarn(), 0.18f)); // the middle segment
            dl->AddLine(corners[0], corners[1], col, 2.0f);
            dl->AddLine(corners[3], corners[2], col, 2.0f);
            dl->PopClipRect();
            dl->AddLine(q0, q1, col, 1.5f);
            for (const ImVec2 &q : {q0, q1}) {
                dl->AddCircleFilled(q, 6.0f, col);
                dl->AddCircle(q, 6.0f, IM_COL32(0, 0, 0, 220), 16, 1.5f);
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    // right: the preview, the summary and the save
    ImGui::BeginChild("##selright", ImVec2(0, 0), ImGuiChildFlags_Borders);
    ImGui::TextUnformatted(tr("Preview"));
    {
        const float box = fs * 12;
        const ImVec2 a = ImGui::GetCursorScreenPos();
        PRect sb = {0, 0, gE.img.w, gE.img.h};
        if (!gE.sel.bounds(sb)) sb = {0, 0, gE.img.w, gE.img.h}; // the preview shows the piece: the box around the selection
        const float s = std::min(box / sb.w, box / sb.h);
        const ImVec2 b(a.x + sb.w * s, a.y + sb.h * s);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        checker(dl, a, b, 6.0f);
        dl->AddImage(static_cast<ImTextureID>(gE.prevTex), a, b, ImVec2(static_cast<float>(sb.x) / gE.img.w, static_cast<float>(sb.y) / gE.img.h), ImVec2(static_cast<float>(sb.x + sb.w) / gE.img.w, static_cast<float>(sb.y + sb.h) / gE.img.h));
        ImGui::Dummy(ImVec2(box, sb.h * s));
    }
    ImGui::Separator();
    if (!gE.cutout) {
        summaryPanel();
        ImGui::Separator();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##piecename", tr("name of the piece"), gE.name, sizeof gE.name);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##piececat", catLabel(gE.category))) {
            for (int i = 0; i < 6; i++)
                if (ImGui::Selectable(catLabel(i), gE.category == i)) gE.category = i;
            ImGui::EndCombo();
        }
    } else {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", tr("Only the picture's cut-out changes; the floor, slots and objects of the piece stay as they are."));
        ImGui::PopTextWrapPos();
    }
    std::string stretchBad;
    if (stretchAllowedHere()) { // Stretch (W15d): stairs, ladders, bridges and drops can be made longer or shorter on the map
        ImGui::Separator();
        if (ImGui::Checkbox(tr("Can be stretched"), &gE.stretchOn) && gE.stretchOn) stretchDefaults();
        ImGui::SameLine();
        uiHelpMarker(tr("The piece gets a resize handle on the map. Drag the two lines on the picture: what lies between them is the segment that repeats; the part before stays at the start and the part after moves to the end. Floor, climb strips and the picture follow."));
        if (gE.stretchOn) {
            static const char *const axes[] = {TR_NOOP("Vertical"), TR_NOOP("Horizontal"), TR_NOOP("Diagonal")};
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##stretchaxis", tr(axes[gE.axis]))) {
                for (int i = 0; i < 3; i++)
                    if (ImGui::Selectable(tr(axes[i]), gE.axis == i)) {
                        gE.axis = i;
                        stretchDefaults();
                    }
                ImGui::EndCombo();
            }
            PRect art = gE.cutout && pieceFind(gE.pieceId) != nullptr ? pieceFind(gE.pieceId)->art : PRect{0, 0, 0, 0};
            if (!gE.cutout) {
                PRect box;
                if (gE.sel.bounds(box)) art = {gE.region.x + box.x, gE.region.y + box.y, box.w, box.h};
            }
            stretchBad = art.w > 0 ? stretchProblem(art) : std::string();
            const PieceStretch ps = stretchFor(art.x, art.y);
            ImGui::PushTextWrapPos(0.0f);
            if (!stretchBad.empty()) ImGui::TextColored(themeWarn(), "%s", stretchBad.c_str());
            else ImGui::TextDisabled("%s", trf("Segment: %d x %d px. Drag the two lines on the picture.", std::abs(ps.sx), std::abs(ps.sy)).c_str());
            ImGui::PopTextWrapPos();
        }
    }
    const bool canSave = gE.sel.count() > 0 && (gE.cutout || (gE.sumOk && gE.name[0] != '\0')) && stretchBad.empty();
    ImGui::BeginDisabled(!canSave);
    if (ImGui::Button(trId("Save"))) {
        std::string err;
        if (pieceEditorSave(err, nullptr)) {
            ImGui::CloseCurrentPopup();
        } else {
            gE.notice = err;
            gE.noticeBad = true;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(trId("Cancel")) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && gE.pend.empty())) {
        pieceEditorClose();
        ImGui::CloseCurrentPopup();
    }
    if (gE.noticeBad && !gE.notice.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(themeWarn(), "%s", gE.notice.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    ImGuiIO &io = ImGui::GetIO();
    if (!io.WantTextInput) {
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) gE.sel.undo();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) gE.sel.redo();
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false)) commitLasso();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) gE.pend.clear();
    }
    ImGui::EndPopup();
}
