// The script editor's document; see tech_edit.h.
#include "tech_edit.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "effect_models.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../shim/digimon_ext.h"
#include "../shim/effect_model_mod.h"
#include "../shim/script_mirror.h"
#include "../shim/sprite_fx.h"
#include "../shim/sprite_fx_mod.h"
}

std::string scriptFileName(int slot) { return "scripts/slot" + std::to_string(slot) + ".json"; }

namespace {

bool contains(const std::vector<int> &v, int x) { return std::binary_search(v.begin(), v.end(), x); }

int effectOk(void *, int id) { return contains(scriptEffectIds(), id); }
int effectModelOk(void *, int id) { return contains(scriptEffectModelIds(), id); }
int fighterOk(void *, int id) { return recordDigimonKind(id) > 0; }

// A motion command of a model of the caster's side: the slot must have a motion. The other side's models are not the Studio's (not checked).
int motionOk(void *ud, int model, int motion) {
    const ScriptEnv *e = static_cast<const ScriptEnv *>(ud);
    const bool own = model == 0 || (e->partner ? model == 1 : model == 4);
    return !own || !e->haveSlots || motion >= 62 || (e->slots >> motion & 1) != 0;
}

ScriptCheck checkOf(const ScriptEnv &env) {
    ScriptCheck c{};
    c.motionOk = motionOk;
    c.effectOk = effectOk;
    c.effectModelOk = effectModelOk;
    c.fighterOk = fighterOk;
    c.ud = const_cast<ScriptEnv *>(&env);
    return c;
}

} // namespace

const std::vector<int> &scriptEffectIds() {
    static std::vector<int> ids;
    static unsigned generation = 0;
    static bool done = false;
    if (!done || generation != sfxmGeneration()) { // the game's effects, and the mods' (W37f: read again after a save)
        const SfxTables *t = sfxGameTables();
        int buf[512];
        const int n = t != nullptr ? sfxEffectIds(t, buf, 512) : 0;
        ids.assign(buf, buf + n);
        for (int i = 0; i < sfxmCount(); i++) ids.push_back(sfxmAt(i)->id);
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        done = n > 0;
        generation = sfxmGeneration();
    }
    return ids;
}

const std::vector<int> &scriptEffectModelIds() {
    static std::vector<int> ids;
    static unsigned generation = 0;
    static bool done = false;
    if (!done || generation != emodGeneration()) { // the game's effect models and the mods' (W37f: read again after a save)
        ids = effectModelIds();
        std::sort(ids.begin(), ids.end());
        done = !ids.empty();
        generation = emodGeneration();
    }
    return ids;
}

ScriptEnv scriptEnvOf(const EffectiveModel &model, bool partner) {
    ScriptEnv e;
    e.partner = partner;
    if (model.ok) {
        e.haveSlots = true;
        for (size_t s = 0; s < model.slots.size() && s < 62; s++)
            if (model.slots[s].origin != SlotOrigin::Missing) e.slots |= 1ull << s;
    }
    return e;
}

bool ScriptDoc::openBytes(const unsigned char *bytes, size_t len, const std::string &path, std::string &why) {
    ScriptRows r;
    char w[240] = "";
    if (scriptRowsFromBytes(bytes, len, &r, w, sizeof w) != 0) {
        why = w;
        return false;
    }
    rows_.assign(r.r, r.r + r.n);
    scriptRowsFree(&r);
    path_ = path;
    undo_.clear();
    redo_.clear();
    open_ = true;
    dirty_ = true; // a copy that is not saved yet
    changed();
    return true;
}

bool ScriptDoc::openFile(const std::string &path, std::string &why) {
    const std::string text = recordReadFile(path);
    if (text.empty()) {
        why = path + " cannot be read";
        return false;
    }
    ScriptRows r;
    char w[240] = "";
    if (scriptRowsFromJson(reinterpret_cast<const unsigned char *>(text.data()), text.size(), &r, w, sizeof w) != 0) {
        why = w;
        return false;
    }
    rows_.assign(r.r, r.r + r.n);
    scriptRowsFree(&r);
    path_ = path;
    undo_.clear();
    redo_.clear();
    open_ = true;
    dirty_ = false;
    changed();
    return true;
}

void ScriptDoc::changed() { revision_++; }

void ScriptDoc::push() {
    undo_.push_back(rows_);
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    dirty_ = true;
}

void ScriptDoc::setValue(int row, int index, int value) {
    if (row < 0 || row >= static_cast<int>(rows_.size()) || index < 0 || index >= SCRIPT_ROW_VALS || rows_[static_cast<size_t>(row)].v[index] == value) return;
    push();
    rows_[static_cast<size_t>(row)].v[index] = value;
    changed();
}

void ScriptDoc::setKind(int row, int def) {
    if (row < 0 || row >= static_cast<int>(rows_.size()) || rows_[static_cast<size_t>(row)].def == def) return;
    push();
    rows_[static_cast<size_t>(row)] = scriptRowNew(def);
    changed();
}

void ScriptDoc::insert(int at, int def) {
    if (rows_.size() >= SCRIPT_MAX_ROWS) return;
    at = std::max(0, std::min(at, static_cast<int>(rows_.size())));
    if (!rows_.empty() && at == static_cast<int>(rows_.size())) at--; // the closing command stays last
    push();
    rows_.insert(rows_.begin() + at, scriptRowNew(def));
    changed();
}

void ScriptDoc::erase(int row) {
    if (row < 0 || row >= static_cast<int>(rows_.size()) || row == static_cast<int>(rows_.size()) - 1) return; // the closing command stays
    push();
    rows_.erase(rows_.begin() + row);
    changed();
}

void ScriptDoc::moveRow(int row, int delta) {
    const int to = row + delta, n = static_cast<int>(rows_.size());
    if (row < 0 || row >= n - 1 || to < 0 || to >= n - 1 || delta == 0) return; // the closing command does not move, and nothing moves past it
    push();
    std::swap(rows_[static_cast<size_t>(row)], rows_[static_cast<size_t>(to)]);
    changed();
}

namespace {

bool plainWait(const ScriptRow &r) {
    static const int wait = scriptDefByName("wait");
    return r.def == wait;
}

// `rows` is the script without the command to place, `st` the tick each of its rows runs on (the last is the closing command, at the script's length). Finds the index to insert at for
// `tick`, splitting the plain wait the tick falls inside; `snapped` says the tick fell inside a wait that cannot be split and moved to the nearest boundary.
bool slotFor(std::vector<ScriptRow> &rows, std::vector<int> &st, int tick, int &at, bool &snapped) {
    const int n = static_cast<int>(rows.size());
    if (n == 0 || st.size() != rows.size()) return false;
    tick = std::max(0, std::min(tick, st[static_cast<size_t>(n) - 1]));
    int best = -1;
    for (int k = 0; k < n; k++)
        if (st[static_cast<size_t>(k)] == tick) best = k; // the last row that starts then: the new command goes before the wait that starts at this tick
    if (best >= 0) {
        at = best;
        return true;
    }
    for (int j = 0; j + 1 < n; j++) {
        const int a = st[static_cast<size_t>(j)], b = st[static_cast<size_t>(j) + 1];
        if (a < tick && tick < b) {
            if (plainWait(rows[static_cast<size_t>(j)]) && rows[static_cast<size_t>(j)].v[0] == b - a && rows.size() < SCRIPT_MAX_ROWS) {
                ScriptRow second = rows[static_cast<size_t>(j)];
                rows[static_cast<size_t>(j)].v[0] = tick - a;
                second.v[0] = b - tick;
                rows.insert(rows.begin() + j + 1, second);
                st.insert(st.begin() + j + 1, tick);
                at = j + 1;
                return true;
            }
            snapped = true;
            return slotFor(rows, st, tick - a <= b - tick ? a : b, at, snapped);
        }
    }
    return false;
}

// Two plain waits that now touch (the command between them left) are one wait again.
void mergeWaits(std::vector<ScriptRow> &rows, int i, int &at) {
    if (i <= 0 || i >= static_cast<int>(rows.size()) || !plainWait(rows[static_cast<size_t>(i) - 1]) || !plainWait(rows[static_cast<size_t>(i)])) return;
    const int sum = rows[static_cast<size_t>(i) - 1].v[0] + rows[static_cast<size_t>(i)].v[0];
    if (sum > 32767) return;
    rows[static_cast<size_t>(i) - 1].v[0] = sum;
    rows.erase(rows.begin() + i);
    if (at > i) at--;
}

} // namespace

bool ScriptDoc::moveToTick(int row, int tick, const std::vector<int> &starts, int &at, std::string &why) {
    const int n = static_cast<int>(rows_.size());
    if (row < 0 || row >= n - 1 || starts.size() != rows_.size()) {
        why = "that command cannot move";
        return false;
    }
    if (plainWait(rows_[static_cast<size_t>(row)]) || starts[static_cast<size_t>(row) + 1] != starts[static_cast<size_t>(row)]) {
        why = "a command that waits does not move in time: move the commands around it, or change its wait";
        return false;
    }
    at = row;
    if (starts[static_cast<size_t>(row)] == tick) return true;
    std::vector<ScriptRow> rows = rows_;
    std::vector<int> st = starts;
    const ScriptRow moving = rows[static_cast<size_t>(row)];
    rows.erase(rows.begin() + row);
    st.erase(st.begin() + row);
    mergeWaits(rows, row, at);
    if (static_cast<int>(rows.size()) != static_cast<int>(st.size())) st.erase(st.begin() + row); // the merge took a row: its start goes too
    bool snapped = false;
    int to = 0;
    if (!slotFor(rows, st, tick, to, snapped)) {
        why = "that tick is not in the script";
        return false;
    }
    rows.insert(rows.begin() + to, moving);
    push();
    rows_ = rows;
    at = to;
    changed();
    return true;
}

bool ScriptDoc::insertAtTick(int def, int tick, const std::vector<int> &starts, int &at, std::string &why) {
    if (rows_.size() >= SCRIPT_MAX_ROWS - 2 || starts.size() != rows_.size() || rows_.empty()) {
        why = "the script has no room for another command";
        return false;
    }
    std::vector<ScriptRow> rows = rows_;
    std::vector<int> st = starts;
    bool snapped = false;
    int to = 0;
    if (!slotFor(rows, st, tick, to, snapped)) {
        why = "that tick is not in the script";
        return false;
    }
    rows.insert(rows.begin() + to, scriptRowNew(def));
    push();
    rows_ = rows;
    at = to;
    changed();
    return true;
}

void ScriptDoc::undo() {
    if (undo_.empty()) return;
    redo_.push_back(rows_);
    rows_ = undo_.back();
    undo_.pop_back();
    dirty_ = true;
    changed();
}

void ScriptDoc::redo() {
    if (redo_.empty()) return;
    undo_.push_back(rows_);
    rows_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    changed();
}

bool ScriptDoc::check(const ScriptEnv &env, int &badRow, std::string &why) const {
    ScriptRows s{const_cast<ScriptRow *>(rows_.data()), static_cast<int>(rows_.size())};
    const ScriptCheck c = checkOf(env);
    char w[240] = "";
    if (scriptRowsCheck(&s, &c, &badRow, w, sizeof w) == 0) return true;
    why = w;
    return false;
}

bool ScriptDoc::checkRow(const ScriptEnv &env, int row, std::string &why) const {
    const ScriptCheck c = checkOf(env);
    char w[240] = "";
    if (scriptRowCheck(&rows_[static_cast<size_t>(row)], &c, w, sizeof w) == 0) return true;
    why = w;
    return false;
}

bool ScriptDoc::bytes(std::vector<unsigned char> &out, std::string &why) const {
    ScriptRows s{const_cast<ScriptRow *>(rows_.data()), static_cast<int>(rows_.size())};
    unsigned char *b = nullptr;
    size_t len = 0;
    char w[240] = "";
    if (scriptRowsToBytes(&s, &b, &len, w, sizeof w) != 0) {
        why = w;
        return false;
    }
    out.assign(b, b + len);
    std::free(b);
    return true;
}

bool ScriptDoc::save(const ScriptEnv &env, std::string &why) {
    int bad = -1;
    if (!check(env, bad, why)) return false;
    ScriptRows s{rows_.data(), static_cast<int>(rows_.size())};
    char *json = nullptr;
    size_t len = 0;
    if (scriptRowsToJson(&s, &json, &len) != 0) {
        why = "out of memory";
        return false;
    }
    while (len > 0 && json[len - 1] == '\n') len--; // the writer adds the final newline
    const bool ok = recordWriteWholeFile(path_, std::string(json, len), why);
    std::free(json);
    if (ok) dirty_ = false;
    return ok;
}

void scriptFormPlace(const std::string &mod, const std::string &key, int effectsFighter, int &height, int &distance) {
    const ModelPlace p = modelPlaceOf(recordModDir(mod), key);
    height = p.hasHeight ? p.height : digimonExtFighterHeight(effectsFighter);
    distance = p.hasDistance ? p.distance : digimonExtFighterDistance(effectsFighter);
}

bool scriptCopyFromOriginal(int fighter, int slot, bool formPartner, int toHeight, int toDistance, const std::string &path, std::string &why) {
    size_t len = 0;
    char w[240] = "";
    unsigned char *bytes = digimonExtEffectsScript(fighter, slot, &len, w, sizeof w);
    if (bytes == nullptr) {
        why = w[0] != '\0' ? w : "that slot of the effects archive is empty";
        return false;
    }
    const bool fromPartner = recordDigimonKind(fighter) == 1;
    std::vector<unsigned char> conv(len);
    if (fromPartner != formPartner) {
        const ScriptPlace from{digimonExtFighterHeight(fighter), digimonExtFighterDistance(fighter)}, to{toHeight, toDistance};
        const int n = scriptConvert(bytes, len, !fromPartner, from, !formPartner, to, conv.data(), conv.size(), w, sizeof w);
        if (n < 0) {
            std::free(bytes);
            why = w;
            return false;
        }
    } else {
        std::memcpy(conv.data(), bytes, len);
    }
    std::free(bytes);
    ScriptDoc d;
    if (!d.openBytes(conv.data(), conv.size(), path, why)) return false;
    ScriptEnv none;
    return d.save(none, why);
}
