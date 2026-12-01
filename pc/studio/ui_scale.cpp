// Text size of the Studio; see ui_scale.h.
#include "ui_scale.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "catalogue.h"
#include "icons.h"
#include "imgui.h"
#include "usage.h"
#include "font_data.h"
#include "imgui_internal.h" // the settings handler that keeps the zoom in the ini file

namespace {

const float kBaseTextPx = 14.0f;
const float kMinUserZoom = 0.6f;
const float kMaxUserZoom = 3.0f;
const float kStep = 1.1f;

ImFont *gMonoFont = nullptr; // ImGui's built-in vector font: ids, raw keys and code (see uiPushMono)

float screenScale(SDL_Window *window) {
    float ddpi = 0.0f;
    int display = SDL_GetWindowDisplayIndex(window);
    if (display < 0 || SDL_GetDisplayDPI(display, &ddpi, nullptr, nullptr) != 0 || ddpi <= 0.0f) return 1.0f;
    float scale = ddpi / 96.0f; // 96 dpi is the "100 %" of desktop systems
    return std::clamp(scale, 1.0f, 3.0f);
}

// The language kept in the ini file. A language given on the command line shows instead of it but never replaces it.
StudioLang gSavedLang = StudioLang::English;

void setZoom(float zoom) {
    ImGui::GetStyle().FontScaleMain = std::clamp(zoom, kMinUserZoom, kMaxUserZoom);
    ImGui::MarkIniSettingsDirty();
}

// ---- the ini entry: [StudioPrefs][Text] / Zoom=1.2 / Lang=es ---------------------------------------------------------------

// The version of the default dock layout the ini was written with. Raising kLayoutVersion rebuilds the default layout once for an ini of an older one (a panel was added or renamed).
const int kLayoutVersion = 8; // 8 (W38b): Battle has the Battle browser on the left and the model's docks (Slots, Techniques, Model, Stage) as tabs beside the Inspector; 7 (W38a): the layouts are per workspace (workspaces.h), the Field one has the Story guide and the Mechanics guide in the right dock; 6 (W37f): the bottom dock (Assets, Flags, Problems) is about a fifth of the height, so the big centre views are tall; 5 (W37e): the big content views (3D model with the technique player, the script editor, Effects, Story, Mechanics) are tabs in the middle beside the Map; 4 (W17): the bottom docks split so Problems is wide enough to read
const int kPrefWorkspaces = 6; // Workspace::Count (workspaces.h)
bool gPrefsRead = false; // the ini had a [StudioPrefs] section
int gLayoutVersion = 0;  // its Layout= line (0: none, an ini of before the versions)
bool gShowAll = false;   // its ShowAll= line: the Scene tree and the map show every kind, not only the mode's (W17)
int gMode = 0;           // its Mode= line: the Field tool group of the last session (modes.h), 0 when none
int gWorkspace = 0;      // its Workspace= line: the workspace of the last session (workspaces.h), 0 (Field) when none
int gPanels[kPrefWorkspaces]; // its Panels.<workspace>= lines: which panels each workspace had open (a bit per Panel), -1 when the workspace has none saved

const char *const kWorkspaceKeys[kPrefWorkspaces] = {"field", "battle", "characters", "data", "media", "test"}; // the ini's names (workspaces.cpp keeps the same order)

void *prefsOpen(ImGuiContext *, ImGuiSettingsHandler *, const char *) {
    gPrefsRead = true;
    return reinterpret_cast<void *>(1);
}

int workspaceOfKey(const char *key) {
    for (int i = 0; i < kPrefWorkspaces; i++)
        if (std::strcmp(key, kWorkspaceKeys[i]) == 0) return i;
    return -1;
}

void prefsReadLine(ImGuiContext *, ImGuiSettingsHandler *, void *, const char *line) {
    float zoom = 0.0f;
    char lang[16] = "", key[16] = "";
    StudioLang parsed = StudioLang::English;
    int layout = 0, mode = 0, showAll = 0;
    unsigned mask = 0;
    if (std::sscanf(line, "Layout=%d", &layout) == 1) gLayoutVersion = layout;
    else if (std::sscanf(line, "Mode=%d", &mode) == 1) gMode = std::clamp(mode, 0, 3);
    else if (std::sscanf(line, "Workspace=%15s", key) == 1) gWorkspace = std::max(0, workspaceOfKey(key));
    else if (std::sscanf(line, "Panels.%15[a-z]=%x", key, &mask) == 2) {
        const int w = workspaceOfKey(key);
        if (w >= 0) gPanels[w] = static_cast<int>(mask);
    }
    else if (std::sscanf(line, "ShowAll=%d", &showAll) == 1) gShowAll = showAll != 0;
    else if (std::sscanf(line, "Zoom=%f", &zoom) == 1) ImGui::GetStyle().FontScaleMain = std::clamp(zoom, kMinUserZoom, kMaxUserZoom);
    else if (std::sscanf(line, "Lang=%15s", lang) == 1 && i18nParseLanguage(lang, parsed)) {
        gSavedLang = parsed;
        if (!i18nLanguageLocked()) i18nSetLanguage(parsed); // --studio-lang wins
    }
}

void prefsWriteAll(ImGuiContext *, ImGuiSettingsHandler *handler, ImGuiTextBuffer *out) {
    out->appendf("[%s][Text]\nZoom=%.3f\nLang=%s\nLayout=%d\nWorkspace=%s\nMode=%d\nShowAll=%d\n", handler->TypeName, ImGui::GetStyle().FontScaleMain, i18nLanguageCode(gSavedLang), kLayoutVersion, kWorkspaceKeys[gWorkspace], gMode, gShowAll ? 1 : 0);
    for (int i = 0; i < kPrefWorkspaces; i++)
        if (gPanels[i] >= 0) out->appendf("Panels.%s=%x\n", kWorkspaceKeys[i], static_cast<unsigned>(gPanels[i]));
    out->append("\n");
}

} // namespace

int uiPrefMode() { return gMode; }
void uiPrefSetMode(int mode) {
    mode = std::clamp(mode, 0, 3);
    if (mode == gMode) return;
    gMode = mode;
    ImGui::MarkIniSettingsDirty();
}

int uiPrefWorkspace() { return gWorkspace; }
void uiPrefSetWorkspace(int workspace) {
    workspace = std::clamp(workspace, 0, kPrefWorkspaces - 1);
    if (workspace == gWorkspace) return;
    gWorkspace = workspace;
    ImGui::MarkIniSettingsDirty();
}

int uiPrefPanels(int workspace) { return workspace >= 0 && workspace < kPrefWorkspaces ? gPanels[workspace] : -1; }
void uiPrefSetPanels(int workspace, int mask) {
    if (workspace < 0 || workspace >= kPrefWorkspaces || gPanels[workspace] == mask) return;
    gPanels[workspace] = mask;
    ImGui::MarkIniSettingsDirty();
}

bool uiPrefShowAll() { return gShowAll; }
void uiPrefSetShowAll(bool on) {
    if (on == gShowAll) return;
    gShowAll = on;
    ImGui::MarkIniSettingsDirty();
}

int uiLayoutVersion() { return kLayoutVersion; }

bool uiLayoutStale() { return gPrefsRead && gLayoutVersion != kLayoutVersion; }

void uiScaleInit(SDL_Window *window) {
    for (int &p : gPanels) p = -1;
    gSavedLang = i18nLanguage(); // the first run (no ini yet) keeps the language the environment or --studio-lang gave
    ImGuiSettingsHandler h;
    h.TypeName = "StudioPrefs";
    h.TypeHash = ImHashStr("StudioPrefs");
    h.ReadOpenFn = prefsOpen;
    h.ReadLineFn = prefsReadLine;
    h.WriteAllFn = prefsWriteAll;
    ImGui::GetCurrentContext()->SettingsHandlers.push_back(h);

    ImGuiStyle &style = ImGui::GetStyle();
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    ImFontConfig text; // Inter (OFL, subset in font_data.cpp) is the text font; with an explicit reference size, so that the icon font can be moved a few pixels (its glyphs sit high)
    text.SizePixels = kBaseTextPx;
    text.FontDataOwnedByAtlas = false;
    atlas->AddFontFromMemoryTTF(const_cast<unsigned char *>(kTextFontData), static_cast<int>(kTextFontSize), 0.0f, &text);
    ImFontConfig icons; // the icon font (Lucide, subset in icon_font_data.cpp) merged into the text font: icons are text
    icons.MergeMode = true;
    icons.FontDataOwnedByAtlas = false;
    icons.SizePixels = kBaseTextPx;
    icons.GlyphOffset = ImVec2(0.0f, 2.0f * kBaseTextPx / 18.0f); // the glyphs sit high: 2 px at the former 18 px size, scaled with it
    static const ImWchar kIconRange[] = {ICON_MIN_CP, ICON_MAX_CP, 0};
    icons.GlyphRanges = kIconRange;
    atlas->AddFontFromMemoryTTF(const_cast<unsigned char *>(kIconFontData), static_cast<int>(kIconFontSize), 0.0f, &icons);
    ImFontConfig mono; // added last, so that ImGui::PushFont(nullptr, ...) keeps meaning the text font
    mono.SizePixels = kBaseTextPx;
    gMonoFont = atlas->AddFontDefaultVector(&mono);
    style.FontSizeBase = kBaseTextPx;
    style.FontScaleDpi = screenScale(window);
    style.ScaleAllSizes(style.FontScaleDpi); // paddings, scrollbars and the like grow with the text
}

void uiPushMono() { ImGui::PushFont(gMonoFont, 0.0f); }
void uiPopMono() { ImGui::PopFont(); }

void uiLanguageChoose(StudioLang lang) {
    gSavedLang = lang;
    i18nSetLanguage(lang);
    catalogueReload(); // its labels ("character 27") are made in the language
    usageReload();     // the story titles quote the talks in the language
    ImGui::MarkIniSettingsDirty();
}

void uiScaleBigger() { setZoom(ImGui::GetStyle().FontScaleMain * kStep); }
void uiScaleSmaller() { setZoom(ImGui::GetStyle().FontScaleMain / kStep); }
void uiScaleReset() { setZoom(1.0f); }

void uiScaleHandleKeys() {
    if (!ImGui::GetIO().KeyCtrl) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) uiScaleBigger();
    if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) uiScaleSmaller();
    if (ImGui::IsKeyPressed(ImGuiKey_0) || ImGui::IsKeyPressed(ImGuiKey_Keypad0)) uiScaleReset();
}
