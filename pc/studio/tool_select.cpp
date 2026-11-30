// Select / Move: see tool_input.h.
#include <cstring>
#include <string>

#include "edit_commands.h"
#include "i18n.h"
#include "pieces.h"
#include "imgui_internal.h" // SetKeyOwner: the canvas owns the arrow keys
#include "tool_input.h"

namespace {

// Items with a place the user can drag: spawns, actors and events by x, y; a slot by its area; battles are the areas plane.
bool movable(ItemKind kind, const CoreItem &it) {
    if (kind == ItemKind::Slot) return it.hasArea;
    return kind != ItemKind::Battle && it.hasX && it.hasY;
}

void getPos(ItemKind kind, const CoreItem &it, int *x, int *y) {
    if (kind == ItemKind::Slot) {
        *x = it.area.x;
        *y = it.area.y;
    } else {
        *x = it.x;
        *y = it.y;
    }
}

void setPos(ItemKind kind, CoreItem &it, int x, int y) {
    if (kind == ItemKind::Slot) {
        it.area.x = x;
        it.area.y = y;
    } else {
        it.x = x;
        it.y = y;
    }
}

// Runs the command that puts the item at (x, y).
void commitMove(StageView &v, ItemRef ref, int x, int y) {
    const CoreItem *it = itemOf(v, ref);
    if (it == nullptr) return;
    std::unique_ptr<EditCommand> cmd;
    if (ref.kind == ItemKind::Slot) cmd = makeMoveAreaCommand(v, ref, x, y);
    else cmd = makeMoveItemCommand(v, ref, x, y);
    if (cmd != nullptr) v.history.run(v, std::move(cmd));
}

// A drag in progress: the item follows the cursor live, and at the release it goes back to where it was and ONE
// command moves it, so one undo takes the whole drag back.
struct Drag {
    bool active = false, moving = false;
    ItemRef ref;
    ImVec2 pressScreen;
    float pressMx = 0, pressMy = 0;
    int startX = 0, startY = 0, curX = 0, curY = 0;
} gDrag;

ItemRef gPendingDelete; // the item that waits for the answer of the question

// A drag of the picked piece: the outline follows the cursor (v.pieceDragDX/DY) and the release is ONE command that moves everything the piece generated.
struct PieceDrag {
    bool active = false, moving = false;
    ImVec2 pressScreen;
    float pressMx = 0, pressMy = 0;
} gPieceDrag;

// A drag of the picked piece's resize handle (W15d): the outline grows or shrinks by whole segments (v.pieceStretchPreview) and the release is ONE command that rebuilds the piece.
struct StretchDrag {
    bool active = false;
    int n0 = 1, sx = 0, sy = 0;
    float pressMx = 0, pressMy = 0;
} gStretchDrag;

// True when some other item's JSON members mention the id.
bool referencedElsewhere(const StageView &v, ItemRef ref) {
    const CoreItem *self = itemOf(v, ref);
    if (self == nullptr || self->id == nullptr) return false;
    std::string quoted = std::string("\"") + self->id + "\"";
    const ItemKind kinds[] = {ItemKind::Spawn, ItemKind::Slot, ItemKind::Actor, ItemKind::Event, ItemKind::Battle, ItemKind::Object};
    for (ItemKind k : kinds) {
        for (int i = 0; i < itemCount(v, k); i++) {
            if (k == ref.kind && i == ref.index) continue;
            ExtJsonBuf buf = {};
            extJsonPutValue(&buf, &itemOf(v, ItemRef{k, i})->rest, 0);
            bool found = buf.data != nullptr && std::strstr(buf.data, quoted.c_str()) != nullptr;
            extJsonBufFree(&buf);
            if (found) return true;
        }
    }
    return false;
}

void deleteItem(StageView &v, ItemRef ref) {
    std::unique_ptr<EditCommand> cmd = makeDeleteItemCommand(v, ref);
    if (cmd != nullptr) v.history.run(v, std::move(cmd));
}

void handleKeys(StageView &v, const MapMouse &m) {
    ImGuiIO &io = ImGui::GetIO();
    // The canvas owns the arrows while the Map window has the keyboard, so the widgets' own navigation leaves them alone.
    const ImGuiKey arrows[] = {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow};
    for (ImGuiKey k : arrows) ImGui::SetKeyOwner(k, m.focused ? m.itemId : ImGuiKeyOwner_NoOwner);
    if (!m.focused || io.WantTextInput || gDrag.active) return;
    if (v.pieceSelected) { // a placed piece is picked (pieceSelectAt): Delete removes it and the arrows move it, each as one edit
        if (v.readOnly || v.patch) return;
        std::string why;
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            pieceRemoveSelected(v, why);
            return;
        }
        const int pstep = io.KeyShift ? 8 : 1;
        int pdx = 0, pdy = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, ImGuiInputFlags_Repeat, m.itemId)) pdx = -pstep;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, ImGuiInputFlags_Repeat, m.itemId)) pdx = pstep;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, m.itemId)) pdy = -pstep;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, m.itemId)) pdy = pstep;
        if (pdx != 0 || pdy != 0) pieceMoveSelected(v, pdx, pdy, why);
        return;
    }
    ItemRef sel = v.selected;
    const CoreItem *it = itemOf(v, sel);
    if (it == nullptr || itemLocked(v, sel)) return; // an original stage, or an original item a patch cannot change, is only looked at
    int step = io.KeyShift ? 8 : 1, dx = 0, dy = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, ImGuiInputFlags_Repeat, m.itemId)) dx = -step;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, ImGuiInputFlags_Repeat, m.itemId)) dx = step;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, ImGuiInputFlags_Repeat, m.itemId)) dy = -step;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_Repeat, m.itemId)) dy = step;
    if ((dx != 0 || dy != 0) && movable(sel.kind, *it)) {
        int x, y;
        getPos(sel.kind, *it, &x, &y);
        commitMove(v, sel, x + dx, y + dy);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) requestDeleteItem(v, sel);
}

} // namespace

void requestDeleteItem(StageView &v, ItemRef ref) {
    if (itemOf(v, ref) == nullptr || !itemDeletable(v, ref)) return;
    if (referencedElsewhere(v, ref)) gPendingDelete = ref;
    else deleteItem(v, ref);
}

void selectToolInput(StageView &v, const MapMouse &m) {
    handleKeys(v, m);
    ImGuiIO &io = ImGui::GetIO();
    if (gStretchDrag.active) { // the picked piece's handle: whole segments along the step
        PieceRecord rec;
        if (!v.pieceSelected || v.readOnly || v.patch || pieceSelection(v, &rec) < 0) {
            gStretchDrag.active = false;
            v.pieceStretchPreview = 0;
            return;
        }
        const long long d2 = static_cast<long long>(gStretchDrag.sx) * gStretchDrag.sx + static_cast<long long>(gStretchDrag.sy) * gStretchDrag.sy;
        const double dot = (m.mx - gStretchDrag.pressMx) * gStretchDrag.sx + (m.my - gStretchDrag.pressMy) * gStretchDrag.sy;
        v.pieceStretchPreview = std::max(1, std::min(pieceStretchMax(), gStretchDrag.n0 + static_cast<int>(std::lround(dot / static_cast<double>(d2)))));
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
        const int n = v.pieceStretchPreview;
        gStretchDrag.active = false;
        v.pieceStretchPreview = 0;
        std::string why;
        if (n != gStretchDrag.n0) pieceStretchSelected(v, n, why);
        return;
    }
    if (gPieceDrag.active) { // the picked piece follows the cursor; the release moves it as one edit
        if (!v.pieceSelected || v.readOnly || v.patch) {
            gPieceDrag.active = false;
            v.pieceDragDX = v.pieceDragDY = 0;
            return;
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (std::hypot(io.MousePos.x - gPieceDrag.pressScreen.x, io.MousePos.y - gPieceDrag.pressScreen.y) >= 3.0f) gPieceDrag.moving = true;
            if (gPieceDrag.moving) {
                v.pieceDragDX = static_cast<int>(std::lround(m.mx - gPieceDrag.pressMx));
                v.pieceDragDY = static_cast<int>(std::lround(m.my - gPieceDrag.pressMy));
            }
            return;
        }
        gPieceDrag.active = false;
        const int dx = v.pieceDragDX, dy = v.pieceDragDY;
        v.pieceDragDX = v.pieceDragDY = 0;
        std::string why;
        if (gPieceDrag.moving && (dx != 0 || dy != 0)) pieceMoveSelected(v, dx, dy, why);
        return;
    }
    if (!gDrag.active) {
        if (!m.hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
        PieceRecord picked;
        int hx = 0, hy = 0, hsx = 0, hsy = 0;
        if (v.pieceSelected && !v.readOnly && !v.patch && pieceSelection(v, &picked) >= 0 && pieceStretchHandle(v, picked, &hx, &hy, &hsx, &hsy) &&
            std::hypot(m.mx - hx, m.my - hy) * v.zoom <= 10.0f) { // the resize handle of the picked piece
            gStretchDrag.active = true;
            gStretchDrag.n0 = picked.stretch;
            gStretchDrag.sx = hsx;
            gStretchDrag.sy = hsy;
            gStretchDrag.pressMx = m.mx;
            gStretchDrag.pressMy = m.my;
            v.pieceStretchPreview = picked.stretch;
            return;
        }
        v.selected = m.hit; // a click on empty ground clears the selection
        v.pieceSelected = false;
        if (pieceSelectAt(v, m.px(), m.py(), m.hit)) { // a placed piece (or an item it generated): picked as the piece, and dragged from here
            if (!v.readOnly && !v.patch) {
                gPieceDrag.active = true;
                gPieceDrag.moving = false;
                gPieceDrag.pressScreen = io.MousePos;
                gPieceDrag.pressMx = m.mx;
                gPieceDrag.pressMy = m.my;
                v.pieceDragDX = v.pieceDragDY = 0;
            }
            return;
        }
        const CoreItem *it = itemOf(v, m.hit);
        if (it == nullptr || itemLocked(v, m.hit) || !movable(m.hit.kind, *it)) return;
        gDrag.active = true;
        gDrag.moving = false;
        gDrag.ref = m.hit;
        gDrag.pressScreen = io.MousePos;
        gDrag.pressMx = m.mx;
        gDrag.pressMy = m.my;
        getPos(m.hit.kind, *it, &gDrag.startX, &gDrag.startY);
        gDrag.curX = gDrag.startX;
        gDrag.curY = gDrag.startY;
        return;
    }
    CoreItem *it = itemOfMutable(v, gDrag.ref);
    if (it == nullptr) {
        gDrag.active = false;
        return;
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        float moved = std::hypot(io.MousePos.x - gDrag.pressScreen.x, io.MousePos.y - gDrag.pressScreen.y);
        if (moved >= 3.0f) gDrag.moving = true; // a plain click does not move anything
        if (gDrag.moving) {
            gDrag.curX = gDrag.startX + static_cast<int>(std::lround(m.mx - gDrag.pressMx));
            gDrag.curY = gDrag.startY + static_cast<int>(std::lround(m.my - gDrag.pressMy));
            setPos(gDrag.ref.kind, *it, gDrag.curX, gDrag.curY);
        }
        return;
    }
    gDrag.active = false;
    if (!gDrag.moving || (gDrag.curX == gDrag.startX && gDrag.curY == gDrag.startY)) {
        setPos(gDrag.ref.kind, *it, gDrag.startX, gDrag.startY);
        return;
    }
    setPos(gDrag.ref.kind, *it, gDrag.startX, gDrag.startY); // the command records the starting place, then moves
    commitMove(v, gDrag.ref, gDrag.curX, gDrag.curY);
}

void drawDeleteConfirm(StageView &v) {
    if (gPendingDelete.kind != ItemKind::None) {
        if (!ImGui::IsPopupOpen(trId("Delete item?"))) ImGui::OpenPopup(trId("Delete item?"));
        if (itemOf(v, gPendingDelete) == nullptr) gPendingDelete = ItemRef();
    }
    if (!ImGui::BeginPopupModal(trId("Delete item?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (gPendingDelete.kind == ItemKind::None) {
        ImGui::CloseCurrentPopup();
    } else {
        ImGui::Text(tr("Other items mention the id of %s."), itemTitle(v, gPendingDelete).c_str());
        ImGui::TextUnformatted(tr("Deleting it leaves those references pointing at nothing."));
        if (ImGui::Button(trId("Delete"))) {
            deleteItem(v, gPendingDelete);
            gPendingDelete = ItemRef();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            gPendingDelete = ItemRef();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}
