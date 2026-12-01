// The Studio's look; see theme.h.
#include "theme.h"

#include "i18n.h"
#include "icons.h"

namespace {

// Layers
const ImVec4 kBackground(0.043f, 0.047f, 0.060f, 1.00f);
const ImVec4 kSurface(0.078f, 0.084f, 0.102f, 1.00f);
const ImVec4 kElevated(0.130f, 0.142f, 0.170f, 1.00f);
const ImVec4 kBorder(0.190f, 0.205f, 0.245f, 1.00f);
// The accent and the semantic colours
const ImVec4 kAccent(0.36f, 0.55f, 1.00f, 1.00f);
const ImVec4 kOk(0.36f, 0.80f, 0.56f, 1.00f);
const ImVec4 kWarn(0.96f, 0.76f, 0.32f, 1.00f);
const ImVec4 kError(0.95f, 0.43f, 0.43f, 1.00f);
const ImVec4 kInfo(0.46f, 0.76f, 0.95f, 1.00f);
// Text
const ImVec4 kText(0.91f, 0.92f, 0.95f, 1.00f);
const ImVec4 kMuted(0.60f, 0.64f, 0.72f, 1.00f);

ImVec4 withAlpha(const ImVec4 &c, float a) { return ImVec4(c.x, c.y, c.z, a); }

} // namespace

ImVec4 themeBackground() { return kBackground; }
ImVec4 themeSurface() { return kSurface; }
ImVec4 themeElevated() { return kElevated; }
ImVec4 themeAccent() { return kAccent; }
ImVec4 themeText() { return kText; }
ImVec4 themeTextMuted() { return kMuted; }
ImVec4 themeOk() { return kOk; }
ImVec4 themeWarn() { return kWarn; }
ImVec4 themeError() { return kError; }
ImVec4 themeInfo() { return kInfo; }

ImVec4 themeFamilyColour(ColourFamily family) {
    switch (family) {
    case ColourFamily::Movement: return ImVec4(0.96f, 0.64f, 0.25f, 1.0f);  // amber
    case ColourFamily::Character: return ImVec4(0.43f, 0.88f, 0.50f, 1.0f); // green
    case ColourFamily::Combat: return ImVec4(1.00f, 0.43f, 0.62f, 1.0f);    // pink
    case ColourFamily::Resource: return ImVec4(0.25f, 0.80f, 0.78f, 1.0f);  // teal
    case ColourFamily::Script: return ImVec4(0.78f, 0.56f, 1.00f, 1.0f);    // violet
    case ColourFamily::Object: return ImVec4(0.74f, 0.77f, 0.84f, 1.0f);    // neutral grey-blue
    case ColourFamily::Neutral: break;
    }
    return kMuted;
}

const char *themeFamilyName(ColourFamily family) {
    switch (family) {
    case ColourFamily::Movement: return tr("Movement");
    case ColourFamily::Character: return tr("Characters");
    case ColourFamily::Combat: return tr("Combat");
    case ColourFamily::Resource: return tr("Resources");
    case ColourFamily::Script: return tr("Scripts");
    case ColourFamily::Object: return tr("Map elements");
    case ColourFamily::Neutral: break;
    }
    return tr("Other");
}

ColourFamily themeKindFamily(ItemKind kind) {
    switch (kind) {
    case ItemKind::Spawn:
    case ItemKind::Actor: return ColourFamily::Character;
    case ItemKind::Slot: return ColourFamily::Movement;
    case ItemKind::Event: return ColourFamily::Script;
    case ItemKind::Battle: return ColourFamily::Combat;
    case ItemKind::Object: return ColourFamily::Object;
    case ItemKind::HiddenSpot: return ColourFamily::Resource;
    case ItemKind::None: break;
    }
    return ColourFamily::Neutral;
}

ImVec4 themeKindColour(ItemKind kind) { return themeFamilyColour(themeKindFamily(kind)); }

const char *themeKindIcon(ItemKind kind) {
    switch (kind) {
    case ItemKind::Spawn: return ICON_MAP_PIN;
    case ItemKind::Slot: return ICON_LOG_OUT;
    case ItemKind::Actor: return ICON_USER;
    case ItemKind::Event: return ICON_ZAP;
    case ItemKind::Battle: return ICON_SWORDS;
    case ItemKind::Object: return ICON_BOX;
    case ItemKind::HiddenSpot: return ICON_TREES;
    case ItemKind::None: break;
    }
    return ICON_CIRCLE_HELP;
}

ImU32 themeU32(const ImVec4 &c, float alpha) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

float themeSpace(int step) { return ImGui::GetFontSize() * 0.25f * static_cast<float>(step < 1 ? 1 : step > 8 ? 8 : step); }

void themePushTitle() { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.15f); }
void themePushCaption() { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.86f); }
void themePopText() { ImGui::PopFont(); }

void themeLabel(const ImVec4 &colour, const char *icon, const char *text) {
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    if (icon != nullptr) {
        ImGui::TextUnformatted(icon);
        ImGui::SameLine(0, themeSpace(2));
    }
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void applyTheme() {
    ImGuiStyle &s = ImGui::GetStyle();
    s.WindowRounding = 6.0f;
    s.ChildRounding = 4.0f;
    s.FrameRounding = 4.0f;
    s.PopupRounding = 6.0f;
    s.ScrollbarRounding = 8.0f;
    s.GrabRounding = 4.0f;
    s.TabRounding = 4.0f;
    s.WindowPadding = ImVec2(8, 8);
    s.FramePadding = ImVec2(8, 4);
    s.ItemSpacing = ImVec2(6, 4);
    s.ItemInnerSpacing = ImVec2(4, 4);
    s.IndentSpacing = 14.0f;
    s.ScrollbarSize = 10.0f;
    s.WindowBorderSize = 0.0f; // panels are separated by their surface colour, not by outlines
    s.ChildBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;
    s.TabBarOverlineSize = 2.0f;
    s.SeparatorTextBorderSize = 1.0f;
    s.SeparatorTextPadding = ImVec2(10, 4);
    s.DockingSeparatorSize = 2.0f;
    s.WindowMenuButtonPosition = ImGuiDir_None; // no collapse arrow on the panel tabs

    ImVec4 *c = s.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = kSurface;
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = ImVec4(0.100f, 0.108f, 0.132f, 0.99f); // darker than the fields (elevated), so that they stand out inside dialogs
    c[ImGuiCol_Border] = kBorder;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = kElevated;
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.185f, 0.22f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.22f, 0.27f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.115f, 0.125f, 0.165f, 1.0f);       // a floating window or a dialog has a title bar of its own tone, lighter than its body, so it reads as a window
    c[ImGuiCol_TitleBgActive] = ImVec4(0.140f, 0.190f, 0.320f, 1.0f); // and the active one is tinted with the accent
    c[ImGuiCol_TitleBgCollapsed] = kBackground;
    c[ImGuiCol_MenuBarBg] = kBackground;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.26f, 0.28f, 0.34f, 1.0f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.34f, 0.37f, 0.45f, 1.0f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.42f, 0.46f, 0.55f, 1.0f);
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = withAlpha(kAccent, 0.90f);
    c[ImGuiCol_SliderGrabActive] = kAccent;
    c[ImGuiCol_Button] = ImVec4(0.17f, 0.185f, 0.225f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.23f, 0.25f, 0.31f, 1.0f);
    c[ImGuiCol_ButtonActive] = withAlpha(kAccent, 0.60f);
    c[ImGuiCol_Header] = withAlpha(kAccent, 0.28f); // selection (lists, trees); panel header rows are plain, see uiHeaderRow
    c[ImGuiCol_HeaderHovered] = withAlpha(kAccent, 0.38f);
    c[ImGuiCol_HeaderActive] = withAlpha(kAccent, 0.50f);
    c[ImGuiCol_Separator] = kBorder;
    c[ImGuiCol_SeparatorHovered] = withAlpha(kAccent, 0.70f);
    c[ImGuiCol_SeparatorActive] = kAccent;
    c[ImGuiCol_ResizeGrip] = withAlpha(kAccent, 0.20f);
    c[ImGuiCol_ResizeGripHovered] = withAlpha(kAccent, 0.60f);
    c[ImGuiCol_ResizeGripActive] = withAlpha(kAccent, 0.90f);
    c[ImGuiCol_Tab] = kBackground;
    c[ImGuiCol_TabHovered] = withAlpha(kAccent, 0.35f);
    c[ImGuiCol_TabSelected] = kSurface;
    c[ImGuiCol_TabSelectedOverline] = kAccent;
    c[ImGuiCol_TabDimmed] = kBackground;
    c[ImGuiCol_TabDimmedSelected] = kSurface;
    c[ImGuiCol_TabDimmedSelectedOverline] = kBorder;
    c[ImGuiCol_DockingPreview] = withAlpha(kAccent, 0.45f);
    c[ImGuiCol_DockingEmptyBg] = kBackground;
    c[ImGuiCol_TextSelectedBg] = withAlpha(kAccent, 0.35f);
    c[ImGuiCol_NavCursor] = kAccent;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.60f);
}
