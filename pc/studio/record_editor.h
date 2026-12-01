// The item and technique forms' windows (World Editor W2a): the record editor (a large dialog opened from an entry of the Mods panel, like the table
// editor) and the "New item..." / "New technique..." dialog. The model is records_model.h's.
#ifndef DW3_STUDIO_RECORD_EDITOR_H
#define DW3_STUDIO_RECORD_EDITOR_H

#include <functional>
#include <string>

#include "content_index.h"

struct StageBrowser;
class RecordDoc;

// The name of a technique (tech) or item reference as the forms show it ("Fire Blast  (dw3:tech/12)"), and the searchable list that picks one; shared with the
// partner form, which names the items of its equipment the same way.
std::string recordRefTitle(const ContentIndex &ix, bool tech, const std::string &text);
bool recordRefList(const ContentIndex &ix, bool tech, bool optional, char *search, size_t cap, std::string &picked);

// The searchable list of original fighters behind a button that shows the current one (by name), used by the Digimon form's donors and the model editor's
// template and effects donors. noneLabel: what the empty value is called on the button (nullptr: "none"). kind: -1 any fighter, 0 enemies, 1 partner forms. True when one was picked: `picked` is its number as text ("" = none).
bool recordFighterPicker(const char *id, const ContentIndex &ix, int kind, const std::string &currentId, bool allowNone, const char *noneLabel, float width, std::string &picked);

// Opens the record `key` of `source` ("" = the original game, read-only) as a document of its workspace, or brings its tab forward when it is open already. Drawn by the next drawRecordEditor.
void recordEditorRequest(const std::string &source, ContentType type, const std::string &key);
// Opens the technique `ref` ("dw3:tech/12" or "<mod>:<key>") as its document (tech_doc.h): the one call every place that shows a technique makes (a Digimon's slot, the Techniques dock, a row).
void recordEditorOpenTech(const std::string &ref);
// W36a: the record `key` ("<mod>:<name>") of `mod` was deleted: closes its form when it is the open one (nothing to save).
void recordEditorCloseFor(const std::string &mod, const std::string &key);
// Loads a PNG into the card form's face import area once the form is open (the screenshots show the original and the reduced picture side by side).
void recordEditorLoadFace(const std::string &path);
// The document id (documents.h) of the record: for the proof, which asks whether it is open and shown.
std::string recordEditorId(const std::string &source, ContentType type, const std::string &key);
// For the proof: makes the open document `id` have a change that is not saved (the first field that takes its value plus one). False when it is not open or is read-only.
bool recordEditorTestEdit(const std::string &id);
// Draws the open documents (one tab per record, in the centre of Characters or Data) and the "New ..." dialog; call it once a frame from the main loop.
void drawRecordEditor(const StageBrowser &b);
// True while the editor is open (the screenshot waits for it).
bool recordEditorIsOpen();
// The technique slot picked in a table of slots is the Inspector's selection: the proof clicks slot `ref` of the next table that has it, and reads what the Inspector holds.
void recordEditorSelectSlot(int ref);
bool recordEditorSlotSelected(std::string &slot, std::string &title);

// W35d: the technique rows of a Digimon form's record (the same table the form's own editor draws: the original's value, the mod's, a searchable list by name),
// to show inside another window. It only edits `d` in memory; the caller saves it (RecordDoc::save). `error` receives the reason of a pick the loader refused.
// W37d: `note` (may be empty) draws one more column, "Plays here", for each technique row: it is called with the row's index inside the table's cell.
void recordEditorRefsTable(RecordDoc &d, const StageBrowser &b, std::string &error, const std::function<void(int ref)> &note = nullptr);

// Opens the "New ..." dialog for `mod`: pick a base (searchable list with the game's names), give the key, Create.
void recordNewRequest(const std::string &mod, ContentType type);
// What the dialog asked for; the caller makes it (so the lists the panel walks do not change under it) and then opens the editor.
struct RecordNewPick {
    std::string mod, key;
    ContentType type = ContentType::Item;
    int baseId = 0;
};
bool recordNewTake(RecordNewPick &out);

#endif
