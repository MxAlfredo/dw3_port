// The Art window of the World Editor (W5, ADR-020): one dialog with three tabs. "Import image" is the one flow every art kind shares (art_import.h: pick a PNG,
// check it against the kind's loader, preview your picture, the fitted one and the reduced one, write it where the loader reads it); "Sprite animation" edits a
// field sprite's sprite.json (frames, timing) with a live animated preview; "Gym training" edits a partner's training.json with a timeline. The models are
// art_import.h's and anim_model.h's.
#ifndef DW3_STUDIO_ART_UI_H
#define DW3_STUDIO_ART_UI_H

#include <string>

#include "art_import.h"

struct StageBrowser;

enum class ArtTab { Import = 0, Sprite = 1, Training = 2 };

// Asks for the window on `tab` for `mod` (the Mods panel's "New art..." and the art entries' buttons). Drawn by the next drawArtEditor.
void artEditorRequest(const std::string &mod, ArtTab tab);
// Presets for the screenshots and the proof: an import tab with a kind and a picture loaded, a sprite or a training open (`what` is the sprite's folder name, or
// "<partner>/<training>"). `key` and `sub` (when given) replace the plausible names of the preset, e.g. an original partner's folder to see its picture.
void artEditorShowImport(const std::string &mod, ArtKind kind, const std::string &pngPath, const std::string &key = "", const std::string &sub = "");
void artEditorShowAnim(const std::string &mod, ArtTab tab, const std::string &what);
void drawArtEditor(const StageBrowser &b); // call it every frame from a window (the Inspector)
bool artEditorIsOpen();

#endif
