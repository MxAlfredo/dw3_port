// The table editor's model; see table_model.h.
#include "table_model.h"
#include "mechanics.h"
#include "card_steps.h"
#include "table_labels.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "content_index.h"
#include "i18n.h"

// behaviour.h (its ItemKind is the stage editor's, not this file's)
std::string specialMeaning(const std::string &key);
std::string specialKey(const std::string &text);

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
#include "../shim/table_mods.h"
}

namespace fs = std::filesystem;

namespace {

constexpr size_t kCell = 16; // bytes per field in the rows this editor registers: a number at +0, or a list's pointer at +0 and its count at +8

bool readText(const fs::path &p, std::string &out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool parseJson(const std::string &text, ExtJson &out) {
    out = ExtJson();
    return extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out) == 0;
}

std::string jsonText(const ExtJson *j, int depth) {
    ExtJsonBuf b = ExtJsonBuf();
    extJsonPutValue(&b, j, depth);
    std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

// "Valid: 0 to 999999." and "each valid from 1 to 32767" -> the range; "A list of 1 up to 64 numbers" -> 64.
bool parseRange(const std::string &note, long long &lo, long long &hi) {
    size_t at = note.find("Valid: ");
    size_t skip = 7;
    if (at == std::string::npos) {
        at = note.find("valid from ");
        skip = 11;
    }
    if (at == std::string::npos) return false;
    const char *p = note.c_str() + at + skip;
    char *end = nullptr;
    lo = std::strtoll(p, &end, 10);
    if (end == p || std::strncmp(end, " to ", 4) != 0) return false;
    p = end + 4;
    hi = std::strtoll(p, &end, 10);
    return end != p;
}

int parseListMax(const std::string &note) {
    const size_t at = note.find("A list of 1 up to ");
    return at == std::string::npos ? 0 : std::atoi(note.c_str() + at + 18);
}

std::string numText(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.15g", v);
    return buf;
}

void putList(ExtJsonBuf &b, const std::vector<long long> &v) {
    extJsonBufPut(&b, "[");
    for (size_t i = 0; i < v.size(); i++) {
        if (i > 0) extJsonBufPut(&b, ", ");
        extJsonPutNumber(&b, static_cast<double>(v[i]));
    }
    extJsonBufPut(&b, "]");
}

struct ItemKind {
    const char *table;
    ContentType type;
    const char *prefix;
};
// Which tables key their rows by an id the Studio can name, and which name their list items.
const ItemKind kRowNames[] = {{"item_prices", ContentType::Item, "dw3:item/"},   {"item_effects", ContentType::Item, "dw3:item/"},
                              {"weapon_data", ContentType::Item, "dw3:item/"},   {"armor_data", ContentType::Item, "dw3:item/"},
                              {"accessory_data", ContentType::Item, "dw3:item/"}, {"blast_forms", ContentType::Digimon, "dw3:digimon/"}, {"battle_loot", ContentType::Digimon, "dw3:digimon/"}};
const ItemKind kListNames[] = {{"shop_stock", ContentType::Item, "dw3:item/"}, {"card_shop_stock", ContentType::Card, "dw3:card/"}};

} // namespace

std::string tablePlainName(const std::string &name) {
    std::string out;
    for (size_t i = 0; i < name.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c == '_') {
            if (!out.empty() && out.back() != ' ') out += ' ';
            continue;
        }
        if (i > 0) {
            const unsigned char p = static_cast<unsigned char>(name[i - 1]);
            const bool boundary = (std::isupper(c) && (std::islower(p) || std::isdigit(p))) || (std::isdigit(c) && std::isalpha(p));
            if (boundary && !out.empty() && out.back() != ' ') out += ' ';
        }
        out += out.empty() ? static_cast<char>(std::toupper(c)) : static_cast<char>(std::tolower(c));
    }
    return out;
}

// What the shim holds for this table: descriptors and rows that must outlive the registration.
struct TableDoc::Impl {
    std::vector<std::string> names, notes;
    std::vector<TmField> tmf;
    std::vector<unsigned char> base, snapshot;
    std::vector<std::vector<int32_t>> arrays; // by row * fields + field: a list's original elements, ended by 0
    std::vector<long> keys;
    TmTable table;
    std::string tmName;
};

TableDoc::TableDoc() = default;
TableDoc::~TableDoc() {
    close();
}

void TableDoc::close() {
    if (d_ != nullptr) {
        tmClear(); // the registration points into d_
        delete d_;
        d_ = nullptr;
    }
    open_ = false;
    mod_.clear();
    table_.clear();
    fields_.clear();
    keys_.clear();
    labels_.clear();
    orig_.clear();
    origList_.clear();
    edits_.clear();
    topExtras_.clear();
    extraRows_.clear();
    extraFields_.clear();
    itemNames_.clear();
    valueNames_.clear();
    loaded_.clear();
    loadedList_.clear();
}

std::string TableDoc::file() const {
    if (mod_.empty()) return "";
    for (int i = 0; i < modsReportCount(); i++)
        if (mod_ == modsReportAt(i)->name) return (fs::path(modsReportAt(i)->dir) / "tables" / (table_ + ".json")).string();
    return "";
}

int TableDoc::rowOfKey(const std::string &key) const {
    for (int r = 0; r < rows(); r++)
        if (keys_[r] == key) return r;
    return -1;
}

bool TableDoc::open(const std::string &mod, const std::string &table, const ContentIndex *names, std::string &why) {
    close();
    mod_ = mod;
    table_ = table;
    char dataBuf[PP_CAP];
    if (!portPath(PP_DATA, dataBuf, sizeof dataBuf)) {
        why = tr("the game's data is not exported yet");
        return false;
    }
    std::string text;
    ExtJson ref = ExtJson();
    if (table.empty() || table.find_first_of("/\\.") != std::string::npos || !readText(fs::path(dataBuf) / "tables" / (table + ".json"), text) || !parseJson(text, ref)) {
        why = trf("\"%s\" is not one of the game's tables", table.c_str());
        close();
        return false;
    }
    const ExtJson *notes = extJsonGet(&ref, "notes"), *rowsJ = extJsonGet(&ref, "rows"), *labelsJ = extJsonGet(&ref, "labels");
    if (notes == nullptr || notes->t != 2 || rowsJ == nullptr || rowsJ->t != 2 || rowsJ->n == 0) {
        why = trf("the export of %s has no rows", table.c_str());
        extJsonFree(&ref);
        close();
        return false;
    }
    auto noteOf = [&](const char *k) {
        const ExtJson *v = extJsonGet(notes, k);
        return v != nullptr && v->t == 1 && v->str != nullptr ? std::string(v->str) : std::string();
    };
    keyNote_ = noteOf("key");
    whenNote_ = noteOf("when");
    for (int i = 0; i < notes->n; i++) {
        const std::string k = notes->keys[i];
        if (k == "about" || k == "key" || k == "when") continue;
        TableField f;
        f.name = k;
        f.plain = tableFieldTitle(table, k, tablePlainName(k));
        f.note = notes->v[i].t == 1 && notes->v[i].str != nullptr ? notes->v[i].str : "";
        if (!parseRange(f.note, f.min, f.max)) {
            why = trf("the export of %s gives no range for %s", table.c_str(), k.c_str());
            extJsonFree(&ref);
            close();
            return false;
        }
        f.about = tableFieldAbout(table, k, f.note);
        f.listMax = parseListMax(f.note);
        f.list = f.listMax > 0;
        fields_.push_back(f);
    }
    const int nf = static_cast<int>(fields_.size());
    if (nf == 0) {
        why = trf("the export of %s has no fields", table.c_str());
        extJsonFree(&ref);
        close();
        return false;
    }
    orig_.assign(rowsJ->n, std::vector<long long>(nf, 0));
    origList_.assign(rowsJ->n, std::vector<std::vector<long long>>(nf));
    for (int r = 0; r < rowsJ->n; r++) {
        keys_.push_back(rowsJ->keys[r]);
        const ExtJson *row = &rowsJ->v[r];
        for (int f = 0; f < nf; f++) {
            const ExtJson *v = extJsonGet(row, fields_[f].name.c_str());
            if (v == nullptr) continue;
            if (fields_[f].list && v->t == 4) {
                for (int i = 0; i < v->n; i++) origList_[r][f].push_back(static_cast<long long>(v->v[i].num));
                fields_[f].listMax = std::max(fields_[f].listMax, static_cast<int>(v->n));
            } else if (v->t == 0) {
                orig_[r][f] = static_cast<long long>(v->num);
            }
        }
    }
    labels_.assign(rowsJ->n, "");
    for (int i = 0; labelsJ != nullptr && labelsJ->t == 2 && i < labelsJ->n; i++) {
        const int r = rowOfKey(labelsJ->keys[i]);
        if (r >= 0 && labelsJ->v[i].t == 1 && labelsJ->v[i].str != nullptr) labels_[r] = labelsJ->v[i].str;
    }
    extJsonFree(&ref);
    if (table == "special_conditions") // the export's "partner, op 0, arg 0" in the Studio's words: what the row asks or does
        for (int r = 0; r < rows(); r++) {
            const std::string meaning = specialMeaning(specialKey(keys_[r]));
            if (!meaning.empty()) labels_[r] = meaning;
        }

    // the names of ids (rows and list items) the export does not label
    if (names != nullptr) {
        auto load = [&](const ItemKind &k) {
            for (int i : contentGroup(*names, "", k.type)) {
                const ContentEntry &e = names->entries[i];
                if (e.key.rfind(k.prefix, 0) == 0 && e.title != e.key) itemNames_[std::atoll(e.key.c_str() + std::strlen(k.prefix))] = e.title;
            }
        };
        for (const ItemKind &k : kListNames)
            if (table == k.table) load(k);
        for (const ItemKind &k : kRowNames) {
            if (table != k.table) continue;
            load(k);
            for (int r = 0; r < rows(); r++)
                if (labels_[r].empty()) {
                    auto it = itemNames_.find(std::atoll(keys_[r].c_str()));
                    if (it != itemNames_.end()) labels_[r] = it->second;
                }
            itemNames_.clear();
        }
    }

    // the tables whose rows the data does not name: a title from what the row stands for (the key's own arithmetic, in the table's note)
    for (int r = 0; r < rows() && labels_[r].empty(); r++) {
        const long long k = std::atoll(keys_[r].c_str());
        const auto val = [&](const char *name) {
            for (int f = 0; f < fields(); f++)
                if (fields_[f].name == name) return orig_[r][f];
            return 0LL;
        };
        const auto tier = [&](long long first, const std::vector<long long> &starts) {
            for (size_t i = 0; i < starts.size(); i++)
                if (starts[i] == first) return i + 1 < starts.size() ? trf("Levels %d to %d", static_cast<int>(first), static_cast<int>(starts[i + 1]) - 1) : trf("Level %d and up", static_cast<int>(first));
            return trf("Levels from %d", static_cast<int>(first));
        };
        std::string t;
        if (table == "battle_rates") t = trf("Battle rate %d", static_cast<int>(k));
        else if (table == "card_opponents") t = trf("Opponent %d (level %d)", static_cast<int>(k) + 1, static_cast<int>(val("level")));
        else if (table == "gym_hp_mp_gains") t = trf("Intensity %d, %s", static_cast<int>(k / 3) + 1, k % 3 == 0 ? tr("without the bonus try") : k % 3 == 1 ? tr("with the bonus try, trainings 1-12") : tr("with the bonus try, trainings 13-24"));
        else if (table == "gym_intensity_costs" || table == "gym_stat_losses") t = trf("Intensity %d", static_cast<int>(k) + 1);
        else if (table == "gym_resist_gains") t = trf("%s table, slot %d", k / 10 == 0 ? tr("Low") : k / 10 == 1 ? tr("Middle") : tr("High"), static_cast<int>(k % 10));
        else if (table == "gym_stat_gains") t = trf("Trainings %s, %s, intensity %d", k / 6 == 0 ? "1-12" : "13-24", (k / 3) % 2 == 1 ? tr("with the bonus try") : tr("without the bonus try"), static_cast<int>(k % 3) + 1);
        else if (table == "level_exp" || table == "vital_cuts") t = tier(k, {1, 5, 20, 40});
        else if (table == "stat_gains") t = tier(k, {1, 5, 20, 40, 60, 80});
        else if (table == "money_gains" || table == "money_losses" || table == "money_required") t = trf("Amount %d", static_cast<int>(k));
        else if (table == "party_stat_thresholds") t = trf("Party check %d", static_cast<int>(k));
        else if (table == "progress_ranges") t = val("min") == 0 && val("max") == 0 ? trf("Story range %d (unused)", static_cast<int>(k)) : trf("Story steps %d to %d", static_cast<int>(val("min")), static_cast<int>(val("max")));
        else if (table == "resist_gains") t = trf("Resistance growth %d", static_cast<int>(k));
        else if (table == "vital_random") t = trf("Roll %d", static_cast<int>(k) + 1);
        else if (table == "shop_stock") t = trf("Shop %d", static_cast<int>(k));
        else break;
        labels_[r] = t;
    }
    if (table == "battle_rewards") { // the reward of an encounter: named like the encounter
        std::string text;
        ExtJson enc = ExtJson();
        if (readText(fs::path(dataBuf) / "tables" / "field_encounters.json", text) && parseJson(text, enc)) {
            const ExtJson *lab = extJsonGet(&enc, "labels");
            for (int r = 0; r < rows(); r++) {
                const ExtJson *l = lab != nullptr ? extJsonGet(lab, keys_[r].c_str()) : nullptr;
                labels_[r] = l != nullptr && l->t == 1 && l->str != nullptr ? trf("Reward of %s", l->str) : trf("Reward of encounter %d", std::atoi(keys_[r].c_str()));
            }
            extJsonFree(&enc);
        }
    }

    // evolutions: "Agumon, entry 3" (partner * 100 + entry) and the forms and stats by name beside their numbers
    if (table == "evolutions") {
        std::map<long long, std::string> forms, stats;
        for (int n = 1; n <= 52; n++) {
            const std::string name = mechFormName(n);
            if (!name.empty()) forms[n] = name;
        }
        for (int s = 1; s <= 14; s++) stats[s] = mechStatByNumber(s);
        stats[0] = tr("none");
        stats[7] = tr("Base level (Lv.)");
        for (int r = 0; r < rows(); r++) {
            const long long k = std::atoll(keys_[r].c_str());
            const auto it = forms.find(k / 100 + 1); // the partners' first forms are DIGIMON_DATA rows 0-7
            if (labels_[r].empty() && it != forms.end()) labels_[r] = trf("%s, entry %d", it->second.c_str(), static_cast<int>(k % 100) + 1);
        }
        for (int f = 0; f < fields(); f++) {
            const std::string &fn = fields_[f].name;
            if (fn == "digimon" || fn == "need1" || fn == "need2") valueNames_[f] = forms;
            else if (fn == "stat") valueNames_[f] = stats;
        }
    }

    // the steps of a card's effect script (card_effects "step1".."step39") by name beside their numbers
    for (int f = 0; f < fields(); f++)
        if (fields_[f].name.rfind("step", 0) == 0 && fields_[f].name.size() > 4 && std::isdigit(static_cast<unsigned char>(fields_[f].name[4]))) {
            std::map<long long, std::string> steps;
            for (int n = 0; n <= 174; n++) steps[n] = cardStepName(n);
            valueNames_[f] = steps;
        }

    // a family column (weapons, armour, accessories): the family by name beside its number, as everywhere else
    for (int f = 0; f < fields(); f++)
        if (fields_[f].name == "family") {
            std::map<long long, std::string> fam;
            for (int n = 2; n <= 16; n++) fam[n] = mechFamilyLabel(n);
            valueNames_[f] = fam;
        }

    // W3: the Digimon a number names, shown beside it: the "fighter" of field_enemies, and the "enemy1..3" of field_encounters (rows of field_enemies)
    if (names != nullptr && (table == "field_enemies" || table == "field_encounters")) {
        std::map<long long, std::string> digimon; // fighter id -> name
        for (int i : contentGroup(*names, "", ContentType::Digimon)) {
            const ContentEntry &e = names->entries[i];
            if (e.key.rfind("dw3:digimon/", 0) == 0 && e.title != e.key) digimon[std::atoll(e.key.c_str() + 12)] = e.title;
        }
        std::map<long long, std::string> forRow; // field_enemies row -> its fighter's name
        std::string enemiesText;
        ExtJson enemies = ExtJson();
        if (readText(fs::path(dataBuf) / "tables" / "field_enemies.json", enemiesText) && parseJson(enemiesText, enemies)) {
            const ExtJson *er = extJsonGet(&enemies, "rows");
            for (int i = 0; er != nullptr && er->t == 2 && i < er->n; i++) {
                const ExtJson *fighter = extJsonGet(&er->v[i], "fighter");
                const auto it = fighter != nullptr && fighter->t == 0 ? digimon.find(static_cast<long long>(fighter->num)) : digimon.end();
                if (it != digimon.end()) forRow[std::atoll(er->keys[i])] = it->second;
            }
            extJsonFree(&enemies);
        }
        for (int f = 0; f < fields(); f++) {
            const std::string &fn = fields_[f].name;
            if (table == "field_enemies" && fn == "fighter") valueNames_[f] = digimon;
            else if (table == "field_encounters" && (fn == "enemy1" || fn == "enemy2" || fn == "enemy3")) valueNames_[f] = forRow;
        }
    }

    // the table, registered with the shim over a copy of the original rows
    d_ = new Impl();
    Impl &I = *d_;
    const int nr = rows();
    I.tmName = table;
    I.names.reserve(nf);
    I.notes.reserve(nf);
    for (int f = 0; f < nf; f++) {
        I.names.push_back(fields_[f].name);
        I.notes.push_back(fields_[f].note);
    }
    I.tmf.assign(nf, TmField());
    for (int f = 0; f < nf; f++) {
        TmField &t = I.tmf[f];
        t = TmField();
        t.name = I.names[f].c_str();
        t.type = TM_S32;
        t.off = static_cast<size_t>(f) * kCell;
        t.min = fields_[f].min;
        t.max = fields_[f].max;
        t.note = I.notes[f].c_str();
        t.listMax = fields_[f].list ? fields_[f].listMax : 0;
        t.countOff = static_cast<size_t>(f) * kCell + 8;
    }
    const size_t stride = static_cast<size_t>(nf) * kCell;
    I.base.assign(stride * nr, 0);
    I.arrays.assign(static_cast<size_t>(nr) * nf, std::vector<int32_t>());
    for (int r = 0; r < nr; r++) {
        I.keys.push_back(std::atol(keys_[r].c_str()));
        for (int f = 0; f < nf; f++) {
            unsigned char *cell = I.base.data() + r * stride + f * kCell;
            if (fields_[f].list) {
                std::vector<int32_t> &a = I.arrays[static_cast<size_t>(r) * nf + f];
                a.assign(static_cast<size_t>(fields_[f].listMax) + 1, 0);
                for (size_t i = 0; i < origList_[r][f].size(); i++) a[i] = static_cast<int32_t>(origList_[r][f][i]);
                const int32_t *ptr = a.data();
                const int32_t count = static_cast<int32_t>(origList_[r][f].size());
                std::memcpy(cell, &ptr, sizeof ptr);
                std::memcpy(cell + 8, &count, 4);
            } else {
                const int32_t v = static_cast<int32_t>(orig_[r][f]);
                std::memcpy(cell, &v, 4);
            }
        }
    }
    I.snapshot = I.base;
    I.table = TmTable();
    I.table.name = I.tmName.c_str();
    I.table.base = I.base.data();
    I.table.stride = stride;
    I.table.rows = nr;
    I.table.keys = I.keys.data();
    I.table.keyNote = "";
    I.table.whenNote = "";
    I.table.fields = I.tmf.data();
    I.table.nfields = nf;
    tmInit(nullptr); // no reference file is written: the Studio only reads the export
    if (tmRegister(&I.table) != 0) {
        why = trf("the game's table engine did not take %s", table.c_str());
        close();
        return false;
    }

    // what the shim itself makes of the mod's file (read from disk by tmRegister, as the game does)
    open_ = true;
    if (tmPatchCount(I.tmName.c_str()) > 0) tmApply(I.tmName.c_str());
    loaded_.assign(nr, std::vector<long long>(nf, 0));
    loadedList_.assign(nr, std::vector<std::vector<long long>>(nf));
    for (int r = 0; r < nr; r++)
        for (int f = 0; f < nf; f++) {
            if (fields_[f].list) loadedList_[r][f] = resultList(r, f);
            else loaded_[r][f] = result(r, f);
        }
    open_ = false;

    // the mod's patch
    edits_.assign(nr, std::vector<CellEdit>(nf));
    extraFields_.assign(nr, {});
    std::string saved;
    if (!mod.empty()) {
        const std::string path = file();
        if (path.empty()) {
            why = trf("the mod \"%s\" has no folder", mod.c_str());
            close();
            return false;
        }
        if (readText(path, saved)) {
            ExtJson j = ExtJson();
            if (!parseJson(saved, j)) {
                why = trf("%s is not valid JSON", path.c_str());
                close();
                return false;
            }
            const ExtJson *fmt = extJsonGet(&j, "format");
            if (fmt == nullptr || fmt->t != 1 || fmt->str == nullptr || table + "-v1" != fmt->str) {
                why = trf("%s is not a \"%s-v1\" patch", path.c_str(), table.c_str());
                extJsonFree(&j);
                close();
                return false;
            }
            for (int i = 0; i < j.n; i++) {
                const std::string k = j.keys[i];
                if (k == "format") continue;
                if (k != "rows") {
                    topExtras_.emplace_back(k, jsonText(&j.v[i], 1));
                    continue;
                }
                const ExtJson *rj = &j.v[i];
                for (int m = 0; rj->t == 2 && m < rj->n; m++) {
                    const int r = rowOfKey(rj->keys[m]);
                    const ExtJson *rv = &rj->v[m];
                    if (r < 0 || rv->t != 2) {
                        extraRows_.emplace_back(rj->keys[m], jsonText(rv, 2));
                        continue;
                    }
                    for (int q = 0; q < rv->n; q++) {
                        int f = -1;
                        for (int g = 0; g < nf; g++)
                            if (fields_[g].name == rv->keys[q]) f = g;
                        const ExtJson *v = &rv->v[q];
                        CellEdit &c = edits_[r][f < 0 ? 0 : f];
                        CellEdit tmp;
                        bool ok = false;
                        if (f >= 0 && fields_[f].list) {
                            if (v->t == 4) {
                                tmp.listSet = true;
                                ok = true;
                                for (int i2 = 0; i2 < v->n; i2++) {
                                    if (v->v[i2].t != 0) ok = false;
                                    else tmp.list.push_back(static_cast<long long>(v->v[i2].num));
                                }
                            } else if (v->t == 2) {
                                ok = true;
                                for (int i2 = 0; i2 < v->n; i2++) {
                                    const std::string kk = v->keys[i2];
                                    std::vector<long long> *dst = kk == "add" ? &tmp.add : kk == "remove" ? &tmp.remove : nullptr;
                                    const ExtJson *arr = &v->v[i2];
                                    if (dst == nullptr || arr->t != 4) {
                                        ok = false;
                                        break;
                                    }
                                    for (int i3 = 0; i3 < arr->n; i3++) dst->push_back(static_cast<long long>(arr->v[i3].num));
                                }
                            }
                        } else if (f >= 0 && v->t == 0) {
                            tmp.kind = CellEdit::Set;
                            tmp.value = v->num;
                            ok = true;
                        } else if (f >= 0 && v->t == 1 && v->str != nullptr) {
                            char kind = 0;
                            double val = 0;
                            const char *err = nullptr;
                            if (tmParseOp(v->str, &kind, &val, &err) == 0) {
                                tmp.kind = kind == '*' ? CellEdit::Mul : CellEdit::Add;
                                tmp.value = val;
                                ok = true;
                            }
                        }
                        if (ok) c = tmp;
                        else extraFields_[r].emplace_back(rv->keys[q], jsonText(v, 3));
                    }
                }
            }
            extJsonFree(&j);
        }
    }
    open_ = true;
    saved_ = serialise(true);
    refresh();
    return true;
}

std::string TableDoc::label(int r) const {
    return r >= 0 && r < static_cast<int>(labels_.size()) ? labels_[r] : "";
}

std::string TableDoc::keyNoteText() const { return tableNoteText(table_, "key", keyNote_); }
std::string TableDoc::whenNoteText() const { return tableNoteText(table_, "when", whenNote_); }

std::string TableDoc::valueName(int f, long long id) const {
    const auto fi = valueNames_.find(f);
    if (fi == valueNames_.end()) return "";
    const auto it = fi->second.find(id);
    return it == fi->second.end() ? "" : it->second;
}

std::string TableDoc::itemName(int f, long long id) const {
    (void)f;
    auto it = itemNames_.find(id);
    return it == itemNames_.end() ? "" : it->second;
}

long long TableDoc::result(int r, int f) const {
    int32_t v = 0;
    std::memcpy(&v, d_->base.data() + static_cast<size_t>(r) * d_->table.stride + static_cast<size_t>(f) * kCell, 4);
    return v;
}

std::vector<long long> TableDoc::resultList(int r, int f) const {
    std::vector<long long> out;
    const unsigned char *cell = d_->base.data() + static_cast<size_t>(r) * d_->table.stride + static_cast<size_t>(f) * kCell;
    const int32_t *items = nullptr;
    int32_t count = 0;
    std::memcpy(&items, cell, sizeof items);
    std::memcpy(&count, cell + 8, 4);
    for (int i = 0; items != nullptr && i < count; i++) out.push_back(items[i]);
    return out;
}

std::string TableDoc::editText(int r, int f) const {
    const CellEdit &c = edits_[r][f];
    switch (c.kind) {
    case CellEdit::Set: return numText(c.value);
    case CellEdit::Mul: return "*" + numText(c.value);
    case CellEdit::Add: return (c.value < 0 ? "-" : "+") + numText(std::fabs(c.value));
    default: return "";
    }
}

std::string TableDoc::problem(int r, int f) const {
    const CellEdit &c = edits_[r][f];
    const TableField &fd = fields_[f];
    char why[160];
    if (c.kind == CellEdit::Set && tmCheckValue(&d_->tmf[f], c.value, why, sizeof why) != 0)
        return trf("%s: %g is outside %lld to %lld, so the game ignores it.", fd.plain.c_str(), c.value, fd.min, fd.max);
    if (fd.list) {
        std::vector<long long> all = c.list;
        all.insert(all.end(), c.add.begin(), c.add.end());
        for (long long id : all)
            if (id < fd.min || id > fd.max) return trf("%s: %lld is outside %lld to %lld, so the game ignores the list change.", fd.plain.c_str(), id, fd.min, fd.max);
        if (c.listSet && c.list.empty()) return trf("%s: a list keeps at least one item, so the game ignores it.", fd.plain.c_str());
    }
    return "";
}

bool TableDoc::rowEdited(int r) const {
    for (const CellEdit &c : edits_[r])
        if (c.any()) return true;
    return false;
}

int TableDoc::editedRows() const {
    int n = 0;
    for (int r = 0; r < rows(); r++) n += rowEdited(r) ? 1 : 0;
    return n;
}

bool TableDoc::changed() const {
    return open_ && serialise(true) != saved_;
}

std::string TableDoc::otherMods() const {
    std::string out;
    for (int i = 0; i < modsCount(); i++) {
        char path[1200];
        if (mod_ == modsNameOf(i) || !assetModFile(i, "tables", (table_ + ".json").c_str(), path, sizeof path)) continue;
        out += (out.empty() ? "" : ", ") + std::string(modsNameOf(i));
    }
    return out;
}

std::string TableDoc::serialise(bool withExtras) const {
    ExtJsonBuf b = ExtJsonBuf();
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 1, 1, "format");
    extJsonPutString(&b, (table_ + "-v1").c_str());
    if (withExtras) {
        for (const auto &x : topExtras_) {
            extJsonPutKey(&b, 1, 0, x.first.c_str());
            extJsonBufPut(&b, x.second.c_str());
        }
    }
    extJsonPutKey(&b, 1, 0, "rows");
    extJsonBufPut(&b, "{");
    bool first = true;
    for (const auto &x : extraRows_) {
        if (!withExtras && x.first != "*") continue; // a preview never carries rows the shim would only log
        extJsonPutKey(&b, 2, first, x.first.c_str());
        extJsonBufPut(&b, x.second.c_str());
        first = false;
    }
    for (int r = 0; r < rows(); r++) {
        if (!rowEdited(r) && extraFields_[r].empty()) continue;
        extJsonPutKey(&b, 2, first, keys_[r].c_str());
        first = false;
        extJsonBufPut(&b, "{");
        bool firstField = true;
        for (int f = 0; f < fields(); f++) {
            const CellEdit &c = edits_[r][f];
            if (!c.any()) continue;
            extJsonPutKey(&b, 3, firstField, fields_[f].name.c_str());
            firstField = false;
            if (fields_[f].list) {
                if (c.listSet) {
                    putList(b, c.list);
                } else {
                    extJsonBufPut(&b, "{");
                    bool firstOp = true;
                    if (!c.remove.empty()) {
                        extJsonBufPut(&b, "\"remove\": ");
                        putList(b, c.remove);
                        firstOp = false;
                    }
                    if (!c.add.empty()) {
                        extJsonBufPut(&b, firstOp ? "\"add\": " : ", \"add\": ");
                        putList(b, c.add);
                    }
                    extJsonBufPut(&b, "}");
                }
            } else if (c.kind == CellEdit::Set) {
                extJsonPutNumber(&b, c.value);
            } else {
                extJsonPutString(&b, editText(r, f).c_str());
            }
        }
        for (const auto &x : extraFields_[r]) {
            extJsonPutKey(&b, 3, firstField, x.first.c_str());
            extJsonBufPut(&b, x.second.c_str());
            firstField = false;
        }
        extJsonPutClose(&b, 2, !firstField, '}');
    }
    extJsonPutClose(&b, 1, !first, '}');
    extJsonPutClose(&b, 0, 1, '}');
    extJsonBufPut(&b, "\n");
    std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

std::string TableDoc::patchText() const {
    return serialise(true);
}

void TableDoc::refresh() {
    if (!open_ || d_ == nullptr) return;
    char err[200] = "";
    if (!mod_.empty()) {
        const std::string text = serialise(false);
        if (tmSetPatch(d_->tmName.c_str(), mod_.c_str(), text.c_str(), text.size(), err, sizeof err) != 0) error_ = err;
        else error_.clear();
    }
    if (tmPatchCount(d_->tmName.c_str()) == 0) d_->base = d_->snapshot; // the shim writes nothing for a table nobody patches
    else tmApply(d_->tmName.c_str());
}

bool TableDoc::setCell(int r, int f, const std::string &input, std::string &why) {
    if (!open_ || !editable() || r < 0 || r >= rows() || f < 0 || f >= fields()) {
        why = tr("this table is read-only here");
        return false;
    }
    const TableField &fd = fields_[f];
    if (fd.list) {
        why = trf("%s is a list: add and remove its items", fd.plain.c_str());
        return false;
    }
    std::string s = input;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    CellEdit c;
    if (s.empty()) {
        revertCell(r, f);
        return true;
    }
    if (s[0] == '*' || s[0] == '+' || (s[0] == '-' )) {
        char kind = 0;
        double val = 0;
        const char *err = nullptr;
        if (tmParseOp(s.c_str(), &kind, &val, &err) != 0) {
            why = trf("%s: \"%s\" is not an operation (use *2, +5 or -5)", fd.plain.c_str(), s.c_str());
            return false;
        }
        c.kind = kind == '*' ? CellEdit::Mul : CellEdit::Add;
        c.value = val;
    } else {
        const char *p = s.c_str() + (s[0] == '=' ? 1 : 0);
        char *end = nullptr;
        const double d = std::strtod(p, &end);
        if (end == p || *end != 0) {
            why = trf("%s: \"%s\" is not a number or an operation (use *2, +5 or -5)", fd.plain.c_str(), s.c_str());
            return false;
        }
        char reason[160];
        if (tmCheckValue(&d_->tmf[f], d, reason, sizeof reason) != 0) {
            why = trf("%s: %g is outside %lld to %lld", fd.plain.c_str(), d, fd.min, fd.max);
            return false;
        }
        if (std::fabs(d - std::round(d)) > 1e-9) {
            why = trf("%s: %g is not a whole number", fd.plain.c_str(), d);
            return false;
        }
        c.kind = CellEdit::Set;
        c.value = std::round(d);
        if (static_cast<long long>(c.value) == orig_[r][f]) c = CellEdit(); // the original's own value: nothing to patch
    }
    edits_[r][f] = c;
    refresh();
    return true;
}

namespace {
bool listOk(const TableField &fd, const std::vector<long long> &v, std::string &why) {
    if (v.empty()) {
        why = trf("%s keeps at least one item", fd.plain.c_str());
        return false;
    }
    if (static_cast<int>(v.size()) > fd.listMax) {
        why = trf("%s holds at most %d items", fd.plain.c_str(), fd.listMax);
        return false;
    }
    for (long long id : v)
        if (id < fd.min || id > fd.max) {
            why = trf("%s: %lld is outside %lld to %lld", fd.plain.c_str(), id, fd.min, fd.max);
            return false;
        }
    return true;
}
bool has(const std::vector<long long> &v, long long x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}
void drop(std::vector<long long> &v, long long x) {
    v.erase(std::remove(v.begin(), v.end(), x), v.end());
}
} // namespace

// Applies a list edit the checks above accepted, then asks the shim what it made of it: the game applies "remove" and "add" one after the other
// and refuses a step that leaves the list empty, so what the editor shows must be the shim's answer. A change the game would not take is undone.
bool TableDoc::commitList(int r, int f, const CellEdit &next, const std::vector<long long> &expected, std::string &why) {
    const CellEdit before = edits_[r][f];
    CellEdit c = next;
    if (c.listSet && c.list == origList_[r][f]) c = CellEdit();
    if (!c.listSet && !c.remove.empty()) { // every original removed: the list is replaced instead (a remove step alone would leave it empty)
        bool left = false;
        for (long long id : origList_[r][f])
            if (std::find(c.remove.begin(), c.remove.end(), id) == c.remove.end()) left = true;
        if (!left) {
            c.listSet = true;
            c.list = expected;
            c.add.clear();
            c.remove.clear();
        }
    }
    edits_[r][f] = c;
    refresh();
    std::vector<long long> got = resultList(r, f), want = expected; // the same items; the order is the shim's (an item taken off and put back returns to its place)
    std::sort(got.begin(), got.end());
    std::sort(want.begin(), want.end());
    if (got == want) return true;
    edits_[r][f] = before;
    refresh();
    why = trf("%s: the game would not take this change of the list", fields_[f].plain.c_str());
    return false;
}

bool TableDoc::setList(int r, int f, const std::vector<long long> &ids, std::string &why) {
    if (!open_ || !editable() || !fields_[f].list) {
        why = tr("this table is read-only here");
        return false;
    }
    if (!listOk(fields_[f], ids, why)) return false;
    CellEdit c;
    c.listSet = true;
    c.list = ids;
    return commitList(r, f, c, ids, why);
}

bool TableDoc::addListItem(int r, int f, long long id, std::string &why) {
    if (!open_ || !editable() || !fields_[f].list) {
        why = tr("this table is read-only here");
        return false;
    }
    std::vector<long long> now = resultList(r, f);
    if (has(now, id)) {
        why = trf("%s already has %lld", fields_[f].plain.c_str(), id);
        return false;
    }
    now.push_back(id);
    if (!listOk(fields_[f], now, why)) return false;
    CellEdit c = edits_[r][f];
    if (c.listSet) c.list.push_back(id);
    else if (has(c.remove, id)) drop(c.remove, id);
    else c.add.push_back(id);
    return commitList(r, f, c, now, why);
}

bool TableDoc::removeListItem(int r, int f, long long id, std::string &why) {
    if (!open_ || !editable() || !fields_[f].list) {
        why = tr("this table is read-only here");
        return false;
    }
    std::vector<long long> now = resultList(r, f);
    if (!has(now, id)) {
        why = trf("%s does not have %lld", fields_[f].plain.c_str(), id);
        return false;
    }
    drop(now, id);
    if (!listOk(fields_[f], now, why)) return false;
    CellEdit c = edits_[r][f];
    if (c.listSet) drop(c.list, id);
    else if (has(c.add, id)) drop(c.add, id);
    else c.remove.push_back(id);
    return commitList(r, f, c, now, why);
}

void TableDoc::revertCell(int r, int f) {
    if (!open_ || !editable()) return;
    edits_[r][f] = CellEdit();
    refresh();
}

void TableDoc::revertRow(int r) {
    if (!open_ || !editable()) return;
    for (CellEdit &c : edits_[r]) c = CellEdit();
    refresh();
}

void TableDoc::revertAll() {
    if (!open_ || !editable()) return;
    for (int r = 0; r < rows(); r++)
        for (CellEdit &c : edits_[r]) c = CellEdit();
    refresh();
}

bool TableDoc::save(std::string &why) {
    if (!open_ || !editable()) {
        why = tr("this table is read-only here");
        return false;
    }
    const std::string path = file();
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string text = serialise(true);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    if (!out.good()) {
        why = trf("could not write %s", path.c_str());
        return false;
    }
    saved_ = text;
    return true;
}
