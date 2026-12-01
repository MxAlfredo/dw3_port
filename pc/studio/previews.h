// 2D and 3D previews where a form or a list only had text (World Editor W28, S21): the model a Digimon, enemy or partner form would show (its own, by reference,
// its base's or an original fighter's), a partner's portrait, icon and first field frame (the mod's file, else the base's: the loader falls back file by file),
// an encounter's enemies and a menu screen's first piece. The resolvers are plain functions (the proof calls the same ones the forms do); the drawing keeps the
// cost low: ONE live 3D view at a time (it frees itself the frame after nobody draws it) and every other picture is a static snapshot kept in a small cache.
#ifndef DW3_STUDIO_PREVIEWS_H
#define DW3_STUDIO_PREVIEWS_H

#include <cstdint>
#include <string>
#include <vector>

// Where a preview's model comes from.
enum class PreviewSource { None, Own, ByReference, Base, Original };

struct PreviewModel {
    bool ok = false;
    PreviewSource source = PreviewSource::None;
    int fighter = -1;           // the original fighter whose model it is (by reference: the model's; Base: the base's); -1 for an own model
    std::string id;             // what the caches key on
    std::string label;          // "Its own model", "Model of fighter 3 (by reference)"...
    std::string why;            // when !ok
    std::vector<uint8_t> blob;  // the baked archive (model_view.h)
};

// The model of an original fighter ("dw3:digimon/<id>"): the exported folder baked the way the game bakes it.
bool previewModelOfOriginal(int fighter, PreviewModel &out);
// The model of a Digimon of `mod` (key without "<mod>:"): its own model/ folder or its donors; with none, its base's original. `partner`: the facet that decides the required slots.
bool previewModelOfModDigimon(const std::string &mod, const std::string &key, bool partner, PreviewModel &out);
// A Digimon reference as a file writes it: "dw3:digimon/<id>", "<mod>:<key>", or a bare key of `defaultMod`.
bool previewModelOfRef(const std::string &ref, const std::string &defaultMod, bool partner, PreviewModel &out);

// What a partner shows: the portrait, icon and first field frame, each the mod's own file or, when the mod brings none, the base original's.
struct PreviewArtFile {
    std::string path;     // empty: no such picture anywhere
    bool fromBase = false; // the base's file stands in
};
struct PreviewPartnerArt {
    PreviewArtFile portrait, icon, field;
    std::string baseFolder; // the original partner's folder the fallbacks read ("agumon"); empty when none
};
// `modDir` empty: an original partner (every file is its own, nothing falls back). `key`: the partner's folder name in the mod. `baseFolder`: the original it falls back to.
PreviewPartnerArt previewPartnerArt(const std::string &modDir, const std::string &key, const std::string &baseFolder);
// The original partner folder a base reference names ("dw3:partner/3" -> "agumon"); empty when it names none.
std::string previewBaseFolder(const std::string &baseRef);
// The "base" of <modDir>/partners/<key>/partner.json ("dw3:partner/3"); empty when the file has none.
std::string previewPartnerBase(const std::string &modDir, const std::string &key);
// The partner's pictures side by side (portrait, icon, first field frame), each captioned with where it comes from ("this mod" / "from agumon"); `box` pixels a side.
// `art` as previewPartnerArt returns it.
void previewPartnerPictures(const PreviewPartnerArt &art, float box);
// The lowest numbered PNG of a folder (the first field frame, a menu screen's first piece); empty when there is none.
std::string previewFirstPng(const std::string &dir);

// ---- drawing (ImGui + GL; everything is lazy and released) ----

// Call once a frame (it frees what nobody drew the frame before).
void previewBeginFrame();
// The live view: a combo to play the rest pose (slowly turning), idle, hit, KO and victory, and the canvas. `ref` as previewModelOfRef takes it.
void previewLive(const std::string &ref, const std::string &mod, bool partner, float height);
// A static picture of the model's rest pose in a square of `size` pixels (nothing is built until it is drawn; a few load per frame). False while it is not ready or has no model.
bool previewStatic(const std::string &ref, const std::string &mod, bool partner, float size);
// A picture file in a box (thumbGet); `caption` under it. False when there is no file.
bool previewImage(const std::string &path, float box);
// An encounter's enemies in one row: each one's model at rest in a square of `size` pixels with its line as the tooltip (`refs` and `lines` are the encounter's
// enemyRefs and members; an enemy whose model is unknown shows an empty square).
void previewEnemyStrip(const std::vector<std::string> &refs, const std::vector<std::string> &lines, const std::string &mod, float size);
void previewFreeAll();

// ---- for the proof ----
struct PreviewStats {
    bool liveOpen = false;
    std::string liveId;
    int liveTriangles = 0; // the triangles of the live view's current pose
    int statics = 0;       // static snapshots held
};
// Opens the live view as the first draw would (no ImGui); the counts after it.
bool previewLiveOpen(const std::string &ref, const std::string &mod, bool partner);
PreviewStats previewStats();
// Builds the static snapshot of a model now (the cache the lists draw from) and says how many triangles it has (0: none).
int previewStaticTriangles(const std::string &ref, const std::string &mod, bool partner);
// How many triangles the rest pose of the model shows (0: none).
int previewRestTriangles(const PreviewModel &m);

#endif
