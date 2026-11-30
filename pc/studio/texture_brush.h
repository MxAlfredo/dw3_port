// The texture brush (W5c, ADR-021): paints the stage's background with cells of an ORIGINAL stage's background by reference, and the floor under them with the value the
// original has there, so the picture and the collision match (docs/modding/map-rules.md, rule 7.1).
//
// What a stroke writes (one undoable edit, like the floor brush):
//   - "backgroundParts" entries {"stage", "from": [x, y, c, c], "to": [x, y], "repeat": [nx, ny]} (a material: {"material": "<mod>:<name>", "from": [0, 0, c, c], ...}): the cells of the stroke are cut into the fewest rectangles (a run of cells that
//     is the same source texture is ONE part with a "repeat", a block of runs too), and the entries an earlier stroke left fully under the new picture are taken out, so painting
//     over the same place twice does not grow the list. The mod keeps only numbers; the pixels come from the player's own disc when the game loads the stage (ADR-001);
//   - the stage's floor.png and floor1.png: the cells of a square taken from an original get the EXACT cells the original has under the source square (read from the player's own
//     export, ADR-021 amendment 1); a material of the mod keeps its one floor value, or the floor brush's value when chosen. "Paint floor too" off leaves the floor as it is.
#ifndef DW3_STUDIO_TEXTURE_BRUSH_H
#define DW3_STUDIO_TEXTURE_BRUSH_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "edit_commands.h"
#include "edit_history.h"
#include "stage_view.h"

// The cell sizes of the brush: divisors of the 128 px tiles the background is cut into, so a painted cell never crosses a tile border.
const std::vector<int> &textureCellSizes();

// The cell of the source background that a point picks: the stage's own grid (the cell size is the grid), kept inside the picture. False when the original's picture is not exported
// or smaller than a cell.
// A source is a square of an original stage's background, or (W16c) a MATERIAL of the mod: its whole tile, `size` px wide, with the floor value its .json names.
struct TextureSource {
    int stage = 0;
    int fx = 0, fy = 0; // the top left of the source cell
    int size = 32;      // the cell's side in pixels
    std::string material; // "<mod>:<name>" for a material (stage is then 0, fx and fy 0, size the tile's side); "" for an original's square
    int materialFloor = -1;
    bool valid() const { return stage > 0 || !material.empty(); }
};
bool textureSourceAt(int stage, int px, int py, int cell, TextureSource &out);
// The material `ref` of the mod's folder as a source (its size from the PNG, its floor from the .json). False when it is not there or cannot tile (coreMaterialRead).
bool textureSourceMaterial(const std::string &ref, TextureSource &out);

// The floor value that most of the original's floor has under the source cell, or the floor the material names; -1 when the stage's floor.png is not exported or the material has none.
int textureFloorOf(const TextureSource &src);

// One stroke: the cells (column, row) of a grid of `src.size` px painted with `src`.
struct TextureStroke {
    TextureSource src;
    std::vector<std::pair<int, int>> cells; // any order, duplicates allowed
};

// The parts a stroke needs: its cells cut into rectangles (a part is a run of the same cell with a repeat). Cells at the map's right or bottom edge that fit only in part are cut
// to fit. `mapW`/`mapH` clip the cells; the result is in drawing order.
std::vector<BgPartSpec> textureParts(const TextureStroke &s, int mapW, int mapH);

// A source from the materials library ("studio-materials:<name>", material_library.h) is copied into the stage's mod when the stroke is made (materialPlaceInMod: same name when the mod
// has none or the same picture, "-2" for another one) and the parts name the mod's copy. Undo takes the paint away; the copy stays in the mod, unused.
// floorValue of makeTextureStrokeCommand that means "copy the exact floor.png and floor1.png cells under the source of each square from the player's export" (W10a, ADR-021 am. 1).
// Only for a square of an original stage; a material keeps its one value.
const int kTextureFloorCopy = -2;
// The stroke as ONE edit: the background parts and, when floorValue >= 0, the floor of the cells (kTextureFloorCopy: the exact cells of the original, floor and floor1). Null with a reason in why when it cannot be painted: a read-only stage or a patch, a
// map with no floor, nothing under the cursor, or more parts than a stage takes (256).
std::unique_ptr<EditCommand> makeTextureStrokeCommand(const StageView &v, const TextureStroke &s, int floorValue, std::string &why);

// ---- the eraser ----
//
// Takes the picture squares under a stroke out of "backgroundParts" (not the floor: the floor brush fixes the floor; not a piece's art; not a part with a mask). A part that is only partly
// under the stroke is cut: the blocks of its repeat the stroke does not touch stay one repeat part (or several, as a rectangle of blocks), a block it touches partly is cut into the
// rectangles that remain (each keeps the source of its own place in the block). The pieces take the place of the part in the list, so what is drawn over what does not change.
struct PixelRect {
    int x = 0, y = 0, w = 0, h = 0;
};
// The parts `rects` erase, as ONE edit. Null with a reason in why when nothing is under them, the stage cannot be edited, or the result would have more parts than a stage takes (256).
std::unique_ptr<EditCommand> makeTextureEraseRectsCommand(const StageView &v, const std::vector<PixelRect> &rects, std::string &why);
// The same for the cells (column, row) of a grid of `cell` px (a stroke of the eraser).
std::unique_ptr<EditCommand> makeTextureEraseCommand(const StageView &v, const std::vector<std::pair<int, int>> &cells, int cell, std::string &why);
// The block of a picture part (a texture square, not a piece) that draws the map point (mx, my): its rectangle on the map and the part's index; false when the picture there is not
// a texture square. What "Remove texture square" of the right-click menu erases.
bool textureSquareAt(const StageView &v, int mx, int my, PixelRect *block, int *partIndex);

#endif
