// The kick tree: the picture the game draws at every hidden spot (frame 56 of the field's common sprite sheet, FIELD/FIELDCOM entry 0),
// composed from the pieces of the export's images/field/fieldcom/02_00.png + .json. See kick_tree.cpp.
#ifndef DW3_STUDIO_KICK_TREE_H
#define DW3_STUDIO_KICK_TREE_H

#include <cstdint>
#include <string>
#include <vector>

#include "stage_view.h"

struct KickTreeImage {
    int w = 0, h = 0;
    int originX = 0, originY = 0; // the spot's point inside the picture (the roots of the tree)
    std::vector<uint8_t> rgba;    // w * h * 4
    int pieces = 0;               // pieces of the frame that were placed
};

// Composes the picture from `dataDir` (the export's data folder) on the CPU. False with a reason when the export lacks the sheet.
bool kickTreeCompose(const std::string &dataDir, KickTreeImage &out, std::string &why);

// One frame of the field's common sprite sheet (FIELDCOM entry 0: the balloons, the exit arrows, the player icon...), composed on the CPU from 02_00.png + .json with the
// frame's true palette rows. The point of the picture is the frame's origin. False with a reason when the export lacks the sheet or the frame has no piece.
bool fieldComFrameCompose(const std::string &dataDir, int frame, KickTreeImage &out, std::string &why);

// A piece of a picture: w x h RGBA (alpha 0 is transparent) placed at (dx, dy) from the picture's point. composePieces lays the list in order into one picture.
struct PlacedPiece {
    int w = 0, h = 0, dx = 0, dy = 0;
    std::vector<uint8_t> rgba;
};
void composePieces(const std::vector<PlacedPiece> &list, KickTreeImage &out);

// A frame of a stage's object sheet (ADR-021: objects of any original sheet), composed from <dataDir>/stages/s<sheet>/objects/ (objects.json and its piece PNGs). The point
// of the picture is the object's x, y. False with a reason when the export lacks the sheet or the frame has no piece.
bool stageFrameCompose(const std::string &dataDir, int sheet, int frame, KickTreeImage &out, std::string &why);

struct KickTree {
    unsigned tex = 0; // a GL texture
    int w = 0, h = 0, originX = 0, originY = 0;
};

// The picture as a texture (made on first use); null while the export has no sheet (the map then shows a plain marker).
const KickTree *kickTree();
// The same as a texture for one frame of one sheet, made on first use and kept; null when it cannot be composed (retried now and then, not every frame).
const KickTree *stageFrameTexture(int sheet, int frame);
// The same as a texture for a frame of the common sheet, made on first use and kept; null when it cannot be composed.
const KickTree *fieldComFrameTexture(int frame);
void kickTreeFree(); // with the GL context still current (frees the frame textures too)

#endif
