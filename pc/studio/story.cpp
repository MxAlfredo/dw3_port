// The story facts; see story.h.
#include "story.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "behaviour.h"
#include "catalogue.h"
#include "i18n.h"
#include "stage_browser.h"

namespace {

struct StoryStepFact {
    int value, stage;
    const char *func, *area, *items, *flags, *eventBattles, *cardBattles, *chainBattles, *chainCards, *chainItems, *chainTalks, *chainScenes, *start;
};
struct StoryStageFact {
    int stage;
    const char *area, *flagsSet, *flagsRead, *progressRead;
};
#include "story_steps.inc"

std::vector<std::string> words(const char *s) {
    std::vector<std::string> out;
    std::string cur;
    for (; *s != '\0'; s++) {
        if (*s == ' ') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += *s;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

const StoryStageFact *stageFact(int stage) {
    for (const StoryStageFact &f : kStoryStageFacts)
        if (f.stage == stage) return &f;
    return nullptr;
}

StoryData build() {
    StoryData d;
    for (const StoryStepFact &f : kStoryStepFacts) {
        StoryStep s;
        s.value = f.value;
        s.stage = f.stage;
        s.stageName = "s" + std::to_string(f.stage);
        s.func = f.func;
        if (s.func.rfind("endEvent", 0) == 0) s.eventId = std::atoi(f.func + 8);
        s.area = f.area;
        s.items = words(f.items);
        s.flags = words(f.flags);
        for (const std::string &k : words(f.eventBattles)) s.fights.push_back(std::to_string(f.stage) + "/" + k); // the function's own battles are of its stage
        for (const std::string &k : words(f.chainBattles)) s.fights.push_back(k);                         // the chain's are "stage/k" already
        s.duels = words(f.cardBattles);
        for (const std::string &k : words(f.chainCards)) s.duels.push_back(k);
        s.unlockItems = words(f.chainItems);
        s.talks = words(f.chainTalks);
        s.scenes = words(f.chainScenes);
        s.start = words(f.start);
        d.steps.push_back(std::move(s));
    }
    std::stable_sort(d.steps.begin(), d.steps.end(), [](const StoryStep &a, const StoryStep &b) { return a.value != b.value ? a.value < b.value : a.stage < b.stage; });
    std::map<std::string, StoryChapter> byArea;
    for (const StoryStageFact &f : kStoryStageFacts) byArea[f.area].area = f.area;
    for (size_t i = 0; i < d.steps.size(); i++) {
        StoryChapter &c = byArea[d.steps[i].area];
        c.area = d.steps[i].area;
        c.steps.push_back(static_cast<int>(i));
        const int v = d.steps[i].value;
        c.first = c.first < 0 ? v : std::min(c.first, v);
        c.last = std::max(c.last, v);
    }
    for (auto &kv : byArea) d.chapters.push_back(kv.second);
    std::stable_sort(d.chapters.begin(), d.chapters.end(), [](const StoryChapter &a, const StoryChapter &b) {
        if ((a.first < 0) != (b.first < 0)) return a.first >= 0;
        if (a.first != b.first) return a.first < b.first;
        return a.area < b.area;
    });
    return d;
}

bool isPlaceName(const std::string &t) { return !t.empty() && t.rfind("WSTAG", 0) != 0; } // the stage file's own name is no place name

const OriginalStage *originalOf(const StageBrowser *browser, int stage) {
    const std::vector<OriginalStage> &list = browser != nullptr && !browser->originals.empty() ? browser->originals : knownOriginalStages();
    const std::string name = "s" + std::to_string(stage);
    for (const OriginalStage &o : list)
        if (o.name == name) return &o;
    return nullptr;
}

std::string itemName(const std::string &token) { // "kind:id": the game's item id is the second number (the kind is not read by the game)
    const size_t c = token.find(':');
    const std::string key = "dw3:item/" + (c == std::string::npos ? token : token.substr(c + 1));
    for (const RefEntry &e : itemEntries())
        if (e.key == key) return e.title.empty() ? key : e.title;
    return trf("item %s", token.substr(c == std::string::npos ? 0 : c + 1).c_str());
}

} // namespace

std::string storyItemName(const std::string &token) { return itemName(token); }

const StoryData &storyData() {
    static const StoryData d = build();
    return d;
}

std::string storyAreaOf(int stage) {
    const StoryStageFact *f = stageFact(stage);
    return f != nullptr ? f->area : "";
}

int storyChapterOrder(const std::string &area) {
    const StoryData &d = storyData();
    for (size_t i = 0; i < d.chapters.size(); i++)
        if (d.chapters[i].area == area) return static_cast<int>(i);
    return 1 << 20;
}

std::string storyAreaTitle(const std::string &area) {
    if (area.empty()) return tr("Other");
    std::string out;
    bool up = true;
    for (char c : area) {
        if (c == '_') {
            out += ' ';
            up = true;
        } else {
            out += up ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
            up = false;
        }
    }
    return out;
}

std::vector<int> storyStages() {
    std::vector<int> out;
    for (const StoryStageFact &f : kStoryStageFacts) out.push_back(f.stage);
    return out;
}

std::vector<std::string> storyStageFlagsSet(int stage) {
    const StoryStageFact *f = stageFact(stage);
    return f != nullptr ? words(f->flagsSet) : std::vector<std::string>();
}

std::vector<std::string> storyStageFlagsRead(int stage) {
    const StoryStageFact *f = stageFact(stage);
    return f != nullptr ? words(f->flagsRead) : std::vector<std::string>();
}

std::string storyPlaceTitle(const StageBrowser *browser, int stage) {
    const OriginalStage *o = originalOf(browser, stage);
    return o != nullptr && isPlaceName(o->title) ? o->title : trf("stage %d", stage);
}

std::string storyChapterTitle(const StageBrowser *browser, const std::string &area) {
    std::map<std::string, int> votes; // the area names the chapter's stages show
    for (const int stage : storyStages()) {
        if (storyAreaOf(stage) != area) continue;
        const OriginalStage *o = originalOf(browser, stage);
        if (o != nullptr && !o->area.empty()) votes[o->area]++;
    }
    std::string best;
    int n = 0;
    for (const auto &kv : votes)
        if (kv.second > n) {
            best = kv.first;
            n = kv.second;
        }
    return best.empty() ? storyAreaTitle(area) : best;
}

const StoryStep *storyMilestoneStep(const std::string &area, int band) {
    const StoryData &d = storyData();
    const StoryStep *best = nullptr;
    for (const StoryChapter &c : d.chapters) {
        if (c.area != area) continue;
        for (const int i : c.steps) {
            const StoryStep &s = d.steps[static_cast<size_t>(i)];
            if (s.value <= band && (best == nullptr || s.value > best->value)) best = &s;
        }
    }
    return best;
}

namespace {

// "460/3/1" -> the stage number 460.
int stageOfKey(const std::string &key) { return std::atoi(key.c_str()); }

bool has(const std::vector<std::string> &v, const char *w) { return std::find(v.begin(), v.end(), w) != v.end(); }

// The first talk of the step's links whose character or line the data names.
const StoryTalkInfo *talkOf(const StoryStep &s, const StoryEvidence &ev, int *stage) {
    const StoryTalkInfo *best = nullptr;
    for (const std::string &k : s.talks) {
        const auto it = ev.talks.find(k);
        if (it == ev.talks.end()) continue;
        if (best == nullptr || (best->who.empty() && !it->second.who.empty())) {
            best = &it->second;
            *stage = stageOfKey(k);
        }
    }
    return best;
}

std::string quoted(const std::string &words) { return words.empty() ? "" : "\"" + words + "\""; }

} // namespace

StoryMilestone storyMilestone(const StageBrowser *browser, const StoryStep &s, const StoryEvidence &evidence) {
    StoryMilestone m;
    const std::string place = storyPlaceTitle(browser, s.stage);
    std::vector<std::string> enemies;
    for (const std::string &f : s.fights) { // "stage/k": slot k of that stage's event-battle area
        const size_t slash = f.find('/');
        const auto it = evidence.fights.find(std::atoi(f.c_str()));
        const size_t k = static_cast<size_t>(std::atoi(f.c_str() + slash + 1));
        if (it == evidence.fights.end() || k >= it->second.size() || it->second[k] <= 0) continue;
        const EncounterEntry *e = findEncounter(catalogue(), std::to_string(it->second[k]));
        if (e != nullptr && std::find(enemies.begin(), enemies.end(), e->title) == enemies.end()) enemies.push_back(e->title);
    }
    std::string who;
    for (const std::string &e : enemies) who += (who.empty() ? "" : "; ") + e;
    std::string items;
    for (const std::string &i : s.items) items += (items.empty() ? "" : ", ") + itemName(i);
    std::string head;
    if (!s.fights.empty()) {
        m.kind = StoryMilestoneKind::Fight;
        head = who.empty() ? trf("Win a fight in %s", place.c_str()) : trf("Beat %s in %s", who.c_str(), place.c_str());
    } else if (!s.duels.empty()) {
        m.kind = StoryMilestoneKind::Duel;
        const CharacterEntry *ch = findCharacter(catalogue(), std::atoi(s.duels[0].c_str()), "");
        head = ch != nullptr && !ch->name.empty() ? trf("Win a card duel against %s in %s", ch->name.c_str(), place.c_str()) : trf("Win a card duel in %s", place.c_str());
    }
    if (m.kind != StoryMilestoneKind::None) {
        m.title = items.empty() ? head : trf("%s, then get %s", head.c_str(), items.c_str());
    } else if (!items.empty()) {
        m.kind = StoryMilestoneKind::Item;
        m.title = trf("Get %s in %s", items.c_str(), place.c_str());
    } else if (!s.unlockItems.empty()) { // the event before gives an item, and that item's flag lets this event start
        std::string got;
        for (const std::string &i : s.unlockItems) got += (got.empty() ? "" : ", ") + itemName(i);
        m.kind = StoryMilestoneKind::Item;
        m.title = trf("Get %s in %s", got.c_str(), storyPlaceTitle(browser, s.scenes.empty() ? s.stage : stageOfKey(s.scenes[0])).c_str());
    } else if (!s.talks.empty()) {
        int stage = s.stage;
        const StoryTalkInfo *t = talkOf(s, evidence, &stage);
        m.kind = StoryMilestoneKind::Talk;
        m.title = t != nullptr && !t->who.empty() ? trf("Talk to %s in %s", t->who.c_str(), storyPlaceTitle(browser, stage).c_str()) : trf("Talk to someone in %s", storyPlaceTitle(browser, s.talks.empty() ? s.stage : stageOfKey(s.talks[0])).c_str());
    } else if (!s.scenes.empty()) {
        m.kind = StoryMilestoneKind::Scene;
        m.title = trf("Watch the next scene in %s", place.c_str());
    } else if (has(s.start, "slot")) {
        m.kind = StoryMilestoneKind::Place;
        m.title = trf("Step on the story spot in %s", place.c_str());
    } else if (has(s.start, "arrive")) {
        m.kind = StoryMilestoneKind::Place;
        m.title = trf("Go to %s", place.c_str());
    } else {
        m.title = trf("Story moves on in %s", place.c_str());
    }
    return m;
}

StoryContext storyContext(const StageBrowser *browser, const StoryStep &s, const StoryStep *next, const StoryEvidence &evidence) {
    StoryContext c;
    const std::string place = storyPlaceTitle(browser, s.stage);
    // how the event starts
    if (has(s.start, "slot")) c.lines.push_back(trf("It starts when you step on its trigger in %s.", place.c_str()));
    else if (has(s.start, "arrive")) c.lines.push_back(trf("It starts when you arrive in %s with the story at the step before.", place.c_str()));
    int talkStage = s.stage;
    const StoryTalkInfo *t = talkOf(s, evidence, &talkStage);
    std::string said;
    if (t != nullptr) {
        said = t->words.empty() ? "" : quoted(t->words);
        c.lines.push_back(!t->who.empty() && !said.empty() ? trf("%s says %s in %s.", t->who.c_str(), said.c_str(), storyPlaceTitle(browser, talkStage).c_str())
                          : !t->who.empty() ? trf("Talk to %s in %s.", t->who.c_str(), storyPlaceTitle(browser, talkStage).c_str()) : trf("A talk in %s lets it start.", storyPlaceTitle(browser, talkStage).c_str()));
    }
    // what the events before it say
    // a step whose milestone is a fight follows the event that holds that fight: it comes after the fight (the words of that event are said before it)
    const bool afterFight = !s.fights.empty();
    for (const std::string &k : s.scenes) {
        const auto it = evidence.events.find(k);
        const std::string where = storyPlaceTitle(browser, stageOfKey(k));
        if (afterFight) {
            c.lines.push_back(trf("It comes after the fight in %s.", where.c_str()));
            break;
        }
        if (it == evidence.events.end() || it->second.words.empty()) continue;
        const std::string line = quoted(it->second.words);
        c.lines.push_back(!it->second.speaker.empty() ? trf("It comes after a scene in %s: %s says %s", where.c_str(), it->second.speaker.c_str(), line.c_str())
                                                      : trf("It comes after a scene in %s: %s", where.c_str(), line.c_str()));
        break;
    }
    // the event of the step itself: the first words worth reading
    std::string scene;
    if (s.eventId >= 0) {
        const auto it = evidence.events.find(std::to_string(s.stage) + "/" + std::to_string(s.eventId));
        if (it != evidence.events.end() && !it->second.words.empty()) {
            scene = quoted(it->second.words);
            c.lines.push_back(!it->second.speaker.empty() ? trf("The scene: %s says %s", it->second.speaker.c_str(), scene.c_str()) : trf("The scene: %s", scene.c_str()));
        }
    }
    if (!s.items.empty() || !s.unlockItems.empty()) {
        std::string got;
        for (const std::string &i : s.items.empty() ? s.unlockItems : s.items) got += (got.empty() ? "" : ", ") + itemName(i);
        c.lines.push_back(trf("You get %s.", got.c_str()));
    }
    std::string go;
    if (next != nullptr) {
        go = trf("Then the story goes on in %s", storyPlaceTitle(browser, next->stage).c_str());
        c.lines.push_back(trf("Next: step %d in %s.", next->value, storyPlaceTitle(browser, next->stage).c_str()));
    }
    c.summary = !scene.empty() ? scene : !said.empty() ? said : go;
    if (!scene.empty() && !go.empty()) c.summary += "  >  " + storyPlaceTitle(browser, next->stage);
    return c;
}

const StoryStep *storyNextStep(int value) {
    for (const StoryStep &s : storyData().steps)
        if (s.value > value) return &s;
    return nullptr;
}

const StoryStep *storyStepOf(int value) {
    for (const StoryStep &s : storyData().steps)
        if (s.value == value) return &s;
    return nullptr;
}
