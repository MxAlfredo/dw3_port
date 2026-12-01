// The technique document (W38e, S28): everything about one technique in one place, a tab of the Battle workspace. Its sections are Stats (the record's form: the editor of
// record_editor.cpp draws it through `stats`), Script (the rows, the timeline and the editor of the Digimon's own copy), Player (the script played on a Digimon, in 3D, with a
// battle stage), Fit ("who can play it as it is") and Used by (the Digimon that list it). The sections after Stats work on a caster, a Digimon picked above the tabs: the first that
// uses the technique, or any fighter of the game ("Try it on"). Every place that opens a technique opens this document (recordEditorRequest).
#ifndef DW3_STUDIO_TECH_DOC_H
#define DW3_STUDIO_TECH_DOC_H

#include <functional>
#include <string>
#include <vector>

struct StageBrowser;

// Draws the sections of the technique `key` of `source` ("" = the original game) inside the document window `id`; `stats` draws the first section. Call every frame the tab is shown.
void techDocDraw(const std::string &id, const std::string &source, const std::string &key, const StageBrowser &b, const std::function<void()> &stats);
// The document closed: stops its player and frees what it holds.
void techDocClose(const std::string &id);
// The script the document has open: whether it has unsaved edits, the write of them, and dropping them (the file is read again). The document's dirty "*", Save and Revert cover them.
bool techDocScriptDirty(const std::string &id);
// Edit > Undo and Redo while the technique document has the focus: they step through the script's edits.
bool techDocCanUndo(const std::string &id);
bool techDocCanRedo(const std::string &id);
void techDocUndo(const std::string &id);
void techDocRedo(const std::string &id);
bool techDocSaveScript(const std::string &id, std::string &why);
void techDocRevertScript(const std::string &id);
// For the proof: the Script section's "Copy and edit" on the picked caster; false when it has nothing to copy (an original, or it has its own file already).
bool techDocCopyScript(const std::string &id, const StageBrowser &b);
// The names of the sections the document drew in its last frame, in order (the proof).
std::vector<std::string> techDocSections(const std::string &id);
// The section the next frame brings forward (the proof and the screenshots): 0 Stats, 1 Script, 2 Player, 3 Fit, 4 Used by.
void techDocShowSection(const std::string &id, int section);
// The Digimon the document found that use the technique, and whether its player runs (the proof).
int techDocCasterCount(const std::string &id);
bool techDocPlayerActive(const std::string &id);
// Whether the document's built caster (what its player draws) is still safe to draw (the proof: other players stopping must not free it). True when it has none.
bool techDocCasterLive(const std::string &id);
// Picks the n-th of those casters (the proof and the screenshots).
void techDocPickCaster(const std::string &id, int index);

#endif
