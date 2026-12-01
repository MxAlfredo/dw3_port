// Small widgets the Inspector and the behaviour dialog share, in the style of Godot's Inspector and Tiled's Properties panel:
// a two-column property grid, text cut with an ellipsis (the whole text in a tooltip), a "(?)" help marker and sections that
// remember whether they are open.
#ifndef DW3_STUDIO_UI_WIDGETS_H
#define DW3_STUDIO_UI_WIDGETS_H

struct Thumb;

#include <string>

#include "imgui.h"
#include "stage_view.h"

// A table of properties: a label column of fixed width and a value column that takes the rest. Returns false when the table is not
// drawn (call uiGridEnd only after a true).
bool uiGridBegin(const char *id);
void uiGridEnd();
// Starts the next row: `label` in the first column (a share of the width; cut with "..." when it does not fit, its tooltip the whole label and the `help` when given) and the cursor
// in the value column with the next item as wide as the column.
void uiGridRow(const char *label, const char *help = nullptr);

// "(?)" that shows `text` when hovered (wrapped).
void uiHelpMarker(const char *text);
// The width a "(?)" needs after an item on the same line (the marker and the spacing before it): leave it out of a full-width field with
// ImGui::SetNextItemWidth(-uiHelpMarkerWidth()).
float uiHelpMarkerWidth();
// One dim hint line (an options bar's, a status line's): it stays on the line when it fits, else starts the next one, is never wrapped (cut with "..."
// when it does not fit) and shows the whole text as its tooltip when hovered.
void uiHintLine(const char *text);
// Shows `text` (one line: line breaks become spaces) cut with "..." to the width that is left. The whole text is the tooltip when
// it was cut or `tooltip` is given. `color` is optional.
void uiTextEllipsis(const char *text, const ImVec4 *color = nullptr, const char *tooltip = nullptr);
// A clickable row of two lines: `title`, and under it `detail` in the muted colour (empty: one line); each is cut with "..." at the window's edge.
// `icon` (may be null) sits in the left margin in `iconColour`. `tooltip` shows while the pointer is over the row. True in the frame it is clicked;
// `rightClicked` (may be null) is set when the row was right-clicked (to open a context menu).
// `thumbSlot` keeps a square picture slot (the row's height) after the icon, so rows with and without a picture line up; `thumb` (may be null while it loads) fills it,
// scaled to fit and centred. `opened` (may be null) is set when the row was double-clicked or Enter was pressed on it (the browsers' "open").
bool uiTwoLineRow(const char *id, const char *icon, const ImVec4 *iconColour, const std::string &title, const std::string &detail, bool selected, const std::string &tooltip, bool *rightClicked = nullptr,
                  const Thumb *thumb = nullptr, bool thumbSlot = false, bool *opened = nullptr);
// A tooltip with wrapped text (about 30 em wide).
void uiTooltipText(const char *text);

// A collapsible header row as plain as a Godot or Unity panel header: no filled accent bar (the accent is for selection, the active tool,
// the primary button and focus). Same arguments as ImGui::CollapsingHeader; the label may carry a "###id".
bool uiHeaderRow(const char *label, ImGuiTreeNodeFlags flags = 0);

// A collapsible section. Whether it is open is remembered by its name for the session; `defaultOpen` is its first state.
bool uiSection(const char *name, bool defaultOpen);

// A coloured badge with the name of a kind of item; the colours are the ones the map draws its markers with.
ImVec4 uiKindColor(ItemKind kind);
void uiBadge(const char *text, const ImVec4 &colour);

// A map marker: a round dark chip with a coloured ring and the Lucide glyph `icon` inside (radius in pixels; the glyph is sized to the chip).
void uiIconChip(ImDrawList *dl, ImVec2 centre, const char *icon, ImU32 colour, float radius, bool selected = false);

// An empty state: a muted icon and a wrapped line that says what to do next.
void uiEmptyHint(const char *icon, const char *text);

// A button of the size of its text that stays on this line when it still fits, else goes to the next one.
void uiSameLineIfFits(const char *nextLabel);
// The same for an item `width` pixels wide: it stays on the line when it fits, else it starts the next line (wrapping options bars).
void uiSameLineIfFitsWidth(float width);

#endif
