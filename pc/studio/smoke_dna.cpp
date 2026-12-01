// The headless proof of the Pair / DNA panel's model; see smoke_dna.h.
#include "smoke_dna.h"

#include <cstdio>
#include <filesystem>

#include "dna_model.h"
#include "dna_shots.h"
#include "i18n.h"
#include "process_launch.h"
#include "records_model.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

const DnaPair *pairWith(const DnaView &v, const std::string &form, const std::string &other) {
    const auto it = v.pairs.find(form);
    if (it == v.pairs.end()) return nullptr;
    for (const DnaPair &p : it->second)
        if (p.other == other) return &p;
    return nullptr;
}

std::string envOf(const std::vector<std::pair<std::string, std::string>> &env, const std::string &name) {
    for (const auto &e : env)
        if (e.first == name) return e.second;
    return "<unset>";
}

bool hasFraming(const DnaDoc &d, const std::string &key, int up, int back) {
    for (const DnaDoc::Rec &r : d.records())
        if (r.key == key) return r.up == up && r.back == back;
    return false;
}

} // namespace

bool runDnaTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    const std::string mod = "betamon-pack", sea = mod + ":seadramon", ex = "dw3:digimon/259", sting = "dw3:digimon/260";
    std::string why;
    RecordDoc probe;
    std::printf("dna: the loader %s the disc's files\n", probe.hasDisc() ? "has" : "does NOT have");

    // 1. what the forms pair with, both directions, the game's own pairs read only
    DnaView v = dnaView({sea, ex, sting});
    const DnaPair *fwd = pairWith(v, sea, ex), *back = pairWith(v, ex, sea), *orig = pairWith(v, ex, sting);
    if (fwd == nullptr || back == nullptr) return fail(err, "the record of the betamon-pack is not listed in both directions (Seadramon + ExVeemon)");
    if (fwd->original || fwd->record != mod + ":river-dragon" || fwd->tech != mod + ":torrent-dragon" || fwd->mp != 100 || back->tech != fwd->tech)
        return fail(err, "the record's technique or MP is not what dna.json says: " + fwd->tech);
    if (fwd->takes != sting || !back->takes.empty()) return fail(err, "Seadramon should take the place of Stingmon in ExVeemon's pair (and ExVeemon none): " + fwd->takes + " / " + back->takes);
    if (probe.hasDisc() && fwd->digimon != "dw3:digimon/254") return fail(err, "with no result named, the pair's own comes out (Paildramon): " + fwd->digimon);
    if (orig == nullptr || !orig->original || !orig->record.empty() || orig->tech != "dw3:tech/374") return fail(err, "ExVeemon's own pair with Stingmon (technique 374) is not listed as the game's, read only");
    std::printf("dna: Seadramon takes Stingmon's place next to ExVeemon -> %s (%s, MP %d) both ways; the game's own ExVeemon + Stingmon (%s) is listed read only%s\n", fwd->digimon.c_str(), fwd->tech.c_str(), fwd->mp, orig->tech.c_str(),
                orig->digimon.empty() ? "" : (", it brings out " + orig->digimon).c_str());
    for (const std::string &l : v.problems) std::printf("dna: loader line: %s\n", l.c_str());
    if (!v.problems.empty()) return fail(err, "the betamon-pack's dna.json has a loader problem: " + v.problems[0]);

    // 2. the editor's flow: pick the game's pair, then which form the new one replaces; the records, refused in words, edit, remove
    if (v.scenes.size() != 11) return fail(err, "the game's pairs the editor builds on are not 11: " + std::to_string(v.scenes.size()));
    const std::string hook = "dw3:digimon/387", imp = "dw3:digimon/5", grizz = "dw3:digimon/388", mega = mod + ":megaseadramon"; // imp: Greymon, the form of Hookmon's pair that stays
    DnaDoc doc;
    if (!doc.open(mod, why) || doc.records().size() != 4) return fail(err, "open the mod's dna.json: " + why);
    DnaDoc::Rec r;
    r.key = "second";
    r.tech = mod + ":torrent-dragon";
    // the pair of Hookmon (387) and Greymon (5), both champions: Seadramon (a champion) replaces Hookmon, Greymon stays (the pair's first form is 387)
    if (!dnaRecordFor(v, hook, true, sea, r, why) || r.a != sea || r.b != imp) return fail(err, "the flow did not build {new form, form that stays}: " + r.a + " / " + r.b + " " + why);
    if (!doc.check(r).empty()) return fail(err, "a record built through the flow was refused: " + doc.check(r));
    DnaDoc::Rec other;
    if (!dnaRecordFor(v, hook, false, sea, other, why) || other.b != hook) return fail(err, "replacing the second form should keep the first (Hookmon): " + other.b);
    DnaDoc::Rec bad = r;
    if (dnaRecordFor(v, hook, true, grizz, bad, why) || why.empty()) return fail(err, "an original of another pair (Grizzmon) was accepted as the new form: it would sit in a foreign slot");
    if (dnaRecordFor(v, "dw3:digimon/1", false, sea, bad, why) || why.empty()) return fail(err, "a pair the game does not have was accepted");
    if (dnaPairOf(v, grizz) == nullptr || dnaPairOf(v, sea) != nullptr) return fail(err, "dnaPairOf should know Grizzmon's pair and not Seadramon's");
    bad = r;
    bad.a = grizz; // written by hand: two forms of the game's pairs, each of another one: the loader's words
    if (!contains(doc.check(bad), "both belong to the game's own pairs")) return fail(err, "an original in a foreign slot was not refused in words: " + doc.check(bad));
    bad.a = hook; // the game's own pair (Hookmon + Greymon)
    if (!contains(doc.check(bad), "pair of the game already")) return fail(err, "the game's own pair was not refused in words: " + doc.check(bad));
    bad = r;
    bad.a = mod + ":megaseadramon"; // neither form is a form of a game pair
    bad.b = sea;
    if (!contains(doc.check(bad), "neither")) return fail(err, "two forms of no pair were not refused in words: " + doc.check(bad));
    // the stage: a pair joins two forms of one stage, so the new form must be the stage of the form it replaces (Seadramon champion, MegaSeadramon ultimate, in the game's data)
    bad = r;
    if (!dnaRecordFor(v, "dw3:digimon/148", false, sea, bad, why)) return fail(err, "the flow should build Seadramon in Seraphimon's place (the stage is checked by the loader): " + why); // Imperialdramon + Seraphimon (megas)
    if (!contains(doc.check(bad), "the new form must be the same stage as the form it replaces") || !contains(doc.check(bad), "is Champion") || !contains(doc.check(bad), "is Mega"))
        return fail(err, "a champion in a mega's place was not refused with both stages in words: " + doc.check(bad));
    bad = r;
    bad.a = mega; // an ultimate in Hookmon's (champion) place
    if (!contains(doc.check(bad), "is Ultimate") || !contains(doc.check(bad), "is Champion")) return fail(err, "an ultimate in a champion's place was not refused with both stages in words: " + doc.check(bad));
    DnaDoc::Rec ok;
    ok.key = "gargomon";
    ok.tech = mod + ":tidal-cannon";
    if (!dnaRecordFor(v, "dw3:digimon/368", true, mega, ok, why) || !doc.check(ok).empty()) return fail(err, "an ultimate in an ultimate's place (WarGrowlmon + Digitamamon) was refused: " + doc.check(ok));
    bad = r;
    bad.tech = "dw3:tech/7";
    if (!contains(doc.check(bad), "not 12")) return fail(err, "a technique with another animation is not refused with its reason: " + doc.check(bad));
    bad = r;
    bad.up = 101;
    if (!contains(doc.check(bad), "framing")) return fail(err, "a framing out of range is not refused: " + doc.check(bad));
    if (probe.hasDisc()) {
        bad = r;
        bad.digimon = "dw3:digimon/148"; // Imperialdramon has no motion 56: the animation would play garbage
        if (!contains(doc.check(bad), "motion 56")) return fail(err, "a Digimon without motion 56 is not refused with its slot: " + doc.check(bad));
        bad.digimon = "dw3:digimon/59"; // a result of its own is fine when it animates
        if (!doc.check(bad).empty()) return fail(err, "a record with its own result was refused: " + doc.check(bad));
    }
    bad = r;
    bad.a = bad.b;
    if (!contains(doc.check(bad), "same form")) return fail(err, "a pair of a form with itself is not refused: " + doc.check(bad));
    bad = r;
    bad.key = "Bad Key";
    if (doc.set(bad, why) || why.empty()) return fail(err, "a key with capitals was accepted");
    if (!doc.set(r, why) || !doc.changed() || !doc.save(why) || doc.changed()) return fail(err, "add and save: " + why);
    DnaDoc again;
    if (!again.open(mod, why) || again.records().size() != 5) return fail(err, "the saved record is not read back");
    v = dnaView({sea, imp});
    if (pairWith(v, sea, imp) == nullptr || pairWith(v, imp, sea) == nullptr) return fail(err, "the new pair is not listed from either form");
    // the framing round-trips: the file, the loader and the editor's own reading
    r.up = 12;
    r.back = -7;
    if (!again.set(r, why) || !again.save(why) || again.records().size() != 5) return fail(err, "edit the record: " + why);
    v = dnaView({sea});
    const DnaPair *framed = pairWith(v, sea, imp);
    if (framed == nullptr || framed->up != 12 || framed->back != -7) return fail(err, "the loader does not give back the framing written");
    DnaDoc third;
    if (!third.open(mod, why)) return fail(err, "reopen: " + why);
    bool seen = false;
    for (const DnaDoc::Rec &x : third.records()) seen = seen || (x.key == "second" && x.up == 12 && x.back == -7);
    if (!seen) return fail(err, "the framing is not read back from the file");
    r.up = r.back = 0; // automatic again: no "framing" key
    if (!third.set(r, why) || !third.save(why)) return fail(err, "reset the framing: " + why);
    again.open(mod, why);
    for (const DnaDoc::Rec &x : again.records())
        if (x.key == "second" && (x.up != 0 || x.back != 0)) return fail(err, "the framing was not reset to automatic");
    if (contains(recordReadFile(again.file()), "framing\": {\n      \"up\": 12")) return fail(err, "the reset framing is still in the file");
    again.remove("second");
    if (!again.save(why)) return fail(err, "remove: " + why);
    v = dnaView({sea});
    if (pairWith(v, sea, imp) != nullptr || pairWith(v, sea, ex) == nullptr) return fail(err, "after removing it only the original record stays");
    std::printf("dna: a record built through the editor's flow is valid; an original of another pair as the new form is refused (flow and loader), two forms of no pair, the game's own pair, a wrong technique and a bad framing refused in words; framing round-trips; added, edited, removed\n");

    // 3. the browser lists the pair under Partners
    rescan();
    if (contentAt(b.content, ContentType::Partner, mod, mod + ":river-dragon") != nullptr) return fail(err, "the browser lists a DNA pair: the pairs are in the partner's document");
    std::printf("dna: the browser lists no DNA pair (they are the \"Pair / DNA\" tab of the partner)\n");

    // 4. the five blast forms of a form of the mod
    const std::array<std::string, 5> blast = {sea, sea, ex, ex, sting};
    if (!dnaSetBlast(mod, "seadramon", blast, why)) return fail(err, "set the blast forms: " + why);
    v = dnaView({sea});
    if (v.blast[sea] != blast) return fail(err, "the loader does not give back the blast forms written");
    std::array<std::string, 5> half = blast;
    half[2].clear();
    if (dnaSetBlast(mod, "seadramon", half, why) || why.empty()) return fail(err, "four blast forms were accepted"); // the reason is in the Studio's language: only its presence is checked
    if (!dnaSetBlast(mod, "seadramon", {}, why)) return fail(err, "clear the blast forms: " + why);
    std::printf("dna: blastForms written (five tiers, %s .. %s), read back from the loader, four of five refused, then cleared\n", dnaBlastTierWord(0).c_str(), dnaBlastTierWord(4).c_str());

    // 5. the command that plays the animation in the game
    DnaPlay play;
    if (!dnaPlayCommand(sea, ex, mod + ":torrent-dragon", "/x/boot", "/d/disc.bin", play, why) || play.args != std::vector<std::string>{"/x/boot", "/d/disc.bin", "--preview-technique"}) return fail(err, "the play command is not `boot <disc> --preview-technique`");
    bool fighter = false, dna = false, tech = false;
    for (const auto &e : play.env) {
        fighter = fighter || (e.first == "DW3_PREVIEW_FIGHTER" && e.second == sea);
        dna = dna || (e.first == "DW3_PREVIEW_DNA" && e.second == ex);
        tech = tech || (e.first == "DW3_PREVIEW_TECH" && e.second == mod + ":torrent-dragon");
    }
    if (!fighter || !dna || !tech) return fail(err, "the play command lacks DW3_PREVIEW_FIGHTER / DNA / TECH");
    {
        DnaPlay fast;
        std::string w2;
        bool speed = dnaPlayCommand(sea, ex, mod + ":torrent-dragon", "/x/boot", "/d/disc.bin", fast, w2, 3);
        bool got = false, normal = false;
        for (const auto &e : fast.env) got = got || (e.first == "DW3_PREVIEW_SPEED" && e.second == "3");
        for (const auto &e : play.env) normal = normal || (e.first == "DW3_PREVIEW_SPEED" && e.second == "normal");
        if (!speed || !got || !normal) return fail(err, "Test this DNA passes the chosen speed as DW3_PREVIEW_SPEED (normal by default)");
    }
    if (dnaPlayCommand(sea, ex, mod + ":torrent-dragon", "/x/boot", "", play, why) || why.empty()) return fail(err, "without a disc nothing starts, and it says why");
    std::printf("dna: Test this DNA builds `boot <disc> --preview-technique` with DW3_PREVIEW_FIGHTER=%s, DW3_PREVIEW_DNA=%s, DW3_PREVIEW_TECH; no disc is refused with a reason\n", sea.c_str(), ex.c_str());

    // 6. the framing is read only until it is edited: a draft writes nothing, Cancel drops it, Recommended goes back to what the file held when it was opened, Save writes
    {
        const std::string key = "river-dragon";
        DnaDoc d;
        if (!d.open(mod, why) || !hasFraming(d, key, -30, 200)) return fail(err, "river-dragon should carry the framing the pack ships with (-30 / 200): " + why);
        const std::string before = recordReadFile(d.file());
        FramingDraft fd;
        if (fd.editing || !fd.begin(d, key) || !fd.editing || fd.up != -30 || fd.back != 200 || fd.shippedUp != -30 || fd.shippedBack != 200) return fail(err, "Edit framing does not start from the saved values");
        fd.up = 5; // the sliders move the draft only
        fd.back = 7;
        DnaDoc disk;
        if (!fd.dirty() || recordReadFile(d.file()) != before || !disk.open(mod, why) || !hasFraming(disk, key, -30, 200) || !hasFraming(d, key, -30, 200)) return fail(err, "moving the sliders wrote or changed something before Save");
        fd.cancel();
        if (fd.editing || fd.dirty() || recordReadFile(d.file()) != before || !hasFraming(d, key, -30, 200)) return fail(err, "Cancel did not leave the record and the file as they were");
        fd.begin(d, key);
        fd.automatic();
        if (fd.up != 0 || fd.back != 0 || !fd.dirty()) return fail(err, "Automatic is not 0 / 0");
        fd.recommended();
        if (fd.up != -30 || fd.back != 200 || fd.dirty()) return fail(err, "Recommended did not restore the value the file held when it was opened");
        fd.up = 101; // out of range: refused in words, the file stays
        if (fd.save(d, key, why) || why.empty() || !fd.editing || recordReadFile(d.file()) != before) return fail(err, "an out of range framing was saved or not refused in words");
        fd.up = -10;
        fd.back = 50;
        if (!fd.save(d, key, why) || fd.editing || fd.dirty() || fd.savedUp != -10) return fail(err, "Save failed: " + why);
        DnaDoc saved;
        if (!saved.open(mod, why) || !hasFraming(saved, key, -10, 50)) return fail(err, "Save did not reach the file");
        fd.begin(d, key); // the same session: "Recommended" is still what the file held when it was opened
        fd.recommended();
        if (fd.up != -30 || fd.back != 200 || !fd.save(d, key, why)) return fail(err, "Recommended after a Save did not go back to the opened value: " + why);
        DnaDoc back;
        if (!back.open(mod, why) || !hasFraming(back, key, -30, 200)) return fail(err, "the recommended framing did not reach the file");
        std::printf("dna: framing is read only until edited; sliders write nothing, Cancel drops the draft, Recommended restores -30/200 (the value at open), Automatic is 0/0, Save writes, out of range refused\n");

        // the reference pictures: the runs the Studio starts (nothing runs here) and the frames they capture
        const std::vector<int> fo = dnaShotFrames(true), fm = dnaShotFrames(false);
        if (fo != std::vector<int>{kDnaHoldCaster, kDnaHoldIncoming} || fm != std::vector<int>{kDnaHoldCaster} || kDnaHoldCaster >= kDnaHoldIncoming || fo.size() > 8 || dnaShotBudget(fo) <= kDnaHoldIncoming)
            return fail(err, "the hold frames are not the caster's and the incoming form's close-ups, ascending, inside the run's budget");
        const std::string q = dnaOriginalTech(sting, ex), none = dnaOriginalTech(sea, ex);
        if (q != "dw3:tech/374" || !none.empty()) return fail(err, "the game's own technique of Stingmon + ExVeemon is 374 (and Seadramon + ExVeemon is no original pair): '" + q + "' '" + none + "'");
        DnaDoc::Rec rec;
        for (const DnaDoc::Rec &x : d.records())
            if (x.key == key) rec = x;
        DnaShotPlan plan, plan2, plan3;
        if (!dnaShotPlan(mod, rec, sting, q, -30, 200, "/x/boot", "/d/disc.bin", "/c", "sig1", plan, why)) return fail(err, "no shot plan: " + why);
        const DnaShotRun &o = plan.original, &m = plan.mine;
        if (plan.q != sting || plan.p != ex || plan.m != sea || plan.dir != "/c/dna-shots/betamon-pack-river-dragon") return fail(err, "the plan names the wrong forms or folder: " + plan.dir);
        if (m.args.size() != 8 || m.args[0] != "/x/boot" || m.args[1] != "/d/disc.bin" || m.args[2] != "--preview-technique" || m.args[3] != "330" || m.args[5] != "0" || !m.args[6].empty() || m.args[7] != "310" ||
            m.args[4] != m.stem || m.stem.rfind("/c/dna-shots/betamon-pack-river-dragon/mine-", 0) != 0 || !contains(m.file(310), "_f310.png"))
            return fail(err, "the new model's run is not `boot <disc> --preview-technique 330 <stem>.png 0 \"\" 310`: " + commandLineText(m.args));
        if (envOf(m.env, "DW3_PREVIEW_FIGHTER") != sea || envOf(m.env, "DW3_PREVIEW_DNA") != ex || envOf(m.env, "DW3_PREVIEW_TECH") != mod + ":torrent-dragon" || envOf(m.env, "DW3_PREVIEW_FRAMING") != "-30,200" ||
            envOf(m.env, "DW3_PREVIEW_SPEED") != "normal" || envOf(m.env, "SDL_VIDEODRIVER") != "offscreen" || envOf(m.env, "ALSOFT_DRIVERS") != "null" || !contains(envOf(m.env, "DW3_SETTINGS"), "/c/dna-shots/"))
            return fail(err, "the new model's run lacks its environment (fighter, DNA, technique, framing, speed, headless, fresh settings)");
        if (o.args[7] != "310,470" || o.args[3] != "490" || envOf(o.env, "DW3_PREVIEW_FIGHTER") != sting || envOf(o.env, "DW3_PREVIEW_DNA") != ex || envOf(o.env, "DW3_PREVIEW_TECH") != "dw3:tech/374" ||
            envOf(o.env, "DW3_PREVIEW_FRAMING") != "<unset>" || o.file(470).empty() || !o.file(300).empty())
            return fail(err, "the original pair's run is not Stingmon casting 374 with ExVeemon, close-ups 310 and 470, no framing");
        if (!dnaShotPlan(mod, rec, sting, q, -30, 201, "/x/boot", "/d/disc.bin", "/c", "sig1", plan2, why) || plan2.mine.stem == m.stem || plan2.original.stem != o.stem)
            return fail(err, "another framing must make another picture of the new model and keep the original pair's");
        if (!dnaShotPlan(mod, rec, sting, q, -30, 200, "/x/boot", "/d/disc.bin", "/c", "sig2", plan3, why) || plan3.mine.stem == m.stem) return fail(err, "changed mod files must make the picture again");
        if (dnaShotPlan(mod, rec, sting, q, 0, 0, "/x/boot", "", "/c", "sig1", plan3, why) || why.empty()) return fail(err, "no disc: no pictures, and it says why");
        if (dnaModSignature(mod).size() != 16 || dnaModSignature(mod) != dnaModSignature(mod)) return fail(err, "the mod signature is not a stable 16 digit hash");
        std::printf("dna: reference pictures: close-ups at f%d (casters) and f%d (incoming), run `%s`; the original pair's run is cached by the pair, the new model's by (pair, framing, mod files); no disc refused\n", kDnaHoldCaster, kDnaHoldIncoming,
                    commandLineText(m.args).c_str());
    }
    std::printf("studio: dna script ok\n");
    return true;
}
