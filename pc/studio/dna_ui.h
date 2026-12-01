// The "Pair / DNA" tab of the partner document (World Editor W33b, S23): the partner form's pairs (the game's own, read only, and the mod's records), the preview of the two partners and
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

// The panel's state by its `id`: whether a framing of a record is edited and not saved, the Save of those framings (the partner document's Save does it), and dropping the panel
// (the document closed or went back to the file): drafts cancelled, the game's pictures stopped.
bool dnaPanelUnsaved(const std::string &id);
bool dnaPanelSave(const std::string &id, std::string &why);
void dnaPanelDrop(const std::string &id);
// Once a frame: reads what a game making the pictures says, even while no panel is drawn.
void dnaPanelsPoll();
// The screenshot (--studio-shot-dna): the panel `panelId` open on `record` with its framing in edit mode and the pictures asked for; ready once the game made them (or failed).
void dnaShotRequest(const std::string &panelId, const std::string &record);
bool dnaShotReady();

#endif
