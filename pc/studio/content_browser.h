// The drawing half of the content browser (World Editor W1a): the Mods panel's search and filters, one node per kind of content under each mod
// and under the original game, the flat search results, and the Inspector's read-only summary of an entry. The data is content_index.h's.
#ifndef DW3_STUDIO_CONTENT_BROWSER_H
#define DW3_STUDIO_CONTENT_BROWSER_H

#include <string>
#include <vector>

#include "content_actions.h"
#include "content_index.h"
#include "stage_browser.h"
#include "thumbs.h"

// The search box and the filter buttons (everything, own, original, changed) and the last "New..." message.
void drawContentBar(StageBrowser &b);
// The search box and the four filter chips on their own state (the Mods browser's is StageBrowser::search / filter); `hint` is the box's placeholder.
void drawContentFilterBar(char *search, size_t cap, ContentFilter &filter, const char *hint);
// True when an entry of this origin shows under the filter (contentPasses for things that are not index entries: effects, stages, DNA pairs).
bool contentOriginPasses(ContentOrigin origin, ContentFilter f);

// W38b/W38c: the row model every browser shares (content_actions.h has the verbs). A click selects, a double-click (or Enter) opens, the right-click menu is the same eight items for every kind
// (Open, New <kind>..., Duplicate, Rename, Delete..., Show usages, Open folder, Copy to my mod; the ones that do not apply are off and say why), and F2, Del and Ctrl+D rename, delete and duplicate.
enum class RowEvent { None, Select, Open };
struct RowSpec {
    std::string id;        // unique among the rows drawn together
    std::string title;
    std::string detail;    // the muted second line; empty: a one-line row
    std::string tooltip;
    const char *icon = nullptr;
    ImVec4 iconColour;
    bool selected = false;
    const Thumb *thumb = nullptr; // the row's picture (may be null while it loads)
    bool thumbSlot = false;       // keeps the picture's square even without one
    bool openMenu = false;        // open the context menu now (the screenshot)
    bool dim = false;             // a row of the game's own content: greyed (read-only)
};
struct RowResult {
    RowEvent event = RowEvent::None;
    int verb = -1; // a RowVerb (not Open: that is event) the user picked from the menu or a key, -1 none
};
// Draws one row: icon, title, optional detail, and its context menu. The caller keeps the selection and runs what the result says (rowRun).
RowResult drawBrowserRow(const RowSpec &row, const StageBrowser &b, const RowTarget &target);
// The eight verb items of a row's context menu, inside an open popup (rows and the Mods browser's mod rows share it); returns the picked RowVerb (Open included), -1 none.
int drawRowVerbItems(const StageBrowser &b, const RowTarget &target);
// The "+" button of a browser's header: a menu of what that workspace makes (newKindsFor), in the mod picked in the Mods browser.
void drawNewMenuButton(StageBrowser &b, Workspace w);
// For the screenshots: the "+" menu opens; the tooltip of menu item `verb` shows (the reason a disabled one gives).
void contentBrowserShotPlus();
void contentBrowserShotVerb(int verb);
// The list of tables the "+" menu's Table asks for (call it once a frame where the Mods browser is drawn).
void drawNewTablePopup(StageBrowser &b);
// "Copy to my mod" of an original: a sprite's or partner's art (partner), or a new item/technique/card based on an original; both are done after the rows were drawn (finishContentActions).
void contentBrowserCopyOriginal(bool partner, const std::string &name, const std::string &mod);
void contentBrowserCreateFromBase(const std::string &mod, ContentType type, int baseId, const std::string &title);

// The node of one kind of content under `source` ("" for the original game; modIndex is its place in modsReportAt, -1 for the game): its entries.
void drawContentType(StageBrowser &b, const std::string &source, int modIndex, ContentType t, const StageView *open);
// The flat list of every entry that matches the search box and the filter.
void drawContentSearch(StageBrowser &b, const StageView *open);
// Makes what a "New..." picked (after the rows were drawn, so the lists they walk do not change under them) and rebuilds the index.
void finishContentActions(StageBrowser &b);
// The Inspector's view of an entry: what it is, its fields as stored, and one compact Open (the row's own verb; double-click does the same).
void drawContentSummary(const ContentEntry &e, const ContentIndex *ix = nullptr, StageBrowser *b = nullptr);

#endif
