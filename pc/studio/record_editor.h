// The item and technique forms' windows (World Editor W2a): the record editor (a large dialog opened from an entry of the Mods panel, like the table
// editor) and the "New item..." / "New technique..." dialog. The model is records_model.h's.
#ifndef DW3_STUDIO_RECORD_EDITOR_H
#define DW3_STUDIO_RECORD_EDITOR_H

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

// Asks for the editor on `key` of `source` ("" = the original game, read-only). Drawn by the next drawRecordEditor.
void recordEditorRequest(const std::string &source, ContentType type, const std::string &key);
// Loads a PNG into the card form's face import area once the form is open (the screenshots show the original and the reduced picture side by side).
void recordEditorLoadFace(const std::string &path);
// Draws the dialogs when they are open; call it every frame from a window (the Inspector).
void drawRecordEditor(const StageBrowser &b);
// True while the editor is open (the screenshot waits for it).
bool recordEditorIsOpen();

// W35d: the technique rows of a Digimon form's record (the same table the form's own editor draws: the original's value, the mod's, a searchable list by name),
// to show inside another window. It only edits `d` in memory; the caller saves it (RecordDoc::save). `error` receives the reason of a pick the loader refused.
void recordEditorRefsTable(RecordDoc &d, const StageBrowser &b, std::string &error);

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
