// The windows of the connections between stages; see connections.h.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "connections.h"
#include "edit_commands.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "inspector.h"
#include "stage_browser.h"
#include "theme.h"
#include "ui_widgets.h"

namespace {

// The eight facings of the game, by the number the stage file holds (the names of the Inspector's dir combo).
const char *const kDirWords[8] = {TR_NOOP("down"), TR_NOOP("down-left"), TR_NOOP("left"), TR_NOOP("up-left"), TR_NOOP("up"), TR_NOOP("up-right"), TR_NOOP("right"), TR_NOOP("down-right")};
const int kDirVec[8][2] = {{0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}};

// ---- the picker of the arrival ----

struct Picker {
    bool want = false, open = false;
    ItemRef slot;
    std::string mod, name, error;
    std::unique_ptr<StageView> target; // the target stage as a second, read-only view: only its pictures are drawn
    int x = 0, y = 0, dir = 0;
    bool fitted = false;
    float zoom = 1.0f, ox = 0.0f, oy = 0.0f;
} gPick;

std::unique_ptr<StageView> loadTarget(const std::string &mod, const std::string &name, std::string &err) {
    if (mod == kOriginalMod) return openOriginalStageView(name, originalStageFolder(name), err);
    if (isOriginalStageName(name.c_str())) return openPatchStageView(mod, name, stageFolder(mod, name), err);
    return openStageView(mod, name, stageFolder(mod, name), err);
}

void startPicker(const StageView &v, const CoreItem &slot) {
    gPick = Picker();
    gPick.want = true;
    gPick.slot = v.selected;
    gPick.x = slot.x;
    gPick.y = slot.y;
    gPick.dir = std::clamp(slot.dir, 0, 7);
    std::string mod, name;
    if (!connectionResolve(connectionTargetText(slot), mod, name)) {
        gPick.error = tr("Choose the stage it leads to first.");
        return;
    }
    gPick.mod = mod;
    gPick.name = name;
    gPick.target = loadTarget(mod, name, gPick.error);
    if (gPick.target != nullptr) uploadStageTextures(*gPick.target);
}

ImVec2 toScreen(ImVec2 p0, float mx, float my) { return ImVec2(p0.x + gPick.ox + mx * gPick.zoom, p0.y + gPick.oy + my * gPick.zoom); }

void drawTargetLayers(ImDrawList *dl, ImVec2 p0) {
    const StageView &t = *gPick.target;
    dl->AddRectFilled(toScreen(p0, 0, 0), toScreen(p0, static_cast<float>(t.mapW), static_cast<float>(t.mapH)), IM_COL32(18, 18, 22, 255));
    for (int i = 0; i < LAYER_COUNT; i++) {
        const LayerTexture &l = t.layers[i];
        if (i == LAYER_AREAS || i == LAYER_TRIGGERS || !l.visible || l.tiles.empty()) continue; // the picture and the floor: what the player sees
        for (const LayerTexture::Tile &tile : l.tiles)
            dl->AddImage(static_cast<ImTextureID>(tile.id), toScreen(p0, static_cast<float>(tile.x), static_cast<float>(tile.y)),
                         toScreen(p0, static_cast<float>(tile.x + tile.w), static_cast<float>(tile.y + tile.h)), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, i == LAYER_FLOOR ? 90 : 255));
    }
    dl->AddRect(toScreen(p0, 0, 0), toScreen(p0, static_cast<float>(t.mapW), static_cast<float>(t.mapH)), IM_COL32(120, 120, 140, 255));
}

void drawArrivalMark(ImDrawList *dl, ImVec2 p0, int x, int y, int dir, ImU32 colour, float radius) {
    const ImVec2 c = toScreen(p0, static_cast<float>(x), static_cast<float>(y));
    const float len = radius * 2.4f;
    const float unit = len / std::sqrt(static_cast<float>(kDirVec[dir][0] * kDirVec[dir][0] + kDirVec[dir][1] * kDirVec[dir][1]));
    const ImVec2 tip(c.x + kDirVec[dir][0] * unit, c.y + kDirVec[dir][1] * unit);
    dl->AddLine(c, tip, colour, 2.5f);
    dl->AddCircleFilled(tip, radius * 0.35f, colour);
    uiIconChip(dl, c, ICON_MAP_PIN, colour, radius);
}

void drawPicker(StageView *view) {
    if (gPick.want) {
        ImGui::OpenPopup("##arrivalpick");
        gPick.want = false;
        gPick.open = true;
    }
    if (!gPick.open) return;
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(fs * 70, vp->WorkSize.x * 0.92f), std::min(fs * 46, vp->WorkSize.y * 0.9f)), ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("##arrivalpick", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        gPick.open = false;
        return;
    }
    ImGui::TextUnformatted(ICON_MAP_PIN);
    ImGui::SameLine();
    ImGui::TextUnformatted(trf("Pick the arrival in %s", gPick.mod == kOriginalMod ? gPick.name.c_str() : (gPick.mod + ":" + gPick.name).c_str()).c_str());
    ImGui::SameLine();
    uiHelpMarker(tr("Click the map where the player appears. The wheel zooms and the middle or right button drags the map."));
    if (gPick.target == nullptr) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(themeWarn(), "%s", gPick.error.empty() ? tr("The target stage could not be shown.") : gPick.error.c_str());
        ImGui::PopTextWrapPos();
    } else {
        const StageView &t = *gPick.target;
        const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0f;
        ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 size(std::max(avail.x, 16.0f), std::max(avail.y - footer, 16.0f));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##arrivalmap", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
        const bool hovered = ImGui::IsItemHovered();
        ImGuiIO &io = ImGui::GetIO();
        if (!gPick.fitted && t.mapW > 0 && t.mapH > 0) {
            gPick.zoom = std::clamp(std::min(size.x / t.mapW, size.y / t.mapH) * 0.96f, 0.05f, 64.0f);
            gPick.ox = (size.x - t.mapW * gPick.zoom) * 0.5f;
            gPick.oy = (size.y - t.mapH * gPick.zoom) * 0.5f;
            gPick.fitted = true;
        }
        if (hovered && io.MouseWheel != 0.0f) { // the map pixel under the cursor stays under it
            const float mx = (io.MousePos.x - p0.x - gPick.ox) / gPick.zoom, my = (io.MousePos.y - p0.y - gPick.oy) / gPick.zoom;
            gPick.zoom = std::clamp(gPick.zoom * std::pow(1.15f, io.MouseWheel), 0.05f, 64.0f);
            gPick.ox = io.MousePos.x - p0.x - mx * gPick.zoom;
            gPick.oy = io.MousePos.y - p0.y - my * gPick.zoom;
        }
        if (ImGui::IsItemActive() && (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
            gPick.ox += io.MouseDelta.x;
            gPick.oy += io.MouseDelta.y;
        }
        const int mapX = static_cast<int>(std::floor((io.MousePos.x - p0.x - gPick.ox) / gPick.zoom)), mapY = static_cast<int>(std::floor((io.MousePos.y - p0.y - gPick.oy) / gPick.zoom));
        const bool inside = hovered && mapX >= 0 && mapY >= 0 && mapX < t.mapW && mapY < t.mapH;
        if (inside && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            gPick.x = std::clamp(mapX, 0, 8191);
            gPick.y = std::clamp(mapY, 0, 8191);
        }
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
        drawTargetLayers(dl, p0);
        drawArrivalMark(dl, p0, gPick.x, gPick.y, gPick.dir, themeU32(themeFamilyColour(ColourFamily::Movement)), fs * 0.8f);
        dl->PopClipRect();
        if (inside) ImGui::SetTooltip("%d, %d", mapX, mapY);
    }
    ImGui::Text("%s  %d, %d", tr("target x / y"), gPick.x, gPick.y);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(fs * 9);
    if (ImGui::BeginCombo("##arrivaldir", tr(kDirWords[gPick.dir]))) {
        for (int d = 0; d < 8; d++)
            if (ImGui::Selectable(tr(kDirWords[d]), d == gPick.dir)) gPick.dir = d;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    uiHelpMarker(tr("The way the player faces when they arrive."));
    ImGui::SameLine();
    ImGui::BeginDisabled(gPick.target == nullptr);
    if (ImGui::Button(trId("Use this arrival")) && view != nullptr) {
        std::unique_ptr<EditCommand> cmd = makePickArrivalCommand(*view, gPick.slot, gPick.x, gPick.y, gPick.dir);
        if (cmd != nullptr) view->history.run(*view, std::move(cmd));
        gPick.open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(trId("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        gPick.open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    if (!gPick.open) gPick.target.reset();
}

// ---- the markers and the list of ways in ----

bool gShowArrivals = true;
int gHighlight = -1; // the way in the list last clicked

std::string wayWords(const WayIn &w) {
    const PlaceInfo info = placeInfo(w.kind);
    return trf("%s, %s", w.fromTitle.c_str(), info.label);
}

} // namespace

void connectionsDrawTargetRows(StageView &v, const CoreItem &slot) {
    std::string mod, name;
    const bool resolved = connectionResolve(connectionTargetText(slot), mod, name) && connectionStageExists(mod, name);
    const bool locked = v.readOnly || itemLocked(v, v.selected);
    uiGridRow("");
    ImGui::BeginDisabled(!resolved || locked);
    if (ImGui::Button(trId("Pick on the target map..."))) startPicker(v, slot);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !resolved ? tr("Choose the stage it leads to first.") : locked ? tr("This exit belongs to the game and cannot be changed.") : tr("Shows the target stage: click where the player appears and choose the way they face."));
    uiGridRow("");
    ImGui::BeginDisabled(!resolved);
    if (ImGui::Button(trId("Open the target stage"))) {
        connectionsRequestOpen(mod, name, slot.x, slot.y, nullptr);
        inspectorRequestOpenStage(mod, name, "");
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", resolved ? tr("Opens the target stage with the arrival point in the middle of the map.") : tr("The target stage was not found."));

    WayBack back;
    std::string why;
    const bool canBack = wayBackSpec(v, v.selected, back, why);
    std::string backMod, backName;
    if (canBack) wayBackTarget(v, v.selected, backMod, backName, why);
    uiGridRow("");
    ImGui::BeginDisabled(!canBack);
    if (ImGui::Button(trId("Make the way back"))) {
        connectionsRequestOpen(backMod, backName, back.centreX, back.centreY, &back);
        inspectorRequestOpenStage(backMod, backName, "");
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", canBack ? tr("Adds an exit to the target stage, at the arrival point, that leads back here. The target opens with the new exit; save it to keep it.") : why.c_str());
}

void connectionsDrawModals(StageView *view) { drawPicker(view); }

void connectionsFree() { gPick = Picker(); }

void connectionsDrawNotice(StageView &v) {
    const std::string note = connectionsNotice(v);
    if (note.empty()) return;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(themeWarn(), "%s", note.c_str());
    ImGui::PopTextWrapPos();
}

void connectionsDrawWaysIn(StageView &v) {
    if (!uiSection(trId("Ways in"), true)) return;
    const std::string key = connectionKeyOf(v);
    const bool original = key.find_first_not_of("0123456789") == std::string::npos;
    if (original && connectionExitsRewritten(std::atoi(key.c_str())))
        uiHintLine(tr("The exits of this stage depend on the port the player came from (the game's code sets them), so they are not listed."));
    const StageBrowser *browser = connectionsBrowser();
    const std::vector<WayIn> &ways = waysInto(key, browser);
    if (ways.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", tr("No exit of the game or of the enabled mods arrives at this stage."));
        ImGui::PopStyleColor();
        return;
    }
    ImGui::Checkbox(trId("Show the arrivals on the map"), &gShowArrivals);
    const int shown = std::min(static_cast<int>(ways.size()), 80);
    for (int i = 0; i < shown; i++) {
        const WayIn &w = ways[static_cast<size_t>(i)];
        const std::string detail = trf("arrives at %d, %d facing %s", w.x, w.y, tr(kDirWords[std::clamp(w.dir, 0, 7)]));
        const std::string tip = (w.slotId.empty() ? std::string() : w.slotId + "\n") + detail;
        const ImVec4 colour = themeFamilyColour(ColourFamily::Movement);
        if (uiTwoLineRow((std::string("##wayin") + std::to_string(i)).c_str(), ICON_MAP_PIN, &colour, wayWords(w), detail, gHighlight == i, tip)) {
            gHighlight = i;
            v.autoFit = false;
            v.centrePending = true;
            v.centreX = static_cast<float>(w.x);
            v.centreY = static_cast<float>(w.y);
        }
    }
    if (static_cast<int>(ways.size()) > shown) ImGui::TextDisabled("%s", trf("(+%d more)", static_cast<int>(ways.size()) - shown).c_str());
}

void connectionsDrawArrivals(const StageView &v, ImDrawList *dl, ImVec2 origin, float zoom) {
    if (!gShowArrivals || connectionsBrowser() == nullptr) return;
    const std::vector<WayIn> &ways = waysInto(connectionKeyOf(v), connectionsBrowser());
    const float r = ImGui::GetFontSize() * 0.55f;
    const ImU32 colour = themeU32(themeFamilyColour(ColourFamily::Movement), 0.9f);
    for (size_t i = 0; i < ways.size(); i++) {
        const WayIn &w = ways[i];
        const ImVec2 c(origin.x + w.x * zoom, origin.y + w.y * zoom);
        uiIconChip(dl, c, ICON_MAP_PIN, colour, r, static_cast<int>(i) == gHighlight);
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r)))
            ImGui::SetTooltip("%s", trf("A way in: %s", wayWords(w).c_str()).c_str());
    }
}
