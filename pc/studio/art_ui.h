// The art documents of the World Editor (W5, ADR-020; one tab per item since W38e), in the centre of Media. An "import" document is the one flow every art kind shares
// (art_import.h: pick a PNG, check it against the kind's loader, preview your picture, the fitted one and the reduced one, write it where the loader reads it); a
// sprite document edits a field sprite's sprite.json (frames, timing) with a live animated preview; a training document edits a partner's training.json with a
// timeline. Opening what is already open brings its tab forward. The models are art_import.h's and anim_model.h's.
#ifndef DW3_STUDIO_ART_UI_H
#define DW3_STUDIO_ART_UI_H

#include <string>
#include <vector>

#include "art_import.h"

struct StageBrowser;

enum class ArtTab { Import = 0, Sprite = 1, Training = 2 };

// A new blank import document for `mod` (the "+" menu's "Art"). Drawn by the next drawArtEditor.
void artEditorRequest(const std::string &mod);
// Presets for the screenshots and the proof: an import tab with a kind and a picture loaded, a sprite or a training open (`what` is the sprite's folder name, or
// "<partner>/<training>"). `key` and `sub` (when given) replace the plausible names of the preset, e.g. an original partner's folder to see its picture.
void artEditorShowImport(const std::string &mod, ArtKind kind, const std::string &pngPath, const std::string &key = "", const std::string &sub = "");
void artEditorShowAnim(const std::string &mod, ArtTab tab, const std::string &what);
// W27: opens the Art window on one of the game's own sprites (data/sprites/<name>/) read-only: frames, animations and a live preview, no Save. The sprite is read through
// the same parser the editor uses for a mod's sprite.json.
void artEditorViewOriginalSprite(const std::string &name);
// What the read-only view holds: false when no original sprite is open; else its folder name and how many frames and animations were read (for the proof).
bool artEditorViewState(std::string &name, int &frames, int &clips);
// What the import form holds right now (for the proof): the mod, the kind and the target key a click or a button asked for; false when no import was asked for.
bool artEditorImportAsked(std::string &mod, ArtKind &kind, std::string &key, std::string &sub);
// The document ids (documents.h) of a mod's sprite and of a game sprite opened read-only, and of every art document that is open: for the proof.
std::string artEditorSpriteId(const std::string &mod, const std::string &sprite);
std::string artEditorOriginalId(const std::string &sprite);
std::vector<std::string> artEditorOpenIds();
// A step of the open animation, or a frame of the sprite, picked: the Inspector's selection (the proof's click). False when the document has no such step or frame.
bool artEditorSelectStep(const std::string &id, int step);
bool artEditorSelectFrame(const std::string &id, int frame);
void drawArtEditor(const StageBrowser &b); // every open art document (tabs in the centre of Media); call it once a frame from the main loop
bool artEditorIsOpen();

#endif
