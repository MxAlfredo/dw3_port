// The test profile of a stage (T13b, S13): the state the game starts a Test run with (party, items, money, story progress, flags, mod variables),
// the `test-profile-v1` file it is kept in, the preset the Studio suggests from what the stage holds, and the Inspector's "Test profile" section.
//
// A mod's stage or patch keeps it in <mod>/tests/<stage>.json, an original stage in <user folder>/tests/sNNN.json. The game reads it with
// `boot ... --start-stage <stage> --test-profile <file>`; the format is shared with that side (docs/modding/README.en.md, "Test profile"), so the Studio keeps the
// members it does not know and writes them back.
#ifndef DW3_STUDIO_TEST_PROFILE_H
#define DW3_STUDIO_TEST_PROFILE_H

#include <string>
#include <utility>
#include <vector>

#include "stage_view.h"

struct ProfilePartner {
    std::string partner; // "dw3:partner/<n>" or "<mod>:<key>"
    std::string form;    // "dw3:digimon/<n>", empty: by level (the game unlocks the forms the level allows and uses the latest)
    int level = 10;      // 1..99: the level the game's level-sum condition counts
    bool firstOnly = false; // "forms": "first": only the partner's first form, whatever the level
    bool operator==(const ProfilePartner &o) const { return partner == o.partner && form == o.form && level == o.level && firstOnly == o.firstOnly; }
};

struct TestProfile {
    std::string about;
    std::vector<ProfilePartner> party; // up to 3
    std::vector<std::pair<std::string, int>> items;   // "dw3:item/5" -> count 1..99, in the order shown
    bool hasMoney = false, hasProgress = false;
    int money = 0, progress = 0;
    std::vector<std::string> flags;                      // "0xGGII"
    std::vector<std::pair<std::string, int>> modVars;    // "<mod>:<name>" -> value
    std::vector<std::pair<std::string, std::string>> extras; // members this editor does not know, as JSON text (kept on save)
    bool operator==(const TestProfile &o) const {
        return about == o.about && party == o.party && items == o.items && hasMoney == o.hasMoney && hasProgress == o.hasProgress && money == o.money &&
               progress == o.progress && flags == o.flags && modVars == o.modVars && extras == o.extras;
    }
};

// A game flag as the profile stores it, "0xGGII" (group and flag), from "GG:I" (how the stages name it) or from "0x1C05" itself; empty when it is neither.
std::string profileFlagCode(const std::string &text);
// The other way: "0x1C05" -> "1C:5", the key of the usage lists (usage.h).
std::string profileFlagKey(const std::string &code);

extern const char *const kStudioProfileFormat; // "test-profile-v1"

// The file as JSON text, and the text read back. Parse: false with a reason when the text is not a test-profile-v1 object; a member of the wrong shape is skipped.
std::string profileJson(const TestProfile &p);
bool profileParse(const std::string &text, TestProfile &out, std::string &err);
bool profileLoad(const std::string &path, TestProfile &out, std::string &err);
bool profileSave(const std::string &path, const TestProfile &p, std::string &err); // makes the folder

// Where the stage's profile lives: <mod dir>/tests/<stage>.json for a mod's stage or patch, <user folder>/tests/sNNN.json for an original stage. Empty when unknown.
std::string profilePathOf(const StageView &v);
// The preset that fits what the stage holds (see test_profile.cpp): the tools its fishing spots and hidden spots ask for, the items, mod variables and story
// progress its conditions read, the starter team at levels inside the level-sum windows its special conditions define.
TestProfile profileSuggest(const StageView &v);

// The sums the stage's level-sum special conditions switch at (primitive 1, op 5: arg * 15 + 30); none when the stage has no such condition.
struct ProfileWindows {
    bool any = false;
    int lowest = 0, highest = 0;
};
ProfileWindows profileWindows(const StageView &v);
int profileLevelSum(const TestProfile &p);

// What a story progress value shows in the stage: the actors whose "appears when" story windows all hold at it (progress-range
// specials and exact "progress" rows), against those that ask for a story window at all; and the values where that changes.
struct ProgressView {
    int shown = 0;     // actors tied to the story that are on the map at this progress
    int tied = 0;      // actors whose "appears when" asks for a story window
    int untied = 0;    // actors that do not depend on the story (other conditions may still hide them)
    std::vector<std::string> names; // the shown ones: "<id> (<look>)"
    std::vector<int> changes;       // the progress values where the set of shown actors changes, ascending
};
ProgressView profileProgressView(const StageView &v, int progress);
// The levels of the party (the starter team is added when it is empty) so that they add up to `sum`, shared as evenly as possible.
void profileSetLevelSum(TestProfile &p, int sum);
// The three sums the "Below", "Inside" and "Above" buttons set: just under the lowest threshold, the middle of the window, the highest threshold. -1: not possible.
void profilePresetSums(const ProfileWindows &w, int partyCount, int *below, int *inside, int *above);

// What F5 passes: `path` is the file to give `--test-profile` (the saved file, or a temporary copy in the cache folder when the shown profile is only suggested or
// edited), `note` says which profile that is, in words for the user. False with a reason in err when it cannot be written.
bool profileForTest(const StageView &v, std::string &path, std::string &note, std::string &err);
// The line the section shows about the last test, empty for none.
const std::string &profileLastTestNote();

// The profile the section shows for the stage (the saved file, else the suggestion, with the edits made since): to read or change it.
TestProfile &profileCurrent(const StageView &v);
// True when the shown profile differs from the file (or from the suggestion while there is no file).
bool profileDirty(const StageView &v);
// "Save profile": writes the shown profile to the stage's file. False with a reason in err.
bool profileSaveCurrent(const StageView &v, std::string &err);
// The forms the Digivolution select offers for a partner ("dw3:partner/<n>" or "<mod>:<key>"), in the order the game gives them: its first form, then its evolution list. {key, name}.
std::vector<std::pair<std::string, std::string>> profileFormsOf(const std::string &partner);
// "--studio-shot-profile": the section scrolls into view for the screenshot.
void profileRequestShot(bool flagPicker = false, bool progressPicker = false); // the profile editor opens; with flagPicker its "+ game flag" picker too, with progressPicker the story progress select

// The Inspector's "Test profile" section for the open stage (the stage view: nothing selected).
// `open` keeps it open (the Test mode); otherwise it is a collapsed group of its own, closed until the user opens it.
void drawTestProfileSection(StageView &v, bool open = false);
// The dialog that edits it (opened by the section's "Edit profile..."); call it every frame while the stage is open.
void drawTestProfileDialog(StageView &v);

// Forgets the stage the section was showing (the next draw reads it again): after the stage is reopened or its files change.
void profileForget();

#endif
