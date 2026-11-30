// The Pieces tool; see pieces_ui.h.
#include "pieces_ui.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cfloat>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "edit_commands.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "kick_tree.h"
#include "pieces.h"
#include "asset_grid.h"
#include "pieces_select_ui.h"
#include "smoke_piece_stretch.h"
#include "stage_browser.h"
#include "theme.h"
#include "tools.h"
#include "ui_widgets.h"

namespace {

struct State {
    int mode = 0;        // 0 a piece of the library, 1 an object of an original stage
    std::string pieceId; // the chosen piece ("" none yet: the first of the catalogue)
    ObjectVariant object;
    bool haveObject = false;
    // the drag on an original stage
    bool dragging = false;
    int dragX = 0, dragY = 0;
    // the screenshot
    std::string shotPiece;
    bool shotDone = false, shotPlace = false, shotSelect = false;
    int shotStretch = 0; // "<id>:stretch3": the piece placed, then made 3 segments long
    // what the last click or save said
    std::string notice;
    bool noticeBad = false;
} gS;

// ---- thumbnails: the art of a piece cut from the original's exported background, small ---------------------------------------------------------

struct PieceThumb {
    unsigned tex = 0;
    int w = 0, h = 0;
    bool tried = false;
};
std::map<std::string, PieceThumb> gThumbs;
std::map<int, PngImage> gSources; // the exported backgrounds read so far (truecolour), kept while the palette is used
int gBuiltThisFrame = 0;
int gFrameSeen = -1;

const PieceThumb *pieceThumb(const PieceDef &p) {
    PieceThumb &t = gThumbs[p.id];
    if (t.tex != 0) return &t;
    if (t.tried || !p.hasArt) return nullptr;
    if (gFrameSeen != ImGui::GetFrameCount()) {
        gFrameSeen = ImGui::GetFrameCount();
        gBuiltThisFrame = 0;
    }
    if (gBuiltThisFrame >= 3) return nullptr; // a few thumbnails a frame: the first palette opening stays smooth
    gBuiltThisFrame++;
    t.tried = true;
    auto it = gSources.find(p.artStage);
    if (it == gSources.end()) {
        PngImage im = {};
        if (!stageReadOriginalBackground(p.artStage, im)) im = PngImage();
        it = gSources.emplace(p.artStage, im).first;
    }
    const PngImage &src = it->second;
    if (src.rgbPx == nullptr || p.art.x + p.art.w > src.w || p.art.y + p.art.h > src.h) return nullptr;
    const int f = std::max(1, static_cast<int>(std::ceil(std::max(p.art.w / 160.0, p.art.h / 120.0))));
    const int w = (p.art.w + f - 1) / f, h = (p.art.h + f - 1) / f;
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
    const std::vector<uint8_t> cut = pieceMaskPixels(p); // the thumbnail shows only the object: what the mask cuts away is transparent
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int sum[3] = {0, 0, 0}, n = 0, kept = 0;
            for (int yy = y * f; yy < std::min((y + 1) * f, p.art.h); yy++)
                for (int xx = x * f; xx < std::min((x + 1) * f, p.art.w); xx++) {
                    const uint8_t *px = &src.rgbPx[(static_cast<size_t>(p.art.y + yy) * src.w + p.art.x + xx) * 3];
                    sum[0] += px[0];
                    sum[1] += px[1];
                    sum[2] += px[2];
                    kept += cut[static_cast<size_t>(yy) * p.art.w + xx];
                    n++;
                }
            uint8_t *o = &rgba[(static_cast<size_t>(y) * w + x) * 4];
            o[0] = static_cast<uint8_t>(sum[0] / n);
            o[1] = static_cast<uint8_t>(sum[1] / n);
            o[2] = static_cast<uint8_t>(sum[2] / n);
            o[3] = static_cast<uint8_t>(255 * kept / n);
        }
    glGenTextures(1, &t.tex);
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    t.w = w;
    t.h = h;
    return &t;
}

// Draws a texture of w x h pixels, whole, centred and as big as fits in the box [a, b].
void drawFit(ImDrawList *dl, unsigned tex, int w, int h, ImVec2 a, ImVec2 b, ImU32 tint = IM_COL32_WHITE) {
    if (w <= 0 || h <= 0) return;
    const float s = std::min((b.x - a.x) / w, (b.y - a.y) / h);
    const ImVec2 sz(w * s, h * s), at(a.x + ((b.x - a.x) - sz.x) * 0.5f, a.y + ((b.y - a.y) - sz.y) * 0.5f);
    dl->AddImage(static_cast<ImTextureID>(tex), at, ImVec2(at.x + sz.x, at.y + sz.y), ImVec2(0, 0), ImVec2(1, 1), tint);
}

// What a card shows of a piece: the art when it has some, else its objects or its kick tree as they will stand.
void drawPieceArt(ImDrawList *dl, const PieceDef &p, ImVec2 a, ImVec2 b) {
    if (p.hasArt) {
        const PieceThumb *t = pieceThumb(p);
        if (t != nullptr) {
            drawFit(dl, t->tex, t->w, t->h, a, b);
            return;
        }
    } else if (!p.objects.empty()) {
        struct Pic {
            const KickTree *k;
            int x0, y0, x1, y1;
        };
        std::vector<Pic> pics;
        int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
        for (const PieceObject &o : p.objects) {
            int frame = o.frame; // an animated piece plays the game's own frame cycle in its thumbnail
            if (o.hasCycle && o.cycleLast > o.cycleFirst) frame = o.cycleFirst + static_cast<int>(ImGui::GetTime() * 60.0 / std::max(1, o.cycleDelay)) % (o.cycleLast - o.cycleFirst + 1);
            const KickTree *k = stageFrameTexture(o.sheet, frame);
            if (k == nullptr) continue;
            Pic q = {k, o.dx - k->originX, o.dy - k->originY, o.dx - k->originX + k->w, o.dy - k->originY + k->h};
            x0 = std::min(x0, q.x0);
            y0 = std::min(y0, q.y0);
            x1 = std::max(x1, q.x1);
            y1 = std::max(y1, q.y1);
            pics.push_back(q);
        }
        if (!pics.empty()) {
            const float s = std::min((b.x - a.x) / (x1 - x0), (b.y - a.y) / (y1 - y0));
            const ImVec2 at(a.x + ((b.x - a.x) - (x1 - x0) * s) * 0.5f, a.y + ((b.y - a.y) - (y1 - y0) * s) * 0.5f);
            for (const Pic &q : pics)
                dl->AddImage(static_cast<ImTextureID>(q.k->tex), ImVec2(at.x + (q.x0 - x0) * s, at.y + (q.y0 - y0) * s), ImVec2(at.x + (q.x1 - x0) * s, at.y + (q.y1 - y0) * s));
            return;
        }
    } else if (!p.hiddenSpots.empty()) {
        const KickTree *k = kickTree();
        if (k != nullptr) {
            drawFit(dl, k->tex, k->w, k->h, a, b);
            return;
        }
    }
    const ImVec2 sz = ImGui::CalcTextSize(ICON_PACKAGE);
    dl->AddText(ImVec2((a.x + b.x - sz.x) * 0.5f, (a.y + b.y - sz.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_PACKAGE); // the picture is not there (yet)
}

const PieceDef *chosenPiece() {
    const std::vector<PieceDef> &cat = pieceCatalogue();
    if (cat.empty()) return nullptr;
    const PieceDef *p = pieceFind(gS.pieceId);
    return p != nullptr ? p : &cat[0];
}

} // namespace

// ---- the tool -------------------------------------------------------------------------------------------------------------------------------

void piecesShotRequest(const char *pieceId) {
    toolChoose(Tool::Piece);
    if (pieceId != nullptr && std::strcmp(pieceId, "dock-mine") == 0) { // the Assets dock on Pieces > Mine (empty with a fresh user folder)
        assetsShowGroup(4);
        return;
    }
    if (pieceId != nullptr && std::strncmp(pieceId, "editor-", 7) == 0) { // "editor-empty" / "editor-selection": the selection editor on the arena of stage 330 (open that original with --studio-open)
        pieceEditorShot(pieceId + 7);
        return;
    }
    gS.shotPiece = pieceId != nullptr ? pieceId : "";
    gS.shotStretch = 0;
    const size_t st = gS.shotPiece.rfind(":stretch"); // "<id>:stretchN": the piece (a stretchable one of the test fixtures) made N segments long
    if (st != std::string::npos) {
        gS.shotStretch = std::atoi(gS.shotPiece.c_str() + st + 8);
        gS.shotPiece.resize(st);
        std::string why;
        smokeRegisterStretchPieces(why);
    }
    const size_t sel = gS.shotPiece.rfind(":select"); // "<id>:select": the piece placed, then picked with the Select tool (the Inspector shows it)
    gS.shotSelect = sel != std::string::npos && sel + 7 == gS.shotPiece.size();
    if (gS.shotSelect) gS.shotPiece.resize(sel);
    const size_t colon = gS.shotPiece.rfind(":map"); // "<id>:map": the piece on the map (the same as the plain id now that the pieces are picked in the Assets dock)
    if (colon != std::string::npos && colon + 4 == gS.shotPiece.size()) gS.shotPiece.resize(colon);
    gS.shotDone = false;
    gS.shotPlace = true;
}

const char *piecesToolHint(const StageView &v) {
    return v.readOnly ? tr("Drag a rectangle or right-click to create a piece from this stage.")
           : gS.mode == 1 ? tr("Click to place the object (it takes the sheet of its stage). Choose another in the Assets dock.")
                          : tr("Click to place the piece: the picture, the floor under it and its slots, as one edit. Del removes the piece under the cursor.");
}

void piecesToolOptions(StageView &v) {
    if (!gS.shotDone && gS.shotPlace && v.framesDrawn >= 2 && !v.readOnly) { // the screenshot: a piece placed in the middle
        gS.shotDone = true;
        const PieceDef *p = pieceFind(gS.shotPiece);
        if (p != nullptr) {
            gS.pieceId = p->id;
            std::string why;
            const PRect b = pieceBounds(*p);
            std::unique_ptr<EditCommand> c = makePlacePieceCommand(v, *p, v.mapW * 3 / 5, v.mapH - b.h - 90, why); // right of the spawn and low
            if (c != nullptr) v.history.run(v, std::move(c));
            if (c == nullptr && !why.empty()) std::fprintf(stderr, "studio: shot: %s\n", why.c_str());
            if (gS.shotStretch > 1) {
                const std::vector<PieceRecord> recs = pieceRecords(v);
                if (!recs.empty()) {
                    std::unique_ptr<EditCommand> sc = makeStretchPieceCommand(v, recs.back().id, gS.shotStretch, why);
                    if (sc != nullptr) v.history.run(v, std::move(sc));
                }
            }
            if (gS.shotSelect) {
                const std::vector<PieceRecord> recs = pieceRecords(v);
                toolState().active = Tool::Select;
                if (!recs.empty()) pieceSelectAt(v, recs.back().bounds.x + recs.back().bounds.w / 2, recs.back().bounds.y + recs.back().bounds.h / 2, ItemRef());
                return;
            }
        }
    }
    if (!v.readOnly && !v.patch) { // what a click places: the pieces are picked in ONE place, the Assets dock; this is only a label of the choice
        std::string chosen;
        if (gS.mode == 1 && gS.haveObject) chosen = trf("Frame %d", gS.object.frame) + " (" + trf("object of stage %d", gS.object.stage) + ")";
        else if (const PieceDef *c = chosenPiece()) chosen = pieceName(*c);
        if (!chosen.empty()) {
            uiSameLineIfFitsWidth(ImGui::GetFontSize() * 16);
            ImGui::TextDisabled("%s", (std::string(tr("Chosen: ")) + chosen).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Pick pieces and objects in the Assets dock; this is what a click on the map places."));
        }
    }
    {
        bool bad = false;
        const std::string n = pieceEditorTakeNotice(&bad);
        if (!n.empty()) {
            gS.notice = n;
            gS.noticeBad = bad;
        }
    }
    if (!v.readOnly && !v.patch && !pieceEditorIsOpen()) { // Edit cut-out... of the chosen piece when it is one of your own
        const PieceDef *c = gS.mode == 0 ? chosenPiece() : nullptr;
        if (c != nullptr && !c->builtin && c->hasArt) {
            uiSameLineIfFitsWidth(ImGui::GetFontSize() * 12);
            if (ImGui::SmallButton(tr("Edit cut-out..."))) {
                std::string why;
                if (!pieceEditorOpenCutout(*c, why)) {
                    gS.notice = why;
                    gS.noticeBad = true;
                }
            }
        }
    }
    if (!gS.notice.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(gS.noticeBad ? themeWarn() : themeOk(), "%s", gS.notice.c_str());
        ImGui::PopTextWrapPos();
    }
}

namespace {

struct Box {
    int x, y, w, h;
};
Box boxBetween(int ax, int ay, int bx, int by) { return {std::min(ax, bx), std::min(ay, by), std::abs(bx - ax), std::abs(by - ay)}; }

// Where the chosen piece would go with the cursor in its middle.
bool ghostOrigin(const StageView &v, const MapMouse &m, const PieceDef &p, int *ox, int *oy) {
    const PRect b = pieceBounds(p);
    pieceFitOrigin(v, p, m.px() - b.x - b.w / 2, m.py() - b.y - b.h / 2, ox, oy);
    return true;
}

} // namespace

void piecesToolInput(StageView &v, const MapMouse &m) {
    if (v.readOnly) { // Save as piece: drag a rectangle
        if (!gS.dragging) {
            if (m.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                gS.dragging = true;
                gS.dragX = m.px();
                gS.dragY = m.py();
            }
            return;
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
        gS.dragging = false;
        const Box b = boxBetween(gS.dragX, gS.dragY, m.px(), m.py());
        if (b.w < 16 || b.h < 16) return;
        pieceEditorOpenCapture(coreStageOriginalNumber(&v.stage), PRect{b.x, b.y, b.w, b.h});
        gS.notice.clear();
        return;
    }
    if (v.patch || !m.hovered) return;
    ImGuiIO &io = ImGui::GetIO();
    if (!io.WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        const std::string recId = pieceRecordAt(v, m.px(), m.py());
        if (!recId.empty()) {
            std::string why;
            std::unique_ptr<EditCommand> c = makeRemovePieceCommand(v, recId, why);
            if (c != nullptr) v.history.run(v, std::move(c));
            gS.notice = c == nullptr ? why : "";
            gS.noticeBad = true;
        }
        return;
    }
    if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
    std::string why;
    std::unique_ptr<EditCommand> c;
    if (gS.mode == 1) {
        if (!gS.haveObject) {
            gS.notice = tr("Choose an object in the palette first (Objects tab).");
            gS.noticeBad = true;
            return;
        }
        c = makePlaceObjectCommand(v, gS.object, m.px(), m.py(), why);
    } else if (const PieceDef *p = chosenPiece()) {
        c = piecesPlaceCommand(v, *p, m.px(), m.py(), why);
    }
    if (c != nullptr) {
        v.history.run(v, std::move(c));
        gS.notice.clear();
    } else {
        gS.notice = why;
        gS.noticeBad = true;
    }
}

void piecesToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m) {
    if (v.readOnly) {
        if (!gS.dragging) return;
        const Box b = boxBetween(gS.dragX, gS.dragY, m.px(), m.py());
        dl->AddRect(m.toScreen(static_cast<float>(b.x), static_cast<float>(b.y)), m.toScreen(static_cast<float>(b.x + b.w), static_cast<float>(b.y + b.h)), themeU32(themeAccent()), 0.0f, 0, 2.0f);
        return;
    }
    if (v.patch || !m.hovered) return;
    const std::string placed = pieceRecordAt(v, m.px(), m.py());
    if (!placed.empty()) { // the piece under the cursor: its outline (Del removes it)
        const std::vector<PieceRecord> recs = pieceRecords(v);
        if (const PieceRecord *r = pieceRecordFind(recs, placed)) {
            const PRect &q = r->bounds;
            dl->AddRect(m.toScreen(static_cast<float>(q.x), static_cast<float>(q.y)), m.toScreen(static_cast<float>(q.x + q.w), static_cast<float>(q.y + q.h)), themeU32(themeWarn()), 0.0f, 0, 2.0f);
            dl->AddText(m.toScreen(static_cast<float>(q.x), static_cast<float>(q.y)), themeU32(themeWarn()), pieceRecordTitle(*r).c_str());
        }
    }
    if (gS.mode != 0) return;
    const PieceDef *p = chosenPiece();
    if (p == nullptr) return;
    int ox, oy;
    ghostOrigin(v, m, *p, &ox, &oy);
    const PRect b = pieceBounds(*p);
    const ImVec2 a = m.toScreen(static_cast<float>(ox + b.x), static_cast<float>(oy + b.y)), z = m.toScreen(static_cast<float>(ox + b.x + b.w), static_cast<float>(oy + b.y + b.h));
    const PieceThumb *t = p->hasArt ? pieceThumb(*p) : nullptr;
    if (t != nullptr) dl->AddImage(static_cast<ImTextureID>(t->tex), a, z, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 140));
    dl->AddRect(a, z, themeU32(themeAccent()), 0.0f, 0, 2.0f);
    for (const PieceSlot &s : p->slots) // the trigger strips
        dl->AddRect(m.toScreen(static_cast<float>(ox + s.rect.x), static_cast<float>(oy + s.rect.y)), m.toScreen(static_cast<float>(ox + s.rect.x + s.rect.w), static_cast<float>(oy + s.rect.y + s.rect.h)),
                    themeU32(themeFamilyColour(ColourFamily::Movement)), 0.0f, 0, 1.5f);
}

// ---- what the Assets browser (asset_grid.cpp) shares with the tool ----------------------------------------------------------------------------

void piecesDrawPieceArt(ImDrawList *dl, const PieceDef &p, ImVec2 a, ImVec2 b) { drawPieceArt(dl, p, a, b); }

void piecesDrawObjectArt(ImDrawList *dl, const ObjectVariant &o, ImVec2 a, ImVec2 b, int frame) {
    const KickTree *k = stageFrameTexture(o.stage, frame >= 0 ? frame : o.frame);
    if (k != nullptr) {
        drawFit(dl, k->tex, k->w, k->h, a, b);
        return;
    }
    const ImVec2 sz = ImGui::CalcTextSize(ICON_PACKAGE);
    dl->AddText(ImVec2((a.x + b.x - sz.x) * 0.5f, (a.y + b.y - sz.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_PACKAGE);
}

std::unique_ptr<EditCommand> piecesPlaceCommand(const StageView &v, const PieceDef &p, int mx, int my, std::string &why) {
    int ox, oy;
    const PRect b = pieceBounds(p);
    pieceFitOrigin(v, p, mx - b.x - b.w / 2, my - b.y - b.h / 2, &ox, &oy); // the cursor in the middle of the piece, moved to fit the map
    return makePlacePieceCommand(v, p, ox, oy, why);
}

void piecesToolChoosePiece(const std::string &id) {
    gS.mode = 0;
    gS.pieceId = id;
    toolChoose(Tool::Piece);
}

void piecesToolChooseObject(const ObjectVariant &o) {
    gS.mode = 1;
    gS.object = o;
    gS.haveObject = true;
    toolChoose(Tool::Piece);
}

void piecesForgetThumb(const std::string &id) {
    auto it = gThumbs.find(id);
    if (it == gThumbs.end()) return;
    if (it->second.tex != 0) glDeleteTextures(1, &it->second.tex);
    gThumbs.erase(it);
}

std::string piecesToolChosenPiece() { return gS.mode == 0 ? gS.pieceId : std::string(); }

void piecesFree() {
    pieceEditorFree();
    for (auto &kv : gThumbs)
        if (kv.second.tex != 0) glDeleteTextures(1, &kv.second.tex);
    gThumbs.clear();
    for (auto &kv : gSources) pngImageFree(&kv.second);
    gSources.clear();
}
