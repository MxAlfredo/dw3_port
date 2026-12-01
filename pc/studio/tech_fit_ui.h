// W37d: the pieces of the Studio that show what a technique asks of a fighter (tech_fit.h): the "reusable / bound to this fighter" lines of the Techniques tab, the "who can play it
// as it is" list, and the one-line note the partner editor puts next to each technique slot.
#ifndef DW3_STUDIO_TECH_FIT_UI_H
#define DW3_STUDIO_TECH_FIT_UI_H

#include <string>

#include "content_index.h"
#include "imgui.h"
#include "tech_fit.h"

// The two lines of a script's needs: what is global in it (reusable) and what is the fighter's own (bound).
void drawTechTags(const TechNeeds &n);
// A tree node "Who can play it as it is" for the script `n` (written for a partner caster or not): the number of original fighters and of the mod's Digimon that can, the slots the
// others lack, and the names. The report is made when the node is opened first. `id` makes the ImGui ids unique; `mod` is the open mod ("" for none).
void drawTechFit(const char *id, const TechNeeds &n, bool scriptPartner, const std::string &mod);

// What the partner editor shows next to a slot: whether the technique `techRef` plays on the Digimon `key` of `mod` (its effects donor's script against its effective model),
// with the reusable and bound parts in the tooltip. The effective model and the answer are kept until the form's file changes. False when it cannot be told (the Digimon cannot be
// opened, the technique has no script); `text` then says why.
struct TechSlotNote {
    bool ok = false;
    bool plays = false;
    std::string text, tip;
    ImVec4 colour;
};
TechSlotNote techSlotNote(const std::string &mod, const std::string &key, const std::string &techRef, const ContentIndex &names);
// Draws the note of `techRef` on the Digimon `formKey` ("<mod>:<key>") of `mod` in the current cell: coloured words and the tooltip; "-" for an empty slot.
void drawTechSlotNote(const std::string &mod, const std::string &formKey, const std::string &techRef, const ContentIndex &names);
// Forgets the notes and the effective models they were made from (the partner editor closes).
void techSlotNotesReset();

#endif
