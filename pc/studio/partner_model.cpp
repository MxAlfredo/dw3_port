// The partner and team form's model (World Editor W4); see partner_model.h.
#include "partner_model.h"
#include "table_model.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <sstream>

#include "i18n.h"
#include "mechanics.h"
#include "new_digimon.h"
#include "original_copy.h"
#include "pickers.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
#include "../shim/digimon_ext.h"
#include "../shim/item_ext.h"
#include "../shim/lab_chart.h"
#include "../shim/mods.h"
#include "../shim/partner_ext.h"
#include "../shim/tech_ext.h"
int pcPartnerFind(const char *name);
int pcStarterPartyFind(const char *name);
}

namespace fs = std::filesystem;

namespace {

const char *const kStats[7] = {"strength", "defense", "spirit", "wisdom", "speed", "charisma", "level"};

std::string strOf(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

bool parseFile(const std::string &path, ExtJson &j) {
    const std::string text = recordReadFile(path);
    j = ExtJson();
    return !text.empty() && extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) == 0;
}

bool allDigits(const std::string &s) {
    if (s.empty() || s.size() > 9) return false;
    for (char c : s)
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

std::string lowerOf(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool matches(const std::string &hay, const std::string &query) {
    const std::string h = lowerOf(hay);
    std::istringstream in(lowerOf(query));
    for (std::string w; in >> w;)
        if (h.find(w) == std::string::npos) return false;
    return true;
}

// a stat of an evolution as the form shows it: a name, or the number when it is a resistance (8..14)
std::string statWord(const ExtJson *v) {
    if (v == nullptr) return "";
    if (v->t == 1 && v->str != nullptr) return v->str;
    if (v->t == 0) {
        const int n = static_cast<int>(v->num);
        if (n >= 1 && n <= 7) return kStats[n - 1];
        return std::to_string(n);
    }
    return "";
}

// a string, or the number of an original item as "dw3:item/<n>"
std::string itemRefOf(const ExtJson *v) {
    if (v->t == 1 && v->str != nullptr) return v->str;
    return "dw3:item/" + std::to_string(static_cast<int>(v->num));
}

bool itemKnown(const ContentIndex *ix, const std::string &ref) {
    if (ix == nullptr) return true;
    std::string key = ref, source;
    if (allDigits(ref)) key = "dw3:item/" + ref;
    else if (ref.rfind("dw3:", 0) != 0) source = ref.substr(0, ref.find(':'));
    return contentAt(*ix, ContentType::Item, source, key) != nullptr;
}

struct OriginalPartner {
    int id = 0;
    std::string folder, title, firstForm;
};

const std::vector<OriginalPartner> &originals() {
    static std::vector<OriginalPartner> list;
    static std::string forDir;
    const std::string dir = recordDataDir();
    if (forDir == dir && !list.empty()) return list;
    forDir = dir;
    list.clear();
    std::error_code ec;
    for (fs::directory_iterator d(fs::path(dir) / "partners", ec), end; !ec && d != end; d.increment(ec)) {
        if (!d->is_directory(ec)) continue;
        ExtJson j;
        if (!parseFile((d->path() / "partner.json").string(), j)) continue;
        OriginalPartner o;
        const std::string id = strOf(extJsonGet(&j, "disc"), "id");
        o.id = id.rfind("dw3:partner/", 0) == 0 ? std::atoi(id.c_str() + 12) : -1;
        o.folder = d->path().filename().string();
        o.title = strOf(&j, "title");
        o.firstForm = strOf(&j, "firstForm");
        extJsonFree(&j);
        if (o.id >= 0) list.push_back(o);
    }
    std::sort(list.begin(), list.end(), [](const OriginalPartner &a, const OriginalPartner &b) { return a.id < b.id; });
    return list;
}

const OriginalPartner *originalByFolder(const std::string &folder) {
    for (const OriginalPartner &o : originals())
        if (o.folder == folder) return &o;
    return nullptr;
}

// ---- the game's loaders, with the lines they log ----

int originalKeyHook(const char *key) {
    std::error_code ec;
    return key != nullptr && fs::is_directory(fs::path(recordDataDir()) / "partners" / key, ec) ? 1 : 0;
}

void loadAll() {
    static const PartnerExtHooks hooks = {digimonExtRowRef, itemExtByName, nullptr, nullptr, nullptr, nullptr, originalKeyHook};
    itemExtLoad();
    techExtLoad();
    digimonExtLoad();
    partnerExtSetHooks(&hooks);
    partnerExtLoad();
}

void resetAll() {
    partnerExtReset();
    digimonExtReset();
    techExtReset();
    itemExtReset();
}

std::vector<std::string> linesAbout(const std::string &log, const std::vector<std::string> &needles) {
    std::vector<std::string> out;
    std::istringstream in(log);
    for (std::string line; std::getline(in, line);)
        for (const std::string &n : needles)
            if (!n.empty() && line.find(n) != std::string::npos) {
                out.push_back(line);
                break;
            }
    return out;
}

void putStringList(ExtJsonBuf *b, const std::vector<std::string> &list) {
    extJsonBufPut(b, "[");
    for (size_t i = 0; i < list.size(); i++) {
        if (i > 0) extJsonBufPut(b, ", ");
        extJsonPutString(b, list[i].c_str());
    }
    extJsonBufPut(b, "]");
}

// "title": {"eng": ..., "es-419": ...} with the languages that have text
void putTexts(ExtJsonBuf *b, int depth, bool &first, const char *key, const std::string *texts) {
    bool any = false;
    for (int l = 0; l < kRecordLangs; l++) any = any || !texts[l].empty();
    if (!any) return;
    extJsonPutKey(b, depth, first, key);
    first = false;
    extJsonBufPut(b, "{");
    bool f2 = true;
    for (int l = 0; l < kRecordLangs; l++) {
        if (texts[l].empty()) continue;
        extJsonPutKey(b, depth + 1, f2, recordLangCode(l));
        f2 = false;
        extJsonPutString(b, texts[l].c_str());
    }
    extJsonPutClose(b, depth, 1, '}');
}

bool keyOk(const std::string &k, std::string &why) {
    if (!extValidKey(k.c_str())) {
        why = tr("the key must be 1 to 48 characters: lower case letters, digits, - and _");
        return false;
    }
    return true;
}

bool isPartnerForm(const ContentIndex *ix, const std::string &ref) {
    if (ix == nullptr) return true;
    for (const PartnerChoice &c : partnerFormChoices(*ix, ""))
        if (c.ref == ref) return true;
    return false;
}

} // namespace

// ---- pickers ----

std::vector<PartnerChoice> partnerOriginalChoices() {
    std::vector<PartnerChoice> out;
    for (const OriginalPartner &o : originals()) out.push_back({"dw3:partner/" + std::to_string(o.id), o.title, o.firstForm});
    return out;
}

std::vector<PartnerChoice> partnerFormChoices(const ContentIndex &ix, const std::string &query) {
    std::vector<PartnerChoice> out;
    for (int i : contentGroup(ix, "", ContentType::Digimon)) {
        const ContentEntry &e = ix.entries[static_cast<size_t>(i)];
        const int id = recordOriginalNamed(ContentType::Digimon, e.key);
        if (id <= 0 || recordDigimonKind(id) != 1 || !recordDigimonBase(id)) continue;
        if (!matches(e.title + " " + e.key + " " + std::to_string(id), query)) continue;
        out.push_back({e.key, e.title, tr("original partner form")});
    }
    for (const ContentEntry &e : ix.entries) {
        if (e.type != ContentType::Digimon || e.source.empty() || e.origin != ContentOrigin::Own || e.file.empty()) continue;
        ExtJson j;
        if (!parseFile(e.file, j)) continue;
        const int baseId = recordOriginalNamed(ContentType::Digimon, strOf(&j, "base"));
        extJsonFree(&j);
        if (baseId <= 0 || recordDigimonKind(baseId) != 1) continue; // an enemy's layout is no partner form
        if (!matches(e.title + " " + e.key, query)) continue;
        out.push_back({e.key, e.title, trf("a form of %s", e.source.c_str())});
    }
    return out;
}

std::vector<PartnerLineForm> partnerOriginalLine(const std::string &baseRef) {
    std::vector<PartnerLineForm> line(3);
    int partner = -1;
    for (const OriginalPartner &o : originals()) {
        if ("dw3:partner/" + std::to_string(o.id) != baseRef) continue;
        partner = o.id;
    }
    if (partner < 0) return line;
    // the partners' own first forms are DIGIMON_DATA rows 0-7 (form numbers 1-8, test_profile.cpp kFormIds): the fighter behind that row, not the exporter's "firstForm" number
    if (mechFormFighter(partner + 1) != 0) line[0] = {"dw3:digimon/" + std::to_string(mechFormFighter(partner + 1)), mechFormName(partner + 1)};
    const MechEvolutions &evo = mechEvolutions();
    const auto asked = [](const MechEvoRow &r, int form) { return r.need1 == form || r.need2 == form; };
    const MechEvoRow *first = nullptr, *later = nullptr;
    for (const MechEvoRow &r : evo.rows) { // the table order is the game's order; the lowest level among the rows with no earlier form needed
        if (r.partner != partner || r.form <= 0 || r.need1 != 0 || r.need2 != 0 || mechFormFighter(r.form) == 0) continue;
        const bool better = first == nullptr || (r.stat == kEvoStatLevel && (first->stat != kEvoStatLevel || r.value < first->value));
        if (better) first = &r;
    }
    if (first != nullptr)
        for (const MechEvoRow &r : evo.rows) {
            if (r.partner != partner || r.form <= 0 || (r.need1 == 0 && r.need2 == 0) || mechFormFighter(r.form) == 0) continue;
            const auto alone = [&](const MechEvoRow &x) { return asked(x, first->form) && (x.need1 == 0 || x.need2 == 0); }; // asks only the second form: the straight line
            if (asked(r, first->form) && (later == nullptr || (!alone(*later) && alone(r)))) later = &r;
        }
    const auto put = [&](size_t i, const MechEvoRow *r) {
        if (r == nullptr) return;
        const int id = mechFormFighter(r->form);
        line[i] = {"dw3:digimon/" + std::to_string(id), mechFormName(r->form)};
    };
    put(1, first);
    put(2, later);
    return line;
}

std::vector<PartnerChoice> partnerMemberChoices(const ContentIndex &ix) {
    std::vector<PartnerChoice> out = partnerOriginalChoices();
    for (const ContentEntry &e : ix.entries)
        if (e.type == ContentType::Partner && e.origin == ContentOrigin::Own && !e.source.empty() && e.file.size() >= 12 && e.file.compare(e.file.size() - 12, 12, "partner.json") == 0)
            out.push_back({e.key, e.title, trf("a partner of %s", e.source.c_str())});
    return out;
}

std::string partnerStatWord(const std::string &stat) {
    const int n = partnerStatNumber(stat);
    if (n == kEvoStatLevel) return tr("Level");
    if (evoStatIsAttribute(n)) return evoAttributeName(n);
    return stat.empty() ? std::string(tr("none")) : trf("stat %s", stat.c_str());
}

int partnerStatNumber(const std::string &stat) {
    for (int i = 0; i < 7; i++)
        if (stat == kStats[i]) return i + 1;
    return !stat.empty() && stat.size() <= 2 && std::all_of(stat.begin(), stat.end(), [](unsigned char c) { return std::isdigit(c) != 0; }) ? std::atoi(stat.c_str()) : 0;
}

std::string partnerStatName(int stat) {
    if (stat >= 1 && stat <= 7) return kStats[stat - 1];
    return stat > 7 ? std::to_string(stat) : std::string();
}

bool evoStatIsAttribute(int stat) { return (stat >= 1 && stat <= 6) || (stat >= 8 && stat <= 14); }

std::string evoAttributeName(int stat) { return evoStatIsAttribute(stat) ? mechStatByNumber(stat) : std::string(); }

std::string evoRequirementShort(int stat, int value) {
    if (stat == kEvoStatLevel) return trf("Lv. %d", value);
    return evoStatIsAttribute(stat) ? evoAttributeName(stat) + " " + std::to_string(value) : std::string();
}

std::string evoNeedShort(const std::string &name, int level) { return trf("%s DV Lv. %d", name.c_str(), level); }

std::string evoSentence(const std::string &partner, int stat, int value, const std::vector<EvoNeedWord> &needs) {
    std::vector<std::string> parts;
    if (stat == kEvoStatLevel) parts.push_back(trf("Raise %s to Lv. %d", partner.c_str(), value));
    else if (evoStatIsAttribute(stat)) parts.push_back(trf("Raise the %s attribute of %s to %d", evoAttributeName(stat).c_str(), partner.c_str(), value));
    std::vector<EvoNeedWord> forms;
    for (const EvoNeedWord &n : needs)
        if (!n.name.empty()) forms.push_back(n);
    if (forms.size() == 2 && forms[0].level == forms[1].level) {
        parts.push_back(trf("Raise both %s and %s to DV Lv. %d", forms[0].name.c_str(), forms[1].name.c_str(), forms[0].level));
    } else {
        for (const EvoNeedWord &n : forms) parts.push_back(trf("Raise %s to DV Lv. %d", n.name.c_str(), n.level));
    }
    if (parts.empty()) return tr("No requirement: it is learned after the first report");
    std::string out;
    for (const std::string &p : parts) out += (out.empty() ? "" : "; ") + p;
    return out;
}

std::string evoTierWord(int stat, int value, bool hasNeeds) {
    if (stat != kEvoStatLevel || hasNeeds) return "";
    return value == 5 ? tr("Champion") : value == 20 ? tr("Ultimate") : value == 40 ? tr("Mega") : "";
}

int evoKindOfStat(int stat) { return stat == kEvoStatLevel ? kEvoBaseLevel : evoStatIsAttribute(stat) ? kEvoAttribute : kEvoNothing; }

int evoStatForKind(int kind, int currentStat) {
    if (kind == kEvoBaseLevel) return kEvoStatLevel;
    if (kind == kEvoAttribute) return evoStatIsAttribute(currentStat) ? currentStat : 1;
    return 0;
}

const char *evoHelpText() {
    return tr("Lv. is the level of the base Digimon, the partner itself; DV Lv. is the level of one of its forms (its digivolution level). A row's form is learned when everything its sentence asks holds; an attribute is a stat or a resistance.");
}

std::string partnerFolderOfId(int id) {
    for (const OriginalPartner &o : originals())
        if (o.id == id) return o.folder;
    return "";
}

std::string partnerFormTitle(const ContentIndex &ix, const std::string &ref) {
    if (ref.empty()) return tr("none");
    const std::string source = ref.rfind("dw3:", 0) == 0 ? "" : ref.substr(0, ref.find(':'));
    if (source.empty() && recordDigimonKind(recordOriginalNamed(ContentType::Digimon, ref)) != 1) {
        // the export's ids of enemies and of partner forms share one space: "dw3:digimon/4" is Betamon the enemy there, and Veemon's first form here. The partner it
        // starts is the evidence; anything else is shown as the reference.
        for (const OriginalPartner &o : originals())
            if (o.firstForm == ref) return o.title;
        return ref;
    }
    const ContentEntry *e = contentAt(ix, ContentType::Digimon, source, ref);
    return e != nullptr ? e->title : ref;
}

std::string partnerChoiceTitle(const ContentIndex &ix, const std::string &ref) {
    if (ref.empty()) return tr("none");
    if (ref.rfind("dw3:partner/", 0) == 0) {
        for (const PartnerChoice &c : partnerOriginalChoices())
            if (c.ref == ref) return c.title;
        return ref;
    }
    const ContentEntry *e = contentAt(ix, ContentType::Partner, ref.substr(0, ref.find(':')), ref);
    return e != nullptr ? e->title : ref;
}

// ---- the document ----

std::string PartnerDoc::title() const {
    const std::string &t = text_[0][0];
    return t.empty() ? short_ : t;
}

void PartnerDoc::close() {
    evoTable_.reset();
    evoMod_.clear();
    open_ = false;
    checked_ = loaded_ = false;
    problems_.clear();
}

bool PartnerDoc::open(const std::string &mod, const std::string &key, bool team, const ContentIndex *ix, std::string &why) {
    *this = PartnerDoc();
    names_ = ix;
    mod_ = mod;
    team_ = team;
    short_ = key.find(':') != std::string::npos ? key.substr(key.find(':') + 1) : key;
    key_ = mod.empty() ? key : mod + ":" + short_; // the loaders know a mod's partner as "<mod>:<name>": a short key is the same partner
    if (mod.empty()) { // an original partner: the exporter's file
        const OriginalPartner *o = originalByFolder(key);
        if (o == nullptr) {
            why = trf("\"%s\" is not an original partner", key.c_str());
            return false;
        }
        original_ = true;
        originalId_ = o->id;
        file_ = (fs::path(recordDataDir()) / "partners" / key / "partner.json").string();
        base_ = "dw3:partner/" + std::to_string(o->id);
        firstForm_ = o->firstForm;
        text_[0][0] = o->title;
        note_ = tr("An original partner: the exporter's description of it. Its evolution list is the game's table: pick the mod that keeps your changes to edit it.");
        open_ = true;
        snapshot_ = entryText();
        std::string ignored;
        if (!team) openEvoTable("", ignored); // the original list, to read
        return true;
    }
    const std::string dir = recordModDir(mod);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    file_ = team ? (fs::path(dir) / "content" / "teams.json").string() : (fs::path(dir) / "partners" / short_ / "partner.json").string();
    ExtJson j;
    if (!parseFile(file_, j)) {
        why = trf("%s is missing or is not valid JSON", file_.c_str());
        return false;
    }
    const ExtJson *obj = &j;
    if (team) {
        obj = extJsonGet(extJsonGet(&j, "new"), short_.c_str());
        if (obj == nullptr || obj->t != 2) {
            extJsonFree(&j);
            why = trf("%s has no team \"%s\"", file_.c_str(), short_.c_str());
            return false;
        }
    }
    const auto readTexts = [&](const char *k, int kind) {
        const ExtJson *t = extJsonGet(obj, k);
        if (t == nullptr) return;
        if (t->t == 1 && t->str != nullptr) {
            text_[kind][0] = t->str;
            return;
        }
        for (int l = 0; l < kRecordLangs; l++) text_[kind][l] = strOf(t, recordLangCode(l));
    };
    const auto refOf = [](const ExtJson *v) { return v->t == 1 && v->str != nullptr ? std::string(v->str) : std::string("dw3:partner/") + std::to_string(static_cast<int>(v->num)); };
    for (int i = 0; i < obj->n; i++) {
        const std::string k = obj->keys[i];
        const ExtJson *v = &obj->v[i];
        const bool mine = team ? (k == "name" || k == "description" || k == "partners" || k == "base")
                               : (k == "format" || k == "name" || k == "base" || k == "firstForm" || k == "title" || k == "description" || k == "equip" || k == "equipSet" || k == "evolution");
        if (!mine) {
            ExtJsonBuf b;
            std::memset(&b, 0, sizeof b);
            extJsonPutValue(&b, v, team ? 3 : 1);
            extra_.push_back({k, b.data != nullptr ? b.data : ""});
            extJsonBufFree(&b);
            continue;
        }
        if (k == "base") {
            (team ? teamBase_ : base_) = refOf(v);
        } else if (k == "firstForm") {
            firstForm_ = strOf(obj, "firstForm");
        } else if (k == (team ? "name" : "title")) {
            readTexts(k.c_str(), 0);
        } else if (k == "description") {
            readTexts("description", 1);
        } else if (k == "partners") {
            for (int m = 0; m < 3 && v->t == 4 && m < v->n; m++) member_[m] = refOf(&v->v[m]);
        } else if (k == "equip") {
            const ExtJson *l = extJsonGet(v, "like"), *a = extJsonGet(v, "allow"), *d = extJsonGet(v, "deny");
            if (l != nullptr) like_ = refOf(l);
            for (int m = 0; a != nullptr && a->t == 4 && m < a->n; m++) allow_.push_back(itemRefOf(&a->v[m]));
            for (int m = 0; d != nullptr && d->t == 4 && m < d->n; m++) deny_.push_back(itemRefOf(&d->v[m]));
        } else if (k == "equipSet") {
            const ExtJson *items = extJsonGet(v, "items"), *bon = extJsonGet(v, "bonuses");
            if (items != nullptr && items->t == 4 && items->n == 4 && bon != nullptr && bon->t == 4 && bon->n == 6) {
                hasSet_ = true;
                for (int m = 0; m < 4; m++) setItem_[m] = itemRefOf(&items->v[m]);
                for (int m = 0; m < 6; m++) setBonus_[m] = static_cast<int>(bon->v[m].num);
            }
        } else if (k == "evolution") {
            for (int m = 0; m < (v->t == 4 ? v->n : 1); m++) {
                const ExtJson *o = v->t == 4 ? &v->v[m] : v;
                Evo e;
                e.digimon = strOf(o, "digimon");
                e.stat = statWord(extJsonGet(o, "stat"));
                const ExtJson *val = extJsonGet(o, "value");
                e.value = val != nullptr && val->t == 0 ? static_cast<int>(val->num) : 1;
                const ExtJson *nd = extJsonGet(o, "needs");
                for (int q = 0; nd != nullptr && q < (nd->t == 4 ? nd->n : 1); q++) {
                    const ExtJson *n = nd->t == 4 ? &nd->v[q] : nd;
                    const ExtJson *lv = extJsonGet(n, "level");
                    e.needs.push_back({strOf(n, "digimon"), lv != nullptr && lv->t == 0 ? static_cast<int>(lv->num) : 1});
                }
                evo_.push_back(e);
            }
        }
    }
    extJsonFree(&j);
    open_ = true;
    snapshot_ = entryText();
    verify(); // the loaders' view of the file as it is: a hand-made mistake shows on open
    return true;
}

bool PartnerDoc::changed() const { return open_ && ((editable() && entryText() != snapshot_) || evoTableChanged()); }

// ---- setters ----

bool PartnerDoc::setBase(const std::string &ref, std::string &why) {
    for (const PartnerChoice &c : partnerOriginalChoices())
        if (c.ref == ref) {
            base_ = ref;
            return true;
        }
    why = tr("the base must be one of the eight original partners (its art and equipment stand in until the partner has its own)");
    return false;
}

bool PartnerDoc::setFirstForm(const std::string &ref, std::string &why) {
    if (isPartnerForm(names_, ref)) {
        firstForm_ = ref;
        return true;
    }
    why = tr("not a partner form: pick an original partner form or a new partner form of a mod (digimon/<key>/ based on a partner form)");
    return false;
}

bool PartnerDoc::setEquipLike(const std::string &ref, std::string &why) {
    if (ref.empty()) {
        like_.clear();
        return true;
    }
    for (const PartnerChoice &c : partnerOriginalChoices())
        if (c.ref == ref) {
            like_ = ref;
            return true;
        }
    why = tr("\"like\" must be one of the eight original partners");
    return false;
}

bool PartnerDoc::addEquip(bool allowList, const std::string &item, std::string &why) {
    if (!itemKnown(names_, item)) {
        why = tr("not an item the game or an active mod defines");
        return false;
    }
    std::vector<std::string> &list = allowList ? allow_ : deny_;
    if (std::find(list.begin(), list.end(), item) == list.end()) list.push_back(item);
    return true;
}

void PartnerDoc::removeEquip(bool allowList, int i) {
    std::vector<std::string> &list = allowList ? allow_ : deny_;
    if (i >= 0 && i < static_cast<int>(list.size())) list.erase(list.begin() + i);
}

void PartnerDoc::setHasSet(bool on) {
    hasSet_ = on;
    if (on && setItem_[0].empty())
        for (int i = 0; i < 4; i++) setItem_[i] = "dw3:item/" + std::to_string(i + 1);
}

bool PartnerDoc::setSetItem(int i, const std::string &ref, std::string &why) {
    if (i < 0 || i > 3) return false;
    if (!itemKnown(names_, ref)) {
        why = tr("not an item the game or an active mod defines");
        return false;
    }
    setItem_[i] = ref;
    return true;
}

namespace {
// A whole number checked by the shim's table: the number, or false with the loader's reason.
bool checkedNumber(const char *field, const std::string &text, double &out, std::string &why) {
    char *end = nullptr;
    out = std::strtod(text.c_str(), &end);
    if (text.empty() || end == nullptr || *end != 0) {
        why = tr("a whole number");
        return false;
    }
    char reason[160];
    if (!partnerExtFieldCheck(field, out, reason, sizeof reason)) {
        why = reason;
        return false;
    }
    return true;
}
} // namespace

bool PartnerDoc::setSetBonus(int i, const std::string &text, std::string &why) {
    double v = 0;
    if (i < 0 || i > 5 || !checkedNumber("equipSet.bonus", text, v, why)) return false;
    setBonus_[i] = static_cast<int>(v);
    return true;
}

bool PartnerDoc::addEvolution(const std::string &form, std::string &why) {
    if (!isPartnerForm(names_, form)) {
        why = tr("not a partner form");
        return false;
    }
    Evo e;
    e.digimon = form;
    e.stat = "level";
    e.value = 10;
    evo_.push_back(e);
    return true;
}

void PartnerDoc::removeEvolution(int i) {
    if (i >= 0 && i < static_cast<int>(evo_.size())) evo_.erase(evo_.begin() + i);
}

bool PartnerDoc::setEvoForm(int i, const std::string &ref, std::string &why) {
    if (i < 0 || i >= static_cast<int>(evo_.size())) return false;
    if (!isPartnerForm(names_, ref)) {
        why = tr("not a partner form");
        return false;
    }
    evo_[static_cast<size_t>(i)].digimon = ref;
    return true;
}

bool PartnerDoc::setEvoValue(int i, const std::string &text, std::string &why) {
    double v = 0;
    if (i < 0 || i >= static_cast<int>(evo_.size()) || !checkedNumber("evolution.value", text, v, why)) return false;
    evo_[static_cast<size_t>(i)].value = static_cast<int>(v);
    return true;
}

bool PartnerDoc::setEvoStat(int i, const std::string &stat, std::string &why) {
    if (i < 0 || i >= static_cast<int>(evo_.size())) return false;
    bool ok = false;
    for (const char *s : kStats) ok = ok || stat == s;
    if (!ok && allDigits(stat)) ok = partnerExtFieldCheck("evolution.stat", std::atof(stat.c_str()), nullptr, 0) != 0;
    if (!ok) {
        why = tr("a stat name (strength, defense, spirit, wisdom, speed, charisma or level) or a number 1..14");
        return false;
    }
    evo_[static_cast<size_t>(i)].stat = stat;
    return true;
}

bool PartnerDoc::addNeed(int i, const std::string &form, int level, std::string &why) {
    if (i < 0 || i >= static_cast<int>(evo_.size())) return false;
    Evo &e = evo_[static_cast<size_t>(i)];
    if (e.needs.size() >= 2) {
        why = tr("a link needs at most 2 forms");
        return false;
    }
    double v = 0;
    if (!checkedNumber("evolution.needs.level", std::to_string(level), v, why)) return false;
    if (!isPartnerForm(names_, form)) {
        why = tr("not a partner form");
        return false;
    }
    e.needs.push_back({form, level});
    return true;
}

bool PartnerDoc::setNeedLevel(int i, int n, const std::string &text, std::string &why) {
    double v = 0;
    if (i < 0 || i >= static_cast<int>(evo_.size()) || n < 0 || n >= static_cast<int>(evo_[static_cast<size_t>(i)].needs.size()) || !checkedNumber("evolution.needs.level", text, v, why)) return false;
    evo_[static_cast<size_t>(i)].needs[static_cast<size_t>(n)].level = static_cast<int>(v);
    return true;
}

bool PartnerDoc::setNeedForm(int i, int n, const std::string &ref, std::string &why) {
    if (i < 0 || i >= static_cast<int>(evo_.size()) || n < 0 || n >= static_cast<int>(evo_[static_cast<size_t>(i)].needs.size())) return false;
    if (!isPartnerForm(names_, ref)) {
        why = tr("not a partner form");
        return false;
    }
    evo_[static_cast<size_t>(i)].needs[static_cast<size_t>(n)].digimon = ref;
    return true;
}

void PartnerDoc::removeNeed(int i, int n) {
    if (i < 0 || i >= static_cast<int>(evo_.size())) return;
    std::vector<Need> &v = evo_[static_cast<size_t>(i)].needs;
    if (n >= 0 && n < static_cast<int>(v.size())) v.erase(v.begin() + n);
}

bool PartnerDoc::setMember(int i, const std::string &ref, std::string &why) {
    if (i < 0 || i > 2) return false;
    bool known = names_ == nullptr;
    if (names_ != nullptr)
        for (const PartnerChoice &c : partnerMemberChoices(*names_)) known = known || c.ref == ref;
    if (!known) {
        why = tr("not a partner: pick an original partner or a partner of a mod");
        return false;
    }
    for (int k = 0; k < 3; k++)
        if (k != i && member_[k] == ref) {
            why = tr("a partner twice: a team holds three different partners");
            return false;
        }
    member_[i] = ref;
    return true;
}

// ---- the tree ----

std::vector<PartnerDoc::LabRecipe> PartnerDoc::labChart(int &dropped) const {
    // The game's chart works on Digimon ids: an original form is its id ("dw3:digimon/386"), a form a mod adds takes a stand-in id here (the game gives it its own when it loads)
    std::vector<std::string> refs;
    std::vector<LabChartForm> forms;
    LabChartRecipe out[LAB_CHART_RECIPES];
    std::vector<LabRecipe> rows(LAB_CHART_RECIPES);
    dropped = 0;
    if (team_) return {};
    const auto idOf = [&](const std::string &ref) {
        if (ref.rfind("dw3:digimon/", 0) == 0) return std::atoi(ref.c_str() + 12);
        for (size_t i = 0; i < refs.size(); i++)
            if (refs[i] == ref) return 20000 + static_cast<int>(i);
        refs.push_back(ref);
        return 20000 + static_cast<int>(refs.size()) - 1;
    };
    const auto refOf = [&](int id) { return id >= 20000 ? refs[static_cast<size_t>(id - 20000)] : "dw3:digimon/" + std::to_string(id); };
    int base = 3;
    if (base_.rfind("dw3:partner/", 0) == 0) base = std::atoi(base_.c_str() + 12);
    if (base < 0 || base > 7) base = 3;
    if (original_) {
        std::memcpy(out, labChartOriginal(originalId_ >= 0 && originalId_ < 8 ? originalId_ : base), sizeof(out));
    } else {
        for (const Evo &e : evo_) {
            if (e.digimon.empty()) continue;
            LabChartForm f;
            f.id = idOf(e.digimon);
            f.source = 0;
            forms.push_back(f);
        }
        size_t k = 0;
        for (const Evo &e : evo_) {
            if (e.digimon.empty()) continue;
            for (const Need &n : e.needs) {
                bool inList = false;
                for (const Evo &o : evo_) inList = inList || o.digimon == n.digimon;
                if (inList && forms[k].source == 0) forms[k].source = idOf(n.digimon); // the first requirement that is a form of the list, as the game does
            }
            k++;
        }
        dropped = labChartBuild(base, 0, forms.data(), static_cast<int>(forms.size()), out);
    }
    for (int r = 0; r < LAB_CHART_RECIPES; r++) {
        rows[static_cast<size_t>(r)].needed = out[r].needed;
        for (int c = 0; c < LAB_CHART_IDS; c++)
            if (out[r].ids[c] != 0) rows[static_cast<size_t>(r)].forms[c] = refOf(out[r].ids[c]);
    }
    return rows;
}

std::vector<PartnerDoc::TreeNode> PartnerDoc::treeNodes() const {
    std::vector<TreeNode> nodes;
    if (team_ || original_ || firstForm_.empty()) return nodes;
    std::map<std::string, int> at;
    const auto add = [&](const std::string &form) {
        if (at.count(form) != 0) return;
        TreeNode n;
        n.form = form;
        n.title = names_ != nullptr ? partnerFormTitle(*names_, form) : form;
        n.own = form.rfind("dw3:", 0) != 0;
        at[form] = static_cast<int>(nodes.size());
        nodes.push_back(n);
    };
    add(firstForm_);
    for (const Evo &e : evo_) {
        for (const Need &n : e.needs) add(n.digimon);
        add(e.digimon);
    }
    // depth: the first form 0; a form is one deeper than the deepest form it needs (a link with no needs grows from the first form)
    for (size_t pass = 0; pass <= evo_.size(); pass++)
        for (const Evo &e : evo_) {
            if (e.digimon == firstForm_) continue;
            int d = e.needs.empty() ? 1 : 0;
            for (const Need &n : e.needs) d = std::max(d, nodes[static_cast<size_t>(at[n.digimon])].depth + 1);
            TreeNode &to = nodes[static_cast<size_t>(at[e.digimon])];
            if (d > to.depth && d <= static_cast<int>(evo_.size())) to.depth = d;
        }
    return nodes;
}

std::vector<PartnerDoc::TreeEdge> PartnerDoc::treeEdges() const {
    std::vector<TreeEdge> edges;
    const std::vector<TreeNode> nodes = treeNodes();
    const auto index = [&](const std::string &form) {
        for (size_t i = 0; i < nodes.size(); i++)
            if (nodes[i].form == form) return static_cast<int>(i);
        return -1;
    };
    for (const Evo &e : evo_) {
        const int to = index(e.digimon);
        if (to < 0) continue;
        const std::string req = evoRequirementShort(partnerStatNumber(e.stat), e.value);
        std::string needs;
        std::vector<int> from;
        if (e.needs.empty()) from.push_back(0);
        for (const Need &n : e.needs) {
            from.push_back(index(n.digimon));
            needs += (needs.empty() ? "" : ", ") + evoNeedShort(names_ != nullptr ? partnerFormTitle(*names_, n.digimon) : n.digimon, n.level);
        }
        for (int f : from)
            if (f >= 0) edges.push_back({f, to, req, needs});
    }
    return edges;
}

// ---- the original partners' evolution list (tables/evolutions.json) ----

namespace {
int evoField(const TableDoc &t, const char *name) {
    for (int f = 0; f < t.fields(); f++)
        if (t.field(f).name == name) return f;
    return -1;
}
} // namespace

bool PartnerDoc::openEvoTable(const std::string &mod, std::string &why) {
    if (!hasEvoTable() || originalId_ < 0) {
        why = tr("only an original partner has its evolution list in the game's tables");
        return false;
    }
    evoTable_.reset(); // one document at a time registers the table with the shim
    evoMod_.clear();
    auto t = std::make_shared<TableDoc>();
    if (!t->open(mod, "evolutions", names_, why)) return false;
    evoTable_ = t;
    evoMod_ = mod;
    return true;
}

bool PartnerDoc::evoTableChanged() const { return evoTable_ != nullptr && evoTable_->changed(); }
std::string PartnerDoc::evoTableFile() const { return evoTable_ != nullptr ? evoTable_->file() : ""; }

std::string PartnerDoc::evoTablePatch() const { return evoTable_ != nullptr ? evoTable_->patchText() : ""; }

PartnerDoc::Slot PartnerDoc::evoSlot(int i) const {
    Slot s;
    if (evoTable_ == nullptr || i < 0 || i >= kSlots) return s;
    const int r = evoTable_->rowOfKey(std::to_string(originalId_ * 100 + i));
    if (r < 0) return s;
    const auto get = [&](const char *n, int def) {
        const int f = evoField(*evoTable_, n);
        return f < 0 ? def : static_cast<int>(evoTable_->result(r, f));
    };
    s.form = get("digimon", 0);
    s.need1 = get("need1", 0);
    s.need1Level = get("need1Level", 1);
    s.need2 = get("need2", 0);
    s.need2Level = get("need2Level", 1);
    s.stat = get("stat", 0);
    s.value = get("value", 1);
    return s;
}

bool PartnerDoc::evoSlotEdited(int i) const {
    if (evoTable_ == nullptr || i < 0 || i >= kSlots) return false;
    const int r = evoTable_->rowOfKey(std::to_string(originalId_ * 100 + i));
    return r >= 0 && evoTable_->rowEdited(r);
}

bool PartnerDoc::setEvoSlot(int i, const Slot &s, std::string &why) {
    if (!evoTableEditable() || i < 0 || i >= kSlots) {
        why = tr("pick the mod that keeps your changes first");
        return false;
    }
    const int r = evoTable_->rowOfKey(std::to_string(originalId_ * 100 + i));
    if (r < 0) {
        why = tr("this partner has no such entry in the table");
        return false;
    }
    const struct {
        const char *name;
        int v;
    } cells[] = {{"digimon", s.form}, {"need1", s.need1}, {"need1Level", s.need1Level}, {"need2", s.need2}, {"need2Level", s.need2Level}, {"stat", s.stat}, {"value", s.value}};
    // validate every number first so a refused one changes nothing
    for (const auto &c : cells) {
        const int f = evoField(*evoTable_, c.name);
        if (f < 0) continue;
        const TableField &fd = evoTable_->field(f);
        if (c.v < fd.min || c.v > fd.max) {
            why = trf("%s: %d is outside %lld to %lld", fd.plain.c_str(), c.v, fd.min, fd.max);
            return false;
        }
    }
    for (const auto &c : cells) {
        const int f = evoField(*evoTable_, c.name);
        if (f >= 0 && !evoTable_->setCell(r, f, "=" + std::to_string(c.v), why)) return false;
    }
    return true;
}

bool PartnerDoc::swapEvoSlots(int i, int j, std::string &why) {
    if (i < 0 || j < 0 || i >= kSlots || j >= kSlots) return false;
    const Slot a = evoSlot(i), b = evoSlot(j);
    return setEvoSlot(i, b, why) && setEvoSlot(j, a, why);
}

void PartnerDoc::revertEvoSlot(int i) {
    if (!evoTableEditable() || i < 0 || i >= kSlots) return;
    const int r = evoTable_->rowOfKey(std::to_string(originalId_ * 100 + i));
    if (r >= 0) evoTable_->revertRow(r);
}

// ---- texts ----

void PartnerDoc::setText(int kind, int lang, const std::string &s) {
    if (kind >= 0 && kind < 2 && lang >= 0 && lang < kRecordLangs) text_[kind][lang] = s;
}

int PartnerDoc::widestOriginalNamePx() {
    int widest = -1;
    for (const OriginalPartner &o : originals()) widest = std::max(widest, recordTextWidthPx(o.title));
    return widest;
}

std::vector<std::string> PartnerDoc::textProblems() const {
    std::vector<std::string> out;
    if (!editable()) return out;
    if (text_[0][0].empty()) out.push_back(team_ ? tr("The English name is required: the game rejects the whole team without it.") : tr("The English name (title) is required: the game rejects the whole partner without it."));
    const int widest = widestOriginalNamePx();
    for (int l = 0; l < kRecordLangs && widest > 0; l++) {
        const int px = nameWidthPx(l);
        if (px > widest) out.push_back(trf("The %s name is %d px wide; the widest of the eight original names is %d px (no box width is proven for the starter screen).", recordLangCode(l), px, widest));
    }
    return out;
}

// ---- writing ----

std::string PartnerDoc::entryText() const {
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool first = true;
    const int depth = team_ ? 3 : 1;
    const auto key = [&](const char *k) {
        extJsonPutKey(&b, depth, first, k);
        first = false;
    };
    if (!team_) {
        key("format");
        extJsonPutString(&b, "partners-partner-v1");
        key("name");
        extJsonPutString(&b, short_.c_str());
        if (!base_.empty()) {
            key("base");
            extJsonPutString(&b, base_.c_str());
        }
        key("firstForm");
        extJsonPutString(&b, firstForm_.c_str());
        putTexts(&b, depth, first, "title", text_[0]);
        putTexts(&b, depth, first, "description", text_[1]);
        if (!like_.empty() || !allow_.empty() || !deny_.empty()) {
            key("equip");
            extJsonBufPut(&b, "{");
            bool f2 = true;
            if (!like_.empty()) {
                extJsonPutKey(&b, depth + 1, f2, "like");
                f2 = false;
                extJsonPutString(&b, like_.c_str());
            }
            if (!allow_.empty()) {
                extJsonPutKey(&b, depth + 1, f2, "allow");
                f2 = false;
                putStringList(&b, allow_);
            }
            if (!deny_.empty()) {
                extJsonPutKey(&b, depth + 1, f2, "deny");
                f2 = false;
                putStringList(&b, deny_);
            }
            extJsonPutClose(&b, depth, 1, '}');
        }
        if (hasSet_) {
            key("equipSet");
            extJsonBufPut(&b, "{");
            extJsonPutKey(&b, depth + 1, true, "items");
            putStringList(&b, std::vector<std::string>(setItem_, setItem_ + 4));
            extJsonPutKey(&b, depth + 1, false, "bonuses");
            extJsonBufPut(&b, "[");
            for (int i = 0; i < 6; i++) {
                if (i > 0) extJsonBufPut(&b, ", ");
                extJsonPutNumber(&b, setBonus_[i]);
            }
            extJsonBufPut(&b, "]");
            extJsonPutClose(&b, depth, 1, '}');
        }
        if (!evo_.empty()) {
            key("evolution");
            extJsonBufPut(&b, "[");
            bool f2 = true;
            for (const Evo &e : evo_) {
                extJsonPutSep(&b, depth + 1, f2);
                f2 = false;
                extJsonBufPut(&b, "{");
                extJsonPutKey(&b, depth + 2, true, "digimon");
                extJsonPutString(&b, e.digimon.c_str());
                if (!e.needs.empty()) {
                    extJsonPutKey(&b, depth + 2, false, "needs");
                    extJsonBufPut(&b, "[");
                    for (size_t n = 0; n < e.needs.size(); n++) {
                        if (n > 0) extJsonBufPut(&b, ", ");
                        extJsonBufPut(&b, "{\"digimon\": ");
                        extJsonPutString(&b, e.needs[n].digimon.c_str());
                        extJsonBufPut(&b, ", \"level\": ");
                        extJsonPutNumber(&b, e.needs[n].level);
                        extJsonBufPut(&b, "}");
                    }
                    extJsonBufPut(&b, "]");
                }
                if (!e.stat.empty()) {
                    extJsonPutKey(&b, depth + 2, false, "stat");
                    if (allDigits(e.stat)) extJsonPutNumber(&b, std::atof(e.stat.c_str()));
                    else extJsonPutString(&b, e.stat.c_str());
                }
                extJsonPutKey(&b, depth + 2, false, "value");
                extJsonPutNumber(&b, e.value);
                extJsonPutClose(&b, depth + 1, 1, '}');
            }
            extJsonPutClose(&b, depth, 1, ']');
        }
    } else {
        putTexts(&b, depth, first, "name", text_[0]);
        putTexts(&b, depth, first, "description", text_[1]);
        key("partners");
        putStringList(&b, std::vector<std::string>(member_, member_ + 3));
        if (!teamBase_.empty()) {
            key("base");
            extJsonPutString(&b, teamBase_.c_str());
        }
    }
    for (const Raw &r : extra_) {
        key(r.key.c_str());
        extJsonBufPut(&b, r.text.c_str());
    }
    extJsonPutClose(&b, depth - 1, !first, '}');
    const std::string out = b.failed || b.data == nullptr ? "" : b.data;
    extJsonBufFree(&b);
    return out;
}

bool PartnerDoc::writeFile(std::string &why) const {
    if (team_) return recordWriteContentEntry(file_, ContentType::Partner, short_, entryText(), why);
    return recordWriteWholeFile(file_, entryText(), why);
}

bool PartnerDoc::save(std::string &why) {
    if (open_ && !editable() && evoTableEditable()) return evoTable_->save(why);
    if (!open_ || !editable()) {
        why = tr("an original partner cannot be changed");
        return false;
    }
    if (!writeFile(why)) return false;
    snapshot_ = entryText();
    verify();
    return true;
}

void PartnerDoc::verify() {
    checked_ = true;
    loaded_ = false;
    problems_.clear();
    RecordDoc probe;
    const bool disc = probe.hasDisc(); // gives the shim the disc's files when the Studio has one (the forms' models are checked against them)
    const std::string log = recordCaptureStderr(loadAll);
    const std::string what = team_ ? "team" : "partner";
    problems_ = linesAbout(log, {what + " \"" + short_ + "\"", what + " \"" + key_ + "\""});
    loaded_ = team_ ? pcStarterPartyFind(key_.c_str()) >= 0 : pcPartnerFind(key_.c_str()) >= 0;
    resetAll();
    if (!loaded_ && problems_.empty()) problems_.push_back(disc ? tr("The game did not load this record: the mod is turned off or is not a content mod (kind \"content\" in its mod.json).") : tr("The game's loaders did not take this record, and this run has no disc: the forms borrow models of the disc, which the loaders need to check them."));
}

// ---- New partner / team ----

std::string partnerSuggestKey(const std::string &mod, const std::string &name) {
    std::string k;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) k += static_cast<char>(std::tolower(u));
        else if (!k.empty() && k.back() != '-') k += '-';
    }
    while (!k.empty() && k.back() == '-') k.pop_back();
    if (k.empty()) k = "new-partner";
    const std::string dir = recordModDir(mod);
    std::string cand = k;
    std::error_code ec;
    for (int i = 2; !dir.empty() && fs::exists(fs::path(dir) / "partners" / cand, ec); i++) cand = k + "-" + std::to_string(i);
    return cand;
}

bool partnerCreate(const std::string &mod, const std::string &key, const std::string &name, const std::string &baseRef, const std::string &firstForm, std::string &why) {
    std::string kind;
    const std::string dir = recordModDir(mod, &kind);
    if (dir.empty() || kind != "content") {
        why = tr("This mod is not a content mod. Set \"kind\": \"content\" in its mod.json to add partners.");
        return false;
    }
    if (!keyOk(key, why)) return false;
    std::error_code ec;
    if (fs::exists(fs::path(dir) / "partners" / key / "partner.json", ec)) {
        why = trf("the partner \"%s\" already exists in %s", key.c_str(), mod.c_str());
        return false;
    }
    if (originalKeyHook(key.c_str())) {
        why = tr("that key is an original partner's folder name: it would only replace its art, never make a new partner");
        return false;
    }
    bool baseOk = false;
    for (const PartnerChoice &c : partnerOriginalChoices()) baseOk = baseOk || c.ref == baseRef;
    if (!baseOk) {
        why = tr("the base must be one of the eight original partners");
        return false;
    }
    PartnerDoc d;
    d.open_ = true;
    d.mod_ = mod;
    d.short_ = key;
    d.key_ = mod + ":" + key;
    d.file_ = (fs::path(dir) / "partners" / key / "partner.json").string();
    d.base_ = baseRef;
    d.firstForm_ = firstForm;
    for (int lang = 0; lang < kRecordLangs; lang++) d.text_[0][lang] = name.empty() ? key : name; // W36b: the typed name in every language; each is editable later
    return d.writeFile(why);
}

bool partnerCreateTeam(const std::string &mod, const std::string &key, const std::string &name, const std::string members[3], std::string &why) {
    std::string kind;
    const std::string dir = recordModDir(mod, &kind);
    if (dir.empty() || kind != "content") {
        why = tr("This mod is not a content mod. Set \"kind\": \"content\" in its mod.json to add teams.");
        return false;
    }
    if (!keyOk(key, why)) return false;
    const std::string file = (fs::path(dir) / "content" / "teams.json").string();
    ExtJson j;
    if (parseFile(file, j)) {
        const bool taken = extJsonGet(extJsonGet(&j, "new"), key.c_str()) != nullptr;
        extJsonFree(&j);
        if (taken) {
            why = trf("the team \"%s\" already exists in %s", key.c_str(), mod.c_str());
            return false;
        }
    }
    PartnerDoc d;
    d.open_ = true;
    d.team_ = true;
    d.mod_ = mod;
    d.short_ = key;
    d.key_ = mod + ":" + key;
    d.file_ = file;
    for (int lang = 0; lang < kRecordLangs; lang++) d.text_[0][lang] = name.empty() ? key : name;
    for (int i = 0; i < 3; i++) d.member_[i] = members[i];
    return d.writeFile(why);
}

// ---- the checklists ----

namespace {
// A step the Studio cannot do for the modder gets the button that opens the exact place to do it (W36c).
void setOpenTab(PackStep &s, int tab) {
    s.fix = FixOpenTab;
    s.fixArg = tab;
}
} // namespace

void partnerRunLoaders() { loadAll(); }
void partnerResetLoaders() { resetAll(); }

std::vector<PackStep> partnerPackSteps(const std::string &mod, const std::string &partner, const std::string &team) {
    std::vector<PackStep> steps;
    const std::string dir = recordModDir(mod);
    const std::string full = mod + ":" + partner;
    std::string why;
    PartnerDoc p;
    const bool opened = p.open(mod, full, false, nullptr, why); // runs and resets the loaders once; they run again below, for the registry
    RecordDoc probe;
    const bool disc = probe.hasDisc(); // without the disc's battle table and fighters file the loader takes no new form: those checks cannot answer
    const std::string log = recordCaptureStderr(loadAll);
    std::vector<std::string> forms;
    if (opened) {
        forms.push_back(p.firstForm());
        for (const PartnerDoc::Evo &e : p.evolutions()) {
            forms.push_back(e.digimon);
            for (const PartnerDoc::Need &n : e.needs) forms.push_back(n.digimon);
        }
    }
    std::sort(forms.begin(), forms.end());
    forms.erase(std::unique(forms.begin(), forms.end()), forms.end());
    {
        PackStep s;
        s.label = tr("Forms: one folder digimon/<form>/ for each form the partner starts as or learns");
        s.needsLoader = true;
        std::vector<std::string> missing;
        int own = 0;
        for (const std::string &f : forms) {
            if (f.rfind(mod + ":", 0) != 0) continue;
            own++;
            if (digimonExtNewId(f.c_str()) < 0) missing.push_back(f);
        }
        s.state = opened && own > 0 && missing.empty() ? PackStep::Done : PackStep::Pending;
        s.detail = !opened ? why : own == 0 ? tr("the partner names no form of this mod yet") : !missing.empty() ? trf("the game's loader did not take: %s", missing[0].c_str()) : trf("%d forms taken by the loader", own);
        if (opened && s.state == PackStep::Pending) setOpenTab(s, TabForms);
        steps.push_back(s);
    }
    const bool registered = pcPartnerFind(full.c_str()) >= 0;
    const std::vector<std::string> mine = linesAbout(log, {"partner \"" + partner + "\"", "partner \"" + full + "\""});
    {
        PackStep s;
        s.label = tr("Partner: partners/<key>/partner.json taken by the loader");
        s.needsLoader = true;
        s.state = opened && registered && mine.empty() ? PackStep::Done : PackStep::Pending;
        s.detail = !opened ? why : !mine.empty() ? mine[0] : !registered ? tr("the loader did not register it (is the mod active and of kind content?)") : trf("registered as \"%s\"", full.c_str());
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Evolution links: at least one form it learns, with its requirements");
        s.needsLoader = true;
        bool evoLine = false;
        for (const std::string &l : mine) evoLine = evoLine || l.find("evolution") != std::string::npos;
        s.state = opened && registered && !p.evolutions().empty() && !evoLine ? PackStep::Done : PackStep::Pending;
        s.detail = !opened ? why : p.evolutions().empty() ? tr("the partner learns no form yet") : evoLine ? mine[0] : trf("%d links", static_cast<int>(p.evolutions().size()));
        if (opened && s.state == PackStep::Pending) setOpenTab(s, TabForms);
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Texts: the English name and the other languages' names");
        int langs = 0;
        for (int l = 0; opened && l < kRecordLangs; l++) langs += p.text(0, l).empty() ? 0 : 1;
        const bool english = langs > 0 && !p.text(0, 0).empty();
        s.state = english ? (langs == kRecordLangs ? PackStep::Done : PackStep::Manual) : PackStep::Pending;
        s.detail = !english ? tr("the English name is missing") : langs == kRecordLangs ? trf("languages with a name: %d", langs) : trf("languages with a name: %d of %d; write the others' names in the Texts tab", langs, kRecordLangs);
        if (s.state != PackStep::Done) setOpenTab(s, TabTexts);
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Starter team: three partners, taken by the loader");
        s.needsLoader = true;
        const std::string tfull = mod + ":" + team;
        const bool tloaded = !team.empty() && pcStarterPartyFind(tfull.c_str()) >= 0;
        s.state = tloaded ? PackStep::Done : PackStep::Pending;
        std::string d = team.empty() ? tr("no team yet (optional: the partner can be unlocked by a quest instead)") : tloaded ? trf("team \"%s\" is on the selection screen", tfull.c_str()) : tr("the loader did not take the team");
        for (const std::string &l : linesAbout(log, {"team \"" + team + "\"", "team \"" + tfull + "\""})) d = l;
        s.detail = d;
        if (team.empty() && opened) { // no team holds the partner: the checklist makes the usual one
            s.fix = FixMakeTeam;
            s.fixKey = partner;
        }
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Unlock quest: two rows of tables/special_conditions.json with the partner's name");
        const std::string text = dir.empty() ? "" : recordReadFile((fs::path(dir) / "tables" / "special_conditions.json").string());
        const bool have = text.find("\"" + mod + ":" + partner + "-free\"") != std::string::npos && text.find("\"" + mod + ":give-" + partner + "\"") != std::string::npos;
        s.state = have ? PackStep::Done : PackStep::Pending;
        s.detail = have ? trf("%s and %s are there", (partner + "-free").c_str(), ("give-" + partner).c_str()) : tr("optional: the rows that unlock the partner with a mission (README, \"Unlocking a partner with a mission\")");
        if (!have && opened) {
            s.fix = FixAddQuest;
            s.fixKey = partner;
        }
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Art: portrait.png in the partner's folder");
        std::error_code ec;
        const bool have = !dir.empty() && fs::exists(fs::path(dir) / "partners" / partner / "portrait.png", ec);
        s.state = have ? PackStep::Done : PackStep::Manual;
        s.detail = have ? tr("the file is there (the validator reads it with the game's own reader)") : tr("optional: until it has its own art the partner uses its base's");
        steps.push_back(s);
    }
    {
        PackStep s;
        s.state = PackStep::Manual;
        s.label = tr("Balance: compare every form with the eight originals");
        s.detail = tr("Optional: put each form's stats at level 30 next to the eight originals so the partner is neither far weaker nor far stronger; the README (Balance) shows how.");
        steps.push_back(s);
    }
    {
        PackStep s;
        s.state = PackStep::Manual;
        s.label = tr("Test: the validator over the whole mod, then play a form");
        s.detail = tr("The validator runs every loader of the game over the mod and lists what it rejects. Then start the game with the starter team and play a form.");
        if (disc) s.fix = FixValidate;
        else s.noDisc = true;
        steps.push_back(s);
    }
    resetAll();
    if (!disc)
        for (PackStep &st : steps)
            if (st.state != PackStep::Done && st.needsLoader) {
                st.state = PackStep::Manual;
                st.detail = tr("needs the game's disc");
                st.noDisc = true;
            }
    return steps;
}

std::vector<PackStep> enemySteps(const std::string &mod, const std::string &key, const ContentIndex *ix) {
    std::vector<PackStep> steps;
    RecordDoc d;
    std::string why;
    const std::string full = mod + ":" + key;
    const bool opened = d.open(mod, ContentType::Digimon, full, ix, why);
    {
        PackStep s;
        s.label = tr("Created: digimon/<key>/digimon.json in the mod");
        s.state = opened ? PackStep::Done : PackStep::Pending;
        s.detail = opened ? d.file() : why;
        steps.push_back(s);
    }
    if (!opened) return steps;
    d.check();
    {
        PackStep s;
        s.label = tr("Named: the English name (and the other languages' names)");
        int langs = 0;
        for (int l = 0; l < kRecordLangs; l++) langs += d.text(0, l).empty() ? 0 : 1;
        s.state = !d.text(0, 0).empty() ? PackStep::Done : PackStep::Pending;
        s.detail = trf("languages with a name: %d", langs);
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Model by reference: the four donors (template, model, motions, effects)");
        int have = 0;
        for (int i = 0; i < RecordDoc::kDonors; i++) have += d.donor(i).empty() ? 0 : 1;
        s.state = have == RecordDoc::kDonors ? PackStep::Done : PackStep::Pending;
        s.detail = trf("%d of 4 donors set", have);
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Techniques: the first one is never empty");
        const std::string first = d.refs() > 0 ? d.refResult(0) : "";
        s.state = !first.empty() && first != "0" ? PackStep::Done : PackStep::Pending;
        s.detail = first.empty() ? tr("no technique in the first slot") : first;
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Loader: the game's loader takes it with no line about it");
        if (!d.hasDisc()) {
            s.state = PackStep::Manual;
            s.detail = d.discNote();
        } else {
            s.state = d.loaded() && d.problems().empty() ? PackStep::Done : PackStep::Pending;
            s.detail = !d.problems().empty() ? d.problems()[0] : d.loaded() ? tr("loaded, 0 lines") : tr("not loaded");
        }
        steps.push_back(s);
    }
    {
        PackStep s;
        s.label = tr("Placed: at least one encounter uses it");
        const std::vector<RecordDoc::Appearance> ap = d.appearances();
        s.state = ap.empty() ? PackStep::Pending : PackStep::Done;
        s.detail = ap.empty() ? tr("add it to an encounter (tables/field_encounters.json or content/encounters.json)") : trf("%d encounter slots", static_cast<int>(ap.size()));
        steps.push_back(s);
    }
    return steps;
}

// ---- the wizards ----

namespace {
std::string titleCase(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}
} // namespace

void partnerDefaultTeamPicks(const std::string &base, std::string pick[2]) {
    const std::vector<PartnerChoice> originals = partnerOriginalChoices();
    for (int i = 0; i < 2; i++)
        if (pick[i].empty())
            for (const PartnerChoice &c : originals)
                if (pick[i].empty() && c.ref != base && c.ref != pick[0] && c.ref != pick[1]) pick[i] = c.ref;
}

bool partnerMakePack(const PackRequest &r, const ContentIndex &ix, PackResult &out, std::string &why) {
    const std::string &mod = r.mod, &key = r.key;
    const std::string name = r.name.empty() ? titleCase(key) : r.name;
    out = PackResult();
    std::string kind;
    const std::string dir = recordModDir(mod, &kind);
    if (dir.empty() || kind != "content") {
        why = tr("This mod is not a content mod. Set \"kind\": \"content\" in its mod.json to add partners.");
        return false;
    }
    bool baseOk = false;
    for (const PartnerChoice &c : partnerOriginalChoices()) baseOk = baseOk || c.ref == r.base;
    if (!baseOk) {
        why = tr("Pick the original partner it starts as.");
        return false;
    }
    // W36b: every form starts from its own original partner form: the one the row picked, else the base partner's own line (its starter, then the forms it learns). There is
    // no fallback to one fixed form: when the game's tables do not say, the row has to pick one, and nothing is written before every form has its own.
    const int formCount = std::max(1, std::min(3, r.forms));
    const std::vector<PartnerLineForm> line = partnerOriginalLine(r.base);
    int baseId[3] = {0, 0, 0};
    std::vector<std::string> formKeys, formNames;
    for (int i = 0; i < formCount; i++) {
        const std::string from = !r.form[i].from.empty() ? r.form[i].from : line[static_cast<size_t>(i)].ref;
        if (from.empty()) {
            why = trf("The game's tables do not say which form %d of this partner's line is: pick the original it starts as.", i + 1);
            return false;
        }
        baseId[i] = recordOriginalNamed(ContentType::Digimon, from);
        if (baseId[i] <= 0 || recordDigimonKind(baseId[i]) != 1 || !recordDigimonBase(baseId[i])) {
            why = trf("Form %d: pick an original partner form to start from (%s is not one).", i + 1, from.c_str());
            return false;
        }
        formKeys.push_back(i == 0 ? key : key + "-" + std::to_string(i + 1));
        formNames.push_back(r.form[i].name.empty() ? name : r.form[i].name);
    }
    std::string members[3];
    if (r.team) {
        std::string pick[2] = {r.teamMembers[0], r.teamMembers[1]};
        partnerDefaultTeamPicks(r.base, pick);
        const std::vector<PartnerChoice> originals = partnerOriginalChoices();
        for (int i = 0; i < 2; i++) {
            bool known = false;
            for (const PartnerChoice &c : originals) known = known || c.ref == pick[i];
            if (!known) {
                why = tr("A starter team holds the new partner and two of the eight original partners.");
                return false;
            }
        }
        if (pick[0] == pick[1]) {
            why = tr("The two originals of the starter team must be different partners.");
            return false;
        }
        members[0] = pick[0];
        members[1] = mod + ":" + key;
        members[2] = pick[1];
    }
    std::error_code ec;
    for (const std::string &fk : formKeys)
        if (fs::exists(fs::path(dir) / "digimon" / fk, ec)) {
            why = trf("the folder digimon/%s already exists in %s", fk.c_str(), mod.c_str());
            return false;
        }
    if (!partnerCreate(mod, key, name, r.base, mod + ":" + key, why)) return false;
    out.partner = key;
    for (size_t i = 0; i < formKeys.size(); i++) {
        if (!recordCreate(mod, ContentType::Digimon, baseId[i], formKeys[i], why)) return false;
        RecordDoc f;
        if (!f.open(mod, ContentType::Digimon, mod + ":" + formKeys[i], &ix, why)) return false;
        for (int lang = 0; lang < kRecordLangs; lang++) f.setText(0, lang, formNames[i]); // the typed name in every language; each is editable later
        if ((r.model || r.ownModel) && !newDigimonModelSetup(f, mod, formKeys[i], baseId[i], r.modelFrom, r.ownModel, true, why)) return false;
        if (!f.save(why)) return false;
        if (r.model && !r.ownModel && r.fill) {
            int slot = -1;
            if (!newDigimonFill(mod, formKeys[i], ix, slot, why)) return false;
        }
    }
    if (r.copyArt) { // the base's 2D art as a starting point; without the exported data the loader keeps using the base's, file by file (the checklist says so)
        int copied = 0;
        std::string ignored;
        copyOriginalPartnerArtTo(recordDataDir(), partnerFolderOfId(std::atoi(r.base.c_str() + r.base.rfind('/') + 1)), dir, key, true, copied, ignored);
    }
    PartnerDoc p;
    if (!p.open(mod, mod + ":" + key, false, nullptr, why)) return false; // no names: the new forms are not in the index yet
    for (size_t i = 1; i < formKeys.size(); i++) {
        if (!p.addEvolution(mod + ":" + formKeys[i], why)) return false;
        const int link = static_cast<int>(p.evolutions().size()) - 1;
        if (i == 1) {
            if (!p.setEvoValue(link, std::to_string(r.evoLevel[0]), why)) return false;
        } else if (!p.addNeed(link, mod + ":" + formKeys[i - 1], r.needLevel, why) || !p.setEvoValue(link, std::to_string(r.evoLevel[1]), why)) {
            return false;
        }
    }
    if (!p.save(why)) return false;
    if (r.team) {
        if (!partnerCreateTeam(mod, key + "-team", name + " team", members, why)) return false;
        out.team = key + "-team";
    }
    if (r.quest) {
        std::string made;
        if (!addModSpecial(mod, key + "-free", 1, 6, mod + ":" + key, made, why)) return false;
        if (!addModSpecial(mod, "give-" + key, 1, 3, mod + ":" + key, made, why)) return false;
    }
    out.steps = newDigimonSteps(true, mod, key, out.team, ix);
    return true;
}

bool enemyMake(const EnemyRequest &r, const ContentIndex &ix, std::vector<PackStep> &steps, std::string &why) {
    const std::string name = r.name.empty() ? titleCase(r.key) : r.name;
    steps.clear();
    if (r.base <= 0 || recordDigimonKind(r.base) != 2) {
        why = tr("Pick the original enemy it starts as.");
        return false;
    }
    if (!recordCreate(r.mod, ContentType::Digimon, r.base, r.key, why)) return false;
    RecordDoc d;
    if (!d.open(r.mod, ContentType::Digimon, r.mod + ":" + r.key, &ix, why)) return false;
    d.setText(0, 0, name);
    if ((r.model || r.ownModel) && !newDigimonModelSetup(d, r.mod, r.key, r.base, r.modelFrom, r.ownModel, false, why)) return false;
    if (!d.save(why)) return false;
    if (r.model && !r.ownModel && r.fill) {
        int slot = -1;
        if (!newDigimonFill(r.mod, r.key, ix, slot, why)) return false;
    }
    if (r.encounter > 0) {
        NewPlace p;
        p.encounter = r.encounter;
        p.slot = r.slot;
        p.level = r.level;
        if (!newDigimonPlace(r.mod, r.key, p, why)) return false;
    }
    steps = newDigimonSteps(false, r.mod, r.key, "", ix);
    return true;
}
