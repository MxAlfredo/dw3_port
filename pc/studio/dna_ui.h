// The "Pair / DNA" panel (World Editor W33b, S23): the partner form's pairs (the game's own, read only, and the mod's records), the preview of the two partners and
// the Digimon that comes out, adding / editing / removing a record of the mod's content/dna.json, and the five blast forms of a form of the mod. The data and
// the checks are dna_model.h's (the game's own loaders).
#ifndef DW3_STUDIO_DNA_UI_H
#define DW3_STUDIO_DNA_UI_H

#include <string>
#include <vector>

#include "content_index.h"

// Draws the panel for `forms` (the partner's forms, as references). `mod`: where the records are written ("" = read only); `ownForms`: the forms of that mod, whose
// blast forms can be edited. `id` keeps the panel's state apart from another's.
void drawDnaPanel(const char *id, const std::string &mod, const std::vector<std::string> &forms, const ContentIndex &ix);

// The "DNA pairs" window of a mod, opened from the browser's Partners list (its entries are the records of content/dna.json).
void dnaWindowRequest(const std::string &mod, const std::string &key);
void drawDnaWindow(const ContentIndex &ix);
bool dnaWindowIsOpen();
// The screenshot (--studio-shot-dna): the window open on `record` of `mod` with its framing in edit mode and the pictures asked for; ready once the game made them (or failed).
void dnaShotRequest(const std::string &mod, const std::string &record);
bool dnaShotReady();

#endif
