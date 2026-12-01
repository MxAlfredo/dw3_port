// The game's effect models as scenes; see effect_models.h.
#include "effect_models.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <memory>

#include "card_face.h"
#include "i18n.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/battle_tables.h"
#include "../shim/digimon_ext.h"
#include "../shim/effect_model_mod.h"
}

namespace {

std::map<int, std::unique_ptr<EffectModelInfo>> gModels;

} // namespace

EffectModelInfo *effectModelInfo(int id) {
    static unsigned generation = 0;
    if (generation != emodGeneration()) { // a mod's effect models were read again (W37f): the ones a mod brought may be new
        for (auto i = gModels.begin(); i != gModels.end();) {
            if (i->first >= EMOD_FIRST_ID) {
                cardFaceFreeTexture(i->second->tex);
                i = gModels.erase(i);
            } else {
                ++i;
            }
        }
        generation = emodGeneration();
    }
    auto it = gModels.find(id);
    if (it != gModels.end()) return it->second.get();
    auto m = std::make_unique<EffectModelInfo>();
    m->id = id;
    EffectModelInfo *raw = m.get();
    gModels[id] = std::move(m);
    if (const EmodEffect *mod = emodFind(id)) { // a mod's own: the baked archive, entry 1 the model and entry 0 its motions (what the battle's task is pointed at)
        const std::vector<uint8_t> blob(mod->blob, mod->blob + mod->len);
        std::string why;
        if (!raw->scene.loadEntries(blob, 1, 0, why)) {
            raw->why = trf("Effect model %s was not read: %s", emodNameOfId(id), why.c_str());
            return raw;
        }
        std::vector<int> frames;
        int loopFrom = -1;
        const int n = raw->scene.ticks(0, frames, loopFrom);
        raw->ticks = n <= 0 ? 1 : loopFrom >= 0 ? kEffectModelForever : n;
        raw->ok = true;
        return raw;
    }
    if (!battleEffectModel(id, &raw->modelRef, &raw->motionsRef)) {
        raw->why = trf("The game has no effect model %d.", id);
        return raw;
    }
    if (!recordDiscReady()) {
        raw->why = tr("The disc is not there: the game's effect models are read from it.");
        return raw;
    }
    // the game's own file: its model and its motions are entries of it (effect_model.c hands FIGHTSTG_createPlainModel the same two references)
    size_t len = 0;
    unsigned char *bytes = digimonExtDiscFile(static_cast<int>(raw->modelRef >> 16), &len);
    if (bytes == nullptr) {
        raw->why = trf("Effect model %d cannot be read from the disc.", id);
        return raw;
    }
    std::vector<uint8_t> file(bytes, bytes + len);
    std::free(bytes);
    std::string why;
    if ((raw->motionsRef >> 16) != (raw->modelRef >> 16) || !raw->scene.loadEntries(file, static_cast<int>(raw->modelRef & 0xFFFF), static_cast<int>(raw->motionsRef & 0xFFFF), why)) {
        raw->why = trf("Effect model %d was not read: %s", id, why.empty() ? tr("its motions are in another file") : why.c_str());
        return raw;
    }
    std::vector<int> frames;
    int loopFrom = -1;
    const int n = raw->scene.ticks(0, frames, loopFrom);
    raw->ticks = n <= 0 ? 1 : loopFrom >= 0 ? kEffectModelForever : n; // an effect model plays its motion 0 and ends with it (effect_model.c)
    raw->ok = true;
    return raw;
}

int effectModelTicksOf(int id) {
    const EffectModelInfo *m = effectModelInfo(id);
    return m->ok ? m->ticks : -1;
}

std::vector<int> effectModelIds() {
    int ids[512];
    const int n = battleEffectModelIds(ids, 512);
    std::vector<int> out(ids, ids + std::min(n, 512));
    for (int i = 0; i < emodCount(); i++) out.push_back(emodAt(i)->id); // the mods' own
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void effectModelsFree() {
    for (auto &kv : gModels) cardFaceFreeTexture(kv.second->tex);
    gModels.clear();
}
