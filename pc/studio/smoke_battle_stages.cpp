// The headless proof of the battle stages; see smoke_battle_stages.h.
#include "smoke_battle_stages.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#include "battle_stages.h"
#include "model_doc.h"
#include "model_hash.h"
#include "records_model.h"
#include "tech_player.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

// Every original fighter and effect model parses as it did before the reader learned pages and blend modes.
bool checkLegacyModels(std::string &err, const char *want) {
    ModelHashes h;
    if (!hashGameModels(h)) return fail(err, "an original fighter's model did not parse");
    std::printf("battle stages: models parsed as before: %d fighters (hash %016llx), %d effect models (hash %016llx)\n", h.fighters, static_cast<unsigned long long>(h.fightersHash), h.effects, static_cast<unsigned long long>(h.effectsHash));
    if (h.fighters < 200 || h.effects < 100) return fail(err, "fewer fighters or effect models parsed than the game has");
    if (want != nullptr) {
        unsigned long long f = 0, e = 0;
        if (std::sscanf(want, "%llx %llx", &f, &e) != 2) return fail(err, "DW3_MODEL_HASH_EXPECT is not \"<fighters hash> <effects hash>\"");
        if (f != h.fightersHash || e != h.effectsHash) return fail(err, "the fighters' or the effect models' parse differs from the one expected: the reader changed what it gives for models that were there before");
        std::printf("battle stages: the hashes are the expected ones (the fighters and effect models parse as before)\n");
    }
    return true;
}

// W37 L259 probe: the expectation does fail when the hashes differ (a one-bit change in the first hash).
bool checkMismatchFails() {
    ModelHashes h;
    if (!hashGameModels(h)) return false;
    char wrong[64];
    std::snprintf(wrong, sizeof wrong, "%llx %llx", static_cast<unsigned long long>(h.fightersHash ^ 1), static_cast<unsigned long long>(h.effectsHash));
    std::string why;
    if (checkLegacyModels(why, wrong)) return false;
    std::snprintf(wrong, sizeof wrong, "%llx %llx", static_cast<unsigned long long>(h.fightersHash), static_cast<unsigned long long>(h.effectsHash ^ 1));
    if (checkLegacyModels(why, wrong)) return false;
    std::printf("battle stages: a mismatched DW3_MODEL_HASH_EXPECT fails (%s)\n", why.c_str());
    return true;
}

} // namespace

bool runBattleStagesTest(std::string &err) {
    if (!recordDiscReady()) return fail(err, "this proof needs the disc as boot's first argument");
    const std::vector<BattleStage> &table = battleStageTable();
    std::printf("battle stages: the table has %zu rows\n", table.size());
    if (table.size() != 57) return fail(err, "the stage table does not have its 57 rows");
    for (size_t i = 0; i < table.size(); i++) {
        const BattleStage &s = table[i];
        if (s.model == 0 || (s.model >> 16) == 0) return fail(err, "stage " + std::to_string(i) + " has no model file");
        if (s.motions != 0 && (s.motions >> 16) != (s.model >> 16)) return fail(err, "stage " + std::to_string(i) + " keeps its motions in another file than its model");
        if (s.nNoBounds < 0 || s.nNoBounds > BSTAGE_NO_BOUNDS) return fail(err, "stage " + std::to_string(i) + " has a bad noBounds list");
    }
    if (std::getenv("DW3_STAGE_DUMP") != nullptr) { // the rows, to look at what the table holds (DW3_STAGE_DUMP=1)
        for (size_t i = 0; i < table.size(); i++) {
            const BattleStage &s = table[i];
            std::printf("battle stages: dump: stage %zu model %x motions %x music %d bg (%d,%d,%d) ambient (%d,%d,%d)", i, s.model, s.motions, s.music, s.bg[0], s.bg[1], s.bg[2], s.ambient[0], s.ambient[1], s.ambient[2]);
            for (int l = 0; l < BSTAGE_LIGHTS; l++) std::printf(" L%d dir (%d,%d,%d) col (%d,%d,%d)", l, s.light[l].dir[0], s.light[l].dir[1], s.light[l].dir[2], s.light[l].colour[0], s.light[l].colour[1], s.light[l].colour[2]);
            std::printf("\n");
        }
    }
    const std::vector<int> distinct = battleStageDistinctModels();
    // some camera rows to look through: the partner stand-in's and the enemy stand-in's
    std::vector<MvView> views;
    for (const bool partner : {true, false}) {
        const int f = techPlayStandIn(partner);
        ModelCameras cams;
        std::string why;
        if (f < 0 || !modelCamerasOf(f, cams, why)) continue;
        for (const MvCamRow &row : cams.rows) {
            MvView v;
            modelViewFromRow(&row, &v);
            views.push_back(v);
        }
    }
    if (views.empty()) return fail(err, "no fighter camera is in the exported data (File > Export the game's data...)");
    long polys = 0, textured = 0, flat = 0, abrPolys[5] = {0, 0, 0, 0, 0}, otherDepth = 0, motions = 0, noBoundsBones = 0;
    int pageCount[MV_PAGES + 1] = {0}, withNoBounds = 0, shown = 0;
    for (int id : distinct) {
        BattleStageScene *st = battleStageScene(id);
        if (!st->ok) return fail(err, "stage " + std::to_string(id) + " did not open: " + st->why);
        const ModelView &mv = st->scene.view();
        if (!mv.hasTexture || mv.npages < 1) return fail(err, "stage " + std::to_string(id) + " has no texture");
        pageCount[mv.npages]++;
        if (st->motionSlot >= 0) motions++;
        for (int b = 1; b < mv.nbones; b++)
            for (int p = 0; p < mv.bones[b].np; p++) {
                const MvPoly &q = mv.bones[b].p[p];
                polys++;
                if (q.abr > 4) return fail(err, "stage " + std::to_string(id) + " has a blend mode the PS1 does not");
                abrPolys[q.abr]++;
                if (!q.textured) {
                    flat++;
                    continue;
                }
                textured++;
                if (q.tpMode != 0) otherDepth++;
                if (q.page >= mv.npages) return fail(err, "stage " + std::to_string(id) + " has a polygon on page " + std::to_string(q.page) + " of " + std::to_string(mv.npages));
                if (q.clutX + 15 >= 64 * mv.npages || q.clutY >= MV_TEX) return fail(err, "stage " + std::to_string(id) + " has a CLUT outside its pages");
            }
        // its row's noBounds bones are bones of the model
        for (int k = 0; k < table[static_cast<size_t>(id)].nNoBounds; k++) {
            if (table[static_cast<size_t>(id)].noBounds[k] >= mv.nbones) return fail(err, "stage " + std::to_string(id) + " lists a noBounds bone the model does not have");
            noBoundsBones++;
        }
        if (table[static_cast<size_t>(id)].nNoBounds > 0) withNoBounds++;
        // seen through the cameras it has polygons (the stage is a backdrop: some camera must see it)
        SceneBattleView bv;
        SceneCamera cam;
        cam.place.on = true;
        cam.lights = &st->lights;
        ScenePose pose;
        battleStagePose(*st, 0, pose);
        size_t most = 0;
        for (const MvView &v : views) {
            bv.view = v;
            cam.battle = &bv;
            std::vector<SceneTri> tris;
            st->scene.triangles(pose, cam, 1.f, false, tris);
            most = std::max(most, tris.size());
        }
        if (most == 0) return fail(err, "stage " + std::to_string(id) + " shows no polygon through any fighter camera");
        shown++;
    }
    std::printf("battle stages: %zu distinct stage models of %zu rows, all open; pages: 1 page x%d, 2 x%d, 3 x%d, more x%d; %ld polygons (%ld textured, %ld flat), blends none/B2+F2/B+F/B-F/B+F4: %ld/%ld/%ld/%ld/%ld; %ld with a texture depth other than 4 bit; %ld stages play a motion; %d have noBounds bones (%ld bones); %d show polygons through some of %zu fighter cameras\n",
                distinct.size(), table.size(), pageCount[1], pageCount[2], pageCount[3], pageCount[4], polys, textured, flat, abrPolys[0], abrPolys[1], abrPolys[2], abrPolys[3], abrPolys[4], otherDepth, motions, withNoBounds, noBoundsBones, shown, views.size());
    if (otherDepth != 0) return fail(err, "a stage polygon uses a texture depth the viewer does not read");
    // the stage's names, and the music of each
    std::set<int> music;
    for (const BattleStage &s : table) music.insert(s.music);
    std::printf("battle stages: %zu music slots used (-1 for none)\n", music.size());
    if (battleStageName(5) != "Stage 5") return fail(err, "a stage is named by its number");
    battleStagesFree();
    if (!checkLegacyModels(err, std::getenv("DW3_MODEL_HASH_EXPECT"))) return false;
    if (!checkMismatchFails()) return fail(err, "a mismatched DW3_MODEL_HASH_EXPECT did not fail");
    std::printf("studio: battle stages ok\n");
    return true;
}
