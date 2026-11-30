// The balloons over a head and the player's icon (the "satellite"), named (W9, S5). The game has no emote system by name: its pictures are frames of the field's
// common sprite sheet (FIELD/FIELDCOM entry 0, the export's images/field/fieldcom/02_00 + .json) that two tasks draw. This file is the table of those frames with the
// names they were given after composing them with their true palette rows (see emotes.cpp for the evidence), the "scripted effects" the pickers describe, and the
// names the script editor shows for a preset's choices.
#ifndef DW3_STUDIO_EMOTES_H
#define DW3_STUDIO_EMOTES_H

#include <cstdint>
#include <string>
#include <vector>

#include "art_image.h"

// A row of FIELDSTG_triggerAnims (src/field/field_mode/data/fieldstg.c): the frames a balloon shows in turn.
struct BalloonRow {
    int row;
    int frames[4]; // -1 ends the list
    const char *name;
    int scriptStyle; // the style a script's "balloon" row gives it (0 or 1), -1 when no script can ask for it
};
const std::vector<BalloonRow> &balloonRows();

// One thing the pickers describe as a "scripted effect": a picture of the common sheet and how a script makes it appear.
struct ScriptedEffect {
    const char *name; // TR_NOOP
    const char *use;  // TR_NOOP: the "how to use" line
    int frame;        // the frame its thumbnail composes
    bool scripted;    // false: the game shows it by itself, nothing for a script to ask
    int style;        // a balloon: its row of FIELDSTG_triggerAnims = the style of a script's "balloon" row; -1 for the satellite
};
const std::vector<ScriptedEffect> &scriptedEffects();

// The words the script editor shows for a preset's choice (core/stage_vocab.h): the argument `label` ("style", "balloon", "signal") and its value.
std::string presetChoiceName(const char *label, long value);

// Composes every named frame with the true palette rows and lays them in one picture (a grid, each frame with its number) written as an RGB PNG. For the proofs and
// for looking at the frames; false with a reason when the export has no sheet.
bool emoteSheetWrite(const std::string &dataDir, const std::string &pngPath, std::string &why);

// Where a stage uses them (the Main character section's "where used"): a script row or a talk action that shows a balloon, closes one or flashes the satellite.
// The scan reads the stage.json as it is stored, so it covers new stages and patches alike.
struct EmoteUse {
    std::string stage;   // the stage's name in its mod
    std::string event;   // the event's id when the row is in an event's script, else empty
    std::string actor;   // the actor's id when it is in a talk's actions, else empty
    int row = 0;         // the 1-based place of the row in its list
    int kind = 0;        // 0 balloon, 1 balloon closes, 2 item flash of the satellite (a script row), 3 item flash (the special 0x13 of a talk)
    int style = -1;      // a balloon's picture (a row of balloonRows())
    long character = -1; // the character a balloon floats over
};
// The uses in one stage.json's text.
std::vector<EmoteUse> emoteUsesInJson(const std::string &json, const std::string &stage);
// The uses in every stage (new or patch) of a mod folder (<dir>/stages/*/stage.json), by stage name.
std::vector<EmoteUse> emoteUsesOfMod(const std::string &modDir);
// A use in words ("Balloon: red exclamation mark over character 2").
std::string emoteUseText(const EmoteUse &u);
// How many uses show this effect of scriptedEffects() (a balloon by its style; the item flash counts its two ways).
int emoteUseCount(const std::vector<EmoteUse> &uses, const ScriptedEffect &e);

// ---- a mod's own balloons (emote-v1, shim/emote_mods.h) ----
// The registry of the game's loader serves the Studio too (the same binary): the Studio reads it once per start and after every rescan of the mods (emotesReload).
// A balloon style of a script row is 0..10 for the game's own pictures and 11 + n for the n-th emote of the registry; the stage.json keeps the name
// (["command", 803, "<mod>:<name>", <character>]), never the number.
constexpr long kEmoteStyleFirst = 11;
void emotesReload();
long emoteStyleCount(); // 11 + the emotes of the registry: the length of the style list of a "balloon" row
// The emote of a style (the registry's index), -1 when the style is a game picture or past the list.
int emoteOfStyle(long style);
// The words that name an emote: its label in the Studio's language (English when the file has none) and its mod: "Surprise (my-mod)".
std::string emoteDisplayName(int index);
// A frame of an emote as RGBA (w * h * 4, alpha 0 for the clear index), false past the end. `w` and `h` are the picture's size.
bool emoteFrameRgba(int index, int frame, int &w, int &h, std::vector<uint8_t> &rgba);
// The same as a GL texture, made on first use and kept until the next emotesReload (0 when it cannot be made).
unsigned emoteFrameTexture(int index, int frame, int &w, int &h);
// A picture the person has, read for a new emote: a PNG, JPEG, BMP or GIF (animated or not; its frames in order). `time` is each frame's stay in game ticks
// (1 vsync of the game's frame time; a GIF's delay is converted at 60 ticks a second: an ASSUMPTION, the game's refresh in the port is not measured here, the person can edit
// the times), 20 for a still picture. A GIF of more than EM_FRAMES_MAX frames keeps evenly spread ones and `note` says so.
struct EmoteSource {
    std::vector<FaceSource> frames;
    std::vector<int> time;
    std::string note;
};
bool emoteSourceLoad(const std::string &path, EmoteSource &out, std::string &why);
// Fits one picture to the game's balloon icon (EM_W x EM_H, shim/emote_mods.h): the aspect is kept, the picture is centred in the SAFE INK AREA (EM_SAFE_*: 16 x 17 at (4, 3), inside the bubble's white, so its rim stays visible) of a clear canvas, a bigger one is shrunk by area
// averaging (readable at that size), a smaller one is enlarged by a whole factor (nearest, crisp); the alpha is cut to clear / opaque. Without `fit` only a picture that already
// is EM_W x EM_H passes (false with the size named in `why`). The colours are reduced to the game's 16 by emoteCreate (artReduce).
bool emoteFitFrame(const FaceSource &src, bool fit, FaceSource &out, std::string &why);
// Makes mods/<mod>/emotes/<key>/ (the Studio's "New emote..."): every frame fitted (see emoteFitFrame), reduced with the art importer's field sprite rule (16 colours,
// index 0 clear) and written as <n>.png next to an emote.json. `times` has one 1..255 per frame. The registry is read again and must hold the emote, else the folder is removed
// and `err` says why. The key is 1 to 48 characters of a-z, 0-9, - and _; `es` may be empty. The game's loader stays strict: only the Studio converts.
bool emoteCreate(const std::string &mod, const std::string &key, const std::string &eng, const std::string &es, const std::vector<FaceSource> &frames, const std::vector<int> &times, bool fit,
                 std::string &err);
// How many opaque pixels of an EM_W x EM_H RGBA picture are outside the safe ink area (the Studio warns: they cover the bubble's rim).
int emoteInkOutsideSafe(const std::vector<uint8_t> &rgba);
// An RGBA picture (w * h * 4) as a GL texture (the caller keeps it; glDeleteTextures frees it).
unsigned emoteRgbaTexture(const std::vector<uint8_t> &rgba, int w, int h);
// How many uses show the emote `index` of the registry.
int emoteModUseCount(const std::vector<EmoteUse> &uses, int index);

// The headless proof (--studio-test-emotes): an original stage's balloon and icon rows show the preset names and compile back to the very same raw rows; the named frames
// compose. Prints "studio: emotes ..." lines. False with a reason in err.
struct StageView;
bool runEmotesTest(StageView &v, std::string &err);

#endif
