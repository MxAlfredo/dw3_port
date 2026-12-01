// The game's battle stages as scenes; see battle_stages.h.
#include "battle_stages.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <memory>

#include "card_face.h"
#include "inspector.h"
#include "i18n.h"
#include "records_model.h"
#include "theme.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/digimon_ext.h"
}

namespace {

constexpr int kFightStagesFile = 0x1CB; // FILE_FIGHT_STAGES of the EU disc (include/battle/battle_mode/stage.h)

std::vector<BattleStage> gTable;
bool gTableRead = false;
std::map<int, std::unique_ptr<BattleStageScene>> gScenes;

// The game's light as the scene shades with it. The table's ambient is SetBackColor's: 0..255, where 128 leaves the texture as it is (a polygon is drawn texel * colour / 128); the lights'
// colours are on the same scale. The picture cannot go brighter than the texture, so 128 is where the shade tops out.
void makeLights(const BattleStage &row, SceneLights &out) {
    double rows[BSTAGE_LIGHTS][3];
    battleStageLightRows(&row, rows);
    for (int i = 0; i < BSTAGE_LIGHTS; i++)
        for (int k = 0; k < 3; k++) {
            out.row[i][k] = rows[i][k];
            out.colour[i][k] = static_cast<float>(row.light[i].colour[k]) / 128.f;
        }
    for (int k = 0; k < 3; k++) out.ambient[k] = static_cast<float>(row.ambient[k]) / 128.f;
}

} // namespace

const std::vector<BattleStage> &battleStageTable() {
    if (gTableRead && !(gTable.empty() && recordDiscReady())) return gTable;
    gTableRead = true;
    gTable.clear();
    if (!recordDiscReady()) return gTable;
    size_t len = 0;
    unsigned char *bytes = digimonExtDiscFile(kFightStagesFile, &len);
    if (bytes == nullptr) return gTable;
    const int n = battleStageParse(bytes, len, nullptr, 0);
    gTable.resize(static_cast<size_t>(n));
    battleStageParse(bytes, len, gTable.data(), n);
    std::free(bytes);
    return gTable;
}

int battleStageCount() { return static_cast<int>(battleStageTable().size()); }

std::string battleStageName(int id) { return trf("Stage %d", id); }

std::vector<int> battleStageDistinctModels() {
    std::vector<int> out;
    std::vector<unsigned> seen;
    const std::vector<BattleStage> &t = battleStageTable();
    for (size_t i = 0; i < t.size(); i++) {
        if (std::find(seen.begin(), seen.end(), t[i].model) != seen.end()) continue;
        seen.push_back(t[i].model);
        out.push_back(static_cast<int>(i));
    }
    return out;
}

BattleStageScene *battleStageScene(int id) {
    auto it = gScenes.find(id);
    if (it != gScenes.end()) return it->second.get();
    auto st = std::make_unique<BattleStageScene>();
    BattleStageScene *raw = st.get();
    raw->id = id;
    gScenes[id] = std::move(st);
    const std::vector<BattleStage> &t = battleStageTable();
    if (id < 0 || static_cast<size_t>(id) >= t.size()) {
        raw->why = trf("The game has no stage %d.", id);
        return raw;
    }
    const BattleStage &row = t[static_cast<size_t>(id)];
    makeLights(row, raw->lights);
    size_t len = 0;
    unsigned char *bytes = digimonExtDiscFile(static_cast<int>(row.model >> 16), &len);
    if (bytes == nullptr) {
        raw->why = trf("Stage %d cannot be read from the disc.", id);
        return raw;
    }
    std::vector<uint8_t> file(bytes, bytes + len);
    std::free(bytes);
    std::string why;
    const bool sameFile = row.motions == 0 || (row.motions >> 16) == (row.model >> 16);
    if (!sameFile) {
        raw->why = trf("Stage %d keeps its motions in another file.", id);
        return raw;
    }
    if (!raw->scene.loadEntries(file, static_cast<int>(row.model & 0xFFFF), row.motions == 0 ? 0 : static_cast<int>(row.motions & 0xFFFF), why)) {
        raw->why = trf("Stage %d was not read: %s", id, why.c_str());
        return raw;
    }
    raw->motionSlot = raw->scene.view().nsteps[0] > 0 ? 0 : -1;
    raw->ok = true;
    return raw;
}

void battleStagePose(const BattleStageScene &st, int tick, ScenePose &out) {
    if (st.motionSlot < 0) {
        st.scene.poseFrame(st.scene.restFrame(), out);
        return;
    }
    std::vector<MvTick> ticks;
    int loopFrom = -1;
    const int n = st.scene.ticks(st.motionSlot, ticks, loopFrom);
    if (n == 0) {
        st.scene.poseFrame(st.scene.restFrame(), out);
        return;
    }
    int t = std::max(0, tick);
    if (t >= n) t = loopFrom >= 0 ? loopFrom + (t - n) % std::max(1, n - loopFrom) : n - 1;
    st.scene.poseTick(ticks, std::clamp(t, 0, n - 1), out);
}

void battleStageClearColour(int id, uint8_t rgb[3]) {
    const std::vector<BattleStage> &t = battleStageTable();
    if (id < 0 || static_cast<size_t>(id) >= t.size()) {
        rgb[0] = rgb[1] = rgb[2] = 1;
        return;
    }
    battleStageClear(&t[static_cast<size_t>(id)], rgb);
}

namespace {

// ImGui blends with SRC_ALPHA / ONE_MINUS_SRC_ALPHA, which is the PS1's mode 0 (B/2 + F/2) at an alpha of one half. The others are put on the GPU by a callback in the draw list:
// B + F is (SRC_ALPHA, ONE) at full alpha, B - F is the same with the reverse-subtract equation, B + F/4 is it at an alpha of a quarter.
void setBlend(const ImDrawList *, const ImDrawCmd *cmd) {
    static PFNGLBLENDEQUATIONPROC blendEquation = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        blendEquation = reinterpret_cast<PFNGLBLENDEQUATIONPROC>(SDL_GL_GetProcAddress("glBlendEquation"));
    }
    const int abr = static_cast<int>(reinterpret_cast<intptr_t>(cmd->UserCallbackData));
    if (blendEquation != nullptr) blendEquation(abr == 3 ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
}

} // namespace

int drawBattleStage(ImDrawList *dl, ImVec2 centre, float ppu, const MvView *view, const SceneCamera &orbit, float orbitPpu, const double focus[3], BattleStageScene &st, int tick, bool bothSides) {
    if (!st.ok) return 0;
    if (st.tex == 0 && !st.scene.texture().empty()) st.tex = cardFaceTexture(0, st.scene.texture().data(), st.scene.textureWidth(), MV_TEX);
    ScenePose pose;
    battleStagePose(st, tick, pose);
    SceneCamera cam = orbit;
    SceneBattleView bv;
    cam.place.on = true; // the stage stands at the origin, turned by nothing
    for (int a = 0; a < 3; a++) {
        cam.place.pos[a] = 0;
        cam.place.rot[a] = 0;
        cam.place.focus[a] = focus[a];
    }
    cam.lights = &st.lights;
    if (view != nullptr) {
        bv.view = *view;
        cam.battle = &bv;
    } else {
        cam.battle = nullptr;
    }
    std::vector<SceneTri> tris;
    st.scene.triangles(pose, cam, view != nullptr ? ppu : orbitPpu, bothSides, tris);
    const ImVec2 c = centre;
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    size_t i = 0;
    while (i < tris.size()) { // runs of one blend and one kind of polygon, in the order drawn (far to near)
        size_t j = i;
        const bool textured = tris[i].textured && st.tex != 0;
        const int abr = tris[i].abr;
        while (j < tris.size() && (tris[j].textured && st.tex != 0) == textured && tris[j].abr == abr) j++;
        if (abr >= 2) dl->AddCallback(setBlend, reinterpret_cast<void *>(static_cast<intptr_t>(abr)));
        const int alpha = abr == 1 ? 128 : abr == 4 ? 64 : 255;
        if (textured) dl->PushTexture(ImTextureRef(static_cast<ImTextureID>(st.tex)));
        dl->PrimReserve(static_cast<int>(j - i) * 3, static_cast<int>(j - i) * 3);
        for (size_t q = i; q < j; q++)
            for (int k = 0; k < 3; k++) {
                const SceneTri &t = tris[q];
                const int r = static_cast<int>(std::clamp(t.tint[k][0], 0.f, 1.f) * 255.f), g = static_cast<int>(std::clamp(t.tint[k][1], 0.f, 1.f) * 255.f),
                          b = static_cast<int>(std::clamp(t.tint[k][2], 0.f, 1.f) * 255.f);
                dl->PrimVtx(ImVec2(c.x + t.x[k], c.y + t.y[k]), textured ? ImVec2(t.u[k], t.v[k]) : white, IM_COL32(r, g, b, alpha));
            }
        if (textured) dl->PopTexture();
        if (abr >= 2) dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
        i = j;
    }
    return static_cast<int>(tris.size());
}

void battleStagesFree() {
    for (auto &kv : gScenes) cardFaceFreeTexture(kv.second->tex);
    gScenes.clear();
}

void drawBattleStageInfo(int id) {
    const std::vector<BattleStage> &t = battleStageTable();
    if (id < 0 || static_cast<size_t>(id) >= t.size()) {
        ImGui::TextWrapped("%s", tr("No stage."));
        return;
    }
    const BattleStage &row = t[static_cast<size_t>(id)];
    BattleStageScene *st = battleStageScene(id);
    ImGui::TextColored(themeTextMuted(), "%s", tr("An original of the game: read-only."));
    ImGui::TextWrapped("%s", trf("Model: file %d, entry %d", static_cast<int>(row.model >> 16), static_cast<int>(row.model & 0xFFFF)).c_str());
    if (row.motions != 0) ImGui::TextWrapped("%s", trf("Motions: file %d, entry %d", static_cast<int>(row.motions >> 16), static_cast<int>(row.motions & 0xFFFF)).c_str());
    else ImGui::TextWrapped("%s", tr("No motions: the stage stands still."));
    ImGui::TextWrapped("%s", row.music >= 0 ? trf("Music: slot %d", row.music).c_str() : tr("No music of its own."));
    uint8_t clear[3];
    battleStageClear(&row, clear);
    ImGui::ColorButton("##stagebg", ImVec4(clear[0] / 255.f, clear[1] / 255.f, clear[2] / 255.f, 1.f), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(ImGui::GetFontSize(), ImGui::GetFontSize()));
    ImGui::SameLine();
    ImGui::TextWrapped("%s", trf("The screen clears to (%d, %d, %d); a black background is drawn as (1, 1, 1).", clear[0], clear[1], clear[2]).c_str());
    std::string bones;
    for (int i = 0; i < row.nNoBounds; i++) bones += (i ? ", " : "") + std::to_string(row.noBounds[i]);
    ImGui::TextWrapped("%s", row.nNoBounds > 0 ? trf("Bones drawn even when their box seems off screen: %s", bones.c_str()).c_str() : tr("Every bone has its bounds checked."));
    ImGui::SeparatorText(tr("Lights"));
    for (int i = 0; i < BSTAGE_LIGHTS; i++) {
        const BattleStageLight &l = row.light[i];
        if (l.dir[0] == 0 && l.dir[1] == 0 && l.dir[2] == 0) ImGui::TextWrapped("%s", trf("Light %d: off", i + 1).c_str());
        else ImGui::TextWrapped("%s", trf("Light %d: direction (%d, %d, %d), colour (%d, %d, %d)", i + 1, l.dir[0], l.dir[1], l.dir[2], l.colour[0], l.colour[1], l.colour[2]).c_str());
    }
    ImGui::TextWrapped("%s", trf("Ambient colour (%d, %d, %d)", row.ambient[0], row.ambient[1], row.ambient[2]).c_str());
    ImGui::SeparatorText(tr("Model"));
    if (!st->ok) {
        ImGui::TextColored(themeError(), "%s", st->why.c_str());
        return;
    }
    const ModelView &mv = st->scene.view();
    int polys = 0, blended = 0;
    for (int b = 1; b < mv.nbones; b++)
        for (int p = 0; p < mv.bones[b].np; p++) {
            polys++;
            blended += mv.bones[b].p[p].abr != 0;
        }
    ImGui::TextWrapped("%s", trf("%d bones, %d polygons (%d semi-transparent), %d texture pages", mv.nbones - 1, polys, blended, mv.npages).c_str());
    ImGui::TextWrapped("%s", st->motionSlot >= 0 ? tr("It plays its motion 0, looping.") : tr("It has no motion to play."));
}

void inspectBattleStage(int id) { inspectorSetSelection(battleStageName(id), [id]() { drawBattleStageInfo(id); }); }
