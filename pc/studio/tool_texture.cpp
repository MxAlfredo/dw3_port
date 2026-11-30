// The Texture brush of the Map panel (W5c): see texture_brush.h for what a stroke writes. The palette shows the original stage's background and a click picks the cell
// to paint with; a drag paints cells of the size chosen here (a ghost of the texture shows where), the release makes ONE edit.
#include <SDL_opengl.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "art_import.h"
#include "art_ui.h"
#include "card_face.h"
#include "edit_commands.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "stage_browser.h"
#include "texture_brush.h"
#include "theme.h"
#include "tool_input.h"
#include "tools.h"
#include "ui_widgets.h"

namespace {

struct State {
    TextureSource src; // the chosen texture
    int cellIdx = 1;   // index of textureCellSizes(): 32 px
    bool paintFloor = true;
    int floorMode = 0; // 0 the floor the original has under the texture, 1 the value of the floor brush
    int origFloor = -1;
    // the picker of the originals' squares (the Assets dock's "Game textures")
    int browse = 0; // the stage the picker shows
    int zoomIdx = 1;
    char search[64] = "";
    bool scrollToStage = false;
    // the picture of one stage as a texture (the picker's, or the chosen one when the ghost is drawn)
    unsigned tex = 0;
    std::string texKey; // what the texture holds: "s330" or a material's "<mod>:<name>"
    int texW = 0, texH = 0;
    bool texTried = false;
    // a stroke
    bool active = false, rectangle = false;
    bool erase = false;       // the options bar's Erase mode: the left button erases too
    bool erasing = false;     // the stroke in progress erases (Erase mode, or the right button)
    int button = ImGuiMouseButton_Left; // the button that started the stroke
    std::vector<std::pair<int, int>> cells;
    int lastCx = 0, lastCy = 0, cornerCx = 0, cornerCy = 0;
    // the screenshot
    int shotStage = 0, shotX = 0, shotY = 0;
    bool shotPaint = false, shotDone = false, shotErase = false;
    std::string notice;
    bool noticeBad = false;
} gS;

const float kZoom[] = {0.25f, 0.5f, 1.0f};
const char *const kZoomName[] = {"25%", "50%", "100%"};

int stageNumber(const std::string &name) { return name.size() >= 2 ? std::atoi(name.c_str() + 1) : 0; }

// The square the cell-size box picks for an original's squares; a material paints its own tile (its size is the cell).
int comboCell() { return textureCellSizes()[static_cast<size_t>(gS.cellIdx)]; }
int cellSize() { return !gS.src.material.empty() ? gS.src.size : comboCell(); }

void freeTexture() {
    if (gS.tex != 0) glDeleteTextures(1, &gS.tex);
    gS.tex = 0;
    gS.texKey.clear();
    gS.texW = gS.texH = 0;
    gS.texTried = false;
}

// The picture a source draws from as a texture (one at a time): the whole background of an original stage, or the tile of a material. False when it is not there or the GPU cannot hold it.
bool ensureTexture(const std::string &key) {
    if (gS.texKey == key && (gS.tex != 0 || gS.texTried)) return gS.tex != 0;
    freeTexture();
    gS.texKey = key;
    gS.texTried = true;
    PngImage im = {};
    if (key[0] == 's') {
        if (!stageReadOriginalBackground(std::atoi(key.c_str() + 1), im) || im.rgbPx == nullptr) return false;
    } else { // a material: indexed, turned into colour here
        ArtMaterial m;
        std::vector<uint8_t> rgba;
        m.ref = key;
        m.name = key.substr(key.find(':') + 1);
        if (!artMaterialRgba(m, rgba)) return false;
        const int side = static_cast<int>(std::lround(std::sqrt(static_cast<double>(rgba.size() / 4))));
        im.w = im.h = side;
        im.rgbPx = static_cast<uint8_t *>(std::malloc(static_cast<size_t>(side) * side * 3));
        if (im.rgbPx == nullptr) return false;
        for (size_t i = 0; i < static_cast<size_t>(side) * side; i++) std::memcpy(&im.rgbPx[i * 3], &rgba[i * 4], 3);
    }
    GLint maxSide = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSide);
    if (maxSide > 0 && (im.w > maxSide || im.h > maxSide)) {
        pngImageFree(&im);
        return false;
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(im.w) * im.h * 4);
    for (size_t i = 0; i < static_cast<size_t>(im.w) * im.h; i++) {
        rgba[i * 4] = im.rgbPx[i * 3];
        rgba[i * 4 + 1] = im.rgbPx[i * 3 + 1];
        rgba[i * 4 + 2] = im.rgbPx[i * 3 + 2];
        rgba[i * 4 + 3] = 255;
    }
    glGenTextures(1, &gS.tex);
    glBindTexture(GL_TEXTURE_2D, gS.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    gS.texW = im.w;
    gS.texH = im.h;
    pngImageFree(&im);
    return true;
}

bool ensureTexture(int stage) { return ensureTexture("s" + std::to_string(stage)); }
// The texture of the chosen source (an original's picture or the material's tile).
bool ensureSourceTexture(const TextureSource &src) { return ensureTexture(src.material.empty() ? "s" + std::to_string(src.stage) : src.material); }

void choose(int stage, int px, int py) {
    TextureSource s;
    if (!textureSourceAt(stage, px, py, comboCell(), s)) return;
    gS.src = s;
    gS.origFloor = textureFloorOf(s);
    gS.notice.clear();
    toolChoose(Tool::Texture);
}

// What the stroke paints on the floor: -1 for nothing.
int floorToPaint() {
    if (!gS.paintFloor) return -1;
    if (gS.floorMode == 0 && gS.src.material.empty() && gS.src.stage > 0 && gS.origFloor >= 0) return kTextureFloorCopy; // an original's square: its exact floor cells
    return gS.floorMode == 0 ? gS.origFloor : toolState().floorValue;
}

bool matches(const std::string &hay, const char *needle) {
    if (needle[0] == '\0') return true;
    std::string h = hay, n = needle;
    for (char &c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char &c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return h.find(n) != std::string::npos;
}

// ---- the originals' squares ----------------------------------------------------------------------------------------------------------------------------

// The squares of the original stages' backgrounds (the stage list, then the picture to click).
void originalsPicker(float em) {
    const std::vector<OriginalStage> &stages = knownOriginalStages();
    if (stages.empty()) {
        uiEmptyHint(ICON_LAYERS, tr("The textures come from the stages your disc export wrote: export the game's data first (File > Export the game's data...)."));
        return;
    }
    if (gS.browse == 0) {
        gS.browse = gS.src.stage > 0 ? gS.src.stage : stageNumber(stages[0].name);
        if (gS.src.stage == 0)
            for (const OriginalStage &s : stages)
                if (stageNumber(s.name) == 330) gS.browse = 330;
        gS.scrollToStage = true;
    }
    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(em * 15);
    ImGui::InputTextWithHint("##texsearch", (std::string(ICON_SEARCH "  ") + tr("Search stages...")).c_str(), gS.search, sizeof gS.search);
    ImGui::BeginChild("##texstages", ImVec2(em * 15, 0), ImGuiChildFlags_Borders);
    for (const OriginalStage &s : stages) {
        const std::string label = s.name + "  " + (s.title.empty() ? s.area : s.title);
        if (!matches(label + " " + s.area, gS.search)) continue;
        if (ImGui::Selectable(label.c_str(), stageNumber(s.name) == gS.browse)) gS.browse = stageNumber(s.name);
        if (gS.scrollToStage && stageNumber(s.name) == gS.browse) {
            ImGui::SetScrollHereY(0.3f);
            gS.scrollToStage = false;
        }
    }
    ImGui::EndChild();
    ImGui::EndGroup();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    uiHelpMarker(tr("Click a square of the picture to paint with it."));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 6);
    if (ImGui::BeginCombo("##texzoom", kZoomName[gS.zoomIdx])) {
        for (int i = 0; i < 3; i++)
            if (ImGui::Selectable(kZoomName[i], gS.zoomIdx == i)) gS.zoomIdx = i;
        ImGui::EndCombo();
    }
    ImGui::BeginChild("##texpicture", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    if (!ensureTexture(gS.browse)) {
        uiEmptyHint(ICON_LAYERS, tr("This stage's picture is not in your exported data, or it is too big to show."));
    } else {
        const float z = kZoom[gS.zoomIdx];
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##texpick", ImVec2(gS.texW * z, gS.texH * z));
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddImage(static_cast<ImTextureID>(gS.tex), at, ImVec2(at.x + gS.texW * z, at.y + gS.texH * z));
        const int c = cellSize();
        const ImVec2 mp = ImGui::GetIO().MousePos;
        if (ImGui::IsItemHovered()) {
            const int px = static_cast<int>((mp.x - at.x) / z), py = static_cast<int>((mp.y - at.y) / z);
            TextureSource hover;
            if (textureSourceAt(gS.browse, px, py, c, hover))
                dl->AddRect(ImVec2(at.x + hover.fx * z, at.y + hover.fy * z), ImVec2(at.x + (hover.fx + c) * z, at.y + (hover.fy + c) * z), IM_COL32(255, 255, 255, 230), 0.0f, 0, 2.0f);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                choose(gS.browse, px, py);
            }
        }
        if (gS.src.valid() && gS.src.stage == gS.browse)
            dl->AddRect(ImVec2(at.x + gS.src.fx * z, at.y + gS.src.fy * z), ImVec2(at.x + (gS.src.fx + gS.src.size) * z, at.y + (gS.src.fy + gS.src.size) * z), themeU32(themeAccent()), 0.0f, 0, 2.5f);
    }
    ImGui::EndChild();
    ImGui::EndGroup();
}

// The chosen texture in the options bar: its square, the stage or material and a caption. It only names the choice: the Assets dock is where it is picked (S11).
void chip() {
    const float em = ImGui::GetFontSize();
    const ImVec2 size(em * 14.0f, ImGui::GetFrameHeight() * 1.5f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(ImGuiCol_Button), themeSpace(2));
    const float pad = themeSpace(1), side = size.y - pad * 2;
    const ImVec2 a(p.x + pad, p.y + pad), b(a.x + side, a.y + side);
    dl->AddRectFilled(a, b, IM_COL32(16, 18, 24, 255), themeSpace(1));
    std::string name, caption;
    if (gS.src.valid()) {
        if (!gS.src.material.empty()) {
            name = gS.src.material.substr(gS.src.material.find(':') + 1);
            caption = trf("material  %d px", gS.src.size);
        } else {
            name = trf("Stage %d", gS.src.stage);
            caption = trf("square %d,%d  %d px", gS.src.fx, gS.src.fy, gS.src.size);
        }
        if (ensureSourceTexture(gS.src))
            dl->AddImage(static_cast<ImTextureID>(gS.tex), a, b, ImVec2(static_cast<float>(gS.src.fx) / gS.texW, static_cast<float>(gS.src.fy) / gS.texH),
                         ImVec2(static_cast<float>(gS.src.fx + gS.src.size) / gS.texW, static_cast<float>(gS.src.fy + gS.src.size) / gS.texH));
    } else {
        name = tr("No texture chosen");
        caption = tr("pick one in the Assets dock");
    }
    dl->AddText(ImVec2(b.x + themeSpace(2), p.y + pad), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
    dl->AddText(ImVec2(b.x + themeSpace(2), p.y + pad + ImGui::GetTextLineHeight()), ImGui::GetColorU32(ImGuiCol_TextDisabled), caption.c_str());
}

// ---- the stroke -----------------------------------------------------------------------------------------------------------------------------

int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

void addCell(int cx, int cy) { gS.cells.emplace_back(cx, cy); }

// Cells along the line from the last cell to this one, so a fast drag leaves no gaps.
void addLine(int cx, int cy) {
    const int dx = cx - gS.lastCx, dy = cy - gS.lastCy;
    const int steps = std::max(std::abs(dx), std::abs(dy));
    for (int i = 1; i <= steps; i++) addCell(gS.lastCx + dx * i / steps, gS.lastCy + dy * i / steps);
    if (steps == 0) addCell(cx, cy);
    gS.lastCx = cx;
    gS.lastCy = cy;
}

void addRectangle(int ax, int ay, int bx, int by) {
    for (int y = std::min(ay, by); y <= std::max(ay, by); y++)
        for (int x = std::min(ax, bx); x <= std::max(ax, bx); x++) addCell(x, y);
}

void finish(StageView &v) {
    TextureStroke s;
    s.src = gS.src;
    s.cells = gS.cells;
    const bool erasing = gS.erasing;
    gS.active = false;
    gS.erasing = false;
    gS.cells.clear();
    std::string why;
    std::unique_ptr<EditCommand> c = erasing ? makeTextureEraseCommand(v, s.cells, cellSize(), why) : makeTextureStrokeCommand(v, s, floorToPaint(), why);
    if (c == nullptr && erasing && why.empty()) why = tr("There is no painted texture under the eraser (a piece's art is erased with Delete, in the Select tool).");
    if (c != nullptr) {
        v.history.run(v, std::move(c));
        gS.notice.clear();
    } else if (!why.empty()) {
        gS.notice = why;
        gS.noticeBad = true;
    }
}

} // namespace

void textureToolShotRequest(int stage, int x, int y, bool paint, bool erase) {
    gS.shotErase = erase;
    toolChoose(Tool::Texture);
    gS.shotStage = stage;
    gS.shotX = x;
    gS.shotY = y;
    gS.shotPaint = paint;
    gS.shotDone = false;
}

void textureToolOptions(StageView &v) {
    const float em = ImGui::GetFontSize();
    if (!gS.shotDone && gS.shotStage > 0 && v.framesDrawn >= 2) {
        gS.shotDone = true;
        choose(gS.shotStage, gS.shotX, gS.shotY);
        if (gS.shotPaint && gS.src.valid() && !v.readOnly && !v.patch) { // ":map": a block painted in the middle of the stage, to see the result
            const int c = cellSize(), x0 = v.mapW / 2 / c, y0 = v.mapH / 2 / c;
            gS.cells.clear();
            gS.active = true;
            gS.rectangle = true;
            addRectangle(x0, y0, x0 + 5, y0 + 2);
            finish(v);
            if (gS.shotErase) { // ":erase": the middle columns of the block taken out again, the Erase mode left on
                gS.erase = true;
                gS.active = true;
                gS.erasing = true;
                gS.rectangle = true;
                gS.cells.clear();
                addRectangle(x0 + 2, y0, x0 + 3, y0 + 2);
                finish(v);
            }
        }
    }
    if (v.readOnly || v.patch) {
        uiHintLine(v.readOnly ? tr("Original stages cannot be painted: copy it first (File > Copy as new stage...).") : tr("A patch has no background of its own."));
        return;
    }
    uiSameLineIfFitsWidth(em * 7);
    ImGui::Checkbox(trId("Erase"), &gS.erase);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr("Erase mode: a drag takes the painted squares under it out of the picture (Ctrl+Z puts them back). The floor stays as it is: the floor brush fixes the floor. Pieces are not touched. "
                                   "With it off, a right-click drag erases while you paint."));
    uiSameLineIfFitsWidth(em * 15);
    chip();
    uiSameLineIfFitsWidth(em * 10);
    ImGui::SetNextItemWidth(em * 7);
    const std::string cellLabel = trf("%d px", cellSize());
    ImGui::BeginDisabled(!gS.src.material.empty()); // a material paints its own tile
    if (ImGui::BeginCombo("##texcell", cellLabel.c_str())) {
        for (size_t i = 0; i < textureCellSizes().size(); i++) {
            const std::string name = trf("%d px", textureCellSizes()[i]);
            if (ImGui::Selectable(name.c_str(), static_cast<int>(i) == gS.cellIdx)) {
                gS.cellIdx = static_cast<int>(i);
                if (gS.src.stage > 0) choose(gS.src.stage, gS.src.fx, gS.src.fy); // the same place on the new grid
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", gS.src.material.empty() ? tr("The square a click paints. The sizes divide the 128 px tiles of the picture, so a square never crosses a tile border.")
                                                        : tr("A material paints its own tile: the square is as big as the picture you imported."));
    uiSameLineIfFitsWidth(em * 10);
    ImGui::BeginDisabled(gS.erase);
    ImGui::Checkbox(trId("Paint floor too"), &gS.paintFloor);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Also sets the floor under the squares, so the picture and where you can walk match."));
    ImGui::EndDisabled();
    if (gS.paintFloor && !gS.erase) {
        uiSameLineIfFitsWidth(em * 16);
        ImGui::SetNextItemWidth(em * 14);
        const bool mat = !gS.src.material.empty();
        std::string orig;
        if (gS.origFloor >= 0) orig = mat ? trf("As in the material: %s", toolFloorName(gS.origFloor).c_str()) : trf("Exactly as in the original (mostly %s)", toolFloorName(gS.origFloor).c_str());
        else orig = mat ? tr("As in the material (it names no floor)") : tr("As in the original (not exported)");
        const std::string own = trf("The floor brush's value: %s", toolFloorName(toolState().floorValue).c_str());
        if (ImGui::BeginCombo("##texfloor", gS.floorMode == 0 ? orig.c_str() : own.c_str())) {
            if (ImGui::Selectable(orig.c_str(), gS.floorMode == 0)) gS.floorMode = 0;
            if (ImGui::Selectable(own.c_str(), gS.floorMode == 1)) gS.floorMode = 1;
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The value most of the original's floor has under the chosen square, or the floor value of the material (closed, flat, a ramp...), or the one chosen in the floor brush."));
    }
    const char *hint = gS.erase ? tr("Drag erases the painted squares under it, Shift+drag a rectangle. The floor is not touched. Ctrl+Z takes a stroke back.")
                                : tr("Drag paints squares of the texture, Shift+drag fills a rectangle, right-click drag erases. The picture is a reference to the original (nothing of it is copied into the mod); Ctrl+Z takes a stroke back.");
    uiHintLine(hint);
    if (!gS.notice.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(gS.noticeBad ? themeWarn() : themeOk(), "%s", gS.notice.c_str());
        ImGui::PopTextWrapPos();
    }
}

void textureToolInput(StageView &v, const MapMouse &m) {
    if (v.readOnly || v.patch) return;
    const int c = cellSize();
    const int cx = floorDiv(m.px(), c), cy = floorDiv(m.py(), c);
    if (!gS.active) {
        if (!m.hovered) return;
        const bool left = ImGui::IsMouseClicked(ImGuiMouseButton_Left), right = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (!left && !right) return;
        const bool erasing = right || gS.erase;
        if (!erasing && !gS.src.valid()) {
            gS.notice = tr("Choose a texture in the Assets dock first.");
            gS.noticeBad = true;
            return;
        }
        gS.active = true;
        gS.erasing = erasing;
        gS.button = right ? ImGuiMouseButton_Right : ImGuiMouseButton_Left;
        gS.rectangle = ImGui::GetIO().KeyShift;
        gS.cells.clear();
        gS.lastCx = gS.cornerCx = cx;
        gS.lastCy = gS.cornerCy = cy;
        if (!gS.rectangle) addCell(cx, cy);
        return;
    }
    if (ImGui::IsMouseDown(gS.button)) {
        if (!gS.rectangle) addLine(cx, cy);
        return;
    }
    if (gS.rectangle) addRectangle(gS.cornerCx, gS.cornerCy, cx, cy);
    finish(v);
}

void textureToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m) {
    if (v.readOnly || v.patch) return;
    const bool erasing = gS.active ? gS.erasing : gS.erase;
    if (!erasing && !gS.src.valid()) return;
    const int c = cellSize();
    std::vector<std::pair<int, int>> cells = gS.cells;
    const int cx = floorDiv(m.px(), c), cy = floorDiv(m.py(), c);
    if (gS.active && gS.rectangle) {
        for (int y = std::min(gS.cornerCy, cy); y <= std::max(gS.cornerCy, cy); y++)
            for (int x = std::min(gS.cornerCx, cx); x <= std::max(gS.cornerCx, cx); x++) cells.emplace_back(x, y);
    } else if (!gS.active && m.hovered) {
        cells.emplace_back(cx, cy);
    }
    if (cells.empty()) return;
    const bool tex = !erasing && ensureSourceTexture(gS.src);
    for (const auto &cell : cells) { // the ghost: the square as it will look, over every cell (the eraser: the square it takes out)
        const int x = cell.first * c, y = cell.second * c;
        if (x < 0 || y < 0 || x >= v.mapW || y >= v.mapH) continue;
        const int w = std::min(c, v.mapW - x), h = std::min(c, v.mapH - y);
        const ImVec2 a = m.toScreen(static_cast<float>(x), static_cast<float>(y)), z = m.toScreen(static_cast<float>(x + w), static_cast<float>(y + h));
        if (erasing) {
            dl->AddRectFilled(a, z, IM_COL32(230, 60, 60, 70));
            dl->AddRect(a, z, IM_COL32(240, 90, 90, 255), 0.0f, 0, 1.5f);
            dl->AddLine(a, z, IM_COL32(240, 90, 90, 200), 1.0f);
            dl->AddLine(ImVec2(a.x, z.y), ImVec2(z.x, a.y), IM_COL32(240, 90, 90, 200), 1.0f);
            continue;
        }
        if (tex)
            dl->AddImage(static_cast<ImTextureID>(gS.tex), a, z, ImVec2(static_cast<float>(gS.src.fx) / gS.texW, static_cast<float>(gS.src.fy) / gS.texH),
                         ImVec2(static_cast<float>(gS.src.fx + w) / gS.texW, static_cast<float>(gS.src.fy + h) / gS.texH), IM_COL32(255, 255, 255, 170));
        dl->AddRect(a, z, themeU32(themeAccent()), 0.0f, 0, 1.0f);
    }
}

void textureToolFree() { freeTexture(); }

void textureToolChoosePicker(float em) { originalsPicker(em); }

bool textureToolChooseMaterial(const std::string &ref, bool activate) {
    TextureSource src;
    if (!textureSourceMaterial(ref, src)) return false;
    gS.src = src;
    gS.origFloor = textureFloorOf(src);
    gS.notice.clear();
    if (activate) toolChoose(Tool::Texture);
    return true;
}

std::string textureToolChosenMaterial() { return gS.src.material; }
