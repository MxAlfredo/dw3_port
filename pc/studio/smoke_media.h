// The headless proofs of W6: --studio-test-texts (the game's texts: files and lines read from the export, the mod's lines written in overlay-v1 and read back with the
// game's reader and encoder, the box check per kind, the control-code chips) and --studio-test-audio (sounds and movies: a WAV or AVI of the test's own checked by the
// loader's code, written into a mod, refused with the loader's words when wrong, the previous file kept). Each prints "studio: ... script ok". False with a reason in err.
#ifndef DW3_STUDIO_SMOKE_MEDIA_H
#define DW3_STUDIO_SMOKE_MEDIA_H

#include <functional>
#include <string>

#include "stage_browser.h"

bool runTextsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);
bool runAudioTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

#endif
