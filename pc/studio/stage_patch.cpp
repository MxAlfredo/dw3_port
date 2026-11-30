// Saving a patch of an original stage; see stage_view.h (savePatchFile).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "edit_commands.h"
#include "i18n.h"
#include "stage_view.h"

namespace {

const char *listKey(ItemKind k) {
    switch (k) {
    case ItemKind::Actor: return "actors";
    case ItemKind::Slot: return "slots";
    case ItemKind::Event: return "events";
    case ItemKind::Object: return "objects";
    default: return "battles";
    }
}

const ItemKind kPatchKinds[] = {ItemKind::Actor, ItemKind::Slot, ItemKind::Event, ItemKind::Battle, ItemKind::Object};
const int kPatchKindCount = 5;

// The lists whose original items a patch changes by "index" (T5g).
bool patchesByIndex(ItemKind k) { return k == ItemKind::Actor || k == ItemKind::Slot || k == ItemKind::Object; }
// The battle zones of the original are patched by their "area" (battles.patch: the zone's rate and, by "index", one of its fights).
bool patchesByArea(ItemKind k) { return k == ItemKind::Battle; }

// The object of an "add" list that names `id` ("key", or "id" in a file that wrote that); null when none.
const ExtJson *rawItemNamed(const ExtJson *add, const char *id) {
    if (add == nullptr || add->t != 4 || id == nullptr) return nullptr;
    for (int i = 0; i < add->n; i++) {
        for (const char *name : {"key", "id"}) {
            const ExtJson *k = extJsonGet(&add->v[i], name);
            if (k != nullptr && k->t == 1 && k->str != nullptr && std::strcmp(k->str, id) == 0) return &add->v[i];
        }
    }
    return nullptr;
}

void putInt(ExtJsonBuf *b, int v) { extJsonPutNumber(b, static_cast<double>(v)); }

void putArea(ExtJsonBuf *b, const CoreArea &a, int depth) {
    extJsonBufPut(b, "{");
    extJsonPutKey(b, depth + 1, 1, "x");
    putInt(b, a.x);
    extJsonPutKey(b, depth + 1, 0, "y");
    putInt(b, a.y);
    extJsonPutKey(b, depth + 1, 0, "w");
    putInt(b, a.w);
    extJsonPutKey(b, depth + 1, 0, "h");
    putInt(b, a.h);
    if (a.hasFacing) {
        extJsonPutKey(b, depth + 1, 0, "facing");
        putInt(b, a.facing);
    }
    extJsonPutClose(b, depth, 1, '}');
}

const ExtJson *restMember(const CoreItem &it, const char *key) { return extJsonGet(&it.rest, key); }

// The members of a map object a patch adds: the game's parseObjectAdd reads these and nothing else (a static object of the stage's own sheet);
// "depth" 4 and "sorted" false are its defaults and stay out of the file.
bool addedObjectMember(const CoreItem &it, const char *key) {
    static const char *const names[] = {"key", "id", "x", "y", "frame", "depth", "sorted", "about"};
    bool known = false;
    for (const char *n : names) known = known || std::strcmp(key, n) == 0;
    if (!known) return false;
    const ExtJson *m = extJsonGet(&it.rest, key);
    if (std::strcmp(key, "depth") == 0) return m != nullptr && !(m->t == 0 && m->num == 4);
    if (std::strcmp(key, "sorted") == 0) return m != nullptr && m->t == 3 && m->num != 0;
    return true;
}

// One member of an added item, by name: false when the item has no such member now.
bool putMember(ExtJsonBuf *b, const CoreItem &it, const char *key, int depth, bool first, bool object = false) {
    if (object && !addedObjectMember(it, key)) return false;
    const bool isId = std::strcmp(key, "key") == 0 || std::strcmp(key, "id") == 0;
    if (isId && it.id != nullptr) {
        extJsonPutKey(b, depth + 1, first, key);
        extJsonPutString(b, it.id);
    } else if (std::strcmp(key, "x") == 0 && it.hasX) {
        extJsonPutKey(b, depth + 1, first, key);
        putInt(b, it.x);
    } else if (std::strcmp(key, "y") == 0 && it.hasY) {
        extJsonPutKey(b, depth + 1, first, key);
        putInt(b, it.y);
    } else if (std::strcmp(key, "dir") == 0 && it.hasDir) {
        extJsonPutKey(b, depth + 1, first, key);
        putInt(b, it.dir);
    } else if (std::strcmp(key, "area") == 0 && it.hasArea) {
        extJsonPutKey(b, depth + 1, first, key);
        putArea(b, it.area, depth + 1);
    } else if (!isId && std::strcmp(key, "x") != 0 && std::strcmp(key, "y") != 0 && std::strcmp(key, "dir") != 0 && std::strcmp(key, "area") != 0 && restMember(it, key) != nullptr) {
        extJsonPutKey(b, depth + 1, first, key);
        extJsonPutValue(b, restMember(it, key), depth + 1);
    } else {
        return false;
    }
    return true;
}

// An added item: the members it had in the file come in the file's order (the id as "key"), then the ones it gained.
void putAdded(ExtJsonBuf *b, const CoreItem &it, const ExtJson *raw, int depth, bool keyed = true, bool object = false) {
    std::vector<std::string> written;
    auto done = [&](const std::string &k) {
        for (const std::string &w : written)
            if (w == k) return true;
        return false;
    };
    bool first = true;
    extJsonBufPut(b, "{");
    if (raw != nullptr) {
        for (int i = 0; i < raw->n; i++) {
            const char *k = raw->keys[i];
            if (!keyed && (std::strcmp(k, "key") == 0 || std::strcmp(k, "id") == 0)) continue; // a battle zone is named by its area, not a key
            if (putMember(b, it, k, depth, first, object)) {
                first = false;
                written.push_back(std::strcmp(k, "id") == 0 ? "key" : k);
            }
        }
    }
    if (keyed && !done("key")) {
        if (putMember(b, it, "key", depth, first, object)) first = false;
        written.push_back("key");
    }
    for (const char *k : {"x", "y", "dir", "area"}) {
        if (done(k)) continue;
        if (putMember(b, it, k, depth, first, object)) first = false;
    }
    for (int i = 0; i < it.rest.n; i++) {
        if (done(it.rest.keys[i]) || (object && !addedObjectMember(it, it.rest.keys[i]))) continue;
        extJsonPutKey(b, depth + 1, first, it.rest.keys[i]);
        extJsonPutValue(b, &it.rest.v[i], depth + 1);
        first = false;
    }
    extJsonPutClose(b, depth, !first, '}');
}


// ---- the original's items edited in the patch (T5g) --------------------------------------------------------------------------------------------------

// A "talks" list as the patch file wants it: the export's "preview" (the line's text, read-only) stays out of a mod's file.
void putTalks(ExtJsonBuf *b, const ExtJson &j, int depth) {
    if (j.t != 4) {
        extJsonPutValue(b, &j, depth);
        return;
    }
    extJsonBufPut(b, "[");
    for (int i = 0; i < j.n; i++) {
        extJsonPutSep(b, depth + 1, i == 0);
        const ExtJson &t = j.v[i];
        if (t.t != 2) {
            extJsonPutValue(b, &t, depth + 1);
            continue;
        }
        bool first = true;
        extJsonBufPut(b, "{");
        for (int k = 0; k < t.n; k++) {
            if (std::strcmp(t.keys[k], "preview") == 0) continue;
            extJsonPutKey(b, depth + 2, first, t.keys[k]);
            extJsonPutValue(b, &t.v[k], depth + 2);
            first = false;
        }
        extJsonPutClose(b, depth + 1, !first, '}');
    }
    extJsonPutClose(b, depth, j.n > 0, ']');
}

// The value of a member as the entry of a patch file holds it (its members sit at depth 4: file, section, list, entry).
std::string valueText(const char *key, const ExtJson &j) {
    ExtJsonBuf b = {};
    if (std::strcmp(key, "talks") == 0) putTalks(&b, j, 4);
    else extJsonPutValue(&b, &j, 4);
    std::string s = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return s;
}

using Members = std::vector<std::pair<std::string, std::string>>; // member name, value text; in the item's order

// The members of an item that a patch entry can carry. The rest of an object keeps only the members the game's "objects"."patch" reads.
Members membersOf(const CoreItem &it, ItemKind kind) {
    Members out;
    auto num = [&](const char *key, int v) {
        ExtJson j = ExtJson();
        j.t = 0;
        j.num = v;
        out.emplace_back(key, valueText(key, j));
    };
    if (it.hasX) num("x", it.x);
    if (it.hasY) num("y", it.y);
    if (it.hasDir) num("dir", it.dir);
    if (it.hasArea) {
        ExtJsonBuf b = {};
        putArea(&b, it.area, 4);
        out.emplace_back("area", b.data != nullptr ? b.data : "");
        extJsonBufFree(&b);
    }
    for (int i = 0; i < it.rest.n; i++) {
        const char *k = it.rest.keys[i];
        if (std::strcmp(k, "index") == 0 || std::strcmp(k, "id") == 0 || std::strcmp(k, "key") == 0 || std::strcmp(k, "preview") == 0) continue; // export-only members
        if (kind == ItemKind::Object && std::strcmp(k, "frame") != 0 && std::strcmp(k, "depth") != 0 && std::strcmp(k, "about") != 0) continue;
        out.emplace_back(k, valueText(k, it.rest.v[i]));
    }
    return out;
}

const std::string *memberOf(const Members &m, const char *key) {
    for (const auto &p : m)
        if (p.first == key) return &p.second;
    return nullptr;
}

// The members of `cur` that differ from `base`, as a patch entry names them: what the game's parseEdit / parseSlot / objects patch read.
Members diffMembers(const CoreItem &base, const CoreItem &cur, ItemKind kind) {
    const Members b = membersOf(base, kind), c = membersOf(cur, kind);
    Members out;
    for (const auto &p : c) {
        const std::string *was = memberOf(b, p.first.c_str());
        if (was == nullptr || *was != p.second) out.push_back(p);
    }
    for (const char *k : {"conditions", "talks"}) { // taken out: the patch sets them empty
        if (kind != ItemKind::Object && memberOf(b, k) != nullptr && memberOf(c, k) == nullptr) out.emplace_back(k, "[]");
    }
    auto drop = [&](const char *k) {
        for (size_t i = 0; i < out.size(); i++)
            if (out[i].first == k) {
                out.erase(out.begin() + static_cast<long>(i));
                return;
            }
    };
    if (memberOf(out, "stage") != nullptr || memberOf(out, "event") != nullptr) drop("arg"); // one of "arg", "stage" and "event" (parseSlot)
    if (memberOf(out, "sprite") != nullptr) drop("character");                              // "character" or "sprite", not both (readWho)
    return out;
}

// The number an original item has in the stage's list: the one in its id ("actor-12", "slot-3", "obj-7" are the export's "index"), else its place.
int originalNumber(const CoreItem &it, int place) {
    const char *dash = it.id != nullptr ? std::strrchr(it.id, '-') : nullptr;
    if (dash != nullptr && dash[1] != '\0' && std::strspn(dash + 1, "0123456789") == std::strlen(dash + 1)) return std::atoi(dash + 1);
    return place;
}

bool baseOf(const StageView &v, ItemKind kind, int place, CoreItem *out) {
    const std::vector<std::string> &base = v.patchBase[static_cast<int>(kind)];
    return place >= 0 && place < static_cast<int>(base.size()) && patchItemFromText(base[static_cast<size_t>(place)], out);
}

// One entry: {"index": n, the members, the old entry's "prependTalks" untouched}; empty text when nothing is left in it.
std::string buildEntry(int number, const Members &m, const ExtJson *prepend) {
    if (m.empty() && prepend == nullptr) return std::string();
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 4, 1, "index");
    putInt(&b, number);
    for (const auto &p : m) {
        extJsonPutKey(&b, 4, 0, p.first.c_str());
        extJsonBufPut(&b, p.second.c_str());
    }
    if (prepend != nullptr) {
        extJsonPutKey(&b, 4, 0, "prependTalks");
        extJsonPutValue(&b, prepend, 4);
    }
    extJsonPutClose(&b, 3, 1, '}');
    std::string s = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return s;
}

// The "patch" list of a section: the file's entries of original items rebuilt from what differs now, the others as they were, new entries for items edited since.
std::vector<std::string> patchEntries(const StageView &v, ItemKind kind, const ExtJson *oldPatch) {
    std::vector<std::string> out;
    const int n0 = v.patchOriginal[static_cast<int>(kind)];
    const CoreItemList &l = kind == ItemKind::Object ? v.stage.objects : kind == ItemKind::Slot ? v.stage.slots : v.stage.actors;
    std::vector<Members> diffs(static_cast<size_t>(n0));
    std::vector<int> numbers(static_cast<size_t>(n0));
    std::vector<bool> done(static_cast<size_t>(n0), false);
    for (int i = 0; i < n0 && i < l.n; i++) {
        CoreItem base;
        if (!baseOf(v, kind, i, &base)) continue;
        diffs[static_cast<size_t>(i)] = diffMembers(base, l.v[i], kind);
        numbers[static_cast<size_t>(i)] = originalNumber(l.v[i], i);
        coreItemFree(&base);
    }
    if (oldPatch != nullptr && oldPatch->t == 4) {
        for (int e = 0; e < oldPatch->n; e++) {
            const ExtJson &old = oldPatch->v[e];
            const ExtJson *idx = old.t == 2 ? extJsonGet(&old, "index") : nullptr;
            int at = -1;
            if (idx != nullptr && idx->t == 0 && extJsonGet(&old, "key") == nullptr)
                for (int i = 0; i < n0 && at < 0; i++)
                    if (numbers[static_cast<size_t>(i)] == static_cast<int>(idx->num)) at = i;
            if (at >= 0) { // an original item of the view: its entry now says what differs
                if (done[static_cast<size_t>(at)]) continue; // two entries of one item are one now
                done[static_cast<size_t>(at)] = true;
                const ExtJson *prepend = kind == ItemKind::Actor ? extJsonGet(&old, "prependTalks") : nullptr;
                std::string text = buildEntry(numbers[static_cast<size_t>(at)], diffs[static_cast<size_t>(at)], prepend);
                if (!text.empty()) out.push_back(text);
                continue;
            }
            ExtJsonBuf b = {};
            extJsonPutValue(&b, &old, 3);
            out.push_back(b.data != nullptr ? b.data : "");
            extJsonBufFree(&b);
        }
    }
    for (int i = 0; i < n0; i++) {
        if (done[static_cast<size_t>(i)]) continue;
        std::string text = buildEntry(numbers[static_cast<size_t>(i)], diffs[static_cast<size_t>(i)], nullptr);
        if (!text.empty()) out.push_back(text);
    }
    return out;
}

// ---- battle zones: battles.patch entries, one per changed member of a zone (the loader's parseBattle) ----

std::string slotMemberText(const BattleSlot &s, const char *member) {
    ExtJsonBuf b = {};
    if (std::strcmp(member, "encounter") == 0) {
        if (!s.encounter.empty() && s.encounter.find_first_not_of("0123456789") == std::string::npos && s.encounter.size() < 9) extJsonBufPut(&b, s.encounter.c_str());
        else extJsonPutString(&b, s.encounter.c_str());
    } else {
        extJsonPutNumber(&b, std::strcmp(member, "stage") == 0 ? s.stage : s.music);
    }
    std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

// What a zone of the view changes from the original's, as entries: {"area", "rate"} and {"area", "index", "encounter"?, "stage"?, "music"?}.
std::vector<std::string> battleDiffEntries(const CoreItem &base, const CoreItem &cur) {
    std::vector<std::string> out;
    const int area = battleAreaNumber(cur);
    auto rateOf = [](const CoreItem &c) {
        const ExtJson *r = extJsonGet(&c.rest, "rate");
        return r != nullptr && r->t == 0 ? static_cast<int>(r->num) : 0;
    };
    if (rateOf(base) != rateOf(cur)) out.push_back("{\"area\": " + std::to_string(area) + ", \"rate\": " + std::to_string(rateOf(cur)) + "}");
    const std::vector<BattleSlot> was = battleSlots(base), now = battleSlots(cur);
    for (size_t i = 0; i < was.size() && i < now.size(); i++) {
        std::string members;
        auto add = [&](const char *name, bool differs) {
            if (differs) members += std::string(", \"") + name + "\": " + slotMemberText(now[i], name);
        };
        add("encounter", was[i].encounter != now[i].encounter);
        add("stage", was[i].stage != now[i].stage);
        add("music", was[i].music != now[i].music);
        if (!members.empty()) out.push_back("{\"area\": " + std::to_string(area) + ", \"index\": " + std::to_string(i) + members + "}");
    }
    return out;
}

// The "patch" list of "battles": the file's entries for zones the view does not hold stay as they were, the original zones' entries are rebuilt from what differs.
std::vector<std::string> battlePatchEntries(const StageView &v, const ExtJson *oldPatch) {
    std::vector<std::string> out;
    const int n0 = v.patchOriginal[static_cast<int>(ItemKind::Battle)];
    auto isOriginalArea = [&](int area) {
        for (int i = 0; i < n0 && i < v.stage.battles.n; i++)
            if (battleAreaNumber(v.stage.battles.v[i]) == area) return true;
        return false;
    };
    if (oldPatch != nullptr && oldPatch->t == 4) {
        for (int e = 0; e < oldPatch->n; e++) {
            const ExtJson *a = oldPatch->v[e].t == 2 ? extJsonGet(&oldPatch->v[e], "area") : nullptr;
            if (a != nullptr && a->t == 0 && isOriginalArea(static_cast<int>(a->num))) continue;
            ExtJsonBuf b = {};
            extJsonPutValue(&b, &oldPatch->v[e], 3);
            out.push_back(b.data != nullptr ? b.data : "");
            extJsonBufFree(&b);
        }
    }
    for (int i = 0; i < n0 && i < v.stage.battles.n; i++) {
        CoreItem base;
        if (!baseOf(v, ItemKind::Battle, i, &base)) continue;
        for (const std::string &e : battleDiffEntries(base, v.stage.battles.v[i])) out.push_back(e);
        coreItemFree(&base);
    }
    return out;
}

// battles.patch entries onto the original zones of the view.
void applyBattleEntries(StageView &v, const ExtJson *list) {
    const int n0 = v.patchOriginal[static_cast<int>(ItemKind::Battle)];
    for (int e = 0; e < list->n; e++) {
        const ExtJson &entry = list->v[e];
        const ExtJson *a = entry.t == 2 ? extJsonGet(&entry, "area") : nullptr;
        if (a == nullptr || a->t != 0) continue;
        for (int i = 0; i < n0 && i < v.stage.battles.n; i++) {
            CoreItem &it = v.stage.battles.v[i];
            if (battleAreaNumber(it) != static_cast<int>(a->num)) continue;
            if (const ExtJson *r = extJsonGet(&entry, "rate"); r != nullptr && r->t == 0) itemSetRestNumber(it, "rate", static_cast<int>(r->num));
            std::vector<BattleSlot> slots = battleSlots(it);
            unsigned mask = 0xFF;
            if (const ExtJson *ix = extJsonGet(&entry, "index"); ix != nullptr && ix->t == 0) mask = 1u << (static_cast<int>(ix->num) & 7);
            if (const ExtJson *ixs = extJsonGet(&entry, "indices"); ixs != nullptr && ixs->t == 4) {
                mask = 0;
                for (int k = 0; k < ixs->n; k++)
                    if (ixs->v[k].t == 0) mask |= 1u << (static_cast<int>(ixs->v[k].num) & 7);
            }
            for (size_t k = 0; k < slots.size() && k < 8; k++) {
                if (!(mask & (1u << k))) continue;
                if (const ExtJson *x = extJsonGet(&entry, "encounter"); x != nullptr)
                    slots[k].encounter = x->t == 1 && x->str != nullptr ? x->str : x->t == 0 ? std::to_string(static_cast<long>(x->num)) : slots[k].encounter;
                if (const ExtJson *x = extJsonGet(&entry, "stage"); x != nullptr && x->t == 0) slots[k].stage = static_cast<int>(x->num);
                if (const ExtJson *x = extJsonGet(&entry, "music"); x != nullptr && x->t == 0) slots[k].music = static_cast<int>(x->num);
            }
            battleSetSlots(it, slots);
            break;
        }
    }
}

void putPatchList(ExtJsonBuf *b, const std::vector<std::string> &entries, int depth) {
    extJsonBufPut(b, "[");
    for (size_t i = 0; i < entries.size(); i++) {
        extJsonPutSep(b, depth + 1, i == 0);
        extJsonBufPut(b, entries[i].c_str());
    }
    extJsonPutClose(b, depth, !entries.empty(), ']');
}

// One member of a patch entry onto an original item of the view.
void applyMember(CoreItem &it, const char *key, const ExtJson &val) {
    auto whole = [&](int *dst, int *has) {
        if (val.t == 0) {
            *dst = static_cast<int>(val.num);
            *has = 1;
        }
    };
    if (std::strcmp(key, "x") == 0) whole(&it.x, &it.hasX);
    else if (std::strcmp(key, "y") == 0) whole(&it.y, &it.hasY);
    else if (std::strcmp(key, "dir") == 0) whole(&it.dir, &it.hasDir);
    else if (std::strcmp(key, "area") == 0) {
        if (val.t != 2) return;
        auto field = [&](const char *k, int *dst) {
            const ExtJson *j = extJsonGet(&val, k);
            if (j != nullptr && j->t == 0) *dst = static_cast<int>(j->num);
        };
        it.hasArea = 1;
        field("x", &it.area.x);
        field("y", &it.area.y);
        field("w", &it.area.w);
        field("h", &it.area.h);
        const ExtJson *f = extJsonGet(&val, "facing");
        it.area.hasFacing = f != nullptr && f->t == 0;
        if (it.area.hasFacing) it.area.facing = static_cast<int>(f->num);
    } else {
        itemSetRestJson(it, key, valueText(key, val));
        if (std::strcmp(key, "character") == 0) itemRemoveRest(it, "sprite");
        else if (std::strcmp(key, "sprite") == 0) itemRemoveRest(it, "character");
    }
}

void putAddList(ExtJsonBuf *b, const StageView &v, ItemKind kind, const ExtJson *oldAdd, int depth) {
    const CoreItemList *l = &(kind == ItemKind::Actor ? v.stage.actors : kind == ItemKind::Slot ? v.stage.slots : kind == ItemKind::Event ? v.stage.events : kind == ItemKind::Object ? v.stage.objects : v.stage.battles);
    int from = v.patchOriginal[static_cast<int>(kind)];
    extJsonBufPut(b, "[");
    for (int i = from; i < l->n; i++) {
        extJsonPutSep(b, depth + 1, i == from);
        putAdded(b, l->v[i], rawItemNamed(oldAdd, l->v[i].id), depth + 1, kind != ItemKind::Battle, kind == ItemKind::Object);
    }
    extJsonPutClose(b, depth, l->n > from, ']');
}

int addedCount(const StageView &v, ItemKind kind) {
    return itemCount(v, kind) - v.patchOriginal[static_cast<int>(kind)];
}

// The list section ("actors": {"patch", "add", "remove"}) with its "add" list replaced and, for the lists whose original items a patch changes, its "patch" list rebuilt;
// depth is the depth of the section's own brace.
void putSection(ExtJsonBuf *b, const StageView &v, ItemKind kind, const ExtJson *old, int depth) {
    bool first = true, wroteAdd = false, wrotePatch = false;
    const bool byIndex = patchesByIndex(kind) || patchesByArea(kind);
    const ExtJson *oldPatch = old != nullptr && old->t == 2 ? extJsonGet(old, "patch") : nullptr;
    const std::vector<std::string> entries = patchesByArea(kind) ? battlePatchEntries(v, oldPatch) : byIndex ? patchEntries(v, kind, oldPatch) : std::vector<std::string>();
    extJsonBufPut(b, "{");
    if (old != nullptr && old->t == 2) {
        for (int i = 0; i < old->n; i++) {
            if (std::strcmp(old->keys[i], "add") == 0) {
                if (addedCount(v, kind) == 0) continue;
                extJsonPutKey(b, depth + 1, first, "add");
                putAddList(b, v, kind, &old->v[i], depth + 1);
                wroteAdd = true;
            } else if (byIndex && std::strcmp(old->keys[i], "patch") == 0) {
                if (entries.empty()) continue;
                extJsonPutKey(b, depth + 1, first, "patch");
                putPatchList(b, entries, depth + 1);
                wrotePatch = true;
            } else {
                extJsonPutKey(b, depth + 1, first, old->keys[i]);
                extJsonPutValue(b, &old->v[i], depth + 1);
            }
            first = false;
        }
    }
    if (!wrotePatch && !entries.empty()) {
        extJsonPutKey(b, depth + 1, first, "patch");
        putPatchList(b, entries, depth + 1);
        first = false;
    }
    if (!wroteAdd && addedCount(v, kind) > 0 && (old == nullptr || extJsonGet(old, "add") == nullptr)) {
        extJsonPutKey(b, depth + 1, first, "add");
        putAddList(b, v, kind, nullptr, depth + 1);
        first = false;
    }
    extJsonPutClose(b, depth, !first, '}');
}

bool isPatchList(const char *key, ItemKind *kind) {
    for (ItemKind k : kPatchKinds) {
        if (std::strcmp(key, listKey(k)) == 0) {
            *kind = k;
            return true;
        }
    }
    return false;
}

} // namespace

std::string patchItemText(const CoreItem &it) {
    ExtJsonBuf b = {};
    putAdded(&b, it, nullptr, 0);
    std::string s = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return s;
}

bool patchItemFromText(const std::string &text, CoreItem *out) {
    ExtJson j = {};
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return false;
    const int rc = coreItemFromPatch(&j, out);
    extJsonFree(&j);
    return rc == 0;
}

bool itemEditedByPatch(const StageView &v, ItemRef r) {
    if (!itemIsOriginal(v, r) || !(patchesByIndex(r.kind) || patchesByArea(r.kind))) return false;
    const CoreItem *cur = itemOf(v, r);
    CoreItem base;
    if (cur == nullptr || !baseOf(v, r.kind, r.index, &base)) return false;
    const bool edited = patchesByArea(r.kind) ? !battleDiffEntries(base, *cur).empty() : !diffMembers(base, *cur, r.kind).empty();
    coreItemFree(&base);
    return edited;
}

void applyPatchEntries(StageView &v) {
    if (const ExtJson *sect = extJsonGet(&v.patchRaw, "battles"); sect != nullptr) {
        const ExtJson *list = extJsonGet(sect, "patch");
        if (list != nullptr && list->t == 4) applyBattleEntries(v, list);
    }
    for (ItemKind kind : {ItemKind::Actor, ItemKind::Slot, ItemKind::Object}) {
        const ExtJson *sect = extJsonGet(&v.patchRaw, listKey(kind));
        const ExtJson *list = sect != nullptr ? extJsonGet(sect, "patch") : nullptr;
        if (list == nullptr || list->t != 4) continue;
        CoreItemList *l = listOfMutable(v, kind);
        const int n0 = v.patchOriginal[static_cast<int>(kind)];
        for (int e = 0; e < list->n; e++) {
            const ExtJson &entry = list->v[e];
            const ExtJson *idx = entry.t == 2 ? extJsonGet(&entry, "index") : nullptr;
            if (idx == nullptr || idx->t != 0 || extJsonGet(&entry, "key") != nullptr) continue; // an entry for an item another patch added is not ours
            for (int i = 0; i < n0 && i < l->n; i++) {
                if (originalNumber(l->v[i], i) != static_cast<int>(idx->num)) continue;
                for (int k = 0; k < entry.n; k++) {
                    const char *key = entry.keys[k];
                    if (std::strcmp(key, "index") == 0 || std::strcmp(key, "prependTalks") == 0) continue; // the entry keeps its prependTalks as it is
                    if (kind == ItemKind::Object && std::strcmp(key, "x") != 0 && std::strcmp(key, "y") != 0 && std::strcmp(key, "frame") != 0 && std::strcmp(key, "depth") != 0 && std::strcmp(key, "about") != 0) continue;
                    applyMember(l->v[i], key, entry.v[k]);
                }
                break;
            }
        }
    }
}

bool savePatchFile(StageView &v, std::string &err) {
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    bool first = true;
    bool seen[kPatchKindCount] = {};
    const ExtJson &root = v.patchRaw;
    bool spotsSeen = false;
    for (int i = 0; i < root.n; i++) {
        ItemKind kind;
        if (std::strcmp(root.keys[i], "hiddenSpots") == 0 && v.stage.hasSpots) { // the points and the prize table the view holds
            spotsSeen = true;
            extJsonPutKey(&b, 1, first, "hiddenSpots");
            coreStageSpotsWrite(&b, &v.stage, 1);
        } else if (isPatchList(root.keys[i], &kind)) {
            for (int s = 0; s < kPatchKindCount; s++)
                if (kPatchKinds[s] == kind) seen[s] = true;
            extJsonPutKey(&b, 1, first, root.keys[i]);
            putSection(&b, v, kind, &root.v[i], 1);
        } else {
            extJsonPutKey(&b, 1, first, root.keys[i]);
            extJsonPutValue(&b, &root.v[i], 1);
        }
        first = false;
    }
    for (int s = 0; s < kPatchKindCount; s++) { // a list the file did not have, that now has added items or changed original ones
        if (seen[s]) continue;
        if (addedCount(v, kPatchKinds[s]) == 0 && !(patchesByIndex(kPatchKinds[s]) && !patchEntries(v, kPatchKinds[s], nullptr).empty()) && !(patchesByArea(kPatchKinds[s]) && !battlePatchEntries(v, nullptr).empty())) continue;
        extJsonPutKey(&b, 1, first, listKey(kPatchKinds[s]));
        putSection(&b, v, kPatchKinds[s], nullptr, 1);
        first = false;
    }
    if (!spotsSeen && v.stage.hasSpots) {
        extJsonPutKey(&b, 1, first, "hiddenSpots");
        coreStageSpotsWrite(&b, &v.stage, 1);
        first = false;
    }
    extJsonPutClose(&b, 0, !first, '}');
    extJsonBufPut(&b, "\n");
    if (b.failed || b.data == nullptr) {
        extJsonBufFree(&b);
        err = tr("out of memory");
        return false;
    }
    std::string path = v.dir + "/" + CORE_STAGE_FILE, text = b.data;
    extJsonBufFree(&b);
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (f == nullptr || std::fwrite(text.data(), 1, text.size(), f) != text.size()) {
        if (f != nullptr) std::fclose(f);
        err = trf("could not write %s", path.c_str());
        return false;
    }
    std::fclose(f);
    // what is on disk is now what the view holds: the next save starts from it
    ExtJson reread = {};
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &reread) == 0) {
        extJsonFree(&v.patchRaw);
        v.patchRaw = reread;
    }
    return true;
}
