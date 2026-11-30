// An actor's behaviour; see behaviour.h.
#include "behaviour.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <memory>
#include <sstream>

#include "edit_commands.h"
#include "mod_texts.h"
#include "talk_text.h"
#include "usage.h"
#include "i18n.h"
#include "item_groups.h"

extern "C" {
#include "../core/json.h"
#include "../core/stage_vocab.h"
#include "../shim/emote_mods.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

namespace {

std::string jsonOf(const ExtJson &j) {
    ExtJsonBuf b = {};
    extJsonPutValue(&b, &j, 0);
    std::string s = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return s;
}

std::string quoted(const std::string &s) {
    ExtJsonBuf b = {};
    extJsonPutString(&b, s.c_str());
    std::string out = b.data != nullptr ? b.data : "\"\"";
    extJsonBufFree(&b);
    return out;
}

std::string numberText(double d) {
    ExtJsonBuf b = {};
    extJsonPutNumber(&b, d);
    std::string out = b.data != nullptr ? b.data : "0";
    extJsonBufFree(&b);
    return out;
}

Row rowOf(const ExtJson &j) {
    Row r;
    bool plain = j.t == 4 && j.n >= 1 && j.v[0].t == 1;
    for (int i = 0; plain && i < j.n; i++) plain = j.v[i].t == 0 || j.v[i].t == 1;
    if (!plain) {
        r.opaque = true;
        r.json = jsonOf(j);
        return r;
    }
    for (int i = 0; i < j.n; i++) {
        Arg a;
        a.num = j.v[i].t == 0;
        a.n = j.v[i].num;
        if (!a.num) a.s = j.v[i].str != nullptr ? j.v[i].str : "";
        r.a.push_back(a);
    }
    return r;
}

std::vector<Row> rowsOf(const ExtJson *list) {
    std::vector<Row> out;
    if (list == nullptr || list->t != 4) return out;
    for (int i = 0; i < list->n; i++) out.push_back(rowOf(list->v[i]));
    return out;
}

std::string rowsJson(const std::vector<Row> &rows) {
    std::string out = "[";
    for (size_t i = 0; i < rows.size(); i++) out += (i ? ", " : "") + rowJson(rows[i]);
    return out + "]";
}

} // namespace

std::string rowJson(const Row &r) {
    if (r.opaque) return r.json;
    std::string out = "[";
    for (size_t i = 0; i < r.a.size(); i++) out += (i ? ", " : "") + (r.a[i].num ? numberText(r.a[i].n) : quoted(r.a[i].s));
    return out + "]";
}

std::string talkWordsOf(const StageView &v, const Talk &t, size_t maxChars) {
    if (!t.text.empty()) {
        const std::string name = ModTexts::shortName(t.text, v.mod);
        if (name.empty()) return "";
        const int order[3] = {2, 1, 0}; // kTextLangs: eng, spa, es-419
        for (int k = i18nLanguage() == StudioLang::Spanish ? 0 : 2; k < 3; k++) {
            const std::string *line = v.texts.lang[order[k]].find(name);
            if (line != nullptr && !line->empty()) return talkWords(*line, maxChars);
        }
        return "";
    }
    return t.hasEntry && v.stage.hasTextFile ? talkWords(gameTalkLine(v.stage.textFile, t.entry), maxChars) : std::string();
}

Behaviour behaviourOf(const CoreItem &actor) {
    Behaviour b;
    b.conditions = rowsOf(extJsonGet(&actor.rest, "conditions"));
    const ExtJson *talks = extJsonGet(&actor.rest, "talks");
    if (talks == nullptr || talks->t != 4) return b;
    for (int i = 0; i < talks->n; i++) {
        const ExtJson &o = talks->v[i];
        Talk t;
        if (o.t == 2) {
            for (int k = 0; k < o.n; k++) {
                std::string key = o.keys[k];
                if (key == "text" && o.v[k].t == 1 && o.v[k].str != nullptr) t.text = o.v[k].str;
                else if (key == "entry" && o.v[k].t == 0) { t.hasEntry = true; t.entry = static_cast<int>(o.v[k].num); }
                else if (key == "conditions") t.conditions = rowsOf(&o.v[k]);
                else if (key == "actions") t.actions = rowsOf(&o.v[k]);
                else t.extras.emplace_back(key, jsonOf(o.v[k]));
            }
        }
        b.talks.push_back(std::move(t));
    }
    return b;
}

void behaviourStore(CoreItem &actor, const Behaviour &b) {
    if (b.conditions.empty()) itemRemoveRest(actor, "conditions");
    else itemSetRestJson(actor, "conditions", rowsJson(b.conditions));
    if (b.talks.empty()) {
        itemRemoveRest(actor, "talks");
        return;
    }
    std::string out = "[";
    for (size_t i = 0; i < b.talks.size(); i++) {
        const Talk &t = b.talks[i];
        std::string o = "{";
        const char *sep = "";
        if (!t.text.empty()) { o += std::string(sep) + "\"text\": " + quoted(t.text); sep = ", "; }
        else if (t.hasEntry) { o += std::string(sep) + "\"entry\": " + std::to_string(t.entry); sep = ", "; }
        if (!t.conditions.empty()) { o += std::string(sep) + "\"conditions\": " + rowsJson(t.conditions); sep = ", "; }
        if (!t.actions.empty()) { o += std::string(sep) + "\"actions\": " + rowsJson(t.actions); sep = ", "; }
        for (const auto &e : t.extras) { o += std::string(sep) + quoted(e.first) + ": " + e.second; sep = ", "; }
        out += (i ? ", " : "") + o + "}";
    }
    itemSetRestJson(actor, "talks", out + "]");
}

std::unique_ptr<EditCommand> makeSetBehaviourCommand(const StageView &v, ItemRef actor, const Behaviour &b, const std::string &label) {
    const CoreItem *it = itemOf(v, actor);
    if (it == nullptr || behaviourOf(*it) == b) return nullptr;
    return makeEditItemCommand(v, actor, label, [&b](CoreItem &c) { behaviourStore(c, b); });
}

std::unique_ptr<EditCommand> makeAddTalkCommand(const StageView &v, ItemRef actor, const std::string &english, std::string *name) {
    const CoreItem *it = itemOf(v, actor);
    if (it == nullptr) return nullptr;
    std::string shortName = newTextName(v, it->id != nullptr ? it->id : "actor");
    Behaviour b = behaviourOf(*it);
    Talk t;
    t.text = v.mod + ":" + shortName;
    b.talks.push_back(t);
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(makeSetTextCommand(v, 0, shortName, english));
    parts.push_back(makeSetBehaviourCommand(v, actor, b, tr("add a talk")));
    if (parts[0] == nullptr || parts[1] == nullptr) return nullptr;
    if (name != nullptr) *name = t.text;
    return makeCompoundCommand(std::move(parts), trf("add a talk to %s", itemTitle(v, actor).c_str()));
}

std::unique_ptr<EditCommand> makeOwnTextCommand(const StageView &v, ItemRef actor, size_t index, const std::string &english) {
    const CoreItem *it = itemOf(v, actor);
    if (it == nullptr) return nullptr;
    Behaviour b = behaviourOf(*it);
    if (index >= b.talks.size()) return nullptr;
    std::string shortName = newTextName(v, it->id != nullptr ? it->id : "actor");
    b.talks[index].text = v.mod + ":" + shortName;
    b.talks[index].hasEntry = false;
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(makeSetTextCommand(v, 0, shortName, english));
    parts.push_back(makeSetBehaviourCommand(v, actor, b, tr("give a talk its own text")));
    if (parts[0] == nullptr || parts[1] == nullptr) return nullptr;
    return makeCompoundCommand(std::move(parts), trf("give a talk its own text of %s", itemTitle(v, actor).c_str()));
}

Row defaultRow(const char *kind, const std::string &modName, int use) {
    Row r;
    const ScvKind *k = scvKindFindFor(use, kind);
    Arg name;
    name.s = kind;
    r.a.push_back(name);
    if (k == nullptr) return r;
    for (int i = 0; i < k->nargs; i++) {
        const ScvArg &ag = k->args[i];
        Arg a;
        switch (ag.kind) {
        case SCV_NUMBER: a.num = true; a.n = static_cast<double>(ag.def != 0 ? ag.def : ag.lo < 0 ? 0 : ag.lo); break;
        case SCV_BOOL: a.num = true; a.n = 1; break;
        case SCV_FLAG: a.s = "1A:1F"; break;
        case SCV_ITEM: a.s = "dw3:item/1"; break;
        case SCV_CARD: a.s = "dw3:card/1"; break;
        case SCV_SPECIAL: a.s = "0x13"; break;
        case SCV_MODNAME: a.s = modName + ":flag"; break;
        case SCV_COMPARE: a.s = ">="; break;
        case SCV_STAGE: a.num = true; a.n = 330; break;
        case SCV_ENCOUNTER: a.num = true; a.n = 1; break;
        case SCV_SOUND: a.s = "select"; break;
        case SCV_EVENT: a.num = true; a.n = 1; break;
        case SCV_DUEL: a.s = "0:0"; break;
        case SCV_HEXCODE: a.s = "0x0000"; break;
        case SCV_TEXT: a.num = true; a.n = 0; break;
        case SCV_CHOICE: a.num = true; a.n = static_cast<double>(ag.lo); break;
        }
        if (std::strcmp(kind, SCV_PRESET_ITEM_SIGNAL) == 0 && i == 1) a.n = 2; // the argument the game's own scripts and docs/modding use (1 or 2)
        if (ag.optional) continue; // the parser takes the row without it
        r.a.push_back(a);
    }
    return r;
}

// ---- an event's script ---------------------------------------------------------------------------------------------------

// The named rows of core/stage_vocab.h: the stage.json holds the raw ["command", id, command, argument] row the game reads; the editor holds the name.
Row scriptRowFromRaw(const Row &raw) {
    if (raw.opaque || raw.kind() != "command" || raw.a.size() != 4) return raw;
    if (raw.a[1].num && !raw.a[2].num && raw.a[3].num) { // a mod's own balloon: ["command", 803, "<mod>:<name>", <character>] (shim/emote_mods.h)
        const int idx = emModsFind(raw.a[2].s.c_str());
        const double id = raw.a[1].n, ch = raw.a[3].n;
        if (idx < 0 || id < 803 || id > 806 || id != static_cast<double>(static_cast<long>(id)) || ch < 0 || ch > 0x31F || ch != static_cast<double>(static_cast<long>(ch))) return raw;
        Row r;
        Arg n;
        n.s = SCV_PRESET_BALLOON;
        r.a.push_back(n);
        for (double v : {ch, static_cast<double>(SCV_BALLOON_STYLES + idx), id}) {
            Arg a;
            a.num = true;
            a.n = v;
            r.a.push_back(a);
        }
        return r;
    }
    long v[3];
    for (size_t i = 1; i < 4; i++) {
        if (!raw.a[i].num || raw.a[i].n != static_cast<double>(static_cast<long>(raw.a[i].n))) return raw;
        v[i - 1] = static_cast<long>(raw.a[i].n);
    }
    long args[3] = {0, 0, 0};
    const char *name = scvPresetFromRaw(v[0], v[1], v[2], args);
    if (name == nullptr) return raw;
    const ScvKind *k = scvKindFindFor(SCV_SCRIPT, name);
    if (k == nullptr) return raw;
    Row r;
    Arg n;
    n.s = name;
    r.a.push_back(n);
    for (int i = 0; i < k->nargs; i++) {
        Arg a;
        a.num = true;
        a.n = static_cast<double>(args[i]);
        r.a.push_back(a);
    }
    return r;
}

Row scriptRowToRaw(const Row &r) {
    if (!r.opaque && r.kind() == SCV_PRESET_BALLOON && r.a.size() == 4 && r.a[1].num && r.a[2].num && r.a[3].num && r.a[2].n >= SCV_BALLOON_STYLES) {
        const EmEmote *e = emModsAt(static_cast<int>(r.a[2].n) - SCV_BALLOON_STYLES); // a mod's own balloon is written by its name
        if (e != nullptr && r.a[1].n >= 0 && r.a[1].n <= 0x31F && r.a[3].n >= 803 && r.a[3].n <= 806) {
            Row out;
            Arg c, id, name, ch;
            c.s = "command";
            id.num = true;
            id.n = r.a[3].n;
            name.s = e->name;
            ch.num = true;
            ch.n = r.a[1].n;
            out.a = {c, id, name, ch};
            return out;
        }
    }
    const ScvKind *k = r.opaque ? nullptr : scvKindFindFor(SCV_SCRIPT, r.kind().c_str());
    if (k == nullptr || r.a.size() != static_cast<size_t>(k->nargs) + 1) return r;
    long args[3] = {0, 0, 0}, raw[3];
    if (k->nargs > 3) return r;
    for (int i = 0; i < k->nargs; i++) {
        const Arg &a = r.a[static_cast<size_t>(i) + 1];
        if (!a.num) return r;
        args[i] = static_cast<long>(a.n);
    }
    if (r.kind() == SCV_PRESET_STAGE_COMMAND) { // the same three numbers whichever id the modder typed: one no stage owns reads back as a plain command row
        for (int i = 0; i < 3; i++) raw[i] = args[i];
    } else if (!scvPresetToRaw(r.kind().c_str(), args, k->nargs, raw)) {
        return r;
    }
    Row out;
    Arg c;
    c.s = "command";
    out.a.push_back(c);
    for (int i = 0; i < 3; i++) {
        Arg a;
        a.num = true;
        a.n = static_cast<double>(raw[i]);
        out.a.push_back(a);
    }
    return out;
}

EventScript scriptOf(const CoreItem &event) {
    EventScript s;
    s.end.a.push_back(Arg());
    s.end.a[0].s = "end";
    const ExtJson *list = extJsonGet(&event.rest, "script");
    if (list == nullptr || list->t != 4) return s;
    for (int i = 0; i < list->n; i++) {
        Row r = rowOf(list->v[i]);
        if (i + 1 == list->n && r.kind() == "end") s.end = r; // always the last command (scScriptFromJson)
        else s.rows.push_back(scriptRowFromRaw(r));
    }
    return s;
}

void scriptStore(CoreItem &event, const EventScript &s) {
    std::vector<Row> all;
    for (const Row &r : s.rows) all.push_back(scriptRowToRaw(r)); // a named row is written as the raw command the game reads
    all.push_back(s.end);
    itemSetRestJson(event, "script", rowsJson(all));
}

std::vector<size_t> scriptTalkRows(const EventScript &s) {
    std::vector<size_t> out;
    for (size_t i = 0; i < s.rows.size(); i++)
        if (s.rows[i].kind() == "talk") out.push_back(i);
    return out;
}

std::unique_ptr<EditCommand> makeSetScriptCommand(const StageView &v, ItemRef event, const EventScript &s, const std::string &label) {
    const CoreItem *it = itemOf(v, event);
    if (it == nullptr || scriptOf(*it) == s) return nullptr;
    return makeEditItemCommand(v, event, label, [&s](CoreItem &c) { scriptStore(c, s); });
}

std::unique_ptr<EditCommand> makeAddEventTalkCommand(const StageView &v, ItemRef event, const std::string &english, std::string *name) {
    const CoreItem *it = itemOf(v, event);
    if (it == nullptr || event.kind != ItemKind::Event) return nullptr;
    std::string shortName = newTextName(v, it->id != nullptr ? it->id : "event");
    EventScript s = scriptOf(*it);
    Row talk = defaultRow("talk", v.mod, SCV_SCRIPT);
    talk.a[2].num = false;
    talk.a[2].n = 0;
    talk.a[2].s = v.mod + ":" + shortName;
    s.rows.push_back(talk);
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(makeSetTextCommand(v, 0, shortName, english));
    parts.push_back(makeSetScriptCommand(v, event, s, tr("add a talk")));
    if (parts[0] == nullptr || parts[1] == nullptr) return nullptr;
    if (name != nullptr) *name = talk.a[2].s;
    return makeCompoundCommand(std::move(parts), trf("add a talk to %s", itemTitle(v, event).c_str()));
}

std::unique_ptr<EditCommand> makeAddEventCommand(const StageView &v) {
    if (v.readOnly || !kindAddable(v, ItemKind::Event)) return nullptr;
    ItemBox box;
    std::string id = uniqueItemId(v, "event", ItemKind::Event);
    std::free(box.item.id);
    box.item.id = static_cast<char *>(std::malloc(id.size() + 1));
    if (box.item.id == nullptr) return nullptr;
    std::memcpy(box.item.id, id.c_str(), id.size() + 1);
    itemSetRestJson(box.item, "script", "[[\"end\"]]");
    return makeInsertItemCommand(v, ItemKind::Event, box.item, trf("add event %s", id.c_str()));
}

std::unique_ptr<EditCommand> makeAddEventForSlotCommand(const StageView &v, ItemRef slot) {
    const std::string id = uniqueItemId(v, "event", ItemKind::Event); // the id makeAddEventCommand gives
    std::unique_ptr<EditCommand> add = makeAddEventCommand(v);
    if (add == nullptr || itemOf(v, slot) == nullptr) return nullptr;
    const std::string key = v.mod + ":" + id;
    std::unique_ptr<EditCommand> link = makeEditItemCommand(v, slot, tr("start the event"), [&key](CoreItem &c) {
        itemRemoveRest(c, "stage");
        itemSetRestString(c, "event", key.c_str());
    });
    if (link == nullptr) return nullptr;
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(std::move(link)); // the slot first: the insert selects the new event, which is what stays selected
    parts.push_back(std::move(add));
    return makeCompoundCommand(std::move(parts), trf("new event %s for %s", id.c_str(), itemTitle(v, slot).c_str()));
}

std::vector<ItemRef> slotsStartingEvent(const StageView &v, const CoreItem &event) {
    std::vector<ItemRef> out;
    const std::string key = v.mod + ":" + (event.id != nullptr ? event.id : "");
    const ExtJson *eid = extJsonGet(&event.rest, "id"); // an original export: the number the game's slots name
    for (int i = 0; i < v.stage.slots.n; i++) {
        const CoreItem &sl = v.stage.slots.v[i];
        const ExtJson *ev = extJsonGet(&sl.rest, "event");
        const ExtJson *arg = extJsonGet(&sl.rest, "arg");
        const ExtJson *type = extJsonGet(&sl.rest, "type");
        bool isEventType = type != nullptr && ((type->t == 1 && type->str != nullptr && std::string(type->str) == "event") || (type->t == 0 && type->num == 8));
        bool hit = ev != nullptr && ev->t == 1 && ev->str != nullptr && key == ev->str;
        if (!hit && eid != nullptr && eid->t == 0 && isEventType && arg != nullptr && arg->t == 0 && arg->num == eid->num) hit = true;
        if (hit) out.push_back(ItemRef{ItemKind::Slot, i});
    }
    return out;
}

// ---- the names the pickers list ------------------------------------------------------------------------------------------

namespace {

struct RefData {
    std::vector<RefEntry> items, cards, digimon, specialList;
    int specialListLang = -1;                  // the language the special list's meanings are written in
    std::vector<std::string> specials;
    struct Special { int primitive = -1, op = 0; std::string arg; }; // arg as text: a number or a partner's name
    std::map<std::string, Special> specialRows;
    std::map<int, Special> gameSpecials;            // data/tables/special_conditions.json, by row id
    std::map<int, std::pair<int, int>> progressRanges; // data/tables/progress_ranges.json: row -> {min, max}
    std::map<int, long> money[3];                  // data/tables/money_required.json, money_gains.json, money_losses.json: row -> amount
    std::map<std::string, std::string> itemBase; // a mod's items by key: their base as the mod writes it
    int itemLang = -1;                           // the language the item groups are labelled in
    bool loaded = false;
};
RefData gRef;

std::string lowerText(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool readJson(const fs::path &p, ExtJson &out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string text = ss.str();
    return extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out) == 0;
}

void addEntry(std::vector<RefEntry> &list, const std::string &key, const std::string &title) {
    RefEntry e;
    e.key = key;
    e.title = title;
    e.search = lowerText(key + " " + title);
    list.push_back(std::move(e));
}

// data/content/<kind>s.json: {"entries": {"dw3:item/1": {"eng": "Balanced Pack", ...}}}
void loadGame(const fs::path &dataDir, const char *file, std::vector<RefEntry> &out) {
    ExtJson j = ExtJson();
    if (!readJson(dataDir / "content" / file, j)) return;
    const ExtJson *e = extJsonGet(&j, "entries");
    if (e != nullptr && e->t == 2) {
        for (int i = 0; i < e->n; i++) {
            const ExtJson *eng = extJsonGet(&e->v[i], "eng");
            addEntry(out, e->keys[i], eng != nullptr && eng->t == 1 && eng->str != nullptr ? eng->str : "");
        }
    }
    extJsonFree(&j);
}

void loadRefs() {
    if (gRef.loaded) return;
    gRef = RefData();
    gRef.loaded = true;
    char data[PP_CAP];
    if (portPath(PP_DATA, data, sizeof data)) {
        loadGame(data, "items.json", gRef.items);
        loadGame(data, "cards.json", gRef.cards);
        {
            std::vector<RefEntry> all;
            loadGame(data, "digimon.json", all);
            ExtJson dj = ExtJson();
            std::map<std::string, bool> partner; // the partners' forms (kind "partner") are the ones a party member takes: they go first
            if (readJson(fs::path(data) / "content" / "digimon.json", dj)) {
                const ExtJson *e = extJsonGet(&dj, "entries");
                for (int i = 0; e != nullptr && e->t == 2 && i < e->n; i++) {
                    const ExtJson *k = extJsonGet(&e->v[i], "kind");
                    partner[e->keys[i]] = k != nullptr && k->t == 1 && k->str != nullptr && std::strcmp(k->str, "partner") == 0;
                }
                extJsonFree(&dj);
            }
            for (int pass = 0; pass < 2; pass++)
                for (const RefEntry &e : all)
                    if (partner[e.key] == (pass == 0)) gRef.digimon.push_back(e);
        }
        ExtJson j = ExtJson();
        if (readJson(fs::path(data) / "tables" / "special_conditions.json", j)) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) {
                RefData::Special s;
                const ExtJson *p = extJsonGet(&rows->v[i], "primitive"), *o = extJsonGet(&rows->v[i], "op"), *a = extJsonGet(&rows->v[i], "arg");
                if (p != nullptr && p->t == 0) s.primitive = static_cast<int>(p->num);
                if (o != nullptr && o->t == 0) s.op = static_cast<int>(o->num);
                if (a != nullptr && a->t == 0) s.arg = std::to_string(static_cast<long>(a->num));
                gRef.gameSpecials[std::atoi(rows->keys[i])] = s;
            }
            extJsonFree(&j);
        }
        const char *const moneyTables[3] = {"money_required.json", "money_gains.json", "money_losses.json"};
        for (int t = 0; t < 3; t++) {
            j = ExtJson();
            if (!readJson(fs::path(data) / "tables" / moneyTables[t], j)) continue;
            const ExtJson *rows = extJsonGet(&j, "rows");
            for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) {
                const ExtJson *amount = extJsonGet(&rows->v[i], "amount");
                if (amount != nullptr && amount->t == 0) gRef.money[t][std::atoi(rows->keys[i])] = static_cast<long>(amount->num);
            }
            extJsonFree(&j);
        }
        j = ExtJson();
        if (readJson(fs::path(data) / "tables" / "progress_ranges.json", j)) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) {
                const ExtJson *lo = extJsonGet(&rows->v[i], "min"), *hi = extJsonGet(&rows->v[i], "max");
                if (lo != nullptr && hi != nullptr && lo->t == 0 && hi->t == 0)
                    gRef.progressRanges[std::atoi(rows->keys[i])] = {static_cast<int>(lo->num), static_cast<int>(hi->num)};
            }
            extJsonFree(&j);
        }
    }
    for (int m = 0; m < modsReportCount(); m++) {
        const ModsReport *r = modsReportAt(m);
        if (r->status != MODS_REP_ACTIVE) continue;
        fs::path dir = r->dir;
        ExtJson j = ExtJson();
        if (readJson(dir / "content" / "items.json", j)) { // items-v1: {"new": {"<key>": {"name": {"eng": ...}}}}
            const ExtJson *nw = extJsonGet(&j, "new");
            if (nw != nullptr && nw->t == 2) {
                for (int i = 0; i < nw->n; i++) {
                    const ExtJson *name = extJsonGet(&nw->v[i], "name");
                    const ExtJson *eng = name != nullptr ? extJsonGet(name, "eng") : nullptr;
                    addEntry(gRef.items, std::string(r->name) + ":" + nw->keys[i], eng != nullptr && eng->t == 1 && eng->str != nullptr ? eng->str : "");
                    const ExtJson *base = extJsonGet(&nw->v[i], "base"); // a mod's item is in its base's group
                    if (base != nullptr && base->t == 1 && base->str != nullptr) gRef.itemBase[gRef.items.back().key] = base->str;
                    else if (base != nullptr && base->t == 0) gRef.itemBase[gRef.items.back().key] = std::to_string(static_cast<long>(base->num));
                }
            }
            extJsonFree(&j);
        }
        std::error_code ec;
        for (const auto &d : fs::directory_iterator(dir / "cards", ec))
            if (d.is_directory()) addEntry(gRef.cards, std::string(r->name) + ":" + d.path().filename().string(), "");
        j = ExtJson();
        if (readJson(dir / "tables" / "special_conditions.json", j)) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            if (rows != nullptr && rows->t == 2)
                for (int i = 0; i < rows->n; i++)
                    if (std::strchr(rows->keys[i], ':') != nullptr) {
                        gRef.specials.push_back(rows->keys[i]);
                        RefData::Special s;
                        const ExtJson *p = extJsonGet(&rows->v[i], "primitive"), *o = extJsonGet(&rows->v[i], "op"), *a = extJsonGet(&rows->v[i], "arg");
                        if (p != nullptr && p->t == 0) s.primitive = static_cast<int>(p->num);
                        if (o != nullptr && o->t == 0) s.op = static_cast<int>(o->num);
                        if (a != nullptr && a->t == 0) s.arg = std::to_string(static_cast<long>(a->num));
                        else if (a != nullptr && a->t == 1 && a->str != nullptr) s.arg = a->str;
                        gRef.specialRows[rows->keys[i]] = s;
                    }
            extJsonFree(&j);
        }
    }
}

// The items of the pickers by their group (item_groups.h): the game's items and the mods' sit together under "Weapons (124)" and, below it, the type,
// in the order of the game's table; the words of the group are searchable too. Sorted once, labelled again when the language changes.
void groupItems() {
    const int lang = static_cast<int>(i18nLanguage());
    if (gRef.itemLang == lang) return;
    const bool first = gRef.itemLang < 0;
    gRef.itemLang = lang;
    auto groupOf = [](const RefEntry &e) {
        const auto it = gRef.itemBase.find(e.key);
        return it != gRef.itemBase.end() ? itemGroupOfBase(it->second, gRef.itemBase) : itemGroupOfRef(e.key);
    };
    if (first)
        std::stable_sort(gRef.items.begin(), gRef.items.end(), [&](const RefEntry &a, const RefEntry &b) {
            const ItemGroup ga = groupOf(a), gb = groupOf(b);
            const int ta = ga.ok() ? ga.top : 99, tb = gb.ok() ? gb.top : 99;
            return ta != tb ? ta < tb : ga.type < gb.type;
        });
    std::map<int, int> perTop;
    std::map<std::pair<int, int>, int> perType;
    for (const RefEntry &e : gRef.items) {
        const ItemGroup g = groupOf(e);
        if (!g.ok()) continue;
        perTop[g.top]++;
        perType[{g.top, g.type}]++;
    }
    for (RefEntry &e : gRef.items) {
        const ItemGroup g = groupOf(e);
        e.group.clear();
        e.subgroup.clear();
        if (!g.ok()) continue;
        e.group = std::string(itemTopLabel(g.top)) + " (" + std::to_string(perTop[g.top]) + ")";
        if (itemTopHasTypes(g.top)) e.subgroup = itemTypeLabel(g.top, g.type) + " (" + std::to_string(perType[{g.top, g.type}]) + ")";
        e.search = lowerText(e.key + " " + e.title + " " + itemGroupSearch(g));
    }
}

} // namespace

const std::vector<RefEntry> &itemEntries() { loadRefs(); groupItems(); return gRef.items; }
const std::vector<RefEntry> &cardEntries() { loadRefs(); return gRef.cards; }
const std::vector<RefEntry> &digimonEntries() { loadRefs(); return gRef.digimon; }
const std::vector<RefEntry> &specialEntries() {
    loadRefs();
    const int lang = static_cast<int>(i18nLanguage());
    if (gRef.specialListLang == lang) return gRef.specialList;
    gRef.specialListLang = lang;
    gRef.specialList.clear();
    for (const auto &row : gRef.gameSpecials) {
        const std::string key = specialKey(std::to_string(row.first)); // the form the stage files and the defaults write: "0x13"
        addEntry(gRef.specialList, key, specialMeaning(key));
    }
    for (const std::string &name : gRef.specials) addEntry(gRef.specialList, name, specialMeaning(name));
    return gRef.specialList;
}
const std::vector<std::string> &modSpecialNames() { loadRefs(); return gRef.specials; }
void refEntriesReload() { gRef = RefData(); }

bool modSpecialLevelSum(const std::string &name, int *threshold) {
    loadRefs();
    auto it = gRef.specialRows.find(name);
    if (it == gRef.specialRows.end() || it->second.primitive != 1 || it->second.op != 5) return false;
    if (threshold != nullptr) *threshold = static_cast<int>(std::strtol(it->second.arg.c_str(), nullptr, 10) * 15 + 30);
    return true;
}

bool specialProgressWindow(const std::string &special, int *min, int *max) {
    loadRefs();
    const RefData::Special *s = nullptr;
    auto mod = gRef.specialRows.find(special);
    if (mod != gRef.specialRows.end()) s = &mod->second;
    else if (!special.empty() && std::isdigit(static_cast<unsigned char>(special[0]))) {
        auto game = gRef.gameSpecials.find(static_cast<int>(std::strtol(special.c_str(), nullptr, 0))); // "0x1A" or "26"
        if (game != gRef.gameSpecials.end()) s = &game->second;
    }
    if (s == nullptr || s->primitive != 3) return false;
    auto range = gRef.progressRanges.find(std::atoi(s->arg.c_str()));
    if (range == gRef.progressRanges.end()) return false;
    *min = range->second.first;
    *max = range->second.second;
    return true;
}

std::string modSpecialMeaning(const std::string &name) {
    loadRefs();
    return gRef.specialRows.count(name) != 0 ? specialMeaning(name) : std::string();
}

std::vector<ProgressRange> progressRangeList() {
    loadRefs();
    std::vector<ProgressRange> out;
    for (const auto &r : gRef.progressRanges) out.push_back({r.first, r.second.first, r.second.second});
    return out;
}

std::string specialKey(const std::string &text) {
    if (text.empty() || text.find(':') != std::string::npos) return text;
    const bool hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    if (text.find_first_not_of("0123456789", hex ? 2 : 0) != std::string::npos && !(hex && text.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos)) return text;
    const long n = std::strtol(text.c_str() + (hex ? 2 : 0), nullptr, hex ? 16 : 10);
    if (n < 0 || n > 0x1FF) return text;
    char out[16];
    std::snprintf(out, sizeof out, "0x%02lX", n);
    return out;
}

const char *gamePartnerName(int i) {
    static const char *const names[8] = {"Kotemon", "Kumamon", "Monmon", "Agumon", "Veemon", "Guilmon", "Renamon", "Patamon"}; // the game's order (DIGIMON_DATA rows 0-7)
    return i >= 0 && i < 8 ? names[i] : "";
}

namespace {

// A partner of a special row's arg: its name when the arg is a number 0-7, the text as it is otherwise.
std::string partnerWord(const std::string &arg) {
    char *end = nullptr;
    const long n = std::strtol(arg.c_str(), &end, 10);
    return !arg.empty() && *end == '\0' && n >= 0 && n < 8 ? gamePartnerName(static_cast<int>(n)) : arg;
}

// "Red Snapper, Spider Web and Bamboo Spear": the items of a set by their names in the game's data.
std::string itemSetWords(std::initializer_list<int> ids) {
    std::string out;
    size_t at = 0;
    for (int id : ids) {
        std::string name = "dw3:item/" + std::to_string(id);
        for (const RefEntry &e : gRef.items)
            if (e.key == name) {
                if (!e.title.empty()) name = e.title;
                break;
            }
        out += (at == 0 ? std::string() : at + 1 == ids.size() ? std::string(" ") + tr("and") + " " : std::string(", ")) + name;
        at++;
    }
    return out;
}

std::string moneyWords(int table, const std::string &arg) {
    auto it = gRef.money[table].find(std::atoi(arg.c_str()));
    return it != gRef.money[table].end() ? std::to_string(it->second) : trf("the amount of row %s", arg.c_str());
}

} // namespace

std::string specialMeaning(const std::string &key) {
    loadRefs();
    const RefData::Special *found = nullptr;
    auto it = gRef.specialRows.find(key);
    if (it != gRef.specialRows.end()) found = &it->second;
    else if (!key.empty() && std::isdigit(static_cast<unsigned char>(key[0]))) {
        auto game = gRef.gameSpecials.find(static_cast<int>(std::strtol(key.c_str(), nullptr, 0))); // "0x1A" or "26"
        if (game != gRef.gameSpecials.end()) found = &game->second;
    }
    if (found == nullptr) return std::string();
    const RefData::Special &s = *found;
    const char *arg = s.arg.c_str();
    const long n = std::strtol(arg, nullptr, 10);
    switch (s.primitive) {
    case 0:
        if (s.op == 0) return trf("the player has all of: %s", itemSetWords({7, 0x59, 0xA7}).c_str());
        return trf("the player has all of: %s", itemSetWords({0x69, 0x77, 0x83, 0x90, 0x9C}).c_str());
    case 1: {
        const std::string who = partnerWord(s.arg);
        switch (s.op) {
        case 0: {
            static const char *const sets[3] = {"Kotemon, Renamon, Patamon", "Monmon, Agumon, Renamon", "Kumamon, Guilmon, Patamon"};
            return n >= 0 && n < 3 ? trf("the starting team is %s", sets[n]) : trf("the starting team is set %s", arg);
        }
        case 1: return trf("%s is unlocked", who.c_str());
        case 2: return trf("%s is in the party", who.c_str());
        case 3: return trf("action: unlocks %s", who.c_str());
        case 4: return trf("%s is unlocked and level 45 or more", who.c_str());
        case 5: return trf("the party's levels add up to %ld or more", n * 15 + 30);
        case 6: return trf("%s is still locked", who.c_str());
        case 7: return tr("every unlocked partner is level 45 or more");
        case 8: return tr("action: heals the whole party");
        case 9: return tr("all eight original partners are unlocked");
        }
        break;
    }
    case 2:
        switch (s.op) {
        case 0: return trf("the player has at least %s money", moneyWords(0, s.arg).c_str());
        case 1: return trf("action: gives the player %s money", moneyWords(1, s.arg).c_str());
        case 2: return trf("action: takes %s money from the player", moneyWords(2, s.arg).c_str());
        }
        break;
    case 3: {
        auto range = gRef.progressRanges.find(static_cast<int>(n));
        if (range == gRef.progressRanges.end()) return trf("the story progress is inside window %s", arg);
        std::string out = trf("the story is between step %d and step %d", range->second.first, range->second.second);
        const std::string a = usageStepTitle(range->second.first, false), b = usageStepTitle(range->second.second, false);
        if (!a.empty() && !b.empty()) out += " (" + trf("from %s to %s", a.c_str(), b.c_str()) + ")";
        return out;
    }
    case 4:
        if (s.op == 1) return tr("the four flags of a story group are all set");
        switch (n) {
        case 0: return tr("at least one of seven related story flags is set");
        case 1: return tr("two or more of those seven flags are off");
        case 2: return tr("exactly one of those seven flags is off");
        case 3: return tr("never true (the game gives this row no case)");
        }
        break;
    case 5: return tr("action: shows the item-received icon over the player");
    }
    return trf("an unknown row (primitive %d, op %d)", s.primitive, s.op);
}

namespace {
const std::string kSpeakerTag = "{hablante}";
// The length of the label at the start of `text` (both tags included), 0 when there is none.
size_t speakerPrefixLength(const std::string &text) {
    if (text.compare(0, kSpeakerTag.size(), kSpeakerTag) != 0) return 0;
    size_t end = text.find(kSpeakerTag, kSpeakerTag.size());
    return end == std::string::npos ? 0 : end + kSpeakerTag.size();
}
} // namespace

std::string speakerOfText(const std::string &text) {
    size_t n = speakerPrefixLength(text);
    return n == 0 ? std::string() : text.substr(kSpeakerTag.size(), n - 2 * kSpeakerTag.size());
}

std::string textWithSpeaker(const std::string &text, const std::string &name) {
    if (text.compare(0, 12, "{speaker-of:") == 0) return text;
    std::string body = text.substr(speakerPrefixLength(text));
    return name.empty() ? body : kSpeakerTag + name + kSpeakerTag + body;
}
