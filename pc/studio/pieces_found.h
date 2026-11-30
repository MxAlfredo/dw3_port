// "Found in the game" (W10b slice B): pieces recognised from the originals' own data. A dedicated scan reads, per exported stage, only stage.json (the slots), triggers.png (their strips) and
// floor.png (the floor around them); nothing is stored: a piece is a region of that stage's background with "floorFromArt", so placing it copies the exact floor cells and brings its slots
// (pieces.h). Detection is deliberately limited to what is reliable (docs/modding/map-rules.md, "Piezas encontradas en el juego"):
//   - a ladder: a climb-down slot paired with the nearest climb-up of the same arg below it (the pairing pieceFromOriginal uses);
//   - a drop: a "drop" slot with a trigger strip.
// The region is the strip(s) padded by kFoundPad px, then grown while slope cells (floor values 2-7, 18-22) touch its border, capped at kFoundMaxSide px, clamped to the map. Ramps, ledges, bridges
// and shore are not detected (deferred until a detection is proven). Only exact duplicates (same stage and region) are dropped.
#ifndef DW3_STUDIO_PIECES_FOUND_H
#define DW3_STUDIO_PIECES_FOUND_H

#include <vector>

#include "pieces.h"

constexpr int kFoundPad = 16, kFoundMaxSide = 256;

// The candidates, scanned once per Studio run on the first call (the scan is a second or two); ids "found-s<stage>-<ladder|drop>-<n>", categories "ladders" / "drops", never builtin.
const std::vector<PieceDef> &piecesFound();
// The candidate with this id when the scan has already run; null otherwise (never triggers the scan).
const PieceDef *piecesFoundFind(const std::string &id);
// The place the candidate comes from ("s330  Central Park"), for the grid's headers.
std::string piecesFoundPlace(const PieceDef &p);

#endif
