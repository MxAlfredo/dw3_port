// The model of the two animation files a mod can bring (World Editor W5, ADR-020): a field sprite's `sprite.json` (sprites-sprite-v1: frames, animations of
// steps with frame, time, x, y) and a gym training's `training.json` (partners-training-v1: frames with an origin, the 6 animations of the set). Both are the same
// idea (frames = PNGs, an animation = a list of steps), so one document edits both; the loaders' limits come from the shim's own checks (sprite_data.c sprBankAdd,
// partner_train.c parseAnims) and Save runs the game's own parsers over the folder (sprBankAddDir; ptParse + ptBuild) to say what they make of it.
//
// What the form does not edit is kept: the file is rewritten from the parsed JSON with only `animations` replaced (and each animation's `steps` and `loop`), so
// sets, directions, blend lists and notes stay as they were. Nothing here reads the disc.
#ifndef DW3_STUDIO_ANIM_MODEL_H
#define DW3_STUDIO_ANIM_MODEL_H

#include <string>
#include <vector>

extern "C" {
#include "../core/json.h"
}

enum class AnimFormat { Sprite, Training };

struct AnimStep {
    int frame = 0, time = 1, x = 0, y = 0;
};
struct AnimFrameRef {
    int id = 0;
    std::string image; // a .png in the folder, "" for an empty sprite (training only)
    int ox = 0, oy = 0; // training: the PNG's origin relative to the sprite's
    bool hasOrigin = false;
    int orig = -1; // its place in the file's list, -1 for a new one (the members the form does not edit are kept)
};
struct AnimClip {
    int id = 0;
    bool loop = true; // sprite only: false plays once
    std::vector<AnimStep> steps;
    int orig = -1;    // its place in the file's list, -1 for a new one (the members the form does not edit are kept)
};

// A new `sprite.json` from nothing (W5b). `folder` is `<mod>/sprites/<name>`: it holds the frames' PNGs (Import image > Field sprite frame) and no sprite.json yet.
// The file is the loader's own layout (sprite_data.c sprBankAdd): "format": "sprites-sprite-v1", a frame per PNG (the id is the file's number when it is named
// NNN.png), one animation that shows them one after another and loops, and the sets the game asks for by pose (1 STAND, 4 WALK, 5 RUN, 6 STOP) all pointing to
// it. Each step places its frame with the feet at the actor's tile position (x = -w/2, y = -h). The game's parser (sprBankAddDir) then reads the folder: when it
// refuses, the file is removed again and `why` says what it said. Never overwrites a sprite.json.
bool animNewSprite(const std::string &folder, std::string &why);
// The folders of `<mod dir>/sprites/` that have PNGs and no sprite.json (what animNewSprite can take), sorted.
std::vector<std::string> animSpriteCandidates(const std::string &modDir);

class AnimDoc {
public:
    AnimDoc() { root_.t = 2; root_.n = 0; root_.str = nullptr; root_.keys = nullptr; root_.v = nullptr; root_.num = 0; }
    ~AnimDoc() { close(); }
    AnimDoc(const AnimDoc &) = delete;
    AnimDoc &operator=(const AnimDoc &) = delete;

    // The folder holds sprite.json (a field sprite) or training.json (a gym training).
    bool open(AnimFormat format, const std::string &folder, std::string &why);
    void close();
    bool isOpen() const { return open_; }
    AnimFormat format() const { return format_; }
    const std::string &folder() const { return folder_; }
    std::string file() const; // <folder>/sprite.json or training.json

    std::vector<AnimFrameRef> frames;
    std::vector<AnimClip> clips;

    // The limits of the loader for one step and one animation (the shim's: sprite time 1..8388607, x/y -32768..32767; training time 0..255, x/y -30000..30000,
    // animation ids 0..5). Empty when it is fine.
    std::string stepProblem(const AnimStep &s) const;
    // Every problem of the document: the steps, a step that names a frame that is not listed, an animation id used twice, an empty animation.
    std::vector<std::string> problems() const;
    int ticks(const AnimClip &c) const; // the steps' time added up
    int frameIndex(int id) const;       // place in `frames`, -1
    int nextClipId() const;
    int nextFrameId() const;
    // The PNGs of the folder (file names) a frame can be pointed at.
    std::vector<std::string> pictures() const;

    void touch() { changed_ = true; }
    bool changed() const { return changed_; }
    // Writes the file, then runs the game's own parser over the folder; loaderNote() is what it said ("" when it took the folder).
    bool save(std::string &why);
    const std::string &loaderNote() const { return loaderNote_; }
    bool loaderChecked() const { return loaderChecked_; }

private:
    bool open_ = false, changed_ = false, loaderChecked_ = false;
    AnimFormat format_ = AnimFormat::Sprite;
    std::string folder_, loaderNote_;
    ExtJson root_;
    void runLoader();
};

#endif
