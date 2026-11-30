// The selection editor of "Save as piece" (W15b): the art of an original stage's background zoomed, a checkerboard behind what is not selected, and the tools to choose pixels
// (rectangle, lasso, brush, eraser, magic wand). With the selection comes a summary of what stands inside it (floor cells, slots, objects, kick trees, characters) to tick before
// saving. The logic is pieces_select.h; this is the window. It is also "Edit cut-out..." of the modder's own pieces.
#ifndef DW3_STUDIO_PIECES_SELECT_UI_H
#define DW3_STUDIO_PIECES_SELECT_UI_H

#include <string>

#include "pieces.h"
#include "stage_view.h"

// W15f: the editor always holds the WHOLE original stage (pan with the middle button or Space + drag, zoom with the wheel; the tools work anywhere), and the piece is the bounding box of
// the selection. It reads the stage's own copy of the original (not the one on the Map), so it opens from any stage, or from none.
// Opens the editor on the whole original stage `stage`; `start` (may be null) is a rectangle selected to begin with, and the view is brought to it. False with a reason when the stage's
// picture is not available (it comes from the player's disc).
bool pieceEditorOpenStage(int stage, const PRect *start, std::string &why);
// What the drag of a rectangle on the Map gives: the same editor with that rectangle selected.
void pieceEditorOpenCapture(int stage, const PRect &region);
// The 192 x 192 rectangle around the map point (x, y) of the original stage, kept inside the picture: the start of "Create a piece from here...".
PRect pieceEditorRectAround(int stage, int x, int y);
// The stage picker ("New piece..."): the original stages with a search; picking one opens the editor on it.
void pieceEditorOpenPicker();
bool pieceEditorPickerOpen();
bool pieceEditorPickStage(int stage, std::string &why);
// Opens the editor on the cut-out of one of the modder's own pieces (not a starter piece); false with a reason when it cannot.
bool pieceEditorOpenCutout(const PieceDef &mine, std::string &why);
// Draws the picker and the window (call every frame, outside the panels; `v` is the stage in view, or null, and only paces the screenshots).
void pieceEditorDraw(const StageView *v);
bool pieceEditorIsOpen();
void pieceEditorClose();
// The name and category (index into Drops, Ladders, Stairs, Bridges, Buildings, Props) of the piece being saved.
void pieceEditorSetName(const char *name, int category);
// What the Save button does: saves the piece to the modder's file, chooses it in the Pieces tool and shows the Assets dock on Mine. False with a reason (and the editor stays open).
bool pieceEditorSave(std::string &err, std::string *newId);
// What the editor holds, for the headless proof. The selection's bounds are in the stage's pixels.
struct PieceEditorState {
    bool open = false, cutout = false, hasSel = false;
    int stage = 0, w = 0, h = 0;
    PRect region, selBounds;
    size_t selCount = 0;
};
PieceEditorState pieceEditorState();
// What the last save said (cleared when read) and whether it failed.
std::string pieceEditorTakeNotice(bool *bad);
// The screenshots: opens the editor on the arena of stage 330 in the phase "empty", "selection", "full" (the whole stage, nothing selected), "here" (the right-click start) or "picker".
void pieceEditorShot(const char *phase);
// With the GL context still current.
void pieceEditorFree();

#endif
