// The Exit tool: see tool_input.h.
#include <algorithm>
#include <cstdlib>

#include "edit_commands.h"
#include "places.h"
#include "tool_input.h"
#include "tools.h"

namespace {

struct Drag {
    bool active = false;
    int x0 = 0, y0 = 0;
} gDrag;

struct Box {
    int x, y, w, h;
};

Box boxBetween(int ax, int ay, int bx, int by) { return {std::min(ax, bx), std::min(ay, by), std::abs(bx - ax), std::abs(by - ay)}; }

} // namespace

// The Place tool: the rectangle becomes a slot of the chosen kind (places.h). An exit has no target stage yet, and validation says so until the
// Inspector gives it one; a dig hole, a port and a fishing spot come with the destination and the requirement the originals use.
void exitToolInput(StageView &v, const MapMouse &m) {
    if (!gDrag.active) {
        if (!m.hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
        gDrag.active = true;
        gDrag.x0 = m.px();
        gDrag.y0 = m.py();
        return;
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
    gDrag.active = false;
    Box b = boxBetween(gDrag.x0, gDrag.y0, m.px(), m.py());
    if (b.w < 1 || b.h < 1) return; // a click without a rectangle makes nothing
    std::unique_ptr<EditCommand> cmd = makePlaceCommand(v, toolState().placeKind, b.x, b.y, b.w, b.h);
    if (cmd != nullptr) v.history.run(v, std::move(cmd));
}

void exitToolDraw(const StageView &, ImDrawList *dl, const MapMouse &m) {
    if (!gDrag.active) return;
    Box b = boxBetween(gDrag.x0, gDrag.y0, m.px(), m.py());
    dl->AddRect(m.toScreen(static_cast<float>(b.x), static_cast<float>(b.y)), m.toScreen(static_cast<float>(b.x + b.w), static_cast<float>(b.y + b.h)),
                placeInfo(toolState().placeKind).colour, 0.0f, 0, 2.0f);
}
