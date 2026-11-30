// The headless proof of the story guide; see smoke_story.h.
#include "smoke_story.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include <memory>

#include "behaviour.h"
#include "stage_view.h"
#include "catalogue.h"
#include "stage_browser.h"
#include "story.h"
#include "story_extras.h"
#include "story_guide.h"
#include "story_parts.h"
#include "talk_text.h"
#include "i18n.h"
#include "usage.h"

extern "C" {
#include "../shim/port_paths.h"
}

namespace {
bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}
} // namespace

namespace {
bool has(const std::string &text, const std::string &part) { return !part.empty() && text.find(part) != std::string::npos; }

// A flag's title and detail never show the stage's file name when the game names its places.
bool noStageNames(const UsageCatalogue &use, const char *who, std::string &err) {
    for (const RefEntry &e : use.flags)
        if (has(e.title, "WSTAG") || has(e.detail, "WSTAG")) return fail(err, std::string(who) + ": flag " + e.key + " shows a stage file name: " + e.title + " / " + e.detail);
    for (const RefEntry &e : use.progress)
        if (has(e.title, "WSTAG") || has(e.detail, "WSTAG")) return fail(err, std::string(who) + ": step " + e.key + " shows a stage file name: " + e.title + " / " + e.detail);
    return true;
}
} // namespace

// "actor 3" / "actor 12": an owner named by its number.
bool hasNumbered(const std::string &t, const char *word) {
    const std::string w = std::string(word) + " ";
    for (size_t at = t.find(w); at != std::string::npos; at = t.find(w, at + 1))
        if (at + w.size() < t.size() && t[at + w.size()] >= '0' && t[at + w.size()] <= '9') return true;
    return false;
}

// T29: the places that name an owner say who it is; the talk lines come in the Studio's language; the profile's progress select has named steps.
bool runNamesTest(std::string &err) {
    const StudioLang was = i18nLanguage();
    i18nSetLanguage(StudioLang::English);
    usageReload();
    const UsageCatalogue &use = usageCatalogue(nullptr);
    int numbered = 0, named = 0;
    std::string sample, left;
    for (const RefEntry &e : use.flags) {
        if (hasNumbered(e.tip, "actor")) { numbered++; if (left.empty()) left = e.key + ": " + e.tip; }
        for (size_t at = e.tip.find(" of "); at != std::string::npos && named < 1; at = e.tip.find(" of ", at + 1)) { sample = e.key + ": " + e.tip; named++; }
    }
    std::printf("studio: names: %d of %zu flag tips say \"actor <number>\"\n", numbered, use.flags.size());
    if (numbered > 0) return fail(err, "a flag tip still names an actor by its number: " + left);
    // Whoever has a character name is named by it: flag 1A:1F is set by a talk of the researcher; its tip says who, never "actor 3".
    const auto kazuki = std::find_if(use.flags.begin(), use.flags.end(), [](const RefEntry &e) { return e.key == "1A:1F"; });
    if (kazuki == use.flags.end()) return fail(err, "flag 1A:1F is not listed");
    std::printf("studio: names: flag 1A:1F tip -> %s\n", kazuki->tip.c_str());
    if (hasNumbered(kazuki->tip, "actor") || hasNumbered(kazuki->title, "actor") || hasNumbered(kazuki->detail, "actor")) return fail(err, "flag 1A:1F still names an actor by number: " + kazuki->tip);
    if (kazuki->tip.find("Kazuki") == std::string::npos) return fail(err, "flag 1A:1F does not name the character Kazuki: " + kazuki->tip);
    for (const StoryGuideStep &s : storyGuide(nullptr).steps)
        for (const StoryGuideFlag &f : s.flags)
            if (hasNumbered(f.plain, "actor") || hasNumbered(f.detail, "actor")) return fail(err, "the guide names an actor by number: " + f.plain + " / " + f.detail);
    // T28b: an owner that is a slot says what the slot is (an exit to a place, an event trigger...), never "slot <number>".
    int slotNamed = 0;
    for (const RefEntry &e : use.flags) {
        if (hasNumbered(e.tip, "slot") || hasNumbered(e.title, "slot") || hasNumbered(e.detail, "slot")) return fail(err, "flag " + e.key + " still names a slot by its number: " + e.tip);
        if (e.tip.find("Exit to ") != std::string::npos || e.tip.find("Event trigger") != std::string::npos) slotNamed++;
    }
    std::printf("studio: names: %d flag tips name a slot by what it is (exit to <place>, event trigger...), 0 say \"slot <number>\"\n", slotNamed);
    if (slotNamed == 0) return fail(err, "no flag tip names a slot by what it is");

    // The speaker of a line is its name without the markup codes; a name of codes only ("{0209}", the speaker's face) is no name.
    if (talkSpeaker("{hablante}{0209}Leomon{hablante}Hi") != "Leomon" || talkSpeaker("{hablante}Leomon{0209}{hablante}Hi") != "Leomon" || !talkSpeaker("{hablante}{0209}{hablante}Hi").empty())
        return fail(err, "talkSpeaker keeps the codes of a name");

    // A talk's words in the Studio's language: the Studio's Spanish is the user's Spanish text (es-419 first), English is the English one.
    const std::string en = talkWords(gameTalkLine(211, 27), 60);
    i18nSetLanguage(StudioLang::Spanish);
    const std::string es = talkWords(gameTalkLine(211, 27), 60);
    std::printf("studio: names: s330 talk 27: en '%s' | es '%s'\n", en.c_str(), es.c_str());
    if (en.empty() || es.empty() || en == es) { i18nSetLanguage(was); return fail(err, "the talk preview does not change with the Studio's language"); }
    usageReload();
    int spanish = 0;
    for (const RefEntry &e : usageCatalogue(nullptr).flags) spanish += e.title.find("says \"") != std::string::npos || e.title.find("dice \"") != std::string::npos;
    std::printf("studio: names: %d flag titles quote a talk (Spanish interface)\n", spanish);
    // The Inspector's talks list and the item titles of an original stage: the character's name and the line in the Studio's language.
    char data[PP_CAP];
    std::string why;
    std::unique_ptr<StageView> view = portPath(PP_DATA, data, sizeof data) ? openOriginalStageView("s330", std::string(data) + "/stages/s330", why) : nullptr;
    if (view == nullptr) { i18nSetLanguage(was); return fail(err, "cannot open the original stage s330: " + why); }
    const Behaviour trainer = behaviourOf(view->stage.actors.v[0]);
    const std::string title = itemTitle(*view, ItemRef{ItemKind::Actor, 0});
    const std::string esLine = trainer.talks.empty() ? "" : talkWordsOf(*view, trainer.talks[0], 48);
    i18nSetLanguage(StudioLang::English);
    const std::string enLine = trainer.talks.empty() ? "" : talkWordsOf(*view, trainer.talks[0], 48);
    std::printf("studio: names: s330 actor 0 is '%s'; its first talk reads en '%s' | es '%s'\n", title.c_str(), enLine.c_str(), esLine.c_str());
    if (enLine.empty() || esLine.empty() || enLine == esLine) { i18nSetLanguage(was); return fail(err, "the Inspector's talk preview does not change with the language"); }
    if (title.find("actor ") == 0 || title.find("Leomon") == std::string::npos) { i18nSetLanguage(was); return fail(err, "the title of actor 0 does not name its character: " + title); }
    i18nSetLanguage(was);
    usageReload();

    // The profile's progress control offers the named steps in story order, the area a label on each row.
    int steps = 0, last = -1;
    for (const RefEntry &e : usageCatalogue(nullptr).progress) {
        if (e.title.empty() || e.detail.empty() || e.title.rfind("step ", 0) == 0) return fail(err, "progress select entry " + e.key + " is not a named step: " + e.title);
        if (std::atoi(e.key.c_str()) <= last) return fail(err, "the progress select is not in story order at step " + e.key);
        last = std::atoi(e.key.c_str());
        steps++;
    }
    std::printf("studio: names: the profile's progress select offers %d named steps\n", steps);
    if (steps < 40) return fail(err, "the progress select offers fewer than 40 named steps");
    return true;
}

// W14b: the story by parts of the walkthrough: every progress value of the step table lands in exactly one part, parts are in order with non-overlapping
// ranges, 25 parts plus the EU extra chapter, known anchors (badges, ID passes, eggs) land in the expected part, the guide lists the part headers and a
// search by a part's title finds its steps.
bool runPartsTest(std::string &err) {
    const std::vector<StoryPart> &parts = storyParts();
    std::printf("studio: story parts: %zu parts (the last is the EU extra chapter)\n", parts.size());
    if (parts.size() != 26 || parts.back().number != kStoryExtraPart) return fail(err, "the story has not 25 parts plus the EU extra chapter");
    int prevLast = -1;
    for (size_t i = 0; i < parts.size(); i++) {
        const StoryPart &p = parts[i];
        if (p.number != (i + 1 == parts.size() ? kStoryExtraPart : static_cast<int>(i) + 1)) return fail(err, "the parts are not numbered in order at index " + std::to_string(i));
        if (p.title == nullptr || p.title[0] == '\0' || p.evidence == nullptr || p.evidence[0] == '\0') return fail(err, "part " + std::to_string(p.number) + " has no title or no evidence line");
        if (p.first < 0) {
            if (p.last != -1 || storyPartHeldProgress(p) < 0) return fail(err, "part " + std::to_string(p.number) + " has no step but no held progress either");
            continue;
        }
        if (p.first <= prevLast || p.last < p.first) return fail(err, "part " + std::to_string(p.number) + " overlaps the one before or is empty");
        if (p.first != prevLast + 1) return fail(err, "part " + std::to_string(p.number) + " leaves a gap of progress values before it");
        prevLast = p.last;
    }
    int counts[27] = {0};
    for (const StoryStep &st : storyData().steps) {
        const StoryPart *p = storyPartOfProgress(st.value);
        int hits = 0;
        for (const StoryPart &q : parts) hits += q.first >= 0 && st.value >= q.first && st.value <= q.last;
        if (p == nullptr || hits != 1) return fail(err, "step " + std::to_string(st.value) + " does not land in exactly one part");
        counts[p->number]++;
    }
    int total = 0;
    for (int n : counts) total += n;
    std::printf("studio: story parts: all %d step rows land in exactly one part (part 1: %d, part 14: %d, part 21: %d, extra: %d)\n", total, counts[1], counts[14], counts[21], counts[kStoryExtraPart]);
    if (total != static_cast<int>(storyData().steps.size()) || counts[kStoryExtraPart] != 1) return fail(err, "the step rows are not all in parts, or the extra chapter does not hold step 45");
    // anchors the stage code proves: the badges, the ID passes and the eggs are items given by the step's own function or the event that unlocks it
    struct Anchor { const char *item; int part; };
    const Anchor anchors[] = {{"0:9", 2}, {"0:10", 5}, {"0:11", 9}, {"0:12", 15}, {"0:16", 7}, {"0:17", 14}, {"0:22", 14}, {"0:23", 14}, {"0:24", 21}, {"0:25", 21}};
    for (const Anchor &a : anchors) {
        bool found = false;
        for (const StoryStep &st : storyData().steps) {
            bool gives = false;
            for (const std::string &i : st.items) gives = gives || i == a.item;
            for (const std::string &i : st.unlockItems) gives = gives || i == a.item;
            const StoryPart *p = storyPartOfProgress(st.value);
            if (gives && p != nullptr) {
                found = true;
                if (p->number != a.part) return fail(err, std::string("item ") + a.item + " is given at step " + std::to_string(st.value) + " which is in part " + std::to_string(p->number) + ", not " + std::to_string(a.part));
            }
        }
        if (!found) return fail(err, std::string("no step gives item ") + a.item);
    }
    for (const RefEntry &e : usageCatalogue(nullptr).progress)
        if (e.key == "15" && e.group.find(trf("Part %d", 7)) != 0) return fail(err, "the progress select lists step 15 under '" + e.group + "', not under part 7");
    const std::string part7 = trf("Part %d", 7), partWord = part7.substr(0, part7.find(' ')); // "Part" / "Parte"
    if (usageStepTitle(15).find(part7) != 0 || usageStepTitle(45).find(partWord) != std::string::npos) return fail(err, "usageStepTitle does not name the part: " + usageStepTitle(15));
    const StoryStep *egg = storyStepOf(0xF);
    if (egg == nullptr || storyPartOfProgress(egg->value) == nullptr || storyPartOfProgress(egg->value)->number != 7) return fail(err, "step 15 (the Digi-Egg of Sincerity) is not in part 7");
    std::printf("studio: story parts: anchors ok (badges 2/5/9/15, eggs 7/14, ID passes 14/21)\n");
    if (storyPartLabelOfProgress(15).find(part7) != 0 || storyPartLabelOfProgress(45).find(partWord) != std::string::npos) return fail(err, "part labels are wrong: " + storyPartLabelOfProgress(15) + " / " + storyPartLabelOfProgress(45));

    // The guide: one header per part (a part with no step stays listed, with a note), steps under their part, a search by a part's title finds its steps.
    const StoryGuide &guide = storyGuide(nullptr);
    std::printf("studio: story parts: the guide lists %zu part headers\n", guide.parts.size());
    if (guide.parts.size() != 26) return fail(err, "the guide lists " + std::to_string(guide.parts.size()) + " part headers instead of 26");
    size_t listed = 0;
    for (const StoryGuidePart &gp : guide.parts) {
        listed += gp.steps.size();
        for (size_t si : gp.steps)
            if (guide.steps[si].part != gp.number) return fail(err, "a step sits under the wrong part header: " + gp.label);
        const StoryPart *p = nullptr;
        for (const StoryPart &q : parts) if (q.number == gp.number) p = &q;
        if (p == nullptr || (p->first < 0) != gp.steps.empty() || (p->first < 0) == gp.note.empty()) return fail(err, "part header " + gp.label + " disagrees with the table (steps or note)");
    }
    if (listed != guide.steps.size()) return fail(err, "not every step is under a part header");
    std::string title = storyPartLabel(parts[6]); // part 7
    for (char &c : title) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::vector<size_t> hit = storyGuideSearch(guide, title);
    std::printf("studio: story parts: searching \"%s\" finds %zu step(s)\n", title.c_str(), hit.size());
    if (hit.size() != 1 || guide.steps[hit[0]].value != 15) return fail(err, "a search by the title of part 7 does not find step 15");
    const std::vector<size_t> byProgress = storyGuideSearch(guide, trf("progress %d", 15));
    if (byProgress.empty() || guide.steps[byProgress[0]].value != 15) return fail(err, "the search by the progress number does not find step 15");
    return true;
}

// W14c: the extras after the parts: optional bosses of both servers, dungeon masters, post-game leaders, Kurt, the Legendary Gym. Every proven entry names a stage
// of the story table, an event battle the export holds an encounter for, and a flag the stage code reads or sets; a search by a boss, a group or a place finds it.
bool runExtrasTest(std::string &err) {
    const StudioLang was = i18nLanguage();
    i18nSetLanguage(StudioLang::English);
    usageReload();
    const StoryGuide &guide = storyGuide(nullptr);
    std::printf("studio: story extras: the guide lists %zu groups, %zu entries in the table\n", guide.extras.size(), storyExtras().size());
    const size_t expect[] = {2, 6, 3, 4, 1, 1};
    if (guide.extras.size() != 6) return fail(err, "the Extras section lists " + std::to_string(guide.extras.size()) + " groups instead of 6");
    size_t total = 0;
    for (size_t g = 0; g < guide.extras.size(); g++) {
        if (guide.extras[g].title.empty() || guide.extras[g].note.empty()) return fail(err, "an Extras group has no title or note");
        if (guide.extras[g].entries.size() != expect[g]) return fail(err, "group " + guide.extras[g].title + " lists " + std::to_string(guide.extras[g].entries.size()) + " entries");
        total += guide.extras[g].entries.size();
    }
    if (total != storyExtras().size()) return fail(err, "the guide does not list every extra of the table");
    const std::vector<int> stages = storyStages();
    auto known = [&](int s) { return std::find(stages.begin(), stages.end(), s) != stages.end(); };
    int withBattle = 0, withFacts = 0;
    for (const StoryGuideExtraGroup &g : guide.extras)
        for (const StoryGuideExtra &e : g.entries) {
            const StoryExtra &x = storyExtras()[e.index];
            if (e.name.empty() || e.place.empty() || e.tip.empty() || e.stageName != "s" + std::to_string(x.stage)) return fail(err, "an extra has no name, place, hover or stage: " + e.name);
            if (!x.proven) {
                if (*x.unconfirmed == '\0') return fail(err, "an unconfirmed extra gives no reason: " + e.name);
                continue;
            }
            if (!known(x.stage) || (x.otherStage >= 0 && !known(x.otherStage))) return fail(err, "extra " + e.name + " names a stage that the story table does not know");
            if (*x.beatenFlag == '\0' || x.battle < 0 || *x.evidence == '\0') return fail(err, "proven extra " + e.name + " has no flag, no battle or no evidence");
            if (e.enemies.empty()) return fail(err, "proven extra " + e.name + " (s" + std::to_string(x.stage) + " battle " + std::to_string(x.battle) + ") has no encounter in the export");
            withBattle++;
            std::vector<std::string> flags = storyStageFlagsSet(x.stage), read = storyStageFlagsRead(x.stage);
            flags.insert(flags.end(), read.begin(), read.end());
            if (!flags.empty()) { // the stage table lists the flags the stage code applies or checks: the beaten flag is one of them
                withFacts++;
                if (std::find(flags.begin(), flags.end(), x.beatenFlag) == flags.end()) return fail(err, "extra " + e.name + ": flag " + x.beatenFlag + " is not among the flags of s" + std::to_string(x.stage));
            }
        }
    std::printf("studio: story extras: %d proven entries have a stage, an encounter and a flag (%d checked against the stage table's flags)\n", withBattle, withFacts);
    auto find = [&](const char *q) { return storyGuideExtraSearch(guide, q); };
    const std::vector<const StoryGuideExtra *> mega = find("megagargomon");
    std::printf("studio: story extras: searching \"megagargomon\" finds %zu, \"dungeon\" %zu, \"kurt\" %zu, \"legendary\" %zu\n", mega.size(), find("dungeon").size(), find("kurt").size(), find("legendary").size());
    if (mega.size() != 1 || mega[0]->stageName != "s376") return fail(err, "a search by BK MegaGargomon does not find its extra at s376");
    if (find("dungeon masters").size() != 3 || find("pharaohmon").empty() || find("pharaohmon")[0]->stageName != "s375" || find("kurt").size() != 1 || find("legendary gym").size() != 1) return fail(err, "searching the extras by group or by name finds the wrong number");
    if (find("protocol ruins").size() < 3 || find("nothing-like-this").size() != 0 || find("").size() != storyExtras().size()) return fail(err, "searching the extras by place or by nothing is wrong");
    if (guide.parts.size() != 26) return fail(err, "the extras changed the 26 part headers");
    i18nSetLanguage(was);
    usageReload();
    return true;
}

bool runStoryTest(std::string &err) {
    if (!runPartsTest(err)) return false;
    if (!runExtrasTest(err)) return false;
    const StoryData &story = storyData();
    std::printf("studio: story: %zu steps, %zu chapters\n", story.steps.size(), story.chapters.size());
    if (story.steps.size() < 40) return fail(err, "fewer than 40 story steps were parsed from the stage code");
    const StoryStep *egg = storyStepOf(0xF);
    if (egg == nullptr) return fail(err, "no code sets story step 0xF");
    if (egg->stage != 460 || egg->stageName != "s460" || egg->area != "south_sector" || egg->eventId != 370 || egg->items.empty())
        return fail(err, "step 0xF is not wstag460 / south_sector / event 370 with an item");
    std::printf("studio: story: step 0xF -> %s (%s), %s, event %d, item %s\n", egg->stageName.c_str(), egg->area.c_str(), egg->func.c_str(), egg->eventId, egg->items[0].c_str());
    if (storyAreaOf(460) != "south_sector" || storyChapterOrder("south_sector") >= storyChapterOrder("")) return fail(err, "the area of stage 460 is not known");

    const UsageCatalogue &use = usageCatalogue(nullptr);
    std::printf("studio: story: %zu flags with a story entry, %zu steps in the progress select, from %d original stages\n", use.flagStory.size(), use.progress.size(), use.stages);
    if (use.flags.empty() || use.flagStory.size() != use.flags.size()) return fail(err, "the flag list is empty or has no story entry per flag (is the game's data exported?)");
    if (use.progress.size() < 40) return fail(err, "the progress select lists fewer than 40 steps");
    // a flag the stage code sets in the Amaterasu area (wstag211.c): it has a chapter and a plain title
    const auto known = use.flagStory.find("40:A4");
    if (known == use.flagStory.end() || known->second.plain.empty() || known->second.area.empty()) return fail(err, "flag 40:A4 has no plain title or chapter");
    std::printf("studio: story: flag 40:A4 -> chapter '%s', plain title '%s'\n", storyAreaTitle(known->second.area).c_str(), known->second.plain.c_str());
    int talks = 0, banded = 0;
    for (const auto &kv : use.flagStory) {
        talks += kv.second.talk;
        banded += kv.second.band >= 0;
        if (kv.second.plain.empty()) return fail(err, "flag " + kv.first + " has no plain title");
    }
    std::printf("studio: story: %d flags named after the line a talk says, %d tied to a story step\n", talks, banded);
    if (talks == 0) return fail(err, "no flag is named after a talk's line (stage.json talks[].preview)");
    for (const RefEntry &e : use.flags)
        if (e.group.empty()) return fail(err, "flag " + e.key + " has no step group");
    { // the flags come in the order of the story: by the step they belong to (else the one they matter from), never grouped by area
        int before = -1;
        for (const RefEntry &e : use.flags) {
            const FlagStory &fs = use.flagStory.at(e.key);
            const int when = fs.step >= 0 ? fs.step : fs.band >= 0 ? fs.band : 1 << 20;
            if (when < before) return fail(err, "the flags are not in story order at " + e.key + " (step " + std::to_string(when) + " after " + std::to_string(before) + ")");
            before = when;
        }
    }
    bool egg15 = false;
    for (const RefEntry &e : use.progress) egg15 = egg15 || (e.key == "15" && !e.title.empty() && !e.detail.empty());
    for (const RefEntry &e : use.progress)
        if (e.key == "15") std::printf("studio: story: progress select entry 15 -> %s | %s\n", e.title.c_str(), e.detail.c_str());
    for (const RefEntry &e : use.flags)
        if (use.flagStory.at(e.key).talk) {
            std::printf("studio: story: sample flag entry [%s] %s: %s\n", e.group.c_str(), e.key.c_str(), e.title.c_str());
            break;
        }
    if (!egg15) return fail(err, "the progress select has no entry for step 15");

    const StoryGuide &guide = storyGuide(nullptr);
    bool seen = false;
    int prev = -1;
    for (const StoryGuideStep &s : guide.steps) {
        seen = seen || (s.value == 15 && s.stageName == "s460" && !s.what.empty());
        if (s.value < prev) return fail(err, "the story guide is not in story order at step " + std::to_string(s.value));
        prev = s.value;
        if (s.chapter.empty() || !has(s.detail, s.chapter)) return fail(err, "step " + std::to_string(s.value) + " does not carry its area as a label");
    }
    if (!seen) return fail(err, "the story guide has no step 15 at s460");
    std::printf("studio: story: guide %zu steps in story order, the area a label on each ok\n", guide.steps.size());

    // Milestones: what the player does to reach a step, from the stage code that leads to it and the user's battle tables.
    const EncounterEntry *boss = findEncounter(catalogue(), "16"); // the fourth battle area of s521, slot 0: the fight before step 29's event
    int fights = 0, items = 0, talkSteps = 0, scenes = 0, places = 0, unproven = 0, withContext = 0, quoted = 0;
    for (const StoryGuideStep &s : guide.steps) {
        fights += s.kind == StoryMilestoneKind::Fight || s.kind == StoryMilestoneKind::Duel;
        items += s.kind == StoryMilestoneKind::Item;
        talkSteps += s.kind == StoryMilestoneKind::Talk;
        scenes += s.kind == StoryMilestoneKind::Scene;
        places += s.kind == StoryMilestoneKind::Place;
        unproven += s.kind == StoryMilestoneKind::None;
        withContext += !s.tip.empty();
        quoted += s.detail.find('"') != std::string::npos;
        if (s.value == 29 || s.value == 4 || s.value == 28 || s.value == 9 || s.value == 12 || s.value == 2 || s.value == 15)
            std::printf("studio: story: step %d -> %s | %s%s\n", s.value, s.what.c_str(), s.detail.c_str(), s.tip.empty() ? "" : (" || " + s.tip).c_str());
        if (s.value == 29 && (boss == nullptr || !has(s.what, boss->title))) return fail(err, "step 29 does not name the enemies of the fight that leads to it");
        if (s.value == 4 && s.kind != StoryMilestoneKind::Fight) return fail(err, "step 4 (the ternary guard of event 52: flag 40:D set by the fight of event 50) is not proven as a fight: " + s.what);
        if (s.value == 4) { // follows the fight of event 50: the context says so, in whatever language the Studio runs
            const std::string fightLine = tr("It comes after the fight in %s."), sceneLine = tr("It comes after a scene in %s: %s");
            if (s.tip.find(fightLine.substr(0, fightLine.find("%s"))) == std::string::npos || s.tip.find(sceneLine.substr(0, sceneLine.find("%s"))) != std::string::npos)
                return fail(err, "step 4 follows a fight but its context says: " + s.tip);
        }
        if (s.value == 9 && (s.kind != StoryMilestoneKind::Talk)) return fail(err, "step 9 (a talk starts its event) is not proven as a talk: " + s.what);
        if (s.value == 12 && s.kind != StoryMilestoneKind::Scene) return fail(err, "step 12 (the end of event 271 sets the flag that lets event 273 start) is not proven as a scene: " + s.what);
        if (s.value == 28) {
            const std::string pass = [] { for (const RefEntry &e : itemEntries()) if (e.key == "dw3:item/22") return e.title; return std::string(); }();
            if (s.kind != StoryMilestoneKind::Item || pass.empty() || !has(s.what, pass)) return fail(err, "step 28 (the Blue ID Pass given by event 741 unlocks event 743) is not proven as an item: " + s.what);
        }
    }
    const int proven = fights + items + talkSteps + scenes + places;
    std::printf("studio: story: %d fights/duels, %d items, %d talks, %d scenes, %d places, %d unproven = %d proven of %zu steps (T28 had 16)\n", fights, items, talkSteps, scenes, places, unproven, proven, guide.steps.size());
    std::printf("studio: story: %d steps carry context lines, %d show what is said in the row\n", withContext, quoted);
    if (fights < 10) return fail(err, "fewer than 10 steps name a fight");
    if (proven <= 16) return fail(err, "no more steps are proven than before (" + std::to_string(proven) + ")");
    if (withContext < 40) return fail(err, "fewer than 40 steps carry context (how it starts, what comes next)");
    if (quoted < 8) return fail(err, "fewer than 8 step rows show what is said (a talk or the scene's first words)");
    for (const StoryGuideStep &s : guide.steps)
        if (s.value == 15) {
            const std::string egg = [] { for (const RefEntry &e : itemEntries()) if (e.key == "dw3:item/16") return e.title; return std::string(); }();
            if (egg.empty() || egg.rfind("item ", 0) == 0 || !has(s.what, egg)) return fail(err, "step 15 does not name the Digi-Egg it gives");
        }

    // Titles: with a browser (the window) and without one (the test profile), no flag or step shows WSTAGnnn.
    StageBrowser browser;
    scanStages(browser);
    usageReload();
    if (!noStageNames(usageCatalogue(&browser), "with the stage browser", err)) return false;
    usageReload();
    if (!noStageNames(usageCatalogue(nullptr), "without it", err)) return false;
    for (const StoryGuideStep &s : storyGuide(&browser).steps)
        if (s.chapter.empty() || has(s.chapter, "_") || has(s.chapter, "WSTAG")) return fail(err, "an area label is not a place name: " + s.chapter);
    return runNamesTest(err);
}
