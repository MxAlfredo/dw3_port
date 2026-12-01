// The headless proof of the previews; see smoke_previews.h.
#include "smoke_previews.h"

#include <cstdio>
#include <filesystem>

#include "catalogue.h"
#include "content_index.h"
#include "previews.h"
#include "records_model.h"

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool under(const std::string &path, const std::string &dir) { return !dir.empty() && path.rfind(dir, 0) == 0; }

} // namespace

bool runPreviewsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack", dir = recordModDir(mod), data = recordDataDir();
    if (dir.empty()) return fail(err, "the mod betamon-pack is not in the user folder");
    std::error_code ec;

    // 1. a model per kind of Digimon: an original fighter, a model by reference, a base's model
    PreviewModel m;
    if (!previewModelOfRef("dw3:digimon/3", "", false, m) || m.source != PreviewSource::Original) return fail(err, "original fighter 3 has no model: " + m.why);
    const int original = previewRestTriangles(m);
    if (original <= 0) return fail(err, "the rest pose of original fighter 3 has no triangles");
    std::printf("previews: original fighter 3 -> %d triangles at rest\n", original);
    if (!previewModelOfRef(mod + ":megaseadramon", mod, false, m) || m.source != PreviewSource::ByReference || m.fighter != 61) return fail(err, "megaseadramon (model by reference, fighter 61) did not resolve: " + m.why);
    if (previewRestTriangles(m) <= 0) return fail(err, "megaseadramon's model has no triangles");
    std::printf("previews: %s:megaseadramon -> by reference, fighter %d, %d triangles\n", mod.c_str(), m.fighter, previewRestTriangles(m));
    if (!previewModelOfRef("betamon", mod, true, m) || m.source != PreviewSource::ByReference || m.fighter != 4) return fail(err, "betamon (model of fighter 4 by reference) did not resolve: " + m.why);
    if (!previewModelOfRef("river-megaseadramon", mod, false, m) || m.source != PreviewSource::Base || m.fighter < 0) return fail(err, "river-megaseadramon (no model of its own) did not take its base's: " + m.why);
    if (previewRestTriangles(m) <= 0) return fail(err, "river-megaseadramon's base model has no triangles");
    std::printf("previews: %s:river-megaseadramon -> its base's model (fighter %d)\n", mod.c_str(), m.fighter);
    if (previewModelOfRef("dw3:digimon/99999", "", false, m) || m.why.empty()) return fail(err, "an unknown fighter must say why it has no model");

    // 2. a partner: the mod's own files, the base's where the mod brings none, an original's own
    if (previewBaseFolder("dw3:partner/3") != "agumon" || previewPartnerBase(dir, "betamon") != "dw3:partner/3") return fail(err, "the base of betamon is not agumon");
    PreviewPartnerArt art = previewPartnerArt(dir, "betamon", "agumon");
    if (art.portrait.path.empty() || art.portrait.fromBase || !under(art.portrait.path, dir) || art.icon.path.empty() || art.icon.fromBase || art.field.path.empty() || art.field.fromBase || !under(art.field.path, dir))
        return fail(err, "betamon's own portrait, icon and field frame were not found in the mod");
    const fs::path bare = fs::path(dir) / "partners" / "previews-bare";
    fs::create_directories(bare, ec);
    fs::copy_file(fs::path(dir) / "partners" / "betamon" / "icon.png", bare / "icon.png", fs::copy_options::overwrite_existing, ec);
    art = previewPartnerArt(dir, "previews-bare", "agumon");
    if (art.icon.fromBase || !under(art.icon.path, dir)) return fail(err, "the icon the mod brings must be its own");
    if (!art.portrait.fromBase || !under(art.portrait.path, data) || !art.field.fromBase || !under(art.field.path, data)) return fail(err, "the missing portrait and field frame did not fall back to the base's");
    std::printf("previews: partner art: betamon own (%s), previews-bare icon own, portrait and field from %s\n", fs::path(art.icon.path).filename().string().c_str(), art.baseFolder.c_str());
    fs::remove_all(bare, ec);
    art = previewPartnerArt("", "agumon", "agumon");
    if (art.portrait.path.empty() || art.portrait.fromBase || art.icon.path.empty() || art.field.path.empty() || art.field.fromBase) return fail(err, "an original partner's own art was not found");
    art = previewPartnerArt(dir, "previews-gone", "");
    if (!art.portrait.path.empty() || !art.icon.path.empty() || !art.field.path.empty()) return fail(err, "a partner with no folder and no base must show no art");

    // 3. encounters: the game's and a mod's enemies resolve a model and a static snapshot
    const Catalogue &cat = catalogue();
    int gameRows = 0, modRows = 0;
    for (const EncounterEntry &e : cat.encounters) {
        if (e.enemyRefs.size() != e.members.size()) return fail(err, "encounter " + e.key + " has " + std::to_string(e.members.size()) + " enemies but " + std::to_string(e.enemyRefs.size()) + " references");
        if (e.source == "game" && gameRows < 1 && !e.enemyRefs.empty() && !e.enemyRefs[0].empty()) {
            if (previewStaticTriangles(e.enemyRefs[0], e.mod, false) <= 0) return fail(err, "the game's encounter " + e.key + " enemy " + e.enemyRefs[0] + " has no snapshot");
            gameRows++;
        }
        if (e.key == mod + ":megaseadramon") {
            if (e.enemyRefs.size() != 1 || previewStaticTriangles(e.enemyRefs[0], e.mod, false) <= 0) return fail(err, "the mod's encounter enemy " + (e.enemyRefs.empty() ? std::string("?") : e.enemyRefs[0]) + " has no snapshot");
            std::printf("previews: encounter %s -> %s, %d triangles\n", e.key.c_str(), e.enemyRefs[0].c_str(), previewStaticTriangles(e.enemyRefs[0], e.mod, false));
            modRows++;
        }
    }
    if (gameRows != 1 || modRows != 1) return fail(err, "the proof found no game encounter with an enemy or no betamon-pack encounter (" + std::to_string(cat.encounters.size()) + " encounters, " + std::to_string(gameRows) + " game, " + std::to_string(modRows) + " mod)");
    if (previewStats().statics < 2) return fail(err, "the snapshots were not kept");

    // 4. a menu screen's first piece
    int menus = 0;
    for (const ContentEntry &e : b.content.entries) {
        if (e.type != ContentType::Art || e.key.rfind("menus/", 0) != 0 || e.source != "") continue;
        bool anyPng = false; // a screen the export wrote as menu.json only (stwmp0, stwmp1) has nothing to show
        for (const fs::directory_entry &f : fs::recursive_directory_iterator(e.path, ec)) anyPng = anyPng || f.path().extension() == ".png";
        if (!anyPng) {
            std::printf("previews: menu screen %s has no PNG in the export: skipped\n", e.key.c_str());
            continue;
        }
        if (e.thumb.empty() || !fs::exists(e.thumb, ec)) return fail(err, "the menu screen " + e.key + " shows no first piece");
        menus++;
    }
    if (menus == 0) return fail(err, "the export has no menu screens");
    std::printf("previews: %d menu screens show their first piece\n", menus);

    // 5. one live view at a time, freed when nobody draws it
    previewFreeAll();
    if (!previewLiveOpen("dw3:digimon/3", "", false)) return fail(err, "the live view did not open on original fighter 3");
    PreviewStats st = previewStats();
    if (!st.liveOpen || st.liveTriangles <= 0) return fail(err, "the live view is open but shows no triangles");
    if (!previewLiveOpen(mod + ":megaseadramon", mod, false)) return fail(err, "the live view did not move to megaseadramon");
    st = previewStats();
    if (!st.liveOpen || st.liveId.find("megaseadramon") == std::string::npos) return fail(err, "a second live view is not the only one");
    previewBeginFrame(); // drawn this frame: stays
    if (!previewStats().liveOpen) return fail(err, "the live view was freed while its form was drawing it");
    previewBeginFrame(); // the form closed: nobody drew it
    if (previewStats().liveOpen) return fail(err, "the live view was not released when its form closed");
    previewFreeAll();
    if (previewStats().statics != 0) return fail(err, "previewFreeAll left snapshots");
    std::printf("previews: one live view at a time; released the frame after its form stopped drawing it\n");
    std::printf("studio: previews script ok\n");
    return true;
}
