// The Digimon and enemy form's model (World Editor W3); the members of RecordDoc declared in records_model.h for ContentType::Digimon.
//
// Nothing here is a second parser or a second set of rules: the ranges and checks are the shim's own (digimon_ext.h digimonExtField*), the original values come
// from the exported reference (data/content/digimon.json), and after every Save the mods are loaded by the game's own loader (digimonExtLoad, then the builders of
// the battle table and the fighters file, which log the warnings about a model's motions), with the lines it logged about this record read back. The loader's
// enemy and model checks read the disc's battle table and fighters file: the Studio asks the host for them (recordSetDiscHook) and says so when there is none.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "i18n.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/digimon_ext.h"
#include "../shim/text_codec.h"
#include "../shim/text_reflow.h"
#include "../shim/item_ext.h"
#include "../shim/mods.h"
#include "../shim/port_fs.h"
#include "../shim/tech_ext.h"
}

namespace fs = std::filesystem;

namespace {

int (*gDiscHook)(const char *) = nullptr;
const char *gDisc = nullptr;

// ---- the reference of the originals ----

struct Reference {
    ExtJson doc{};
    std::map<int, const ExtJson *> byId;
    bool loaded = false;
};

const Reference &reference() {
    static Reference r;
    if (r.loaded) return r;
    r.loaded = true;
    const std::string text = recordReadFile((fs::path(recordDataDir()) / "content" / "digimon.json").string());
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &r.doc) != 0) return r;
    const ExtJson *e = extJsonGet(&r.doc, "entries");
    for (int i = 0; e != nullptr && e->t == 2 && i < e->n; i++) {
        const ExtJson *id = extJsonGet(&e->v[i], "id");
        if (id != nullptr && id->t == 0) r.byId[static_cast<int>(id->num)] = &e->v[i];
    }
    return r;
}

const ExtJson *refEntry(int id) {
    const Reference &r = reference();
    const auto it = r.byId.find(id);
    return it == r.byId.end() ? nullptr : it->second;
}

std::vector<std::string> splitDots(const std::string &s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '.') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

const ExtJson *walk(const ExtJson *e, const std::vector<std::string> &path) {
    for (const std::string &k : path) {
        e = e != nullptr ? extJsonGet(e, k.c_str()) : nullptr;
        if (e == nullptr) return nullptr;
    }
    return e;
}

bool allDigits(const std::string &s) {
    if (s.empty() || s.size() > 9) return false;
    for (char c : s)
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

std::string strMember(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

std::string trim(std::string t) {
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}

// ---- words ----

std::string subLabel(const std::string &k) {
    if (k == "strength") return tr("Strength");
    if (k == "defense") return tr("Defense");
    if (k == "spirit") return tr("Spirit");
    if (k == "wisdom") return tr("Wisdom");
    if (k == "speed") return tr("Speed");
    if (k == "charisma") return tr("Charisma");
    if (k == "attack") return tr("Attack");
    if (k == "poison") return tr("Poison");
    if (k == "paralysis") return tr("Paralysis");
    if (k == "confusion") return tr("Confusion");
    if (k == "sleep") return tr("Sleep");
    if (k == "knockOut") return tr("Knock-out");
    return k;
}

std::string plainOfDigimon(const std::string &name) {
    if (name == "hp") return tr("HP");
    if (name == "mp") return tr("MP");
    if (name == "hpGrowth") return tr("HP growth");
    if (name == "mpGrowth") return tr("MP growth");
    if (name == "expRate") return tr("Experience rate");
    if (name == "expLevel") return tr("Experience level");
    if (name == "family") return tr("Family");
    if (name == "itemChance") return tr("Item drop chance");
    const std::vector<std::string> p = splitDots(name);
    if (p.size() == 3 && p[0] == "skills") return trf("Skill slot %s: level", p[1].c_str());
    if (p.size() != 2) return name;
    if (p[0] == "stats") return std::string(tr("Stat")) + ": " + subLabel(p[1]);
    if (p[0] == "statusResists") return std::string(tr("Status resist")) + ": " + subLabel(p[1]);
    if (p[0] == "statGrowth") return std::string(tr("Stat growth")) + ": " + subLabel(p[1]);
    if (p[0] == "resistances") return trf("Resistance to element %s", p[1].c_str());
    if (p[0] == "resistGrowth") return trf("Resistance growth, element %s", p[1].c_str());
    if (p[0] == "knownLevels") return trf("Skill %d is known at level", std::atoi(p[1].c_str()) + 1);
    return name;
}

std::string noteOfDigimon(const std::string &name) {
    if (name == "hp") return tr("Starting hit points.");
    if (name == "mp") return tr("Starting magic points.");
    if (name == "hpGrowth") return tr("How many hit points it gains each level.");
    if (name == "mpGrowth") return tr("How many magic points it gains each level.");
    if (name == "expRate") return tr("How fast it levels up.");
    if (name == "expLevel") return tr("The level the experience curve starts counting from.");
    if (name == "family") return tr("Its family. Only a value some original Digimon of this kind has is accepted (it indexes a game table).");
    if (name == "itemChance") return tr("How likely the enemy is to drop its item, out of 1023.");
    const std::vector<std::string> p = splitDots(name);
    if (p.empty()) return "";
    if (p[0] == "stats") return tr("A battle stat. A partner form's go to 999, an enemy's to 32767.");
    if (p[0] == "resistances") return tr("How well it resists one of the seven elements, in the game's order. Higher resists more.");
    if (p[0] == "statusResists") return tr("How well it resists a status ailment.");
    if (p[0] == "statGrowth") return tr("The column of the level-up gain table this stat grows from (0 to 5).");
    if (p[0] == "resistGrowth") return tr("The row of the resistance gain tables this element grows from (1 to 5).");
    if (p[0] == "knownLevels") return tr("The level at which this skill slot counts as known.");
    if (p[0] == "skills") return tr("The level this skill slot is learned at.");
    return "";
}

// ---- the reference values of a field or a reference ----

bool refNumber(const ExtJson *e, const std::string &name, long &out) {
    const ExtJson *v = walk(e, splitDots(name));
    if (v != nullptr && v->t == 0) {
        out = static_cast<long>(v->num);
        return true;
    }
    if (v == nullptr && name.rfind("skills.", 0) == 0) { // an empty skill slot
        out = 0;
        return true;
    }
    return false;
}

std::string refString(const ExtJson *e, const std::string &name) {
    const ExtJson *v = walk(e, splitDots(name));
    if (v == nullptr) return "";
    if (v->t == 1 && v->str != nullptr) return v->str;
    if (v->t == 0 && v->num > 0) return std::to_string(static_cast<long>(v->num));
    return "";
}

// A technique or item reference as the form takes it: a number, "dw3:tech/N" or a mod's name; the loader's own resolvers decide (the mods' entries need their loaders).
void loadItems() { itemExtLoad(); }
void loadTechs() { techExtLoad(); }

bool refOk(bool tech, const std::string &text, std::string &why) {
    if (text == "0") return true;
    recordCaptureStderr(loadItems);
    recordCaptureStderr(loadTechs);
    bool ok;
    if (allDigits(text)) {
        const long n = std::atol(text.c_str());
        ok = tech ? n >= 0 && n <= techExtOriginalMax() : itemExtIdOk(n) != 0;
    } else {
        ok = tech ? techExtResolve(text.c_str()) > 0 : itemExtByName(text.c_str()) > 0;
    }
    techExtReset();
    itemExtReset();
    if (!ok) why = tech ? trf("not a technique: 0, 1 to %d, \"dw3:tech/<id>\" or \"<mod>:<key>\"", techExtOriginalMax()) : tr("not an item: 0, 1 to 402, \"dw3:item/<id>\" or \"<mod>:<key>\"");
    return ok;
}

// ---- writing a tree of dotted names ----

struct Node {
    std::string key, val;
    bool leaf = false, str = false;
    std::vector<Node> kids;
};

void insertPath(Node &root, const std::vector<std::string> &path, const std::string &val, bool str) {
    Node *n = &root;
    for (const std::string &k : path) {
        Node *next = nullptr;
        for (Node &c : n->kids)
            if (c.key == k) next = &c;
        if (next == nullptr) {
            n->kids.push_back(Node());
            next = &n->kids.back();
            next->key = k;
        }
        n = next;
    }
    n->leaf = true;
    n->val = val;
    n->str = str;
}

void emitKids(ExtJsonBuf *b, const Node &n, int depth, bool &first) {
    for (const Node &c : n.kids) {
        extJsonPutKey(b, depth, first, c.key.c_str());
        first = false;
        if (c.leaf) {
            if (c.str) extJsonPutString(b, c.val.c_str());
            else extJsonPutNumber(b, std::atof(c.val.c_str()));
        } else {
            extJsonBufPut(b, "{");
            bool f2 = true;
            emitKids(b, c, depth + 1, f2);
            extJsonPutClose(b, depth, 1, '}');
        }
    }
}

const char *kDonorNames[4] = {"from", "model", "motions", "effects"};

} // namespace

// ---- the reference, for the others ----

int recordDigimonKind(int id) {
    const ExtJson *e = refEntry(id);
    if (e == nullptr) return 0;
    const ExtJson *k = extJsonGet(e, "kind");
    if (k == nullptr || k->t != 1 || k->str == nullptr) return 0;
    return std::strcmp(k->str, "partner") == 0 ? 1 : std::strcmp(k->str, "enemy") == 0 ? 2 : 0;
}

std::string recordDigimonName(int id) {
    const ExtJson *e = refEntry(id);
    const ExtJson *n = e != nullptr ? extJsonGet(e, "eng") : nullptr;
    return n != nullptr && n->t == 1 && n->str != nullptr ? n->str : "";
}

bool recordDigimonBase(int id) {
    const ExtJson *e = refEntry(id);
    return recordDigimonKind(id) > 0 && extJsonGet(e, "placeholder") == nullptr;
}

void recordSetDiscHook(int (*hook)(const char *disc), const char *disc) {
    gDiscHook = hook;
    gDisc = disc;
}

// ---- the form ----

bool recordDiscReady() { return gDiscHook != nullptr && gDiscHook(gDisc) != 0; }
bool RecordDoc::hasDisc() const { return gDiscHook != nullptr && gDiscHook(gDisc) != 0; }

std::string recordDiscMissingNote() {
    return tr("The Studio has no disc, so it cannot run the game's check of enemies, new Digimon and models (they read the disc's battle table and fighters). Open the Studio with your game disc selected. Partner forms are checked anyway.");
}

std::string RecordDoc::discNote() const { return hasDisc() ? std::string() : recordDiscMissingNote(); }

int RecordDoc::nameWidthPx(int lang) const { return recordTextWidthPx(text_[0][lang]); }

int recordTextWidthPx(const std::string &s) {
    TrOptions o;
    if (s.empty() || !trEngineMetrics(&o)) return -1;
    char *raw = tcUglify(s.c_str());
    uint8_t *enc = nullptr;
    size_t el = 0;
    char err[200];
    int px = -1;
    if (raw != nullptr && tcEncode(raw, &enc, &el, err, sizeof err) == 0) px = trMaxLine(&o, enc, el);
    std::free(raw);
    std::free(enc);
    return px;
}

const char *RecordDoc::donorName(int i) const { return kDonorNames[i]; }

std::string RecordDoc::donorPlain(int i) const {
    switch (i) {
    case 0: return tr("Template (layout)");
    case 1: return tr("Model");
    case 2: return tr("Motions");
    default: return tr("Effects");
    }
}

void RecordDoc::buildFieldsDigimon() {
    std::map<std::string, std::pair<char, long>> kept;
    for (size_t i = 0; i < fields_.size(); i++) kept[fields_[i].name] = {set_[i], value_[i]};
    std::map<std::string, std::string> keptRefs;
    for (const Ref &r : refs_) keptRefs[r.name] = r.value;
    fields_.clear();
    orig_.clear();
    value_.clear();
    set_.clear();
    refs_.clear();
    partner_ = recordDigimonKind(baseId_) != 1 ? false : true;
    const ExtJson *e = refEntry(baseId_);
    for (int i = 0; i < digimonExtFieldCount(partner_ ? 1 : 0); i++) {
        DigimonExtFieldInfo info;
        if (!digimonExtFieldAt(partner_ ? 1 : 0, i, &info)) continue;
        RecordField f;
        f.name = info.name;
        f.lo = info.lo;
        f.hi = info.hi;
        f.fromOriginals = info.onlyOriginalValues != 0;
        if (f.fromOriginals) {
            long vals[256];
            const int n = digimonExtFieldValues(partner_ ? 1 : 0, info.name, vals, 256);
            f.allowed.assign(vals, vals + n);
        }
        long o = 0;
        if (!refNumber(e, f.name, o)) continue;
        f.plain = plainOfDigimon(f.name);
        f.note = noteOfDigimon(f.name);
        const auto k = kept.find(f.name);
        fields_.push_back(f);
        orig_.push_back(o);
        set_.push_back(k != kept.end() ? k->second.first : 0);
        value_.push_back(k != kept.end() ? k->second.second : o);
    }
    const auto addRef = [&](const std::string &name, const std::string &plain, bool tech, bool optional) {
        Ref r;
        r.name = name;
        r.plain = plain;
        r.tech = tech;
        r.optional = optional;
        r.original = refString(e, name);
        const auto k = keptRefs.find(name);
        if (k != keptRefs.end()) r.value = k->second;
        refs_.push_back(r);
    };
    if (partner_) {
        for (int s = 1; s <= 6; s++) addRef("skills." + std::to_string(s) + ".tech", trf("Skill slot %d: technique", s), true, true);
    } else {
        for (int s = 1; s <= 3; s++) addRef("techs." + std::to_string(s), trf("Technique %d", s), true, s > 1);
        addRef("item", tr("Item it drops"), false, true);
    }
    loader_.assign(fields_.size(), 0);
}

namespace {

// The animation script and the English name of each original technique (content/techs.json), read once like the Digimon reference.
struct TechTable {
    std::map<int, int> scripts;
    std::map<int, std::string> names;
    std::map<int, TechScriptData> data;
};

const TechTable &techTable() {
    static TechTable table;
    static bool loaded = false;
    if (loaded) return table;
    loaded = true;
    const std::string text = recordReadFile((fs::path(recordDataDir()) / "content" / "techs.json").string());
    ExtJson j;
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return table;
    const ExtJson *e = extJsonGet(&j, "entries");
    for (int i = 0; e != nullptr && e->t == 2 && i < e->n; i++) {
        const ExtJson *id = extJsonGet(&e->v[i], "id"), *sc = extJsonGet(&e->v[i], "script"), *nm = extJsonGet(&e->v[i], "eng");
        if (id == nullptr || id->t != 0) continue;
        if (sc != nullptr && sc->t == 0) table.scripts[static_cast<int>(id->num)] = static_cast<int>(sc->num);
        if (sc != nullptr && sc->t == 0) { // what the technique gives its script (the game's pcPreviewTech reads the same fields)
            auto num = [&](const char *key, int fallback) {
                const ExtJson *v = extJsonGet(&e->v[i], key);
                return v != nullptr && v->t == 0 ? static_cast<int>(v->num) : fallback;
            };
            TechScriptData d;
            d.script = static_cast<int>(sc->num);
            d.effect = num("scriptEffect", 0);
            d.sound = num("scriptSound", 0);
            d.stage = num("element", 0) >= 2 || num("family", 0) >= 2 ? num("scriptStage", -1) : -1; // ELEMENT_FIRST, FAMILY_FIRST (battle.h): WFIGHTMN_startTech's rule
            table.data[static_cast<int>(id->num)] = d;
        }
        if (nm != nullptr && nm->t == 1 && nm->str != nullptr) table.names[static_cast<int>(id->num)] = nm->str;
    }
    extJsonFree(&j);
    return table;
}

const std::map<int, int> &techScripts() { return techTable().scripts; }

// The original technique a reference names ("dw3:tech/N" or a number), 0 for anything else (a mod's technique, none).
int originalTech(const std::string &ref) {
    if (allDigits(ref)) return std::atoi(ref.c_str());
    return ref.rfind("dw3:tech/", 0) == 0 && allDigits(ref.substr(9)) ? std::atoi(ref.c_str() + 9) : 0;
}

} // namespace

int recordTechScript(int tech) {
    const auto it = techScripts().find(tech);
    return it == techScripts().end() ? -1 : it->second;
}

bool recordTechScriptData(int tech, TechScriptData &out) {
    const auto it = techTable().data.find(tech);
    if (it == techTable().data.end()) return false;
    out = it->second;
    return true;
}

std::vector<std::string> recordTechNamesOfScripts(const std::vector<int> &scripts, int max) {
    std::vector<std::string> out;
    const TechTable &t = techTable();
    for (const auto &kv : t.scripts) { // by technique id: the same examples every time
        if (static_cast<int>(out.size()) >= max) break;
        if (std::find(scripts.begin(), scripts.end(), kv.second) == scripts.end()) continue;
        const auto n = t.names.find(kv.first);
        if (n == t.names.end() || n->second.size() < 3) continue; // a placeholder ("a") is no example
        if (std::find(out.begin(), out.end(), n->second) == out.end()) out.push_back(n->second);
    }
    return out;
}

int recordFighterHasScript(int fighter, int script) {
    const ExtJson *e = refEntry(fighter);
    const ExtJson *slots = e != nullptr ? extJsonGet(e, "scriptSlots") : nullptr;
    if (slots == nullptr || slots->t != 4) return -1;
    for (int i = 0; i < slots->n; i++)
        if (slots->v[i].t == 0 && static_cast<int>(slots->v[i].num) == script) return 1;
    return 0;
}

int RecordDoc::animModel() const {
    const int from = donor_[0].empty() ? -1 : recordOriginalNamed(ContentType::Digimon, donor_[0]);
    return from > 0 ? from : baseId_;
}

bool RecordDoc::techFits(const std::string &ref, std::string *why) const {
    const int tech = originalTech(trim(ref));
    if (tech <= 0) return true;
    const auto sc = techScripts().find(tech);
    const ExtJson *fighter = refEntry(animModel());
    const ExtJson *slots = fighter != nullptr ? extJsonGet(fighter, "scriptSlots") : nullptr;
    if (sc == techScripts().end() || slots == nullptr || slots->t != 4) return true; // the export cannot tell: the loader checks on Save
    std::vector<int> need = {sc->second};
    if (partner_ && sc->second == 5) need.insert(need.end(), {6, 8});
    else if (partner_ && sc->second == 6) need.push_back(8);
    for (int n : need) {
        bool has = false;
        for (int i = 0; i < slots->n; i++) has = has || (slots->v[i].t == 0 && static_cast<int>(slots->v[i].num) == n);
        if (!has) {
            if (why != nullptr)
                *why = trf("its model (%s, %d) has no script slot %d to animate it (the technique's animation is script %d)", recordDigimonName(animModel()).c_str(), animModel(), n, sc->second);
            return false;
        }
    }
    return true;
}

bool RecordDoc::techOffered(const std::string &ref, bool showNormalAttacks) const {
    if (partner_ && !showNormalAttacks && recordEnemyNormalAttack(originalTech(trim(ref)))) return false;
    return techFits(ref);
}

bool RecordDoc::setRef(int r, const std::string &text, std::string &why) {
    if (!editable()) {
        why = tr("this is an original of the game: read-only");
        return false;
    }
    Ref &ref = refs_[static_cast<size_t>(r)];
    const std::string t = trim(text);
    if (t.empty()) {
        ref.value.clear();
        return true;
    }
    if (t == "0" && !ref.optional) {
        why = tr("the first technique cannot be empty");
        return false;
    }
    if (!refOk(ref.tech, t, why)) return false;
    if (ref.tech && t != "0" && !techFits(t, &why)) return false;
    ref.value = t;
    return true;
}

bool RecordDoc::setDonor(int i, const std::string &text, std::string &why) {
    if (!editable() || changesOriginal_) {
        why = tr("an original's model cannot be replaced");
        return false;
    }
    const std::string t = trim(text);
    if (t.empty()) {
        donor_[i].clear();
        return true;
    }
    const int id = allDigits(t) ? std::atoi(t.c_str()) : recordOriginalNamed(ContentType::Digimon, t);
    if (id <= 0 || recordDigimonKind(id) == 0 || (recordDigimonKind(id) == 1) != partner_) {
        why = partner_ ? tr("a model donor must be an original partner form (it has the layout of this kind)") : tr("a model donor must be an original enemy (it has the layout of this kind)");
        return false;
    }
    donor_[i] = "dw3:digimon/" + std::to_string(id);
    hasModel_ = true;
    return true;
}

int RecordDoc::fill() const {
    for (const Raw &r : modelExtra_)
        if (r.key == "fill") return std::atoi(r.text.c_str());
    return -1;
}

bool RecordDoc::setFill(int slot, std::string &why) {
    if (!editable() || changesOriginal_) {
        why = tr("an original's model cannot be replaced");
        return false;
    }
    if (slot >= 0 && !hasModel_) {
        why = tr("the fill belongs to a model by reference: this Digimon has none");
        return false;
    }
    if (slot > 61) {
        why = tr("a motion slot is 0 to 61");
        return false;
    }
    for (size_t i = 0; i < modelExtra_.size(); i++)
        if (modelExtra_[i].key == "fill") {
            modelExtra_.erase(modelExtra_.begin() + static_cast<long>(i));
            break;
        }
    if (slot >= 0) modelExtra_.push_back({"fill", std::to_string(slot)});
    return true;
}

// "scripts" of the model object (W37e): the raw text of the object is kept in modelExtra_, so the entries are read and rebuilt from it.
std::string RecordDoc::scriptEntry(int slot) const {
    for (const Raw &r : modelExtra_) {
        if (r.key != "scripts") continue;
        ExtJson j;
        std::string out;
        if (extJsonParse(reinterpret_cast<const uint8_t *>(r.text.data()), r.text.size(), &j) != 0) return out;
        const ExtJson *e = extJsonGet(&j, std::to_string(slot).c_str());
        if (e != nullptr) {
            ExtJsonBuf b;
            std::memset(&b, 0, sizeof b);
            extJsonPutValue(&b, e, 0);
            out = b.data != nullptr ? b.data : "";
            extJsonBufFree(&b);
        }
        extJsonFree(&j);
        return out;
    }
    return std::string();
}

bool RecordDoc::setScriptEntry(int slot, const std::string &entryJson, std::string &why) {
    if (!editable() || changesOriginal_ || !hasModel_) {
        why = tr("the scripts belong to a model by reference: give this Digimon one first (its \"3D model\" in the form)");
        return false;
    }
    if (slot < 0 || slot > 17) {
        why = tr("a script slot is 0 to 17");
        return false;
    }
    ExtJson cur, entry;
    std::memset(&cur, 0, sizeof cur);
    std::memset(&entry, 0, sizeof entry);
    size_t at = modelExtra_.size();
    for (size_t i = 0; i < modelExtra_.size(); i++)
        if (modelExtra_[i].key == "scripts") at = i;
    if (at < modelExtra_.size() && extJsonParse(reinterpret_cast<const uint8_t *>(modelExtra_[at].text.data()), modelExtra_[at].text.size(), &cur) != 0) at = modelExtra_.size();
    if (!entryJson.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(entryJson.data()), entryJson.size(), &entry) != 0) {
        why = tr("the script entry is not valid JSON");
        return false;
    }
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool any = false;
    const std::string mine = std::to_string(slot);
    for (int i = 0; at < modelExtra_.size() && i < cur.n; i++) {
        if (mine == cur.keys[i]) continue;
        extJsonPutKey(&b, 3, !any, cur.keys[i]);
        extJsonPutValue(&b, &cur.v[i], 3);
        any = true;
    }
    if (!entryJson.empty()) {
        extJsonPutKey(&b, 3, !any, mine.c_str());
        extJsonPutValue(&b, &entry, 3);
        any = true;
    }
    extJsonPutClose(&b, 2, any ? 1 : 0, '}');
    const std::string text = b.data != nullptr ? b.data : "{}";
    extJsonBufFree(&b);
    extJsonFree(&cur);
    extJsonFree(&entry);
    if (at < modelExtra_.size()) modelExtra_.erase(modelExtra_.begin() + static_cast<long>(at));
    if (any) modelExtra_.push_back({"scripts", text});
    return true;
}

// ---- reading the file ----

bool RecordDoc::openDigimon(std::string &why) {
    if (mod_.empty()) { // an original: its number is in the name
        baseId_ = recordOriginalNamed(type_, key_);
        if (recordDigimonKind(baseId_) == 0) {
            why = trf("%s is not an original Digimon", key_.c_str());
            return false;
        }
        buildFieldsDigimon();
        text_[0][0] = recordDigimonName(baseId_);
        open_ = true;
        snapshot_ = entryText();
        return true;
    }
    const std::string prefix = mod_ + ":";
    if (key_.rfind(prefix, 0) != 0) {
        why = trf("%s is not an entry of %s", key_.c_str(), mod_.c_str());
        return false;
    }
    short_ = key_.substr(prefix.size());
    const std::string dir = recordModDir(mod_);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod_.c_str());
        return false;
    }
    changesOriginal_ = digimonExtKeyIsOriginal(short_.c_str());
    file_ = (fs::path(dir) / "digimon" / short_ / "digimon.json").string();
    const std::string text = recordReadFile(file_);
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) {
        why = trf("%s is not valid JSON", file_.c_str());
        return false;
    }
    if (changesOriginal_) {
        baseId_ = std::atoi(short_.c_str() + 1);
    } else {
        const ExtJson *b = extJsonGet(&j, "base");
        baseId_ = b == nullptr ? 0 : b->t == 0 && extWhole(b->num, 1, 100000) ? static_cast<int>(b->num) : b->t == 1 && b->str != nullptr ? recordOriginalNamed(type_, b->str) : 0;
    }
    if (!recordDigimonBase(baseId_) && !(changesOriginal_ && recordDigimonKind(baseId_) > 0)) {
        extJsonFree(&j);
        why = changesOriginal_ ? trf("%s changes a Digimon the game does not have", short_.c_str()) : trf("%s has no valid base: an original partner form or enemy, by its name or its number", key_.c_str());
        return false;
    }
    buildFieldsDigimon();
    std::vector<std::string> notes;
    const auto notAccepted = [&](const std::string &what) { notes.push_back(trf("\"%s\" in the file is not accepted by the game and is left out when you save", what.c_str())); };
    const int depth = 1;
    const auto raw = [&](const char *k, const ExtJson &v, int at) {
        ExtJsonBuf b;
        std::memset(&b, 0, sizeof b);
        extJsonPutValue(&b, &v, at);
        extra_.push_back({k, b.data != nullptr ? b.data : ""});
        extJsonBufFree(&b);
    };
    // one numeric or reference member at a dotted path; false when `path` is not one of this record's
    std::function<void(const ExtJson &, const std::string &)> take = [&](const ExtJson &v, const std::string &path) {
        char w[200];
        const int f = fieldOf(path);
        int r = -1;
        for (int i = 0; i < refs(); i++)
            if (refs_[static_cast<size_t>(i)].name == path) r = i;
        if (f >= 0 || r >= 0) {
            if (f >= 0 && v.t == 0 && digimonExtFieldCheck(partner_ ? 1 : 0, path.c_str(), v.num, w, sizeof w) != 0) {
                set_[static_cast<size_t>(f)] = 1;
                value_[static_cast<size_t>(f)] = static_cast<long>(v.num);
            } else if (r >= 0 && ((v.t == 1 && v.str != nullptr) || v.t == 0)) {
                std::string t = v.t == 1 ? v.str : std::to_string(static_cast<long>(v.num));
                std::string w;
                if (refOk(refs_[static_cast<size_t>(r)].tech, t, w)) refs_[static_cast<size_t>(r)].value = t;
                else notAccepted(path);
            } else {
                notAccepted(path);
            }
            return;
        }
        if (v.t == 2) {
            for (int i = 0; i < v.n; i++) take(v.v[i], path + "." + v.keys[i]);
            return;
        }
        notAccepted(path);
    };
    const auto one = [&](const std::string &k, const ExtJson &v, bool topLevel) { // one member of a facet's object or of the record itself
        {
            if (k == "skills" && v.t == 2) { // {"6": {"tech": .., "level": ..}}
                for (int s = 0; s < v.n; s++) {
                    const std::string slot = std::string("skills.") + v.keys[s];
                    if (v.v[s].t != 2) {
                        notAccepted(slot);
                        continue;
                    }
                    for (int m = 0; m < v.v[s].n; m++) take(v.v[s].v[m], slot + "." + v.v[s].keys[m]);
                }
                return;
            }
            const bool known = fieldOf(k) >= 0 || k == "stats" || k == "resistances" || k == "statusResists" || k == "statGrowth" || k == "resistGrowth" || k == "knownLevels" || k == "techs" || k == "item" ||
                               std::any_of(refs_.begin(), refs_.end(), [&](const Ref &r) { return r.name == k; });
            if (known) take(v, k);
            else if (topLevel) raw(k.c_str(), v, depth);
            else notAccepted(k);
        }
    };
    if (changesOriginal_) {
        for (int i = 0; i < j.n; i++) {
            const std::string k = j.keys[i];
            const ExtJson &v = j.v[i];
            if (k == "format" || k == "base") continue;
            if (k == "name") {
                name_ = v.t == 1 && v.str != nullptr ? v.str : "";
            } else if (k == (partner_ ? "partner" : "enemy") && v.t == 2) {
                for (int m = 0; m < v.n; m++) one(v.keys[m], v.v[m], false);
            } else {
                raw(k.c_str(), v, 1);
            }
        }
    } else {
        for (int i = 0; i < j.n; i++) {
            const std::string k = j.keys[i];
            const ExtJson &v = j.v[i];
            if (k == "format" || k == "base") continue;
            if (k == "name") {
                name_ = v.t == 1 && v.str != nullptr ? v.str : "";
            } else if (k == "title" || k == "description") {
                for (int l = 0; l < kRecordLangs; l++) text_[k == "title" ? 0 : 1][l] = strMember(&v, recordLangCode(l));
            } else if (k == "model" && v.t == 2) {
                bool editable = true;
                std::vector<Raw> rest;
                std::string donors[4];
                for (int m = 0; m < v.n; m++) {
                    const std::string mk = v.keys[m];
                    int slot = -1;
                    for (int d = 0; d < 4; d++)
                        if (mk == kDonorNames[d]) slot = d;
                    const ExtJson &mv = v.v[m];
                    const int id = mv.t == 1 && mv.str != nullptr ? recordOriginalNamed(type_, mv.str) : mv.t == 0 ? static_cast<int>(mv.num) : -1;
                    if (slot >= 0 && id > 0 && recordDigimonKind(id) > 0) {
                        donors[slot] = "dw3:digimon/" + std::to_string(id);
                    } else if (mk == "scripts" || mk == "fill") {
                        ExtJsonBuf b;
                        std::memset(&b, 0, sizeof b);
                        extJsonPutValue(&b, &mv, 2);
                        rest.push_back({mk, b.data != nullptr ? b.data : ""});
                        extJsonBufFree(&b);
                    } else {
                        editable = false;
                    }
                }
                if (editable) {
                    hasModel_ = true;
                    for (int d = 0; d < 4; d++) donor_[d] = donors[d];
                    modelExtra_ = rest;
                } else {
                    raw("model", v, 1);
                }
            } else {
                one(k, v, true);
            }
        }
    }
    extJsonFree(&j);
    open_ = true;
    snapshot_ = entryText();
    problems_ = notes;
    return true;
}

// ---- writing the file ----

std::string RecordDoc::entryTextDigimon() const {
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool first = true;
    const auto key = [&](int depth, const char *k) {
        extJsonPutKey(&b, depth, first, k);
        first = false;
    };
    key(1, "format");
    extJsonPutString(&b, "digimon-digimon-v1");
    key(1, "name");
    extJsonPutString(&b, (name_.empty() ? short_ : name_).c_str());
    // the numbers and references the mod sets, as a tree: the fields first, then each skill slot (technique, level), then an enemy's techniques and item
    Node tree;
    for (size_t i = 0; i < fields_.size(); i++)
        if (set_[i] && fields_[i].name.rfind("skills.", 0) != 0) insertPath(tree, splitDots(fields_[i].name), std::to_string(value_[i]), false);
    const auto refNode = [&](const Ref &r) {
        if (r.value.empty()) return;
        insertPath(tree, splitDots(r.name), r.value, !allDigits(r.value));
    };
    if (partner_) {
        for (int s = 1; s <= 6; s++) {
            for (const Ref &r : refs_)
                if (r.name == "skills." + std::to_string(s) + ".tech") refNode(r);
            const int f = fieldOf("skills." + std::to_string(s) + ".level");
            if (f >= 0 && set_[static_cast<size_t>(f)]) insertPath(tree, splitDots(fields_[static_cast<size_t>(f)].name), std::to_string(value_[static_cast<size_t>(f)]), false);
        }
    } else {
        for (const Ref &r : refs_) refNode(r);
    }
    if (changesOriginal_) {
        key(1, partner_ ? "partner" : "enemy");
        extJsonBufPut(&b, "{");
        bool f2 = true;
        emitKids(&b, tree, 2, f2);
        extJsonPutClose(&b, 1, !f2, '}');
    } else {
        key(1, "base");
        extJsonPutString(&b, ("dw3:digimon/" + std::to_string(baseId_)).c_str());
        bool anyDonor = false;
        for (const std::string &d : donor_) anyDonor = anyDonor || !d.empty();
        if (hasModel_ && (anyDonor || !modelExtra_.empty())) {
            key(1, "model");
            extJsonBufPut(&b, "{");
            bool f2 = true;
            for (int d = 0; d < 4; d++) {
                if (donor_[d].empty()) continue;
                extJsonPutKey(&b, 2, f2, kDonorNames[d]);
                extJsonPutString(&b, donor_[d].c_str());
                f2 = false;
            }
            for (const Raw &r : modelExtra_) {
                extJsonPutKey(&b, 2, f2, r.key.c_str());
                extJsonBufPut(&b, r.text.c_str());
                f2 = false;
            }
            extJsonPutClose(&b, 1, 1, '}');
        }
        for (int kind = 0; kind < 2; kind++) {
            bool any = false;
            for (int l = 0; l < kRecordLangs; l++) any = any || !text_[kind][l].empty();
            if (!any) continue;
            key(1, textKey(kind));
            extJsonBufPut(&b, "{");
            bool f2 = true;
            for (int l = 0; l < kRecordLangs; l++) {
                if (text_[kind][l].empty()) continue;
                extJsonPutKey(&b, 2, f2, recordLangCode(l));
                extJsonPutString(&b, text_[kind][l].c_str());
                f2 = false;
            }
            extJsonPutClose(&b, 1, 1, '}');
        }
        bool f2 = false;
        emitKids(&b, tree, 1, f2); // the record's numbers are members of the record itself
    }
    for (const Raw &r : extra_) {
        key(1, r.key.c_str());
        extJsonBufPut(&b, r.text.c_str());
    }
    extJsonPutClose(&b, 0, 1, '}');
    const std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

// ---- the loader's verdict ----

namespace {

void loadDigimon() {
    itemExtLoad();
    techExtLoad();
    digimonExtLoad();
    size_t n = 0; // the builders log the motion warnings of the models (checkMotions): run them as the game does before it serves the files
    std::free(digimonExtBuildBattleTable(&n));
    std::free(digimonExtBuildFighters(&n));
}

} // namespace

bool recordLoaderNoise(const std::string &line) {
    // The Studio runs the loaders without the disc's file table, so the loader has no virtual file number to put a motions copy (partner forms, "fill") in: it logs that and uses
    // the donor's file as is. The game itself has the numbers (the copy is made at start), so the line says nothing about the mod.
    return pfsVirtualBase() <= 0 && line.find("the motions copy has no file number left") != std::string::npos;
}

void RecordDoc::verifyDigimon() {
    checked_ = true;
    loaded_ = false;
    problems_.clear();
    discChecked_ = hasDisc();
    const std::string log = recordCaptureStderr(loadDigimon);
    bool mentioned = false;
    std::vector<std::string> lines;
    std::istringstream in(log);
    for (std::string line; std::getline(in, line);) {
        if (recordLoaderNoise(line)) continue;
        const bool mine = line.find(file_) != std::string::npos || line.find("\"" + key_ + "\"") != std::string::npos || (!changesOriginal_ && line.find(key_) != std::string::npos);
        if (mine) lines.push_back(line);
        mentioned = mentioned || mine;
    }
    if (changesOriginal_) {
        // an original's change has no id of its own: it is loaded when the loader read the file and rejected nothing in it
        bool rejected = false;
        for (const std::string &l : lines) rejected = rejected || l.find("rejected") != std::string::npos;
        loaded_ = !rejected && (partner_ || discChecked_);
    } else {
        loaded_ = digimonExtNewId(key_.c_str()) >= 0;
    }
    for (size_t f = 0; f < fields_.size(); f++) loader_[f] = result(static_cast<int>(f));
    problems_ = lines;
    digimonExtReset();
    techExtReset();
    itemExtReset();
    if (!loaded_ && problems_.empty()) problems_.push_back(discChecked_ ? tr("The game did not load this record: the mod is turned off or is not a content mod (kind \"content\" in its mod.json).") : discNote());
    else if (!discChecked_ && !partner_ && lines.empty()) problems_.push_back(discNote());
}

// ---- where it appears ----

namespace {

struct StageUse {
    std::string source, stage;
    std::vector<std::string> encounters; // "12" or "mod:name"
};

// Every stage file (the game's exported ones and the mods') with the encounters its battle slots name.
const std::vector<StageUse> &stageUses(bool rescan) {
    static std::vector<StageUse> uses;
    static bool done = false;
    if (done && !rescan) return uses;
    done = true;
    uses.clear();
    const auto scan = [&](const fs::path &file, const std::string &source, const std::string &stage) {
        const std::string text = recordReadFile(file.string());
        ExtJson j = ExtJson();
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return;
        StageUse u;
        u.source = source;
        u.stage = stage;
        const ExtJson *areas = walk(&j, {"battles", "areas"});
        for (int a = 0; areas != nullptr && areas->t == 4 && a < areas->n; a++) {
            const ExtJson *slots = extJsonGet(&areas->v[a], "slots");
            for (int s = 0; slots != nullptr && slots->t == 4 && s < slots->n; s++) {
                const ExtJson *e = extJsonGet(&slots->v[s], "encounter");
                if (e == nullptr) continue;
                const std::string v = e->t == 1 && e->str != nullptr ? e->str : std::to_string(static_cast<long>(e->num));
                if (v != "0" && std::find(u.encounters.begin(), u.encounters.end(), v) == u.encounters.end()) u.encounters.push_back(v);
            }
        }
        extJsonFree(&j);
        if (!u.encounters.empty()) uses.push_back(u);
    };
    std::error_code ec;
    for (fs::directory_iterator d(fs::path(recordDataDir()) / "stages", ec), end; !ec && d != end; d.increment(ec))
        if (d->is_directory(ec)) scan(d->path() / "stage.json", "", d->path().filename().string());
    for (int m = 0; m < modsReportCount(); m++) {
        const fs::path dir = fs::path(modsReportAt(m)->dir) / "stages";
        for (fs::directory_iterator d(dir, ec), end; !ec && d != end; d.increment(ec))
            if (d->is_directory(ec)) scan(d->path() / "stage.json", modsReportAt(m)->name, d->path().filename().string());
    }
    return uses;
}

} // namespace

std::vector<RecordDoc::Appearance> RecordDoc::appearances() const {
    std::vector<Appearance> out;
    if (partner_) return out; // a partner form is not placed in an encounter
    const std::string full = changesOriginal_ || mod_.empty() ? "dw3:digimon/" + std::to_string(baseId_) : key_;
    const bool original = mod_.empty() || changesOriginal_;
    std::vector<std::pair<std::string, std::pair<std::string, std::string>>> hits; // source, encounter key, slot
    const auto matches = [&](const ExtJson *v) {
        if (v == nullptr) return false;
        if (v->t == 0) return original && static_cast<int>(v->num) == baseId_;
        return v->t == 1 && v->str != nullptr && (full == v->str || (original && recordOriginalNamed(ContentType::Digimon, v->str) == baseId_));
    };
    // an encounter names rows of field_enemies (shared enemy rows), and those rows name the fighter: find this fighter's rows first
    std::set<std::string> rowKeys;
    const auto readEnemies = [&](const fs::path &file) {
        const std::string text = recordReadFile(file.string());
        ExtJson j = ExtJson();
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return;
        const ExtJson *rows = extJsonGet(&j, "rows");
        for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++)
            if (matches(extJsonGet(&rows->v[i], "fighter"))) rowKeys.insert(rows->keys[i]);
        extJsonFree(&j);
    };
    readEnemies(fs::path(recordDataDir()) / "tables" / "field_enemies.json");
    for (int m = 0; m < modsReportCount(); m++) readEnemies(fs::path(modsReportAt(m)->dir) / "tables" / "field_enemies.json");
    const auto inRows = [&](const ExtJson *v) {
        if (v == nullptr) return false;
        return rowKeys.count(v->t == 1 && v->str != nullptr ? v->str : std::to_string(static_cast<long>(v->num))) != 0;
    };
    const auto readTable = [&](const std::string &source, const fs::path &file) {
        const std::string text = recordReadFile(file.string());
        ExtJson j = ExtJson();
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return;
        const ExtJson *rows = extJsonGet(&j, "rows");
        for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) {
            const ExtJson &row = rows->v[i];
            for (int s = 1; s <= 3; s++)
                if (inRows(extJsonGet(&row, ("enemy" + std::to_string(s)).c_str()))) hits.push_back({source, {rows->keys[i], trf("slot %d", s)}});
            const ExtJson *en = extJsonGet(&row, "enemies");
            for (int s = 0; en != nullptr && en->t == 4 && s < en->n; s++)
                if (matches(extJsonGet(&en->v[s], "enemy"))) hits.push_back({source, {rows->keys[i], trf("slot %d", s + 1)}});
        }
        extJsonFree(&j);
    };
    readTable("", fs::path(recordDataDir()) / "tables" / "field_encounters.json");
    for (int m = 0; m < modsReportCount(); m++) {
        const fs::path dir = modsReportAt(m)->dir;
        readTable(modsReportAt(m)->name, dir / "tables" / "field_encounters.json");
        // content/encounters.json: placements of the mod's enemies in the game's encounters {"34": {"1": {"enemy": ...}}}
        const std::string text = recordReadFile((dir / "content" / "encounters.json").string());
        ExtJson j = ExtJson();
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) continue;
        const ExtJson *enc = extJsonGet(&j, "encounters");
        for (int i = 0; enc != nullptr && enc->t == 2 && i < enc->n; i++)
            for (int s = 0; enc->v[i].t == 2 && s < enc->v[i].n; s++)
                if (matches(extJsonGet(&enc->v[i].v[s], "enemy"))) hits.push_back({modsReportAt(m)->name, {enc->keys[i], trf("slot %s", enc->v[i].keys[s])}});
        extJsonFree(&j);
    }
    const std::vector<StageUse> &uses = stageUses(false);
    for (const auto &h : hits) {
        Appearance a;
        a.source = h.first;
        a.encounter = h.second.first;
        a.slot = h.second.second;
        for (const StageUse &u : uses)
            for (const std::string &e : u.encounters)
                if (e == h.second.first) a.stages += (a.stages.empty() ? "" : ", ") + (u.source.empty() ? u.stage : u.source + ":" + u.stage);
        out.push_back(a);
    }
    return out;
}
