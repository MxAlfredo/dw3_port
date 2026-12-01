// The model.json of a mod's 3D model (World Editor W7, ADR-020): the form's document. A model is the folder <mod>/digimon/<key>/model/ (model.json +
// glTF + PNG, docs/modding/README.en.md 8.2); the form edits what the README names as choices (the template and effects donors, the motion map, the fill)
// and keeps every other member as it was (fitHeight, yaw, info, from, normals...). Nothing here validates a model by itself: Save writes the file and
// runs the baker (model_bake.h modelsBakeSource, the call the game's loader makes), and the lines it logs ("N bones: ...", "motion slots [..] are not
// mapped", "rejected: ...") are what the window shows. The 3D view reads the baked archive (model_view.h).
#ifndef DW3_STUDIO_MODEL_DOC_H
#define DW3_STUDIO_MODEL_DOC_H

#include <cstdint>
#include <string>
#include <vector>

extern "C" {
#include "../core/json.h"
#include "../shim/model_view.h"
}

// One entry of "motions" (or the "fill"): an animation by name, the number of another slot to copy, or an object (animation plus loop, end, speed...).
struct ModelSlot {
    int slot = 0;       // 0..61; -1 for the fill
    int kind = 0;       // 0 a name, 1 a copy of another slot, 2 an object
    std::string anim;   // kind 0 and 2
    int copy = 0;       // kind 1
    int orig = -1;      // its place among the file's members (kind 2 keeps the members the form does not edit); -1 for a new one
};

struct ModelLine {
    std::string text;
    bool warning = false;
};

// The values the form edits, read from one model.json (the mod's, or an original's exported one beside it).
struct ModelValues {
    std::string templateRef, effectsRef; // "dw3:digimon/<id>" or ""
    std::vector<ModelSlot> slots;        // in the file's order
    bool hasFill = false;
    ModelSlot fill;
    std::string from;                    // "dw3:model/<id>" when the model starts from an original
    std::string gltf;                    // the glTF file named by the model.json ("" -> model.gltf)
};

class ModelDoc {
public:
    ModelDoc() = default;
    ~ModelDoc() { close(); }
    ModelDoc(const ModelDoc &) = delete;
    ModelDoc &operator=(const ModelDoc &) = delete;

    // The folder <modDir>/digimon/<key>/model/ with a model.json.
    bool open(const std::string &mod, const std::string &modDir, const std::string &key, std::string &why);
    void close();
    bool isOpen() const { return open_; }
    const std::string &mod() const { return mod_; }
    const std::string &key() const { return key_; }
    const std::string &folder() const { return folder_; }
    std::string file() const { return folder_ + "/model.json"; }

    ModelValues cur;                // what the form shows and edits
    const ModelValues &base() const { return base_; } // as the file was when it was opened or saved
    const ModelValues &original() const { return orig_; } // the original the model starts from ("from"), when its exported folder is in the data folder
    bool hasOriginal() const { return hasOrig_; }
    // The original fighter id in "dw3:model/<id>" or "dw3:digimon/<id>"; -1 for anything else.
    static int fighterId(const std::string &ref);

    // The animation names of the glTF the model uses (its own, else the original's); empty for a .glb or when none can be read.
    const std::vector<std::string> &animations() const { return anims_; }

    void touch() { changed_ = true; }
    bool changed() const { return changed_; }
    // The form's own problems (slot range, a copy of an empty slot, a donor that is not "dw3:digimon/<id>"); empty when it can be written.
    std::vector<std::string> problems() const;
    // Writes model.json (members the form does not edit kept), then bakes the folder. False with a reason when it was not written.
    bool save(std::string &why);
    // Bakes the folder as it is on disk and keeps the lines the baker logged and the result for the 3D view.
    void bake();
    bool baked() const { return baked_; }
    int bakes() const { return bakes_; } // how many times the folder was baked (the view reloads when it changes)
    void markSaved() { changed_ = false; }
    bool bakeOk() const { return bakeOk_; }
    const std::vector<ModelLine> &lines() const { return lines_; }
    const std::vector<uint8_t> &blob() const { return blob_; }

    // The folder of an original fighter's exported model (<data>/digimon/d<nnn>/model); "" when the data folder lacks it.
    static std::string originalFolder(int id);

private:
    int bakes_ = 0;
    bool open_ = false, changed_ = false, baked_ = false, bakeOk_ = false, hasOrig_ = false;
    std::string mod_, key_, folder_;
    ModelValues base_, orig_;
    ExtJson root_{};
    std::vector<std::string> anims_;
    std::vector<ModelLine> lines_;
    std::vector<uint8_t> blob_;
    void readValues(const ExtJson &root, ModelValues &out) const;
    void readAnimations();
};

// The original fighters a Digimon's own digimon.json takes its model and its motions from, by reference ("model": {"model"/"motions"/"from": "dw3:digimon/<id>"}
// or "model": "dw3:digimon/<id>"); what a member leaves out comes from the template ("from"), as the loader builds the Digimon's FighterInfo row.
struct ModelDonors {
    int model = -1;   // the fighter whose model (the mesh and the texture) the Digimon shows
    int motions = -1; // the fighter whose motion file it plays
    int fill = -1;    // "fill": a slot 0..61 of that motion file that every empty slot plays (-1: none)
};
// True when <modDir>/digimon/<key>/digimon.json has a "model" field that names an original fighter's model (then the folder's own model/ is not used).
bool modelDonorsOf(const std::string &modDir, const std::string &key, ModelDonors &out);

// What a motion slot (0..61) is used for, from the game's own code and battle scripts (docs/formats.md 5b); a slot nobody was seen to ask for is
// "Slot N (unknown use)". The name is in the Studio's language; the label is "Slot N: name" (or the unknown form); the evidence is a short tooltip.
bool motionSlotKnown(int slot);
std::string motionSlotName(int slot);
std::string motionSlotLabel(int slot);
std::string motionSlotEvidence(int slot);
// W21f: the motion slots a technique's animation script (TechData.script 0..17) plays, as measured in the game's battle scripts (the slots motionSlotName names
// "script N, step k"; scripts 9 and 13 share theirs). Empty for a script nobody measured (0 to 4, 14 to 17 are not asked for by a motion slot we know).
std::vector<int> motionSlotsOfScript(int script);
// W35e: the slots of one whole technique sequence, the way a battle script plays them in order. The name has real examples read from the technique data for the
// scripts whose purpose the game's code does not say (up to two original techniques; the old wording when no data is loaded).
struct MotionGroup {
    int script = 0; // 5..12 (9 also plays for 13)
    std::vector<int> slots;
    std::string name;
};
std::vector<MotionGroup> motionGroups();
std::string motionGroupName(int script);
int motionGroupOfSlot(int slot); // the script whose sequence the slot is a step of, 0 for a single slot
// The slot after `current` in a sequence; the first one after the last (or when `current` is not in it); -1 for an empty sequence.
int motionSequenceNext(const std::vector<int> &seq, int current);

// ---- W35c: the person's own texture and glTF into a model's folder ----
// The file name inside the glTF `gltfFile` of `folder` that the model's texture has (its first image's relative uri), "model.png" when it names none.
std::string modelTextureName(const std::string &folder, const std::string &gltfFile);
// Writes the PNG `srcPng` as the texture of the model folder (the name the glTF reads, model.png by default). It must be a PNG the baker reads (8-bit indexed or
// truecolor); when `originalFolder` (an exported original, the model starts "from") has a model.png the size must be the same: the original's glTF maps its UV
// layout onto that size. False with the reason in `why` (nothing written). `written` receives the file name.
bool modelReplaceTexture(const std::string &folder, const std::string &gltfFile, const std::string &srcPng, const std::string &originalFolder, std::string &written, std::string &why);
// Copies the glTF `srcGltf` into the folder as `gltfFile` with the .bin and the PNG it names (relative uris next to it); nothing is written when one is missing, absolute
// or outside the folder. A glTF with no mesh is refused.
bool modelBringGltf(const std::string &folder, const std::string &gltfFile, const std::string &srcGltf, std::string &why);

// ---- W21d/W21e: what a Digimon's model really is (the effective model), slot by slot ----

// Where a motion slot of the effective model comes from.
enum class SlotOrigin {
    Own,       // the model's own: an entry of its model.json "motions" (or a glTF animation named motion_NN)
    Inherited, // the original it starts from ("from") or the fighter whose motions it takes by reference
    Filled,    // empty, and given the "fill" slot's motion
    Missing,   // no motion: a battle that plays it reads garbage
};
struct SlotStatus {
    int slot = 0;
    SlotOrigin origin = SlotOrigin::Missing;
    std::string from;       // Inherited: "dw3:model/<id>" or "dw3:digimon/<id>"; Filled: "slot <n>"
    bool required = false;  // the baker's required set for this facet (model_bake.h modelSlotNeeds)
};
struct EffectiveModel {
    bool ok = false;
    std::string why;               // when !ok: what stopped it (no disc, the original not exported, a damaged model...)
    bool byReference = false;
    bool partner = false;
    int modelId = -1, motionsId = -1, fill = -1; // by reference: the donors
    std::vector<uint8_t> blob;     // the archive the game would build the fighter from (model_view.h reads it)
    std::vector<SlotStatus> slots; // the 62 slots in order
    std::vector<ModelLine> lines;  // the baker's own lines for an own model
    std::vector<int> ownSlots;     // an own model: the slots with an animation of their own (not a copy), the sources "Inherit the common ones" can copy
    int count(SlotOrigin o) const;
    int missingRequired() const;
};
// The model the game would build the Digimon `key` of the mod folder `modDir` from, and the origin of each of its 62 slots. By reference ("model" in digimon.json):
// the mesh and texture of the "model" fighter and the motion table of the "motions" fighter, combined by modelViewCombine with the "fill" (what the loader's row does,
// digimon_ext.c); an own model/ folder: the baker's own result (modelsBakeSource, the call the game's loader makes). `partner`: the facet that decides the required slots.
bool modelEffective(const std::string &mod, const std::string &modDir, const std::string &key, bool partner, EffectiveModel &out);
// "Inherit the common ones": for an own model, every REQUIRED slot with no motion (no entry, no fill, no original) becomes a copy of `source` (a slot with an animation
// of its own; -1: the one the role suggests: the hit for dodge/hits/KO, the first attack for the entries, else the idle) in model.json "motions" (the format's
// "slot": number), written and baked in one save. Slots with a motion are never touched. `added` lists the slots written and `before` the file as it was (for the undo).
bool modelInheritCommon(const std::string &mod, const std::string &modDir, const std::string &key, bool partner, int source, std::vector<int> &added, std::string &before, std::string &why);

// ---- W21h: the fighter's camera table (the battle camera of the 3D view) ----

// What the export wrote in data/digimon/d<nnn>/model/cameras.json (model_export.c): the raw rows of the fighter's FighterInfo (a partner has 12, an enemy 3), its
// distance and height (where the game stands the model: model_view.h modelViewPlace).
struct ModelCameras {
    bool partner = false;
    int distance = 0, height = 0, cameraCount = -1;
    std::vector<MvCamRow> rows;
};
// Reads the table of original fighter `id`; false with a reason when the export has none (an export of an older version: export again).
bool modelCamerasOf(int id, ModelCameras &out, std::string &why);
// The original fighter whose camera table a Digimon of the mod gets (digimon_ext.c builds its row from the template's): the "from" of its digimon.json "model" object, a
// plain "model": "dw3:digimon/<id>", else its own model.json "template", else its "base"; -1 when none of them names an original.
int modelCameraFighter(const std::string &modDir, const std::string &key);
// Where the Digimon stands: its digimon.json "model" object's "distance" / "height", else its model.json "info" ones (what the loader's row takes over the template's).
// False for a member it does not set (the template fighter's own values stay).
struct ModelPlace {
    bool hasDistance = false, hasHeight = false;
    int distance = 0, height = 0;
};
ModelPlace modelPlaceOf(const std::string &modDir, const std::string &key);

// Reads the baked bytes of an exported original (for the "original" side of the viewer): bakes <folder> and returns the archive; false with a reason.
bool modelBakeFolder(const std::string &folder, std::vector<uint8_t> &blob, std::vector<ModelLine> &lines, std::string &why);

// "New model": makes <mod>/digimon/<key>/model/model.json = {"format": "model-src-v1", "name": key, "from": "dw3:model/<id>"} (the model of an original fighter by
// reference: nothing of the disc is copied; the folder takes your own glTF and PNG when you bring them). False with a reason when the key is bad or taken,
// or the mod is not a content mod.
bool modelCreate(const std::string &modDir, const std::string &key, int originalId, std::string &why);

#endif
