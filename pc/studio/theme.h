// The Studio's look: one modern, minimal dark theme. Everything the panels colour or space by hand comes from here (the design
// system is written in docs/modding/studio-design.md): surface layers, one accent, semantic colours, a spacing scale and text sizes.
#ifndef DW3_STUDIO_THEME_H
#define DW3_STUDIO_THEME_H

#include "imgui.h"
#include "stage_view.h"

// Call after ImGui::CreateContext and before uiScaleInit (the sizes set here are scaled by the screen's DPI there).
void applyTheme();

// ---- colours -----------------------------------------------------------------------------------------------------------------
// Layers, darkest first: the window background, the panels (surface), and what floats above them (fields, cards, popups).
ImVec4 themeBackground();
ImVec4 themeSurface();
ImVec4 themeElevated();
// The one accent: selection, the active tool, the active tab, primary buttons.
ImVec4 themeAccent();
// Text: normal and secondary (captions, ids, hints; still readable on the surfaces).
ImVec4 themeText();
ImVec4 themeTextMuted();
// Semantic colours: something went right, wants attention, failed, or is only information.
ImVec4 themeOk();
ImVec4 themeWarn();
ImVec4 themeError();
ImVec4 themeInfo();
// One colour per MEANING, defined once here (the map, the Inspector badges, the Layers legend and the Place combo all read these): movement is amber,
// characters green, combat pink, resources teal, scripts violet; objects and what has no meaning of its own are neutral.
enum class ColourFamily { Movement, Character, Combat, Resource, Script, Object, Neutral };
ImVec4 themeFamilyColour(ColourFamily family);
const char *themeFamilyName(ColourFamily family); // in the Studio's language
// The family of a kind of item (a slot is movement; its place kind may be another: placeFamily in places.h) and the colour/icon of the kind.
ColourFamily themeKindFamily(ItemKind kind);
ImVec4 themeKindColour(ItemKind kind);
const char *themeKindIcon(ItemKind kind); // the Lucide glyph of the kind (icons.h)
ImU32 themeU32(const ImVec4 &colour, float alpha = 1.0f);

// ---- spacing and text sizes ----------------------------------------------------------------------------------------------------
// A step of the spacing scale in pixels: 1 = xs, 2 = s, 3 = m, 4 = l, 5 = xl (a fraction of the text size, so it follows the DPI and the zoom).
float themeSpace(int step);

// Text sizes on top of the user's zoom: Push... then Pop with themePopText(). Body is the normal size.
void themePushTitle();   // section and dialog titles
void themePushCaption(); // ids, hints and units
void themePopText();

// A line of text in a semantic colour (with the matching icon when `icon` is not null).
void themeLabel(const ImVec4 &colour, const char *icon, const char *text);

#endif
