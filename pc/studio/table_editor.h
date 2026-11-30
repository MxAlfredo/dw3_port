// The table editor's window (World Editor W1b): a large dialog opened from a table of the Mods panel. Left, the rows (with the game's names for
// them); right, the picked row's fields with the original value, the mod's change (a number, "*k", "+k" or "-k"), the result the game will use and
// the field's range checked as you type; list fields (the shops' stock) as items to add and remove. The model is table_model.h's.
#ifndef DW3_STUDIO_TABLE_EDITOR_H
#define DW3_STUDIO_TABLE_EDITOR_H

#include <string>

struct StageBrowser;

// Asks for the editor on the table of `source` ("" = the original game, read-only), optionally with `rowKey` picked. Drawn by the next drawTableEditor.
void tableEditorRequest(const std::string &source, const std::string &table, const std::string &rowKey = "");
// Draws the dialog when it is open; call it every frame from a window (the Inspector).
void drawTableEditor(const StageBrowser &b);
// True while the dialog is open (the screenshot waits for it).
bool tableEditorIsOpen();

#endif
