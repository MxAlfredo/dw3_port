// The drawing half of the content browser (World Editor W1a): the Mods panel's search and filters, one node per kind of content under each mod
// and under the original game, the flat search results, and the Inspector's read-only summary of an entry. The data is content_index.h's.
#ifndef DW3_STUDIO_CONTENT_BROWSER_H
#define DW3_STUDIO_CONTENT_BROWSER_H

#include <string>

#include "content_index.h"
#include "stage_browser.h"

// The search box and the filter buttons (everything, own, original, changed) and the last "New..." message.
void drawContentBar(StageBrowser &b);
// The node of one kind of content under `source` ("" for the original game; modIndex is its place in modsReportAt, -1 for the game): its entries, and
// "New..." under a mod. True when a stage was clicked (mod and name then name it, mod being kOriginalMod for an original one).
bool drawContentType(StageBrowser &b, const std::string &source, int modIndex, ContentType t, const StageView *open, std::string &mod, std::string &name);
// The flat list of every entry that matches the search box and the filter; same return value.
bool drawContentSearch(StageBrowser &b, const StageView *open, std::string &mod, std::string &name);
// Makes what a "New..." picked (after the rows were drawn, so the lists they walk do not change under them) and rebuilds the index.
void finishContentActions(StageBrowser &b);
// The Inspector's view of an entry: what it is, its fields as stored, which phase edits it, and Open file.
void drawContentSummary(const ContentEntry &e, const ContentIndex *ix = nullptr);

#endif
