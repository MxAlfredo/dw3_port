// The partner and team form's window and the two wizards (World Editor W4): "New partner pack..." (forms, partner, team, unlock quest rows) and "New enemy..."
// (on top of the Digimon form), each with a live checklist that mirrors docs/modding/README.en.md ("Making a partner pack") and ticks from the game's own
// loaders. The model is partner_model.h's.
#ifndef DW3_STUDIO_PARTNER_EDITOR_H
#define DW3_STUDIO_PARTNER_EDITOR_H

#include <string>
#include <vector>

#include "content_index.h"

struct StageBrowser;

// Opens the form of a partner or team of `source` ("" = an original partner, key its folder name) as a document, or brings its tab forward when it is open. Drawn by the next drawPartnerEditor.
void partnerEditorRequest(const std::string &source, const std::string &key, bool team);
// W36a: the partner `key` ("<mod>:<name>") of `mod` was deleted: closes its window when it is the open one (nothing to save).
void partnerEditorCloseFor(const std::string &mod, const std::string &key);
// The document id (documents.h) of a partner or team form: for the proof.
std::string partnerEditorId(const std::string &source, const std::string &key, bool team);
void drawPartnerEditor(const StageBrowser &b); // the open documents (one tab per partner or team, in the centre of Characters) and the wizards; call it once a frame from the main loop
bool partnerEditorIsOpen();
// For the screenshots and the proof: the tab (0 Summary .. 7 Texts, the order of the tab bar) the partner window opens on.
void partnerEditorShowTab(int tab);
// The names of the tabs the last partner document drew (the proof: the DNA pairs are the "Pair / DNA" tab of the partner).
std::vector<std::string> partnerEditorTabs();
// Picks link `index` of the last opened partner document as a click on its list does: its editor is the Inspector's selection (the proof). False when there is no such link.
bool partnerEditorSelectLink(int index, const StageBrowser &b);
// The form picked in the Techniques tab is the Inspector's selection: the proof clicks form `index` (of the forms the tab lists) and reads which one the Inspector holds.
void partnerEditorSelectForm(int index);
bool partnerEditorFormSelected(std::string &form);

// For the proof (W35d): the Techniques tab's edits of a form's technique slots without drawing. Sets slot `slot` (the row of the form's technique references) of the
// own form `form` ("<mod>:<key>") of `mod` to `tech` ("" keeps the original's), opening the form's record the way the tab does; false with the reason.
bool partnerEditorFormSetTech(const std::string &mod, const std::string &form, int slot, const std::string &tech, const ContentIndex &ix, std::string &why);
// Whether a form record edited that way is not saved yet, and the Save of the window's write of them.
bool partnerEditorFormsChanged();
bool partnerEditorSaveForms(std::string &why);

// Opens a wizard for `mod`: kind 0 "New partner pack", 1 "New enemy". The wizard writes its files itself; the caller then rebuilds the index (partnerEditorTakeChange).
void partnerWizardRequest(const std::string &mod, int kind);
// For the screenshots: the open partner wizard starts with this base partner ("dw3:partner/3") and name already chosen.
void partnerWizardPreset(const std::string &base, const std::string &name);
// For the screenshots and the proof: opens the wizard on a thing it already made, showing its checklist ("partner pack": `key` is the partner's key).
void partnerWizardShow(const std::string &mod, int kind, const std::string &key, const std::string &team);
// What the editor or a wizard changed on disk: the caller rebuilds the content index (scanStages) and, when `open` is set, opens that entry's form.
struct PartnerChange {
    std::string mod, key;
    int open = 0; // 0 none, 1 partner form, 2 team form, 3 Digimon form
};
bool partnerEditorTakeChange(PartnerChange &out);

#endif
