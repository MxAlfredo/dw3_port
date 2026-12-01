// The headless proof of the test profile; see smoke_profile.h.
#include "smoke_profile.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "stage_browser.h"
#include "test_profile.h"
#include "usage.h"

namespace {

namespace fs = std::filesystem;

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string fileOf(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool hasItem(const TestProfile &p, const std::string &key) {
    for (const auto &i : p.items)
        if (i.first == key) return true;
    return false;
}

bool hasVar(const TestProfile &p, const std::string &key, int value) {
    for (const auto &v : p.modVars)
        if (v.first == key && v.second == value) return true;
    return false;
}

// The test command of the view and the profile file it names after --test-profile (empty when the flag is missing).
bool testProfileArg(const std::function<bool(const StageView &, std::vector<std::string> &, std::string &)> &command, const StageView &v, std::string &file, std::string &err) {
    std::vector<std::string> args;
    std::string why;
    file.clear();
    // This proof builds the real Test command, which needs a disc: give it on the command line (boot "<disc>.bin" --studio ...).
    if (!command(v, args, why)) return fail(err, "the Test command could not be built (the proof needs the disc as the first argument: boot \"<disc>.bin\" --studio --studio-test-profile): " + why);
    for (size_t i = 0; i + 1 < args.size(); i++)
        if (args[i] == "--test-profile") file = args[i + 1];
    if (file.empty()) return fail(err, "the Test command has no --test-profile");
    return true;
}

} // namespace

bool runProfileTest(std::unique_ptr<StageView> &pv,
                    const std::function<bool(const StageView &, std::vector<std::string> &, std::string &)> &command, std::string &err) {
    if (pv == nullptr || !pv->patch) return fail(err, "--studio-test-profile needs a patch: --studio-open betamon-pack:s330");
    StageView &v = *pv;
    profileForget();

    // 1. The patch: where the profile lives, what the suggestion takes from it.
    const std::string path = profilePathOf(v);
    const fs::path modDir = fs::path(v.dir.back() == '/' ? v.dir.substr(0, v.dir.size() - 1) : v.dir).parent_path().parent_path();
    if (path != (modDir / "tests" / (v.name + ".json")).string()) return fail(err, "the patch's profile is not <mod>/tests/<stage>.json: " + path);
    std::error_code ec;
    fs::remove(path, ec);
    const std::string stageText = fileOf(v.dir + "/stage.json");
    // the patch's own file and the original stage it patches (hidden spots of an original are objects of kind "hidden-spot")
    const std::string originalText = fileOf(originalStageFolder(v.name) + "/stage.json");
    const bool fishing = stageText.find("\"fishing\"") != std::string::npos || originalText.find("\"fishing\"") != std::string::npos;
    const bool hidden = stageText.find("\"hiddenSpots\"") != std::string::npos || originalText.find("\"hidden-spot\"") != std::string::npos;
    TestProfile sug = profileSuggest(v);
    if (hasItem(sug, "dw3:item/5") != fishing) return fail(err, "the Fishing Pole is suggested only when the stage has fishing");
    if (hasItem(sug, "dw3:item/4") != hidden) return fail(err, "the Tree Boots are suggested only when the stage has hidden spots");
    if (!hasVar(sug, "betamon-pack:quest", 0)) return fail(err, "the mod flag betamon-pack:quest is not listed");
    if (hasItem(sug, "betamon-pack:betamon-ddna")) return fail(err, "the DDNA the stage gives as its reward is suggested at the start (it would skip the quest)");
    // the fisher shows up in the story window progress_ranges row 28 (14..38): at progress 0 the stage is empty
    if (!sug.hasProgress || sug.progress < 14 || sug.progress > 38) return fail(err, "the suggested progress " + (sug.hasProgress ? std::to_string(sug.progress) : std::string("(none)")) + " does not put the fisher on the map (14..38)");
    std::printf("studio: profile: suggested progress %d (the fisher's story window 14..38)\n", sug.progress);
    { // the progress described: at 0 Central Park has none of its story actors, at the suggested value the fisher is there
        const ProgressView at0 = profileProgressView(v, 0), atSug = profileProgressView(v, sug.progress);
        bool fisher = false;
        for (const std::string &n : atSug.names) fisher = fisher || n.compare(0, 7, "fisher ") == 0;
        if (at0.tied == 0 || at0.shown != 0 || !fisher || atSug.changes.empty()) return fail(err, "the progress view is wrong: at 0 " + std::to_string(at0.shown) + "/" + std::to_string(at0.tied) + ", fisher at " + std::to_string(sug.progress) + ": " + (fisher ? "yes" : "no"));
        std::printf("studio: profile: progress 0 shows %d/%d story actors; progress %d shows %d/%d (fisher among them); %zu change points\n", at0.shown, at0.tied, sug.progress, atSug.shown, atSug.tied, atSug.changes.size());
    }
    const int sum = profileLevelSum(sug);
    if (sug.party.size() != 3 || sug.party[0].partner != "dw3:partner/0" || sug.party[1].partner != "dw3:partner/6" || sug.party[2].partner != "dw3:partner/7")
        return fail(err, "the suggested party is not the starter team");
    if (sum < 45 || sum > 74) return fail(err, "the suggested levels add up to " + std::to_string(sum) + ", outside 45..74");
    std::printf("studio: profile: %s suggests Fishing Pole %s, Tree Boots %s, %zu item(s), %zu mod variable(s), levels %d/%d/%d (sum %d)\n", path.c_str(),
                hasItem(sug, "dw3:item/5") ? "yes" : "no", hasItem(sug, "dw3:item/4") ? "yes" : "no", sug.items.size(), sug.modVars.size(),
                sug.party[0].level, sug.party[1].level, sug.party[2].level, sum);

    // 2. The level-sum presets.
    const ProfileWindows w = profileWindows(v);
    if (!w.any || w.lowest != 45 || w.highest != 75) return fail(err, "the level-sum windows are not 45 and 75");
    TestProfile &cur = profileCurrent(v);
    if (!(cur == sug)) return fail(err, "the profile shown is not the suggestion");
    int below, inside, above;
    profilePresetSums(w, 3, &below, &inside, &above);
    profileSetLevelSum(cur, below);
    const int sBelow = profileLevelSum(cur);
    profileSetLevelSum(cur, above);
    const int sAbove = profileLevelSum(cur);
    profileSetLevelSum(cur, inside);
    const int sInside = profileLevelSum(cur);
    if (!(sBelow < 45) || !(sAbove >= 75) || sInside < 45 || sInside > 74) return fail(err, "the presets do not fall below, inside and above the windows");
    std::printf("studio: profile: presets Below %d, Inside %d, Above %d\n", sBelow, sInside, sAbove);
    profileSetLevelSum(cur, below);
    if (!profileDirty(v)) return fail(err, "an edited profile is not marked as edited");

    // 3. F5: the shown profile goes to the cache folder (nothing saved yet), then the saved file once it is saved.
    std::string given;
    if (!testProfileArg(command, v, given, err)) return false;
    if (given == path || !fs::exists(given)) return fail(err, "an unsaved profile should reach the game through a temporary file: " + given);
    TestProfile temp;
    std::string why;
    if (!profileLoad(given, temp, why) || !(temp == cur)) return fail(err, "the temporary profile is not the one shown");
    if (fs::exists(path)) return fail(err, "nothing should be written to the stage's file before Save");
    std::printf("studio: profile: the Test command passes the shown profile (%s)\n", given.c_str());
    if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
    if (profileDirty(v)) return fail(err, "a saved profile is still marked as edited");
    const std::string saved = fileOf(path);
    if (saved.find("\"test-profile-v1\"") == std::string::npos) return fail(err, "the file is not test-profile-v1");
    if (!testProfileArg(command, v, given, err)) return false;
    if (given != path) return fail(err, "a saved profile should be passed by its own file: " + given);
    profileForget();
    TestProfile back;
    if (!profileLoad(path, back, why) || !(back == profileCurrent(v))) return fail(err, "the saved profile does not read back equal");
    std::printf("studio: profile: saved %s (%zu bytes), read back equal, the Test command passes it\n", path.c_str(), saved.size());

    // 4. A member the Studio does not know survives a save.
    {
        std::string text = saved;
        text.insert(text.rfind('}'), ",\n  \"custom\": {\"keep\": [1, 2]}\n");
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        profileForget();
        profileCurrent(v).money = 5;
        profileCurrent(v).hasMoney = true;
        if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
        const std::string again = fileOf(path);
        if (again.find("\"custom\"") == std::string::npos || again.find("\"money\": 5") == std::string::npos) return fail(err, "an unknown member was lost on save");
        std::printf("studio: profile: an unknown member is kept on save\n");
    }

    // 4a. The game flags select: a flag of the lists built from the originals (and one typed raw) is stored as "0xGGII", saved, and read back.
    {
        TestProfile &p = profileCurrent(v);
        const UsageCatalogue &use = usageCatalogue(nullptr);
        if (use.flags.size() < 100) return fail(err, "the game flags list has " + std::to_string(use.flags.size()) + " flags");
        const std::string key = use.flags[use.flags.size() / 2].key, code = profileFlagCode(key);
        if (code.empty() || profileFlagKey(code) != key) return fail(err, "the flag " + key + " does not round-trip through its code " + code);
        if (profileFlagCode("0x1C05") != "0x1C05" || profileFlagCode("1C:5") != "0x1C05" || !profileFlagCode("zz").empty()) return fail(err, "a raw flag is not read as expected");
        p.flags.clear();
        p.flags.push_back(code);
        p.flags.push_back(profileFlagCode("1C:5"));
        if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
        profileForget();
        const std::vector<std::string> back = profileCurrent(v).flags;
        if (back.size() != 2 || back[0] != code || back[1] != "0x1C05") return fail(err, "the picked flags did not read back");
        profileCurrent(v).flags.clear();
        if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
        std::printf("studio: profile: game flag %s (%s) and a raw 1C:5 saved as 0x... and read back\n", key.c_str(), code.c_str());
    }

    // 4b. The Digivolution select: a partner's forms are its first form and its evolution list, a chosen form (or "only the first") is saved as "form" ("forms":
    // "first") and read back; "by level" writes neither.
    {
        TestProfile &p = profileCurrent(v);
        if (p.party.empty()) return fail(err, "no party to choose a form for");
        const std::vector<std::pair<std::string, std::string>> forms = profileFormsOf(p.party[0].partner);
        if (forms.size() < 3) return fail(err, "the Digivolution select offers fewer than 3 forms for " + p.party[0].partner);
        for (const auto &f : forms)
            if (f.second.empty() || f.second == f.first) return fail(err, "a form has no name: " + f.first);
        const std::string chosen = forms[1].first;
        p.party[0].form = chosen;
        p.party[0].firstOnly = false;
        if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
        if (fileOf(path).find("\"form\": \"" + chosen + "\"") == std::string::npos) return fail(err, "the chosen form was not saved: " + chosen);
        profileForget();
        if (profileCurrent(v).party[0].form != chosen) return fail(err, "the chosen form did not read back");
        profileCurrent(v).party[0].form.clear();
        profileCurrent(v).party[0].firstOnly = true;
        if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
        const std::string first = fileOf(path);
        if (first.find("\"forms\": \"first\"") == std::string::npos || first.find("\"form\":") != std::string::npos) return fail(err, "'only the first form' was not saved alone");
        profileForget();
        if (!profileCurrent(v).party[0].firstOnly) return fail(err, "'only the first form' did not read back");
        profileCurrent(v).party[0].firstOnly = false;
        if (!profileSaveCurrent(v, why)) return fail(err, "save: " + why);
        const std::string level = fileOf(path);
        if (level.find("\"form\":") != std::string::npos || level.find("\"forms\"") != std::string::npos) return fail(err, "'by level' should write neither form nor forms");
        std::printf("studio: profile: digivolution: %zu forms for %s (%s, %s, ...); %s saved and read back; only-the-first and by-level round-trip\n", forms.size(), p.party[0].partner.c_str(),
                    forms[0].second.c_str(), forms[1].second.c_str(), chosen.c_str());
    }

    // 5. training-field:lower: fishing and hidden spots.
    {
        const fs::path tfDir = modDir.parent_path() / "training-field" / "stages" / "lower";
        std::string oerr;
        std::unique_ptr<StageView> tf = openStageView("training-field", "lower", tfDir.string(), oerr);
        if (tf == nullptr) return fail(err, "training-field:lower: " + oerr);
        const std::string text = fileOf(tfDir.string() + "/stage.json");
        if (text.find("\"fishing\"") == std::string::npos || text.find("\"hiddenSpots\"") == std::string::npos) return fail(err, "training-field:lower should have fishing and hidden spots");
        TestProfile p = profileSuggest(*tf);
        if (!hasItem(p, "dw3:item/5") || !hasItem(p, "dw3:item/4")) return fail(err, "training-field:lower should suggest the Fishing Pole and the Tree Boots");
        if (!hasVar(p, "training-field:quest", 0)) return fail(err, "training-field:quest is not listed");
        if (hasVar(p, "dw3:card-won/13", 0)) return fail(err, "a variable of the game itself was listed");
        if (profilePathOf(*tf) != (modDir.parent_path() / "training-field" / "tests" / "lower.json").string()) return fail(err, "training-field:lower profile path");
        std::printf("studio: profile: training-field:lower suggests the Fishing Pole and the Tree Boots (%zu item(s), %zu mod variable(s), levels sum %d)\n", p.items.size(),
                    p.modVars.size(), profileLevelSum(p));
        std::string file;
        if (!testProfileArg(command, *tf, file, err)) return false;
    }

    // 6. An original stage: the file goes to the user folder.
    {
        std::string oerr;
        const std::string dir = originalStageFolder("s330");
        std::unique_ptr<StageView> orig = dir.empty() ? nullptr : openOriginalStageView("s330", dir, oerr);
        if (orig == nullptr) return fail(err, "original:s330: " + oerr);
        const std::string where = profilePathOf(*orig);
        const fs::path tail = fs::path(where).parent_path();
        if (tail.filename() != "tests" || fs::path(where).filename() != "s330.json" || fs::path(where).string().find("/mods/") != std::string::npos)
            return fail(err, "an original stage's profile is not <user folder>/tests/sNNN.json: " + where);
        TestProfile p = profileSuggest(*orig);
        if (!hasItem(p, "dw3:item/4")) return fail(err, "original:s330 has hidden spots: the Tree Boots should be suggested");
        // (the Fishing Pole may be there: an actor of the original asks for item 5 in its conditions)
        if (!profileSaveCurrent(*orig, oerr)) return fail(err, "save: " + oerr);
        if (!fs::exists(where)) return fail(err, "the original's profile was not written");
        std::printf("studio: profile: original:s330 suggests %zu item(s) and keeps its profile in %s\n", p.items.size(), where.c_str());
    }
    profileForget();
    std::printf("studio: profile script ok\n");
    return true;
}
