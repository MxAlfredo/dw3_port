// 2D and 3D previews; see previews.h.
#include "previews.h"

#include <SDL_opengl.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>

#include "card_face.h"
#include "i18n.h"
#include "imgui.h"
#include "model_doc.h"
#include "model_scene.h"
#include "partner_model.h"
#include "records_model.h"
#include "theme.h"
#include "thumbs.h"
#include "ui_widgets.h"

#include "../core/json.h"

namespace fs = std::filesystem;

namespace {

const float kRef = 100.f;   // the square a static snapshot is computed in (pixels); drawing scales it
const size_t kMaxStatics = 24; // snapshots kept; the least recently drawn go first
const int kLoadsPerFrame = 1;  // snapshots built in one frame

std::string numberAfterSlash(const std::string &ref, const char *prefix) {
    const size_t n = std::char_traits<char>::length(prefix);
    return ref.compare(0, n, prefix) == 0 ? ref.substr(n) : "";
}

// ---- the live view ----

struct Live {
    bool open = false;
    std::string key; // mod|ref|facet
    PreviewModel model;
    ModelScene scene;
    unsigned tex = 0;
    int slot = -1; // -1: the rest pose, turning
    double acc = 0;
    float yaw = 0.0f, pitch = 0.18f, zoom = 1.f;
    bool drawn = false;
    int triangles = 0;
    void clear() {
        scene.clear();
        cardFaceFreeTexture(tex);
        model = PreviewModel();
        open = false;
        key.clear();
        slot = -1;
        acc = 0;
        yaw = 0.0f; // the face, like SceneCamera
        zoom = 1.f;
        triangles = 0;
    }
};
Live gLive;

struct Snapshot {
    bool ready = false, failed = false;
    unsigned tex = 0;
    std::vector<SceneTri> tris;
    long used = 0;
};
std::map<std::string, Snapshot> gStatics;
long gFrame = 0;
int gLoads = 0;

void freeSnapshot(Snapshot &s) { cardFaceFreeTexture(s.tex); }

void poseAt(const ModelScene &scene, int slot, double acc, ScenePose &out) {
    if (!scene.isLoaded()) return;
    if (slot < 0) {
        scene.poseFrame(scene.restFrame(), out);
        return;
    }
    std::vector<MvTick> ticks;
    int loopFrom = -1;
    const int n = scene.ticks(slot, ticks, loopFrom);
    if (n == 0) {
        scene.poseFrame(scene.restFrame(), out);
        return;
    }
    int tick = static_cast<int>(acc);
    if (tick >= n) tick = loopFrom >= 0 ? loopFrom + (tick - n) % std::max(1, n - loopFrom) : n - 1;
    scene.poseTick(ticks, std::clamp(tick, 0, n - 1), out);
}

void drawTriangles(ImDrawList *dl, ImVec2 c, float k, const std::vector<SceneTri> &tris, unsigned tex) {
    if (tex != 0) {
        dl->PushTexture(ImTextureRef(static_cast<ImTextureID>(tex)));
        dl->PrimReserve(static_cast<int>(tris.size()) * 3, static_cast<int>(tris.size()) * 3);
        for (const SceneTri &t : tris)
            for (int i = 0; i < 3; i++) {
                const int g = static_cast<int>(std::clamp(t.shade[i], 0.f, 1.f) * 255.f);
                dl->PrimVtx(ImVec2(c.x + t.x[i] * k, c.y + t.y[i] * k), ImVec2(t.u[i], t.v[i]), IM_COL32(g, g, g, 255));
            }
        dl->PopTexture();
    } else {
        for (const SceneTri &t : tris) {
            const int g = static_cast<int>(std::clamp((t.shade[0] + t.shade[1] + t.shade[2]) / 3, 0.f, 1.f) * 200.f) + 30;
            dl->AddTriangleFilled(ImVec2(c.x + t.x[0] * k, c.y + t.y[0] * k), ImVec2(c.x + t.x[1] * k, c.y + t.y[1] * k), ImVec2(c.x + t.x[2] * k, c.y + t.y[2] * k), IM_COL32(g, g, g, 255));
        }
    }
}

std::string sourceWord(const PreviewModel &m) {
    switch (m.source) {
    case PreviewSource::Own: return tr("Its own model");
    case PreviewSource::ByReference: return m.label;
    case PreviewSource::Base: return m.label;
    case PreviewSource::Original: return m.label;
    default: return "";
    }
}

} // namespace

// ---- resolvers ----

bool previewModelOfOriginal(int fighter, PreviewModel &out) {
    out = PreviewModel();
    out.id = "dw3:digimon/" + std::to_string(fighter);
    out.source = PreviewSource::Original;
    out.fighter = fighter;
    out.label = trf("Original fighter %d", fighter);
    const std::string folder = fighter >= 0 ? ModelDoc::originalFolder(fighter) : "";
    std::vector<ModelLine> lines;
    if (folder.empty() || !modelBakeFolder(folder, out.blob, lines, out.why)) {
        if (out.why.empty()) out.why = tr("The original's exported model is not in the data folder (File > Export the game's data...).");
        out.blob.clear();
        return false;
    }
    out.ok = true;
    return true;
}

bool previewModelOfModDigimon(const std::string &mod, const std::string &key, bool partner, PreviewModel &out) {
    out = PreviewModel();
    out.id = mod + ":" + key;
    const std::string dir = recordModDir(mod);
    if (dir.empty() || key.empty()) {
        out.why = tr("No 3D model yet: this Digimon uses its base's model.");
        return false;
    }
    EffectiveModel eff;
    if (modelEffective(mod, dir, key, partner, eff) && eff.ok) {
        out.ok = true;
        out.blob = eff.blob;
        if (eff.byReference) {
            out.source = PreviewSource::ByReference;
            out.fighter = eff.modelId;
            out.label = trf("Model of fighter %d (by reference)", eff.modelId);
        } else {
            out.source = PreviewSource::Own;
            out.label = tr("Its own model");
        }
        return true;
    }
    // no model of its own and none by reference: the game builds it from its base's model
    int base = modelCameraFighter(dir, key);
    if (base < 0 && key.size() > 1 && key[0] == 'd' && key.find_first_not_of("0123456789", 1) == std::string::npos) base = std::atoi(key.c_str() + 1); // the folder d<nnn> changes that original
    if (base >= 0) {
        PreviewModel o;
        if (previewModelOfOriginal(base, o)) {
            out.ok = true;
            out.source = PreviewSource::Base;
            out.fighter = base;
            out.blob = std::move(o.blob);
            out.label = trf("Its base's model (fighter %d)", base);
            return true;
        }
        out.why = o.why;
        return false;
    }
    out.why = eff.why.empty() ? tr("No 3D model yet: this Digimon uses its base's model.") : eff.why;
    return false;
}

bool previewModelOfRef(const std::string &ref, const std::string &defaultMod, bool partner, PreviewModel &out) {
    out = PreviewModel();
    const std::string num = numberAfterSlash(ref, "dw3:digimon/");
    if (!num.empty()) return previewModelOfOriginal(std::atoi(num.c_str()), out);
    const size_t colon = ref.find(':');
    if (colon != std::string::npos && ref.rfind("dw3:", 0) != 0) return previewModelOfModDigimon(ref.substr(0, colon), ref.substr(colon + 1), partner, out);
    if (colon == std::string::npos && !ref.empty() && !defaultMod.empty()) return previewModelOfModDigimon(defaultMod, ref, partner, out);
    out.why = tr("No 3D model yet: this Digimon uses its base's model.");
    return false;
}

std::string previewFirstPng(const std::string &dir) {
    std::error_code ec;
    std::string best;
    for (const fs::directory_entry &e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec) || e.path().extension() != ".png") continue;
        const std::string name = e.path().filename().string();
        if (best.empty() || name < best) best = name;
    }
    if (!best.empty()) return (fs::path(dir) / best).string();
    // a screen whose pieces sit in sub-folders (the gym's effects): the first PNG in path order
    std::string deep;
    for (const fs::directory_entry &e : fs::recursive_directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec) || e.path().extension() != ".png") continue;
        const std::string p = e.path().string();
        if (deep.empty() || p < deep) deep = p;
    }
    return deep;
}

std::string previewBaseFolder(const std::string &baseRef) {
    const std::string num = numberAfterSlash(baseRef, "dw3:partner/");
    return num.empty() ? std::string() : partnerFolderOfId(std::atoi(num.c_str()));
}

std::string previewPartnerBase(const std::string &modDir, const std::string &key) {
    const std::string text = modDir.empty() ? std::string() : recordReadFile((fs::path(modDir) / "partners" / key / "partner.json").string());
    ExtJson j = ExtJson();
    std::string out;
    if (!text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0) {
        const ExtJson *b = extJsonGet(&j, "base");
        if (b != nullptr && b->t == 1 && b->str != nullptr) out = b->str;
        extJsonFree(&j);
    }
    return out;
}

PreviewPartnerArt previewPartnerArt(const std::string &modDir, const std::string &key, const std::string &baseFolder) {
    PreviewPartnerArt a;
    a.baseFolder = baseFolder;
    std::error_code ec;
    const fs::path own = modDir.empty() ? fs::path() : fs::path(modDir) / "partners" / key;
    const fs::path base = baseFolder.empty() ? fs::path() : fs::path(recordDataDir()) / "partners" / baseFolder;
    auto pick = [&](PreviewArtFile &f, const char *file, bool folder) {
        for (int pass = 0; pass < 2; pass++) {
            const fs::path &root = pass == 0 ? own : base;
            if (root.empty()) continue;
            const std::string path = folder ? previewFirstPng((root / file).string()) : (fs::is_regular_file(root / file, ec) ? (root / file).string() : std::string());
            if (path.empty()) continue;
            f.path = path;
            f.fromBase = pass == 1 && !modDir.empty(); // an original partner's own files are not a fallback
            return;
        }
    };
    pick(a.portrait, "portrait.png", false);
    pick(a.icon, "icon.png", false);
    pick(a.field, "field", true);
    return a;
}

int previewRestTriangles(const PreviewModel &m) {
    if (!m.ok) return 0;
    ModelScene scene;
    std::string why;
    if (!scene.load(m.blob, why)) return 0;
    ScenePose pose;
    scene.poseFrame(scene.restFrame(), pose);
    std::vector<SceneTri> tris;
    SceneCamera cam;
    scene.triangles(pose, cam, kRef * 0.78f / scene.extent(), false, tris);
    return static_cast<int>(tris.size());
}

// ---- the live view ----

bool previewLiveOpen(const std::string &ref, const std::string &mod, bool partner) {
    const std::string key = mod + "|" + ref + (partner ? "|p" : "|e");
    gLive.drawn = true;
    if (gLive.open && gLive.key == key) return gLive.scene.isLoaded();
    gLive.clear();
    gLive.open = true;
    gLive.key = key;
    if (!previewModelOfRef(ref, mod, partner, gLive.model)) return false;
    std::string why;
    if (!gLive.scene.load(gLive.model.blob, why)) {
        gLive.model.why = why;
        gLive.model.ok = false;
        return false;
    }
    gLive.model.blob.clear(); // the scene holds what it needs
    if (!gLive.scene.texture().empty()) gLive.tex = cardFaceTexture(0, gLive.scene.texture().data(), gLive.scene.textureWidth(), MV_TEX);
    ScenePose pose;
    poseAt(gLive.scene, -1, 0, pose);
    std::vector<SceneTri> tris;
    SceneCamera cam;
    gLive.scene.triangles(pose, cam, kRef * 0.78f / gLive.scene.extent(), false, tris);
    gLive.triangles = static_cast<int>(tris.size());
    return true;
}

void previewLive(const std::string &ref, const std::string &mod, bool partner, float height) {
    const bool ok = previewLiveOpen(ref, mod, partner);
    Live &L = gLive;
    if (!ok) {
        ImGui::TextColored(themeTextMuted(), "%s", L.model.why.empty() ? tr("Nothing to show yet: the baker did not take this model.") : L.model.why.c_str());
        return;
    }
    themePushCaption();
    ImGui::TextUnformatted(sourceWord(L.model).c_str());
    themePopText();
    struct Role { int slot; const char *label; };
    const Role roles[] = {{0, tr("Idle")}, {3, tr("Hit")}, {10, tr("KO")}, {12, tr("Entry / victory")}};
    const std::vector<int> have = L.scene.slots();
    const float em = ImGui::GetFontSize();
    const std::string cur = L.slot < 0 ? std::string(tr("Rest pose")) : [&] {
        for (const Role &r : roles)
            if (r.slot == L.slot) return std::string(r.label);
        return std::string(tr("Rest pose"));
    }();
    ImGui::SetNextItemWidth(em * 12);
    if (ImGui::BeginCombo("##prevrole", cur.c_str())) {
        if (ImGui::Selectable(tr("Rest pose"), L.slot < 0)) L.slot = -1;
        for (const Role &r : roles) {
            if (std::find(have.begin(), have.end(), r.slot) == have.end()) continue;
            if (ImGui::Selectable(r.label, L.slot == r.slot)) {
                L.slot = r.slot;
                L.acc = 0;
            }
        }
        ImGui::EndCombo();
    }
    const float dt = ImGui::GetIO().DeltaTime;
    if (L.slot < 0) L.yaw += dt * 0.6f; // the rest pose turns slowly
    else L.acc += static_cast<double>(dt) * 60.0;
    if (L.slot >= 0) {
        std::vector<int> frames;
        int lf = -1;
        const int n = L.scene.ticks(L.slot, frames, lf);
        if (n > 0 && lf < 0 && L.acc > n + 30) L.acc = 0;
    }
    const ImVec2 size(std::max(em * 8, ImGui::GetContentRegionAvail().x), height);
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + size.x, p0.y + size.y);
    ImGui::InvisibleButton("##prevcanvas", size, ImGuiButtonFlags_MouseButtonLeft);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, ImGui::GetColorU32(themeSurface()), 6.f);
    dl->AddRect(p0, p1, ImGui::GetColorU32(ImGuiCol_Border), 6.f);
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f)) {
        L.yaw += ImGui::GetIO().MouseDelta.x * 0.01f;
        L.pitch = std::clamp(L.pitch + ImGui::GetIO().MouseDelta.y * 0.01f, -1.45f, 1.45f);
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.f) L.zoom = std::clamp(L.zoom * (1.f + 0.1f * ImGui::GetIO().MouseWheel), 0.3f, 6.f);
    ScenePose pose;
    poseAt(L.scene, L.slot, L.acc, pose);
    SceneCamera cam;
    cam.yaw = L.yaw;
    cam.pitch = L.pitch;
    cam.zoom = L.zoom;
    std::vector<SceneTri> tris;
    L.scene.triangles(pose, cam, size.y * 0.78f / L.scene.extent() * L.zoom, false, tris);
    L.triangles = static_cast<int>(tris.size());
    dl->PushClipRect(p0, p1, true);
    drawTriangles(dl, ImVec2((p0.x + p1.x) / 2, (p0.y + p1.y) / 2), 1.f, tris, L.tex);
    dl->PopClipRect();
}

void previewPartnerPictures(const PreviewPartnerArt &art, float box) {
    struct Item { const char *label; const PreviewArtFile *f; };
    const Item items[] = {{tr("Portrait"), &art.portrait}, {tr("Icon"), &art.icon}, {tr("Field sprite"), &art.field}};
    for (size_t i = 0; i < 3; i++) {
        ImGui::BeginGroup();
        ImGui::PushID(static_cast<int>(i));
        themePushCaption();
        ImGui::TextUnformatted(items[i].label);
        themePopText();
        const PreviewArtFile &f = *items[i].f;
        if (f.path.empty()) {
            ImGui::Dummy(ImVec2(box, box));
            ImGui::TextColored(themeTextMuted(), "%s", tr("none"));
        } else {
            if (!previewImage(f.path, box)) ImGui::Dummy(ImVec2(box, box));
            ImGui::TextColored(themeTextMuted(), "%s", f.fromBase ? trf("from %s", art.baseFolder.c_str()).c_str() : tr("its own file"));
        }
        ImGui::PopID();
        ImGui::EndGroup();
        if (ImGui::IsItemHovered() && !f.path.empty()) uiTooltipText(f.path.c_str());
        if (i < 2) ImGui::SameLine(0, ImGui::GetFontSize() * 1.5f);
    }
}

// ---- static snapshots ----

namespace {

// The snapshot of a model's rest pose, built when the frame's budget allows (`force`: the proof builds it at once).
Snapshot &snapshotOf(const std::string &ref, const std::string &mod, bool partner, bool force) {
    const std::string key = mod + "|" + ref + (partner ? "|p" : "|e");
    Snapshot &s = gStatics[key];
    s.used = gFrame;
    if (!s.ready && !s.failed && (force || gLoads < kLoadsPerFrame)) {
        gLoads++;
        PreviewModel m;
        ModelScene scene;
        std::string why;
        if (previewModelOfRef(ref, mod, partner, m) && scene.load(m.blob, why)) {
            ScenePose pose;
            scene.poseFrame(scene.restFrame(), pose);
            SceneCamera cam;
            scene.triangles(pose, cam, kRef * 0.78f / scene.extent(), false, s.tris);
            if (!scene.texture().empty()) s.tex = cardFaceTexture(0, scene.texture().data(), scene.textureWidth(), MV_TEX);
            s.ready = true;
        } else {
            s.failed = true;
        }
    }
    return s;
}

} // namespace

int previewStaticTriangles(const std::string &ref, const std::string &mod, bool partner) {
    const Snapshot &s = snapshotOf(ref, mod, partner, true);
    return s.ready ? static_cast<int>(s.tris.size()) : 0;
}

bool previewStatic(const std::string &ref, const std::string &mod, bool partner, float size) {
    Snapshot &s = snapshotOf(ref, mod, partner, false);
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + size, p0.y + size);
    ImGui::Dummy(ImVec2(size, size));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, ImGui::GetColorU32(themeSurface()), 4.f);
    if (!s.ready) return false;
    dl->PushClipRect(p0, p1, true);
    drawTriangles(dl, ImVec2((p0.x + p1.x) / 2, (p0.y + p1.y) / 2), size / kRef, s.tris, s.tex);
    dl->PopClipRect();
    return true;
}

void previewEnemyStrip(const std::vector<std::string> &refs, const std::vector<std::string> &lines, const std::string &mod, float size) {
    for (size_t i = 0; i < refs.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        if (i > 0) ImGui::SameLine();
        if (refs[i].empty()) ImGui::Dummy(ImVec2(size, size));
        else previewStatic(refs[i], mod, false, size);
        if (ImGui::IsItemHovered() && i < lines.size()) uiTooltipText(lines[i].c_str());
        ImGui::PopID();
    }
}

bool previewImage(const std::string &path, float box) {
    const Thumb *t = path.empty() ? nullptr : thumbGet(path);
    if (t == nullptr || t->tex == 0 || t->w <= 0 || t->h <= 0) return false;
    const float k = std::min(box / static_cast<float>(t->w), box / static_cast<float>(t->h));
    ImGui::Image(static_cast<ImTextureID>(t->tex), ImVec2(static_cast<float>(t->w) * k, static_cast<float>(t->h) * k));
    return true;
}

// ---- frame bookkeeping ----

void previewBeginFrame() {
    gFrame++;
    gLoads = 0;
    if (gLive.open && !gLive.drawn) gLive.clear(); // nobody drew it the frame before: the form closed
    gLive.drawn = false;
    if (gStatics.size() > kMaxStatics) {
        std::vector<std::pair<long, std::string>> order;
        for (auto &kv : gStatics) order.emplace_back(kv.second.used, kv.first);
        std::sort(order.begin(), order.end());
        for (size_t i = 0; gStatics.size() > kMaxStatics && i < order.size(); i++) {
            if (order[i].first == gFrame) break;
            freeSnapshot(gStatics[order[i].second]);
            gStatics.erase(order[i].second);
        }
    }
}

void previewFreeAll() {
    gLive.clear();
    for (auto &kv : gStatics) freeSnapshot(kv.second);
    gStatics.clear();
}

PreviewStats previewStats() {
    PreviewStats s;
    s.liveOpen = gLive.open;
    s.liveId = gLive.key;
    s.liveTriangles = gLive.triangles;
    s.statics = static_cast<int>(gStatics.size());
    return s;
}
