// "Play technique"; see tech_play.h.
#include "tech_player.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <SDL.h>
#include <map>
#include <memory>

#include "battle_stages.h"
#include "card_face.h"
#include "effect_models.h"
#include "effects_ui.h"
#include "i18n.h"
#include "icons.h"
#include "inspector.h"
#include "model_scene.h"
#include "records_model.h"
#include "theme.h"
#include "ui_widgets.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/battle_tables.h"
#include "../shim/digimon_ext.h"
#include "../shim/sprite_fx.h"
#include "../shim/sprite_fx_mod.h"
}

namespace {

constexpr int kScreenW = 320, kScreenH = 240; // the game's screen, centred on (0, 0)
constexpr double kPi = 3.14159265358979323846;
constexpr int kOwnSlot[2] = {0, 3};

// ---- the headless half ----

int effectTicksCb(void *, int effect) { return effectTicksOf(effect); }
int effectModelTicksCb(void *, int id) { return effectModelTicksOf(id); }

int jumpCb(void *, int kind, int *height, int *speed) { return battleJump(kind, height, speed) ? 0 : -1; }

int cameraRowCb(void *ud, int side, int row, MvView *out) {
    const TechPlayData *d = static_cast<const TechPlayData *>(ud);
    return d->cameraView(side, row, out) ? 0 : -1;
}

} // namespace

// The fighter on the partner side (0) or the enemy side (1) the shots are taken from: the caster's table on its own side, the stand-in's on the other.
bool TechPlayData::cameraView(int side, int row, MvView *out) const {
    const ModelCameras &c = (side == 0) == partner_ ? casterCams_ : standCams_;
    const bool have = (side == 0) == partner_ ? casterOk_ : standIn_ >= 0;
    if (!have || c.rows.empty() || row < 0 || row >= static_cast<int>(c.rows.size())) return false;
    modelViewFromRow(&c.rows[static_cast<size_t>(row)], out);
    return true;
}

int techPlayStandIn(bool partnerSide) {
    static int cache[2] = {-2, -2};
    int &slot = cache[partnerSide ? 0 : 1];
    if (slot != -2) return slot;
    slot = -1;
    for (int id = 3; id < 471 && slot < 0; id++) {
        ModelCameras c;
        std::string why;
        if (ModelDoc::originalFolder(id).empty() || !modelCamerasOf(id, c, why)) continue;
        if (c.partner == partnerSide && !c.rows.empty()) slot = id;
    }
    return slot;
}

TechPlayData::~TechPlayData() { techTimelineFree(&play_); }

bool TechPlayData::build(const TechPlayHost &h, std::string &why) {
    techTimelineFree(&play_);
    built_ = false;
    note_.clear();
    partner_ = h.partner;
    if (!h.script.ok) {
        why = h.script.why.empty() ? std::string(tr("This technique has no script to play.")) : h.script.why;
        return false;
    }
    ctx_ = TechPlayCtx();
    ctx_.enemy = h.partner ? 0 : 1;
    casterCams_ = ModelCameras();
    standCams_ = ModelCameras();
    std::string camWhy;
    casterOk_ = h.cameraFighter >= 0 && modelCamerasOf(h.cameraFighter, casterCams_, camWhy);
    if (!casterOk_) note_ = camWhy.empty() ? std::string(tr("This Digimon names no original fighter as its template or base, so it has no camera table.")) : camWhy;
    ModelPlace targetPlace;
    int cameraTable = h.targetFighter;
    if (cameraTable < 0 && !h.targetKey.empty()) { // a Digimon of a mod: its camera donor's table, its own place
        cameraTable = modelCameraFighter(recordModDir(h.targetMod), h.targetKey);
        targetPlace = modelPlaceOf(recordModDir(h.targetMod), h.targetKey);
    }
    standIn_ = cameraTable >= 0 ? cameraTable : techPlayStandIn(!h.partner);
    std::string standWhy;
    if (standIn_ >= 0 && !modelCamerasOf(standIn_, standCams_, standWhy)) standIn_ = -1;
    // where each side stands: the caster at its own distance and height (the Digimon's own when it sets them), the stand-in at its fighter's
    ModelPlace own;
    if (!h.modDir.empty() && !h.key.empty()) own = modelPlaceOf(h.modDir, h.key);
    const int ownDistance = own.hasDistance ? own.distance : casterCams_.distance, ownHeight = own.hasHeight ? own.height : casterCams_.height;
    const int sideOwn = h.partner ? 0 : 1, sideOther = 1 - sideOwn;
    for (int slot = 0; slot < TECH_PLAY_MODELS; slot++) {
        const bool partnerSlot = slot < 3;
        const bool mine = partnerSlot == h.partner;
        int yaw = 0;
        modelViewPlace(partnerSlot ? 1 : 0, mine ? ownDistance : targetPlace.hasDistance ? targetPlace.distance : standCams_.distance, mine ? ownHeight : targetPlace.hasHeight ? targetPlace.height : standCams_.height, ctx_.home[slot], &yaw);
        ctx_.homeYaw[slot] = yaw;
    }
    ctx_.exists[kOwnSlot[sideOwn]] = 1;
    ctx_.exists[kOwnSlot[sideOther]] = 1;
    ctx_.enemyCameras = h.partner ? standCams_.cameraCount : casterCams_.cameraCount;
    // the view the battle camera has before the script's first camera command: the battle's "enemy view" (getEnemyView: the partner's last-but-the-enemy's camera row), which
    // is what the game's battle test sets before it plays a script (battle_test.c) and the wide view a fight shows; the caster's own view when that row is not there
    memset(&ctx_.startView, 0, sizeof ctx_.startView);
    if (!cameraView(0, (ctx_.enemyCameras > 0 ? ctx_.enemyCameras : 3) - 1, &ctx_.startView)) cameraView(sideOwn, h.partner ? 8 : 0, &ctx_.startView);
    ctx_.cameraRow = cameraRowCb;
    ctx_.effectModelTicks = effectModelTicksCb;
    ctx_.effectTicks = effectTicksCb;
    ctx_.jump = jumpCb;
    ctx_.ud = this;
    ScriptDecoded d{};
    d.cmd = const_cast<ScriptCmd *>(h.script.cmds.data());
    d.n = static_cast<int>(h.script.cmds.size());
    d.endTick = h.script.endTick;
    d.total = h.script.total;
    d.approx = h.script.approx;
    char err[200] = "";
    if (techTimelineBuild(&d, &ctx_, &play_, err, sizeof err) != 0) {
        why = err;
        return false;
    }
    built_ = true;
    return true;
}

// ---- the panel's half ----

namespace {

std::map<int, SfxFx *> gFx; // the sprite effects open for drawing, by id

// W37e: the models of the other side and of the fighters a script adds, drawn instead of boxes: an original's exported model baked, or a mod Digimon's effective model.
// Owned by shared_ptr: the cache below and everything that draws with a scene (a technique document's caster, its player's host) hold it, so "free the caches" only drops the cache's
// reference and a scene still in use lives until its last user lets go (several technique documents share these scenes; one player stopping must not free another's caster).
struct FighterScene {
    ModelScene scene;
    unsigned tex = 0;
    bool ok = false;
    FighterScene() = default;
    FighterScene(const FighterScene &) = delete;
    FighterScene &operator=(const FighterScene &) = delete;
    ~FighterScene() {
        if (SDL_GL_GetCurrentContext() != nullptr) cardFaceFreeTexture(tex); // (at exit the context may be gone with the window: nothing to free then)
    }
};
using FighterPtr = std::shared_ptr<FighterScene>;
std::map<std::string, FighterPtr> gFighters;
std::string gWhy; // why the last model did not load

// Drops the cache's references: a scene nobody else holds is freed (its texture with it), one a document or a player still holds stays until that one lets go.
void freeFighterScenes() { gFighters.clear(); }

// The cache's entry for `key`, made when it is not there yet.
FighterPtr &fighterSlot(const std::string &key) {
    FighterPtr &p = gFighters[key];
    if (!p) p = std::make_shared<FighterScene>();
    return p;
}

FighterPtr fighterScene(const std::string &key, const std::vector<uint8_t> &blob, int modelEntry = 1, int motionsEntry = 0) {
    FighterPtr f = fighterSlot(key);
    if (f->ok || f->scene.isLoaded()) return f;
    std::string why;
    if (blob.empty() || !f->scene.loadEntries(blob, modelEntry, motionsEntry, why)) {
        gWhy = why.empty() ? "an empty model" : why;
        return nullptr;
    }
    f->ok = true; // its texture is made when it is first drawn
    return f;
}

// An original fighter's model and motions straight from the disc, as the game reads them: the fighters' model and motions are two entries of one file (the same way the effect
// models' are, effect_models.cpp). This is what the game shows, so it needs no export of the data; a model whose exported glTF the baker refuses (fighter 213's) loads too.
bool discFighterFile(int id, std::vector<uint8_t> &file, int &modelEntry, int &motionsEntry) {
    unsigned refs[3];
    if (digimonExtFighterFiles(id, refs) != 0 || (refs[0] >> 16) != (refs[1] >> 16)) return false;
    size_t len = 0;
    unsigned char *b = digimonExtDiscFile(static_cast<int>(refs[0] >> 16), &len);
    if (b == nullptr) return false;
    file.assign(b, b + len);
    std::free(b);
    modelEntry = static_cast<int>(refs[0] & 0xFFFF);
    motionsEntry = static_cast<int>(refs[1] & 0xFFFF);
    return true;
}

// An original fighter's model: the disc's own, else the exported data baked (nullptr when neither is there).
FighterPtr originalScene(int id) {
    const std::string key = "o" + std::to_string(id);
    const auto it = gFighters.find(key);
    if (it != gFighters.end()) return it->second->ok ? it->second : nullptr;
    std::vector<uint8_t> blob;
    std::vector<ModelLine> lines;
    std::string why;
    int modelEntry = 1, motionsEntry = 0;
    if (discFighterFile(id, blob, modelEntry, motionsEntry)) {
        FighterPtr fs = fighterScene(key, blob, modelEntry, motionsEntry);
        if (fs) return fs;
        blob.clear();
    }
    const std::string folder = ModelDoc::originalFolder(id);
    if (folder.empty() || !modelBakeFolder(folder, blob, lines, why)) {
        gWhy = folder.empty() ? "its model is not in the data folder" : why;
        fighterSlot(key); // remember that there is none
        return nullptr;
    }
    return fighterScene(key, blob);
}

// A Digimon of a mod through its effective model.
FighterPtr modScene(const std::string &mod, const std::string &key, bool partner) {
    const std::string id = "m" + mod + ":" + key;
    const auto it = gFighters.find(id);
    if (it != gFighters.end()) return it->second->ok ? it->second : nullptr;
    EffectiveModel eff;
    if (!modelEffective(mod, recordModDir(mod), key, partner, eff) || !eff.ok) {
        fighterSlot(id);
        return nullptr;
    }
    return fighterScene(id, eff.blob);
}

} // namespace

bool techPlayCasterLive(const TechCaster &c) { return c.scene == nullptr || c.hold != nullptr; }

bool techPlayOriginalCaster(int fighter, TechCaster &out, std::string &why) {
    out = TechCaster();
    FighterPtr fs = originalScene(fighter);
    if (!fs) {
        why = gWhy.empty() ? std::string(tr("The model of this Digimon could not be loaded.")) : gWhy;
        return false;
    }
    if (fs->tex == 0 && !fs->scene.texture().empty()) fs->tex = cardFaceTexture(0, fs->scene.texture().data(), fs->scene.textureWidth(), MV_TEX);
    out.scene = &fs->scene;
    out.tex = fs->tex;
    out.hold = fs;
    std::vector<uint8_t> file;
    int modelEntry = 1, motionsEntry = 0;
    char err[160];
    out.hasView = discFighterFile(fighter, file, modelEntry, motionsEntry) && modelViewParseAt(file.data(), file.size(), modelEntry, motionsEntry, &out.view, err, sizeof err) == 0;
    return true;
}

bool techPlayModCaster(const std::string &mod, const std::string &key, bool partner, TechCaster &out, std::string &why) {
    out = TechCaster();
    FighterPtr fs = modScene(mod, key, partner);
    EffectiveModel eff;
    if (!fs || !modelEffective(mod, recordModDir(mod), key, partner, eff) || !eff.ok) {
        why = trf("The model of %s could not be loaded.", key.c_str());
        return false;
    }
    if (fs->tex == 0 && !fs->scene.texture().empty()) fs->tex = cardFaceTexture(0, fs->scene.texture().data(), fs->scene.textureWidth(), MV_TEX);
    out.scene = &fs->scene;
    out.tex = fs->tex;
    out.hold = fs;
    char err[160];
    out.hasView = !eff.blob.empty() && modelViewParse(eff.blob.data(), eff.blob.size(), &out.view, err, sizeof err) == 0;
    return true;
}

namespace {

// The fighter a script put in model slot `slot` (0..5) by tick `tick` (its add command, until a remove), -1 for none.
int addedFighter(const TechScript &s, int slot, int tick) {
    int f = -1;
    for (const ScriptCmd &c : s.cmds) {
        if (c.start > tick) break;
        if (c.op == SCRIPT_MODEL && c.model >= 0 && techPlaySlot(c.model) == slot) {
            if (c.sub == 6) f = c.id;
            else if (c.sub == 9) f = -1;
        }
    }
    return f;
}

void closeEffects();

SfxFx *effectFor(int id) {
    static unsigned generation = 0;
    if (generation != sfxmGeneration()) { // a mod's effects were read again (W37f): the ones open may be the old ones
        closeEffects();
        generation = sfxmGeneration();
    }
    const auto it = gFx.find(id);
    if (it != gFx.end()) return it->second;
    SfxFx *fx = nullptr;
    char why[160];
    static const SfxIo base = {[](void *, int file, size_t *len) { return digimonExtDiscFile(file, len); }, nullptr};
    const SfxTables *t = sfxGameTables() != nullptr ? sfxmTables(sfxGameTables()) : nullptr; // the game's effects and the mods'
    if (t == nullptr || sfxOpen(t, sfxmIo(&base), id, &fx, why, sizeof why) != 0) fx = nullptr;
    gFx[id] = fx;
    return fx;
}

void closeEffects() {
    for (auto &kv : gFx) sfxClose(kv.second);
    gFx.clear();
}

// The pose a model has `tick` ticks into motion `motion` (-1: the idle one, which loops).
void posePlay(const ModelScene &sc, int motion, int tick, ScenePose &out) {
    std::vector<MvTick> ticks;
    int loopFrom = -1;
    const int n = sc.ticks(motion < 0 ? 0 : motion, ticks, loopFrom);
    if (n == 0) {
        sc.poseFrame(sc.restFrame(), out);
        return;
    }
    int t = tick;
    if (motion < 0) t %= n;
    else if (t >= n) t = loopFrom >= 0 ? loopFrom + (t - n) % std::max(1, n - loopFrom) : n - 1;
    sc.poseTick(ticks, std::clamp(t, 0, n - 1), out);
}

struct Screen {
    ImVec2 centre;         // the canvas point the game's (0, 0) is on
    float ppu = 1.f;       // canvas pixels per game pixel
    bool game = true;
    MvView view;           // the game's camera
    SceneCamera orbit;
    double focus[3] = {0, -1000, 0};
    float orbitPpu = 0.02f; // canvas pixels per stage unit (free orbit)
};

// A stage point on the canvas: through the game's camera (pixels from the screen's centre) or through the orbit. False behind the eye.
bool project(const Screen &s, const double p[3], ImVec2 &out) {
    if (s.game) {
        double sx = 0, sy = 0, sz = 0;
        if (modelViewProject(&s.view, p, &sx, &sy, &sz) != 0) return false;
        out = ImVec2(s.centre.x + static_cast<float>(sx) * s.ppu, s.centre.y + static_cast<float>(sy) * s.ppu);
        return true;
    }
    const float cy = std::cos(s.orbit.yaw), sy = std::sin(s.orbit.yaw), cp = std::cos(s.orbit.pitch), sp = std::sin(s.orbit.pitch);
    const float x = static_cast<float>(p[0] - s.focus[0]), y = static_cast<float>(p[1] - s.focus[1]), z = static_cast<float>(p[2] - s.focus[2]);
    const float x1 = x * cy + z * sy, z1 = -x * sy + z * cy;
    out = ImVec2(s.centre.x + x1 * s.orbitPpu, s.centre.y + (y * cp - z1 * sp) * s.orbitPpu);
    return true;
}

// One model's triangles into the canvas.
void drawScene(ImDrawList *dl, const Screen &s, const ModelScene &scene, unsigned tex, const ScenePose &pose, const double pos[3], const int rot[3], bool bothSides) {
    SceneCamera cam = s.orbit;
    SceneBattleView bv;
    bv.view = s.view;
    cam.place.on = true;
    for (int a = 0; a < 3; a++) {
        cam.place.pos[a] = pos[a];
        cam.place.rot[a] = rot[a];
        cam.place.focus[a] = s.focus[a];
    }
    cam.battle = s.game ? &bv : nullptr;
    std::vector<SceneTri> tris;
    scene.triangles(pose, cam, s.game ? s.ppu : s.orbitPpu, bothSides, tris);
    const ImVec2 c = s.centre;
    if (tex != 0) {
        dl->PushTexture(ImTextureRef(static_cast<ImTextureID>(tex)));
        dl->PrimReserve(static_cast<int>(tris.size()) * 3, static_cast<int>(tris.size()) * 3);
        for (const SceneTri &t : tris)
            for (int k = 0; k < 3; k++) {
                const int g = static_cast<int>(std::clamp(t.shade[k], 0.f, 1.f) * 255.f);
                dl->PrimVtx(ImVec2(c.x + t.x[k], c.y + t.y[k]), ImVec2(t.u[k], t.v[k]), IM_COL32(g, g, g, 255));
            }
        dl->PopTexture();
    } else {
        for (const SceneTri &t : tris) {
            const int g = static_cast<int>(std::clamp((t.shade[0] + t.shade[1] + t.shade[2]) / 3, 0.f, 1.f) * 200.f) + 30;
            dl->AddTriangleFilled(ImVec2(c.x + t.x[0], c.y + t.y[0]), ImVec2(c.x + t.x[1], c.y + t.y[1]), ImVec2(c.x + t.x[2], c.y + t.y[2]), IM_COL32(g, g, g, 255));
        }
    }
}

// A model the Studio has no model for (the stand-in for the other side, a model a DNA script adds): a box at its place with its label.
void drawStandIn(ImDrawList *dl, const Screen &s, const double pos[3], double height, const char *label, ImU32 colour) {
    const double hw = 450;
    ImVec2 pt[8];
    bool ok = true;
    for (int i = 0; i < 8 && ok; i++) {
        const double p[3] = {pos[0] + ((i & 1) ? hw : -hw), pos[1] - ((i & 2) ? height : 0), pos[2] + ((i & 4) ? hw : -hw)};
        ok = project(s, p, pt[i]);
    }
    if (!ok) return;
    static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto &e : edges) dl->AddLine(pt[e[0]], pt[e[1]], colour, 1.5f);
    dl->AddText(ImVec2(pt[3].x - ImGui::CalcTextSize(label).x / 2, pt[3].y - ImGui::GetFontSize() - 2), colour, label);
}

// The sprite effects of the frame as one RGBA picture of the game's screen (320 x 240 around (0, 0)); the number of pixels drawn.
int composeSprites(const TechFrame &f, int tick, const Screen &s, std::vector<uint8_t> &out, std::vector<uint8_t> &tmp) {
    out.assign(static_cast<size_t>(kScreenW) * kScreenH * 4, 0);
    tmp.resize(out.size());
    int drew = 0;
    for (int i = 0; i < f.nSprites; i++) {
        const TechSprite &sp = f.sprites[i];
        SfxFx *fx = effectFor(sp.effect);
        if (fx == nullptr) continue;
        double ax = sp.pos[0], ay = sp.pos[1]; // a screen position, in game pixels from the centre
        if (!sp.screen) {
            const double p[3] = {static_cast<double>(sp.pos[0]), static_cast<double>(sp.pos[1]), static_cast<double>(sp.pos[2])};
            ImVec2 c;
            Screen probe = s;
            probe.centre = ImVec2(0, 0);
            probe.ppu = 1.f;
            if (!project(probe, p, c)) continue;
            ax = c.x;
            ay = c.y;
            if (!s.game) { // free orbit: the picture's pixels are the game's; the orbit's scale makes the position in them
                ax = c.x * s.orbitPpu / s.ppu;
                ay = c.y * s.orbitPpu / s.ppu;
            }
        }
        const int n = sfxRender(fx, tick - sp.start, kScreenW, kScreenH, kScreenW / 2 + static_cast<int>(ax), kScreenH / 2 + static_cast<int>(ay), tmp.data());
        if (n == 0) continue;
        drew += n;
        for (size_t px = 0; px < static_cast<size_t>(kScreenW) * kScreenH; px++) { // source over
            const uint8_t *sr = &tmp[px * 4];
            if (sr[3] == 0) continue;
            uint8_t *d = &out[px * 4];
            const int a = sr[3], ia = 255 - a;
            for (int k = 0; k < 3; k++) d[k] = static_cast<uint8_t>((sr[k] * a + d[k] * d[3] * ia / 255) / std::max(1, a + d[3] * ia / 255));
            d[3] = static_cast<uint8_t>(a + d[3] * ia / 255);
        }
    }
    return drew;
}

const float kSpeeds[] = {0.25f, 0.5f, 1.f, 2.f};
const char *const kSpeedNames[] = {"0.25x", "0.5x", "1x", "2x"};

std::string notShownText(int notShown) {
    std::string out;
    auto add = [&](int bit, const char *text) {
        if (notShown & bit) out += (out.empty() ? "" : ", ") + std::string(text);
    };
    add(TECH_PLAY_NO_FADE, tr("the screen fades"));
    add(TECH_PLAY_NO_SOUND, tr("the sounds"));
    add(TECH_PLAY_NO_REACTION, tr("the target's reaction"));
    add(TECH_PLAY_NO_UNKNOWN_EFFECT, tr("an effect that could not be read"));
    return out;
}

} // namespace

bool techPlayFighterModel(int fighter, std::string *why) {
    gWhy.clear();
    const FighterPtr f = originalScene(fighter);
    if (why != nullptr) *why = gWhy;
    return f && f->scene.isLoaded();
}

void techPlayFreeModels() { freeFighterScenes(); }

void TechPlayer::setStage(int stage) {
    stage_ = stage;
    if (stage >= 0) inspectBattleStage(stage); // its properties are in the Inspector
}

bool TechPlayer::start(const TechPlayHost &h, std::string &why) {
    const TechPlayHost keep = h; // (h may be this player's own host: stop() lets go of its caster)
    stop();
    host_ = keep;
    if (!data_.build(host_, why)) return false;
    active_ = true;
    tick_ = 0;
    playing_ = true;
    stage_ = std::min(1, std::max(0, battleStageCount() - 1)); // the battle's own stage is not in the technique: Stage 1 until the picker says another
    followScript_ = true;
    lastInspected_ = -2;
    orbit_ = SceneCamera();
    orbit_.yaw = 0.f;
    orbit_.pitch = 0.35f;
    return true;
}

void TechPlayer::stop() {
    if (!active_ && fxTex_ == 0) return;
    active_ = false;
    cardFaceFreeTexture(fxTex_);
    closeEffects();
    effectModelsFree();
    freeFighterScenes();
    battleStagesFree();
    host_.caster = nullptr; // (the host's share of the caster goes: a stopped player holds no model)
    host_.casterTex = 0;
    host_.hold.reset();
}

bool TechPlayer::draw(ImVec2 size) {
    if (!active_) return false;
    const TechTimeline &pl = data_.play();
    const int last = pl.n - 1;
    ImGui::PushID("##techplay");
    ImGui::TextUnformatted(host_.title.c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", scriptLengthText(host_.script.total).c_str());
    if (ImGui::Button((playing_ ? std::string(tr("Pause")) : std::string(ICON_PLAY "  ") + tr("Play")).c_str())) {
        playing_ = !playing_;
        if (playing_ && tick_ >= last) tick_ = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button(trId("Restart"))) tick_ = 0;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.5f);
    if (ImGui::BeginCombo("##speed", kSpeedNames[speedIdx_])) {
        for (int i = 0; i < 4; i++)
            if (ImGui::Selectable(kSpeedNames[i], i == speedIdx_)) speedIdx_ = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::Checkbox(tr("Game camera"), &game_);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("On: the camera the script picks (the fighter's shots and its own views) on the game's 320 x 240 screen. Off: the free orbit around the battle; drag to turn, scroll to zoom."));
    ImGui::SameLine();
    ImGui::Checkbox(tr("Loop"), &loop_);
    ImGui::SameLine();
    ImGui::Checkbox(tr("Both sides"), &both_);
    if (playing_) {
        tick_ += static_cast<double>(ImGui::GetIO().DeltaTime) * 60.0 * kSpeeds[speedIdx_];
        if (tick_ >= last) {
            if (loop_) tick_ = std::fmod(tick_, static_cast<double>(std::max(1, last)));
            else {
                tick_ = last;
                playing_ = false;
            }
        }
    }
    int tick = std::clamp(static_cast<int>(tick_), 0, last);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderInt("##tick", &tick, 0, last, (std::string("%d / ") + std::to_string(last)).c_str())) {
        tick_ = tick;
        playing_ = false;
    }
    const TechFrame *f = techTimelineFrame(&pl, tick);
    // ---- W37g: the battle stage behind the picture: the battle's own (the picker) until the script's stage command changes it at its tick ----
    const int nStages = battleStageCount();
    const int shownStage = nStages == 0 || stage_ < 0 ? -1 : followScript_ && f->stage >= 0 ? std::min(f->stage, nStages - 1) : stage_;
    if (shownStage >= 0) { // the Stage dock (model_ui.cpp) picks it; here it only says which one shows
        ImGui::TextColored(themeTextMuted(), "%s", trf("Showing %s", battleStageName(shownStage).c_str()).c_str());
    }
    // ---- the picture ----
    const float timelineH = ImGui::GetFontSize() * 5.5f, notesH = ImGui::GetFontSize() * 3.2f;
    const ImVec2 csize(size.x, std::max(ImGui::GetFontSize() * 10, size.y - ImGui::GetCursorPosY() - timelineH - notesH));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##playcanvas", csize, ImGuiButtonFlags_MouseButtonLeft);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + csize.x, p0.y + csize.y);
    dl->AddRectFilled(p0, p1, ImGui::GetColorU32(themeSurface()), 6.f);
    Screen sc;
    sc.game = game_;
    sc.centre = ImVec2((p0.x + p1.x) / 2, (p0.y + p1.y) / 2);
    sc.ppu = std::min(csize.x / kScreenW, csize.y / kScreenH);
    sc.view = f->camera.view;
    if (!game_) {
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f)) {
            orbit_.yaw += ImGui::GetIO().MouseDelta.x * 0.01f;
            orbit_.pitch = std::clamp(orbit_.pitch + ImGui::GetIO().MouseDelta.y * 0.01f, -1.45f, 1.45f);
        }
        if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.f) orbit_.zoom = std::clamp(orbit_.zoom * (1.f + 0.1f * ImGui::GetIO().MouseWheel), 0.3f, 6.f);
        sc.orbit = orbit_;
        sc.orbitPpu = csize.y / 14000.f * orbit_.zoom;
    }
    ImVec2 q0 = p0, q1 = p1;
    if (game_) {
        q0 = ImVec2(sc.centre.x - kScreenW * sc.ppu / 2, sc.centre.y - kScreenH * sc.ppu / 2);
        q1 = ImVec2(sc.centre.x + kScreenW * sc.ppu / 2, sc.centre.y + kScreenH * sc.ppu / 2);
        dl->AddRectFilled(q0, q1, IM_COL32(18, 20, 28, 255));
        dl->AddRect(q0, q1, ImGui::GetColorU32(ImGuiCol_Border));
    } else { // the ground, as a line the models stand on
        const double a[3] = {-6000, 0, 0}, b[3] = {6000, 0, 0};
        ImVec2 pa, pb;
        if (project(sc, a, pa) && project(sc, b, pb)) dl->AddLine(pa, pb, IM_COL32(70, 76, 96, 255));
    }
    dl->PushClipRect(q0, q1, true);
    if (shownStage >= 0) {
        BattleStageScene *st = battleStageScene(shownStage);
        uint8_t clear[3];
        battleStageClearColour(shownStage, clear);
        dl->AddRectFilled(q0, q1, IM_COL32(clear[0], clear[1], clear[2], 255));
        int since = tick; // the stage's own motion runs from the tick it came in
        if (followScript_ && f->stage >= 0)
            while (since > 0 && techTimelineFrame(&pl, since - 1)->stage == f->stage) since--;
        else since = 0;
        drawBattleStage(dl, sc.centre, sc.ppu, game_ ? &sc.view : nullptr, sc.orbit, sc.orbitPpu, sc.focus, *st, tick - since, false);
        if (!st->ok) dl->AddText(ImVec2(q0.x + 8, q0.y + 8), ImGui::GetColorU32(themeError()), st->why.c_str());
    }
    // the models, far to near (the camera's depth of their places)
    struct Item {
        int kind; // 0 the caster, 1 a model of the script (stand-in), 2 an effect model
        int idx;
        float depth;
    };
    std::vector<Item> items;
    auto depthOf = [&](const double p[3]) {
        if (game_) {
            double sx, sy, sz;
            return modelViewProject(&sc.view, p, &sx, &sy, &sz) == 0 ? static_cast<float>(sz) : 1e9f;
        }
        return static_cast<float>(p[2] * std::cos(orbit_.yaw) - p[0] * std::sin(orbit_.yaw));
    };
    const int ownSlot = host_.partner ? 0 : 3;
    for (int m = 0; m < TECH_PLAY_MODELS; m++)
        if (f->model[m].exists && f->model[m].visible) items.push_back({m == ownSlot ? 0 : 1, m, depthOf(f->model[m].pos)});
    for (int e = 0; e < f->nEffectModels; e++) items.push_back({2, e, depthOf(f->effectModels[e].pos)});
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.depth > b.depth; });
    const double height = host_.caster != nullptr ? host_.caster->height() : 1800.0;
    for (const Item &it : items) {
        if (it.kind == 0 && host_.caster != nullptr) {
            const TechModel &m = f->model[it.idx];
            ScenePose pose;
            posePlay(*host_.caster, m.motion, tick - m.motionStart, pose);
            drawScene(dl, sc, *host_.caster, host_.casterTex, pose, m.pos, m.rot, both_);
        } else if (it.kind == 2) {
            const TechEffectModel &e = f->effectModels[it.idx];
            EffectModelInfo *info = effectModelInfo(e.id);
            if (!info->ok) continue;
            if (info->tex == 0 && !info->scene.texture().empty()) info->tex = cardFaceTexture(0, info->scene.texture().data(), info->scene.textureWidth(), MV_TEX);
            ScenePose pose;
            posePlay(info->scene, 0, tick - e.start, pose);
            drawScene(dl, sc, info->scene, info->tex, pose, e.pos, e.rot, both_);
        } else {
            const bool otherMain = it.idx == (host_.partner ? 3 : 0);
            const TechModel &m = f->model[it.idx];
            const int added = addedFighter(host_.script, it.idx, tick);
            FighterPtr fs = added >= 1 ? originalScene(added) : nullptr; // a fighter the script brings (the DNA scene's models)
            if (!fs && added < 1 && otherMain) fs = !host_.targetKey.empty() ? modScene(host_.targetMod, host_.targetKey, !host_.partner) : originalScene(data_.standIn());
            if (fs) {
                ScenePose pose;
                if (fs->tex == 0 && !fs->scene.texture().empty()) fs->tex = cardFaceTexture(0, fs->scene.texture().data(), fs->scene.textureWidth(), MV_TEX);
                posePlay(fs->scene, m.motion, tick - m.motionStart, pose);
                drawScene(dl, sc, fs->scene, fs->tex, pose, m.pos, m.rot, both_);
            } else {
                drawStandIn(dl, sc, m.pos, height, otherMain ? tr("stand-in") : trf("model %d", it.idx).c_str(), IM_COL32(200, 170, 90, 220));
            }
        }
    }
    // the sprite effects, over everything: one picture of the game's screen
    {
        const int drew = f->nSprites > 0 ? composeSprites(*f, tick, sc, fxRgba_, fxTmp_) : 0;
        if (drew > 0) {
            fxTex_ = cardFaceTexture(fxTex_, fxRgba_.data(), kScreenW, kScreenH);
            const float k = game_ ? sc.ppu : sc.orbitPpu / std::max(1e-6f, sc.orbitPpu) * std::min(csize.x / kScreenW, csize.y / kScreenH);
            const ImVec2 r0(sc.centre.x - kScreenW * k / 2, sc.centre.y - kScreenH * k / 2), r1(sc.centre.x + kScreenW * k / 2, sc.centre.y + kScreenH * k / 2);
            dl->AddImage(ImTextureRef(static_cast<ImTextureID>(fxTex_)), r0, r1);
        }
    }
    dl->PopClipRect();
    dl->AddRect(p0, p1, ImGui::GetColorU32(ImGuiCol_Border), 6.f);
    {
        std::string info = game_ ? (f->camera.shot >= 0 ? trf("Game camera: shot %d", f->camera.shot) : f->camera.cmd >= 0 ? std::string(tr("Game camera: a view of the script's own")) : std::string(tr("Game camera: the caster's own view"))) : std::string(tr("Free orbit"));
        if (f->nSprites > 0 || f->nEffectModels > 0) info += "  |  " + trf("%d sprite effects, %d effect models", f->nSprites, f->nEffectModels);
        dl->AddText(ImVec2(p0.x + 8, p1.y - ImGui::GetFontSize() - 6), ImGui::GetColorU32(themeTextMuted()), info.c_str());
    }
    // ---- the timeline ----
    {
        const ImVec2 t0 = ImGui::GetCursorScreenPos();
        const ImVec2 tsize(size.x, timelineH);
        ImGui::InvisibleButton("##timeline", tsize);
        const ImVec2 t1(t0.x + tsize.x, t0.y + tsize.y);
        dl->AddRectFilled(t0, t1, ImGui::GetColorU32(themeSurface()), 4.f);
        const float lane = tsize.y / 3.f;
        const float span = static_cast<float>(std::max(1, last));
        auto xOf = [&](int t) { return t0.x + 6 + (tsize.x - 12) * static_cast<float>(t) / span; };
        const char *laneNames[3] = {tr("Body"), tr("Effects"), tr("Camera")};
        for (int l = 0; l < 3; l++) dl->AddText(ImVec2(t0.x + 4, t0.y + lane * l + 1), ImGui::GetColorU32(themeTextMuted()), laneNames[l]);
        const ImU32 colBody = IM_COL32(110, 170, 240, 255), colFx = IM_COL32(240, 190, 90, 255), colModel = IM_COL32(150, 220, 140, 255), colCam = IM_COL32(200, 130, 230, 255);
        const ScriptCmd *near = nullptr;
        float nearDist = 6.f;
        const bool hovered = ImGui::IsItemHovered();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        for (const ScriptCmd &c : host_.script.cmds) {
            int l = -1, dur = 0;
            ImU32 col = colBody;
            if (c.op == SCRIPT_MODEL && (c.sub == 0 ? c.id >= 1 : c.sub <= 5)) l = 0;
            else if (c.op == SCRIPT_EFFECT && c.sub == 0) {
                l = 1;
                col = colFx;
                dur = std::max(0, effectTicksOf(c.id));
            } else if (c.op == SCRIPT_EFFECT_MODEL && c.sub == 0) {
                l = 1;
                col = colModel;
                dur = std::max(0, std::min(effectModelTicksOf(c.id), last - c.start));
            } else if (c.op == SCRIPT_CAMERA) {
                l = 2;
                col = colCam;
                dur = c.nargs > 0 ? c.args[0] : 0;
            }
            if (l < 0) continue;
            const float y = t0.y + lane * l + lane * 0.5f + 4;
            const float x = xOf(c.start);
            if (dur > 1) dl->AddRectFilled(ImVec2(x, y - 3), ImVec2(std::max(x + 2, xOf(std::min(last, c.start + dur))), y + 3), (col & 0x00FFFFFF) | 0x80000000);
            dl->AddRectFilled(ImVec2(x - 1, y - 5), ImVec2(x + 1, y + 5), col);
            if (hovered) {
                const float d = std::fabs(mouse.x - x);
                if (d < nearDist && std::fabs(mouse.y - y) < lane) {
                    nearDist = d;
                    near = &c;
                }
            }
        }
        for (int h = 0; h < pl.hits; h++) { // a hit marker: a red line across the lanes with a triangle on top
            const float x = xOf(pl.hitTick[h]);
            dl->AddLine(ImVec2(x, t0.y + 2), ImVec2(x, t1.y - 2), IM_COL32(235, 80, 80, 255), 2.f);
            dl->AddTriangleFilled(ImVec2(x - 4, t0.y), ImVec2(x + 4, t0.y), ImVec2(x, t0.y + 7), IM_COL32(235, 80, 80, 255));
        }
        const float px = xOf(tick);
        dl->AddLine(ImVec2(px, t0.y), ImVec2(px, t1.y), IM_COL32(255, 255, 255, 230), 1.5f);
        if (ImGui::IsItemActive()) { // a click or a drag on the strip moves the clock
            tick_ = std::clamp(static_cast<double>((mouse.x - t0.x - 6) / std::max(1.f, tsize.x - 12) * span), 0.0, static_cast<double>(last));
            playing_ = false;
        }
        if (hovered && near != nullptr) uiTooltipText((trf("Tick %d", near->start) + ": " + scriptRowText(*near)).c_str());
        else if (hovered) {
            for (int h = 0; h < pl.hits; h++)
                if (std::fabs(mouse.x - xOf(pl.hitTick[h])) < 4.f) {
                    uiTooltipText(trf("Tick %d: a hit lands", pl.hitTick[h]).c_str());
                    break;
                }
        }
    }
    // ---- what is approximate ----
    themePushCaption();
    if (data_.standIn() >= 0) ImGui::TextColored(themeTextMuted(), "%s", trf("The other side is fighter %d's model, camera table and place (pick another target above): the script does not say what the target is, and its reaction is not played.", data_.standIn()).c_str());
    const std::string ns = notShownText(pl.notShown);
    if (!ns.empty()) ImGui::TextColored(themeWarn(), "%s", trf("Not shown: %s.", ns.c_str()).c_str());
    if (host_.script.approx != 0 || f->camera.approx || pl.shotsMissing > 0 || pl.lostSprites > 0 || pl.lostEffectModels > 0) {
        std::string t = tr("Approximations: moves and jumps follow the game's formulas to within a tick; the sprite effects are drawn as the Effects panel draws them.");
        if (host_.script.approx != 0) t += " " + std::string(tr("Rows marked ~ in the script wait for something the Studio does not know."));
        if (f->camera.approx) t += " " + std::string(tr("A camera with a turn about x or z of its own is drawn without it."));
        if (pl.shotsMissing > 0) t += " " + trf("%d camera shots name a camera row this fighter does not have: the view stays.", pl.shotsMissing);
        ImGui::TextColored(themeWarn(), "%s", t.c_str());
    }
    if (!data_.casterCameras() && game_) ImGui::TextColored(themeError(), "%s", data_.note().c_str());
    themePopText();
    ImGui::PopID();
    return active_;
}
