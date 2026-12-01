// The documents (W38d, S28): the editors of records, partners, tables, art, texts, sounds and DNA pairs are tabs in the centre of their workspace (Characters, Data or Media), like the 3D
// documents of Battle, not windows over everything. This file is the shell they share: the tab (title "<kind>: <name>", a "*" while there are unsaved changes, a close button), the toolbar
// (Save, Revert, what the editor adds), the question when a document with unsaved changes closes or the Studio quits, Ctrl+S on the focused document and the list of what is open.
// The editors keep their own content; each one calls documentBegin every frame for every document it has open (also while its workspace is not the current one: it is then listed but not drawn).
#ifndef DW3_STUDIO_DOCUMENTS_H
#define DW3_STUDIO_DOCUMENTS_H

#include <functional>
#include <string>
#include <vector>

#include "workspaces.h"

struct DocumentSpec {
    Workspace workspace = Workspace::Data;
    std::string id;     // unique and stable for the thing it edits ("record:<source>:<key>")
    std::string title;  // "Item: Healing Pill" (translated); the shell adds the "*"
    bool dirty = false;
    std::function<bool(std::string &why)> save; // writes it; empty for a read-only document
    std::function<void()> revert;               // goes back to what is on disk; empty for none
};

enum class DocumentFrame { Hidden, Shown, Closed };
// Lists the document and, when its workspace is current, begins its tab. Shown: draw the body, then documentEnd(). Hidden: nothing to draw (another workspace, or the tab is behind another).
// Closed: the user closed it (or confirmed the question): free what it holds. A document with unsaved changes never closes without the question.
DocumentFrame documentBegin(const DocumentSpec &spec);
void documentEnd();
// The row at the top of a document: Save, Revert, what `extra` draws (the editor's own buttons), then `status` (the last Save's result, in the colour of `statusOk`).
void documentToolbar(const DocumentSpec &spec, const std::string &status, bool statusOk, const std::function<void()> &extra = nullptr);
// Brings the document's tab to the front the next time it is drawn (opening what is already open does this).
void documentFocus(const std::string &id);
// The editor dropped the document by itself (what it shows was deleted: nothing is left to save): forgets its tab, without the question.
void documentForget(const std::string &id);

// Once a frame, at the start and (documentsDraw) after every editor: the registry of the frame and the questions.
void documentsBeginFrame();
void documentsDraw();
// Ctrl+S: saves the focused document and returns true; false when no document has the focus (the Studio then saves the stage).
bool documentsHandleSave();
// Saves the document that has the focus (the proof's Ctrl+S). False with the reason when none has it or it could not be saved.
bool documentsSaveFocused(std::string &why);
std::string documentsFocusedId();
// File > Save all: saves every document with unsaved changes; false with "<title>: <reason>" for the first that could not be (the ones after it stay unsaved).
bool documentsSaveAll(std::string &why);
// File > Save and Revert on a document by id (the menus cannot use the focused one: an open menu has the focus): Revert goes back to what is on disk; false when there is nothing to revert.
bool documentsSave(const std::string &id, std::string &why);
bool documentsRevert(const std::string &id);

// The open documents: ids (the ones documentBegin was given last frame), optionally of one workspace; whether the tab of `id` is open, shown and its dirty flag.
std::vector<std::string> documentsOpen();
std::vector<std::string> documentsOpenIn(Workspace w);
// Whether a document of this workspace has been listed in THIS frame (call after the editors drew: a document that opened this frame counts, one that closed does not).
bool documentsListedIn(Workspace w);
bool documentsIsOpen(const std::string &id);
bool documentsIsShown(const std::string &id);
bool documentsIsDirty(const std::string &id);
bool documentsAnyDirty();
// The tab that is in front of the others in the centre of this workspace ("" when none).
std::string documentsFrontIn(Workspace w);
// Closes the document as its tab's close button does: at once when nothing is unsaved, else the question comes up.
void documentsRequestClose(const std::string &id);
enum class DocumentAnswer { Save, Discard, Cancel };
// The answer to the question of a document that closes (what its three buttons do); false with the reason when Save failed (the question stays up).
bool documentsAnswer(DocumentAnswer a);
// The answer to the question of quitting with unsaved documents; Save all or Discard let the Studio quit (documentsTakeQuitGo).
bool documentsAnswerQuit(DocumentAnswer a);
// What closing asked (the proof): the id of the document whose "Unsaved changes" question is up, "" when none.
std::string documentsQuestion();

// Quit: with unsaved documents it asks (Save all / Discard / Cancel). documentsTakeQuitGo is true once, when the question was answered Save all (and it worked) or Discard.
void documentsAskQuit();
bool documentsQuitAsked();
bool documentsTakeQuitGo();

#endif
