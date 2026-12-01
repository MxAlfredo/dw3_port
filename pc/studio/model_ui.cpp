// The 3D model window; see model_ui.h.
#include "model_ui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>

#include "card_face.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "content_index.h"
#include "file_dialog.h"
#include "model_doc.h"
#include "model_scene.h"
#include "model_techs.h"
#include "panels.h"
#include "process_launch.h"
#include "record_editor.h"
#include "records_model.h"
#include "stage_browser.h"
#include "studio.h"
#include "theme.h"
#include "ui_widgets.h"

namespace fs = std::filesystem;

const char *const kModelWindow = TR_NOOP("3D model");

extern "C" int dpToolDisc(const char *arg, char *bin, int cap); // shim/disc_picker.c: the disc the command line names, else the one the game remembers

namespace {

struct Viewer {
    ModelScene scene;
    unsigned tex = 0;
    std::string note; // why there is nothing to show
    void clear() {
        scene.clear();
        cardFaceFreeTexture(tex);
        note.clear();
    }
};

struct State {
    bool want = false, open = false;
    std::string mod, key;
    ModelDoc doc;
    int originalId = -1; // the read-only view of an original
    int motionsId = -1;  // by reference: the fighter whose motions the Digimon plays (-1: the model's own)
    std::string owner;   // by reference: the Digimon of the mod that takes the model
    bool creating = false;
    char newKey[64] = "";
    std::string newBase; // the fighter the new model starts from
    Viewer mine, orig;
    int stamp = -1;      // the bake the viewers were made from
    SceneCamera cam;
    bool bothSides = false;
    bool battle = false; // W21h: the game's battle camera instead of the orbit
    int slot = -1;       // the motion played: -1 the rest pose
    std::vector<int> seq; // W35e: the steps of a whole technique being played in order (empty: just `slot`)
    bool groupOpen[16] = {}; // the motion map: which whole techniques show their steps (by script)
    bool playing = true;
    double acc = 0;
    std::string message;
    bool messageOk = true;
    char newSlot[8] = "";
    int addSlot = 5;
    ChildProcess child;
    long long game = 0;     // the game "Play in the game" started (process_launch.h handle), 0 when none runs
    std::string pyOut;
    bool pyRan = false;
    int presetSlot = -2;
    bool scrollEnd = false; // the screenshot of the lower half of the form
    int focus = 0;          // frames left to bring the panel forward (the dock layout may not be ready on the first)
    int tab = -1;           // the tab a request asks for (0 Slots, 1 Techniques, 2 Model), -1 none
    EffectiveModel eff;     // the Digimon's effective model (Slots and Techniques tabs)
    TechReport techs;
    bool dataValid = false; // eff and techs are current
};
State S;

// W21h: the game's battle camera of the fighter the view shows (its camera table and place: model_doc.h modelCamerasOf), resolved once per Digimon.
struct BattleSrc {
    int fighter = -2; // -2: not resolved
    std::string tag;
    SceneBattleView view;
    bool ok = false;
    std::string why;
};
BattleSrc BS;

void resolveBattle(BattleSrc &b, int fighter, const std::string &modDir, const std::string &key) {
    const std::string tag = std::to_string(fighter) + "|" + modDir + "|" + key;
    if (b.fighter != -2 && b.tag == tag) return;
    b = BattleSrc();
    b.fighter = fighter;
    b.tag = tag;
    if (fighter < 0) {
        b.why = tr("No camera to use: this Digimon names no original fighter as its template or base.");
        return;
    }
    ModelCameras c;
    if (!modelCamerasOf(fighter, c, b.why)) return;
    const size_t idx = c.partner ? 8 : 0; // the fighter's own view: FIGHTSTG_getFighterView(0, 8) for a partner, (0x10, 0) for an enemy (camera_task.c:50-56)
    if (idx >= c.rows.size()) {
        b.why = trf("The cameras of fighter %d are damaged in the exported data (export it again)", fighter);
        return;
    }
    b.view.partner = c.partner;
    b.view.distance = c.distance;
    b.view.height = c.height;
    if (!modDir.empty() && !key.empty()) {
        const ModelPlace pl = modelPlaceOf(modDir, key);
        if (pl.hasDistance) b.view.distance = pl.distance;
        if (pl.hasHeight) b.view.height = pl.height;
    }
    b.view.camera = static_cast<int>(idx);
    modelViewFromRow(&c.rows[idx], &b.view.view);
    b.ok = true;
}

// The original fighter whose camera table the panel's Digimon gets.
int panelCameraFighter(std::string *modDir, std::string *key) {
    const std::string k = !S.owner.empty() ? S.owner : S.key;
    if (!k.empty() && !S.mod.empty()) {
        const std::string dir = recordModDir(S.mod);
        if (!dir.empty()) {
            if (modDir != nullptr) *modDir = dir;
            if (key != nullptr) *key = k;
            const int id = modelCameraFighter(dir, k);
            if (id >= 0) return id;
        }
    }
    return S.originalId;
}

std::string pythonScript() {
    std::error_code ec;
    fs::path p = currentExecutable();
    for (int i = 0; i < 6 && !p.empty(); i++) {
        p = p.parent_path();
        const fs::path c = p / "tools" / "model_import.py";
        if (fs::exists(c, ec)) return c.string();
    }
    p = fs::current_path(ec);
    for (int i = 0; i < 6 && !p.empty(); i++) {
        const fs::path c = p / "tools" / "model_import.py";
        if (fs::exists(c, ec)) return c.string();
        p = p.parent_path();
    }
    return "";
}

// The full path of a program found on PATH (the launcher does not search it), "" when there is none.
std::string findOnPath(const char *program) {
    const char *path = std::getenv("PATH");
    if (path == nullptr) return "";
#ifdef _WIN32
    const char sep = ';';
    const std::string exe = std::string(program) + ".exe";
#else
    const char sep = ':';
    const std::string exe = program;
#endif
    const std::string all = path;
    std::error_code ec;
    for (size_t at = 0; at <= all.size();) {
        size_t e = all.find(sep, at);
        if (e == std::string::npos) e = all.size();
        const fs::path c = fs::path(all.substr(at, e - at)) / exe;
        if (e > at && fs::exists(c, ec) && !fs::is_directory(c, ec)) return c.string();
        at = e + 1;
    }
    return "";
}

} // namespace

std::vector<std::string> modelCheckCommand(const std::string &modelJson) {
    const std::string script = pythonScript();
#ifdef _WIN32
    const std::string python = findOnPath("python");
#else
    const std::string python = findOnPath("python3");
#endif
    if (script.empty() || python.empty()) return {};
    return {python, "-I", script, modelJson, "--check"};
}

namespace {

// A dim paragraph that wraps at the window's edge.
void mutedWrapped(const char *text) {
    ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void loadViewer(Viewer &v, const std::vector<uint8_t> &blob) {
    v.clear();
    std::string why;
    if (blob.empty()) return;
    if (!v.scene.load(blob, why)) {
        v.note = why;
        return;
    }
    if (!v.scene.texture().empty()) v.tex = cardFaceTexture(0, v.scene.texture().data(), MV_TEX, MV_TEX);
}

void refreshViewers() {
    S.stamp = S.doc.bakes();
    S.dataValid = false;
    loadViewer(S.mine, S.doc.blob());
    S.orig.clear();
    const int id = S.originalId >= 0 ? S.originalId : (S.doc.hasOriginal() ? ModelDoc::fighterId(S.doc.base().from) : -1);
    if (id >= 0) {
        const std::string folder = ModelDoc::originalFolder(id);
        std::vector<uint8_t> blob;
        std::vector<ModelLine> lines;
        std::string why;
        if (!folder.empty() && modelBakeFolder(folder, blob, lines, why)) loadViewer(S.orig, blob);
        else S.orig.note = why.empty() ? tr("The original's exported model is not in the data folder (File > Export the game's data...).") : why;
    }
    S.slot = -1;
    S.seq.clear();
    S.acc = 0;
}

void openModel() {
    S.dataValid = false;
    S.doc.close();
    S.mine.clear();
    S.orig.clear();
    S.message.clear();
    S.creating = false;
    S.pyOut.clear();
    S.pyRan = false;
    S.cam = SceneCamera();
    S.slot = -1;
    S.seq.clear();
    S.stamp = -1;
    BS = BattleSrc();
    if (S.originalId >= 0) {
        refreshViewers();
        return;
    }
    if (S.key.empty()) {
        S.creating = true;
        return;
    }
    std::string kind;
    const std::string dir = recordModDir(S.mod, &kind);
    std::string why;
    if (dir.empty() || !S.doc.open(S.mod, dir, S.key, why)) {
        S.creating = true;
        std::snprintf(S.newKey, sizeof S.newKey, "%s", S.key.c_str());
        return;
    }
    refreshViewers();
}

// ---- the 3D view ----

void drawCanvas(const char *id, Viewer &v, ImVec2 size, const ScenePose &pose, const char *caption, SceneCamera &cam = S.cam, const bool &bothSides = S.bothSides, const BattleSrc *battle = nullptr) {
    ImGui::TextColored(themeTextMuted(), "%s", caption);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size, ImGuiButtonFlags_MouseButtonLeft);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + size.x, p0.y + size.y);
    dl->AddRectFilled(p0, p1, ImGui::GetColorU32(themeSurface()), 6.f);
    dl->AddRect(p0, p1, ImGui::GetColorU32(ImGuiCol_Border), 6.f);
    const bool game = battle != nullptr && battle->ok; // the battle camera is fixed: no orbit, no zoom
    if (!game && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f)) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        cam.yaw += d.x * 0.01f;
        cam.pitch = std::clamp(cam.pitch + d.y * 0.01f, -1.45f, 1.45f);
    }
    if (!game && ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.f) cam.zoom = std::clamp(cam.zoom * (1.f + 0.1f * ImGui::GetIO().MouseWheel), 0.3f, 6.f);
    if (!v.scene.isLoaded()) {
        const char *msg = v.note.empty() ? tr("Nothing to show yet: the baker did not take this model.") : v.note.c_str();
        dl->AddText(ImVec2(p0.x + 12, p0.y + 12), ImGui::GetColorU32(themeTextMuted()), msg);
        return;
    }
    const ImVec2 c((p0.x + p1.x) / 2, (p0.y + p1.y) / 2);
    SceneCamera use = cam;
    float ppu = size.y * 0.78f / v.scene.extent() * cam.zoom;
    ImVec2 q0 = p0, q1 = p1;
    if (game) {
        // the game's screen (320 x 240 from its centre) fitted into the canvas
        use.battle = &battle->view;
        ppu = std::min(size.x / kBattleScreenW, size.y / kBattleScreenH);
        q0 = ImVec2(c.x - kBattleScreenW * ppu / 2, c.y - kBattleScreenH * ppu / 2);
        q1 = ImVec2(c.x + kBattleScreenW * ppu / 2, c.y + kBattleScreenH * ppu / 2);
        dl->AddRectFilled(q0, q1, IM_COL32(18, 20, 28, 255));
        dl->AddRect(q0, q1, ImGui::GetColorU32(ImGuiCol_Border));
    }
    std::vector<SceneTri> tris;
    v.scene.triangles(pose, use, ppu, bothSides, tris);
    dl->PushClipRect(q0, q1, true);
    if (v.tex != 0) {
        dl->PushTexture(ImTextureRef(static_cast<ImTextureID>(v.tex)));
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
    dl->PopClipRect();
    if (game) {
        const std::string info = trf("Battle camera %d of fighter %d, projection %d", battle->view.camera, battle->fighter, battle->view.view.proj);
        dl->AddText(ImVec2(p0.x + 8, p1.y - ImGui::GetFontSize() - 6), ImGui::GetColorU32(themeTextMuted()), info.c_str());
    } else if (battle != nullptr && !battle->ok && !battle->why.empty()) {
        dl->AddText(ImVec2(p0.x + 8, p1.y - ImGui::GetFontSize() - 6), ImGui::GetColorU32(themeError()), battle->why.c_str());
    }
}

// The pose a viewer shows at `acc` ticks into `slot` (-1: the rest pose): the game's own blend on a blend tick (model_view.h modelViewPoseTick).
void poseAt(Viewer &v, int slot, double acc, ScenePose &out) {
    if (!v.scene.isLoaded()) return;
    if (slot < 0) {
        v.scene.poseFrame(v.scene.restFrame(), out);
        return;
    }
    std::vector<MvTick> ticks;
    int loopFrom = -1;
    const int n = v.scene.ticks(slot, ticks, loopFrom);
    if (n == 0) {
        v.scene.poseFrame(v.scene.restFrame(), out);
        return;
    }
    int tick = static_cast<int>(acc);
    if (tick >= n) {
        if (loopFrom >= 0) tick = loopFrom + (tick - n) % std::max(1, n - loopFrom);
        else tick = n - 1;
    }
    v.scene.poseTick(ticks, std::clamp(tick, 0, n - 1), out);
}

// ---- W35e: whole technique sequences ----

// The slots of a technique's sequence that `have` holds, in the order the battle script plays them.
std::vector<int> presentSteps(const MotionGroup &g, const std::vector<int> &have) {
    std::vector<int> out;
    for (int s : g.slots)
        if (std::find(have.begin(), have.end(), s) != have.end()) out.push_back(s);
    return out;
}

// Starts playing a sequence (or one slot when `steps` has one and `whole` is false) from its first step.
void startMotion(int slot, const std::vector<int> &steps, int &cur, std::vector<int> &seq, double &acc, bool &playing) {
    seq = steps;
    cur = slot;
    acc = 0;
    playing = true;
}

// Called every frame with the length in ticks of the motion playing: when it ends inside a sequence the next step starts.
void advanceSequence(const std::vector<int> &seq, int &slot, double &acc, int ticks) {
    if (seq.empty() || slot < 0 || ticks <= 0 || acc <= ticks) return;
    slot = motionSequenceNext(seq, slot);
    acc = 0;
}

// The motion picker: whole techniques first (one row each, with its steps folded under it as sub-entries), then the single slots (idle, hit, KO, entries...).
// `suffix` adds muted text after a slot's name (where it comes from).
void motionPicker(const char *id, float width, const std::vector<int> &have, int &slot, std::vector<int> &seq, double &acc, bool &playing, const std::function<std::string(int)> &suffix) {
    const std::string cur = slot < 0 ? std::string(tr("Rest pose")) : motionSlotLabel(slot);
    ImGui::SetNextItemWidth(width);
    if (!ImGui::BeginCombo(id, cur.c_str())) return;
    if (ImGui::Selectable(tr("Rest pose"), slot < 0)) {
        slot = -1;
        seq.clear();
    }
    for (const MotionGroup &g : motionGroups()) {
        const std::vector<int> steps = presentSteps(g, have);
        if (steps.empty()) continue;
        ImGui::PushID(g.script);
        const bool whole = !seq.empty() && motionGroupOfSlot(slot) == g.script;
        if (ImGui::Selectable((ICON_PLAY "  " + trf("%s - %d steps", g.name.c_str(), static_cast<int>(steps.size())) + "###whole").c_str(), whole)) startMotion(steps[0], steps, slot, seq, acc, playing);
        if (ImGui::IsItemHovered()) uiTooltipText((std::string(tr("Plays the whole technique, every step in order, like the battle.")) + "\n" + motionSlotEvidence(steps[0])).c_str());
        ImGui::Indent();
        for (size_t k = 0; k < steps.size(); k++) {
            ImGui::PushID(steps[k]);
            const std::string label = trf("Step %d (slot %d)", static_cast<int>(k) + 1, steps[k]) + suffix(steps[k]) + "###step";
            if (ImGui::Selectable(label.c_str(), seq.empty() && slot == steps[k])) startMotion(steps[k], {}, slot, seq, acc, playing);
            ImGui::PopID();
        }
        ImGui::Unindent();
        ImGui::PopID();
    }
    for (int sl : have) {
        if (motionGroupOfSlot(sl) != 0) continue;
        if (ImGui::Selectable((motionSlotLabel(sl) + suffix(sl) + "##single" + std::to_string(sl)).c_str(), seq.empty() && slot == sl)) startMotion(sl, {}, slot, seq, acc, playing);
        if (ImGui::IsItemHovered()) uiTooltipText(motionSlotEvidence(sl).c_str());
    }
    ImGui::EndCombo();
}

void drawViewer(ImVec2 size) {
    const bool both = S.orig.scene.isLoaded() || !S.orig.note.empty();
    // the motion to play: the slots the mine/original model has
    const std::vector<int> slots = S.mine.scene.isLoaded() ? S.mine.scene.slots() : S.orig.scene.slots();
    motionPicker("##motion", ImGui::GetFontSize() * 24, slots, S.slot, S.seq, S.acc, S.playing, [](int) { return std::string(); });
    ImGui::SameLine();
    if (ImGui::Button((S.playing ? std::string(tr("Pause")) : std::string(ICON_PLAY "  ") + tr("Play")).c_str())) S.playing = !S.playing;
    ImGui::SameLine();
    if (ImGui::Button(trId("Reset view"))) S.cam = SceneCamera();
    ImGui::SameLine();
    ImGui::Checkbox(tr("Both sides"), &S.bothSides);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("The game draws one side of each polygon (the side that faces the camera). Tick this to see the back faces too."));
    ImGui::SameLine();
    ImGui::Checkbox(tr("Battle camera"), &S.battle);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Draws the model the way the game's battle camera shows this fighter: its camera, the place the game stands it and the console's perspective on a 320 x 240 screen. Untick it for the free orbit."));
    std::string camTag, camKey;
    if (S.battle) resolveBattle(BS, panelCameraFighter(&camTag, &camKey), camTag, camKey);
    mutedWrapped(S.battle && BS.ok ? tr("The battle camera is fixed: it is the view the game gives this fighter. 60 keyframes a second, like the game.") : tr("Drag to turn the model, scroll to zoom. 60 keyframes a second, like the game."));
    if (S.playing && S.slot >= 0) S.acc += static_cast<double>(ImGui::GetIO().DeltaTime) * 60.0;
    if (S.mine.scene.isLoaded()) {
        std::vector<int> frames;
        int lf = -1;
        const int n = S.mine.scene.ticks(S.slot, frames, lf);
        if (!S.seq.empty()) advanceSequence(S.seq, S.slot, S.acc, n);
        else if (S.slot >= 0 && n > 0 && lf < 0 && S.acc > n + 30) S.acc = 0; // a motion that ends: show it again
    }
    const float w = both ? (size.x - ImGui::GetStyle().ItemSpacing.x) / 2 : size.x;
    if (S.originalId < 0) {
        ImGui::BeginGroup();
        ScenePose pose;
        poseAt(S.mine, S.slot, S.acc, pose);
        drawCanvas("##mine", S.mine, ImVec2(w, size.y), pose, tr("This model"), S.cam, S.bothSides, S.battle ? &BS : nullptr);
        ImGui::EndGroup();
    }
    if (both) {
        if (S.originalId < 0) ImGui::SameLine();
        ImGui::BeginGroup();
        ScenePose pose;
        poseAt(S.orig, S.slot, S.acc, pose);
        drawCanvas("##orig", S.orig, ImVec2(S.originalId >= 0 ? size.x : w, size.y), pose, S.originalId >= 0 ? (S.owner.empty() ? tr("Original model") : tr("This model")) : tr("The original it starts from"), S.cam, S.bothSides, S.battle ? &BS : nullptr);
        ImGui::EndGroup();
    }
}

// ---- the form ----

std::string valueText(const ModelSlot &s) {
    if (s.kind == 1) return trf("same as slot %d", s.copy);
    return s.anim;
}

// The animation (or "same as slot N") of one entry as a combo; true when it changed.
bool animCombo(const char *id, ModelSlot &s, const std::vector<std::string> &anims, float width) {
    bool changed = false;
    ImGui::SetNextItemWidth(width);
    if (anims.empty() && s.kind != 1) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s", s.anim.c_str());
        if (ImGui::InputText(id, buf, sizeof buf)) {
            s.anim = buf;
            changed = true;
        }
        return changed;
    }
    if (ImGui::BeginCombo(id, valueText(s).c_str())) {
        for (const std::string &a : anims)
            if (ImGui::Selectable((a + "##a").c_str(), s.kind != 1 && s.anim == a)) {
                if (s.kind == 1) s.kind = 0;
                s.anim = a;
                changed = true;
            }
        ImGui::Separator();
        if (ImGui::Selectable(tr("same as another slot"), s.kind == 1) && s.kind != 1) {
            s.kind = 1;
            s.copy = s.slot == 0 ? 1 : 0;
            changed = true;
        }
        ImGui::EndCombo();
    }
    if (s.kind == 1) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
        if (ImGui::InputInt("##copy", &s.copy, 0, 0)) {
            s.copy = std::clamp(s.copy, 0, MV_SLOTS - 1);
            changed = true;
        }
    }
    return changed;
}

void drawDonorRow(const char *label, std::string &ref, const std::string &original, const StageBrowser &b, ModelDoc &d) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", original.empty() ? "-" : original.c_str());
    ImGui::TableSetColumnIndex(2);
    const int id = ModelDoc::fighterId(ref);
    std::string picked;
    ImGui::PushID(label);
    if (recordFighterPicker("pick", b.content, -1, id >= 0 ? std::to_string(id) : "", true, d.hasOriginal() ? tr("the original's") : nullptr, -FLT_MIN, picked)) {
        ref = picked.empty() ? "" : "dw3:digimon/" + picked;
        d.touch();
    }
    ImGui::PopID();
}

// W35c: the person's own texture or glTF into this model's folder (checked, written, baked again).
void drawTextureAndGltf(ModelDoc &d) {
    ImGui::SeparatorText(tr("Texture and glTF"));
    mutedWrapped(d.cur.from.empty() ? tr("Replace the texture with a PNG you painted, or bring a new glTF with its .bin and PNG. Both are written into this model's folder and baked again.")
                                    : tr("A PNG painted over the original's model.png (the same size and UV layout) re-skins the original model; a glTF of your own replaces its mesh and animations too. Both are written into this model's folder, so the original is never touched."));
    if (ImGui::Button((std::string(ICON_BRUSH "  ") + tr("Replace the texture (PNG)...") + "###modtex").c_str())) {
        FileDialogRequest req;
        req.title = tr("Pick the texture");
        req.patterns = {"*.png"};
        req.description = tr("PNG picture (.png)");
        fileDialogOpen(req, [](const std::string &path) {
            std::string written, why;
            const std::string orig = S.doc.cur.from.empty() ? std::string() : ModelDoc::originalFolder(ModelDoc::fighterId(S.doc.cur.from));
            S.messageOk = modelReplaceTexture(S.doc.folder(), S.doc.cur.gltf.empty() ? "model.gltf" : S.doc.cur.gltf, path, orig, written, why);
            S.message = S.messageOk ? trf("Wrote %s; the model is baked again.", written.c_str()) : why;
            if (S.messageOk) S.doc.bake();
        });
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Writes the picture as the model's texture (model.png, or the name its glTF reads). The baker fits its UV islands and keeps 16 colours per island."));
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_BOX "  ") + tr("Bring a glTF...") + "###modgltf").c_str())) {
        FileDialogRequest req;
        req.title = tr("Pick the glTF");
        req.patterns = {"*.gltf"};
        req.description = tr("glTF 2.0 model (.gltf)");
        fileDialogOpen(req, [](const std::string &path) {
            std::string why;
            S.messageOk = modelBringGltf(S.doc.folder(), S.doc.cur.gltf.empty() ? "model.gltf" : S.doc.cur.gltf, path, why);
            S.message = S.messageOk ? tr("The glTF, its .bin and its PNG were copied into the model's folder; the model is baked again.") : why;
            if (S.messageOk) S.doc.bake();
        });
    }
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Copies the .gltf and the .bin and PNG it names (next to it) into this model's folder, replacing the ones there, then bakes it. Map its animations in the motion map below."));
}

void drawForm(const StageBrowser &b) {
    ModelDoc &d = S.doc;
    uiBadge(tr("3D model"), contentTypeColour(ContentType::Model));
    ImGui::SameLine();
    ImGui::TextUnformatted(d.key().c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", d.mod().c_str());
    if (!d.cur.from.empty()) ImGui::TextWrapped("%s", trf("It starts from the original model %s (by reference: nothing of the disc is copied). What you set below replaces the original's; the rest stays the original's.", d.cur.from.c_str()).c_str());
    else ImGui::TextWrapped("%s", tr("This model brings its own glTF and PNG. The game bakes them when it loads; the donors give it the effects and cameras of an original fighter."));
    ImGui::Spacing();
    const float em = ImGui::GetFontSize();
    drawTextureAndGltf(d);
    if (ImGui::BeginTable("##donors", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("Donor"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn(tr("Original"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(tr("This model"), ImGuiTableColumnFlags_WidthStretch, 1.8f);
        ImGui::TableHeadersRow();
        auto name = [&](const std::string &ref) -> std::string {
            const int id = ModelDoc::fighterId(ref);
            if (id < 0) return "";
            const ContentEntry *e = contentAt(b.content, ContentType::Digimon, "", "dw3:digimon/" + std::to_string(id));
            return e != nullptr ? e->title + "  (" + std::to_string(id) + ")" : ref;
        };
        drawDonorRow(tr("Template (cameras, height)"), d.cur.templateRef, d.hasOriginal() ? name(d.original().templateRef) : "", b, d);
        drawDonorRow(tr("Effects (techniques)"), d.cur.effectsRef, d.hasOriginal() ? name(d.original().effectsRef) : "", b, d);
        ImGui::EndTable();
    }
    mutedWrapped(tr("The template gives the cameras and the size of the row; pick a fighter of the same kind (enemy or partner) and of a similar size. The effects donor's technique scripts talk to the model only by motion slot number."));
    ImGui::Spacing();
    ImGui::SeparatorText(tr("Motion map"));
    mutedWrapped(tr("Each slot plays one animation of the glTF. The game needs at least slots 0, 1, 2, 3, 4, 10, 11, 12 and 14; slots 0 and 1 are the idles and loop. The fill gives every slot you leave out an animation."));
    std::vector<int> rows;
    for (const ModelSlot &s : d.cur.slots) rows.push_back(s.slot);
    if (d.hasOriginal())
        for (const ModelSlot &s : d.original().slots)
            if (std::find(rows.begin(), rows.end(), s.slot) == rows.end()) rows.push_back(s.slot);
    std::sort(rows.begin(), rows.end());
    if (ImGui::BeginTable("##motions", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("Slot"), ImGuiTableColumnFlags_WidthFixed, em * 3.5f);
        ImGui::TableSetupColumn(tr("Original"), ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableSetupColumn(tr("This model"), ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("##acts", ImGuiTableColumnFlags_WidthFixed, em * 5.5f);
        ImGui::TableHeadersRow();
        int removeSlot = -1;
        int lastGroup = 0;
        for (int slot : rows) {
            const int grp = motionGroupOfSlot(slot);
            if (grp != 0 && grp != lastGroup) { // W35e: a whole technique, one row; its steps fold under it
                MotionGroup g;
                for (const MotionGroup &m : motionGroups())
                    if (m.script == grp) g = m;
                const std::vector<int> steps = presentSteps(g, rows);
                std::vector<int> mineSteps;
                for (int st : steps)
                    for (const ModelSlot &ms : d.cur.slots)
                        if (ms.slot == st) mineSteps.push_back(st);
                ImGui::PushID(2000 + grp);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (ImGui::SmallButton((std::string(S.groupOpen[grp] ? ICON_CHEVRON_DOWN : ICON_CHEVRON_RIGHT) + "###fold").c_str())) S.groupOpen[grp] = !S.groupOpen[grp];
                ImGui::TableSetColumnIndex(1);
                ImGui::AlignTextToFramePadding();
                ImGui::TextWrapped("%s", g.name.c_str());
                if (ImGui::IsItemHovered()) uiTooltipText(motionSlotEvidence(slot).c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(themeTextMuted(), "%s", trf("%d steps", static_cast<int>(steps.size())).c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::BeginDisabled(!S.mine.scene.isLoaded() || mineSteps.empty() || d.changed());
                if (ImGui::SmallButton((std::string(ICON_PLAY) + "###plseq").c_str())) {
                    S.slot = mineSteps[0];
                    S.seq = mineSteps;
                    S.acc = 0;
                    S.playing = true;
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(d.changed() ? tr("Save first: the view shows the baked file") : tr("Plays the whole technique, every step in order, like the battle."));
                ImGui::PopID();
            }
            lastGroup = grp;
            if (grp != 0 && !S.groupOpen[grp]) continue;
            ImGui::PushID(slot);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            if (grp != 0) ImGui::Indent(em * 0.8f);
            ImGui::Text("%d", slot);
            if (grp != 0) ImGui::Unindent(em * 0.8f);
            if (ImGui::IsItemHovered()) uiTooltipText((motionSlotName(slot) + "\n" + motionSlotEvidence(slot)).c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::AlignTextToFramePadding();
            const ModelSlot *os = nullptr;
            if (d.hasOriginal())
                for (const ModelSlot &o : d.original().slots)
                    if (o.slot == slot) os = &o;
            ImGui::TextColored(themeTextMuted(), "%s", os != nullptr ? valueText(*os).c_str() : "-");
            ImGui::TableSetColumnIndex(2);
            ModelSlot *mine = nullptr;
            for (ModelSlot &s : d.cur.slots)
                if (s.slot == slot) mine = &s;
            if (mine != nullptr) {
                if (animCombo("##anim", *mine, d.animations(), -FLT_MIN)) d.touch();
                if (mine->kind == 2 && ImGui::IsItemHovered()) uiTooltipText(tr("This entry has more settings in model.json (loop, end, speed...). The form keeps them."));
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(themeTextMuted(), "%s", tr("the original's"));
            }
            ImGui::TableSetColumnIndex(3);
            if (mine != nullptr) {
                if (ImGui::SmallButton((std::string(ICON_UNDO_2) + "###rm").c_str())) removeSlot = slot;
                if (ImGui::IsItemHovered()) uiTooltipText(d.hasOriginal() ? tr("Go back to the original's animation for this slot") : tr("Take this slot out of the map"));
            } else if (os != nullptr && ImGui::SmallButton((std::string(tr("Change")) + "###chg").c_str())) {
                ModelSlot n = *os;
                n.orig = -1;
                d.cur.slots.push_back(n);
                std::sort(d.cur.slots.begin(), d.cur.slots.end(), [](const ModelSlot &x, const ModelSlot &y) { return x.slot < y.slot; });
                d.touch();
            }
            ImGui::SameLine();
            if (S.mine.scene.isLoaded() && mine != nullptr && ImGui::SmallButton((std::string(ICON_PLAY) + "###pl").c_str()) && d.changed() == false) {
                S.slot = slot;
                S.seq.clear();
                S.acc = 0;
                S.playing = true;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(d.changed() ? tr("Save first: the view shows the baked file") : tr("Play this slot in the view"));
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (removeSlot >= 0) {
            d.cur.slots.erase(std::remove_if(d.cur.slots.begin(), d.cur.slots.end(), [&](const ModelSlot &s) { return s.slot == removeSlot; }), d.cur.slots.end());
            d.touch();
        }
    }
    ImGui::SetNextItemWidth(em * 5);
    ImGui::InputInt("##addslot", &S.addSlot, 0, 0);
    S.addSlot = std::clamp(S.addSlot, 0, MV_SLOTS - 1);
    ImGui::SameLine();
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add slot") + "###addslotb").c_str())) {
        bool there = false;
        for (const ModelSlot &s : d.cur.slots) there = there || s.slot == S.addSlot;
        if (!there) {
            ModelSlot n;
            n.slot = S.addSlot;
            n.anim = d.animations().empty() ? "" : d.animations().front();
            d.cur.slots.push_back(n);
            std::sort(d.cur.slots.begin(), d.cur.slots.end(), [](const ModelSlot &x, const ModelSlot &y) { return x.slot < y.slot; });
            d.touch();
        }
    }
    ImGui::Spacing();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Fill (every slot left out)"));
    ImGui::SameLine(em * 16);
    if (d.cur.hasFill) {
        if (animCombo("##fill", d.cur.fill, d.animations(), em * 14)) d.touch();
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(ICON_X) + "###nofill").c_str())) {
            d.cur.hasFill = false;
            d.touch();
        }
    } else {
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Add a fill") + "###addfill").c_str())) {
            d.cur.hasFill = true;
            d.cur.fill = ModelSlot();
            d.cur.fill.slot = -1;
            d.cur.fill.anim = d.animations().empty() ? "" : d.animations().front();
            d.touch();
        }
        if (d.hasOriginal() && d.original().hasFill) {
            ImGui::SameLine();
            ImGui::TextColored(themeTextMuted(), "%s", trf("the original's: %s", valueText(d.original().fill).c_str()).c_str());
        }
    }
    for (const std::string &p : d.problems()) ImGui::TextColored(themeError(), "%s", p.c_str());
}

void drawBakeLines(ModelDoc &d) {
    ImGui::SeparatorText(tr("What the game's baker says"));
    if (!d.baked()) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("Not baked yet."));
        return;
    }
    if (d.bakeOk()) ImGui::TextColored(themeOk(), "%s", tr("The baker took this model."));
    bool any = false;
    for (const ModelLine &l : d.lines()) {
        ImGui::PushStyleColor(ImGuiCol_Text, l.warning ? themeWarn() : themeTextMuted());
        ImGui::TextWrapped("%s", l.text.c_str());
        ImGui::PopStyleColor();
        any = true;
    }
    if (!any && d.bakeOk()) ImGui::TextColored(themeTextMuted(), "%s", tr("It had nothing to say."));
    if (d.cur.from.empty() == false && !d.bakeOk()) mutedWrapped(tr("A model that starts from an original needs your disc to bake: start the game with it, or the Studio with the disc."));
}

void drawPythonHelper(ModelDoc &d) {
    if (!uiHeaderRow((std::string(tr("Check with the command-line importer")) + "###pycheck").c_str())) return;
    const std::string script = pythonScript();
    ImGui::TextWrapped("%s", tr("tools/model_import.py reads the same source (glTF, PNG, model.json) and prints its own report, with the colour error of the texture. It does not read your disc, so it cannot check a model that starts from an original."));
    if (script.empty()) {
        ImGui::TextColored(themeWarn(), "%s", tr("tools/model_import.py was not found next to the game. It is part of the source repository, not of the player's folder."));
        return;
    }
    std::string chunk;
    S.child.poll(chunk);
    S.pyOut += chunk;
    ImGui::BeginDisabled(S.child.running() || d.changed());
    if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Run the check") + "###pyrun").c_str())) {
        std::string err;
        S.pyOut.clear();
        S.pyRan = true;
        if (!S.child.start(modelCheckCommand(d.file()), {}, err)) S.pyOut = err;
    }
    ImGui::EndDisabled();
    if (d.changed() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Save first: the tool reads the file"));
    if (S.pyRan) {
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", S.child.running() ? tr("Running...") : trf("exit code %d", S.child.exitCode()).c_str());
        ImGui::BeginChild("##pyout", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 7), ImGuiChildFlags_Borders);
        ImGui::TextUnformatted(S.pyOut.c_str());
        ImGui::EndChild();
    }
}

void drawCreate(const StageBrowser &b) {
    ImGui::TextWrapped("%s", tr("Make a model by reference: it starts from the model of an original fighter, which the game reads from your own disc (nothing of it is copied into the mod). Later you can bring a glTF and a PNG of your own into the same folder."));
    ImGui::Spacing();
    ImGui::TextUnformatted(tr("Key (a-z, 0-9, - and _)"));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
    ImGui::InputText("##newkey", S.newKey, sizeof S.newKey);
    ImGui::TextUnformatted(tr("Starts from"));
    std::string picked;
    if (recordFighterPicker("newbase", b.content, -1, S.newBase, false, nullptr, ImGui::GetFontSize() * 22, picked)) S.newBase = picked;
    std::string why;
    const int id = S.newBase.empty() ? -1 : std::atoi(S.newBase.c_str());
    ImGui::BeginDisabled(S.mod.empty() || S.newKey[0] == 0 || id < 0);
    if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Create the model") + "###mkmodel").c_str())) {
        const std::string dir = recordModDir(S.mod);
        if (modelCreate(dir, S.newKey, id, why)) {
            S.key = S.newKey;
            openModel();
        } else {
            S.message = why;
            S.messageOk = false;
        }
    }
    ImGui::EndDisabled();
    if (S.mod.empty()) ImGui::TextColored(themeError(), "%s", tr("Select a mod in the Mods panel first."));
    if (!S.message.empty() && !S.messageOk) ImGui::TextColored(themeError(), "%s", S.message.c_str());
}

} // namespace

void modelEditorRequest(const std::string &mod, const std::string &key) {
    S.want = true;
    S.tab = -1;
    S.mod = mod;
    S.key = key;
    S.originalId = -1;
    S.motionsId = -1;
    S.owner.clear();
    S.presetSlot = -2;
    S.scrollEnd = false;
}

void modelEditorViewOriginal(int id) {
    S.want = true;
    S.tab = -1;
    S.originalId = id;
    S.motionsId = -1;
    S.owner.clear();
    S.mod.clear();
    S.key.clear();
    S.presetSlot = -2;
}

ModelSource modelEditorSourceOf(const std::string &mod, const std::string &key) {
    const std::string dir = recordModDir(mod);
    if (dir.empty() || key.empty()) return ModelSource::None;
    ModelDonors d;
    if (modelDonorsOf(dir, key, d)) return ModelSource::ByReference;
    std::error_code ec;
    return fs::exists(fs::path(dir) / "digimon" / key / "model" / "model.json", ec) ? ModelSource::Own : ModelSource::None;
}

bool modelEditorViewByReference(const std::string &mod, const std::string &key) {
    ModelDonors d;
    const std::string dir = recordModDir(mod);
    if (dir.empty() || !modelDonorsOf(dir, key, d)) return false;
    modelEditorViewOriginal(d.model);
    S.motionsId = d.motions;
    S.mod = mod;
    S.owner = key;
    return true;
}

void modelEditorOpen(const std::string &mod, const std::string &key, int tab) {
    if (modelEditorSourceOf(mod, key) == ModelSource::ByReference) modelEditorViewByReference(mod, key);
    else modelEditorRequest(mod, key);
    S.tab = tab;
}

void modelEditorShow(const std::string &mod, const std::string &key, int slot, bool scrollEnd, int tab, bool battle) {
    modelEditorOpen(mod, key, tab);
    S.battle = battle;
    S.presetSlot = slot;
    S.scrollEnd = scrollEnd;
}

void modelEditorShowOriginal(int id, int slot, bool battle) {
    modelEditorViewOriginal(id);
    S.battle = battle;
    S.presetSlot = slot;
}

namespace {

// What the panel does with a pending request on its first frame (the proof does the same without drawing): it opens, comes forward and loads the model.
void takeRequest() {
    S.want = false;
    S.open = true;
    S.focus = 30;
    panelOpen(PANEL_MODEL3D) = true;
    openModel();
}

} // namespace

ModelProbe modelEditorProbe() {
    ModelProbe p;
    if (S.want) takeRequest();
    p.panel = panelOpen(PANEL_MODEL3D);
    p.creating = S.creating;
    p.originalId = S.originalId;
    p.motionsId = S.motionsId;
    p.owner = S.owner;
    p.slots = S.mine.scene.isLoaded() ? S.mine.scene.slots().size() : S.orig.scene.slots().size();
    S.mine.clear();
    S.orig.clear();
    S.doc.close();
    return p;
}

bool modelEditorIsOpen() { return S.open && panelOpen(PANEL_MODEL3D); }

// ---- W21d/W21e: the 3D view inside the Digimon's form ----

namespace {

// The viewer of the form: its own camera and motion, the same canvas and scene as the model window (no second viewer).
struct InlineView {
    std::string mod, key, stamp;
    bool partner = false;
    EffectiveModel eff;
    Viewer view;
    SceneCamera cam;
    bool both = false;
    bool battle = false;
    BattleSrc bs;
    int slot = 0;
    std::vector<int> seq; // W35e: the steps of a whole technique playing in order
    bool playing = true;
    double acc = 0;
    int source = -1;      // "Inherit the common ones": the slot to copy (-1: the role's own)
    std::string undoFile, undoText, message;
    bool messageOk = true;
    bool drawn = false;   // the form drew it this frame (modelInlineBeginFrame frees the view of a form that closed)
};
InlineView V;

std::string fileStamp(const std::string &path) {
    std::error_code ec;
    const auto t = fs::last_write_time(path, ec);
    return ec ? std::string("-") : std::to_string(static_cast<long long>(t.time_since_epoch().count()));
}

std::string digimonStamp(const std::string &dir, const std::string &key, bool partner) {
    return fileStamp(dir + "/digimon/" + key + "/digimon.json") + fileStamp(dir + "/digimon/" + key + "/model/model.json") + (partner ? "p" : "e");
}

void loadInline(const std::string &mod, const std::string &key, bool partner, const std::string &dir) {
    V.mod = mod;
    V.key = key;
    V.partner = partner;
    V.stamp = digimonStamp(dir, key, partner);
    V.view.clear();
    V.bs = BattleSrc();
    modelEffective(mod, dir, key, partner, V.eff);
    if (V.eff.ok) loadViewer(V.view, V.eff.blob);
    std::vector<int> frames;
    int loopFrom = -1;
    if (!V.view.scene.isLoaded()) V.slot = -1, V.seq.clear();
    else if (V.slot < 0 || V.view.scene.ticks(V.slot, frames, loopFrom) == 0) V.slot = 0;
    V.acc = 0;
}

std::string fighterTitle(const StageBrowser &b, const std::string &ref) {
    const int id = ModelDoc::fighterId(ref);
    if (id < 0) return ref;
    const ContentEntry *e = contentAt(b.content, ContentType::Digimon, "", "dw3:digimon/" + std::to_string(id));
    return e != nullptr ? e->title : trf("fighter %d", id);
}

std::string originText(const SlotStatus &s, const StageBrowser &b) {
    switch (s.origin) {
    case SlotOrigin::Own: return tr("own");
    case SlotOrigin::Inherited: return trf("inherited from %s", fighterTitle(b, s.from).c_str());
    case SlotOrigin::Filled: return trf("filled with %s", s.from.c_str());
    case SlotOrigin::Missing: break;
    }
    return tr("missing");
}

ImVec4 originColour(const SlotStatus &s) {
    switch (s.origin) {
    case SlotOrigin::Own: return themeOk();
    case SlotOrigin::Missing: return s.required ? themeError() : themeTextMuted();
    default: return themeTextMuted();
    }
}

// The origin of each slot of an effective model (W21e), one row each; `play` (the panel) adds a button that plays the slot in the view. W35e: the steps of a whole
// technique fold under one row with a button that plays the sequence (`playSeq` receives its present slots).
void drawSlotTable(const EffectiveModel &e, const StageBrowser &b, int *play, std::vector<int> *playSeq) {
    const float em = ImGui::GetFontSize();
    if (!ImGui::BeginTable("##slotstab", play != nullptr ? 4 : 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
    if (play != nullptr) ImGui::TableSetupColumn("##play", ImGuiTableColumnFlags_WidthFixed, em * 2.2f);
    ImGui::TableSetupColumn(tr("Slot"), ImGuiTableColumnFlags_WidthStretch, 2.2f);
    ImGui::TableSetupColumn(tr("Where it comes from"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableSetupColumn("##req", ImGuiTableColumnFlags_WidthFixed, em * 6.f);
    std::vector<int> have;
    for (const SlotStatus &s : e.slots)
        if (s.origin != SlotOrigin::Missing) have.push_back(s.slot);
    bool groupOpen = false; // the steps of the technique whose row was drawn last are showing
    for (const SlotStatus &s : e.slots) {
        if (s.origin == SlotOrigin::Missing && !s.required && !motionSlotKnown(s.slot)) continue; // an unknown slot nobody asked for
        const int grp = motionGroupOfSlot(s.slot);
        if (grp != 0 && s.slot == motionSlotsOfScript(grp).front()) {
            MotionGroup g;
            for (const MotionGroup &m : motionGroups())
                if (m.script == grp) g = m;
            const std::vector<int> steps = presentSteps(g, have);
            ImGui::TableNextRow();
            const std::string pid = "###seq" + std::to_string(grp);
            if (play != nullptr) {
                ImGui::TableNextColumn();
                ImGui::BeginDisabled(steps.empty());
                if (ImGui::SmallButton((std::string(ICON_PLAY) + pid + "p").c_str()) && playSeq != nullptr) *playSeq = steps;
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(steps.empty() ? tr("missing: nothing plays here") : tr("Plays the whole technique, every step in order, like the battle."));
            }
            ImGui::TableNextColumn();
            groupOpen = ImGui::TreeNodeEx((trf("%s - %d steps", g.name.c_str(), static_cast<int>(g.slots.size())) + pid).c_str(), ImGuiTreeNodeFlags_SpanAvailWidth);
            if (ImGui::IsItemHovered()) uiTooltipText(motionSlotEvidence(s.slot).c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(themeTextMuted(), "%s", trf("%d of %d steps have a motion", static_cast<int>(steps.size()), static_cast<int>(g.slots.size())).c_str());
        }
        if (grp != 0 && !groupOpen) continue; // folded: only its row shows
        ImGui::TableNextRow();
        ImGui::PushID(s.slot);
        if (play != nullptr) {
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(s.origin == SlotOrigin::Missing);
            if (ImGui::SmallButton((std::string(ICON_PLAY) + "###play").c_str())) *play = s.slot;
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(s.origin == SlotOrigin::Missing ? tr("missing: nothing plays here") : tr("Play this slot in the view"));
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(motionSlotLabel(s.slot).c_str());
        if (ImGui::IsItemHovered()) uiTooltipText(motionSlotEvidence(s.slot).c_str());
        ImGui::TableNextColumn();
        ImGui::TextColored(originColour(s), "%s", originText(s, b).c_str());
        ImGui::TableNextColumn();
        if (s.required) {
            ImGui::TextColored(s.origin == SlotOrigin::Missing ? themeError() : themeTextMuted(), "%s", tr("required"));
            if (ImGui::IsItemHovered()) uiTooltipText(tr("The game's battle code plays this slot on every fighter of this kind: with no motion it reads garbage."));
        }
        ImGui::PopID();
        if (grp != 0 && s.slot == motionSlotsOfScript(grp).back()) {
            ImGui::TreePop();
            groupOpen = false;
        }
    }
    ImGui::EndTable();
}

std::string slotCounts(const EffectiveModel &e) {
    return trf("%d motions: %d own, %d inherited, %d filled, %d missing", MV_SLOTS - e.count(SlotOrigin::Missing), e.count(SlotOrigin::Own), e.count(SlotOrigin::Inherited), e.count(SlotOrigin::Filled), e.count(SlotOrigin::Missing));
}

} // namespace

void modelInlineBeginFrame() {
    if (!V.drawn && V.view.scene.isLoaded()) {
        V.view.clear();
        V.mod.clear(); // the next time the form shows it, it loads again
        V.key.clear();
    }
    V.drawn = false;
}

void modelInlineView(const std::string &mod, const std::string &key, bool partner, const StageBrowser &b) {
    V.drawn = true;
    const std::string dir = recordModDir(mod);
    if (dir.empty() || key.empty()) return;
    const std::string stamp = digimonStamp(dir, key, partner);
    if (V.mod != mod || V.key != key) {
        V.message.clear();
        V.undoText.clear();
        V.source = -1;
    }
    if (V.mod != mod || V.key != key || V.stamp != stamp) loadInline(mod, key, partner, dir);
    const float em = ImGui::GetFontSize();
    EffectiveModel &e = V.eff;
    themePushCaption();
    if (!e.ok) {
        ImGui::TextColored(themeTextMuted(), "%s", e.why.empty() ? tr("No 3D model yet: this Digimon uses its base's model.") : e.why.c_str());
        themePopText();
        return;
    }
    if (e.byReference) {
        const std::string a = fighterTitle(b, "dw3:digimon/" + std::to_string(e.modelId)), m = fighterTitle(b, "dw3:digimon/" + std::to_string(e.motionsId));
        std::string text = e.modelId == e.motionsId ? trf("Model and motions of %s (by reference)", a.c_str()) : trf("Model of %s, motions of %s (by reference)", a.c_str(), m.c_str());
        if (e.fill >= 0) text += trf(", the empty motions play: %s", motionSlotName(e.fill).c_str());
        ImGui::TextWrapped("%s", text.c_str());
    } else {
        ImGui::TextWrapped("%s", tr("Its own model/ folder, baked the way the game bakes it when it loads."));
    }
    ImGui::TextColored(themeTextMuted(), "%s", slotCounts(e).c_str());
    themePopText();
    if (ImGui::SmallButton((std::string(ICON_BOX "  ") + tr("Open in the 3D panel") + "###open3dpanel").c_str())) modelEditorOpen(mod, key, 0);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Opens the docked 3D model panel on this Digimon: a bigger view, the slots, its techniques and, for a model of its own, the model.json form."));
    // play by role
    struct Role { int slot; const char *label; };
    const Role roles[] = {{0, tr("Idle")}, {1, tr("Weak idle")}, {3, tr("Hit")}, {2, tr("Dodge")}, {10, tr("KO")}, {12, tr("Entry / victory")}};
    for (const Role &r : roles) {
        const bool have = e.slots[static_cast<size_t>(r.slot)].origin != SlotOrigin::Missing;
        ImGui::BeginDisabled(!have);
        if (ImGui::SmallButton((std::string(r.label) + "###role" + std::to_string(r.slot)).c_str())) {
            V.slot = r.slot;
            V.seq.clear();
            V.acc = 0;
            V.playing = true;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText((motionSlotLabel(r.slot) + "\n" + (have ? originText(e.slots[static_cast<size_t>(r.slot)], b) : std::string(tr("missing: nothing plays here")))).c_str());
        ImGui::SameLine();
    }
    ImGui::NewLine();
    std::vector<int> haveSlots;
    for (const SlotStatus &st : e.slots)
        if (st.origin != SlotOrigin::Missing) haveSlots.push_back(st.slot);
    motionPicker("##inlslot", em * 22, haveSlots, V.slot, V.seq, V.acc, V.playing, [&](int sl) { return "  [" + originText(e.slots[static_cast<size_t>(sl)], b) + "]"; });
    ImGui::SameLine();
    if (ImGui::SmallButton((V.playing ? std::string(tr("Pause")) : std::string(ICON_PLAY "  ") + tr("Play")).c_str())) V.playing = !V.playing;
    ImGui::SameLine();
    if (ImGui::SmallButton(trId("Reset view"))) V.cam = SceneCamera();
    ImGui::SameLine();
    ImGui::Checkbox(tr("Both sides"), &V.both);
    ImGui::SameLine();
    ImGui::Checkbox(tr("Battle camera"), &V.battle);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Draws the model the way the game's battle camera shows this fighter: its camera, the place the game stands it and the console's perspective on a 320 x 240 screen. Untick it for the free orbit."));
    if (V.battle) resolveBattle(V.bs, modelCameraFighter(dir, key), dir, key);
    if (V.playing && V.slot >= 0) V.acc += static_cast<double>(ImGui::GetIO().DeltaTime) * 60.0;
    if (V.view.scene.isLoaded() && V.slot >= 0) {
        std::vector<int> frames;
        int lf = -1;
        const int n = V.view.scene.ticks(V.slot, frames, lf);
        if (!V.seq.empty()) advanceSequence(V.seq, V.slot, V.acc, n);
        else if (n > 0 && lf < 0 && V.acc > n + 30) V.acc = 0; // a motion that ends: show it again
    }
    const float w = ImGui::GetContentRegionAvail().x;
    ScenePose pose;
    poseAt(V.view, V.slot, V.acc, pose);
    drawCanvas("##inlcanvas", V.view, ImVec2(w, em * 15), pose, V.slot < 0 ? tr("Rest pose") : motionSlotLabel(V.slot).c_str(), V.cam, V.both, V.battle ? &V.bs : nullptr);
    // W21e: the origin of each slot
    const int missing = e.missingRequired();
    const std::string head = missing > 0 ? trf("Slots (%d the game needs are missing)", missing) : std::string(tr("Slots"));
    if (missing > 0) ImGui::PushStyleColor(ImGuiCol_Text, themeError());
    const bool open = ImGui::TreeNodeEx((head + "###inlslots").c_str(), missing > 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    if (missing > 0) ImGui::PopStyleColor();
    if (open) {
        themePushCaption();
        drawSlotTable(e, b, nullptr, nullptr);
        themePopText();
        ImGui::TreePop();
    }
    if (missing > 0 && !e.byReference) {
        themePushCaption();
        ImGui::TextWrapped("%s", tr("Copy the slots the game needs from a motion this model already has. Slots that have a motion are never touched."));
        themePopText();
        std::string cs = V.source < 0 ? std::string(tr("the role's own (the hit, the first attack or the idle)")) : motionSlotLabel(V.source);
        ImGui::SetNextItemWidth(em * 22);
        if (ImGui::BeginCombo("##inlsrc", cs.c_str())) {
            if (ImGui::Selectable(tr("the role's own (the hit, the first attack or the idle)"), V.source < 0)) V.source = -1;
            for (int s : e.ownSlots)
                if (ImGui::Selectable((motionSlotLabel(s) + "##src" + std::to_string(s)).c_str(), V.source == s)) V.source = s;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button((std::string(ICON_PLUS "  ") + tr("Inherit the common ones") + "###inlinherit").c_str())) {
            std::vector<int> added;
            std::string before, why;
            V.messageOk = modelInheritCommon(mod, dir, key, partner, V.source, added, before, why);
            if (V.messageOk) {
                V.undoFile = dir + "/digimon/" + key + "/model/model.json";
                V.undoText = before;
                V.message = trf("Copied %d slots into model.json", static_cast<int>(added.size()));
                loadInline(mod, key, partner, dir);
            } else {
                V.message = why;
            }
        }
        if (ImGui::IsItemHovered()) uiTooltipText(tr("Writes the missing required slots into this model's model.json as copies of another slot (the \"motions\" entry \"<slot>\": <slot to copy>) and bakes it again. Undo puts the file back."));
    }
    if (!V.undoText.empty() && V.mod == mod && V.key == key) {
        if (ImGui::SmallButton((std::string(ICON_UNDO_2 "  ") + tr("Undo") + "###inlundo").c_str())) {
            std::string why;
            V.messageOk = recordWriteWholeFile(V.undoFile, V.undoText, why);
            V.message = V.messageOk ? std::string(tr("Put model.json back as it was")) : why;
            V.undoText.clear();
            loadInline(mod, key, partner, dir);
        }
        ImGui::SameLine();
    }
    if (!V.message.empty()) ImGui::TextColored(V.messageOk ? themeOk() : themeError(), "%s", V.message.c_str());
}

// ---- W21g: the docked 3D model panel ----

namespace {

// The Digimon the panel is on ("" for an original's read-only view): its folder name in S.mod.
std::string panelDigimon() { return S.owner.empty() ? S.key : S.owner; }

// Loads the effective model and the techniques once per request or bake; a model by reference shows the combined result (model of A, motions of B, fill).
void loadPanelData(const StageBrowser &b) {
    S.dataValid = true;
    S.eff = EffectiveModel();
    S.techs = TechReport();
    const std::string key = panelDigimon(), dir = recordModDir(S.mod);
    if (key.empty() || dir.empty()) return;
    modelTechniques(S.mod, key, b.content, S.techs);
    modelEffective(S.mod, dir, key, S.techs.partner, S.eff);
    if (S.owner.empty() || !S.eff.ok) return;
    const int keep = S.slot;
    loadViewer(S.orig, S.eff.blob);
    S.slot = keep;
    S.seq.clear();
}

std::string viaText(const std::string &via) {
    if (via == "effects donor") return tr("effects donor");
    if (via == "template") return tr("template");
    if (via == "model") return tr("model");
    if (via == "model.json effects") return tr("effects of its model.json");
    if (via == "model.json template") return tr("template of its model.json");
    return tr("its base");
}

void drawSlotsTab(const StageBrowser &b) {
    const EffectiveModel &e = S.eff;
    themePushCaption();
    if (e.byReference) ImGui::TextWrapped("%s", tr("By reference: nothing of the disc is copied; the game builds this model from your own disc (the donors in the Digimon's form)."));
    else ImGui::TextWrapped("%s", tr("Its own model/ folder, baked the way the game bakes it when it loads."));
    ImGui::TextColored(themeTextMuted(), "%s", slotCounts(e).c_str());
    themePopText();
    int play = -1;
    std::vector<int> playSeq;
    themePushCaption();
    drawSlotTable(e, b, &play, &playSeq);
    themePopText();
    if (!playSeq.empty()) {
        S.slot = playSeq[0];
        S.seq = playSeq;
        S.acc = 0;
        S.playing = true;
    } else if (play >= 0) {
        S.slot = play;
        S.seq.clear();
        S.acc = 0;
        S.playing = true;
    }
}

// "Play in the game" (W21i): the game's battle test plays this technique's script on this Digimon, with the mods as they are on disk. Off, with the reason, while
// the script is not playable, while the last game is still open, or without a disc.
void playInGameButton(const StageBrowser &, const TechRow &r) {
    TechPlay play;
    std::string why;
    char bin[1024] = "";
    const bool disc = dpToolDisc(studioDiscArg(), bin, sizeof bin) != 0;
    const bool running = processRunning(S.game);
    if (!running) S.game = 0;
    const bool ok = techPlayCommand(S.mod, panelDigimon(), r, currentExecutable(), disc ? bin : "", play, why);
    if (ok && running) why = tr("The game from the last preview is still open: close it to play another.");
    ImGui::BeginDisabled(!ok || running);
    if (ImGui::Button((std::string(tr("Play in the game")) + "###play").c_str())) {
        std::string err;
        if (!launchProcess(play.args, play.env, false, nullptr, err, &S.game)) {
            S.message = trf("The game could not be started: %s", err.c_str());
            S.messageOk = false;
        } else {
            S.message = tr("Starting the game... the technique plays on a loop; close its window (or press Esc) to end it.");
            S.messageOk = true;
            std::printf("studio: preview: %s\n", commandLineText(play.args).c_str());
        }
    }
    ImGui::EndDisabled();
    if ((!ok || running) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(why.c_str());
    else if (ok && ImGui::IsItemHovered()) uiTooltipText(tr("Starts the game in its battle test and plays this technique's script on this Digimon, with the model, motions, effects and sound the game would use. It plays again and again; Esc or the window's close button ends it."));
}

void drawTechniquesTab(const StageBrowser &b) {
    const TechReport &t = S.techs;
    const EffectiveModel &e = S.eff;
    themePushCaption();
    ImGui::TextWrapped("%s", trf("Animations come from the effects archive of %s (%s). A technique's script picks motion slots of the model; click a slot to play it.", fighterTitle(b, "dw3:digimon/" + std::to_string(t.effectsFighter)).c_str(), viaText(t.effectsVia).c_str()).c_str());
    if (t.rows.empty()) ImGui::TextColored(themeTextMuted(), "%s", tr("This Digimon has no techniques."));
    int played = -1;
    std::vector<int> playedSeq;
    int totalMissing = 0;
    int id = 0;
    for (const TechRow &r : t.rows) { // one block each: the panel is narrow, a table would cut the slots
        ImGui::PushID(id++);
        ImGui::Separator();
        ImGui::TextUnformatted(r.title.empty() ? r.ref.c_str() : r.title.c_str());
        if (ImGui::IsItemHovered()) uiTooltipText((r.ref + "\n" + r.label).c_str());
        const std::vector<int> missing = techMissingSlots(r, e, false);
        const std::vector<int> swapMissing = techMissingSlots(r, e, true);
        ImGui::SameLine();
        if (r.slots.empty()) {
            ImGui::TextColored(themeTextMuted(), "-");
        } else if (!missing.empty()) {
            totalMissing += static_cast<int>(missing.size());
            ImGui::TextColored(themeError(), "%s", trf("%d slots missing", static_cast<int>(missing.size())).c_str());
            if (ImGui::IsItemHovered()) uiTooltipText(tr("Fill them (\"fill\" in model.json or the Digimon's model), take the motions of another fighter as donor, or give this model its own motion for each of these slots."));
        } else if (swapMissing.size() > missing.size()) {
            ImGui::TextColored(themeWarn(), "%s", tr("ok, swap lacks"));
            if (ImGui::IsItemHovered()) uiTooltipText(tr("The technique's own slots are there, but the scripts a partner may switch to (6 or 8) ask for slots this model lacks."));
        } else {
            ImGui::TextColored(themeOk(), "%s", tr("has them"));
        }
        if (r.script < 0) {
            ImGui::TextColored(themeWarn(), "%s", tr("technique not found"));
            if (ImGui::IsItemHovered()) uiTooltipText(tr("This skill names a technique the Studio cannot open (an empty slot, or a mod technique that is missing or has an error), so it has no script to show."));
        } else {
            ImGui::Text("%s", (r.slots.empty() ? trf("Script %d", r.script) : motionGroupName(r.script)).c_str());
            const std::string whose = r.overridden ? trf("slot %d of %s (\"scripts\")", r.overSlot, fighterTitle(b, "dw3:digimon/" + std::to_string(r.overFrom)).c_str()) : fighterTitle(b, "dw3:digimon/" + std::to_string(r.effectsFighter));
            ImGui::SameLine();
            ImGui::TextColored(r.effectsHas == 0 ? themeError() : themeTextMuted(), "%s", whose.c_str());
            if (r.effectsHas == 0 && ImGui::IsItemHovered()) uiTooltipText(tr("That effects archive has no script in this slot: the loader refuses this technique. Pick another effects donor or take the script from another fighter (\"scripts\")."));
        }
        playInGameButton(b, r);
        if (r.slots.empty() && r.script >= 0) {
            ImGui::TextColored(themeTextMuted(), "%s", tr("not measured"));
            if (ImGui::IsItemHovered()) uiTooltipText(tr("No motion slot of the original fighters was seen asked for by this script."));
        }
        std::vector<int> haveSteps;
        for (int slot : r.slots)
            if (e.slots[static_cast<size_t>(slot)].origin != SlotOrigin::Missing) haveSteps.push_back(slot);
        if (!r.slots.empty()) {
            ImGui::BeginDisabled(haveSteps.empty());
            if (ImGui::SmallButton((std::string(ICON_PLAY "  ") + tr("Play the whole technique") + "###seq").c_str())) playedSeq = haveSteps;
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Plays every step of the technique in order, like the battle. The steps are real motion slots of the model: click one to play it alone."));
            ImGui::SameLine();
        }
        for (size_t k = 0; k < r.slots.size(); k++) {
            const int slot = r.slots[k];
            const SlotStatus &ss = e.slots[static_cast<size_t>(slot)];
            const bool have = ss.origin != SlotOrigin::Missing;
            if (!have) ImGui::PushStyleColor(ImGuiCol_Text, themeError());
            if (ImGui::SmallButton((trf("Step %d", static_cast<int>(k) + 1) + "###s" + std::to_string(slot)).c_str()) && have) played = slot;
            if (!have) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) uiTooltipText((motionSlotLabel(slot) + "\n" + (have ? originText(ss, b) : std::string(tr("missing: nothing plays here")))).c_str());
            if (k + 1 < r.slots.size()) ImGui::SameLine();
        }
        if (!r.swapSlots.empty()) {
            std::string list;
            for (int sc : r.swapScripts) list += (list.empty() ? "" : ", ") + std::to_string(sc);
            ImGui::TextColored(themeTextMuted(), "%s", trf("a partner may switch to script %s", list.c_str()).c_str());
            if (ImGui::IsItemHovered()) uiTooltipText(tr("techs.c choosePartnerScript: script 5 becomes 8 with the triple hit, and 6 with an action effect or a weapon of the enemy's family; script 6 becomes 8 with the triple hit. Those scripts play their own slots (20 to 25, 32 to 37)."));
        }
        ImGui::PopID();
    }
    if (!S.message.empty()) ImGui::TextColored(S.messageOk ? themeTextMuted() : themeError(), "%s", S.message.c_str());
    if (totalMissing > 0) ImGui::TextColored(themeError(), "%s", tr("A technique whose slots are missing plays nothing (or garbage) on this model. Hover the red status for what to do."));
    themePopText();
    if (!playedSeq.empty()) {
        S.slot = playedSeq[0];
        S.seq = playedSeq;
        S.acc = 0;
        S.playing = true;
    } else if (played >= 0) {
        S.slot = played;
        S.seq.clear();
        S.acc = 0;
        S.playing = true;
    }
}

} // namespace

void drawModelEditor(const StageBrowser &b) {
    if (S.want) takeRequest();
    if (!panelOpen(PANEL_MODEL3D)) {
        if (S.open) {
            S.open = false;
            S.mine.clear();
            S.orig.clear();
            S.child.cancel();
            S.doc.close();
        }
        return;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 36, em * 40), ImGuiCond_FirstUseEver);
    if (S.focus > 0) {
        ImGui::SetWindowFocus(winId(kModelWindow));
        S.focus--;
    }
    if (!ImGui::Begin(trId(kModelWindow), &panelOpen(PANEL_MODEL3D))) {
        ImGui::End();
        return;
    }
    if (!S.open) {
        ImGui::TextDisabled("%s", tr("Pick a Digimon's \"3D model\" or \"View model\" in its form to see it here."));
        ImGui::End();
        return;
    }
    if (S.presetSlot > -2) {
        S.slot = S.presetSlot;
        S.seq.clear();
        S.playing = false;
        std::vector<int> frames;
        int lf = -1;
        const int n = (S.mine.scene.isLoaded() ? S.mine : S.orig).scene.ticks(S.slot, frames, lf);
        S.acc = n > 1 ? n / 2 : 0;
        S.presetSlot = -2;
    }
    if (S.stamp != S.doc.bakes() && S.doc.isOpen()) refreshViewers();
    if (S.creating) {
        drawCreate(b);
        ImGui::End();
        return;
    }
    if (!S.dataValid) loadPanelData(b);
    themePushCaption();
    ImGui::TextUnformatted(panelDigimon().empty() ? trf("fighter %d", S.originalId).c_str() : panelDigimon().c_str());
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", S.owner.empty() && S.key.empty() ? tr("An original of the game: read-only.") : S.mod.c_str());
    themePopText();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    drawViewer(ImVec2(avail.x, std::max(avail.y * 0.42f, em * 12)));
    if (ImGui::BeginTabBar("##model3dtabs")) {
        const bool digimon = !panelDigimon().empty();
        auto flag = [&](int t) { return S.tab == t ? ImGuiTabItemFlags_SetSelected : 0; };
        if (digimon && S.eff.ok && ImGui::BeginTabItem((std::string(tr("Slots")) + "###tabslots").c_str(), nullptr, flag(0))) {
            ImGui::BeginChild("##tabslotsbody", ImVec2(0, 0));
            drawSlotsTab(b);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (digimon && S.eff.ok && S.techs.ok && ImGui::BeginTabItem((std::string(tr("Techniques")) + "###tabtechs").c_str(), nullptr, flag(1))) {
            ImGui::BeginChild("##tabtechsbody", ImVec2(0, 0));
            drawTechniquesTab(b);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (S.doc.isOpen() && ImGui::BeginTabItem((std::string(tr("Model")) + "###tabmodel").c_str(), nullptr, flag(2))) {
            ImGui::BeginChild("##tabmodelbody", ImVec2(0, 0));
            drawForm(b);
            drawBakeLines(S.doc);
            drawPythonHelper(S.doc);
            ImGui::Separator();
            ImGui::BeginDisabled(!S.doc.changed() || !S.doc.problems().empty());
            if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save") + "###modsave").c_str())) {
                std::string why;
                S.messageOk = S.doc.save(why);
                S.message = S.messageOk ? trf("Saved %s", S.doc.file().c_str()) : why;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!S.doc.changed());
            if (ImGui::Button((std::string(ICON_UNDO_2 "  ") + tr("Revert") + "###modrev").c_str())) {
                S.doc.cur = S.doc.base();
                S.doc.markSaved();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button(trId("Bake again"))) S.doc.bake();
            ImGui::SameLine();
            if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + tr("Open the folder") + "###modfolder").c_str())) {
                std::string err;
                openInFileManager(S.doc.folder(), err);
            }
            if (!S.message.empty()) ImGui::TextColored(S.messageOk ? themeOk() : themeError(), "%s", S.message.c_str());
            if (S.scrollEnd) ImGui::SetScrollY(ImGui::GetScrollMaxY());
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    S.tab = -1;
    ImGui::End();
}
