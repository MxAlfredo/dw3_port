// The headless proof of the Main character section; see smoke_character.h.
#include "smoke_character.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "behaviour.h"
#include "catalogue.h"
#include "character_section.h"
#include "content_index.h"
#include "emotes.h"
#include "i18n.h"
#include "inspector.h"
#include "kick_tree.h"
#include "stage_copy.h"

extern "C" {
#include "../core/png_write.h"
#include "../core/stage.h"
#include "../core/stage_vocab.h"
#include "../shim/emote_mods.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

const char *kPartKeys[3] = {"emotes", "satellite", "player-sprite"};

} // namespace

bool runMainCharacterTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    const ContentIndex &ix = b.content;
    if (!ix.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");

    // 1. the section: three parts under the game and under every mod, in the one place (the content browser's "Main character")
    int sources = 0;
    for (int m = -1; m < modsReportCount(); m++) {
        if (m >= 0 && modsReportAt(m)->dir[0] == '\0') continue;
        const std::string source = m < 0 ? "" : modsReportAt(m)->name;
        const std::vector<int> &group = contentGroup(ix, source, ContentType::Character);
        if (group.size() != 3) return fail(err, "source \"" + source + "\" lists " + std::to_string(group.size()) + " main character parts, not 3");
        for (int k = 0; k < 3; k++)
            if (ix.entries[static_cast<size_t>(group[static_cast<size_t>(k)])].key != kPartKeys[k]) return fail(err, "part " + std::to_string(k) + " of \"" + source + "\" is not " + kPartKeys[k]);
        sources++;
    }
    if (std::string(contentTypeName(ContentType::Character)) == "" || !contentNewReason(ContentType::Character).size()) return fail(err, "the Main character type has no name or no note");
    std::printf("studio: main-character: %d sources list emotes, satellite, player-sprite\n", sources);

    // 2. U4 vocabulary: every balloon style (a row of FIELDSTG_triggerAnims, 0..10) has a name, a frame that composes and a raw row that reads back as itself
    const std::string dataDir = catalogue().dataDir;
    int composed = 0;
    for (long style = 0; style < SCV_BALLOON_STYLES; style++) {
        if (presetChoiceName("style", style) == std::to_string(style)) return fail(err, "balloon style " + std::to_string(style) + " has no name");
        long args[3] = {2, style, 803}, raw[3], back[3];
        if (!scvPresetToRaw(SCV_PRESET_BALLOON, args, 3, raw)) return fail(err, "balloon style " + std::to_string(style) + " does not compile");
        const long wantCommand = style == 0 ? 805 : style == 1 ? 807 : 1024 + style;
        if (raw[0] != 803 || raw[1] != wantCommand || raw[2] != 2) return fail(err, "balloon style " + std::to_string(style) + " compiles to the wrong row");
        const char *name = scvPresetFromRaw(raw[0], raw[1], raw[2], back);
        if (name == nullptr || std::string(name) != SCV_PRESET_BALLOON || back[1] != style) return fail(err, "balloon style " + std::to_string(style) + " does not read back");
        const BalloonRow &row = balloonRows()[static_cast<size_t>(style)];
        if (row.row != style || row.scriptStyle != style) return fail(err, "balloon row " + std::to_string(style) + " is not asked by its own style");
        KickTreeImage im;
        std::string why;
        if (row.frames[0] < 0 || !fieldComFrameCompose(dataDir, row.frames[0], im, why)) return fail(err, "balloon row " + std::to_string(style) + " frame does not compose: " + why);
        composed++;
    }
    int effectsOfBalloons = 0;
    for (const ScriptedEffect &e : scriptedEffects())
        if (e.style >= 0) effectsOfBalloons++;
    if (effectsOfBalloons != SCV_BALLOON_STYLES) return fail(err, "the effects list has " + std::to_string(effectsOfBalloons) + " balloons, not one per style");
    std::printf("studio: main-character: %d balloon styles named, composed and compiled to raw rows (0->805, 1->807, n->1024+n) and back\n", composed);

    // 3. where-used: the rows of a stage.json (the shape of a new stage and of a patch), the way the editor holds them
    const std::string newStage =
        "{\"format\":\"stage-v2\",\"events\":[{\"id\":\"show\",\"script\":[[\"walk\",2,10,10,0],[\"command\",803,805,2],[\"command\",804,1029,7],[\"command\",803,806,2],"
        "[\"command\",813,842,2],[\"command\",803,700,2],[\"end\"]]}],\"actors\":[{\"id\":\"npc\",\"talks\":[{\"text\":\"m:a\",\"actions\":[[\"special\",\"0x13\",1],[\"flag\",\"1A:1F\",1]]}]}]}";
    const std::vector<EmoteUse> uses = emoteUsesInJson(newStage, "room");
    if (uses.size() != 5) return fail(err, "the scan found " + std::to_string(uses.size()) + " uses in the sample stage, not 5 (an unnamed raw command row does not count)");
    if (uses[0].kind != 0 || uses[0].style != 0 || uses[0].character != 2 || uses[0].event != "show" || uses[0].row != 2) return fail(err, "use 1 is not the red balloon of event show, row 2");
    if (uses[1].kind != 0 || uses[1].style != 5 || uses[1].character != 7) return fail(err, "use 2 is not the gauge balloon over character 7");
    if (uses[2].kind != 1 || uses[3].kind != 2) return fail(err, "uses 3 and 4 are not the close and the item flash");
    if (uses[4].kind != 3 || uses[4].actor != "npc" || !uses[4].event.empty()) return fail(err, "use 5 is not the got-it special of actor npc");
    const std::string patch = "{\"format\":\"stage-patch-v1\",\"events\":{\"add\":[{\"key\":\"x\",\"id\":\"gift\",\"script\":[[\"command\",806,1034,3],[\"end\"]]}]}}";
    const std::vector<EmoteUse> pu = emoteUsesInJson(patch, "s330");
    if (pu.size() != 1 || pu[0].style != 10 || pu[0].event != "gift") return fail(err, "the scan does not read a patch's events.add");
    int styleCounts[SCV_BALLOON_STYLES] = {0}, flashes = 0;
    for (const ScriptedEffect &e : scriptedEffects()) {
        const int n = emoteUseCount(uses, e);
        if (e.style >= 0) styleCounts[e.style] = n;
        else if (std::string(e.name) == "The satellite: item flash") flashes = n;
    }
    if (styleCounts[0] != 1 || styleCounts[5] != 1 || styleCounts[1] != 0 || flashes != 2) return fail(err, "the counts per effect are wrong");
    if (emoteUseText(uses[0]) == "" || emoteUseText(uses[4]) == "") return fail(err, "a use has no words");
    std::printf("studio: main-character: where-used reads a new stage (5 uses) and a patch (1), counts per picture agree\n");

    // 4. the mods of the copy: their talks that flash the satellite (docs/stages.md section 8) are found, and the section's entry says so
    int flashesInMods = 0, modsWithStages = 0;
    for (int m = 0; m < modsReportCount(); m++) {
        const ModsReport *r = modsReportAt(m);
        if (r->dir[0] == '\0') continue;
        const std::vector<EmoteUse> real = emoteUsesOfMod(r->dir);
        int f = 0;
        for (const EmoteUse &u : real) f += u.kind >= 2;
        flashesInMods += f;
        modsWithStages++;
        const ContentEntry *sat = contentAt(ix, ContentType::Character, r->name, "satellite");
        if (sat == nullptr) return fail(err, std::string("no satellite entry under ") + r->name);
        const std::string want = f == 0 ? std::string(tr("no use in this mod's stages yet")) : f == 1 ? std::string(tr("1 use in this mod's stages")) : trf("%d uses in this mod's stages", f);
        if (sat->detail != want) return fail(err, std::string(r->name) + ": the satellite entry says \"" + sat->detail + "\", the scan found " + std::to_string(f) + " flashes");
        std::printf("studio: main-character: mod %s: %zu uses (%d satellite flashes): \"%s\"\n", r->name, real.size(), f, sat->detail.c_str());
    }
    if (modsWithStages > 0 && flashesInMods == 0) std::printf("studio: main-character: (no mod of this copy flashes the satellite)\n");

    // 5. the player's sprites come from the export: characters 1, 2, 0x6A, 0x146, 0x147 with their folders
    const std::vector<PlayerSprite> sprites = playerSprites(dataDir, "");
    if (sprites.size() != 5 || sprites[0].character != 1 || sprites[0].folder != "p001play" || sprites[1].folder != "p002play" || sprites[2].character != 0x6A || sprites[2].folder != "p167sagm" ||
        sprites[3].folder != "p123digm" || sprites[4].folder != "p122sbmm")
        return fail(err, "the player's sprites are not the five the export names (p001play, p002play, p167sagm, p123digm, p122sbmm)");
    for (const PlayerSprite &p : sprites)
        if (p.frames <= 0) return fail(err, p.folder + " has no frames in the export");
    std::printf("studio: main-character: player sprites %s(%d) %s(%d) %s(%d) %s(%d) %s(%d)\n", sprites[0].folder.c_str(), sprites[0].frames, sprites[1].folder.c_str(), sprites[1].frames,
                sprites[2].folder.c_str(), sprites[2].frames, sprites[3].folder.c_str(), sprites[3].frames, sprites[4].folder.c_str(), sprites[4].frames);

    // 6. a link of the section reaches the Studio as the request to open the stage and select the event
    inspectorRequestOpenStage("some-mod", "room", "show");
    const InspectorRequest asked = inspectorTakeRequest();
    if (asked.openMod != "some-mod" || asked.openStage != "room" || asked.openEvent != "show") return fail(err, "the link did not become an open request");
    if (!inspectorTakeRequest().openStage.empty()) return fail(err, "taking the request did not clear it");
    std::printf("studio: main-character: a link asks to open some-mod:room and select event show\n");

    // 7. a mod's own emote (W9/W12): made with "New emote...", listed after the game's 11, used by a script, saved and validated
    {
        namespace fs = std::filesystem;
        int modIx = -1;
        for (int m = 0; m < modsReportCount() && modIx < 0; m++)
            if (modsReportAt(m)->dir[0] != '\0' && modsReportAt(m)->status == MODS_REP_ACTIVE) modIx = m;
        if (modIx < 0) return fail(err, "no active mod in this copy to make an emote in");
        const std::string mod = modsReportAt(modIx)->name;
        char cache[PP_CAP], modsDir[PP_CAP];
        if (!portPath(PP_CACHE, cache, sizeof cache) || !portPath(PP_MODS, modsDir, sizeof modsDir)) return fail(err, "no cache or mods folder");
        const fs::path pics = fs::path(cache) / "emote-proof-pictures";
        std::error_code ec;
        fs::create_directories(pics, ec);
        // the pictures: a still of 40x30 drawn here (never game art) and, when DW3_EMOTE_PROOF_GIF names one, a small animated GIF made by the person running the proof
        {
            const int w = 40, h = 30;
            std::vector<uint8_t> px(static_cast<size_t>(w) * h);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) px[static_cast<size_t>(y) * w + x] = (y >= 8 && y < 18 && (x % 20 >= 3 && x % 20 < 17)) ? 1 : ((x - 20) * (x - 20) + (y - 15) * (y - 15) < 196 ? 2 : 0);
            const uint8_t rgb[3 * 3] = {0, 0, 0, 20, 20, 30, 250, 200, 40}, alpha[1] = {0};
            uint8_t *png = nullptr;
            size_t len = 0;
            if (pngWriteIndexed(px.data(), w, h, 8, rgb, 3, alpha, 1, &png, &len) != 0) return fail(err, "cannot encode a proof picture");
            std::ofstream out(pics / "still.png", std::ios::binary);
            out.write(reinterpret_cast<const char *>(png), static_cast<std::streamsize>(len));
            std::free(png);
        }
        std::string why;
        EmoteSource still;
        if (!emoteSourceLoad((pics / "still.png").string(), still, why) || still.frames.size() != 1 || still.time[0] != 20 || still.frames[0].w != 40 || still.frames[0].h != 30) return fail(err, "the still picture does not load: " + why);
        FaceSource probe;
        if (emoteFitFrame(still.frames[0], false, probe, why) || why.find("24x24") == std::string::npos) return fail(err, "a 40x30 picture was accepted without fit, or the size was not named: " + why);
        if (!emoteFitFrame(still.frames[0], true, probe, why) || probe.w != EM_W || probe.h != EM_H) return fail(err, "fit does not give the icon size");
        int clearPx = 0, opaquePx = 0;
        for (size_t i = 3; i < probe.rgba.size(); i += 4) (probe.rgba[i] == 0 ? clearPx : opaquePx)++;
        if (clearPx == 0 || opaquePx == 0 || probe.rgba[3] != 0) return fail(err, "the fitted picture should be partly clear (margins) and partly opaque");
        // the aspect is kept: 40x30 shrinks to 24x18 centred, so the first and last 3 rows are clear
        for (int x = 0; x < EM_W; x++)
            if (probe.rgba[(static_cast<size_t>(1) * EM_W + x) * 4 + 3] != 0 || probe.rgba[(static_cast<size_t>(EM_H - 2) * EM_W + x) * 4 + 3] != 0) return fail(err, "a 4:3 picture is not centred with clear margins");
        std::vector<FaceSource> exact(1);
        exact[0] = probe;
        if (emoteCreate(mod, "Bad Name", "x", "", still.frames, still.time, true, why) || emoteCreate(mod, "no-english", "", "", still.frames, still.time, true, why)) return fail(err, "a bad name or a missing English name was accepted");
        if (emoteCreate(mod, "no-fit", "x", "", still.frames, still.time, false, why) || fs::exists(fs::path(modsDir) / mod / "emotes" / "no-fit", ec)) return fail(err, "a picture of another size was accepted without fit or left a folder");
        std::vector<int> bad = {0};
        if (emoteCreate(mod, "bad-time", "x", "", still.frames, bad, true, why) || fs::exists(fs::path(modsDir) / mod / "emotes" / "bad-time", ec)) return fail(err, "a time of 0 was accepted or left a folder");
        if (!emoteCreate(mod, "proof-exact", "Exact", "", exact, still.time, false, why)) return fail(err, "an exact 24x24 picture was refused: " + why);
        if (!emoteCreate(mod, "proof-still", "Still", "Imagen", still.frames, still.time, true, why)) return fail(err, "emoteCreate (still): " + why);
        if (emoteCreate(mod, "proof-still", "Still", "", still.frames, still.time, true, why)) return fail(err, "a second emote with the same name was accepted");
        int idx = emModsFind((mod + ":proof-still").c_str());
        const EmEmote *em = emModsAt(idx);
        if (idx < 0 || em->nframes != 1 || em->time[0] != 20 || em->art[0].w != EM_W || em->art[0].h != EM_H) return fail(err, "the still emote does not read back at the icon size");
        std::printf("studio: main-character: still picture 40x30 fitted to %dx%d (aspect kept, centred, margins clear) and written as %s:proof-still; the exact size passes without fit; another size without fit: \"%s\"\n", EM_W, EM_H, mod.c_str(), "...exactly 24x24...");
        std::string gifName = "proof-still";
        if (const char *gifPath = std::getenv("DW3_EMOTE_PROOF_GIF")) {
            EmoteSource gif;
            if (!emoteSourceLoad(gifPath, gif, why)) return fail(err, "the proof GIF does not load: " + why);
            if (gif.frames.size() != 4 || gif.time != std::vector<int>({6, 6, 12, 3})) return fail(err, "the proof GIF (4 frames, 100, 100, 200, 50 ms) came out as " + std::to_string(gif.frames.size()) + " frames");
            if (!emoteCreate(mod, "proof-gif", "Gif", "", gif.frames, gif.time, true, why)) return fail(err, "emoteCreate (gif): " + why);
            idx = emModsFind((mod + ":proof-gif").c_str());
            em = emModsAt(idx);
            if (idx < 0 || em->nframes != 4 || em->time[0] != 6 || em->time[2] != 12 || em->time[3] != 3 || em->art[3].w != EM_W) return fail(err, "the GIF emote does not read back with its frames and times");
            gifName = "proof-gif";
            std::printf("studio: main-character: GIF of 4 frames became %s:proof-gif with times 6 6 12 3 ticks (100/100/200/50 ms at 60 a second), every frame %dx%d\n", mod.c_str(), EM_W, EM_H);
        }
        const std::string full = mod + ":" + gifName;
        idx = emModsFind(full.c_str());
        em = emModsAt(idx);
        if (emoteStyleCount() != SCV_BALLOON_STYLES + emModsCount() || emoteOfStyle(11 + idx) != idx || emoteOfStyle(10) != -1) return fail(err, "the style list does not end with the mods' emotes");
        const std::string shown = presetChoiceName("style", 11 + idx);
        if (shown.find(mod) == std::string::npos) return fail(err, "the style list does not name the new emote");
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
        if (!emoteFrameRgba(idx, 0, w, h, rgba) || w != EM_W || h != EM_H) return fail(err, "the first picture does not decode");
        int opaque = 0;
        for (size_t i = 3; i < rgba.size(); i += 4) opaque += rgba[i] != 0;
        if (opaque == 0 || opaque == w * h) return fail(err, "the first picture should be partly clear and partly opaque");
        // a script uses it: the editor's balloon row with style 11 + idx is written as the name and read back as the same row
        Row row;
        Arg a;
        a.s = SCV_PRESET_BALLOON;
        row.a.push_back(a);
        for (double v : {2.0, 11.0 + idx, 803.0}) {
            Arg n;
            n.num = true;
            n.n = v;
            row.a.push_back(n);
        }
        const Row raw = scriptRowToRaw(row);
        if (rowJson(raw) != "[\"command\", 803, \"" + full + "\", 2]") return fail(err, "the editor row is written as " + rowJson(raw));
        if (rowJson(scriptRowFromRaw(raw)) != rowJson(row)) return fail(err, "the written row does not read back as the editor row");
        const std::string stageName = "emote-proof";
        CopyResult made;
        if (!createBlankStage(mod, false, stageName, 8, 6, 0, modsDir, made)) return fail(err, "createBlankStage: " + made.error);
        const fs::path json = fs::path(made.dir) / "stage.json";
        std::stringstream text;
        text << std::ifstream(json, std::ios::binary).rdbuf();
        std::string body = text.str();
        const size_t end = body.rfind('}');
        if (end == std::string::npos) return fail(err, "the blank stage has no stage.json");
        body.insert(end, ",\n  \"events\": [{\"id\": \"show\", \"script\": [[\"wait\", 10], " + rowJson(raw) + ", [\"wait\", 60], [\"command\", 803, 806, 2], [\"end\"]]}]\n");
        std::ofstream(json, std::ios::binary) << body;
        CoreStage cs;
        coreStageInit(&cs);
        char cerr[300] = "";
        if (coreStageLoad(&cs, made.dir.c_str(), cerr, sizeof cerr) != 0) return fail(err, std::string("the stage with the emote does not load: ") + cerr);
        CoreProblems problems = {nullptr, 0, 0};
        const int errors = coreStageValidate(&cs, &problems);
        const int events = cs.events.n;
        coreStageFree(&cs);
        coreProblemsFree(&problems);
        if (errors != 0 || events != 1) return fail(err, "the stage that uses the emote has " + std::to_string(errors) + " validation error(s)");
        // the where-used scan finds it, and the section counts it
        std::ifstream saved(json, std::ios::binary);
        std::stringstream st;
        st << saved.rdbuf();
        const std::vector<EmoteUse> mine = emoteUsesInJson(st.str(), stageName);
        if (mine.size() != 2 || mine[0].kind != 0 || mine[0].style != 11 + idx || mine[0].character != 2 || mine[0].event != "show" || emoteModUseCount(mine, idx) != 1)
            return fail(err, "the where-used scan does not find the emote in the saved stage");
        std::printf("studio: main-character: emote %s made (%d pictures of %dx%d), style %d, used by %s:%s event show, saved, 0 validation errors; scratch %s\n", full.c_str(), em->nframes, EM_W, EM_H, 11 + idx, mod.c_str(),
                    stageName.c_str(), made.dir.c_str());
    }
    std::printf("studio: main-character script ok\n");
    return true;
}
