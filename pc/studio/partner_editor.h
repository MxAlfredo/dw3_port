// The partner and team form's window and the two wizards (World Editor W4): "New partner pack..." (forms, partner, team, unlock quest rows) and "New enemy..."
// (on top of the Digimon form), each with a live checklist that mirrors docs/modding/README.en.md ("Making a partner pack") and ticks from the game's own
// loaders. The model is partner_model.h's.
#ifndef DW3_STUDIO_PARTNER_EDITOR_H
#define DW3_STUDIO_PARTNER_EDITOR_H

#include <string>

#include "content_index.h"

struct StageBrowser;

// Asks for the form on a partner or team of `source` ("" = an original partner, key its folder name). Drawn by the next drawPartnerEditor.
void partnerEditorRequest(const std::string &source, const std::string &key, bool team);
void drawPartnerEditor(const StageBrowser &b); // call it every frame from a window (the Inspector)
bool partnerEditorIsOpen();

// Opens a wizard for `mod`: kind 0 "New partner pack", 1 "New enemy". The wizard writes its files itself; the caller then rebuilds the index (partnerEditorTakeChange).
void partnerWizardRequest(const std::string &mod, int kind);
// For the screenshots and the proof: opens the wizard on a thing it already made, showing its checklist ("partner pack": `key` is the partner's key).
void partnerWizardShow(const std::string &mod, int kind, const std::string &key, const std::string &team);
// What the editor or a wizard changed on disk: the caller rebuilds the content index (scanStages) and, when `open` is set, opens that entry's form.
struct PartnerChange {
    std::string mod, key;
    int open = 0; // 0 none, 1 partner form, 2 team form, 3 Digimon form
};
bool partnerEditorTakeChange(PartnerChange &out);

#endif
