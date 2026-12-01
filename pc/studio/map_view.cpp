// The Map panel: the options bar, the map canvas with its floating toolbar and zoom controls, and the status bar. See map_view.h.
#include "map_view.h"
#include "connections.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "asset_grid.h"
#include "behaviour_ui.h"
#include "catalogue.h"
#include "edit_commands.h"
#include "i18n.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "kick_tree.h"
#include "layer_colors.h"
#include "panels.h"
#include "pickers.h"
#include "pieces.h"
#include "pieces_select_ui.h"
#include "pieces_ui.h"
#include "scene_tree.h"
#include "texture_brush.h"
#include "tool_texture.h"
#include "places.h"
#include "tool_input.h"
#include "thumbs.h"
#include "icons.h"
#include "theme.h"
#include "modes.h"
#include "tools.h"
#include "ui_widgets.h"

const char *const kMapWindow = TR_NOOP("Map");

namespace {

// A kind's markers show when its eye is on and it belongs to the editing mode (or "Show all" is on, scene_tree.h); the selected item's kind always does, so a selection never vanishes.
bool overlayShown(const StageView &v, ItemKind k) { return v.showOverlay[static_cast<int>(k)] && (sceneKindShown(k) || v.selected.kind == k); }

bool gForceHover = false; // --studio-shot-hover: the tooltip of this map point is drawn without a cursor
float gForceX = 0.0f, gForceY = 0.0f;

const float kMinZoom = 0.05f, kMaxZoom = 64.0f;
// The marker chips' radius and how close (on screen) the cursor must be to a spawn, actor or event: a marker is clickable on all of its chip.
float markerRadius() { return ImGui::GetFontSize() * 0.72f; }
float pointHitPixels() { return std::max(9.0f, markerRadius() + 1.0f); }

const ImU32 kSelectedColor = IM_COL32(255, 255, 255, 255);

// The canvas: where it sits on screen and how a map pixel becomes a screen point.
struct Canvas {
    ImVec2 p0, size;
    const StageView *v;
    ImVec2 toScreen(float mx, float my) const { return ImVec2(p0.x + v->originX + mx * v->zoom, p0.y + v->originY + my * v->zoom); }
    ImVec2 toMap(ImVec2 s) const { return ImVec2((s.x - p0.x - v->originX) / v->zoom, (s.y - p0.y - v->originY) / v->zoom); }
};

void fitToWindow(StageView &v, ImVec2 size) {
    if (v.mapW <= 0 || v.mapH <= 0) return;
    v.zoom = std::clamp(std::min(size.x / v.mapW, size.y / v.mapH) * 0.96f, kMinZoom, kMaxZoom);
    v.originX = (size.x - v.mapW * v.zoom) * 0.5f;
    v.originY = (size.y - v.mapH * v.zoom) * 0.5f;
}

// ---- items on the map -----------------------------------------------------------------------------------------

const char *idOrPlaceholder(const CoreItem &it) { return it.id != nullptr ? it.id : "?"; }

// What the map writes beside an item: the character's name for an actor the export only numbered, else its id (the number stays in the tooltip).
std::string mapLabel(const StageView &v, ItemKind k, int i, const CoreItem &it) {
    if (k == ItemKind::Actor) {
        const std::string name = itemName(v, ItemRef{k, i}, false);
        if (!name.empty()) return name;
    }
    return idOrPlaceholder(it);
}

// The ids written beside the markers. They are laid out after everything else is drawn so that a label never covers a marker or another label:
// each one tries the right of its marker, then below, above and to the left, and is left out when every place is taken (unless it is wanted:
// the selected and the hovered item always show their id).
struct LabelPlacer {
    struct Box {
        float x0, y0, x1, y1;
        bool hits(const Box &o) const { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
    };
    struct Req {
        ImVec2 anchor;
        float radius;
        ImU32 colour;
        std::string text;
        bool must;
    };
    std::vector<Box> taken;
    std::vector<Req> reqs;

    void occupy(ImVec2 a, ImVec2 b) { taken.push_back({std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)}); }
    void chip(ImVec2 c, float r) { occupy(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r)); }
    void label(ImVec2 anchor, float radius, ImU32 colour, const char *text, bool must) { reqs.push_back({anchor, radius, colour, text, must}); }

    void flush(ImDrawList *dl) {
        std::stable_sort(reqs.begin(), reqs.end(), [](const Req &a, const Req &b) { return a.must && !b.must; });
        for (const Req &r : reqs) {
            const ImVec2 sz = ImGui::CalcTextSize(r.text.c_str());
            const float gap = 3.0f;
            const ImVec2 spots[4] = {ImVec2(r.anchor.x + r.radius + gap, r.anchor.y - sz.y * 0.5f), ImVec2(r.anchor.x - sz.x * 0.5f, r.anchor.y + r.radius + gap),
                                     ImVec2(r.anchor.x - sz.x * 0.5f, r.anchor.y - r.radius - gap - sz.y),
                                     ImVec2(r.anchor.x - r.radius - gap - sz.x, r.anchor.y - sz.y * 0.5f)};
            const ImVec2 *at = nullptr;
            for (const ImVec2 &p : spots) {
                const Box b = {p.x - 1, p.y - 1, p.x + sz.x + 1, p.y + sz.y + 1};
                bool free = true;
                for (const Box &t : taken) free = free && !b.hits(t);
                if (free) {
                    at = &p;
                    break;
                }
            }
            if (at == nullptr && r.must) at = &spots[0];
            if (at == nullptr) continue;
            dl->AddRectFilled(ImVec2(at->x - 2, at->y - 1), ImVec2(at->x + sz.x + 2, at->y + sz.y + 1), IM_COL32(8, 10, 16, 170), 3.0f);
            dl->AddText(*at, r.colour, r.text.c_str());
            occupy(ImVec2(at->x - 2, at->y - 1), ImVec2(at->x + sz.x + 2, at->y + sz.y + 1));
        }
    }
};

// An actor's look on the map: its character's field sprite (the first frame facing down, the picture the character picker
// shows), standing with its feet on the actor's point and drawn at the map's zoom. False while there is no picture (a
// character without a sprite, or one still loading); the actor is then only its dot.
struct ActorSprite {
    unsigned tex = 0;
    ImVec2 a, b; // screen corners
};

bool actorSprite(const Canvas &c, const CoreItem &actor, ActorSprite &out) {
    if (!actor.hasX || !actor.hasY) return false;
    const ExtJson *ch = extJsonGet(&actor.rest, "character"), *sp = extJsonGet(&actor.rest, "sprite");
    int id = ch != nullptr && ch->t == 0 ? static_cast<int>(ch->num) : -1;
    std::string sprite = sp != nullptr && sp->t == 1 && sp->str != nullptr ? sp->str : "";
    if (id < 0 && sprite.empty()) return false;
    const CharacterEntry *e = findCharacter(catalogue(), id, sprite, c.v->mod);
    if (e == nullptr || e->thumbPng.empty()) return false;
    const Thumb *t = thumbGet(e->thumbPng);
    if (t == nullptr || t->w <= 0 || t->h <= 0) return false;
    ImVec2 feet = c.toScreen(static_cast<float>(actor.x), static_cast<float>(actor.y));
    float w = t->w * c.v->zoom, h = t->h * c.v->zoom;
    out.tex = t->tex;
    out.a = ImVec2(feet.x - w * 0.5f, feet.y - h);
    out.b = ImVec2(feet.x + w * 0.5f, feet.y);
    return true;
}

// A kick tree on the map: the sprite the game draws at a hidden spot, its roots on the spot's point, at the map's zoom. False without
// the picture (the export lacks the sheet); the spot is then a plain marker.
struct TreeSprite {
    unsigned tex = 0;
    ImVec2 a, b, base; // screen corners and the spot's point
};

bool treeSprite(const Canvas &c, const CoreItem &spot, TreeSprite &out) {
    if (!spot.hasX || !spot.hasY) return false;
    const KickTree *t = kickTree();
    if (t == nullptr) return false;
    out.base = c.toScreen(static_cast<float>(spot.x), static_cast<float>(spot.y));
    const float z = c.v->zoom;
    out.tex = t->tex;
    out.a = ImVec2(out.base.x - t->originX * z, out.base.y - t->originY * z);
    out.b = ImVec2(out.a.x + t->w * z, out.a.y + t->h * z);
    return true;
}

// The kick trees of the stage in drawing order: the typed spots, then an original stage's objects of kind "hidden-spot".
template <class F> void eachKickTree(const StageView &v, F f) {
    for (int i = 0; i < v.stage.hiddenSpots.n; i++) f(ItemKind::HiddenSpot, i, v.stage.hiddenSpots.v[i]);
    for (int i = 0; i < v.stage.objects.n; i++)
        if (isKickTreeObject(v.stage.objects.v[i])) f(ItemKind::Object, i, v.stage.objects.v[i]);
}

// A battle zone: a soft fill, a thin outline and its name in a chip at the corner (icon only when labels are off or the map is small).
// A rectangle outlined with dashes: the frame of something that is not itself what the frame encloses.
void dashedRect(ImDrawList *dl, ImVec2 a, ImVec2 b, ImU32 col, float thick) {
    const ImVec2 corners[5] = {a, ImVec2(b.x, a.y), b, ImVec2(a.x, b.y), a};
    for (int e = 0; e < 4; e++) {
        const ImVec2 p0 = corners[e], p1 = corners[e + 1];
        const float len = std::max(std::fabs(p1.x - p0.x) + std::fabs(p1.y - p0.y), 0.001f);
        for (float t = 0; t < len; t += 8.0f) {
            const float t1 = std::min(t + 4.0f, len);
            dl->AddLine(ImVec2(p0.x + (p1.x - p0.x) * t / len, p0.y + (p1.y - p0.y) * t / len), ImVec2(p0.x + (p1.x - p0.x) * t1 / len, p0.y + (p1.y - p0.y) * t1 / len), col, thick);
        }
    }
}

// A battle zone: the fight happens only on the cells of areas.png that hold its area number, so the box around them is only the handle to pick it
// (a dashed frame, no fill); the selected zone's own cells are lit (drawBattleCells).
void drawBattleZone(ImDrawList *dl, LabelPlacer &lp, ImVec2 a, ImVec2 b, const ImVec4 &col, const char *id, bool showName, bool selected) {
    if (selected) dashedRect(dl, ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), kSelectedColor, 2.0f);
    else dashedRect(dl, a, b, themeU32(col, 0.6f), 1.0f);
    const float r = markerRadius() * 0.8f;
    const ImVec2 c(a.x + r + 3, a.y + r + 3);
    if (showName && id != nullptr) {
        const ImVec2 sz = ImGui::CalcTextSize(id);
        const ImVec2 lo(a.x + 3, a.y + 3), hi(a.x + 3 + r * 2 + 4 + sz.x + 5, a.y + 3 + r * 2);
        dl->AddRectFilled(lo, hi, IM_COL32(12, 14, 20, 215), r);
        dl->AddRect(lo, hi, themeU32(col, 0.9f), r, 0, 1.2f);
        const float size = r * 1.3f;
        ImFont *font = ImGui::GetFont();
        const ImVec2 isz = font->CalcTextSizeA(size, FLT_MAX, 0.0f, ICON_SWORDS);
        dl->AddText(font, size, ImVec2(c.x - isz.x * 0.5f, c.y - isz.y * 0.5f), themeU32(col), ICON_SWORDS);
        dl->AddText(ImVec2(a.x + 3 + r * 2 + 2, c.y - sz.y * 0.5f), themeU32(col), id);
        lp.occupy(lo, hi);
    } else {
        uiIconChip(dl, c, ICON_SWORDS, themeU32(col), r);
        lp.chip(c, r);
    }
}

// The cells of the selected battle zone (areas.png holds its "area" number there), lit row run by row run inside its box: what the fight covers.
void drawBattleCells(const Canvas &c, ImDrawList *dl, const StageView &v, const BattleBox &b, const CoreItem &battle, const ImVec4 &col) {
    const PngImage &ar = v.stage.areas;
    const ExtJson *num = extJsonGet(&battle.rest, "area");
    if (ar.px == nullptr || num == nullptr || num->t != 0) return;
    const int area = static_cast<int>(num->num);
    const ImU32 fill = themeU32(col, 0.45f);
    for (int y = std::max(b.y0, 0); y < std::min(b.y1, ar.h); y++) {
        const uint8_t *row = &ar.px[static_cast<size_t>(y) * ar.w];
        for (int x = std::max(b.x0, 0); x < std::min(b.x1, ar.w);) {
            if (row[x] != area) {
                x++;
                continue;
            }
            int x1 = x;
            while (x1 < std::min(b.x1, ar.w) && row[x1] == area) x1++;
            dl->AddRectFilled(c.toScreen(static_cast<float>(x), static_cast<float>(y)), c.toScreen(static_cast<float>(x1), static_cast<float>(y + 1)), fill);
            x = x1;
        }
    }
}

// The piece the Select tool picked: its box with a heavy outline and its name above it.
void drawSelectedPiece(const Canvas &c, ImDrawList *dl) {
    PieceRecord rec;
    if (pieceSelection(*c.v, &rec) < 0) return;
    const PRect box = rec.bounds;
    const float ddx = static_cast<float>(c.v->pieceDragDX), ddy = static_cast<float>(c.v->pieceDragDY); // a drag in progress: the outline follows the cursor
    const ImVec2 a = c.toScreen(static_cast<float>(box.x) + ddx, static_cast<float>(box.y) + ddy), b = c.toScreen(static_cast<float>(box.x + box.w) + ddx, static_cast<float>(box.y + box.h) + ddy);
    dl->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), kSelectedColor, 0.0f, 0, 3.0f);
    int hx = 0, hy = 0, hsx = 0, hsy = 0;
    if (!c.v->readOnly && !c.v->patch && pieceStretchHandle(*c.v, rec, &hx, &hy, &hsx, &hsy)) { // a piece that can be made longer or shorter: the handle at the end of its step
        const PieceDef *def = pieceRecordDef(rec);
        if (c.v->pieceStretchPreview > 0 && def != nullptr) { // the length the release would give
            const PRect pb = pieceBoundsStretched(*def, c.v->pieceStretchPreview);
            const ImVec2 pa = c.toScreen(static_cast<float>(rec.x + pb.x), static_cast<float>(rec.y + pb.y)), pz = c.toScreen(static_cast<float>(rec.x + pb.x + pb.w), static_cast<float>(rec.y + pb.y + pb.h));
            dl->AddRect(pa, pz, kSelectedColor, 0.0f, 0, 2.0f);
            const std::string len = trf("Length: %d segments", c.v->pieceStretchPreview);
            dl->AddText(ImVec2(pa.x + 4, pz.y + 4), kSelectedColor, len.c_str());
        }
        const ImVec2 h = c.toScreen(static_cast<float>(hx), static_cast<float>(hy));
        dl->AddRectFilled(ImVec2(h.x - 6, h.y - 6), ImVec2(h.x + 6, h.y + 6), kSelectedColor, 2.0f);
        dl->AddRect(ImVec2(h.x - 6, h.y - 6), ImVec2(h.x + 6, h.y + 6), IM_COL32(0, 0, 0, 220), 2.0f, 0, 1.5f);
        if (ImGui::IsMouseHoveringRect(ImVec2(h.x - 8, h.y - 8), ImVec2(h.x + 8, h.y + 8))) ImGui::SetTooltip("%s", tr("Drag to make the piece longer or shorter, a segment at a time."));
    }
    const std::string name = pieceRecordTitle(rec);
    const ImVec2 sz = ImGui::CalcTextSize(name.c_str());
    const ImVec2 at(a.x, a.y - sz.y - 6.0f);
    dl->AddRectFilled(ImVec2(at.x - 3, at.y - 1), ImVec2(at.x + sz.x + 3, at.y + sz.y + 1), IM_COL32(0, 0, 0, 200));
    dl->AddText(at, kSelectedColor, name.c_str());
}

void drawOverlays(const Canvas &c, ImDrawList *dl, ItemRef hovered) {
    const StageView &v = *c.v;
    const CoreStage &s = v.stage;
    LabelPlacer lp;
    const float R = markerRadius();
    auto selected = [&](ItemKind k, int i) { return v.selected.kind == k && v.selected.index == i; };
    auto isHovered = [&](ItemKind k, int i) { return hovered.kind == k && hovered.index == i; };
    // Whether an item's id is written beside it: a crowded map stays readable (Layers > Labels). At a low zoom only the icons show.
    auto labelled = [&](ItemKind k, int i) {
        if (v.labelMode == 1) return true;
        if (v.labelMode == 2) return false;
        return selected(k, i) || isHovered(k, i) || v.zoom >= 1.0f;
    };
    // The item the user points at or has selected keeps its id even when the labels are off or crowded.
    auto wanted = [&](ItemKind k, int i) { return selected(k, i) || isHovered(k, i); };
    auto marker = [&](ItemKind k, int i, ImVec2 p, const char *icon, const ImVec4 &colour, float radius, const char *id) {
        uiIconChip(dl, p, icon, themeU32(colour), radius, selected(k, i));
        lp.chip(p, radius);
        if (id != nullptr && (labelled(k, i) || wanted(k, i))) lp.label(p, radius, themeU32(colour), id, wanted(k, i));
    };

    if (overlayShown(v, ItemKind::Battle)) {
        const ImVec4 col = themeKindColour(ItemKind::Battle);
        for (int i = 0; i < s.battles.n; i++) {
            const BattleBox &b = v.battleBoxes[i];
            if (!b.valid) continue;
            if (selected(ItemKind::Battle, i)) drawBattleCells(c, dl, v, b, s.battles.v[i], col);
            drawBattleZone(dl, lp, c.toScreen(static_cast<float>(b.x0), static_cast<float>(b.y0)), c.toScreen(static_cast<float>(b.x1), static_cast<float>(b.y1)), col,
                           idOrPlaceholder(s.battles.v[i]), labelled(ItemKind::Battle, i), selected(ItemKind::Battle, i));
        }
    }
    if (overlayShown(v, ItemKind::Slot)) {
        for (int i = 0; i < s.slots.n; i++) {
            const CoreItem &it = s.slots.v[i];
            int x0, y0, x1, y1;
            if (!slotRect(v, i, &x0, &y0, &x1, &y1)) continue;
            const PlaceInfo pi = placeInfo(it); // each kind has its icon, and its family's colour (places.h)
            const ImVec2 a = c.toScreen(static_cast<float>(x0), static_cast<float>(y0)), b = c.toScreen(static_cast<float>(x1), static_cast<float>(y1));
            dl->AddRectFilled(a, b, themeU32(pi.colourF, 0.14f));
            if (selected(ItemKind::Slot, i)) dl->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), kSelectedColor, 0.0f, 0, 3.0f);
            dl->AddRect(a, b, pi.colour, 0.0f, 0, 1.5f);
            marker(ItemKind::Slot, i, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), pi.icon, pi.colourF, R, idOrPlaceholder(it));
        }
    }
    if (overlayShown(v, ItemKind::Object)) { // the map's pieces (trees, signs): a small neutral chip and the id
        for (int i = 0; i < s.objects.n; i++) {
            const CoreItem &it = s.objects.v[i];
            if (!it.hasX || !it.hasY || isKickTreeObject(it)) continue; // a kick tree is drawn with the hidden spots
            if (const ExtJson *fr = extJsonGet(&it.rest, "frame")) { // the piece the object draws, from its own sheet (ADR-021: any original's), when the export has it
                const int sheet = coreObjectSheet(&s, &it);
                const KickTree *t = sheet > 0 && fr->t == 0 ? stageFrameTexture(sheet, static_cast<int>(fr->num)) : nullptr;
                if (t != nullptr) {
                    const ImVec2 base = c.toScreen(static_cast<float>(it.x), static_cast<float>(it.y));
                    const float z = v.zoom;
                    const ImVec2 a(base.x - t->originX * z, base.y - t->originY * z), b(a.x + t->w * z, a.y + t->h * z);
                    dl->AddImage(static_cast<ImTextureID>(t->tex), a, b);
                    if (selected(ItemKind::Object, i)) dl->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), kSelectedColor, 0.0f, 0, 2.0f);
                }
            }
            marker(ItemKind::Object, i, c.toScreen(static_cast<float>(it.x), static_cast<float>(it.y)), themeKindIcon(ItemKind::Object), themeKindColour(ItemKind::Object), R * 0.65f, idOrPlaceholder(it));
        }
    }
    if (overlayShown(v, ItemKind::HiddenSpot)) { // the kick trees: the game's palm, a small resource dot at its roots, the number with the labels
        const ImVec4 col = themeKindColour(ItemKind::HiddenSpot);
        eachKickTree(v, [&](ItemKind k, int i, const CoreItem &it) {
            if (!it.hasX || !it.hasY) return;
            TreeSprite ts;
            const bool has = treeSprite(c, it, ts);
            ImVec2 p = has ? ts.base : c.toScreen(static_cast<float>(it.x), static_cast<float>(it.y));
            std::string num = k == ItemKind::HiddenSpot ? std::to_string(i + 1) : std::string(idOrPlaceholder(it));
            if (has) {
                dl->AddImage(static_cast<ImTextureID>(ts.tex), ts.a, ts.b);
                if (selected(k, i)) dl->AddRect(ImVec2(ts.a.x - 2, ts.a.y - 2), ImVec2(ts.b.x + 2, ts.b.y + 2), kSelectedColor, 0.0f, 0, 2.0f);
                dl->AddCircleFilled(p, 4.0f, themeU32(col));
                dl->AddCircle(p, 5.0f, IM_COL32(0, 0, 0, 220), 12, 1.5f);
                lp.chip(p, 5.0f);
                if (labelled(k, i) || wanted(k, i)) lp.label(p, 5.0f, themeU32(col), num.c_str(), wanted(k, i));
            } else {
                marker(k, i, p, themeKindIcon(ItemKind::HiddenSpot), col, R, num.c_str()); // no picture: the icon chip
            }
        });
    }
    if (overlayShown(v, ItemKind::Actor)) { // the actors' sprites under their dots and labels
        for (int i = 0; i < s.actors.n; i++) {
            ActorSprite sp;
            if (!actorSprite(c, s.actors.v[i], sp)) continue;
            dl->AddImage(static_cast<ImTextureID>(sp.tex), sp.a, sp.b);
            if (selected(ItemKind::Actor, i)) dl->AddRect(sp.a, sp.b, kSelectedColor, 0.0f, 0, 2.0f);
        }
    }
    auto points = [&](ItemKind k, const CoreItemList &list) {
        if (!overlayShown(v, k)) return;
        const ImVec4 base = themeKindColour(k);
        for (int i = 0; i < list.n; i++) {
            const CoreItem &it = list.v[i];
            if (!it.hasX || !it.hasY) continue;
            ImVec2 p = c.toScreen(static_cast<float>(it.x), static_cast<float>(it.y));
            const ImVec4 colour = (k == ItemKind::Spawn && i == 0) ? themeWarn() : base; // the first spawn is where the player starts
            ActorSprite sp;
            if (k == ItemKind::Actor && actorSprite(c, it, sp)) { // the sprite shows the actor: a small dot at its feet, the id beside it
                dl->AddCircleFilled(p, 2.5f, themeU32(colour));
                dl->AddCircle(p, 4.0f, IM_COL32(0, 0, 0, 200), 12, 1.0f);
                lp.chip(p, 4.0f);
                if (labelled(k, i) || wanted(k, i)) lp.label(ImVec2(sp.b.x + 3, std::min(sp.a.y, p.y - 14) + 7), 0.0f, themeU32(colour), mapLabel(v, k, i, it).c_str(), wanted(k, i));
                continue;
            }
            const bool shown = labelled(k, i) || wanted(k, i);
            marker(k, i, p, themeKindIcon(k), colour, (k == ItemKind::Spawn && i == 0) ? R * 1.15f : R, shown ? mapLabel(v, k, i, it).c_str() : "");
        }
    };
    points(ItemKind::Event, s.events);
    points(ItemKind::Actor, s.actors);
    points(ItemKind::Spawn, s.spawns);
    lp.flush(dl);
    connectionsDrawArrivals(v, dl, c.toScreen(0, 0), v.zoom); // where the exits of other stages arrive here
}

// The item under a screen point: points first (they are small), then the areas of slots and battles.
ItemRef hitTest(const Canvas &c, ImVec2 mouse) {
    const StageView &v = *c.v;
    const CoreStage &s = v.stage;
    ImVec2 m = c.toMap(mouse);
    struct { ItemKind kind; const CoreItemList *list; } points[] = {
        {ItemKind::Spawn, &s.spawns}, {ItemKind::Actor, &s.actors}, {ItemKind::Event, &s.events}, {ItemKind::HiddenSpot, &s.hiddenSpots}, {ItemKind::Object, &s.objects}};
    for (const auto &pl : points) {
        if (!overlayShown(v, pl.kind)) continue;
        for (int i = 0; i < pl.list->n; i++) {
            const CoreItem &it = pl.list->v[i];
            if (!it.hasX || !it.hasY || (pl.kind == ItemKind::Object && isKickTreeObject(it))) continue; // a kick tree is hit on its sprite
            if (pl.kind == ItemKind::HiddenSpot && kickTree() != nullptr) continue;
            ImVec2 p = c.toScreen(static_cast<float>(it.x), static_cast<float>(it.y));
            if (std::hypot(p.x - mouse.x, p.y - mouse.y) <= pointHitPixels()) return ItemRef{pl.kind, i};
        }
    }
    if (overlayShown(v, ItemKind::HiddenSpot)) { // a kick tree's whole sprite (the later one is on top)
        ItemRef hit;
        eachKickTree(v, [&](ItemKind k, int i, const CoreItem &it) {
            TreeSprite ts;
            if (treeSprite(c, it, ts) && mouse.x >= ts.a.x && mouse.x < ts.b.x && mouse.y >= ts.a.y && mouse.y < ts.b.y) hit = ItemRef{k, i};
        });
        if (hit.kind != ItemKind::None) return hit;
    }
    if (overlayShown(v, ItemKind::Actor)) { // then an actor's whole sprite, the topmost (drawn last) first
        for (int i = s.actors.n - 1; i >= 0; i--) {
            ActorSprite sp;
            if (actorSprite(c, s.actors.v[i], sp) && mouse.x >= sp.a.x && mouse.x < sp.b.x && mouse.y >= sp.a.y && mouse.y < sp.b.y)
                return ItemRef{ItemKind::Actor, i};
        }
    }
    if (overlayShown(v, ItemKind::Slot)) {
        for (int i = 0; i < s.slots.n; i++) {
            int x0, y0, x1, y1;
            if (slotRect(v, i, &x0, &y0, &x1, &y1) && m.x >= x0 && m.x < x1 && m.y >= y0 && m.y < y1) return ItemRef{ItemKind::Slot, i};
        }
    }
    if (overlayShown(v, ItemKind::Battle)) {
        for (int i = 0; i < s.battles.n; i++) {
            const BattleBox &b = v.battleBoxes[i];
            if (b.valid && m.x >= b.x0 && m.x < b.x1 && m.y >= b.y0 && m.y < b.y1) return ItemRef{ItemKind::Battle, i};
        }
    }
    return ItemRef();
}

// One actor of the tooltip: who it is, its note and when it appears.
void actorLines(const CoreItem &a, const std::string &mod) {
    ImGui::Text("%s: %s", a.id != nullptr ? a.id : "?", actorLookLabel(a, mod).c_str());
    const std::string note = itemAbout(a);
    if (!note.empty()) ImGui::TextDisabled("%s", note.c_str());
    ImGui::Text(tr("Appears when: %s"), appearsWhenText(a).c_str());
}

// The tooltip text of an actor: every actor standing on the same point is listed.
void actorTooltip(const StageView &v, const CoreItem &it) {
    std::vector<const CoreItem *> here;
    for (int i = 0; i < v.stage.actors.n; i++) {
        const CoreItem &o = v.stage.actors.v[i];
        if (o.hasX && o.hasY && it.hasX && it.hasY && o.x == it.x && o.y == it.y) here.push_back(&o);
    }
    if (here.size() < 2) {
        actorLines(it, v.mod);
        return;
    }
    ImGui::Text(tr("%d actors on this spot"), static_cast<int>(here.size()));
    for (const CoreItem *a : here) {
        ImGui::Separator();
        actorLines(*a, v.mod);
    }
    ImGui::Separator();
    ImGui::TextDisabled("%s", tr("The game shows the ones whose conditions hold; the Studio draws them all."));
}

void tooltipFor(const StageView &v, ItemRef r) {
    const CoreItem *it = itemOf(v, r);
    if (it == nullptr) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
    ImGui::TextUnformatted(itemTitle(v, r).c_str());
    if (it->hasX && it->hasY && r.kind != ItemKind::Slot) ImGui::Text(tr("x %d, y %d"), it->x, it->y);
    if (it->hasDir) ImGui::Text(tr("dir %d"), it->dir);
    if (it->hasArea) ImGui::Text(tr("rectangle %d,%d  %d x %d"), it->area.x, it->area.y, it->area.w, it->area.h);
    if (r.kind == ItemKind::Actor) {
        actorTooltip(v, *it);
    } else if (r.kind == ItemKind::HiddenSpot || (r.kind == ItemKind::Object && isKickTreeObject(*it))) {
        ImGui::TextDisabled("%s", tr("A tree the player can kick (or search) for a prize; the game draws this palm here. Needs the Tree Boots (dw3:item/4). The prizes are shared by every kick tree of the stage."));
    } else {
        if (r.kind == ItemKind::Slot) { // the kind of place and what it asks of the player
            const PlaceInfo pi = placeInfo(*it);
            ImGui::TextColored(pi.colourF, "%s", pi.label);
            ImGui::TextDisabled("%s", pi.about);
            for (const std::string &need : placeRequirements(*it, v.patch && !itemIsOriginal(v, r))) ImGui::BulletText("%s", need.c_str());
        }
        const std::string note = itemAbout(*it);
        if (!note.empty()) ImGui::TextDisabled("%s", note.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// ---- the canvas -----------------------------------------------------------------------------------------------

void drawLayers(const Canvas &c, ImDrawList *dl) {
    StageView &v = const_cast<StageView &>(*c.v); // only framesDrawn is written
    dl->AddRectFilled(c.toScreen(0, 0), c.toScreen(static_cast<float>(v.mapW), static_cast<float>(v.mapH)), IM_COL32(18, 18, 22, 255));
    bool drew = false;
    for (int i = 0; i < LAYER_COUNT; i++) {
        const LayerTexture &l = v.layers[i];
        if (!l.visible || l.tiles.empty()) continue;
        ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(std::clamp(l.opacity, 0.0f, 1.0f) * 255));
        for (const LayerTexture::Tile &t : l.tiles) {
            dl->AddImage(static_cast<ImTextureID>(t.id), c.toScreen(static_cast<float>(t.x), static_cast<float>(t.y)),
                         c.toScreen(static_cast<float>(t.x + t.w), static_cast<float>(t.y + t.h)), ImVec2(0, 0), ImVec2(1, 1), tint);
        }
        drew = true;
    }
    dl->AddRect(c.toScreen(0, 0), c.toScreen(static_cast<float>(v.mapW), static_cast<float>(v.mapH)), IM_COL32(120, 120, 140, 255));
    if (drew && v.texturesUploaded) v.framesDrawn++;
}

void zoomAndPan(StageView &v, const Canvas &c, bool hovered, bool active) {
    ImGuiIO &io = ImGui::GetIO();
    if (hovered && io.MouseWheel != 0.0f) {
        ImVec2 anchor = c.toMap(io.MousePos); // the map pixel under the cursor stays under it
        v.autoFit = false;
        v.zoom = std::clamp(v.zoom * std::pow(1.15f, io.MouseWheel), kMinZoom, kMaxZoom);
        v.originX = io.MousePos.x - c.p0.x - anchor.x * v.zoom;
        v.originY = io.MousePos.y - c.p0.y - anchor.y * v.zoom;
    }
    const bool rightErases = activeTool() == Tool::Texture && !v.readOnly && !v.patch; // the texture tool's right-drag is its eraser: the middle button pans there
    if (active && (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || (ImGui::IsMouseDown(ImGuiMouseButton_Right) && !rightErases))) {
        v.autoFit = false;
        v.originX += io.MouseDelta.x;
        v.originY += io.MouseDelta.y;
    }
}

// The zoom and pan controls that float at the top right of the map: out, the percentage (a click goes back to 100 %), in, and Fit. A child window: the mouse over it never reaches the map.
void drawZoomControls(StageView &v, const Canvas &c) {
    const ImGuiStyle &st = ImGui::GetStyle();
    const float h = ImGui::GetFrameHeight(), pad = themeSpace(1), margin = themeSpace(2);
    char pct[16];
    std::snprintf(pct, sizeof pct, "%d%%", static_cast<int>(std::lround(v.zoom * 100)));
    const float pctW = std::max(ImGui::CalcTextSize("100%").x, ImGui::CalcTextSize(pct).x) + st.FramePadding.x * 2;
    const float fitW = ImGui::CalcTextSize(tr("Fit")).x + st.FramePadding.x * 2;
    const float w = h + pctW + h + fitW + pad * 2 + themeSpace(1) * 3;
    ImGui::SetCursorScreenPos(ImVec2(std::max(c.p0.x + margin, c.p0.x + c.size.x - w - margin), c.p0.y + margin));
    ImVec4 bg = themeSurface();
    bg.w = 0.94f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, 0.08f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, themeSpace(2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(themeSpace(1), 0));
    if (ImGui::BeginChild("##zoom", ImVec2(w, h + pad * 2), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings)) {
        auto zoomBy = [&](float factor) { // about the middle of the canvas
            const ImVec2 mid = c.toMap(ImVec2(c.p0.x + c.size.x * 0.5f, c.p0.y + c.size.y * 0.5f));
            v.autoFit = false;
            v.zoom = std::clamp(factor == 0.0f ? 1.0f : v.zoom * factor, kMinZoom, kMaxZoom);
            v.originX = c.size.x * 0.5f - mid.x * v.zoom;
            v.originY = c.size.y * 0.5f - mid.y * v.zoom;
        };
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        if (ImGui::Button("-##out", ImVec2(h, h))) zoomBy(1.0f / 1.25f);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Zoom out (mouse wheel)"));
        ImGui::SameLine();
        if (ImGui::Button((std::string(pct) + "##pct").c_str(), ImVec2(pctW, h))) zoomBy(0.0f);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Actual size (100%)"));
        ImGui::SameLine();
        if (ImGui::Button("+##in", ImVec2(h, h))) zoomBy(1.25f);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Zoom in (mouse wheel)"));
        ImGui::SameLine();
        if (ImGui::Button(trId("Fit"), ImVec2(fitW, h))) v.autoFit = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Fit the whole map in the view"));
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// One piece of the status bar: `text` in `colour`, then the cursor goes `width` pixels from where it started (so the pieces after it do not jump when the text changes).
void statusSegment(const std::string &text, float width, const ImVec4 &colour) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(at, ImVec2(at.x + width, at.y + ImGui::GetFrameHeight()), true);
    ImGui::TextColored(colour, "%s", text.c_str());
    ImGui::PopClipRect();
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::SetCursorScreenPos(ImVec2(at.x + width + ImGui::GetStyle().ItemSpacing.x * 2, at.y));
}

// The status bar under the map: the stage's key and size, the cell under the cursor and its floor, the zoom, whether it is an original or a patch, what the tool does (dim) and the problems.
void drawStatusBar(StageView &v, const Canvas &c, bool hovered) {
    const ImVec2 m = c.toMap(ImGui::GetIO().MousePos);
    const int px = static_cast<int>(std::floor(m.x)), py = static_cast<int>(std::floor(m.y));
    const float em = ImGui::GetFontSize(), right = c.p0.x + c.size.x;
    const ImVec4 muted = themeTextMuted();
    // The problems, pinned to the right end.
    std::string problems;
    ImVec4 problemsColour = themeOk();
    const char *problemsIcon = ICON_CHECK;
    if (!v.readOnly) {
        if (v.problems.n == 0) problems = tr("No problems");
        else {
            problems = trf("%d problems", v.problems.n);
            problemsColour = v.errors > 0 ? themeError() : themeWarn();
            problemsIcon = v.errors > 0 ? ICON_CIRCLE_ALERT : ICON_TRIANGLE_ALERT;
        }
    }
    const float problemsW = problems.empty() ? 0.0f : ImGui::CalcTextSize(problemsIcon).x + ImGui::CalcTextSize(problems.c_str()).x + ImGui::GetStyle().ItemSpacing.x * 2;
    const ImVec2 here = ImGui::GetCursorScreenPos();
    ImGui::AlignTextToFramePadding();
    ImGui::PushClipRect(here, ImVec2(right - (problemsW > 0 ? problemsW + em : 0.0f), here.y + ImGui::GetFrameHeight() + 4), true);
    statusSegment(v.mod + ":" + v.name, std::min(ImGui::CalcTextSize((v.mod + ":" + v.name).c_str()).x, em * 16.0f), themeText());
    { const std::string size = trf("%d x %d px", v.mapW, v.mapH); statusSegment(size, ImGui::CalcTextSize(size.c_str()).x, muted); }
    char zoom[16];
    std::snprintf(zoom, sizeof zoom, "%d%%", static_cast<int>(std::lround(v.zoom * 100)));
    statusSegment(zoom, ImGui::CalcTextSize("6400%").x, muted);
    // The cell under the cursor and its floor show only while the cursor is on the map: an empty field takes no room, so the tool's hint gets it.
    const bool inside = hovered && px >= 0 && py >= 0 && px < v.mapW && py < v.mapH;
    if (inside) {
        const std::string at = trf("x %d, y %d", px, py);
        statusSegment(at, ImGui::CalcTextSize("x 8888, y 8888").x, muted);
        const std::string floor = mapStatusFloorName(v, px, py);
        if (!floor.empty()) statusSegment(floor, std::min(ImGui::CalcTextSize(floor.c_str()).x, ImGui::CalcTextSize(trf("Mirrored ramp %d", 23).c_str()).x), themeText());
    }
    if (v.readOnly || v.patch) {
        uiBadge(v.readOnly ? tr("Original (read-only)") : trf("Patch of %s", v.name.c_str()).c_str(), v.readOnly ? themeInfo() : themeAccent());
        ImGui::SameLine();
    }
    { // the tool's hint, dim and cut with "..." where the problems start (never wrapped to a second line: the bar is one line)
        ImGuiWindow *window = ImGui::GetCurrentWindow();
        const float saved = window->ContentRegionRect.Max.x;
        window->ContentRegionRect.Max.x = std::min(saved, right - (problemsW > 0 ? problemsW + em : 0.0f));
        const char *hint = toolStatusHint(v);
        if (hint[0] != '\0' && window->ContentRegionRect.Max.x - ImGui::GetCursorScreenPos().x > em * 4) uiTextEllipsis(hint, &muted, hint);
        window->ContentRegionRect.Max.x = saved;
    }
    ImGui::PopClipRect();
    if (problemsW > 0) {
        ImGui::SetCursorScreenPos(ImVec2(right - problemsW, here.y));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(problemsColour, "%s %s", problemsIcon, problems.c_str());
    }
}

// What the active tool does with the mouse on the map. Each tool (tool_*.cpp) builds EditCommands and gives them to
// v.history.run, so a whole stroke or drag is one undo step.
void handleToolInput(StageView &v, const MapMouse &m) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) return; // the middle button pans
    switch (activeTool()) {
    case Tool::Select: selectToolInput(v, m); break;
    case Tool::FloorBrush:
        if (!v.layers[LAYER_FLOOR].locked) brushToolInput(v, m, LAYER_FLOOR); // the Scene tree's lock keeps the brush off a layer
        break;
    case Tool::AreaBrush:
        if (!v.layers[LAYER_AREAS].locked) brushToolInput(v, m, LAYER_AREAS);
        break;
    case Tool::Spawn: placeToolInput(v, m, ItemKind::Spawn); break;
    case Tool::Actor: placeToolInput(v, m, ItemKind::Actor); break;
    case Tool::HiddenSpot: placeToolInput(v, m, ItemKind::HiddenSpot); break;
    case Tool::Exit: exitToolInput(v, m); break;
    case Tool::Piece: piecesToolInput(v, m); break;
    case Tool::Texture: textureToolInput(v, m); break;
    default: break;
    }
}

// Right-click on the map (a click, not a pan): "Remove piece" for a placed piece and "Remove texture square" for painted picture, in every tool but the two brushes (their right-click
// picks a value: Shift+right-click opens the menu there) and the Texture tool (its right-drag erases). Each is one undoable edit, the same command the Inspector and Delete run.
void mapContextMenu(StageView &v, const MapMouse &m) {
    ImGuiIO &io = ImGui::GetIO();
    const Tool t = activeTool();
    const bool ownRight = t == Tool::FloorBrush || t == Tool::AreaBrush || t == Tool::Texture;
    static int menuX = 0, menuY = 0;
    if (m.hovered && !v.patch && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= 16.0f && (!ownRight || io.KeyShift)) {
        menuX = m.px();
        menuY = m.py();
        PixelRect blk;
        if (v.readOnly) ImGui::OpenPopup("##mapctx"); // an original stage: "Create a piece from here..."
        else if (!pieceRecordAt(v, menuX, menuY).empty() || textureSquareAt(v, menuX, menuY, &blk, nullptr)) ImGui::OpenPopup("##mapctx");
    }
    if (!ImGui::BeginPopup("##mapctx")) return;
    if (v.readOnly) {
        if (ImGui::MenuItem(trId("Create a piece from here..."))) {
            const int stage = coreStageOriginalNumber(&v.stage);
            const PRect start = pieceEditorRectAround(stage, menuX, menuY);
            std::string why;
            pieceEditorOpenStage(stage, &start, why);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Opens the picture of this stage with a rectangle around this point selected: change it to the exact pixels of the object and save it as a piece."));
        ImGui::EndPopup();
        return;
    }
    const std::string recId = pieceRecordAt(v, menuX, menuY);
    PixelRect blk;
    int tpart = -1;
    const bool square = textureSquareAt(v, menuX, menuY, &blk, &tpart);
    std::string why;
    if (!recId.empty()) {
        const std::vector<PieceRecord> recs = pieceRecords(v);
        const PieceRecord *r = pieceRecordFind(recs, recId);
        const std::string label = trf("Remove piece: %s", r != nullptr ? pieceRecordTitle(*r).c_str() : recId.c_str());
        if (ImGui::MenuItem(label.c_str())) {
            std::unique_ptr<EditCommand> cmd = makeRemovePieceCommand(v, recId, why);
            if (cmd != nullptr) v.history.run(v, std::move(cmd));
            v.pieceSelected = false;
        }
    }
    if (square && ImGui::MenuItem(trId("Remove texture square"))) {
        std::unique_ptr<EditCommand> cmd = makeTextureEraseRectsCommand(v, {blk}, why);
        if (cmd != nullptr) v.history.run(v, std::move(cmd));
    }
    if (!why.empty()) ImGui::TextDisabled("%s", why.c_str());
    ImGui::EndPopup();
}

void drawToolPreview(const StageView &v, ImDrawList *dl, const MapMouse &m) {
    switch (activeTool()) {
    case Tool::FloorBrush: brushToolDraw(v, dl, m, LAYER_FLOOR); break;
    case Tool::AreaBrush: brushToolDraw(v, dl, m, LAYER_AREAS); break;
    case Tool::Exit: exitToolDraw(v, dl, m); break;
    case Tool::Piece: piecesToolDraw(v, dl, m); break;
    case Tool::Texture: textureToolDraw(v, dl, m); break;
    default: break;
    }
}

} // namespace

std::string mapStatusFloorName(const StageView &v, int x, int y) {
    const int f = planeValue(v, LAYER_FLOOR, x, y);
    return f < 0 ? std::string() : toolFloorStatusName(f);
}

void mapViewForceHover(int mapX, int mapY) {
    gForceHover = true;
    gForceX = static_cast<float>(mapX);
    gForceY = static_cast<float>(mapY);
}

// The Map panel with no stage open: what to do next, in order.
static void drawMapEmptyState() {
    const float em = ImGui::GetFontSize();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float width = std::min(avail.x - em * 2, em * 26);
    if (width < em * 10) return;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail.x - width) * 0.5f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (avail.y - em * 13) * 0.4f));
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.4f);
    ImGui::PushStyleColor(ImGuiCol_Text, themeAccent());
    ImGui::TextUnformatted(ICON_FOLDER_OPEN);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    themePushTitle();
    ImGui::TextUnformatted(tr("Pick a stage to start"));
    themePopText();
    ImGui::Dummy(ImVec2(0, themeSpace(2)));
    const char *steps[] = {TR_NOOP("Open a stage under a mod on the left. To start from scratch, press New mod..."),
                           TR_NOOP("Edit its map: pick a tool in the toolbar over the map and click or drag on it."),
                           TR_NOOP("Press Test (F5) to play it in the game.")};
    for (int i = 0; i < 3; i++) {
        ImGui::TextColored(themeAccent(), "%d", i + 1);
        ImGui::SameLine(em * 1.6f);
        ImGui::TextWrapped("%s", tr(steps[i]));
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
}

void drawMapView(StageView *v) {
    if (!panelOpen(PANEL_MAP)) return;
    thumbsBeginFrame(); // the actors' sprites load a few a frame, like the pickers' pictures
    ImGui::Begin(trId(kMapWindow));
    drawToolGroupBar(); // Terrain | Elements | Characters & events | Story (modes.h): what the toolbar, the Scene tree and the Assets show
    if (v == nullptr) {
        drawMapEmptyState();
        ImGui::End();
        return;
    }
    const bool options = drawToolOptions(*v);
    const bool selection = itemOf(*v, v->selected) != nullptr;
    drawSelectionBar(*v);
    if (options || selection) ImGui::Separator();

    const float statusHeight = ImGui::GetFrameHeightWithSpacing();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    Canvas c;
    c.v = v;
    c.p0 = ImGui::GetCursorScreenPos();
    c.size = ImVec2(std::max(avail.x, 16.0f), std::max(avail.y - statusHeight, 16.0f));
    ImGui::InvisibleButton("map", c.size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
    bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    {
        const ImVec2 dropAt = c.toMap(ImGui::GetIO().MousePos);
        assetsMapDropTarget(*v, dropAt.x, dropAt.y); // a cell of the Assets browser dropped here places that asset (asset_grid.h)
    }

    if (v->autoFit) fitToWindow(*v, c.size); // follows the window (and the layout settling) until the user zooms or pans
    if (v->centrePending) { // a problem or a list asked for an item: bring it to the middle
        v->autoFit = false;
        v->originX = c.size.x * 0.5f - v->centreX * v->zoom;
        v->originY = c.size.y * 0.5f - v->centreY * v->zoom;
        v->centrePending = false;
    }
    zoomAndPan(*v, c, hovered, active);

    ItemRef hit = hovered ? hitTest(c, ImGui::GetIO().MousePos) : ItemRef();
    const bool forced = gForceHover && v->framesDrawn >= 2;
    if (forced) hit = hitTest(c, c.toScreen(gForceX, gForceY));
    MapMouse mouse;
    ImVec2 at = c.toMap(ImGui::GetIO().MousePos);
    mouse.hovered = hovered;
    mouse.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    mouse.mx = at.x;
    mouse.my = at.y;
    mouse.hit = hit;
    mouse.origin = c.toScreen(0, 0);
    mouse.zoom = v->zoom;
    mouse.itemId = ImGui::GetItemID();
    handleToolInput(*v, mouse); // before drawing: a drag shows where the item is now
    mapContextMenu(*v, mouse);

    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(c.p0, ImVec2(c.p0.x + c.size.x, c.p0.y + c.size.y), true);
    drawLayers(c, dl);
    drawOverlays(c, dl, hit);
    drawSelectedPiece(c, dl);
    drawToolPreview(*v, dl, mouse);
    dl->PopClipRect();

    if (forced && hit.kind != ItemKind::None) {
        ImVec2 at = c.toScreen(gForceX, gForceY);
        ImGui::SetNextWindowPos(ImVec2(at.x + 16.0f, 40.0f));
        tooltipFor(*v, hit);
    } else if (hovered && hit.kind != ItemKind::None && !ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        tooltipFor(*v, hit);
    }
    drawDeleteConfirm(*v);
    // The floating controls go last, over the map. Each is a child window: the mouse over it is the child's, so a click or a wheel turn on it never paints, picks or pans the map.
    const ImVec2 after = ImGui::GetCursorScreenPos();
    drawToolbar(ImVec2(c.p0.x + themeSpace(2), c.p0.y + themeSpace(2)), c.size.y - themeSpace(2) * 2);
    drawZoomControls(*v, c);
    ImGui::SetCursorScreenPos(after);
    drawStatusBar(*v, c, hovered);
    ImGui::End();
}
