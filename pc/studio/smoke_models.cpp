// The headless proof of the 3D model editor; see smoke_models.h.
#include "smoke_models.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include "content_index.h"
#include "i18n.h"
#include "model_doc.h"
#include "model_scene.h"
#include "model_techs.h"
#include "model_ui.h"
#include "process_launch.h"
#include "panels.h"
#include "records_model.h"

extern "C" {
#include "../core/json.h"
#include "../core/png_write.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

std::string slurp(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool anyLine(const ModelDoc &d, const std::string &part) {
    for (const ModelLine &l : d.lines())
        if (contains(l.text, part)) return true;
    return false;
}

struct EnglishScope {
    StudioLang before = i18nLanguage();
    EnglishScope() { i18nSetLanguage(StudioLang::English); }
    ~EnglishScope() { i18nSetLanguage(before); }
};

// The triangles a scene shows at its rest pose from the front: how many the game keeps, and how many of those have a normal that looks at the viewer.
struct Seen {
    int total = 0, kept = 0, looking = 0;
    float top = 1e9f, bottom = -1e9f;
};

Seen seeScene(const ModelScene &sc, const SceneCamera &cam) {
    std::vector<SceneTri> tris;
    sc.triangles(sc.restFrame(), cam, 1.0f, true, tris);
    Seen s;
    s.total = static_cast<int>(tris.size());
    for (const SceneTri &t : tris) {
        for (int k = 0; k < 3; k++) {
            s.top = std::min(s.top, t.y[k]);
            s.bottom = std::max(s.bottom, t.y[k]);
        }
        if (!t.facing) continue;
        s.kept++;
        if (t.nz < 0) s.looking++;
    }
    return s;
}

} // namespace

bool runModelsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const EnglishScope english;
    rescan();
    const ContentIndex &ix = b.content;
    if (!ix.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "model-fixture";
    const std::string dir = recordModDir(mod);
    if (dir.empty()) return fail(err, "the scratch user folder has no model-fixture mod (copy pc/test_fixtures/studio_models/model-fixture into its mods/)");

    // 0. W35e: the steps are grouped into whole techniques and named with real examples from the technique data
    {
        const std::vector<std::string> ex = recordTechNamesOfScripts({9, 13}, 2);
        if (!ex.empty() && motionSlotName(38).find(ex[0]) == std::string::npos) return fail(err, "slot 38 (scripts 9 and 13) should name a real technique (\"" + ex[0] + "\"), got \"" + motionSlotName(38) + "\"");
        const std::vector<std::string> dna = recordTechNamesOfScripts({12}, 1);
        if (motionSlotName(56).find("DNA") == std::string::npos) return fail(err, "slot 56 (script 12) is the DNA technique, got \"" + motionSlotName(56) + "\"");
        if (dna.empty() && motionSlotsOfScript(12).empty()) return fail(err, "script 12 has slots 56 to 58");
        const std::vector<MotionGroup> groups = motionGroups();
        if (groups.size() != 8 || groups[0].script != 5 || groups[0].slots != std::vector<int>{14, 15, 16, 17, 18, 19} || groups[4].script != 9 || groups[4].slots != std::vector<int>{38, 39}) return fail(err, "the groups are scripts 5..12 with their slots");
        for (const MotionGroup &g : groups) {
            // the play button of a group plays its slots in order: each step is followed by the next, the last one starts the sequence again
            int cur = g.slots[0];
            for (size_t k = 1; k < g.slots.size(); k++) {
                cur = motionSequenceNext(g.slots, cur);
                if (cur != g.slots[k]) return fail(err, "group " + std::to_string(g.script) + ": step " + std::to_string(k + 1) + " is not played after step " + std::to_string(k));
            }
            if (motionSequenceNext(g.slots, g.slots.back()) != g.slots[0]) return fail(err, "the last step must start the sequence again");
            for (int sl : g.slots)
                if (motionGroupOfSlot(sl) != g.script) return fail(err, "slot " + std::to_string(sl) + " is not a step of its group");
        }
        if (motionGroupOfSlot(0) != 0 || motionGroupOfSlot(10) != 0 || motionSequenceNext({}, 3) != -1) return fail(err, "the idle, the KO and the entries are single slots");
        std::printf("models: %zu whole techniques; slot 38 reads \"%s\"\n", groups.size(), motionSlotName(38).c_str());
    }
    // 1. the browser: a "3D models" group for the originals' exported models and for the mod's
    const size_t nOrig = contentGroup(ix, "", ContentType::Model).size();
    const size_t nMine = contentGroup(ix, mod, ContentType::Model).size();
    if (nOrig < 200) return fail(err, "the original game lists " + std::to_string(nOrig) + " models (the data folder has d<nnn>/model/ for each fighter)");
    if (nMine != 2) return fail(err, "model-fixture lists " + std::to_string(nMine) + " models, expected boxbot and boxpal");
    if (!contentNewReason(ContentType::Model).empty()) return fail(err, "New model is off: " + contentNewReason(ContentType::Model));
    const ContentEntry *kot = contentAt(ix, ContentType::Model, "", "dw3:model/383");
    if (kot == nullptr || kot->title != "Kotemon") return fail(err, "the original model 383 is not listed as Kotemon");
    std::printf("models: %zu original models, %zu in %s, New model on\n", nOrig, nMine, mod.c_str());

    // 2. the form reads the partner's model.json: donors, motion map (names, copies, an object entry) and fill
    ModelDoc d;
    std::string why;
    if (!d.open(mod, dir, "boxpal", why)) return fail(err, "boxpal does not open: " + why);
    if (d.cur.templateRef != "dw3:digimon/383" || d.cur.effectsRef != "dw3:digimon/383") return fail(err, "the donors were read as " + d.cur.templateRef + " and " + d.cur.effectsRef);
    if (d.cur.slots.size() != 17) return fail(err, "boxpal has 17 slots, the form reads " + std::to_string(d.cur.slots.size()));
    const ModelSlot *s5 = nullptr, *s10 = nullptr;
    for (const ModelSlot &s : d.cur.slots) {
        if (s.slot == 5) s5 = &s;
        if (s.slot == 10) s10 = &s;
    }
    if (s5 == nullptr || s5->kind != 1 || s5->copy != 4) return fail(err, "slot 5 should copy slot 4");
    if (s10 == nullptr || s10->kind != 2 || s10->anim != "ko") return fail(err, "slot 10 should be an object entry on \"ko\"");
    if (!d.cur.hasFill || d.cur.fill.anim != "attack") return fail(err, "the fill should be \"attack\"");
    if (d.animations().size() < 8) return fail(err, "the glTF's animation names were not read (" + std::to_string(d.animations().size()) + ")");
    if (!d.bakeOk()) return fail(err, "the baker rejected the fixture partner");
    std::printf("models: boxpal form: 17 slots, copy 5->4, object 10 = ko, fill attack, %zu animations, baker took it (%zu lines)\n", d.animations().size(), d.lines().size());

    // 2b. W35c: the person's own texture and glTF go into the folder, checked first
    {
        namespace fs = std::filesystem;
        const std::string folder = dir + "/digimon/boxpal/model", work = dir + "/_w35c";
        std::error_code ec;
        fs::create_directories(work, ec);
        if (!modelCreate(dir, "tex-kot", 383, why)) return fail(err, "the proof's model by reference was not made: " + why);
        std::string written, why2;
        if (modelTextureName(folder, "partner.gltf") != "partner.png") return fail(err, "the texture's name is not the one the glTF reads: " + modelTextureName(folder, "partner.gltf"));
        if (modelTextureName(dir + "/digimon/tex-kot/model", "model.gltf") != "model.png") return fail(err, "a folder with no glTF of its own should write model.png");
        fs::copy_file(folder + "/partner.png", work + "/skin.png", fs::copy_options::overwrite_existing, ec);
        if (!modelReplaceTexture(folder, "partner.gltf", work + "/skin.png", "", written, why2) || written != "partner.png") return fail(err, "replacing the texture failed: " + why2);
        { std::ofstream(work + "/notpng.png") << "this is not a picture"; }
        if (modelReplaceTexture(folder, "partner.gltf", work + "/notpng.png", "", written, why2) || why2.empty()) return fail(err, "a file that is not a PNG was accepted as a texture");
        // a model that starts from an original keeps its size: a 16x16 picture is refused beside Kotemon's model.png
        std::vector<uint8_t> px(16 * 16 * 3, 90);
        uint8_t *png = nullptr;
        size_t pn = 0;
        if (pngWriteRgb(px.data(), 16, 16, &png, &pn) != 0) return fail(err, "the proof cannot make a 16x16 picture");
        { std::ofstream o(work + "/small.png", std::ios::binary); o.write(reinterpret_cast<const char *>(png), static_cast<std::streamsize>(pn)); }
        free(png);
        const std::string kotFolder = ModelDoc::originalFolder(383);
        if (kotFolder.empty() || fs::exists(kotFolder + "/model.png", ec) == false) return fail(err, "the exported Kotemon has no model.png to compare with");
        if (modelReplaceTexture(dir + "/digimon/tex-kot/model", "model.gltf", work + "/small.png", kotFolder, written, why2) || !contains(why2, "16x16")) return fail(err, "a texture of another size than the original's was accepted: " + why2);
        if (fs::exists(dir + "/digimon/tex-kot/model/model.png", ec)) return fail(err, "a refused texture was written");
        fs::copy_file(kotFolder + "/model.png", work + "/kot.png", fs::copy_options::overwrite_existing, ec);
        if (!modelReplaceTexture(dir + "/digimon/tex-kot/model", "model.gltf", work + "/kot.png", kotFolder, written, why2) || written != "model.png" || !fs::exists(dir + "/digimon/tex-kot/model/model.png", ec))
            return fail(err, "a texture of the original's size was refused: " + why2);
        fs::remove(dir + "/digimon/tex-kot/model/model.png", ec);
        // bringing a glTF: its .bin and PNG come with it; a missing or absolute file is refused and nothing is written
        const std::string bringTo = work + "/bring";
        { std::ofstream o(work + "/lost.gltf"); o << "{\"asset\":{\"version\":\"2.0\"},\"meshes\":[{}],\"buffers\":[{\"uri\":\"nothere.bin\"}]}"; }
        if (modelBringGltf(bringTo, "model.gltf", work + "/lost.gltf", why2) || !contains(why2, "nothere.bin") || fs::exists(bringTo + "/model.gltf", ec)) return fail(err, "a glTF whose .bin is missing was copied: " + why2);
        { std::ofstream o(work + "/abs.gltf"); o << "{\"asset\":{\"version\":\"2.0\"},\"meshes\":[{}],\"images\":[{\"uri\":\"/etc/passwd\"}]}"; }
        if (modelBringGltf(bringTo, "model.gltf", work + "/abs.gltf", why2)) return fail(err, "a glTF that names an absolute path was copied");
        { std::ofstream o(work + "/nomesh.gltf"); o << "{\"asset\":{\"version\":\"2.0\"}}"; }
        if (modelBringGltf(bringTo, "model.gltf", work + "/nomesh.gltf", why2) || !contains(why2, "no mesh")) return fail(err, "a glTF with no mesh was copied");
        if (!modelBringGltf(bringTo, "model.gltf", folder + "/partner.gltf", why2) && why2.empty()) return fail(err, "bringing a glTF failed with no reason");
        if (!fs::exists(bringTo + "/model.gltf", ec) || !fs::exists(bringTo + "/partner.png", ec)) return fail(err, "the glTF and the PNG it names did not arrive: " + why2);
        fs::remove_all(work, ec);
        fs::remove_all(dir + "/digimon/tex-kot", ec);
        std::printf("models: own texture written under the name the glTF reads, refused when not a PNG or of another size than the original's; a glTF comes with its PNG, refused when a file is missing, absolute, or it has no mesh\n");
    }

    // 3. the 3D view of the baked result: posed, drawn into triangles, the game's own culling keeps polygons that look at the viewer, the height is the model.json's
    ModelScene sc;
    if (!sc.load(d.blob(), why)) return fail(err, "the viewer cannot read the baked model: " + why);
    SceneCamera front;
    front.pitch = 0.f; // straight on: at a slant the polygons that graze the view legitimately disagree with their normals
    const Seen all = seeScene(sc, front);
    if (all.kept < all.total / 4 || all.kept > all.total * 3 / 4 + 4) return fail(err, "the single-sided culling keeps " + std::to_string(all.kept) + " of " + std::to_string(all.total) + " polygons (about half expected)");
    if (all.looking * 100 < all.kept * 90) return fail(err, "only " + std::to_string(all.looking) + " of the " + std::to_string(all.kept) + " polygons the game keeps have a normal that looks at the viewer");
    if (std::abs((all.bottom - all.top) - 1800.f) > 180.f) return fail(err, "the model is " + std::to_string(all.bottom - all.top) + " units tall, fitHeight says 1800");
    if (sc.texture().empty()) return fail(err, "the baked model has no texture to draw");
    int opaque = 0;
    for (size_t i = 3; i < sc.texture().size(); i += 4) opaque += sc.texture()[i] == 255;
    if (opaque < 500) return fail(err, "the texture is nearly empty (" + std::to_string(opaque) + " pixels)");
    std::vector<int> frames;
    int loopFrom = -1;
    const int idle = sc.ticks(0, frames, loopFrom);
    if (idle < 2 || loopFrom < 0) return fail(err, "slot 0 should loop over several keyframes");
    const int ko = sc.ticks(10, frames, loopFrom);
    if (ko < 2 || loopFrom >= 0) return fail(err, "slot 10 (ko, hold) should play and stop");
    SceneCamera turned = front;
    turned.yaw += 3.14159265f; // a half turn: the back, another picture
    std::vector<SceneTri> a, c;
    sc.triangles(sc.restFrame(), front, 1.f, false, a);
    sc.triangles(sc.restFrame(), turned, 1.f, false, c);
    bool differs = a.size() != c.size();
    for (size_t i = 0; !differs && i < a.size(); i++) differs = std::abs(a[i].x[0] - c[i].x[0]) > 0.5f;
    if (!differs) return fail(err, "turning the camera half a turn changed nothing");
    // a motion changes the pose
    sc.triangles(sc.restFrame(), front, 1.f, false, a);
    std::vector<int> f10;
    sc.ticks(10, f10, loopFrom);
    sc.triangles(f10.back(), front, 1.f, false, c);
    differs = false;
    for (size_t i = 0; !differs && i < std::min(a.size(), c.size()); i++) differs = std::abs(a[i].x[0] - c[i].x[0]) + std::abs(a[i].y[0] - c[i].y[0]) > 0.5f;
    if (!differs) return fail(err, "slot 10's last keyframe looks like the rest pose");
    std::printf("models: viewer: %d polygons, %d kept by the game's culling (%d look at the viewer), %.0f units tall, texture %d px, idle %d ticks (loops), ko %d ticks (stops)\n", all.total, all.kept, all.looking, all.bottom - all.top, opaque, idle, ko);

    // 3b. W21h: the game's battle camera. Betamon's (an enemy) own view, measured from the disc: camera 0 of FighterInfoEnemy, the fighter stood at 0x1400 + distance (384)
    // with no turn. The model sits in the middle of the 320 x 240 screen, upright, smaller than the screen and with perspective (its far side is smaller than its near side).
    {
        SceneBattleView bv;
        bv.partner = false;
        bv.distance = 384;
        bv.height = 0;
        MvCamRow row = {{-1216, 1024, -1408}, {128, 1152, -5696}, 280};
        modelViewFromRow(&row, &bv.view);
        SceneCamera game;
        game.battle = &bv;
        std::vector<SceneTri> g;
        sc.triangles(sc.restFrame(), game, 1.f, true, g);
        if (g.empty()) return fail(err, "the battle camera shows no polygon of the model");
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (const SceneTri &t : g)
            for (int k = 0; k < 3; k++) {
                x0 = std::min(x0, t.x[k]);
                x1 = std::max(x1, t.x[k]);
                y0 = std::min(y0, t.y[k]);
                y1 = std::max(y1, t.y[k]);
            }
        if (x0 < -kBattleScreenW / 2 || x1 > kBattleScreenW / 2 || y0 < -kBattleScreenH / 2 || y1 > kBattleScreenH / 2) return fail(err, "the battle camera puts the model outside the 320 x 240 screen");
        if (y1 - y0 < 20.f || y1 - y0 > kBattleScreenH * 0.9f) return fail(err, "the battle camera shows the model " + std::to_string(y1 - y0) + " pixels tall");
        // the same model seen again: the pose animates inside the same projection (a motion's tick poses, blend included)
        std::vector<MvTick> ticks;
        int lf = -1;
        const int n = sc.ticks(0, ticks, lf);
        ScenePose pose;
        if (n < 2) return fail(err, "slot 0 has no ticks");
        sc.poseTick(ticks, n / 2, pose);
        std::vector<SceneTri> g2;
        sc.triangles(pose, game, 1.f, true, g2);
        if (g2.empty()) return fail(err, "a tick's pose shows no polygon through the battle camera");
        std::printf("models: battle camera: %zu polygons, the model fills x %.0f..%.0f, y %.0f..%.0f of the 320 x 240 screen\n", g.size(), x0, x1, y0, y1);
        ModelCameras cams;
        std::string cwhy;
        if (modelCamerasOf(4, cams, cwhy)) {
            // the export of the disc's fighters file: Betamon (4) is an enemy with 3 cameras, the one above first
            if (cams.partner || cams.rows.size() != 3 || cams.distance != 384 || cams.rows[0].pos[0] != -1216 || cams.rows[0].ref[2] != -5696 || cams.rows[0].proj != 280)
                return fail(err, "the exported cameras of Betamon are not the ones measured from the disc");
            std::printf("models: cameras.json of Betamon read: enemy, %zu cameras, distance %d\n", cams.rows.size(), cams.distance);
        } else {
            std::printf("models: cameras.json of Betamon not in the data folder (%s): skipped\n", cwhy.c_str());
        }
    }

    // 4. Save keeps every member the form does not edit, an object entry keeps its settings, and the baker's lines come back
    const std::string before = slurp(d.file());
    d.cur.templateRef = "dw3:digimon/4";
    for (ModelSlot &s : d.cur.slots)
        if (s.slot == 12) s.anim = "idle";
    ModelSlot extra;
    extra.slot = 40;
    extra.kind = 1;
    extra.copy = 12;
    d.cur.slots.push_back(extra);
    d.touch();
    if (!d.save(why)) return fail(err, "Save failed: " + why);
    const std::string after = slurp(d.file());
    ExtJson j0, j1;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(before.data()), before.size(), &j0) != 0 || extJsonParse(reinterpret_cast<const uint8_t *>(after.data()), after.size(), &j1) != 0) return fail(err, "the saved model.json does not parse");
    for (const char *k : {"format", "name", "gltf", "fitHeight", "effects"}) {
        const ExtJson *x = extJsonGet(&j0, k), *y = extJsonGet(&j1, k);
        if (x == nullptr || y == nullptr || x->t != y->t || (x->t == 0 && x->num != y->num) || (x->t == 1 && std::string(x->str) != y->str)) return fail(err, std::string("Save changed or dropped the member \"") + k + "\" the form does not edit");
    }
    const ExtJson *mo = extJsonGet(&j1, "motions");
    const ExtJson *ko10 = mo != nullptr ? extJsonGet(mo, "10") : nullptr;
    const ExtJson *end = ko10 != nullptr && ko10->t == 2 ? extJsonGet(ko10, "end") : nullptr;
    if (end == nullptr || end->t != 1 || std::string(end->str) != "hold") return fail(err, "Save dropped the \"end\": \"hold\" of the object entry in slot 10");
    const ExtJson *tm = extJsonGet(&j1, "template");
    if (tm == nullptr || tm->t != 1 || std::string(tm->str) != "dw3:digimon/4") return fail(err, "the template was not saved");
    const ExtJson *m40 = mo != nullptr ? extJsonGet(mo, "40") : nullptr;
    if (m40 == nullptr || m40->t != 0 || m40->num != 12) return fail(err, "the copy in slot 40 was not saved as the number 12");
    extJsonFree(&j0);
    extJsonFree(&j1);
    ModelDoc again;
    if (!again.open(mod, dir, "boxpal", why) || again.cur.templateRef != "dw3:digimon/4" || again.cur.slots.size() != 18) return fail(err, "the saved model does not read back");
    if (!d.bakeOk() || d.lines().empty()) return fail(err, "after Save the baker should have taken the model and said something");
    std::printf("models: Save kept format/name/gltf/fitHeight/effects and the object entry, wrote the template and a copy; baker lines after Save: %zu\n", d.lines().size());

    // 5. a form the baker or the form refuses: a donor that is not an original fighter, a copy of an empty slot, a slot twice, an animation the glTF does not have
    ModelDoc bad;
    if (!bad.open(mod, dir, "boxpal", why)) return fail(err, "boxpal does not reopen");
    bad.cur.effectsRef = "dw3:item/3";
    bad.touch();
    if (bad.save(why) || !contains(why, "effects donor")) return fail(err, "an effects donor that is not a fighter was accepted: " + why);
    bad.cur.effectsRef = "dw3:digimon/383";
    bad.cur.slots.back().copy = 55;
    if (bad.save(why) || !contains(why, "copies slot 55")) return fail(err, "a copy of an empty slot was accepted: " + why);
    bad.cur.slots.back().copy = 12;
    bad.cur.slots.back().slot = 12;
    if (bad.save(why) || !contains(why, "mapped twice")) return fail(err, "a slot mapped twice was accepted: " + why);
    bad.cur.slots.back().slot = 40;
    for (ModelSlot &s : bad.cur.slots)
        if (s.slot == 12) s.anim = "no-such-animation";
    if (!bad.save(why)) return fail(err, "the form should write an animation name it cannot check: " + why);
    if (bad.bakeOk() || !anyLine(bad, "no-such-animation")) return fail(err, "the baker did not name the animation the glTF lacks");
    std::printf("models: refused: not a fighter, copy of an empty slot, slot twice; the baker's own line for a missing animation: %s\n", bad.lines().empty() ? "" : bad.lines().back().text.c_str());
    for (ModelSlot &s : bad.cur.slots)
        if (s.slot == 12) s.anim = "cheer";
    bad.touch();
    if (!bad.save(why) || !bad.bakeOk()) return fail(err, "putting the animation back should bake again: " + why);

    // 6. "New model": by reference, a bad key and a taken key refused; the original beside the mod's
    if (modelCreate(dir, "Bad Key", 383, why)) return fail(err, "a key with a space and capitals was accepted");
    if (modelCreate(dir, "boxbot", 383, why) || !contains(why, "already")) return fail(err, "a taken key was accepted: " + why);
    if (modelCreate(dir, "viewer-kot", 999, why)) return fail(err, "an original that is not exported was accepted");
    if (!modelCreate(dir, "viewer-kot", 383, why)) return fail(err, "New model failed: " + why);
    const std::string made = slurp(dir + "/digimon/viewer-kot/model/model.json");
    if (!contains(made, "\"from\": \"dw3:model/383\"") || contains(made, "gltf")) return fail(err, "the new model.json should only name its original: " + made);
    ModelDoc nm;
    if (!nm.open(mod, dir, "viewer-kot", why)) return fail(err, "the new model does not open: " + why);
    if (!nm.hasOriginal() || nm.original().slots.size() < 10 || nm.original().templateRef.empty()) return fail(err, "the original's values (Kotemon) are not beside the new model's");
    if (nm.animations().size() < 10) return fail(err, "a model without a glTF of its own should list the original's animation names");
    std::vector<uint8_t> blob;
    std::vector<ModelLine> lines;
    if (!modelBakeFolder(ModelDoc::originalFolder(383), blob, lines, why)) return fail(err, "the original's exported model does not bake: " + why);
    ModelScene kotScene;
    if (!kotScene.load(blob, why)) return fail(err, "the viewer cannot read the original Kotemon: " + why);
    const Seen ks = seeScene(kotScene, front);
    if (ks.kept == 0 || ks.looking * 100 < ks.kept * 90) return fail(err, "the original Kotemon's polygons do not face the camera (" + std::to_string(ks.looking) + " of " + std::to_string(ks.kept) + ")");
    if (nm.bakeOk()) {
        ModelScene byRef;
        if (!byRef.load(nm.blob(), why)) return fail(err, "the viewer cannot read the model by reference: " + why);
        const Seen rs = seeScene(byRef, front);
        if (rs.kept != ks.kept) return fail(err, "a model by reference should look like its original (" + std::to_string(rs.kept) + " polygons kept against " + std::to_string(ks.kept) + ")");
        std::printf("models: New model by reference baked with the disc and draws the same %d polygons as the original\n", rs.kept);
    }
    if (nm.bakeOk()) {
    } else if (!anyLine(nm, "need the disc")) return fail(err, "a model by reference that cannot bake should say it needs the disc: " + (nm.lines().empty() ? std::string("(no line)") : nm.lines().back().text));
    else std::printf("models: New model by reference: the baker says it needs the disc (none here)\n");
    std::printf("models: original Kotemon beside it: %zu slots, %zu animations, viewer %d polygons kept, %d look at the viewer\n", nm.original().slots.size(), nm.animations().size(), ks.kept, ks.looking);

    // 7. the importer helper: the same command line the window runs, through the Studio's own process launcher
    const std::vector<std::string> cmd = modelCheckCommand(dir + "/digimon/boxbot/model/model.json");
    if (cmd.empty()) {
        std::printf("models: tools/model_import.py not found here (the window says so and offers nothing)\n");
    } else {
        ChildProcess child;
        std::string out, e2;
        if (!child.start(cmd, {}, e2)) return fail(err, "the importer did not start: " + e2);
        std::string chunk;
        for (int i = 0; i < 600 && child.poll(chunk); i++) {
            out += chunk;
            chunk.clear();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        out += chunk;
        if (child.exitCode() != 0 || !contains(out, "bones")) return fail(err, "the importer's check said (exit " + std::to_string(child.exitCode()) + "): " + out);
        std::printf("models: importer check ran through the launcher, exit 0, %zu bytes of report\n", out.size());
    }
    // 8. W21a-c: a Digimon whose model is by reference (betamon-pack: model and motions of fighter 4) opens the original's viewer, not "Create the model"
    {
        const std::string bp = "betamon-pack";
        const std::string bdir = recordModDir(bp);
        if (bdir.empty()) return fail(err, "the scratch user folder has no betamon-pack mod (copy pc/examples/mods/betamon-pack into its mods/)");
        if (modelEditorSourceOf(bp, "betamon") != ModelSource::ByReference) return fail(err, "betamon should be a model by reference");
        if (modelEditorSourceOf(mod, "boxbot") != ModelSource::Own) return fail(err, "boxbot should have a model of its own");
        if (modelEditorSourceOf(mod, "no-such-digimon") != ModelSource::None) return fail(err, "a Digimon with nothing should say None");
        if (!modelEditorViewByReference(bp, "betamon")) return fail(err, "the viewer did not take betamon's model by reference");
        const ModelProbe pr = modelEditorProbe();
        if (pr.creating) return fail(err, "betamon's 3D model button still opens \"Create the model\"");
        if (!pr.panel || std::string(panelTitle(PANEL_MODEL3D)) != "3D model") return fail(err, "the 3D editor should open as the docked \"3D model\" panel, not as a modal");
        if (pr.originalId != 4 || pr.motionsId != 4 || pr.owner != "betamon") return fail(err, "betamon's viewer shows fighter " + std::to_string(pr.originalId) + ", motions " + std::to_string(pr.motionsId));
        if (pr.slots < 8) return fail(err, "betamon's viewer plays " + std::to_string(pr.slots) + " slots, fighter 4 has about 11");
        // the other two Digimon of the pack, and the proven slot names
        ModelDonors dn;
        if (!modelDonorsOf(bdir, "seadramon", dn) || dn.model != 10 || dn.motions != 10) return fail(err, "seadramon should take model and motions of fighter 10");
        if (motionSlotName(0) != "Idle" || motionSlotName(10) != "Knocked out" || motionSlotName(12) != "Entry in battle / partner victory") return fail(err, "slot names 0, 10, 12 are not the game's roles");
        if (motionSlotName(7) != "Not used by the original game" || motionSlotName(61) != "Not used by the original game" || motionSlotKnown(7) || motionSlotKnown(49)) return fail(err, "an unused slot must say the original game does not use it");
        if (motionSlotName(11) != "Hit taken, last step (the hit that does not defeat)" || !motionSlotKnown(11) || !motionSlotKnown(40) || motionSlotLabel(7) != "Not used by the original game (slot 7)") return fail(err, "slots 11 and 40 are used by the original game and have names");
        if (motionSlotName(14) != "Attack (script 5), step 1" || motionSlotName(19) != "Attack (script 5), step 6") return fail(err, "slot 14..19 are the script 5 steps");
        if (motionSlotLabel(0) != "Idle (slot 0)") return fail(err, "the label of slot 0 is " + motionSlotLabel(0));
        // the browser lists the three models by reference beside the mod's own
        size_t refs = 0;
        for (const ContentEntry &c : ix.entries)
            if (c.type == ContentType::Model && c.source == bp && c.key.rfind(kModelRefPrefix, 0) == 0) {
                refs++;
                if (!contains(c.detail, "by reference")) return fail(err, "a by-reference entry should say so: " + c.detail);
            }
        if (refs != 3 || contentGroup(ix, bp, ContentType::Model).size() != 3) return fail(err, "betamon-pack lists " + std::to_string(contentGroup(ix, bp, ContentType::Model).size()) + " models (" + std::to_string(refs) + " by reference), expected 3");
        std::printf("models: betamon opens the viewer on fighter 4 (%zu slots), slot names ok, betamon-pack lists %zu models by reference\n", pr.slots, refs);
    }
    // 9. W21d/W21e: the effective model (model of A, motions of B, fill) and the origin of every slot
    {
        auto polys = [](const std::vector<uint8_t> &blob, int *steps, int n) {
            ModelView mv;
            char e[200];
            int total = 0;
            if (modelViewParse(blob.data(), blob.size(), &mv, e, sizeof e) != 0) return -1;
            for (int i = 1; i < mv.nbones; i++) total += mv.bones[i].np;
            for (int i = 0; i < n; i++) steps[i] = mv.nsteps[i];
            modelViewFree(&mv);
            return total;
        };
        const std::string bp = "betamon-pack", bdir = recordModDir(bp);
        EffectiveModel bm;
        if (!modelEffective(bp, bdir, "betamon", true, bm) || !bm.byReference || bm.modelId != 4 || bm.motionsId != 4 || bm.fill != 14) return fail(err, "betamon's effective model should be fighter 4 with fill 14: " + bm.why);
        std::vector<uint8_t> blob4;
        std::vector<ModelLine> ln;
        if (!modelBakeFolder(ModelDoc::originalFolder(4), blob4, ln, why)) return fail(err, "fighter 4 does not bake: " + why);
        int st4[MV_SLOTS], stB[MV_SLOTS];
        if (polys(blob4, st4, MV_SLOTS) <= 0 || polys(bm.blob, stB, MV_SLOTS) != polys(blob4, st4, MV_SLOTS)) return fail(err, "betamon's view should draw the polygons of fighter 4");
        for (int i = 0; i < MV_SLOTS; i++)
            if (st4[i] > 0 && stB[i] != st4[i]) return fail(err, "betamon's slot " + std::to_string(i) + " should play fighter 4's steps");
        // a Digimon whose model is A and motions are B: the polygons of A, the slots of B, the fill for the rest
        const std::string abKey = "viewer-ab";
        std::error_code ec;
        fs::create_directories(fs::path(dir) / "digimon" / abKey, ec);
        if (!recordWriteWholeFile(dir + "/digimon/" + abKey + "/digimon.json", "{\"format\":\"digimon-digimon-v1\",\"name\":\"viewer-ab\",\"base\":\"dw3:digimon/4\",\"model\":{\"from\":\"dw3:digimon/4\",\"model\":\"dw3:digimon/4\",\"motions\":\"dw3:digimon/10\",\"fill\":0}}\n", why)) return fail(err, why);
        std::vector<uint8_t> blob10;
        if (!modelBakeFolder(ModelDoc::originalFolder(10), blob10, ln, why)) return fail(err, "fighter 10 does not bake: " + why);
        int st10[MV_SLOTS], stAB[MV_SLOTS];
        polys(blob10, st10, MV_SLOTS);
        EffectiveModel ab;
        if (!modelEffective(mod, dir, abKey, false, ab) || ab.modelId != 4 || ab.motionsId != 10 || ab.fill != 0) return fail(err, "the A/B Digimon should be model 4, motions 10, fill 0: " + ab.why);
        if (polys(ab.blob, stAB, MV_SLOTS) != polys(blob4, st4, MV_SLOTS)) return fail(err, "the A/B view should draw fighter 4's polygons");
        int inherited = 0, filled = 0;
        for (int i = 0; i < MV_SLOTS; i++) {
            if (st10[i] > 0 && stAB[i] != st10[i]) return fail(err, "the A/B slot " + std::to_string(i) + " should play fighter 10's steps");
            if (st10[i] == 0 && stAB[i] != st10[0]) return fail(err, "the A/B empty slot " + std::to_string(i) + " should play the fill (slot 0)");
            const SlotStatus &ss = ab.slots[static_cast<size_t>(i)];
            if (st10[i] > 0 && (ss.origin != SlotOrigin::Inherited || ss.from != "dw3:digimon/10")) return fail(err, "slot " + std::to_string(i) + " should be inherited from fighter 10");
            if (st10[i] == 0 && ss.origin != SlotOrigin::Filled) return fail(err, "slot " + std::to_string(i) + " should be filled");
            inherited += st10[i] > 0;
            filled += st10[i] == 0;
        }
        if (ab.missingRequired() != 0) return fail(err, "with a fill nothing required is missing");
        std::printf("models: A/B view: %d polygons of fighter 4, %d slots of fighter 10, %d filled; betamon fill 14 ok\n", polys(ab.blob, stAB, MV_SLOTS), inherited, filled);
        fs::remove_all(fs::path(dir) / "digimon" / abKey, ec);
        // the slot status of an own model without a fill: slots 0 to 3 are its own, the required ones left over are missing (enemy: 4, 10, 11, 12, 14)
        const std::string inhKey = "viewer-inh";
        fs::remove_all(fs::path(dir) / "digimon" / inhKey, ec);
        fs::create_directories(fs::path(dir) / "digimon" / inhKey, ec);
        fs::copy(fs::path(dir) / "digimon" / "boxbot", fs::path(dir) / "digimon" / inhKey, fs::copy_options::recursive, ec);
        if (ec) return fail(err, "could not copy boxbot: " + ec.message());
        const std::string mj = dir + "/digimon/" + inhKey + "/model/model.json";
        if (!recordWriteWholeFile(mj, "{\n  \"format\": \"model-src-v1\",\n  \"name\": \"robot\",\n  \"gltf\": \"robot.gltf\",\n  \"fitHeight\": 1800,\n  \"effects\": \"dw3:digimon/383\",\n  \"template\": \"dw3:digimon/4\",\n  \"motions\": { \"0\": \"idle\", \"1\": \"idle\", \"2\": \"idle\", \"3\": \"idle\" }\n}\n", why)) return fail(err, why);
        EffectiveModel im;
        if (!modelEffective(mod, dir, inhKey, false, im)) return fail(err, "the own model does not bake: " + im.why);
        std::vector<int> missingReq;
        for (const SlotStatus &ss : im.slots) {
            if ((ss.slot <= 3) != (ss.origin == SlotOrigin::Own)) return fail(err, "slot " + std::to_string(ss.slot) + " has the wrong origin");
            if (ss.required && ss.origin == SlotOrigin::Missing) missingReq.push_back(ss.slot);
        }
        if (missingReq != std::vector<int>{4, 10, 11, 12, 14}) return fail(err, "the enemy's missing required slots should be 4 10 11 12 14, got " + std::to_string(missingReq.size()));
        EffectiveModel pm;
        modelEffective(mod, dir, inhKey, true, pm);
        if (pm.missingRequired() != 8) return fail(err, "a partner also needs 13, 20 and 32: " + std::to_string(pm.missingRequired()) + " missing");
        // "Inherit the common ones": only the missing required slots, as copies, saved and reloaded
        const std::string beforeText = slurp(mj);
        std::vector<int> added;
        std::string before;
        if (!modelInheritCommon(mod, dir, inhKey, false, -1, added, before, why)) return fail(err, "Inherit the common ones failed: " + why);
        if (added != missingReq || before != beforeText) return fail(err, "Inherit should add exactly the missing required slots and give back the file as it was");
        EffectiveModel after;
        if (!modelEffective(mod, dir, inhKey, false, after) || after.missingRequired() != 0) return fail(err, "after Inherit nothing required should be missing: " + after.why);
        ModelDoc reread;
        if (!reread.open(mod, dir, inhKey, why)) return fail(err, "the saved model.json does not reopen: " + why);
        int copies = 0;
        for (const ModelSlot &sl : reread.cur.slots) {
            if (sl.slot <= 3 && (sl.kind != 0 || sl.anim != "idle")) return fail(err, "Inherit touched the own slot " + std::to_string(sl.slot));
            if (sl.slot > 3) {
                copies += sl.kind == 1;
                if (sl.kind != 1 || sl.copy != (sl.slot == 4 || sl.slot == 10 ? 3 : 0)) return fail(err, "slot " + std::to_string(sl.slot) + " should copy the hit or the idle");
            }
        }
        if (copies != 5 || !reread.bakeOk()) return fail(err, "the saved model should hold the 4 own slots and 5 copies and bake");
        if (modelInheritCommon(mod, dir, inhKey, false, -1, added, before, why) || added.size() != 0) return fail(err, "a second Inherit has nothing to add");
        if (modelInheritCommon(mod, dir, inhKey, false, 12, added, before, why) || added.size() != 0) return fail(err, "copying from a slot with no animation of its own must be refused");
        // the undo: the file as it was before gives the missing slots back
        if (!recordWriteWholeFile(mj, beforeText, why)) return fail(err, why);
        EffectiveModel undone;
        if (!modelEffective(mod, dir, inhKey, false, undone) || undone.missingRequired() != 5) return fail(err, "after the undo the 5 slots are missing again");
        // 10. W21f: the techniques of a Digimon, the script each uses, whose effects file plays it, the motion slots it asks for and whether the model has them
        if (motionSlotsOfScript(5) != std::vector<int>{14, 15, 16, 17, 18, 19} || motionSlotsOfScript(13) != std::vector<int>{38, 39} || !motionSlotsOfScript(0).empty() || !motionSlotsOfScript(17).empty())
            return fail(err, "the motion slots of scripts 5 and 13 are 14..19 and 38, 39; a script nobody measured says none");
        TechReport tp;
        if (!modelTechniques(bp, "betamon", ix, tp) || tp.rows.empty()) return fail(err, "betamon's techniques did not come: " + tp.why);
        if (tp.effectsFighter != 373) return fail(err, "betamon's effects come from the donor 373, not " + std::to_string(tp.effectsFighter));
        const TechRow *sb = nullptr;
        for (const TechRow &r : tp.rows)
            if (r.ref == "betamon-pack:spark-bubble") sb = &r;
        if (sb == nullptr) return fail(err, "Spark Bubble is not in betamon's technique list");
        if (sb->script != recordTechScript(225) || sb->script != 5) return fail(err, "Spark Bubble (base 225) should use script 5, got " + std::to_string(sb->script));
        if (!sb->overridden || sb->overFrom != 4 || sb->overSlot != 5 || sb->effectsHas != 1) return fail(err, "script 5 of betamon comes from fighter 4's slot 5 (\"scripts\" override)");
        if (sb->slots != std::vector<int>{14, 15, 16, 17, 18, 19}) return fail(err, "script 5 plays the motion slots 14..19");
        if (tp.partner && sb->swapSlots.empty()) return fail(err, "a partner's script 5 may swap to 6 or 8 (techs.c choosePartnerScript): their slots belong in the row");
        if (!techMissingSlots(*sb, bm, true).empty()) return fail(err, "betamon has fill 14: no slot of its techniques is missing");
        // W21i: the "Play in the game" command: the Digimon, its technique, the game's flag; each reason it cannot play
        TechPlay pl;
        std::string pwhy;
        if (!techPlayCommand(bp, "betamon", *sb, "/x/boot", "/d/disc.bin", pl, pwhy) || pl.args != std::vector<std::string>{"/x/boot", "/d/disc.bin", "--preview-technique"})
            return fail(err, "Spark Bubble should play: " + pwhy);
        auto envOf = [&](const char *n) { for (const auto &e : pl.env) if (e.first == n) return e.second; return std::string("-"); };
        if (envOf("DW3_PREVIEW_FIGHTER") != bp + ":betamon" || envOf("DW3_PREVIEW_TECH") != "betamon-pack:spark-bubble" || envOf("DW3_PREVIEW_SCRIPT") != "-" || envOf("DW3_PREVIEW_SIDE") != "partner")
            return fail(err, "the preview's environment names the Digimon and the technique and leaves the script to the technique");
        TechRow bad = *sb;
        bad.script = 18;
        if (techPlayCommand(bp, "betamon", bad, "/x/boot", "/d/disc.bin", pl, pwhy) || pwhy.find("18") == std::string::npos) return fail(err, "script 18 is not playable and the reason names it");
        bad.script = -1;
        if (techPlayCommand(bp, "betamon", bad, "/x/boot", "/d/disc.bin", pl, pwhy)) return fail(err, "an unknown script is not playable");
        bad.script = 5;
        bad.effectsHas = 0;
        if (techPlayCommand(bp, "betamon", bad, "/x/boot", "/d/disc.bin", pl, pwhy)) return fail(err, "a script the archive lacks is not playable");
        if (techPlayCommand(bp, "betamon", *sb, "/x/boot", "", pl, pwhy) || pwhy.empty()) return fail(err, "without a disc nothing starts, and it says why");
        TechRow s5;
        s5.script = 5;
        s5.slots = motionSlotsOfScript(5);
        if (techMissingSlots(s5, im, false) != std::vector<int>{14, 15, 16, 17, 18, 19} || !im.slots[14].required || im.slots[15].required) return fail(err, "the own model without a fill has none of script 5's slots 14..19, and only 14 is required");
        std::printf("models: Play in the game: Spark Bubble builds `boot <disc> --preview-technique` with DW3_PREVIEW_FIGHTER/TECH; script 18, an unknown script, a script the archive lacks and no disc are refused with a reason\n");
        std::printf("models: techniques of betamon: %zu rows, Spark Bubble script %d from fighter %d slot %d, slots 14..19 all present; an own model without a fill is flagged\n", tp.rows.size(), sb->script, sb->overFrom, sb->overSlot);
        std::printf("models: slot status own/missing for an own model, Inherit the common ones filled %zu required slots as copies (own slots untouched), undo restores them\n", missingReq.size());
        fs::remove_all(fs::path(dir) / "digimon" / inhKey, ec);
    }
    // the scratch mod is left as the test made it: remove what this run added so a second run starts equal
    std::error_code ec;
    fs::remove_all(fs::path(dir) / "digimon" / "viewer-kot", ec);
    rescan();
    std::printf("studio: models script ok\n");
    return true;
}
