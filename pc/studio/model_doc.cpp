// The model.json form's document; see model_doc.h.
#include "model_doc.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "i18n.h"
#include "records_model.h"

extern "C" {
#include "../core/png_read.h"
#include "../shim/model_bake.h"
}

namespace fs = std::filesystem;

namespace {

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string strOf(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

struct BakeLog {
    std::vector<ModelLine> *lines;
};

void collect(void *ud, int warning, const char *msg) {
    ModelLine l;
    l.text = msg;
    l.warning = warning != 0;
    static_cast<BakeLog *>(ud)->lines->push_back(l);
}

// "animation" of an entry: a name, a number (a copy) or an object.
ModelSlot slotFrom(const ExtJson &v, int slot, int origIndex) {
    ModelSlot s;
    s.slot = slot;
    s.orig = origIndex;
    if (v.t == 1) {
        s.kind = 0;
        s.anim = v.str != nullptr ? v.str : "";
    } else if (v.t == 0) {
        s.kind = 1;
        s.copy = static_cast<int>(v.num);
    } else if (v.t == 2) {
        s.kind = 2;
        s.anim = strOf(&v, "animation");
    }
    return s;
}

void putSlotValue(ExtJsonBuf &b, const ModelSlot &s, const ExtJson *orig, int depth) {
    if (s.kind == 1) {
        extJsonPutNumber(&b, s.copy);
    } else if (s.kind == 0 || orig == nullptr || orig->t != 2) {
        extJsonPutString(&b, s.anim.c_str());
    } else {
        extJsonBufPut(&b, "{");
        bool first = true, did = false;
        for (int m = 0; m < orig->n; m++) {
            extJsonPutKey(&b, depth + 1, first, orig->keys[m]);
            first = false;
            if (std::strcmp(orig->keys[m], "animation") == 0) {
                extJsonPutString(&b, s.anim.c_str());
                did = true;
            } else {
                extJsonPutValue(&b, &orig->v[m], depth + 1);
            }
        }
        if (!did) {
            extJsonPutKey(&b, depth + 1, first, "animation");
            extJsonPutString(&b, s.anim.c_str());
        }
        extJsonPutClose(&b, depth, 1, '}');
    }
}

bool donorOk(const std::string &r) {
    const int id = ModelDoc::fighterId(r);
    return r.empty() || (id >= 0 && r.rfind("dw3:digimon/", 0) == 0);
}

} // namespace

int ModelDoc::fighterId(const std::string &ref) {
    for (const char *prefix : {"dw3:model/", "dw3:digimon/"}) {
        const size_t n = std::strlen(prefix);
        if (ref.size() > n && ref.size() <= n + 4 && ref.compare(0, n, prefix) == 0) {
            int id = 0;
            for (size_t i = n; i < ref.size(); i++) {
                if (!std::isdigit(static_cast<unsigned char>(ref[i]))) return -1;
                id = id * 10 + (ref[i] - '0');
            }
            return id;
        }
    }
    return -1;
}

std::string ModelDoc::originalFolder(int id) {
    if (id < 0) return "";
    char name[16];
    std::snprintf(name, sizeof name, "d%03d", id);
    const fs::path p = fs::path(recordDataDir()) / "digimon" / name / "model";
    std::error_code ec;
    return fs::exists(p / "model.json", ec) ? p.string() : "";
}

void ModelDoc::readValues(const ExtJson &root, ModelValues &out) const {
    out = ModelValues();
    out.templateRef = strOf(&root, "template");
    out.effectsRef = strOf(&root, "effects");
    out.from = strOf(&root, "from");
    out.gltf = strOf(&root, "gltf");
    const ExtJson *mo = extJsonGet(&root, "motions");
    for (int i = 0; mo != nullptr && mo->t == 2 && i < mo->n; i++) {
        const std::string k = mo->keys[i];
        bool digits = !k.empty() && k.size() <= 3;
        for (char c : k) digits = digits && std::isdigit(static_cast<unsigned char>(c));
        if (!digits) continue;
        out.slots.push_back(slotFrom(mo->v[i], std::atoi(k.c_str()), i));
    }
    std::sort(out.slots.begin(), out.slots.end(), [](const ModelSlot &a, const ModelSlot &b) { return a.slot < b.slot; });
    const ExtJson *fl = extJsonGet(&root, "fill");
    if (fl != nullptr && (fl->t == 1 || fl->t == 2)) {
        out.hasFill = true;
        out.fill = slotFrom(*fl, -1, -1);
    }
}

void ModelDoc::close() {
    extJsonFree(&root_);
    root_ = ExtJson();
    open_ = changed_ = baked_ = bakeOk_ = hasOrig_ = false;
    bakes_ = 0;
    mod_.clear();
    key_.clear();
    folder_.clear();
    cur = base_ = orig_ = ModelValues();
    anims_.clear();
    lines_.clear();
    blob_.clear();
}

void ModelDoc::readAnimations() {
    anims_.clear();
    std::string gltf = cur.gltf;
    std::string dir = folder_;
    std::error_code ec;
    if (gltf.empty()) gltf = "model.gltf";
    if (!fs::exists(fs::path(dir) / gltf, ec) && hasOrig_) { // a model that starts from an original and brings no glTF of its own
        dir = ModelDoc::originalFolder(fighterId(cur.from));
        gltf = orig_.gltf.empty() ? "model.gltf" : orig_.gltf;
    }
    if (gltf.size() < 5 || gltf.compare(gltf.size() - 5, 5, ".gltf") != 0) return;
    const std::string text = readAll((fs::path(dir) / gltf).string());
    ExtJson j;
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return;
    const ExtJson *an = extJsonGet(&j, "animations");
    for (int i = 0; an != nullptr && an->t == 4 && i < an->n; i++) {
        const std::string name = strOf(&an->v[i], "name");
        if (!name.empty()) anims_.push_back(name);
    }
    extJsonFree(&j);
}

bool ModelDoc::open(const std::string &mod, const std::string &modDir, const std::string &key, std::string &why) {
    close();
    const fs::path folder = fs::path(modDir) / "digimon" / key / "model";
    const std::string text = readAll((folder / "model.json").string());
    if (text.empty()) {
        why = trf("There is no model.json in %s", folder.string().c_str());
        return false;
    }
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root_) != 0) {
        root_ = ExtJson();
        why = trf("model.json is not a JSON object: %s", (folder / "model.json").string().c_str());
        return false;
    }
    open_ = true;
    mod_ = mod;
    key_ = key;
    folder_ = folder.string();
    readValues(root_, base_);
    cur = base_;
    const int fid = fighterId(base_.from);
    if (fid >= 0 && !originalFolder(fid).empty()) {
        const std::string ot = readAll(originalFolder(fid) + "/model.json");
        ExtJson oj;
        if (extJsonParse(reinterpret_cast<const uint8_t *>(ot.data()), ot.size(), &oj) == 0) {
            readValues(oj, orig_);
            extJsonFree(&oj);
            hasOrig_ = true;
        }
    }
    readAnimations();
    bake();
    return true;
}

std::vector<std::string> ModelDoc::problems() const {
    std::vector<std::string> out;
    if (!donorOk(cur.templateRef)) out.push_back(tr("The template must be an original fighter: dw3:digimon/<number>"));
    if (!donorOk(cur.effectsRef)) out.push_back(tr("The effects donor must be an original fighter: dw3:digimon/<number>"));
    std::vector<bool> used(MV_SLOTS, false);
    for (const ModelSlot &s : cur.slots) {
        if (s.slot < 0 || s.slot >= MV_SLOTS) out.push_back(trf("Slot %d is outside 0 to 61", s.slot));
        else if (used[s.slot]) out.push_back(trf("Slot %d is mapped twice", s.slot));
        else used[s.slot] = true;
        if (s.kind != 1 && s.anim.empty()) out.push_back(trf("Slot %d has no animation", s.slot));
    }
    for (const ModelSlot &s : cur.slots) {
        if (s.kind != 1) continue;
        bool there = false;
        for (const ModelSlot &o : cur.slots) there = there || (o.slot == s.copy && o.kind != 1);
        if (!there) out.push_back(trf("Slot %d copies slot %d, which has no animation of its own", s.slot, s.copy));
    }
    if (cur.hasFill && cur.fill.kind != 1 && cur.fill.anim.empty()) out.push_back(tr("The fill has no animation"));
    return out;
}

bool ModelDoc::save(std::string &why) {
    if (!open_) {
        why = tr("No model is open");
        return false;
    }
    const std::vector<std::string> bad = problems();
    if (!bad.empty()) {
        why = bad.front();
        return false;
    }
    const ExtJson *oldMotions = extJsonGet(&root_, "motions");
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool first = true;
    bool didT = false, didE = false, didM = false, didF = false;
    auto putStr = [&](const char *key, const std::string &v) {
        if (v.empty()) return;
        extJsonPutKey(&b, 1, first, key);
        first = false;
        extJsonPutString(&b, v.c_str());
    };
    auto putMotions = [&]() {
        if (cur.slots.empty()) return;
        extJsonPutKey(&b, 1, first, "motions");
        first = false;
        extJsonBufPut(&b, "{");
        // members that are not slot numbers stay (there are none today; the loader ignores them)
        bool f2 = true;
        for (const ModelSlot &s : cur.slots) {
            extJsonPutKey(&b, 2, f2, std::to_string(s.slot).c_str());
            f2 = false;
            const ExtJson *orig = s.orig >= 0 && oldMotions != nullptr && oldMotions->t == 2 && s.orig < oldMotions->n ? &oldMotions->v[s.orig] : nullptr;
            putSlotValue(b, s, orig, 2);
        }
        extJsonPutClose(&b, 1, 1, '}');
    };
    const ExtJson *oldFill = extJsonGet(&root_, "fill");
    auto putFill = [&]() {
        if (!cur.hasFill) return;
        extJsonPutKey(&b, 1, first, "fill");
        first = false;
        putSlotValue(b, cur.fill, oldFill, 1);
    };
    for (int m = 0; m < root_.n; m++) {
        const char *key = root_.keys[m];
        if (std::strcmp(key, "template") == 0) {
            putStr("template", cur.templateRef);
            didT = true;
        } else if (std::strcmp(key, "effects") == 0) {
            putStr("effects", cur.effectsRef);
            didE = true;
        } else if (std::strcmp(key, "motions") == 0) {
            putMotions();
            didM = true;
        } else if (std::strcmp(key, "fill") == 0) {
            putFill();
            didF = true;
        } else {
            extJsonPutKey(&b, 1, first, key);
            first = false;
            extJsonPutValue(&b, &root_.v[m], 1);
        }
    }
    if (!didT) putStr("template", cur.templateRef);
    if (!didE) putStr("effects", cur.effectsRef);
    if (!didM) putMotions();
    if (!didF) putFill();
    extJsonPutClose(&b, 0, !first, '}');
    extJsonBufPut(&b, "\n");
    if (b.failed || b.data == nullptr) {
        extJsonBufFree(&b);
        why = tr("Out of memory");
        return false;
    }
    const std::string text = b.data;
    extJsonBufFree(&b);
    if (!recordWriteWholeFile(file(), text, why)) return false;
    // read it back: the file is what the baker and the game read
    ExtJson back;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &back) != 0) {
        why = tr("The file written is not JSON");
        return false;
    }
    extJsonFree(&root_);
    root_ = back;
    readValues(root_, base_);
    cur = base_;
    changed_ = false;
    readAnimations();
    bake();
    return true;
}

void ModelDoc::bake() {
    recordDiscReady(); // the first call opens the disc for the baker's "from"
    lines_.clear();
    blob_.clear();
    baked_ = true;
    bakeOk_ = false;
    bakes_++;
    ModelBaked out;
    char err[400];
    BakeLog log{&lines_};
    if (modelsBakeSource(folder_.c_str(), collect, &log, &out, err, sizeof err) != 0) {
        ModelLine l;
        l.text = trf("rejected: %s", err);
        l.warning = true;
        lines_.push_back(l);
        return;
    }
    blob_.assign(out.blob, out.blob + out.len);
    modelBakedFree(&out);
    bakeOk_ = true;
}

bool modelBakeFolder(const std::string &folder, std::vector<uint8_t> &blob, std::vector<ModelLine> &lines, std::string &why) {
    recordDiscReady();
    ModelBaked out;
    char err[400];
    BakeLog log{&lines};
    if (modelsBakeSource(folder.c_str(), collect, &log, &out, err, sizeof err) != 0) {
        why = err;
        return false;
    }
    blob.assign(out.blob, out.blob + out.len);
    modelBakedFree(&out);
    return true;
}

bool modelCreate(const std::string &modDir, const std::string &key, int originalId, std::string &why) {
    if (!extValidKey(key.c_str())) {
        why = tr("The key must be 1 to 48 characters of a-z, 0-9, - and _");
        return false;
    }
    if (originalId < 0 || ModelDoc::originalFolder(originalId).empty()) {
        why = tr("That fighter's model is not in the exported data (File > Export the game's data...)");
        return false;
    }
    const fs::path folder = fs::path(modDir) / "digimon" / key / "model";
    std::error_code ec;
    if (fs::exists(folder / "model.json", ec)) {
        why = trf("This mod already has a model named %s", key.c_str());
        return false;
    }
    const std::string text = "{\n  \"format\": \"model-src-v1\",\n  \"name\": \"" + key + "\",\n  \"from\": \"dw3:model/" + std::to_string(originalId) + "\"\n}\n";
    return recordWriteWholeFile((folder / "model.json").string(), text, why);
}

bool modelCamerasOf(int id, ModelCameras &out, std::string &why) {
    out = ModelCameras();
    const std::string folder = ModelDoc::originalFolder(id);
    const std::string text = folder.empty() ? std::string() : readAll(folder + "/cameras.json");
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) {
        why = trf("The cameras of fighter %d are not in the exported data (File > Export the game's data... writes them)", id);
        return false;
    }
    const ExtJson *cams = extJsonGet(&j, "cameras");
    auto num = [](const ExtJson *o, const char *key, int dflt) {
        const ExtJson *v = extJsonGet(o, key);
        return v != nullptr && v->t == 0 ? static_cast<int>(v->num) : dflt;
    };
    auto triple = [](const ExtJson *o, const char *key, int out3[3]) {
        const ExtJson *v = extJsonGet(o, key);
        if (v == nullptr || v->t != 4 || v->n != 3) return false;
        for (int i = 0; i < 3; i++) {
            if (v->v[i].t != 0) return false;
            out3[i] = static_cast<int>(v->v[i].num);
        }
        return true;
    };
    bool ok = cams != nullptr && cams->t == 4 && cams->n > 0 && strOf(&j, "format") == "model-cameras-v1";
    if (ok) {
        out.partner = strOf(&j, "side") == "partner";
        out.distance = num(&j, "distance", 0);
        out.height = num(&j, "height", 0);
        out.cameraCount = num(&j, "cameraCount", -1);
        for (int i = 0; i < cams->n && ok; i++) {
            MvCamRow r;
            ok = triple(&cams->v[i], "pos", r.pos) && triple(&cams->v[i], "ref", r.ref);
            r.proj = num(&cams->v[i], "proj", 0);
            out.rows.push_back(r);
        }
    }
    extJsonFree(&j);
    if (!ok) why = trf("The cameras of fighter %d are damaged in the exported data (export it again)", id);
    return ok;
}

int modelCameraFighter(const std::string &modDir, const std::string &key) {
    const std::string dir = modDir + "/digimon/" + key;
    int id = -1;
    ExtJson j = ExtJson();
    const std::string text = readAll(dir + "/digimon.json");
    if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0) {
        const ExtJson *m = extJsonGet(&j, "model");
        if (m != nullptr && m->t == 1 && m->str != nullptr) id = ModelDoc::fighterId(m->str);
        else if (m != nullptr && m->t == 2) id = ModelDoc::fighterId(strOf(m, "from"));
        if (id < 0 && (m == nullptr || m->t != 2 || extJsonGet(m, "from") == nullptr)) {
            ExtJson t = ExtJson();
            const std::string mj = readAll(dir + "/model/model.json");
            if (!mj.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(mj.data()), mj.size(), &t) == 0) {
                id = ModelDoc::fighterId(strOf(&t, "template"));
                extJsonFree(&t);
            }
        }
        if (id < 0) id = ModelDoc::fighterId(strOf(&j, "base"));
        extJsonFree(&j);
    }
    return id;
}


ModelPlace modelPlaceOf(const std::string &modDir, const std::string &key) {
    ModelPlace out;
    const std::string dir = modDir + "/digimon/" + key;
    auto take = [&](const ExtJson *o) {
        const ExtJson *d = o != nullptr ? extJsonGet(o, "distance") : nullptr, *h = o != nullptr ? extJsonGet(o, "height") : nullptr;
        if (d != nullptr && d->t == 0 && !out.hasDistance) out.hasDistance = true, out.distance = static_cast<int>(d->num);
        if (h != nullptr && h->t == 0 && !out.hasHeight) out.hasHeight = true, out.height = static_cast<int>(h->num);
    };
    ExtJson j = ExtJson();
    bool byRef = false;
    std::string text = readAll(dir + "/digimon.json");
    if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0) {
        const ExtJson *m = extJsonGet(&j, "model");
        if (m != nullptr && m->t == 2) take(m);
        byRef = m != nullptr; // the model/ folder is not read then, as the loader does
        extJsonFree(&j);
    }
    text = byRef ? std::string() : readAll(dir + "/model/model.json");
    if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0) {
        take(extJsonGet(&j, "info"));
        extJsonFree(&j);
    }
    return out;
}

bool modelDonorsOf(const std::string &modDir, const std::string &key, ModelDonors &out) {
    out = ModelDonors();
    ExtJson j = ExtJson();
    const std::string text = readAll(modDir + "/digimon/" + key + "/digimon.json");
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return false;
    const ExtJson *m = extJsonGet(&j, "model");
    int model = -1, motions = -1, fill = -1;
    if (m != nullptr && m->t == 1 && m->str != nullptr) { // "model": "dw3:digimon/<id>": that fighter's whole info row
        if (std::strncmp(m->str, "dw3:digimon/", 12) == 0) model = motions = ModelDoc::fighterId(m->str);
    } else if (m != nullptr && m->t == 2) { // an object: what it leaves out is the template's ("from")
        const int from = ModelDoc::fighterId(strOf(m, "from"));
        const int mo = ModelDoc::fighterId(strOf(m, "model")), mt = ModelDoc::fighterId(strOf(m, "motions"));
        model = mo >= 0 ? mo : from;
        motions = mt >= 0 ? mt : from;
        const ExtJson *fl = extJsonGet(m, "fill");
        if (fl != nullptr && fl->t == 0 && fl->num >= 0 && fl->num < MV_SLOTS) fill = static_cast<int>(fl->num);
    }
    extJsonFree(&j);
    if (model < 0) return false;
    out.model = model;
    out.motions = motions;
    out.fill = fill;
    return true;
}

namespace {

// The group a slot belongs to: its first slot and the script that asks for it (0 when it is a role the C code names).
struct SlotRole {
    int first;       // first slot of the run
    int script;      // the technique script that plays it (0 when the game's C names the role)
};

SlotRole roleOf(int slot) {
    if (slot >= 14 && slot <= 19) return {14, 5};
    if (slot >= 20 && slot <= 25) return {20, 6};
    if (slot >= 26 && slot <= 31) return {26, 7};
    if (slot >= 32 && slot <= 37) return {32, 8};
    if (slot >= 38 && slot <= 39) return {38, 9};
    if (slot >= 44 && slot <= 45) return {44, 10};
    if (slot >= 50 && slot <= 55) return {50, 11};
    if (slot >= 56 && slot <= 58) return {56, 12};
    return {slot, 0};
}

} // namespace

bool motionSlotKnown(int slot) {
    if (slot >= 0 && slot <= 6) return true;
    if (slot == 10 || slot == 11 || slot == 12 || slot == 13 || slot == 40) return true;
    return roleOf(slot).script != 0;
}

std::vector<int> motionSlotsOfScript(int script) {
    std::vector<int> out;
    const int asked = script == 13 ? 9 : script; // scripts 9 and 13 share the slots (the battle scripts measured so)
    for (int slot = 0; slot < MV_SLOTS; slot++)
        if (roleOf(slot).script != 0 && roleOf(slot).script == asked) out.push_back(slot);
    return out;
}

int motionGroupOfSlot(int slot) { return roleOf(slot).script; }

std::string motionGroupName(int script) {
    if (script == 13) script = 9; // scripts 9 and 13 share their slots
    // the scripts nobody can name from the game's code get real examples read from the technique data (up to two original techniques that use them)
    auto examples = [&](const std::vector<int> &scripts, const char *label) {
        const std::vector<std::string> names = recordTechNamesOfScripts(scripts, 2);
        if (names.empty()) return std::string();
        const std::string who = names.size() > 1 ? trf("%s or %s", names[0].c_str(), names[1].c_str()) : names[0];
        return trf("Techniques like %s (%s)", who.c_str(), label);
    };
    std::string text;
    switch (script) {
    case 5: return tr("Attack (script 5)");
    case 6: return tr("Attack with an action effect (script 6)");
    case 7: text = examples({7}, tr("script 7")); return text.empty() ? tr("Technique script 7") : text;
    case 8: return tr("Triple-hit attack (script 8)");
    case 9: text = examples({9, 13}, tr("scripts 9 and 13")); return text.empty() ? tr("Technique scripts 9 and 13") : text;
    case 10: text = examples({10}, tr("script 10")); return text.empty() ? tr("Technique script 10") : text;
    case 11: text = examples({11}, tr("script 11")); return text.empty() ? tr("Technique script 11") : text;
    case 12: return tr("DNA (pair) technique, the Digimon that enters (script 12)");
    default: return tr("Not used by the original game");
    }
}

std::vector<MotionGroup> motionGroups() {
    std::vector<MotionGroup> out;
    for (int script : {5, 6, 7, 8, 9, 10, 11, 12}) {
        MotionGroup g;
        g.script = script;
        g.slots = motionSlotsOfScript(script);
        g.name = motionGroupName(script);
        out.push_back(g);
    }
    return out;
}

int motionSequenceNext(const std::vector<int> &seq, int current) {
    if (seq.empty()) return -1;
    for (size_t i = 0; i + 1 < seq.size(); i++)
        if (seq[i] == current) return seq[i + 1];
    return seq[0]; // the last step (or a slot outside the sequence): the sequence starts again
}

std::string motionSlotName(int slot) {
    switch (slot) {
    case 0: return tr("Idle");
    case 1: return tr("Weak idle (a quarter of the HP or less)");
    case 2: return tr("Dodge (the attack missed it)");
    case 3: return tr("Hit taken");
    case 4:
    case 5:
    case 6: return trf("Hit taken, step %d", slot - 3);
    case 10: return tr("Knocked out");
    case 11: return tr("Hit taken, last step (the hit that does not defeat)");
    case 12: return tr("Entry in battle / partner victory");
    case 13: return tr("Entry of the temporary form");
    case 40: return tr("Brought by a partner, asked for by one enemy's script");
    default: break;
    }
    const SlotRole r = roleOf(slot);
    if (r.script == 0) return tr("Not used by the original game");
    return trf("%s, step %d", motionGroupName(r.script).c_str(), slot - r.first + 1);
}

std::string motionSlotLabel(int slot) {
    return motionSlotName(slot) + " " + trf("(slot %d)", slot); // the name first; the number stays for searching and for the scripts
}

std::string motionSlotEvidence(int slot) {
    switch (slot) {
    case 0: return tr("Read from the game: the model's idle (idleMotion 0); every model starts on it.");
    case 1: return tr("Read from the game: the fighter's idle changes to it when it has a quarter of its HP or less (WFIGHTMN_setIdleMotion), and it is the idle when a fighter comes in weak.");
    case 2: return tr("Read from the game: the target of an attack that missed plays script 4, which asks for it.");
    case 3: return tr("Read from the game: a hit of a multi-hit attack that lands and is not the last plays script 1, which asks for it.");
    case 4:
    case 5:
    case 6: return tr("Read from the game: the hit scripts 2 and 3 ask for slots 4, 5 and 6 in that order (confirmed in battle).");
    case 10: return tr("Read from the game: script 3, the hit that defeats, ends on it; the fighter falls after slots 4, 5 and 6.");
    case 11: return tr("Read from the game: script 2, the hit that does not defeat, ends on it (what the original shows there is not known).");
    case 12: return tr("Read from the game: a fighter that enters in mid-battle, the partner's victory pose and the entry of the new form after a Digimon change.");
    case 13: return tr("Read from the game: the entry of the temporary form (the blast Digivolution).");
    case 40: return tr("Measured in the game's data: a partner's motions file has it and one enemy's script asks for it; nothing else is known.");
    default: break;
    }
    switch (roleOf(slot).script) {
    case 5: return tr("Measured in the game's battle scripts: the generic attack (\"Fight\" without a technique) plays slots 14 to 19 in a row.");
    case 6: return tr("Read from the game: the partner uses script 6 instead of 5 with an action effect or a weapon of the enemy's family.");
    case 7: return tr("Measured in the game's battle scripts: a technique whose script is 7.");
    case 8: return tr("Read from the game: the partner uses script 8 instead of 5 with the triple hit.");
    case 9: return tr("Measured in the game's battle scripts: techniques whose script is 9 or 13.");
    case 10: return tr("Measured in the game's battle scripts: techniques whose script is 10.");
    case 11: return tr("Measured in the game's battle scripts: techniques whose script is 11.");
    case 12: return tr("Read from the game's battle scripts: the DNA (pair) technique's script 12 acts on a third model, the Digimon that enters (model 0 is the caster, model 1 its partner, model 2 the result).");
    default: return tr("No script or code of the original fighters asks for this slot and no motions file has it: the original game does not use it.");
    }
}

// ---- W21d/W21e: the effective model of a Digimon ----

int EffectiveModel::count(SlotOrigin o) const {
    int n = 0;
    for (const SlotStatus &s : slots) n += s.origin == o;
    return n;
}

int EffectiveModel::missingRequired() const {
    int n = 0;
    for (const SlotStatus &s : slots) n += s.required && s.origin == SlotOrigin::Missing;
    return n;
}

namespace {

void markRequired(EffectiveModel &e) {
    const ModelSlotNeed *need = nullptr;
    const int n = modelSlotNeeds(e.partner ? 1 : 0, &need);
    for (int i = 0; i < n; i++)
        if (need[i].slot >= 0 && need[i].slot < static_cast<int>(e.slots.size())) e.slots[static_cast<size_t>(need[i].slot)].required = true;
}

std::vector<SlotStatus> blankSlots() {
    std::vector<SlotStatus> v(MV_SLOTS);
    for (int i = 0; i < MV_SLOTS; i++) v[static_cast<size_t>(i)].slot = i;
    return v;
}

} // namespace

bool modelEffective(const std::string &mod, const std::string &modDir, const std::string &key, bool partner, EffectiveModel &out) {
    out = EffectiveModel();
    out.partner = partner;
    out.slots = blankSlots();
    markRequired(out);
    ModelDonors d;
    if (modelDonorsOf(modDir, key, d)) {
        // by reference: the loader's row takes the model file of one fighter and the motions file of another (digimon_ext.c); the viewer bakes the exported folders of
        // both (the same bake the original's viewer shows) and combines them with the same rule (model_view.h modelViewCombine)
        out.byReference = true;
        out.modelId = d.model;
        out.motionsId = d.motions;
        out.fill = d.fill;
        std::vector<uint8_t> a, b;
        std::string why;
        const std::string fa = ModelDoc::originalFolder(d.model), fb = ModelDoc::originalFolder(d.motions);
        if (fa.empty() || fb.empty()) {
            out.why = trf("The model of fighter %d is not in the exported data (File > Export the game's data...)", fa.empty() ? d.model : d.motions);
            return false;
        }
        if (!modelBakeFolder(fa, a, out.lines, why)) {
            out.why = why;
            return false;
        }
        if (d.motions == d.model) b = a;
        else if (!modelBakeFolder(fb, b, out.lines, why)) {
            out.why = why;
            return false;
        }
        uint8_t *combined = nullptr;
        size_t len = 0;
        char err[300];
        int fill = d.fill;
        if (modelViewCombine(a.data(), a.size(), b.data(), b.size(), fill, &combined, &len, err, sizeof err) != 0 && fill >= 0) {
            ModelLine l;
            l.text = trf("\"fill\" rejected: %s", err);
            l.warning = true;
            out.lines.push_back(l);
            fill = -1;
            combined = nullptr;
            if (modelViewCombine(a.data(), a.size(), b.data(), b.size(), -1, &combined, &len, err, sizeof err) != 0) combined = nullptr;
        }
        if (combined == nullptr) {
            out.why = err;
            return false;
        }
        out.fill = fill;
        out.blob.assign(combined, combined + len);
        std::free(combined);
        const uint64_t mb = modelBlobSlots(b.data(), b.size()), mc = modelBlobSlots(out.blob.data(), out.blob.size());
        for (SlotStatus &s : out.slots) {
            if (mb >> s.slot & 1) {
                s.origin = SlotOrigin::Inherited;
                s.from = "dw3:digimon/" + std::to_string(d.motions);
            } else if (mc >> s.slot & 1) {
                s.origin = SlotOrigin::Filled;
                s.from = trf("slot %d", fill);
            }
        }
        out.ok = true;
        return true;
    }
    ModelDoc doc;
    std::string why;
    if (!doc.open(mod, modDir, key, why)) {
        out.why = why;
        return false;
    }
    out.lines = doc.lines();
    if (!doc.bakeOk() || doc.blob().empty()) {
        out.why = out.lines.empty() ? tr("Nothing to show yet: the baker did not take this model.") : out.lines.back().text;
        return false;
    }
    out.blob = doc.blob();
    const uint64_t mask = modelBlobSlots(out.blob.data(), out.blob.size());
    const bool anyFill = doc.base().hasFill || (doc.hasOriginal() && doc.original().hasFill);
    for (const ModelSlot &s : doc.base().slots)
        if (s.kind != 1) out.ownSlots.push_back(s.slot);
    for (SlotStatus &s : out.slots) {
        if (!(mask >> s.slot & 1)) continue;
        bool explicitOwn = false, inOriginal = false;
        for (const ModelSlot &o : doc.base().slots) explicitOwn = explicitOwn || o.slot == s.slot;
        if (doc.hasOriginal())
            for (const ModelSlot &o : doc.original().slots) inOriginal = inOriginal || o.slot == s.slot;
        if (explicitOwn) {
            s.origin = SlotOrigin::Own;
        } else if (inOriginal) {
            s.origin = SlotOrigin::Inherited;
            s.from = doc.base().from;
        } else if (anyFill && !doc.base().slots.empty()) {
            s.origin = SlotOrigin::Filled;
            s.from = tr("the fill");
        } else {
            s.origin = SlotOrigin::Own;
        }
    }
    out.ok = true;
    return true;
}

bool modelInheritCommon(const std::string &mod, const std::string &modDir, const std::string &key, bool partner, int source, std::vector<int> &added, std::string &before, std::string &why) {
    added.clear();
    EffectiveModel e;
    if (!modelEffective(mod, modDir, key, partner, e)) {
        why = e.why;
        return false;
    }
    if (e.byReference) {
        why = tr("This Digimon takes its model by reference: add a \"fill\" slot to the model field of its digimon.json instead.");
        return false;
    }
    if (e.ownSlots.empty()) {
        why = tr("This model has no motion map of its own to copy from: give it at least the idle (slot 0) first.");
        return false;
    }
    if (source >= 0 && std::find(e.ownSlots.begin(), e.ownSlots.end(), source) == e.ownSlots.end()) {
        why = trf("Slot %d has no animation of its own, so it cannot be copied", source);
        return false;
    }
    ModelDoc d;
    if (!d.open(mod, modDir, key, why)) return false;
    before = readAll(d.file());
    auto has = [&](int s) { return std::find(e.ownSlots.begin(), e.ownSlots.end(), s) != e.ownSlots.end(); };
    for (const SlotStatus &s : e.slots) {
        if (!s.required || s.origin != SlotOrigin::Missing) continue;
        int from = source;
        if (from < 0) { // the role's own: the hit for dodge, the hits and the KO; the first attack for the entries of the techniques; else the idle
            if ((s.slot == 2 || s.slot == 4 || s.slot == 10) && has(3)) from = 3;
            else if ((s.slot == 13 || s.slot == 20 || s.slot == 32) && has(14)) from = 14;
            else if (has(0) && s.slot != 0) from = 0;
            else from = e.ownSlots.front();
        }
        ModelSlot n;
        n.slot = s.slot;
        n.kind = 1;
        n.copy = from;
        d.cur.slots.push_back(n);
        added.push_back(s.slot);
    }
    if (added.empty()) {
        why = tr("Nothing the game needs is missing.");
        return false;
    }
    std::sort(d.cur.slots.begin(), d.cur.slots.end(), [](const ModelSlot &x, const ModelSlot &y) { return x.slot < y.slot; });
    d.touch();
    if (!d.save(why)) {
        added.clear();
        return false;
    }
    return true;
}

// ---- W35c: the person's own texture and glTF ----

namespace {

// A uri of a glTF that is a plain relative file next to it: no scheme, no data:, no absolute path, no "..".
bool plainRelativeUri(const std::string &u) {
    if (u.empty() || u[0] == '/' || u[0] == '\\' || u.find("..") != std::string::npos || u.find(':') != std::string::npos || u.find('%') != std::string::npos) return false;
    return true;
}

// The uris of "buffers" and "images" of a glTF, in order; `ok` false when the file is not a JSON glTF.
bool gltfUris(const std::string &text, std::vector<std::string> &buffers, std::vector<std::string> &images, bool &hasMesh) {
    ExtJson j;
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return false;
    const ExtJson *m = extJsonGet(&j, "meshes");
    hasMesh = m != nullptr && m->t == 4 && m->n > 0;
    for (const char *name : {"buffers", "images"}) {
        const ExtJson *a = extJsonGet(&j, name);
        for (int i = 0; a != nullptr && a->t == 4 && i < a->n; i++) {
            const std::string u = strOf(&a->v[i], "uri");
            if (!u.empty() && u.rfind("data:", 0) != 0) (name[0] == 'b' ? buffers : images).push_back(u);
        }
    }
    extJsonFree(&j);
    return true;
}

} // namespace

std::string modelTextureName(const std::string &folder, const std::string &gltfFile) {
    std::vector<std::string> b, im;
    bool mesh = false;
    if (gltfFile.size() > 5 && gltfFile.compare(gltfFile.size() - 5, 5, ".gltf") == 0 && gltfUris(readAll(folder + "/" + gltfFile), b, im, mesh) && !im.empty() && plainRelativeUri(im.front()) &&
        im.front().size() > 4 && im.front().compare(im.front().size() - 4, 4, ".png") == 0)
        return im.front();
    return "model.png";
}

bool modelReplaceTexture(const std::string &folder, const std::string &gltfFile, const std::string &srcPng, const std::string &originalFolder, std::string &written, std::string &why) {
    const std::string bytes = readAll(srcPng);
    if (bytes.empty()) { why = tr("The file cannot be read."); return false; }
    PngImage img;
    char reason[200];
    if (pngReadPicture(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), &img, reason, sizeof reason) != 0) {
        why = trf("This is not a PNG the baker reads (8-bit, indexed or truecolor): %s", reason);
        return false;
    }
    const int w = img.w, h = img.h;
    pngImageFree(&img);
    if (w < 8 || h < 8 || w > 4096 || h > 4096) { why = trf("The texture is %dx%d: it must be between 8 and 4096 pixels a side.", w, h); return false; }
    if (!originalFolder.empty()) {
        const std::string orig = readAll(originalFolder + "/model.png");
        PngImage o;
        if (!orig.empty() && pngReadPicture(reinterpret_cast<const uint8_t *>(orig.data()), orig.size(), &o, nullptr, 0) == 0) {
            const int ow = o.w, oh = o.h;
            pngImageFree(&o);
            if (ow != w || oh != h) {
                why = trf("The texture is %dx%d and the original's is %dx%d: keep the original's size and UV layout (paint over its model.png), or bring your own glTF.", w, h, ow, oh);
                return false;
            }
        }
    }
    written = modelTextureName(folder, gltfFile);
    std::error_code ec;
    fs::create_directories(fs::path(folder) / fs::path(written).parent_path(), ec);
    std::ofstream out(fs::path(folder) / written, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!out) { why = trf("Could not write %s", written.c_str()); return false; }
    return true;
}

bool modelBringGltf(const std::string &folder, const std::string &gltfFile, const std::string &srcGltf, std::string &why) {
    const std::string text = readAll(srcGltf);
    std::vector<std::string> buffers, images;
    bool mesh = false;
    if (!gltfUris(text, buffers, images, mesh)) { why = tr("This is not a glTF 2.0 JSON file (a .glb is not read here: export a .gltf with a separate .bin and PNG)."); return false; }
    if (!mesh) { why = tr("The glTF has no mesh."); return false; }
    const fs::path from = fs::path(srcGltf).parent_path();
    std::vector<std::string> files = buffers;
    files.insert(files.end(), images.begin(), images.end());
    std::error_code ec;
    for (const std::string &f : files) {
        if (!plainRelativeUri(f)) { why = trf("The glTF names %s: a file next to it with a plain relative name is needed.", f.c_str()); return false; }
        if (!fs::is_regular_file(from / f, ec)) { why = trf("The glTF names %s, which is not next to it.", f.c_str()); return false; }
    }
    fs::create_directories(folder, ec);
    for (const std::string &f : files) {
        fs::create_directories((fs::path(folder) / f).parent_path(), ec);
        fs::copy_file(from / f, fs::path(folder) / f, fs::copy_options::overwrite_existing, ec);
        if (ec) { why = trf("Could not write %s", f.c_str()); return false; }
    }
    std::ofstream out(fs::path(folder) / gltfFile, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out) { why = trf("Could not write %s", gltfFile.c_str()); return false; }
    return true;
}
