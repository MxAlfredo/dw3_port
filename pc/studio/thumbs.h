// Small pictures for the pickers: PNGs read through core/png_read into GL textures, kept in a cache and loaded a few at a time
// as rows scroll into view (call thumbsBeginFrame once a frame, then thumbGet for each picture that is drawn).
#ifndef DW3_STUDIO_THUMBS_H
#define DW3_STUDIO_THUMBS_H

#include <string>

struct Thumb {
    unsigned tex = 0; // a GL texture; 0 until loaded
    int w = 0, h = 0;
    bool failed = false; // the file is not there or is not a PNG the reader takes: the picker shows a blank
};

void thumbsBeginFrame();
// The picture of `path`, loading it when the frame's budget allows; null while it is still waiting (or when path is empty).
const Thumb *thumbGet(const std::string &path);
int thumbsPending();       // asked for, not loaded yet, since the last thumbsBeginFrame
int thumbsLoaded();        // pictures in the cache
void thumbsFree();         // with the GL context still current

#endif
