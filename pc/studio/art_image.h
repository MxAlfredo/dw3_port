// The picture reducer every art import shares (World Editor W5, ADR-020; born as the card face quantiser of W2b): any picture becomes the indexed picture a
// loader reads. It is cut to the target's proportions (or stretched), resized to the target size (area average; nearest when enlarged), each colour is cut to the
// 5 bits a channel the game's palettes keep (so the preview is what the game draws), and when more colours remain than the kind allows a median cut picks the
// palette. Colour 0 is the transparent one (when the source has transparency, or always with `reserveClear` for the kinds whose loader reads index 0 as
// transparent). Nothing here reads the game: it works on the pictures given.
#ifndef DW3_STUDIO_ART_IMAGE_H
#define DW3_STUDIO_ART_IMAGE_H

#include <cstdint>
#include <string>
#include <vector>

// A picture as read from a PNG: RGBA, 8 bits a channel.
struct FaceSource {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

// What the loader of a kind asks for.
struct ArtTarget {
    int w = 0, h = 0;          // the size of the result
    int maxColours = 256;      // palette entries, colour 0 included
    bool crop = true;          // cut the edges to keep the proportions (else the picture is stretched to w x h)
    bool reserveClear = false; // colour 0 is always the transparent one (the loader reads index 0 as clear)
};

// The reduced picture: w*h palette indices and the palette (rgb triplets; index 0 transparent when `transparent`).
struct ArtImage {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    std::vector<uint8_t> rgb;
    bool transparent = false;
    int colors = 0;        // palette entries used
    int sourceColors = 0;  // distinct 5-bit colours in the resized picture (before the palette was cut)
    int srcW = 0, srcH = 0;
    bool cropped = false, resized = false;
    std::vector<uint8_t> resizedRgba; // the picture at w x h in full colour, before the palette was cut (the "imported" preview)
};

// Reduces `src` to `target`. Never fails for a picture with pixels.
bool artReduce(const FaceSource &src, const ArtTarget &target, ArtImage &out, std::string &why);
// The picture as an indexed PNG (`depth` 4 needs 16 colours or fewer, else 8; tRNS for a transparent colour 0).
bool artEncodePng(const ArtImage &img, int depth, std::vector<uint8_t> &png, std::string &why);
// The picture as RGBA (w*h*4), for the preview and the proof.
std::vector<uint8_t> artRgba(const ArtImage &img);
// How many different 5-bit colours the opaque pixels of a picture have, at its own size (what a palette would have to hold).
int artDistinctColours(const FaceSource &src);

#endif
