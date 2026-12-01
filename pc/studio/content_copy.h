// W38c: Rename and Duplicate of what a mod added, the same way for every kind the file model can do safely: an item or a technique (an entry of content/items.json or techs.json) and a card
// (the folder cards/<key>/). No ImGui here: the row model's dialogs and the headless proofs call these.
//
//   plan = contentCopyPlan(how, target, newName, ...)   reads the files and says what is made and which files get the new name written in (nothing is changed)
//   contentCopyText(plan)                               the same, as the lines of the dialog
//   contentCopyRun(plan, result)                        does it: the entry or folder is copied (a rename removes the old one afterwards, to the trash) and, for a rename, every
//                                                       "<mod>:<old>" of the mod's JSON files becomes "<mod>:<new>" only where the loaders read THAT kind (an item is named in other places than a technique
//                                                       or a card): the same text for a Digimon, a flag or a special condition is listed in the preview and left alone, and so is what names it in ANOTHER mod.
//                                                       All the files are written, or none (temporary files, then renames; a read-only file refuses the rename).
//
// Other kinds (a Digimon, a partner, a table, a picture, a sound...) are named by their folder or by the game itself: contentCopyUnsupported says why they cannot be done here.
#ifndef DW3_STUDIO_CONTENT_COPY_H
#define DW3_STUDIO_CONTENT_COPY_H

#include <string>
#include <vector>

#include "content_delete.h"

enum class CopyHow { Rename, Duplicate };

struct CopyPlan {
    CopyHow how = CopyHow::Rename;
    ContentTarget target;
    std::string from, to;                // the bare names ("spark-bubble", "spark-bubble-copy")
    std::vector<std::string> steps;      // what is made, one line each
    std::vector<std::string> rewrites;   // files of the mod that name it and get the new name (Rename)
    std::vector<std::string> hits;       // each place that gets it, "file:line: old -> new" (Rename)
    std::vector<std::string> warnings;   // what names it in another mod and is not edited
};

struct ContentCopyResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> notes;
    std::string newKey; // "<mod>:<to>"
};

// Empty when the kind can be renamed / duplicated here, else the reason (for the disabled menu item).
std::string contentCopyUnsupported(CopyHow how, ContentType type);
// A valid new name: a-z 0-9 - _ (what the loaders accept as a key).
bool contentKeyValid(const std::string &name);
bool contentCopyPlan(CopyHow how, const ContentTarget &t, const std::string &newName, CopyPlan &plan, std::string &why);
std::string contentCopyText(const CopyPlan &plan);
bool contentCopyRun(const CopyPlan &plan, ContentCopyResult &out);

#endif
