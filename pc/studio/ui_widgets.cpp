// Shared Inspector widgets; see ui_widgets.h.
#include "ui_widgets.h"

#include <algorithm>
#include <cfloat>

#include "imgui_internal.h"
#include "theme.h"
#include "thumbs.h"

bool uiGridBegin(const char *id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_PadOuterX)) return false;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.36f); // a share of the width, not a fixed one: both columns follow the panel, so no value is clipped and no bar is needed
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.64f);
    return true;
}

void uiGridEnd() { ImGui::EndTable(); }

void uiGridRow(const char *label, const char *help) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    const ImVec4 muted = themeTextMuted();
    std::string tip = help != nullptr ? std::string(label) + "\n\n" + help : std::string();
    uiTextEllipsis(label, &muted, help != nullptr ? (tip.empty() ? nullptr : tip.c_str()) : nullptr); // cut with "..." when the column is narrow; the tooltip has the whole label (and the help)
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void uiTooltipText(const char *text) {
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void uiHelpMarker(const char *text) {
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) uiTooltipText(text);
}

float uiHelpMarkerWidth() { return ImGui::CalcTextSize("(?)").x + ImGui::GetStyle().ItemSpacing.x; }

void uiTextEllipsis(const char *text, const ImVec4 *color, const char *tooltip) {
    std::string flat = text != nullptr ? text : "";
    for (char &c : flat)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;
    const ImVec2 size = ImGui::CalcTextSize(flat.c_str());
    const float avail = ImGui::GetContentRegionAvail().x;
    const float baseline = window->DC.CurrLineTextBaseOffset; // like ImGui::Text: a row that aligns its text to the frame padding
    const ImVec2 pos(window->DC.CursorPos.x, window->DC.CursorPos.y + baseline);
    ImRect bb(pos, ImVec2(pos.x + (avail > 1.0f ? avail : size.x), pos.y + size.y));
    ImGui::ItemSize(bb.GetSize(), baseline);
    if (!ImGui::ItemAdd(bb, 0)) return;
    ImGui::PushStyleColor(ImGuiCol_Text, color != nullptr ? *color : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    ImGui::RenderTextEllipsis(window->DrawList, bb.Min, bb.Max, bb.Max.x, flat.c_str(), nullptr, &size);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && (tooltip != nullptr || size.x > avail))
        uiTooltipText(tooltip != nullptr ? tooltip : (text != nullptr ? text : ""));
}

void uiHintLine(const char *text) {
    uiSameLineIfFitsWidth(ImGui::CalcTextSize(text).x);
    const ImVec4 muted = themeTextMuted();
    ImGui::AlignTextToFramePadding();
    uiTextEllipsis(text, &muted, text);
}

bool uiTwoLineRow(const char *id, const char *icon, const ImVec4 *iconColour, const std::string &title, const std::string &detail, bool selected, const std::string &tooltip, bool *rightClicked, const Thumb *thumb, bool thumbSlot, bool *opened) {
    const ImGuiStyle &st = ImGui::GetStyle();
    const float line = ImGui::GetTextLineHeight();
    const float height = detail.empty() ? line : line * 2 + st.ItemInnerSpacing.y;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::Selectable(id, selected, 0, ImVec2(0, height));
    const bool hovered = ImGui::IsItemHovered();
    if (rightClicked != nullptr) *rightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    if (opened != nullptr) *opened = (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) || (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false));
    const ImVec2 after = ImGui::GetCursorScreenPos();
    const float iconWidth = icon != nullptr ? ImGui::GetFontSize() * 1.6f : 0.0f;
    const float slot = thumbSlot ? height : 0.0f;
    const float left = iconWidth + slot + (thumbSlot ? st.ItemInnerSpacing.x : 0.0f);
    if (icon != nullptr) {
        ImGui::SetCursorScreenPos(origin);
        ImGui::TextColored(iconColour != nullptr ? *iconColour : themeTextMuted(), "%s", icon);
    }
    if (thumbSlot && thumb != nullptr && thumb->tex != 0 && thumb->w > 0 && thumb->h > 0) {
        const float k = std::min(slot / static_cast<float>(thumb->w), slot / static_cast<float>(thumb->h));
        const ImVec2 size(static_cast<float>(thumb->w) * k, static_cast<float>(thumb->h) * k);
        const ImVec2 at(origin.x + iconWidth + (slot - size.x) * 0.5f, origin.y + (slot - size.y) * 0.5f);
        ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(thumb->tex), at, ImVec2(at.x + size.x, at.y + size.y));
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x + left, origin.y));
    uiTextEllipsis(title.c_str());
    if (!detail.empty()) {
        const ImVec4 muted = themeTextMuted();
        ImGui::SetCursorScreenPos(ImVec2(origin.x + left, origin.y + line + st.ItemInnerSpacing.y));
        uiTextEllipsis(detail.c_str(), &muted);
    }
    ImGui::SetCursorScreenPos(ImVec2(after.x, after.y - st.ItemSpacing.y)); // back below the row; the empty item makes Dear ImGui accept that the cursor moved (a list that ends on a row asserted)
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    if (hovered && !tooltip.empty()) uiTooltipText(tooltip.c_str());
    return clicked;
}

bool uiHeaderRow(const char *label, ImGuiTreeNodeFlags flags) {
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(1.0f, 1.0f, 1.0f, 0.04f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.08f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(1.0f, 1.0f, 1.0f, 0.12f));
    const bool open = ImGui::CollapsingHeader(label, flags);
    ImGui::PopStyleColor(3);
    return open;
}

bool uiSection(const char *name, bool defaultOpen) {
    ImGui::SetNextItemOpen(defaultOpen, ImGuiCond_Once); // afterwards ImGui keeps the state by the section's name
    return uiHeaderRow(name);
}

ImVec4 uiKindColor(ItemKind kind) { return themeKindColour(kind); }

void uiBadge(const char *text, const ImVec4 &colour) {
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 pad(ImGui::GetFontSize() * 0.5f, 2.0f);
    ImVec2 pos = window->DC.CursorPos;
    // The chip is a little taller than a line of text. On a line that aligns its text to the frame padding (the Inspector's header) the chip sits in the middle of
    // that line's height, and the line is never shorter than the chip: drawn from the cursor it stuck out above the line and its top was cut by the window's edge.
    const float chipH = size.y + pad.y * 2, lineH = std::max(chipH, size.y + window->DC.CurrLineTextBaseOffset * 2.0f);
    pos.y += (lineH - chipH) * 0.5f;
    ImRect bb(pos, ImVec2(pos.x + size.x + pad.x * 2, pos.y + chipH));
    ImGui::ItemSize(ImVec2(bb.GetWidth(), lineH));
    if (!ImGui::ItemAdd(bb, 0)) return;
    window->DrawList->AddRectFilled(bb.Min, bb.Max, ImGui::GetColorU32(ImVec4(colour.x, colour.y, colour.z, 0.92f)), 4.0f);
    window->DrawList->AddText(ImVec2(bb.Min.x + pad.x, bb.Min.y + pad.y), ImGui::GetColorU32(themeBackground()), text);
}

void uiIconChip(ImDrawList *dl, ImVec2 c, const char *icon, ImU32 colour, float radius, bool selected) {
    if (selected) dl->AddCircle(c, radius + 3.0f, IM_COL32(255, 255, 255, 255), 20, 2.5f);
    dl->AddCircleFilled(c, radius, IM_COL32(12, 14, 20, 215), 20);
    dl->AddCircle(c, radius, colour, 20, 1.5f);
    const float size = radius * 1.35f;
    ImFont *font = ImGui::GetFont();
    const ImVec2 sz = font->CalcTextSizeA(size, FLT_MAX, 0.0f, icon);
    dl->AddText(font, size, ImVec2(c.x - sz.x * 0.5f, c.y - sz.y * 0.5f), colour, icon);
}

void uiEmptyHint(const char *icon, const char *text) {
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextUnformatted(icon);
    ImGui::SameLine(0, themeSpace(2));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void uiSameLineIfFits(const char *nextLabel) {
    const ImGuiStyle &st = ImGui::GetStyle();
    const float next = ImGui::CalcTextSize(nextLabel).x + st.FramePadding.x * 2; // a SmallButton
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x; // the cursor is at the start of the line
    if (ImGui::GetItemRectMax().x + st.ItemSpacing.x + next <= right) ImGui::SameLine();
}

void uiSameLineIfFitsWidth(float width) {
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
}
