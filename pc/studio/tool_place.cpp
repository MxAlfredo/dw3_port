// The Spawn and Actor tools: see tool_input.h.
#include "asset_grid.h"
#include "edit_commands.h"
#include "tool_input.h"

void placeToolInput(StageView &v, const MapMouse &m, ItemKind kind) {
    if (!m.hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
    // an actor takes the look the Assets browser armed (a click on a character there); every other item and a plain Actor tool place the tool's default
    std::unique_ptr<EditCommand> cmd = kind == ItemKind::Actor ? makePlaceActorCommand(v, m.px(), m.py(), assetArmedLook()) : makePlaceItemCommand(v, kind, m.px(), m.py());
    if (cmd != nullptr) v.history.run(v, std::move(cmd));
}
