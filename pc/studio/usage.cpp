// What the originals use; see usage.h.
#include "usage.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>

extern "C" {
#include "../core/json.h"
#include "../shim/port_paths.h"
}
#include "catalogue.h"
#include "connections.h"
#include "mechanics.h"
#include "i18n.h"
#include "places.h"
#include "stage_browser.h"
#include "story.h"
#include "story_parts.h"
#include "talk_text.h"

namespace fs = std::filesystem;

int usageExitStage(const ExtJson &slot) {
    const ExtJson *t = extJsonGet(&slot, "stage");
    if (t != nullptr && t->t == 0) return static_cast<int>(t->num);
    if (t != nullptr && t->t == 1 && t->str != nullptr) return std::atoi(t->str);
    const ExtJson *arg = extJsonGet(&slot, "arg"); // an original's slot (the export) holds the first game MODE of the stage it leads to, not its number
    return arg != nullptr && arg->t == 0 ? connectionStageOfMode(static_cast<int>(arg->num)) : 0;
}

namespace {

struct Json {
    ExtJson root{};
    bool ok = false;
    ~Json() { if (ok) extJsonFree(&root); }
};

bool loadJson(const fs::path &p, Json &out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    out.ok = extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out.root) == 0;
    return out.ok;
}

std::string lowerOf(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string stringOf(const ExtJson *j) { return j != nullptr && j->t == 1 && j->str != nullptr ? j->str : ""; }
long numberOf(const ExtJson *j, long fallback = 0) { return j != nullptr && j->t == 0 ? static_cast<long>(j->num) : fallback; }

// Where a value is used: the first few places are named, the rest counted.
struct Places {
    std::vector<std::string> names;
    int total = 0;
    void add(const std::string &where) {
        total++;
        if (names.size() < 2 && std::find(names.begin(), names.end(), where) == names.end()) names.push_back(where);
    }
    std::string text() const {
        std::string out;
        for (const std::string &n : names) out += (out.empty() ? "" : ", ") + n;
        const int more = total - static_cast<int>(names.size());
        if (more > 0) out += " " + trf("(+%d more)", more);
        return out;
    }
};

struct Flag {
    Places setBy, readBy;
    int rank = 0;       // how well `plain` says what sets the flag: 5 a talk's line, 4 a story step, 3 a named character, 2 the story code, 1 an actor, slot or event
    std::string plain;  // the plain title (see plainOf)
    int setStage = -1;  // the stage of the best setter
    int readStage = -1; // the first stage that reads it
    long band = -1;     // the lowest story step a row or a step ties it to
};

// The lowest story step an owner's or a talk's conditions ask for ("progress" rows that must hold), -1 for none.
long bandOf(const ExtJson *list) {
    long best = -1;
    for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
        const ExtJson &r = list->v[i];
        if (r.t != 4 || r.n < 2 || r.v[0].t != 1 || r.v[0].str == nullptr || std::strcmp(r.v[0].str, "progress") != 0 || r.v[1].t != 0) continue;
        if (r.n >= 3 && r.v[2].t == 0 && r.v[2].num == 0) continue; // "is not"
        const long v = static_cast<long>(r.v[1].num);
        best = best < 0 ? v : std::min(best, v);
    }
    return best;
}

long lowest(long a, long b) { return a < 0 ? b : b < 0 ? a : std::min(a, b); }

std::unique_ptr<UsageCatalogue> gUsage;
size_t gUsageFor = static_cast<size_t>(-1);

struct Builder {
    std::map<std::string, Flag> flags;
    std::map<long, Places> music, arenas;
    std::map<std::string, Places> duels;
    std::string title; // the stage being read
    int stageNum = -1;
    StoryFights fights; // stage -> the encounter of each slot of its fourth battle area (the one event battles use)
    std::map<std::string, StoryTalkInfo> talks;   // "stage/actor/talk": who says it and the first words (story context)
    std::map<std::string, StoryEventInfo> events; // "stage/event": the first line worth reading of an event
    const std::map<std::string, std::string> *titles = nullptr; // "s330" -> the place's name
    long textFile = -1; // the stage's text file number: a talk's "entry" is a line of it

    // What one row of an owner says about the flags it names.
    struct Ctx {
        std::string owner, talkText;
        long character = -1, band = -1;
        bool slot = false; // the owner is a slot of the stage (an exit, a trigger...): "Exit to Central Park in Digi Port"
    };

    // The condition and action rows of one owner ("actor 3", "slot 2"): a "flag" row is read in a condition and written in an action.
    void rows(const ExtJson *list, bool action, const Ctx &cx) {
        const std::string &owner = cx.owner;
        const long character = cx.character;
        for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
            const ExtJson &r = list->v[i];
            if (r.t != 4 || r.n < 2 || r.v[0].t != 1 || r.v[1].t != 1 || r.v[0].str == nullptr || r.v[1].str == nullptr) {
                continue;
            }
            const std::string kind = r.v[0].str, arg = r.v[1].str;
            const std::string where = cx.slot ? trf("%s in %s", owner.c_str(), title.c_str()) : owner + " " + trf("of %s", title.c_str());
            if (kind == "flag") {
                Flag &f = flags[arg];
                (action ? f.setBy : f.readBy).add(where);
                f.band = lowest(f.band, cx.band);
                if (!action && f.readStage < 0) f.readStage = stageNum;
                if (action) {
                    std::string who = character >= 0 && findCharacter(catalogue(), static_cast<int>(character), "") != nullptr ? findCharacter(catalogue(), static_cast<int>(character), "")->name : "";
                    int rank = 1;
                    std::string plain = cx.slot ? trf("%s in %s", owner.c_str(), title.c_str()) : trf("%s of %s", owner.c_str(), title.c_str());
                    if (!cx.talkText.empty()) {
                        rank = 5;
                        plain = who.empty() ? "\"" + cx.talkText + "\"" : trf("%s says \"%s\"", who.c_str(), cx.talkText.c_str());
                    } else if (!who.empty()) {
                        rank = 3;
                        plain = trf("%s at %s", who.c_str(), title.c_str());
                    }
                    if (rank > f.rank) {
                        f.rank = rank;
                        f.plain = plain;
                        f.setStage = stageNum;
                    }
                }
            }
            if (kind == "card-battle") {
                std::string who = owner;
                if (character >= 0) {
                    const CharacterEntry *c = findCharacter(catalogue(), static_cast<int>(character), "");
                    if (c != nullptr && !c->name.empty()) who = c->name;
                }
                duels[arg].add(who + " " + trf("of %s", title.c_str()));
            }
        }
    }

    // The words of a talk in the Studio's language: the game's line of the user's export, else the line the stage.json stored.
    std::string talkOf(const ExtJson *talk) const {
        const long entry = numberOf(extJsonGet(talk, "entry"), -1);
        std::string raw = entry >= 0 && textFile > 0 ? gameTalkLine(static_cast<int>(textFile), static_cast<int>(entry)) : "";
        if (raw.empty()) raw = stringOf(extJsonGet(talk, "preview"));
        return talkWords(raw, 40);
    }

    // What to call an actor: the character's name, else the first words of what it says, else its number.
    std::string actorName(const ExtJson &o, int i) const {
        const long character = numberOf(extJsonGet(&o, "character"), -1);
        const CharacterEntry *c = character >= 0 ? findCharacter(catalogue(), static_cast<int>(character), "") : nullptr;
        if (c != nullptr && !c->name.empty()) return c->name;
        const ExtJson *talks = extJsonGet(&o, "talks");
        const std::string words = talks != nullptr && talks->t == 4 && talks->n > 0 ? talkOf(&talks->v[0]) : "";
        if (!words.empty()) return "\"" + words + "\"";
        return character >= 0 ? trf("character %d", static_cast<int>(character)) : trf("actor %d", i + 1);
    }

    // What to call an event: the first words of the talk it starts with, else its number.
    std::string eventName(const ExtJson &o, int i) const {
        const ExtJson *text = extJsonGet(&o, "text");
        const long file = text != nullptr ? numberOf(extJsonGet(text, "file"), -1) : -1, entry = text != nullptr ? numberOf(extJsonGet(text, "entry"), -1) : -1;
        const std::string words = file > 0 && entry >= 0 ? talkWords(gameTalkLine(static_cast<int>(file), static_cast<int>(entry)), 40) : "";
        return words.empty() ? trf("event %d", i + 1) : "\"" + words + "\"";
    }

    // What a slot is, in the places' words: "Exit to Central Park", "Dig hole", "Event trigger: <first words of its event>".
    std::string slotName(const ExtJson &slot) const {
        std::string dest, evWords;
        const long arg = numberOf(extJsonGet(&slot, "arg"), -1);
        const PlaceKind kind = placeKindOfJson(slot);
        if (kind == PlaceKind::Exit || kind == PlaceKind::LaunchOut) {
            const int stage = usageExitStage(slot);
            const auto it = titles != nullptr && stage > 0 ? titles->find("s" + std::to_string(stage)) : std::map<std::string, std::string>::const_iterator();
            dest = titles != nullptr && stage > 0 && it != titles->end() ? it->second : stage > 0 ? trf("stage %d", stage) : "";
        } else if (kind == PlaceKind::EventTrigger) {
            const auto it = events.find(std::to_string(stageNum) + "/" + std::to_string(arg));
            if (it != events.end()) evWords = it->second.words;
        }
        return placeSlotWords(slot, dest, evWords);
    }

    void owner(const ExtJson &o, const std::string &name, int actor = -1, bool slot = false) {
        const long character = numberOf(extJsonGet(&o, "character"), -1);
        Ctx cx;
        cx.owner = name;
        cx.slot = slot;
        cx.character = character;
        cx.band = bandOf(extJsonGet(&o, "conditions"));
        rows(extJsonGet(&o, "conditions"), false, cx);
        rows(extJsonGet(&o, "actions"), true, cx);
        const ExtJson *talks = extJsonGet(&o, "talks");
        for (int t = 0; talks != nullptr && talks->t == 4 && t < talks->n; t++) {
            Ctx tc = cx;
            tc.band = lowest(cx.band, bandOf(extJsonGet(&talks->v[t], "conditions")));
            tc.talkText = talkOf(&talks->v[t]);
            if (actor >= 0) { // the story context: who says this talk and what (the actor's character, else the speaker of the line)
                const long entry = numberOf(extJsonGet(&talks->v[t], "entry"), -1);
                const std::string raw = entry >= 0 && textFile > 0 ? gameTalkLine(static_cast<int>(textFile), static_cast<int>(entry)) : "";
                const CharacterEntry *ch = character >= 0 ? findCharacter(catalogue(), static_cast<int>(character), "") : nullptr;
                StoryTalkInfo info;
                info.who = ch != nullptr && !ch->name.empty() ? ch->name : talkSpeaker(raw);
                info.words = tc.talkText;
                this->talks[std::to_string(stageNum) + "/" + std::to_string(actor) + "/" + std::to_string(t)] = info;
            }
            rows(extJsonGet(&talks->v[t], "conditions"), false, tc);
            rows(extJsonGet(&talks->v[t], "actions"), true, tc);
        }
    }

    void stage(const ExtJson &s) {
        const ExtJson *actors = extJsonGet(&s, "actors"), *slots = extJsonGet(&s, "slots"), *events = extJsonGet(&s, "events");
        textFile = numberOf(extJsonGet(&s, "textFile"), -1);
        for (int i = 0; events != nullptr && events->t == 4 && i < events->n; i++) { // what each event opens with (before the slots name their triggers)
            const ExtJson *text = extJsonGet(&events->v[i], "text");
            const long id = numberOf(extJsonGet(&events->v[i], "id"), -1), file = text != nullptr ? numberOf(extJsonGet(text, "file"), -1) : -1, entry = text != nullptr ? numberOf(extJsonGet(text, "entry"), -1) : -1;
            if (id < 0 || file <= 0 || entry < 0) continue;
            const std::string raw = gameTalkLine(static_cast<int>(file), static_cast<int>(entry));
            StoryEventInfo info;
            info.speaker = talkSpeaker(raw);
            info.words = talkWords(raw, 60);
            if (!info.words.empty()) this->events[std::to_string(stageNum) + "/" + std::to_string(id)] = info;
        }
        for (int i = 0; actors != nullptr && actors->t == 4 && i < actors->n; i++) owner(actors->v[i], actorName(actors->v[i], i), static_cast<int>(numberOf(extJsonGet(&actors->v[i], "index"), i)));
        for (int i = 0; slots != nullptr && slots->t == 4 && i < slots->n; i++) owner(slots->v[i], slotName(slots->v[i]), -1, true);
        for (int i = 0; events != nullptr && events->t == 4 && i < events->n; i++) owner(events->v[i], eventName(events->v[i], i));
        const long own = numberOf(extJsonGet(&s, "music"), 0);
        if (own != 0) music[own].add(title);
        const ExtJson *battles = extJsonGet(&s, "battles");
        const ExtJson *areas = battles != nullptr ? extJsonGet(battles, "areas") : nullptr;
        for (int a = 0; areas != nullptr && areas->t == 4 && a < areas->n; a++) {
            const ExtJson *slotList = extJsonGet(&areas->v[a], "slots");
            if (numberOf(extJsonGet(&areas->v[a], "area")) == 4) // src/field/field_mode/battle.c: an event battle k starts slot k of the fourth area
                for (int k = 0; slotList != nullptr && slotList->t == 4 && k < slotList->n; k++) fights[stageNum].push_back(static_cast<int>(numberOf(extJsonGet(&slotList->v[k], "encounter"))));
            for (int k = 0; slotList != nullptr && slotList->t == 4 && k < slotList->n; k++) {
                const ExtJson &b = slotList->v[k];
                if (numberOf(extJsonGet(&b, "encounter")) <= 0) continue; // an empty slot is no fight
                const long m = numberOf(extJsonGet(&b, "music")), f = numberOf(extJsonGet(&b, "stage"));
                if (m != 0) music[m].add(title);
                arenas[f].add(title);
            }
        }
    }
};

// A battle music code (include/engine/sound.h MUSIC(bank, n): 0x60000000 | bank << 18 | n) as a person reads it: the kind of music by the name of the sound
// bank's folder (BATL00, BOSS01...) and the song of the bank when it is not the first.
std::string musicName(long code) {
    static std::map<int, std::string> banks;
    static std::string seen;
    char dataBuf[PP_CAP];
    const bool have = portPath(PP_DATA, dataBuf, sizeof dataBuf) != 0;
    const std::string dir = have ? (fs::path(dataBuf) / "audio").string() : "";
    if (seen != dir) {
        seen = dir;
        banks.clear();
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::ifstream in(it->path() / "bank.json");
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const size_t at = text.find("\"bank_id\"");
            if (at != std::string::npos) banks[std::atoi(text.c_str() + text.find(':', at) + 1)] = it->path().filename().string();
        }
    }
    if ((code & 0x60000000L) != 0x60000000L) return trf("music code %ld", code);
    const int bank = static_cast<int>((code >> 18) & 0x7F), song = static_cast<int>(code & 0x3FFFF);
    const auto it = banks.find(bank);
    if (it == banks.end()) return trf("music of sound bank %d", bank);
    const std::string &f = it->second;
    std::string kind = f.rfind("BATL", 0) == 0 ? tr("Battle music") : f.rfind("BOSS", 0) == 0 ? tr("Boss music") : f.rfind("CBTL", 0) == 0 ? tr("Card battle music") : tr("Music");
    kind += " " + f;
    return song == 0 ? kind : kind + ", " + trf("song %d", song);
}

RefEntry entry(const std::string &key, const std::string &title) {
    RefEntry e;
    e.key = key;
    e.title = title;
    e.search = lowerOf(key + " " + title);
    return e;
}

std::unique_ptr<UsageCatalogue> build(const StageBrowser *browser) {
    std::unique_ptr<UsageCatalogue> out(new UsageCatalogue());
    char data[PP_CAP];
    if (!portPath(PP_DATA, data, sizeof data)) return out;
    std::map<std::string, std::string> titles; // "s330" -> "Central Park" (only real place names: the stage file's own name is no title)
    for (const OriginalStage &o : browser != nullptr && !browser->originals.empty() ? browser->originals : knownOriginalStages())
        if (!o.title.empty() && o.title.rfind("WSTAG", 0) != 0) titles[o.name] = o.title;
    std::vector<fs::path> dirs;
    std::error_code ec;
    for (const fs::directory_entry &e : fs::directory_iterator(fs::path(data) / "stages", ec))
        if (e.is_directory() && fs::exists(e.path() / "stage.json")) dirs.push_back(e.path());
    std::sort(dirs.begin(), dirs.end());
    Builder b;
    b.titles = &titles;
    for (const fs::path &d : dirs) {
        Json j;
        if (!loadJson(d / "stage.json", j)) continue;
        const std::string name = d.filename().string();
        b.stageNum = name.size() > 1 ? std::atoi(name.c_str() + 1) : -1;
        b.title = titles[name].empty() ? trf("stage %d", b.stageNum) : titles[name];
        b.stage(j.root);
        out->stages++;
    }
    out->evidence.fights = b.fights;
    out->evidence.talks = b.talks;
    out->evidence.events = b.events;
    // The stage code sets and checks flags the data never shows (story_steps.inc): they join the flags the rows name.
    const StoryData &story = storyData();
    std::map<const StoryStep *, StoryMilestone> mile; // what the player does to reach each step
    for (const StoryStep &step : story.steps) mile[&step] = storyMilestone(browser, step, out->evidence);
    for (const int stage : storyStages()) {
        const std::string place = storyPlaceTitle(browser, stage), where = trf("the story code of %s", place.c_str());
        for (const std::string &k : storyStageFlagsSet(stage)) {
            Flag &f = b.flags[k];
            f.setBy.add(where);
            if (f.rank < 2) {
                f.rank = 2;
                f.plain = trf("Story code in %s", place.c_str());
                f.setStage = stage;
            }
        }
        for (const std::string &k : storyStageFlagsRead(stage)) {
            Flag &f = b.flags[k];
            f.readBy.add(where);
            if (f.readStage < 0) f.readStage = stage;
        }
    }
    for (const StoryStep &step : story.steps) { // a flag a step's function sets belongs to that step
        for (const std::string &k : step.flags) {
            Flag &f = b.flags[k];
            f.band = lowest(f.band, step.value);
            if (f.rank < 4) {
                f.rank = 4;
                f.plain = mile[&step].title;
                f.setStage = step.stage;
            }
        }
    }
    struct Sorted {
        int when, chapter;  // the step the flag belongs to (else the step it matters from), then the area's place in the story
        long band;
        std::string key;
    };
    std::vector<Sorted> order;
    for (auto &kv : b.flags) {
        Flag &f = kv.second;
        std::string area = f.setStage >= 0 ? storyAreaOf(f.setStage) : "";
        if (area.empty() && f.readStage >= 0) area = storyAreaOf(f.readStage);
        if (f.plain.empty()) {
            // no name: say where the flag is used (the code stays in the hover); only a flag nothing sets or reads shows its code
            if (f.setBy.total > 0) f.plain = trf("Set by %s", f.setBy.text().c_str());
            else if (f.readStage >= 0) f.plain = trf("Checked at %s", storyPlaceTitle(browser, f.readStage).c_str());
            else if (f.readBy.total > 0) f.plain = trf("Read by %s", f.readBy.text().c_str());
            else f.plain = trf("Flag %s", kv.first.c_str());
        }
        FlagStory fs;
        fs.area = area;
        fs.plain = f.plain;
        fs.band = static_cast<int>(f.band);
        fs.stage = f.setStage;
        fs.talk = f.rank == 5;
        const StoryStep *m = f.band >= 0 ? storyMilestoneStep(area, static_cast<int>(f.band)) : nullptr;
        fs.step = m != nullptr ? m->value : -1;
        const int placeStage = f.setStage >= 0 ? f.setStage : f.readStage;
        fs.detail = placeStage >= 0 ? storyPlaceTitle(browser, placeStage) : "";
        if (f.band >= 0) fs.detail += (fs.detail.empty() ? "" : "  -  ") + trf("from step %d", static_cast<int>(f.band));
        out->flagStory[kv.first] = fs;
        order.push_back({fs.step >= 0 ? fs.step : f.band >= 0 ? static_cast<int>(f.band) : 1 << 20, storyChapterOrder(area), f.band < 0 ? 1 << 20 : f.band, kv.first});
    }
    std::sort(order.begin(), order.end(), [](const Sorted &a, const Sorted &c) {
        if (a.when != c.when) return a.when < c.when; // the story's order, never grouped by area
        if (a.band != c.band) return a.band < c.band;
        if (a.chapter != c.chapter) return a.chapter < c.chapter;
        return a.key < c.key;
    });
    for (const Sorted &o : order) {
        const Flag &f = b.flags[o.key];
        const FlagStory &fs = out->flagStory[o.key];
        RefEntry e = entry(o.key, f.plain);
        e.tip = o.key + "\n" + f.plain;
        if (f.setBy.total > 0) e.tip += "\n" + trf("set by %s", f.setBy.text().c_str());
        if (f.readBy.total > 0) e.tip += "\n" + trf("read by %s", f.readBy.text().c_str());
        const StoryStep *m = fs.step >= 0 ? storyStepOf(fs.step) : nullptr;
        // chronological: the header is the step (the area is a label on the row), and the flags no step ties to come last
        const std::string part = m != nullptr ? storyPartLabelOfProgress(m->value) : fs.band >= 0 ? storyPartLabelOfProgress(fs.band) : std::string();
        e.group = !part.empty() ? part : tr("Other flags"); // the part of the walkthrough; the milestone is the dim line under it
        e.subgroup = m != nullptr ? trf("Step %d: %s", m->value, mile[m].title.c_str()) : fs.band >= 0 ? trf("From step %d", fs.band) : "";
        e.detail = (fs.area.empty() ? "" : storyChapterTitle(browser, fs.area) + "  -  ") + fs.detail;
        e.search = lowerOf(o.key + " " + f.plain + " " + e.detail + " " + e.group + " " + e.subgroup + " " + e.tip);
        out->flags.push_back(std::move(e));
    }
    std::vector<const StoryStep *> firsts; // the story steps in story order (the area is a label on the row)
    for (const StoryStep &st : story.steps) {
        const bool seen = std::any_of(firsts.begin(), firsts.end(), [&](const StoryStep *p) { return p->value == st.value; });
        if (!seen) firsts.push_back(&st);
    }
    for (const StoryStep *st : firsts) {
        RefEntry e = entry(std::to_string(st->value), mile[st].title);
        const StoryContext ctx = storyContext(browser, *st, storyNextStep(st->value), out->evidence);
        e.group = storyPartLabelOfProgress(st->value); // the picker lists the steps under their part of the walkthrough
        e.detail = trf("progress %d", st->value) + "  -  " + storyChapterTitle(browser, st->area) + (ctx.summary.empty() ? "" : "  -  " + ctx.summary);
        e.tip = std::to_string(st->value) + "\n" + trf("step %d: %s", st->value, mile[st].title.c_str());
        for (const std::string &l : ctx.lines) e.tip += "\n" + l;
        e.search = lowerOf(std::to_string(st->value) + " " + e.group + " " + e.title + " " + e.detail + " " + e.tip);
        out->progress.push_back(std::move(e));
    }
    for (const auto &m : b.music) out->music.push_back(entry(std::to_string(m.first), musicName(m.first) + "  -  " + trf("used by %s", m.second.text().c_str())));
    for (const auto &a : b.arenas)
        out->arenas.push_back(entry(std::to_string(a.first), mechArenaName(a.first) + "  -  " + trf("used by %s", a.second.text().c_str())));
    for (const auto &d : b.duels) out->duels.push_back(entry(d.first, trf("duel with %s", d.second.text().c_str())));
    return out;
}

} // namespace

const UsageCatalogue &usageCatalogue(const StageBrowser *browser) {
    const size_t now = browser == nullptr ? 0 : browser->originals.size() + 1;
    if (!gUsage || (browser != nullptr && gUsageFor != now)) { // without a browser the list built last (with or without titles) serves
        gUsage = build(browser);
        gUsageFor = now;
    }
    return *gUsage;
}

void usageReload() { gUsage.reset(); }

std::string usageStepTitle(int value, bool withPartTitle) {
    for (const RefEntry &e : usageCatalogue(nullptr).progress)
        if (e.key == std::to_string(value)) {
            const StoryPart *part = storyPartOfProgress(value);
            const std::string head = part == nullptr ? std::string() : withPartTitle || part->number == kStoryExtraPart ? storyPartLabel(*part) : trf("Part %d", part->number);
            return (head.empty() ? "" : head + "  -  ") + trf("step %d: %s", value, e.title.c_str());
        }
    return "";
}
