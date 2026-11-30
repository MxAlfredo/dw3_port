// The card face import (World Editor W2b, ADR-020): any PNG becomes the card face the game reads, a 32x32 indexed picture of at most 256 colours
// (shim/card_ext.c: cards/<key>/face.png). The picture is cut to a centred square, resized to 32x32 (area average; nearest when enlarged), each colour
// is cut to the 5 bits a channel the game's palette keeps (so the preview is what the game draws), and when more than 256 colours remain a median cut
// picks the palette (colour 0 is the transparent one when the source has transparency). Nothing here reads the game: it works on the pictures given.
#ifndef DW3_STUDIO_CARD_FACE_H
#define DW3_STUDIO_CARD_FACE_H

#include <cstdint>
#include <string>
#include <vector>

#include "art_image.h"

constexpr int kCardFaceSize = 32;
constexpr int kCardFaceColors = 256;

// The reduced face: 32x32 palette indices and the palette (rgb triplets; index 0 transparent when `transparent`).
struct CardFace {
    std::vector<uint8_t> px;  // 32*32 indices
    std::vector<uint8_t> rgb; // colours*3
    bool transparent = false;
    int colors = 0;           // palette entries used
    int sourceColors = 0;     // distinct 5-bit colours in the resized picture (before the palette was cut to 256)
    int srcW = 0, srcH = 0;
    bool cropped = false, resized = false;
};

// Reads PNG bytes (indexed, or 8-bit RGB / RGBA) into `out`. False with a short reason.
bool cardFaceReadPng(const std::vector<uint8_t> &bytes, FaceSource &out, std::string &why);
// The same from a file on disk.
bool cardFaceLoadFile(const std::string &path, FaceSource &out, std::string &why);
// Reduces to the card face format (art_image.h's reducer with a 32x32 target and 256 colours). Never fails for a picture with pixels.
bool cardFaceReduce(const FaceSource &src, CardFace &out, std::string &why);
// The face as an indexed PNG the game's loader reads (8-bit, tRNS for a transparent colour 0).
bool cardFaceEncodePng(const CardFace &f, std::vector<uint8_t> &png, std::string &why);
// The face as RGBA (32*32*4), for the preview and the proof.
std::vector<uint8_t> cardFaceRgba(const CardFace &f);

// A GL texture of an RGBA picture (nearest filter, so pixels stay crisp); `tex` is reused when not 0. Free with cardFaceFreeTexture.
unsigned cardFaceTexture(unsigned tex, const uint8_t *rgba, int w, int h);
void cardFaceFreeTexture(unsigned &tex);

#endif
