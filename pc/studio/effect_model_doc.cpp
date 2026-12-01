// Bringing a 3D effect model in; see effect_model_doc.h.
#include "effect_model_doc.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>

#include "i18n.h"
#include "model_doc.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/effect_model_mod.h"
}

namespace fs = std::filesystem;

namespace {

// The name of the glTF's first animation.
bool firstAnimation(const std::string &gltf, std::string &name, std::string &why) {
    const std::string text = recordReadFile(gltf);
    ExtJson root;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) {
        why = tr("This is not a glTF 2.0 JSON file.");
        return false;
    }
    const ExtJson *anims = extJsonGet(&root, "animations");
    bool ok = false;
    if (anims != nullptr && anims->t == 4 && anims->n > 0) {
        const ExtJson *n = extJsonGet(&anims->v[0], "name");
        if (n != nullptr && n->t == 1 && n->str[0] != '\0') {
            name = n->str;
            ok = true;
        }
    }
    extJsonFree(&root);
    if (!ok) why = tr("The glTF has no named animation: an effect model plays its first animation (the motion the game waits for), so the model needs one.");
    return ok;
}

} // namespace

bool effectModelImport(const std::string &mod, const std::string &name, const std::string &srcGltf, int fitHeight, int &id, std::string &why) {
    id = -1;
    const std::string modDir = recordModDir(mod);
    if (modDir.empty()) {
        why = tr("No such mod.");
        return false;
    }
    if (!extValidKey(name.c_str())) {
        why = tr("The name is 1 to 48 characters of a-z, 0-9, - and _.");
        return false;
    }
    const std::string dir = modDir + "/effect-models/" + name;
    std::error_code ec;
    if (fs::exists(dir, ec)) {
        why = tr("The mod already has an effect model with that name.");
        return false;
    }
    std::string anim;
    if (!firstAnimation(srcGltf, anim, why)) return false;
    auto undo = [&]() { fs::remove_all(dir, ec); };
    if (!modelBringGltf(dir, "model.gltf", srcGltf, why)) {
        undo();
        return false;
    }
    ExtJsonBuf b{};
    extJsonBufPut(&b, "{\n  \"format\": \"model-src-v1\",\n  \"name\": ");
    extJsonPutString(&b, name.c_str());
    extJsonBufPut(&b, ",\n  \"gltf\": \"model.gltf\",\n  \"fitHeight\": ");
    extJsonPutNumber(&b, fitHeight > 0 ? fitHeight : 700);
    // slots 0 and 1 (the baker asks for both; the game's effect model task plays the first and ends when it does): the animation once. "loop": true keeps it until the script ends.
    extJsonBufPut(&b, ",\n  \"motions\": {\"0\": {\"animation\": ");
    extJsonPutString(&b, anim.c_str());
    extJsonBufPut(&b, ", \"loop\": false}, \"1\": {\"animation\": ");
    extJsonPutString(&b, anim.c_str());
    extJsonBufPut(&b, ", \"loop\": false}}\n}\n");
    const bool wrote = !b.failed && recordWriteWholeFile(dir + "/model.json", std::string(b.data, b.len), why);
    extJsonBufFree(&b);
    if (!wrote) {
        undo();
        if (why.empty()) why = "out of memory";
        return false;
    }
    uint8_t *blob = nullptr;
    size_t len = 0;
    char w[300] = "";
    if (emodBakeFolder(dir.c_str(), &blob, &len, w, sizeof w) != 0) {
        undo();
        why = w;
        return false;
    }
    std::free(blob);
    emodLoad();
    id = emodIdOfName((mod + ":" + name).c_str());
    return id >= 0;
}

bool effectModelRemove(const std::string &mod, const std::string &name, std::string &why) {
    const std::string modDir = recordModDir(mod);
    if (modDir.empty() || !extValidKey(name.c_str())) {
        why = tr("No such effect model.");
        return false;
    }
    std::error_code ec;
    fs::remove_all(modDir + "/effect-models/" + name, ec);
    emodLoad();
    return !ec;
}
