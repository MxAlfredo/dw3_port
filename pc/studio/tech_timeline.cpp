// The script timeline; see tech_timeline.h.
#include "tech_timeline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "i18n.h"
#include "imgui.h"
#include "theme.h"
#include "ui_widgets.h"

namespace {

struct View {
    float ppt = 0;       // pixels a tick takes; 0 until the first draw fits the script to the width
    int dragRow = -1;
    int dragFrom = 0, dragTo = 0;
    bool dragging = false;
};
View V;

const char *laneName(int lane) {
    switch (lane) {
    case LANE_BODY: return tr("Body");
    case LANE_EFFECTS: return tr("Sprite effects");
    case LANE_MODELS: return tr("Effect models");
    case LANE_CAMERA: return tr("Camera");
    case LANE_SOUND: return tr("Sound");
    default: return tr("Hits");
    }
}

ImU32 laneColour(int lane) {
    static const ImU32 c[LANE_COUNT] = {IM_COL32(110, 170, 240, 255), IM_COL32(240, 190, 90, 255), IM_COL32(150, 220, 140, 255), IM_COL32(200, 130, 230, 255), IM_COL32(120, 215, 215, 255), IM_COL32(235, 110, 110, 255)};
    return c[lane];
}

bool nameIs(const char *n, const char *const *list) {
    for (; *list != nullptr; list++)
        if (std::strcmp(n, *list) == 0) return true;
    return false;
}

} // namespace

int timelineLaneOf(const ScriptCmdDef *d) {
    static const char *const body[] = {"motion", "show", "hide", "move", "turn", "jump", "add", "home", "away", "remove", nullptr};
    static const char *const camera[] = {"camera", "camera_own", "fade_out", "fade_in", nullptr};
    const char *n = d->name;
    if (nameIs(n, body)) return LANE_BODY;
    if (std::strcmp(n, "effect") == 0) return LANE_EFFECTS;
    if (std::strcmp(n, "effect_model") == 0) return LANE_MODELS;
    if (nameIs(n, camera)) return LANE_CAMERA;
    if (std::strcmp(n, "sound") == 0) return LANE_SOUND;
    if (std::strcmp(n, "hits") == 0) return LANE_HITS;
    return -1;
}

const char *timelineLaneDefault(int lane) {
    static const char *const names[LANE_COUNT] = {"motion", "effect", "effect_model", "camera", "sound", "hits"};
    return lane >= 0 && lane < LANE_COUNT ? names[lane] : "wait";
}

TimelineOut drawScriptTimeline(const TimelineIn &in, float height) {
    TimelineOut out;
    if (in.doc == nullptr || in.decoded == nullptr || !in.decoded->ok || in.decoded->cmds.size() != in.doc->rows().size()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("The timeline needs a script that decodes: fix the rows marked in red."));
        return out;
    }
    const float em = ImGui::GetFontSize();
    const float labelW = em * 8.5f, rulerH = em * 1.5f, laneH = em * 1.7f;
    const int total = std::max(1, in.decoded->total);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (V.ppt <= 0) V.ppt = std::max(0.5f, (avail.x - labelW - em * 3) / static_cast<float>(total + 30));
    const float contentW = static_cast<float>(total + 30) * V.ppt;

    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild("##tlabels", ImVec2(labelW, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        for (int l = 0; l < LANE_COUNT; l++) {
            const float y = p0.y + rulerH + laneH * static_cast<float>(l);
            dl->AddRectFilled(ImVec2(p0.x, y + 2), ImVec2(p0.x + 4, y + laneH - 2), laneColour(l));
            dl->AddText(ImVec2(p0.x + 9, y + (laneH - em) * 0.5f), ImGui::GetColorU32(themeTextMuted()), laneName(l));
        }
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 0);
    ImGui::BeginChild("##tcanvas", ImVec2(0, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float lanesH = laneH * LANE_COUNT;
        ImGui::InvisibleButton("##tl", ImVec2(contentW, rulerH + lanesH), ImGuiButtonFlags_MouseButtonLeft);
        const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        if (hovered && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0) {
            V.ppt = std::max(0.25f, std::min(20.f, V.ppt * (ImGui::GetIO().MouseWheel > 0 ? 1.15f : 1.f / 1.15f)));
        }
        auto xOf = [&](int tick) { return p0.x + static_cast<float>(tick) * V.ppt; };
        auto tickAt = [&](float x) { return std::max(0, std::min(total, static_cast<int>(std::lround((x - p0.x) / V.ppt)))); };
        // lanes and ruler
        for (int l = 0; l < LANE_COUNT; l++) {
            const float y = p0.y + rulerH + laneH * static_cast<float>(l);
            if (l % 2 == 0) dl->AddRectFilled(ImVec2(p0.x, y), ImVec2(p0.x + contentW, y + laneH), IM_COL32(255, 255, 255, 10));
        }
        static const int steps[] = {1, 2, 5, 10, 20, 30, 60, 120, 300, 600};
        int step = 600;
        for (int s : steps)
            if (static_cast<float>(s) * V.ppt >= em * 4.8f) {
                step = s;
                break;
            }
        char label[24];
        for (int t = 0; t <= total + 30; t += step) {
            const float x = xOf(t);
            const bool sec = t % 60 == 0;
            dl->AddLine(ImVec2(x, p0.y + (sec ? 0 : rulerH * 0.45f)), ImVec2(x, p0.y + rulerH + lanesH), sec ? IM_COL32(255, 255, 255, 40) : IM_COL32(255, 255, 255, 14));
            std::snprintf(label, sizeof label, sec && t > 0 ? "%d (%d s)" : "%d", t, t / 60);
            dl->AddText(ImVec2(x + 3, p0.y + 1), ImGui::GetColorU32(themeTextMuted()), label);
        }
        dl->AddLine(ImVec2(xOf(total), p0.y), ImVec2(xOf(total), p0.y + rulerH + lanesH), IM_COL32(255, 255, 255, 90)); // where the script ends
        // the rows
        const int n = static_cast<int>(in.doc->rows().size());
        struct Mark {
            int row, lane, tick;
        };
        std::vector<Mark> marks;
        for (int i = 0; i < n - 1; i++) {
            const int lane = timelineLaneOf(scriptDef(in.doc->rows()[static_cast<size_t>(i)].def));
            if (lane >= 0) marks.push_back({i, lane, in.decoded->cmds[static_cast<size_t>(i)].start});
        }
        auto markCentre = [&](const Mark &m, int tick) { return ImVec2(xOf(tick), p0.y + rulerH + laneH * (static_cast<float>(m.lane) + 0.5f)); };
        const float half = em * 0.4f;
        // a press: pick the mark under the mouse (the nearest on the lane it is on)
        if (ImGui::IsItemActivated()) {
            V.dragRow = -1;
            V.dragging = false;
            int best = -1;
            float bestD = em * 0.9f;
            for (size_t k = 0; k < marks.size(); k++) {
                const ImVec2 c = markCentre(marks[k], marks[k].tick);
                const float d = std::hypot(c.x - mouse.x, (c.y - mouse.y) * 0.6f);
                if (d < bestD) {
                    bestD = d;
                    best = static_cast<int>(k);
                }
            }
            if (best >= 0) {
                V.dragRow = marks[static_cast<size_t>(best)].row;
                V.dragFrom = V.dragTo = marks[static_cast<size_t>(best)].tick;
                out.select = V.dragRow;
            } else if (mouse.y < p0.y + rulerH) {
                out.seek = tickAt(mouse.x);
            } else {
                out.clear = true;
            }
        }
        if (active && V.dragRow >= 0 && std::fabs(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x) > 3) {
            V.dragging = true;
            V.dragTo = tickAt(mouse.x);
        }
        if (active && V.dragRow < 0 && mouse.y < p0.y + rulerH) out.seek = tickAt(mouse.x); // dragging along the ruler scrubs
        if (ImGui::IsItemDeactivated() && V.dragRow >= 0 && V.dragging && V.dragTo != V.dragFrom) {
            out.moveRow = V.dragRow;
            out.moveTick = V.dragTo;
        }
        if (!active) {
            V.dragRow = -1;
            V.dragging = false;
        }
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && mouse.y >= p0.y + rulerH && out.select < 0) {
            const int lane = static_cast<int>((mouse.y - p0.y - rulerH) / laneH);
            if (lane >= 0 && lane < LANE_COUNT) {
                out.addLane = lane;
                out.addTick = tickAt(mouse.x);
            }
        }
        for (const Mark &m : marks) {
            const bool sel = m.row == in.selected, dragged = V.dragging && m.row == V.dragRow;
            const ImU32 col = laneColour(m.lane);
            if (dragged) { // the ghost stays where the row is, the row follows the mouse
                const ImVec2 g = markCentre(m, m.tick);
                dl->AddQuad(ImVec2(g.x, g.y - half), ImVec2(g.x + half, g.y), ImVec2(g.x, g.y + half), ImVec2(g.x - half, g.y), (col & 0x00FFFFFF) | 0x66000000);
            }
            const ImVec2 c = markCentre(m, dragged ? V.dragTo : m.tick);
            dl->AddQuadFilled(ImVec2(c.x, c.y - half), ImVec2(c.x + half, c.y), ImVec2(c.x, c.y + half), ImVec2(c.x - half, c.y), col);
            if (sel || dragged) dl->AddQuad(ImVec2(c.x, c.y - half - 2), ImVec2(c.x + half + 2, c.y), ImVec2(c.x, c.y + half + 2), ImVec2(c.x - half - 2, c.y), IM_COL32(255, 255, 255, 255), 1.5f);
        }
        if (V.dragging) {
            char tip[40];
            std::snprintf(tip, sizeof tip, "%d", V.dragTo);
            dl->AddText(ImVec2(xOf(V.dragTo) + 6, p0.y + rulerH * 0.1f), IM_COL32(255, 255, 255, 255), tip);
        }
        if (in.playTick >= 0) {
            const float x = xOf(static_cast<int>(in.playTick));
            dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p0.y + rulerH + lanesH), IM_COL32(235, 70, 70, 255), 1.5f);
        }
        // Left and Right nudge the selected row by a tick (ten with Shift)
        if (in.selected >= 0 && in.selected < n - 1 && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput) {
            const int dir = (ImGui::IsKeyPressed(ImGuiKey_RightArrow) ? 1 : 0) - (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) ? 1 : 0);
            if (dir != 0 && !ImGui::GetIO().KeyAlt) {
                out.moveRow = in.selected;
                out.moveTick = in.decoded->cmds[static_cast<size_t>(in.selected)].start + dir * (ImGui::GetIO().KeyShift ? 10 : 1);
            }
        }
        if (hovered && !V.dragging) {
            for (const Mark &m : marks) {
                const ImVec2 c = markCentre(m, m.tick);
                if (std::hypot(c.x - mouse.x, (c.y - mouse.y) * 0.6f) < em * 0.9f) {
                    const ScriptCmd &cmd = in.decoded->cmds[static_cast<size_t>(m.row)];
                    uiTooltipText((scriptRowText(cmd) + "\n" + trf("tick %d", cmd.start) + "\n" + tr("Drag to run it at another tick; click to edit it in the Inspector.")).c_str());
                    break;
                }
            }
        }
    }
    ImGui::EndChild();
    return out;
}
