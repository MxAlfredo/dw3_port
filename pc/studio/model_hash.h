// A hash of what the model reader parsed (geometry, UVs, CLUTs, keys, motions and the first texture page's pixels) for every original fighter and every effect model of
// the game, read from the disc at run time: nothing of the game is stored. W37g gave the reader pages and blend modes; the hash does not look at those, so a run before
// and after the change must print the same numbers for the models that were there before (docs/modding/battle-stages.md).
#ifndef DW3_STUDIO_MODEL_HASH_H
#define DW3_STUDIO_MODEL_HASH_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/battle_tables.h"
#include "../shim/digimon_ext.h"
#include "../shim/model_view.h"
}

struct ModelHashes {
    int fighters = 0, effects = 0;
    uint64_t fightersHash = 0, effectsHash = 0;
};

namespace modelhash {

struct Fnv {
    uint64_t h = 1469598103934665603ULL;
    void bytes(const void *p, size_t n) {
        const uint8_t *q = static_cast<const uint8_t *>(p);
        for (size_t i = 0; i < n; i++) h = (h ^ q[i]) * 1099511628211ULL;
    }
    template <class T> void put(const T &v) { bytes(&v, sizeof v); }
};

inline void hashModel(Fnv &f, const ModelView &mv) {
    f.put(mv.nbones);
    for (int b = 0; b < mv.nbones; b++) {
        const MvBone &bone = mv.bones[b];
        f.put(bone.parent);
        f.put(bone.nv);
        f.put(bone.nn);
        f.put(bone.np);
        if (bone.nv > 0) f.bytes(bone.v, static_cast<size_t>(bone.nv) * 6);
        if (bone.nn > 0) f.bytes(bone.n, static_cast<size_t>(bone.nn) * 6);
        for (int p = 0; p < bone.np; p++) {
            const MvPoly &q = bone.p[p];
            f.bytes(q.idx, 3);
            f.bytes(q.nrm, 3);
            f.bytes(q.uv, 6);
            f.put(q.clutX);
            f.put(q.clutY);
        }
        for (int c = 0; c < 3; c++) {
            f.put(bone.nk[c]);
            if (bone.nk[c] > 0) f.bytes(bone.k[c], static_cast<size_t>(bone.nk[c]) * sizeof(MvKey));
        }
    }
    for (int s = 0; s < MV_SLOTS; s++) {
        f.put(mv.nsteps[s]);
        if (mv.nsteps[s] > 0) f.bytes(mv.steps[s], static_cast<size_t>(mv.nsteps[s]) * sizeof(MvStep));
    }
    f.put(mv.hasTexture);
    if (mv.hasTexture) {
        // the picture the viewer draws (every pixel through its polygons' CLUT): its size is the first page's for a model of one page
        static std::vector<uint8_t> rgba;
#ifdef MV_PAGES
        rgba.assign(static_cast<size_t>(MV_TEX) * MV_TEX * 4 * MV_PAGES, 0);
        modelViewTexture(&mv, rgba.data());
        f.bytes(rgba.data(), static_cast<size_t>(MV_TEX) * MV_TEX * 4 * static_cast<size_t>(mv.npages));
#else
        rgba.assign(static_cast<size_t>(MV_TEX) * MV_TEX * 4, 0);
        modelViewTexture(&mv, rgba.data());
        f.bytes(rgba.data(), rgba.size());
#endif
#ifdef MV_PAGES
        f.bytes(mv.tex[0], sizeof mv.tex[0]);
#else
        f.bytes(mv.tex, sizeof mv.tex);
#endif
    }
}

inline bool hashFile(Fnv &f, int file, int modelEntry, int motionsEntry) {
    size_t len = 0;
    unsigned char *b = digimonExtDiscFile(file, &len);
    if (b == nullptr) return false;
    ModelView mv;
    char err[200];
    const int r = modelViewParseAt(b, len, modelEntry, motionsEntry, &mv, err, sizeof err);
    std::free(b);
    if (r != 0) return false;
    hashModel(f, mv);
    modelViewFree(&mv);
    return true;
}

} // namespace modelhash

// Every fighter the disc has (digimonExtFighterFiles 0 and a model and motions in one file) and every effect model the game names. False when a model cannot be read.
inline bool hashGameModels(ModelHashes &out) {
    modelhash::Fnv fighters, effects;
    for (int id = 0; id < 600; id++) {
        unsigned refs[3];
        if (digimonExtFighterFiles(id, refs) != 0 || (refs[0] >> 16) != (refs[1] >> 16)) continue;
        if (!modelhash::hashFile(fighters, static_cast<int>(refs[0] >> 16), static_cast<int>(refs[0] & 0xFFFF), static_cast<int>(refs[1] & 0xFFFF))) return false;
        fighters.put(id);
        out.fighters++;
    }
    int ids[512];
    const int n = battleEffectModelIds(ids, 512);
    for (int i = 0; i < n && i < 512; i++) {
        unsigned model = 0, motions = 0;
        if (!battleEffectModel(ids[i], &model, &motions) || (motions >> 16) != (model >> 16)) continue;
        if (!modelhash::hashFile(effects, static_cast<int>(model >> 16), static_cast<int>(model & 0xFFFF), static_cast<int>(motions & 0xFFFF))) continue; // a model that did not parse before does not now
        effects.put(ids[i]);
        out.effects++;
    }
    out.fightersHash = fighters.h;
    out.effectsHash = effects.h;
    return true;
}

#endif
