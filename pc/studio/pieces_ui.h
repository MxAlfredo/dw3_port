// The Pieces tool of the Map panel (W8b): a palette of the piece library and the objects of the original stages, placed with a click; on an original stage
// the same tool saves a dragged region as the modder's own piece. See pieces.h for what a piece is.
#ifndef DW3_STUDIO_PIECES_UI_H
#define DW3_STUDIO_PIECES_UI_H

#include <memory>
#include <string>

#include "edit_history.h"
#include "pieces.h"
#include "stage_view.h"
#include "tool_input.h"

// The options bar of the tool: the chosen piece or object as a chip that opens the palette, the hint and the last notice.
void piecesToolOptions(StageView &v);
// The Pieces tool's one-line hint, for the Map's status bar.
const char *piecesToolHint(const StageView &v);
// Click places the chosen piece or object (Del removes the piece under the cursor); on an original stage a drag saves a region as a piece.
void piecesToolInput(StageView &v, const MapMouse &m);
// The ghost of what a click would place, and the placed piece under the cursor.
void piecesToolDraw(const StageView &v, ImDrawList *dl, const MapMouse &m);
// --studio-shot-pieces <piece id>: chooses the tool, places that piece in the middle of the stage and opens the palette, for the screenshot.
void piecesShotRequest(const char *pieceId);
// What the Assets browser (asset_grid.cpp) shares with the tool. The pictures of a piece and of an object variant, fitted in the box [a, b] (`frame` >= 0 overrides the object's frame, for an
// animation); the tool's own command for a piece with the cursor in its middle (moved to fit the map); and choosing a piece or an object in the tool (it becomes the Pieces tool's choice).
void piecesDrawPieceArt(ImDrawList *dl, const PieceDef &p, ImVec2 a, ImVec2 b);
void piecesDrawObjectArt(ImDrawList *dl, const ObjectVariant &o, ImVec2 a, ImVec2 b, int frame = -1);
std::unique_ptr<EditCommand> piecesPlaceCommand(const StageView &v, const PieceDef &p, int mx, int my, std::string &why);
void piecesToolChoosePiece(const std::string &id);
void piecesToolChooseObject(const ObjectVariant &o);
std::string piecesToolChosenPiece(); // the id of the chosen piece; empty when an object is chosen

// The thumbnail of a piece is drawn again the next time it is shown (its cut-out changed or the piece was replaced).
void piecesForgetThumb(const std::string &id);

// With the GL context still current.
void piecesFree();

#endif
