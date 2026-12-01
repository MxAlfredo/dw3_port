// W37f: a mod's 2D battle effect as a document (the Effects tab's editor, headless half). The effect is the folder <mod>/effects/<name>/: effect.json ("sprite-effect-v1",
// shim/sprite_fx_mod.h) and the frames' PNGs. A frame is added from any PNG: it is reduced to the 15 colours and transparency the game's 4-bit textures hold (art_image.h) and
// written into the folder as an indexed PNG, so what the Studio shows is what the game draws. Edits (ticks, offset, scale, blend, order, "replaces") are undoable; Save writes
// effect.json and reads the mods' effects again (sfxmLoad), which gives a new effect the id the game runs it as. The preview is built from the folder in memory, saved or not.
#ifndef DW3_STUDIO_EFFECT_DOC_H
#define DW3_STUDIO_EFFECT_DOC_H

#include <string>
#include <vector>

extern "C" {
#include "../shim/sprite_fx.h"
#include "../shim/sprite_fx_mod.h"
}

class EffectDoc {
public:
    ~EffectDoc() { closePreview(); }
    // Makes the folder <mod>/effects/<name>/ (nothing is written but the folder; the first Save writes effect.json). `name` is a key (a-z, 0-9, - and _).
    bool create(const std::string &mod, const std::string &name, std::string &why);
    bool open(const std::string &mod, const std::string &name, std::string &why);
    bool isOpen() const { return open_; }
    const std::string &mod() const { return mod_; }
    const std::string &name() const { return name_; }
    std::string fullName() const { return mod_ + ":" + name_; }
    std::string dir() const { return dir_; }
    const SfxmSpec &spec() const { return spec_; }
    bool dirty() const { return dirty_; }
    uint64_t revision() const { return revision_; }

    // Adds a frame at the end from the PNG `src` (any PNG: 8-bit RGB / RGBA or indexed): reduced to 15 colours + transparent and copied into frames/ as an indexed PNG. The frame
    // shows for `ticks`. `note` (may be null) says what the reduction did ("reduced from 212 colours to 15").
    bool addFrame(const std::string &src, int ticks, std::string &why, std::string *note = nullptr);
    void removeFrame(int i);
    void moveFrame(int i, int delta);
    void setTicks(int i, int ticks);
    void setOffset(int i, int x, int y);
    void setScale(int i, int sx, int sy);
    void setBlend(int i, int blend);
    void setReplaces(int id); // -1: a new effect
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

    // The effect built from the folder and the spec as it is now (empty spec: a reason). The preview reads it.
    bool build(SfxmBuilt &out, std::string &why) const;
    // The preview effect, rebuilt when the spec or the pictures changed (revision); null and a reason when it cannot be built. The document owns it.
    SfxFx *preview(std::string &why);
    // Writes effect.json and reads the mods' effects again. The effect must build.
    bool save(std::string &why);
    // The id the game runs it as, -1 when it is not in the registry yet (not saved).
    int runtimeId() const;

private:
    void push();
    void changed();
    void closePreview();
    bool open_ = false, dirty_ = false;
    std::string mod_, name_, dir_;
    SfxmSpec spec_{};
    std::vector<SfxmSpec> undo_, redo_;
    uint64_t revision_ = 1, previewRev_ = 0;
    SfxFx *preview_ = nullptr;
    std::string previewWhy_;
};

#endif
