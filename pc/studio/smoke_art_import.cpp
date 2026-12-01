// The headless proof of the art import; see smoke_art_import.h.
#include "smoke_art_import.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "anim_model.h"
#include "art_import.h"
#include "art_ui.h"
#include "lab_view.h"
#include "card_face.h"
#include "catalogue.h"
#include "content_index.h"
#include "i18n.h"

extern "C" {
#include "../core/json.h"
#include "../core/png_read.h"
#include "../core/png_write.h"
#include "../shim/lab_chart.h"
#include "../shim/sprite_data.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

// A truecolour picture the test makes (not art): the red grows to the right, the green downward, the blue along the diagonal (thousands of colours).
FaceSource picture(int w, int h, bool clearCorner = false) {
    FaceSource s;
    s.w = w;
    s.h = h;
    s.rgba.resize(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *p = &s.rgba[(static_cast<size_t>(y) * w + x) * 4];
            p[0] = static_cast<uint8_t>(x * 255 / std::max(w - 1, 1));
            p[1] = static_cast<uint8_t>(y * 255 / std::max(h - 1, 1));
            p[2] = static_cast<uint8_t>((x + y) * 255 / std::max(w + h - 2, 1));
            p[3] = clearCorner && x < w / 4 && y < h / 4 ? 0 : 255;
        }
    return s;
}

std::string firstError(const ArtPlan &p) {
    for (const ArtIssue &i : p.issues)
        if (i.error) return i.text;
    return "";
}

bool readFile(const std::string &path, std::vector<uint8_t> &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return true;
}

std::string slurp(const std::string &path) {
    std::vector<uint8_t> b;
    readFile(path, b);
    return std::string(b.begin(), b.end());
}

} // namespace

// The texts compared below are the English ones whatever language the environment has.
struct EnglishScope {
    StudioLang before = i18nLanguage();
    EnglishScope() { i18nSetLanguage(StudioLang::English); }
    ~EnglishScope() { i18nSetLanguage(before); }
};

bool runArtImportTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const EnglishScope english;
    rescan();
    const std::string mod = "training-field";
    if (artModDir(mod).empty()) return fail(err, "the scratch folder has no training-field mod");

    // 1. the rules: what each kind says when the picture does not fit (the texts name what to change)
    {
        ArtRequest r;
        r.mod = mod;
        r.kind = ArtKind::MenuPiece;
        r.key = "stmcrd";
        r.sub = "f000p00";
        r.menuW = 128;
        r.menuH = 96;
        r.fit = false;
        ArtPlan p = artPlan(r, 130, 96);
        if (p.ok || !contains(firstError(p), "128x96 expected, got 130x96")) return fail(err, "a menu piece of 130x96 for a 128x96 piece said: " + firstError(p));
        r.fit = true;
        p = artPlan(r, 130, 96);
        if (!p.ok || p.target.w != 128 || p.target.h != 96) return fail(err, "fitting the menu piece did not give 128x96");
        std::printf("artimport: menu piece, rule: \"%s\"\n", artPlan(ArtRequest{ArtKind::MenuPiece, mod, "stmcrd", "f000p00", 0, 3, 128, 96, false, false}, 130, 96).issues.front().text.c_str());

        ArtRequest pr;
        pr.kind = ArtKind::Portrait;
        pr.mod = mod;
        pr.key = "my-partner";
        pr.cells = 3;
        pr.fit = false;
        if (!artPlan(pr, 96, 32).ok || !artPlan(pr, 96, 32).issues.empty()) return fail(err, "a 96x32 portrait of 3 cells was refused");
        if (!contains(firstError(artPlan(pr, 100, 32)), "96x32 expected, got 100x32")) return fail(err, "the portrait size error does not name the size");
        pr.cells = 9;
        if (!contains(firstError(artPlan(pr, 96, 32)), "1 to 8 cells")) return fail(err, "9 cells were accepted");

        ArtRequest ic;
        ic.kind = ArtKind::Icon;
        ic.mod = mod;
        ic.key = "my-partner";
        ic.fit = false;
        if (!artPlan(ic, 44, 28).ok || !contains(firstError(artPlan(ic, 44, 29)), "44x28 expected, got 44x29")) return fail(err, "the icon rule is not 44x28");

        ArtRequest fs2;
        fs2.kind = ArtKind::FieldSprite;
        fs2.mod = mod;
        fs2.key = "sign";
        fs2.number = 1;
        fs2.fit = false;
        if (!contains(firstError(artPlan(fs2, 300, 200)), "300x200 is too big: at most 256x224") || !artPlan(fs2, 256, 224).ok) return fail(err, "the field sprite size rule is wrong");
        fs2.fit = true;
        const ArtPlan sp = artPlan(fs2, 300, 400);
        if (!sp.ok || sp.target.w > 256 || sp.target.h > 224 || sp.target.w < 100) return fail(err, "fitting a 300x400 field sprite gave " + std::to_string(sp.target.w) + "x" + std::to_string(sp.target.h));

        ArtRequest bg;
        bg.kind = ArtKind::StageBackground;
        bg.mod = mod;
        bg.key = "my-stage";
        bg.fit = false;
        if (!contains(firstError(artPlan(bg, 1000, 700)), "multiples of 128") || !contains(firstError(artPlan(bg, 1000, 700)), "1024x640")) return fail(err, "the background rule says: " + firstError(artPlan(bg, 1000, 700)));
        if (!artPlan(bg, 1024, 768).ok) return fail(err, "1024x768 (48 tiles) was refused");
        if (!contains(firstError(artPlan(bg, 4096, 4096)), "tiles")) return fail(err, "a 1024 tile background was accepted");
        bg.fit = true;
        const ArtPlan bp = artPlan(bg, 4096, 4096);
        if (!bp.ok || (bp.target.w / 128) * (bp.target.h / 128) > 255 || bp.target.w % 128 != 0) return fail(err, "fitting a huge background gave " + std::to_string(bp.target.w) + "x" + std::to_string(bp.target.h));

        ArtRequest ob;
        ob.kind = ArtKind::ObjectPiece;
        ob.mod = mod;
        ob.key = "my-stage";
        ob.sub = "lamp";
        ob.eightBit = true;
        ob.fit = false;
        if (!contains(firstError(artPlan(ob, 200, 100)), "200x100 is too big: at most 128x256")) return fail(err, "the 8-bit object rule is wrong");
        ob.eightBit = false;
        if (!artPlan(ob, 200, 100).ok) return fail(err, "a 200x100 4-bit object piece was refused");

        ArtRequest bad = pr;
        bad.cells = 3;
        bad.key = "Bad Key";
        if (!contains(firstError(artPlan(bad, 96, 32)), "is not valid")) return fail(err, "a bad folder name was accepted");
        bad.key = "";
        if (!contains(firstError(artPlan(bad, 96, 32)), "Write the")) return fail(err, "an empty folder name was accepted");
        ArtRequest tr2;
        tr2.kind = ArtKind::Training;
        tr2.mod = mod;
        tr2.key = "my-partner";
        tr2.sub = "punch";
        tr2.number = 7;
        if (artPlan(tr2, 64, 64).relPath != "partners/my-partner/training/punch/007.png") return fail(err, "the training path is " + artPlan(tr2, 64, 64).relPath);
        std::printf("artimport: rules ok (menu 128x96, portrait cells, icon 44x28, sprite 256x224, background 128 tiles, object 128x256 8-bit, names)\n");
    }

    // 2. every kind: reduce a picture of thousands of colours, write it where the loader reads it and read it back
    struct Case {
        ArtKind kind;
        const char *key, *sub;
        int number, cells, menuW, menuH, srcW, srcH, wantW, wantH, maxColours;
        bool eight;
    };
    const Case cases[] = {
        {ArtKind::Portrait, "art-test", "", 0, 4, 0, 0, 100, 60, 128, 32, 16, false},
        {ArtKind::Icon, "art-test", "", 0, 3, 0, 0, 90, 90, 44, 28, 16, false},
        {ArtKind::FieldSprite, "art-test", "", 5, 3, 0, 0, 40, 48, 40, 48, 16, false},
        {ArtKind::Training, "art-test", "punch", 3, 3, 0, 0, 64, 64, 64, 64, 256, false},
        {ArtKind::CardFace, "art-test", "", 0, 3, 0, 0, 64, 48, 32, 32, 256, false},
        {ArtKind::ObjectPiece, "art-test", "lamp", 0, 3, 0, 0, 30, 60, 30, 60, 16, false},
        {ArtKind::ObjectPiece, "art-test", "lamp8", 0, 3, 0, 0, 300, 100, 128, 42, 256, true},
        {ArtKind::MenuPiece, "stmcrd", "f000p00", 0, 3, 48, 24, 96, 40, 48, 24, 16, false},
        {ArtKind::StageBackground, "art-test", "", 0, 3, 0, 0, 300, 200, 256, 256, 256, false},
        {ArtKind::LabPicture, "art-test", "", 0, 3, 0, 0, 90, 60, 32, 32, 16, false},
    };
    int n = 0;
    for (const Case &c : cases) {
        ArtRequest r;
        r.kind = c.kind;
        r.mod = mod;
        r.key = c.key;
        r.sub = c.sub;
        r.number = c.number;
        r.cells = c.cells;
        r.menuW = c.menuW;
        r.menuH = c.menuH;
        r.eightBit = c.eight;
        r.fit = true;
        ArtPlan plan;
        ArtImage img;
        const FaceSource src = picture(c.srcW, c.srcH);
        const std::string label = artKindInfo(c.kind).id + std::string(c.eight ? "8" : "");
        if (!artImport(r, src, plan, img)) return fail(err, label + ": the import was refused: " + firstError(plan));
        if (img.w != c.wantW || img.h != c.wantH) return fail(err, label + ": the picture is " + std::to_string(img.w) + "x" + std::to_string(img.h) + ", not " + std::to_string(c.wantW) + "x" + std::to_string(c.wantH));
        if (img.colors > c.maxColours) return fail(err, label + ": " + std::to_string(img.colors) + " colours from " + std::to_string(img.sourceColors) + ", the loader holds " + std::to_string(c.maxColours));
        const bool clear0 = c.kind != ArtKind::CardFace && c.kind != ArtKind::StageBackground;
        if (clear0) {
            if (!img.transparent) return fail(err, label + ": colour 0 is not transparent");
            for (uint8_t px : img.px)
                if (px == 0) return fail(err, label + ": an opaque pixel got index 0 (the loader reads it as clear)");
        }
        std::string written, why;
        if (!artWrite(r, plan, img, written, why)) return fail(err, label + ": " + why);
        std::vector<uint8_t> bytes;
        PngImage back{};
        char w[100];
        if (!readFile(written, bytes) || pngReadIndexed(bytes.data(), bytes.size(), &back, w, sizeof w) != 0) return fail(err, label + ": the file cannot be read back");
        const bool ok = back.w == c.wantW && back.h == c.wantH && back.nPal <= c.maxColours && (c.maxColours > 16 || back.depth == 4);
        pngImageFree(&back);
        if (!ok) return fail(err, label + ": the file read back is not what was written");
        std::printf("artimport: %-10s %dx%d -> %dx%d, %d colours (from %d), written %s\n", label.c_str(), c.srcW, c.srcH, img.w, img.h, img.colors, img.sourceColors, plan.relPath.c_str());
        n++;
    }
    // W34j: the lab picture slot's checks (language independent: flags and the game's own words)
    {
        const std::string labFile = artModDir(mod) + "/digimon/art-test/lab.png";
        LabPictureFile f = labPictureCheck(labFile);
        if (!f.present || !f.ok || f.reducedFrom != 0 || f.w != 32 || f.h != 32) return fail(err, "the lab picture the import wrote is not taken by the game's loader as it is");
        if (labPictureCheck(labFile + ".missing").present) return fail(err, "a missing lab picture reads as present");
        ArtRequest r;
        r.kind = ArtKind::LabPicture;
        r.mod = mod;
        r.key = "art-test";
        r.fit = false;
        ArtPlan plan = artPlan(r, 64, 32);
        if (plan.ok || plan.relPath != "digimon/art-test/lab.png") return fail(err, "a 64x32 lab picture is not refused without fitting");
        r.fit = true;
        plan = artPlan(r, 64, 32);
        if (!plan.ok || plan.target.w != 32 || plan.target.h != 32 || plan.target.maxColours != 16 || !plan.target.reserveClear) return fail(err, "a 64x32 lab picture is not offered a cut to 32x32 with 16 colours");
        ArtImage img;
        if (!artImport(r, picture(64, 32), plan, img) || img.w != 32 || img.h != 32 || img.colors > 16) return fail(err, "a 64x32 picture does not come out 32x32 with at most 16 colours");
        // a file that is not 32x32 is refused by the game's own check, with its reason; one with too many colours is taken, reduced
        {
            std::vector<uint8_t> big(64 * 32, 1), rgb(256 * 3, 0), png;
            std::string w;
            ArtImage wrong;
            wrong.w = 64;
            wrong.h = 32;
            wrong.px = big;
            wrong.rgb = {0, 0, 0, 200, 40, 40};
            wrong.transparent = true;
            wrong.colors = 2;
            if (!artEncodePng(wrong, 4, png, w)) return fail(err, "the proof's wrong-size picture cannot be encoded: " + w);
            std::ofstream(labFile + ".wrong", std::ios::binary).write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
            f = labPictureCheck(labFile + ".wrong");
            if (!f.present || f.ok || f.w != 64 || f.why.find("32x32") == std::string::npos) return fail(err, "a 64x32 file is not refused by the game's loader with the size: \"" + f.why + "\"");
            std::remove((labFile + ".wrong").c_str());
        }
        const LabPicture pic = labPictureOf(mod + ":art-test");
        if (pic.source != LabPicture::Mod || pic.rgba.size() != 32 * 32 * 4) return fail(err, "the lab picture of the mod's form is not what the chart draws");
        // W35b: an original form's lab picture is patched by digimon/d<nnn>/lab.png; the chart's click asks for the import of that form
        {
            int origId = 0;
            labChartFrameAt(0, &origId);
            char dkey[16], dref[40];
            std::snprintf(dkey, sizeof dkey, "d%03d", origId);
            std::snprintf(dref, sizeof dref, "dw3:digimon/%d", origId);
            std::error_code ec;
            std::filesystem::create_directories(artModDir(mod) + "/digimon/" + dkey, ec);
            std::filesystem::copy_file(labFile, artModDir(mod) + "/digimon/" + dkey + "/lab.png", std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) return fail(err, "the proof cannot copy the lab picture to an original's folder");
            const std::vector<std::string> targets = artLabFormTargets(mod);
            if (std::find(targets.begin(), targets.end(), dkey) == targets.end()) return fail(err, std::string("the lab picture's targets do not offer the original ") + dkey);
            if (labFormKeyOf(dref, mod) != dkey || labFormKeyOf(mod + ":art-test", mod) != "art-test" || !labFormKeyOf(dref, "").empty() || !labFormKeyOf("other:art-test", mod).empty() || !labFormKeyOf("dw3:digimon/1", mod).empty())
                return fail(err, "the chart's click target of a form is wrong");
            if (labPictureOf(dref, mod).source != LabPicture::Mod || labPictureOf(dref, mod).rgba.size() != 32 * 32 * 4) return fail(err, "an original's patched lab picture is not what the chart draws");
            if (labPictureOf(dref).source == LabPicture::Mod) return fail(err, "an original shows a mod's patch without a mod");
            ArtRequest r2;
            r2.kind = ArtKind::LabPicture;
            r2.mod = mod;
            r2.key = dkey;
            if (artPlan(r2, 32, 32).relPath != std::string("digimon/") + dkey + "/lab.png") return fail(err, "the import's file for an original form is not digimon/d<nnn>/lab.png");
            artEditorShowImport(mod, ArtKind::LabPicture, "", dkey);
            std::string am, ak, as;
            ArtKind kind = ArtKind::Portrait;
            if (!artEditorImportAsked(am, kind, ak, as) || am != mod || kind != ArtKind::LabPicture || ak != dkey) return fail(err, "the click on a chart picture does not ask for the lab picture import of that form");
            std::filesystem::remove_all(artModDir(mod) + "/digimon/" + dkey, ec);
        }
        std::printf("artimport: lab picture: written file taken as it is, 64x32 refused or cut to 32x32 / 16 colours, the chart's picture of the form is the file's\n");
    }
    // W35c: the partner's field sprite frames and the game's loose pictures (the export's images/, the original stage backgrounds among them)
    {
        ArtRequest pf;
        pf.kind = ArtKind::PartnerField;
        pf.mod = mod;
        pf.key = "agumon";
        pf.number = 3;
        pf.fit = true;
        const ArtPlan pp = artPlan(pf, 40, 48);
        if (!pp.ok || pp.relPath != "partners/agumon/field/003.png" || pp.target.maxColours != 16 || !pp.target.reserveClear) return fail(err, "the partner field frame's plan is wrong: " + pp.relPath);
        const std::string data = catalogue().dataDir;
        const std::vector<std::string> list = artGameImages(data);
        if (data.empty() || list.empty()) {
            std::printf("artimport: game pictures: no export here, only the rule is checked\n");
        } else {
            if (std::find(list.begin(), list.end(), "field/stage/s415bg01/00") == list.end()) return fail(err, "the export's list of game pictures lacks the stage background s415bg01/00 (" + std::to_string(list.size()) + " listed)");
            ArtRequest gi;
            gi.kind = ArtKind::GameImage;
            gi.mod = mod;
            gi.key = "field/stage/s415bg01";
            gi.sub = "00";
            gi.fit = true;
            std::string why;
            if (!artGameImageFill(data, gi, why) || gi.menuW != 128 || gi.menuH != 256 || !gi.eightBit) return fail(err, "the original stage background's size and colours were not read from the export: " + why);
            const ArtPlan gp = artPlan(gi, 300, 200);
            if (!gp.ok || gp.relPath != "images/field/stage/s415bg01/00.png" || gp.target.w != 128 || gp.target.h != 256 || gp.target.maxColours != 256) return fail(err, "the game picture's plan is wrong: " + gp.relPath);
            ArtImage gimg;
            ArtPlan plan2;
            if (!artImport(gi, picture(300, 200), plan2, gimg) || gimg.w != 128 || gimg.h != 256) return fail(err, "a picture does not come out at the original's size");
            std::string written;
            if (!artWrite(gi, plan2, gimg, written, why)) return fail(err, "the game picture was not written: " + why);
            std::vector<uint8_t> bytes2;
            {
                std::ifstream in(artModDir(mod) + "/images/field/stage/s415bg01/00.png", std::ios::binary);
                bytes2.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            PngImage back2;
            char why3[200];
            if (pngReadIndexed(bytes2.data(), bytes2.size(), &back2, why3, sizeof why3) != 0 || back2.w != 128 || back2.h != 256 || back2.nPal > 256) return fail(err, "the written game picture is not what the loader takes");
            pngImageFree(&back2);
            std::remove((artModDir(mod) + "/images/field/stage/s415bg01/00.png").c_str());
            gi.sub = "";
            if (artPlan(gi, 128, 256).ok) return fail(err, "a game picture without a name was accepted");
            ArtRequest bad = gi;
            bad.key = "../../etc";
            bad.sub = "x";
            if (artPlan(bad, 128, 256).ok) return fail(err, "a game picture path with .. was accepted");
            std::printf("artimport: game pictures: %zu listed, s415bg01/00 is 128x256 with 256 colours, a picture is cut to it and written as images/field/stage/s415bg01/00.png, a partner field frame goes to partners/<key>/field/<NNN>.png\n", list.size());
        }
    }
    // a picture with transparency keeps it (kinds that do not reserve colour 0 too)
    {
        ArtRequest r;
        r.kind = ArtKind::CardFace;
        r.mod = mod;
        r.key = "art-test";
        ArtPlan plan;
        ArtImage img;
        if (!artImport(r, picture(32, 32, true), plan, img) || !img.transparent || img.px[0] != 0 || img.px[31 * 32 + 31] == 0) return fail(err, "a transparent corner was not kept on the card face");
    }
    // the card face goes through the same reducer the card form uses
    {
        CardFace old;
        ArtImage now;
        std::string why;
        const FaceSource src = picture(64, 64);
        ArtTarget t;
        t.w = t.h = 32;
        if (!cardFaceReduce(src, old, why) || !artReduce(src, t, now, why) || old.px != now.px || old.rgb != now.rgb || old.colors != now.colors) return fail(err, "the card form's reducer and the art reducer differ");
        std::printf("artimport: the card face reducer is the art reducer (same %d colours, same pixels)\n", now.colors);
    }

    // 3. the sprite.json editor: add a frame (a picture imported with the field sprite kind), a step, save; the game's parser takes the folder and the sets stay
    const std::string spriteDir = artModDir(mod) + "/sprites/sign";
    {
        AnimDoc d;
        std::string why;
        if (!d.open(AnimFormat::Sprite, spriteDir, why)) return fail(err, "open sprite: " + why);
        if (d.frames.size() != 1 || d.clips.size() != 1 || !d.problems().empty()) return fail(err, "the sign sprite does not open clean: " + (d.problems().empty() ? std::string("frames/clips") : d.problems()[0]));
        ArtRequest r;
        r.kind = ArtKind::FieldSprite;
        r.mod = mod;
        r.key = "sign";
        r.number = 1;
        ArtPlan plan;
        ArtImage img;
        if (!artImport(r, picture(32, 40), plan, img)) return fail(err, "sign frame: " + firstError(plan));
        std::string written;
        if (!artWrite(r, plan, img, written, why)) return fail(err, "sign frame: " + why);
        const ExtJson *setsBefore = nullptr;
        ExtJson before;
        const std::string textBefore = slurp(spriteDir + "/sprite.json");
        if (extJsonParse(reinterpret_cast<const uint8_t *>(textBefore.data()), textBefore.size(), &before) != 0) return fail(err, "sprite.json does not parse");
        setsBefore = extJsonGet(&before, "sets");
        const int setCount = setsBefore != nullptr ? setsBefore->n : -1;
        extJsonFree(&before);
        AnimFrameRef f;
        f.id = d.nextFrameId();
        f.image = "001.png";
        d.frames.push_back(f);
        d.clips[0].steps[0].time = 30;
        AnimStep s;
        s.frame = f.id;
        s.time = 30;
        s.x = -16;
        s.y = -36;
        d.clips[0].steps.push_back(s);
        d.touch();
        if (!d.save(why)) return fail(err, "save sprite: " + why);
        if (!d.loaderNote().empty()) return fail(err, "the game's parser says of the saved sprite: " + d.loaderNote());
        AnimDoc again;
        if (!again.open(AnimFormat::Sprite, spriteDir, why) || again.frames.size() != 2 || again.clips[0].steps.size() != 2 || again.clips[0].steps[1].frame != f.id || again.ticks(again.clips[0]) != 60)
            return fail(err, "the saved sprite did not come back as written");
        ExtJson after;
        const std::string textAfter = slurp(spriteDir + "/sprite.json");
        if (extJsonParse(reinterpret_cast<const uint8_t *>(textAfter.data()), textAfter.size(), &after) != 0) return fail(err, "the saved sprite.json does not parse");
        const ExtJson *setsAfter = extJsonGet(&after, "sets");
        const bool kept = setsAfter != nullptr && setsAfter->n == setCount && extJsonGet(&after, "source") != nullptr && extJsonGet(&after, "set_table") != nullptr;
        const ExtJson *anim0 = extJsonGet(extJsonGet(&after, "animations") != nullptr ? &extJsonGet(&after, "animations")->v[0] : nullptr, "ticks");
        const bool ticksOk = anim0 != nullptr && static_cast<int>(anim0->num) == 60;
        extJsonFree(&after);
        if (!kept) return fail(err, "saving the sprite lost members the form does not edit (sets, source)");
        if (!ticksOk) return fail(err, "the informative \"ticks\" of the animation was not updated");
        // a step the loader would refuse is refused before writing
        AnimStep bad = again.clips[0].steps[0];
        bad.time = 0;
        if (!contains(again.stepProblem(bad), "1 or more")) return fail(err, "a sprite step of time 0 was accepted: " + again.stepProblem(bad));
        bad.time = 5;
        bad.frame = 99;
        if (!contains(again.stepProblem(bad), "frame 99 is not in the frame list")) return fail(err, "a step naming a missing frame was accepted");
        again.clips[0].steps[0].time = 0;
        again.touch();
        if (again.save(why) || !contains(why, "1 or more")) return fail(err, "saving a step of time 0 was not refused with the reason: " + why);
        std::printf("artimport: sprite editor: 2 frames, 2 steps, 60 ticks saved, the game's parser took the folder, %d sets kept; time 0 refused (\"%s\")\n", setCount, why.c_str());
    }

    // 4. the gym training editor on a copy of betamon's punch: change a time, add a step, save; ptParse and ptBuild take the folder
    {
        const std::string dir = artModDir("betamon-pack") + "/partners/betamon/training/punch";
        AnimDoc d;
        std::string why;
        if (!d.open(AnimFormat::Training, dir, why)) return fail(err, "open training: " + why);
        if (d.clips.empty() || d.frames.empty() || !d.problems().empty()) return fail(err, "the punch training does not open clean");
        AnimClip &c = d.clips[0];
        const size_t steps = c.steps.size();
        const int ticks = d.ticks(c);
        c.steps[0].time = std::min(255, c.steps[0].time + 1);
        c.steps.push_back(c.steps.back());
        d.touch();
        if (!d.save(why)) return fail(err, "save training: " + why);
        if (!d.loaderNote().empty()) return fail(err, "the game's training parser says: " + d.loaderNote());
        AnimDoc again;
        if (!again.open(AnimFormat::Training, dir, why) || again.clips[0].steps.size() != steps + 1) return fail(err, "the saved training did not come back as written");
        AnimStep bad = again.clips[0].steps[0];
        bad.time = 300;
        if (!contains(again.stepProblem(bad), "0 to 255")) return fail(err, "a training step of 300 ticks was accepted: " + again.stepProblem(bad));
        std::printf("artimport: training editor: animation %d %zu -> %zu steps, %d -> %d ticks, the game's parser (ptParse + ptBuild) took the folder; 300 ticks refused\n", again.clips[0].id, steps, steps + 1, ticks, again.ticks(again.clips[0]));
    }

    // 6. W5b: the original's picture beside the mod's, menu piece sizes from the export's menu.json, a new sprite.json from nothing
    {
        const fs::path user = fs::path(artModDir(mod)).parent_path().parent_path();
        const fs::path data = user / "w5b-data"; // a small export of our own (never the player's): same layout as `<data>/` of the real export
        std::error_code ec;
        fs::remove_all(data, ec);
        fs::create_directories(data / "partners/zz-orig", ec);
        fs::create_directories(data / "menus/zzscreen", ec);
        // an "original" portrait: the picture the first section of this proof wrote for art-test (96..128 wide strip)
        const std::string wrote = artModDir(mod) + "/partners/art-test/portrait.png";
        if (!fs::exists(wrote)) return fail(err, "section 2 did not leave the art-test portrait to use as an original");
        fs::copy_file(wrote, data / "partners/zz-orig/portrait.png", fs::copy_options::overwrite_existing, ec);
        ArtRequest r;
        r.kind = ArtKind::Portrait;
        r.mod = mod;
        r.key = "zz-orig";
        r.cells = 4;
        const ArtPlan p = artPlan(r, 128, 32);
        const std::string orig = artOriginalFile(data.string(), p.relPath);
        if (orig != (data / "partners/zz-orig/portrait.png").string()) return fail(err, "the original of " + p.relPath + " was not found: \"" + orig + "\"");
        r.key = "zz-new";
        if (!artOriginalFile(data.string(), artPlan(r, 128, 32).relPath).empty()) return fail(err, "a partner the export lacks got an original picture");
        if (!artOriginalFile("", p.relPath).empty() || !artOriginalFile(data.string(), "").empty()) return fail(err, "an original was found without a data folder or a path");
        // every kind maps to the export's own layout: its relPath is the export's path
        const struct {
            ArtKind kind;
            const char *key, *sub, *want;
        } layout[] = {
            {ArtKind::Icon, "zz", "", "partners/zz/icon.png"},          {ArtKind::FieldSprite, "zz", "", "sprites/zz/000.png"},
            {ArtKind::Training, "zz", "punch", "partners/zz/training/punch/000.png"}, {ArtKind::CardFace, "zz", "", "cards/zz/face.png"},
            {ArtKind::ObjectPiece, "zz", "lamp", "stages/zz/objects/lamp.png"}, {ArtKind::MenuPiece, "zz", "f000p00", "menus/zz/f000p00.png"},
            {ArtKind::StageBackground, "zz", "", "stages/zz/background.png"},
        };
        for (const auto &l : layout) {
            ArtRequest q;
            q.kind = l.kind;
            q.mod = mod;
            q.key = l.key;
            q.sub = l.sub;
            q.menuW = q.menuH = 8;
            const ArtPlan lp = artPlan(q, 8, 8);
            fs::create_directories((data / l.want).parent_path(), ec);
            std::ofstream((data / l.want).string(), std::ios::binary) << "x";
            if (lp.relPath != l.want || artOriginalFile(data.string(), lp.relPath) != (data / l.want).string()) return fail(err, std::string(artKindInfo(l.kind).id) + ": the original is not at " + l.want);
        }
        std::printf("artimport: original beside the mod's: found %s, a new partner has none, 8 kinds map to the export's layout\n", p.relPath.c_str());

        // the menu pieces: a menu.json as menu_export.c writes it (a null file has no PNG)
        {
            std::ofstream mj((data / "menus/zzscreen/menu.json").string());
            mj << "{\"format\": \"menus-menu-v1\", \"name\": \"zzscreen\", \"pieces\": ["
                  "{\"file\": \"f000p00.png\", \"page\": 1, \"u\": 0, \"v\": 0, \"w\": 48, \"h\": 24, \"mode\": \"4bit\"},"
                  "{\"file\": \"f001p00.png\", \"page\": 1, \"u\": 0, \"v\": 0, \"w\": 64, \"h\": 32, \"mode\": \"8bit\"},"
                  "{\"file\": null, \"page\": 1, \"u\": 0, \"v\": 0, \"w\": 8, \"h\": 8, \"mode\": \"4bit\"}]}\n";
        }
        const std::vector<std::string> screens = artMenuScreens(data.string());
        if (screens.size() != 1 || screens[0] != "zzscreen") return fail(err, "the menu screens of the export are not [zzscreen]");
        std::vector<ArtMenuPiece> pieces;
        std::string why;
        if (!artMenuPieces(data.string(), "zzscreen", pieces, why) || pieces.size() != 2 || pieces[0].file != "f000p00.png" || pieces[0].w != 48 || pieces[0].h != 24 || pieces[0].eightBit || !pieces[1].eightBit || pieces[1].w != 64)
            return fail(err, "the pieces of zzscreen were read wrong: " + why);
        if (artMenuPieces(data.string(), "nonexistent", pieces, why) || why.empty()) return fail(err, "a screen the export lacks was accepted");
        ArtRequest m;
        m.kind = ArtKind::MenuPiece;
        m.mod = mod;
        m.key = "zzscreen";
        m.sub = "f001p00";
        if (!artMenuFill(data.string(), m, why) || m.menuW != 64 || m.menuH != 32 || !m.eightBit) return fail(err, "artMenuFill did not take 64x32 8-bit from menu.json: " + why);
        m.sub = "f000p00";
        if (!artMenuFill(data.string(), m, why) || m.menuW != 48 || m.menuH != 24 || m.eightBit) return fail(err, "artMenuFill did not take 48x24 4-bit from menu.json");
        // the size flows into the rule: a 50x24 picture for the 48x24 piece says so
        m.fit = false;
        if (!contains(firstError(artPlan(m, 50, 24)), "48x24 expected, got 50x24")) return fail(err, "the menu rule does not use the size of menu.json: " + firstError(artPlan(m, 50, 24)));
        ArtRequest keep = m;
        keep.sub = "f009p00";
        if (artMenuFill(data.string(), keep, why) || !contains(why, "f009p00") || keep.menuW != 48) return fail(err, "an unknown piece was filled or the reason does not name it: " + why);
        const std::string unknownWhy = why;
        keep.sub = "";
        if (artMenuFill(data.string(), keep, why)) return fail(err, "an empty piece name was filled");
        std::printf("artimport: menu sizes from menu.json: zzscreen f000p00 48x24 4-bit, f001p00 64x32 8-bit, null piece skipped, unknown piece \"%s\"\n", unknownWhy.c_str());
        // the player's real export, when this machine has it (the same reads on the game's own menus)
        const std::string real = catalogue().dataDir;
        if (!real.empty() && fs::exists(fs::path(real) / "menus/stmcrd/menu.json")) {
            ArtRequest s;
            s.kind = ArtKind::MenuPiece;
            s.key = "stmcrd";
            s.sub = "f000p00";
            if (!artMenuFill(real, s, why) || s.menuW != 32 || s.menuH != 32 || s.eightBit) return fail(err, "the real stmcrd f000p00 is not 32x32 4-bit: " + why);
            if (artMenuScreens(real).size() < 5) return fail(err, "the real export lists fewer than 5 menu screens");
            ArtRequest po;
            po.kind = ArtKind::Portrait;
            po.key = "agumon";
            po.cells = 3;
            const std::string path = artOriginalFile(real, artPlan(po, 96, 32).relPath);
            std::printf("artimport: the player's export: stmcrd f000p00 32x32 4-bit, %zu screens, agumon portrait %s\n", artMenuScreens(real).size(), path.empty() ? "(none)" : "found");
        } else std::printf("artimport: no exported data on this machine: the real-export checks were skipped\n");
        fs::remove_all(data, ec);

        // a new sprite.json from nothing: two frames imported with the field sprite kind, no sprite.json yet
        const std::string brand = artModDir(mod) + "/sprites/brand-new";
        fs::remove_all(brand, ec);
        for (int i = 0; i < 2; i++) {
            ArtRequest f;
            f.kind = ArtKind::FieldSprite;
            f.mod = mod;
            f.key = "brand-new";
            f.number = i;
            ArtPlan fp;
            ArtImage fi;
            std::string written;
            if (!artImport(f, picture(32 + 8 * i, 40), fp, fi) || !artWrite(f, fp, fi, written, why)) return fail(err, "brand-new frame: " + why);
        }
        if (animNewSprite(brand + "/missing", why) || why.empty()) return fail(err, "a sprite folder that does not exist was accepted");
        const std::vector<std::string> cand = animSpriteCandidates(artModDir(mod));
        if (std::find(cand.begin(), cand.end(), "brand-new") == cand.end() || std::find(cand.begin(), cand.end(), "sign") != cand.end()) return fail(err, "the candidates for a new sprite.json are wrong (brand-new yes, sign no)");
        if (!animNewSprite(brand, why)) return fail(err, "new sprite.json: " + why);
        {
            AnimDoc d;
            if (!d.open(AnimFormat::Sprite, brand, why) || d.frames.size() != 2 || d.clips.size() != 1 || d.clips[0].steps.size() != 2 || !d.clips[0].loop || !d.problems().empty())
                return fail(err, "the new sprite.json does not open as 2 frames, 1 looping animation of 2 steps: " + why);
            if (d.clips[0].steps[0].x != -16 || d.clips[0].steps[0].y != -40 || d.clips[0].steps[1].x != -20) return fail(err, "the steps do not put the feet at the tile (x = -w/2, y = -h)");
            if (d.clips[0].id == d.frames[0].id || d.clips[0].id == d.frames[1].id) return fail(err, "the animation id repeats a frame id");
            // the game's own loader takes it and keeps the four poses
            SprBank *bank = sprBankNew();
            SprInfo info{};
            char w[200] = "";
            const int rc = sprBankAddDir(bank, brand.c_str(), &info, w, sizeof w);
            sprBankFree(bank);
            if (rc != 0 || info.frames != 2 || info.anims != 1 || info.sets != 4) return fail(err, std::string("the game's loader does not take the new sprite.json (2 frames, 1 animation, 4 sets): ") + w);
            std::printf("artimport: new sprite.json: 2 frames, 1 animation of 2 steps, %d sets, sprBankAddDir took the folder\n", info.sets);
        }
        if (animNewSprite(brand, why) || !contains(why, "already")) return fail(err, "an existing sprite.json was overwritten or the refusal is unclear: " + why);
        const std::vector<std::string> cand2 = animSpriteCandidates(artModDir(mod));
        if (std::find(cand2.begin(), cand2.end(), "brand-new") != cand2.end()) return fail(err, "a folder with a sprite.json is still a candidate");
        // no pictures: nothing to make; a picture the game's loader refuses (17+ colours): the file is not left behind
        const std::string empty = artModDir(mod) + "/sprites/empty-one";
        fs::create_directories(empty, ec);
        if (animNewSprite(empty, why) || !contains(why, "no pictures") || fs::exists(empty + "/sprite.json")) return fail(err, "a folder without pictures: " + why);
        {
            const std::string many = artModDir(mod) + "/sprites/too-many";
            fs::create_directories(many, ec);
            ArtRequest f;
            f.kind = ArtKind::CardFace;
            f.mod = mod;
            f.key = "x";
            ArtPlan fp;
            ArtImage fi;
            std::vector<uint8_t> png;
            if (!artImport(f, picture(32, 32), fp, fi) || fi.colors <= 16 || !artEncodePng(fi, 8, png, why)) return fail(err, "could not make a picture of more than 16 colours");
            std::ofstream(many + "/000.png", std::ios::binary).write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
            if (animNewSprite(many, why) || !contains(why, "more than 16 colours") || fs::exists(many + "/sprite.json")) return fail(err, "a 256-colour frame was accepted or left a file: " + why);
            std::printf("artimport: new sprite.json refused: no pictures (\"%s\"), too many colours (\"%s\")\n", "no pictures", why.c_str());
            fs::remove_all(many, ec);
        }
        fs::remove_all(empty, ec);
    }

    // 5. the browser offers New art
    if (!contentNewReason(ContentType::Art).empty()) return fail(err, "New art is still off: " + contentNewReason(ContentType::Art));
    (void)b;
    std::printf("artimport: %d files written and read back; New art is on\n", n);
    std::printf("studio: art import script ok\n");
    return true;
}
