// The model of the item and technique forms; see records_model.h.
#include "records_model.h"
#include "tech_script_names.h"
#include "item_groups.h"
#include "mechanics.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#ifdef _WIN32
#include <io.h>
#define DW3_DUP _dup
#define DW3_DUP2 _dup2
#define DW3_CLOSE _close
#define DW3_FILENO _fileno
#else
#include <unistd.h>
#define DW3_DUP dup
#define DW3_DUP2 dup2
#define DW3_CLOSE close
#define DW3_FILENO fileno
#endif

#include "card_face.h"
#include "i18n.h"
#include "mod_texts.h"

#define PC_EXT_PLAIN 1 // the shim's item, technique and card headers without the game's own
extern "C" {
#include "../core/json.h"
#include "../core/png_read.h"
#include "../shim/card_ext.h"
#include "../shim/digimon_ext.h"
#include "../shim/item_ext.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
#include "../shim/tech_ext.h"
#include "../shim/text_codec.h"
#include "../shim/text_data.h"
#include "../shim/text_reflow.h"
}

extern "C" unsigned char CARDGAME_cardEffects[]; // the first 60 cards' effects, 44 bytes each (cardgame/card_battle/battle.h): compiled into the game

namespace fs = std::filesystem;

namespace {

// The box of a description: one line, 280 px (layout.json, rule ITMINF; SKLINF has the same kind of box, tdSetTechTextHook).
constexpr int kDescriptionBudget = 280;

std::string readFile(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string dataDir() {
    char buf[PP_CAP];
    return portPath(PP_DATA, buf, sizeof buf) ? buf : "";
}

std::string modDirOf(const std::string &mod, std::string *kind = nullptr) {
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) {
            if (kind != nullptr) *kind = modsReportAt(i)->kind;
            return modsReportAt(i)->dir;
        }
    return "";
}

const char *fileOf(ContentType t) { return t == ContentType::Item ? "items.json" : t == ContentType::Tech ? "techs.json" : t == ContentType::Digimon ? "digimon.json" : "card.json"; }
const char *formatOf(ContentType t) { return t == ContentType::Partner ? "teams-v1" : t == ContentType::Item ? "items-v1" : t == ContentType::Tech ? "techs-v1" : t == ContentType::Digimon ? "digimon-digimon-v1" : "cards-card-v1"; }
const char *kindWord(ContentType t) { return t == ContentType::Item ? "item" : t == ContentType::Tech ? "tech" : t == ContentType::Digimon ? "digimon" : "card"; }
const char *baseRule(ContentType t) {
    return t == ContentType::Item ? tr("the base must be one of the original items") : t == ContentType::Tech ? tr("the base must be one of the original techniques") : t == ContentType::Digimon ? tr("the base must be an original partner form or enemy") : tr("the base must be one of the original cards");
}
const char *nounOf(ContentType t) { return t == ContentType::Item ? tr("item") : t == ContentType::Tech ? tr("technique") : t == ContentType::Digimon ? tr("Digimon") : tr("card"); }

// "dw3:item/35" (or "dw3:tech/9", "dw3:card/101"): the original's number, -1 for anything else (the shim's own name rule; a new entry's name is not an original).
int originalNamed(ContentType t, const std::string &name) {
    if (t == ContentType::Card || t == ContentType::Digimon) { // digits only, as the content core reads it
        const size_t pre = t == ContentType::Card ? 9 : 12; // "dw3:card/" / "dw3:digimon/"
        if (name.rfind(t == ContentType::Card ? "dw3:card/" : "dw3:digimon/", 0) != 0 || name.size() < pre + 1 || name.size() > pre + 5) return -1;
        int id = 0;
        for (size_t i = pre; i < name.size(); i++) {
            if (name[i] < '0' || name[i] > '9') return -1;
            id = id * 10 + (name[i] - '0');
        }
        return id;
    }
    const long long id = t == ContentType::Item ? itemExtByName(name.c_str()) : techExtResolve(name.c_str());
    return name.rfind("dw3:", 0) == 0 && id > 0 ? static_cast<int>(id) : -1;
}

std::string strMember(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

// "dw3:item/35" or 35: the original's number, or 0.
int baseOf(const ExtJson *entry, ContentType t) {
    const ExtJson *b = extJsonGet(entry, "base");
    if (b == nullptr) return 0;
    if (b->t == 0 && extWhole(b->num, 1, 100000)) return static_cast<int>(b->num);
    if (b->t == 1 && b->str != nullptr) {
        const int id = originalNamed(t, b->str);
        return id > 0 ? id : 0;
    }
    return 0;
}

bool inRange(ContentType t, int id) {
    if (t == ContentType::Digimon) return recordDigimonBase(id);
    return id >= 1 && id <= (t == ContentType::Item ? itemExtOriginalMax() : t == ContentType::Tech ? techExtOriginalMax() : cardExtOriginalMax());
}

// ---- the texts of the original game: <data>/text/<lang>/<x>s<file>.json, entry = the item's or technique's number ----

const std::vector<std::string> &textFile(const std::string &lang, const char *stem) {
    static std::map<std::string, std::vector<std::string>> cache;
    const fs::path dir = fs::path(dataDir()) / "text" / lang;
    const std::string key = dir.string() + "|" + stem;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    std::vector<std::string> &out = cache[key];
    std::error_code ec;
    for (fs::directory_iterator d(dir, ec), end; !ec && d != end; d.increment(ec)) {
        const std::string name = lower(d->path().filename().string());
        const std::string tail = std::string(stem) + ".json";
        if (name.size() < tail.size() || name.compare(name.size() - tail.size(), tail.size(), tail) != 0) continue;
        const std::string text = readFile(d->path());
        ExtJson j = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) break;
        const ExtJson *strings = extJsonGet(&j, "strings");
        for (int i = 0; strings != nullptr && strings->t == 4 && i < strings->n; i++) {
            const ExtJson *idx = extJsonGet(&strings->v[i], "index");
            const std::string txt = strMember(&strings->v[i], "text");
            const int n = idx != nullptr && idx->t == 0 ? static_cast<int>(idx->num) : i;
            if (n < 0 || n > 100000) continue;
            if (static_cast<int>(out.size()) <= n) out.resize(static_cast<size_t>(n) + 1);
            out[static_cast<size_t>(n)] = txt;
        }
        extJsonFree(&j);
        break;
    }
    return out;
}

std::string gameText(ContentType t, int kind, int lang, int id) {
    if (t == ContentType::Digimon) return kind == 0 && lang == 0 ? recordDigimonName(id) : "";
    const char *stem = t == ContentType::Item ? (kind == 0 ? "itmnam" : "itminf") : t == ContentType::Tech ? (kind == 0 ? "sklnam" : "sklinf") : (kind == 0 ? "cardnm" : "cardst");
    const std::vector<std::string> &f = textFile(recordLangCode(lang), stem);
    return id >= 0 && id < static_cast<int>(f.size()) ? f[static_cast<size_t>(id)] : "";
}

// ---- the shim's units, seen through one interface ----

int fieldCount(ContentType t) { return t == ContentType::Item ? itemExtFieldCount() : t == ContentType::Tech ? techExtFieldCount() : cardExtFieldCount(); }

bool fieldCheck(ContentType t, const std::string &name, double v) {
    char why[200];
    if (t == ContentType::Card) return cardExtFieldCheck(name.c_str(), v, why, sizeof why) != 0;
    return t == ContentType::Item ? itemExtFieldCheck(name.c_str(), v, why, sizeof why) != 0 : techExtFieldCheck(name.c_str(), v, why, sizeof why) != 0;
}

bool fieldOfId(ContentType t, int id, const std::string &name, long &out) {
    if (t == ContentType::Card) return cardExtFieldOf(id, name.c_str(), &out) != 0;
    return t == ContentType::Item ? itemExtFieldOf(id, name.c_str(), &out) != 0 : techExtFieldOf(id, name.c_str(), &out) != 0;
}

// ---- the card base of the Studio ----
// The game's loader copies a new card from its base card, which the game reads from the disc (CARDPAK, pc/boot.c). The Studio runs without a disc, so it gives
// the loader the base from what the port already exported (<data>/content/cards.json: the stats of the 314 cards) and the effects compiled into the game
// (CARDGAME_cardEffects); the art of the base is not needed to check a form (the card's own face.png is what the loader reads). The loader's rules are unchanged.

struct BaseStats {
    bool have = false;
    int color = 0, ap = 0, hp = 0, kind = 0, points = 0, level = 0, rank = 0, comboCard = 0;
};

const std::vector<BaseStats> &baseStats() {
    static std::vector<BaseStats> stats;
    static bool done = false;
    if (done) return stats;
    done = true;
    stats.resize(317);
    const std::string text = readFile(fs::path(dataDir()) / "content" / "cards.json");
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return stats;
    const ExtJson *e = extJsonGet(&j, "entries");
    for (int i = 0; e != nullptr && i < e->n; i++) {
        const auto num = [&](const char *k) {
            const ExtJson *v = extJsonGet(&e->v[i], k);
            return v != nullptr && v->t == 0 ? static_cast<int>(v->num) : 0;
        };
        const int id = num("id");
        if (id < 1 || id > 316) continue;
        BaseStats &b = stats[static_cast<size_t>(id)];
        b.have = true;
        b.color = num("color"), b.ap = num("ap"), b.hp = num("hp"), b.kind = num("kind");
        b.points = num("points"), b.level = num("level"), b.rank = num("rank"), b.comboCard = num("comboCard");
    }
    extJsonFree(&j);
    return stats;
}

int studioCardImage(int id, unsigned char *out) {
    const std::vector<BaseStats> &st = baseStats();
    if (id < 1 || id > 316 || !st[static_cast<size_t>(id)].have) return 0;
    const BaseStats &b = st[static_cast<size_t>(id)];
    std::memset(out, 0, CARD_EXT_IMAGE_SIZE);
    out[0] = static_cast<unsigned char>(b.color); // CardImage (engine/gfx.h): color, ap, hp, kind, unused, points, level, pad, rank, comboCard
    out[1] = static_cast<unsigned char>(b.ap);
    out[2] = static_cast<unsigned char>(b.hp);
    out[3] = static_cast<unsigned char>(b.kind);
    out[5] = static_cast<unsigned char>(b.points);
    out[6] = static_cast<unsigned char>(b.level);
    out[8] = static_cast<unsigned char>(b.rank & 255);
    out[9] = static_cast<unsigned char>(b.rank >> 8);
    out[10] = static_cast<unsigned char>(b.comboCard & 255);
    out[11] = static_cast<unsigned char>(b.comboCard >> 8);
    return 1;
}

int studioCardEffect(int id, unsigned char *out) {
    if (id < 1 || id > 60) return 0;
    std::memcpy(out, CARDGAME_cardEffects + static_cast<size_t>(id - 1) * CARD_EXT_EFFECT_SIZE, CARD_EXT_EFFECT_SIZE);
    return 1;
}

void ensureCardBase() {
    static bool set = false;
    if (set) return;
    static const CardExtBase base = {studioCardImage, studioCardEffect};
    cardExtSetBase(&base);
    set = true;
}

std::string plainOf(const std::string &name) {
    if (name == "price") return tr("Price");
    if (name == "sellPrice") return tr("Sell price");
    if (name == "effect.amount") return tr("Effect amount");
    if (name == "effect.kind") return tr("Effect kind");
    if (name == "effect.flags") return tr("Where it can be used");
    if (name == "mp") return tr("MP cost");
    if (name == "power") return tr("Power");
    if (name == "accuracy") return tr("Accuracy");
    if (name == "elementPower") return tr("Element power");
    if (name == "effectChance") return tr("Effect chance");
    if (name == "effectPower") return tr("Effect power");
    if (name == "script") return tr("Animation (script)");
    if (name == "hitCount") return tr("Hits");
    if (name == "icon") return tr("Technique type");
    if (name == "kind") return tr("Reach");
    if (name == "element") return tr("Element");
    if (name == "family") return tr("Family");
    if (name == "effect") return tr("Side effect");
    if (name == "scriptStage") return tr("Animation: arena");
    if (name == "scriptEffect") return tr("Animation: effect sheet");
    if (name == "scriptSound") return tr("Animation: sound");
    return name;
}

std::string noteOf(const std::string &name) {
    if (name == "price") return tr("What the shop charges for it.");
    if (name == "sellPrice") return tr("What the shop pays when you sell it.");
    if (name == "effect.amount") return tr("The HP it heals, the TP it refills, or the top of the random stat boost.");
    if (name == "effect.kind") return tr("What it does: 1 heals HP, 17 refills TP, 2 to 16 raise a stat by up to the amount.");
    if (name == "effect.flags") return tr("Where it can be used, a sum: 1 from the status menu, 2 in battle, 4 marks a card booster.");
    if (name == "mp") return tr("Its cost.");
    if (name == "power") return tr("Its damage, times the user's attack over the target's defense.");
    if (name == "accuracy") return tr("How likely it is to hit.");
    if (name == "elementPower") return tr("How much its element adds, against the target's resistance.");
    if (name == "effectChance") return tr("How likely its side effect is to happen.");
    if (name == "effectPower") return tr("The strength of its side effect (a boost's amount, a drain's 128ths).");
    if (name == "script") return tr("The animation: a slot (0 to 17) of the caster's effects archive. Not every Digimon has every slot.");
    if (name == "hitCount") return tr("How many hits it does, up to the most any original technique does.");
    if (name == "icon") return tr("Its type: physical, magic, item or healing, support or field. It picks the damage formula and the menu icon.");
    if (name == "kind") return tr("Who it can be used on in the field menu: one partner, or the whole team. Only a value some original technique uses is accepted.");
    if (name == "element") return tr("Its element. Only a value some original technique uses is accepted (it indexes a game table).");
    if (name == "family") return tr("Its family. Only a value some original technique uses is accepted (it indexes a game table).");
    if (name == "effect") return tr("Its side effect. Only a value some original technique uses is accepted (it indexes a game table).");
    if (name == "scriptStage") return tr("The arena shown while its script plays: one per element, used when the technique has an element or hits the target's family (none otherwise). Only a value some original technique uses is accepted.");
    if (name == "scriptEffect") return tr("The effect sprite sheet its script plays. Only a value some original technique uses is accepted.");
    if (name == "scriptSound") return tr("The sound its script plays when it hits (an entry of the game's battle sound table, named as its sound test names it). Only a value some original technique uses is accepted.");
    return "";
}

std::string cardPlain(const std::string &name) {
    if (name == "kind") return tr("Kind");
    if (name == "color") return tr("Colour");
    if (name == "ap") return tr("AP (attack)");
    if (name == "hp") return tr("HP");
    if (name == "points") return tr("Points");
    if (name == "level") return tr("Level");
    if (name == "rank") return tr("Rank");
    if (name == "comboCard") return tr("Combo card");
    if (name == "price") return tr("Price");
    if (name == "effect.condition") return tr("Effect: condition");
    if (name == "effect.playCondition") return tr("Effect: play condition");
    if (name == "effect.message") return tr("Effect: message");
    if (name == "effect.target") return tr("Effect: target");
    return name;
}

std::string cardNote(const std::string &name) {
    if (name == "kind") return tr("The kind of card: 16 is a Digimon, 1 to 14 are option cards.");
    if (name == "color") return tr("Its colour, 1 to 6.");
    if (name == "ap") return tr("A Digimon card's attack points.");
    if (name == "hp") return tr("A Digimon card's hit points.");
    if (name == "points") return tr("What the card adds to its colour's energy.");
    if (name == "level") return tr("A Digimon card's level, 2 to 5 in the original cards.");
    if (name == "rank") return tr("Its place by strength, 1 is the strongest.");
    if (name == "comboCard") return tr("The card three or more of this one make (0 for none).");
    if (name == "price") return tr("What the card shop charges. The game's own default for a card is 1; the disc's cards are priced in the card_prices table.");
    if (name == "effect.condition") return tr("An option card's effect: when it applies (a code of the game's card battle).");
    if (name == "effect.playCondition") return tr("An option card's effect: when it may be played (a code of the game's card battle).");
    if (name == "effect.message") return tr("An option card's effect: the message it shows (a code of the game's card battle).");
    if (name == "effect.target") return tr("An option card's effect: what it targets (a code of the game's card battle).");
    return "";
}

// "the log lines of a function": what it wrote on stderr while it ran.
std::string captureStderr(void (*fn)()) {
    std::fflush(stderr);
    std::FILE *tmp = std::tmpfile();
    const int saved = DW3_DUP(2);
    if (tmp == nullptr || saved < 0) {
        fn();
        if (tmp != nullptr) std::fclose(tmp);
        return "";
    }
    DW3_DUP2(DW3_FILENO(tmp), 2);
    fn();
    std::fflush(stderr);
    DW3_DUP2(saved, 2);
    DW3_CLOSE(saved);
    std::string out;
    std::rewind(tmp);
    char buf[1024];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, tmp)) > 0) out.append(buf, n);
    std::fclose(tmp);
    return out;
}

void loadItems() { itemExtLoad(); }
void loadTechs() { techExtLoad(); }
void loadCards() { cardExtLoad(); }

// Writes <file> as {"format": ..., <other members>, "new": {<entries>}} with entry `key` replaced by `entry` (added when missing; text at depth 2).
bool composeContentText(const std::string &srcText, bool exists, const std::string &name, ContentType t, const std::string &key, const std::string &entry, bool erase, std::string &result, std::string &why) {
    ExtJson j = ExtJson();
    bool parsed = false;
    if (exists) {
        if (extJsonParse(reinterpret_cast<const uint8_t *>(srcText.data()), srcText.size(), &j) != 0) {
            why = trf("%s is not valid JSON; fix it first", name.c_str());
            return false;
        }
        parsed = true;
    }
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool first = true;
    if (!parsed || extJsonGet(&j, "format") == nullptr) {
        extJsonPutKey(&b, 1, first, "format");
        extJsonPutString(&b, formatOf(t));
        first = false;
    }
    for (int i = 0; parsed && i < j.n; i++) {
        if (std::strcmp(j.keys[i], "new") == 0) continue;
        extJsonPutKey(&b, 1, first, j.keys[i]);
        extJsonPutValue(&b, &j.v[i], 1);
        first = false;
    }
    extJsonPutKey(&b, 1, first, "new");
    extJsonBufPut(&b, "{");
    const ExtJson *nw = parsed ? extJsonGet(&j, "new") : nullptr;
    bool firstEntry = true, replaced = false;
    for (int i = 0; nw != nullptr && nw->t == 2 && i < nw->n; i++) {
        if (erase && key == nw->keys[i]) { // W36a: the entry goes, the others stay
            replaced = true;
            continue;
        }
        extJsonPutKey(&b, 2, firstEntry, nw->keys[i]);
        if (key == nw->keys[i]) {
            extJsonBufPut(&b, entry.c_str());
            replaced = true;
        } else {
            extJsonPutValue(&b, &nw->v[i], 2);
        }
        firstEntry = false;
    }
    if (!replaced && !erase) {
        extJsonPutKey(&b, 2, firstEntry, key.c_str());
        extJsonBufPut(&b, entry.c_str());
        firstEntry = false;
    }
    extJsonPutClose(&b, 1, !firstEntry, '}');
    extJsonPutClose(&b, 0, 1, '}');
    extJsonBufPut(&b, "\n");
    const bool bad = b.failed != 0;
    const std::string out = bad || b.data == nullptr ? "" : b.data;
    extJsonBufFree(&b);
    if (parsed) extJsonFree(&j);
    if (bad) {
        why = tr("out of memory");
        return false;
    }
    result = out;
    return true;
}

// A file is replaced whole or not at all: the new bytes go to a temporary file beside it, then a rename puts them in place.
bool writeFileAtomic(const fs::path &file, const std::string &text, std::string &why) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    const fs::path tmp = file.string() + ".studio-tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << text;
        f.close();
        if (!f.good()) {
            fs::remove(tmp, ec);
            why = trf("could not write %s", file.string().c_str());
            return false;
        }
    }
    fs::rename(tmp, file, ec);
    if (ec) {
        fs::remove(tmp, ec);
        why = trf("could not write %s", file.string().c_str());
        return false;
    }
    return true;
}

bool writeContentFile(const fs::path &file, ContentType t, const std::string &key, const std::string &entry, std::string &why, bool erase = false) {
    std::error_code ec;
    const bool exists = fs::exists(file, ec);
    std::string out;
    if (!composeContentText(exists ? readFile(file) : std::string(), exists, file.string(), t, key, entry, erase, out, why)) return false;
    return writeFileAtomic(file, out, why);
}

// Writes a card's card.json (the whole file is the entry), making cards/<key>/ when missing.
bool writeCardFile(const fs::path &file, const std::string &entry, std::string &why) {
    return writeFileAtomic(file, entry + "\n", why);
}

// Does the JSON value name `name` anywhere (a string equal to it, in a list or an object)?
bool mentions(const ExtJson *v, const std::string &name) {
    if (v->t == 1) return v->str != nullptr && name == v->str;
    for (int i = 0; (v->t == 2 || v->t == 4) && i < v->n; i++)
        if (mentions(&v->v[i], name)) return true;
    return false;
}

} // namespace

int recordOriginalNamed(ContentType type, const std::string &name) { return originalNamed(type, name); }
std::string recordReadFile(const std::string &path) { return readFile(path); }
std::string recordDataDir() { return dataDir(); }
std::string recordModDir(const std::string &mod, std::string *kind) { return modDirOf(mod, kind); }
std::string recordCaptureStderr(void (*fn)()) { return captureStderr(fn); }
bool recordWriteContentEntry(const std::string &file, ContentType type, const std::string &key, const std::string &entry, std::string &why) {
    return writeContentFile(fs::path(file), type, key, entry, why);
}
bool recordRemoveContentEntry(const std::string &file, ContentType type, const std::string &key, std::string &why) {
    std::error_code ec;
    if (!fs::exists(fs::path(file), ec)) return true; // nothing to remove from
    return writeContentFile(fs::path(file), type, key, "", why, true);
}
bool recordWriteWholeFile(const std::string &file, const std::string &text, std::string &why) { return writeCardFile(fs::path(file), text, why); }
bool recordContentFileText(const std::string &srcText, bool exists, ContentType type, const std::string &key, const std::string &entry, bool erase, std::string &out, std::string &why) {
    return composeContentText(srcText, exists, "the content file", type, key, entry, erase, out, why);
}

bool recordWriteFilesAtomic(const std::vector<std::pair<std::string, std::string>> &files, std::string &why) {
    std::error_code ec;
    std::vector<std::string> before(files.size());
    std::vector<bool> existed(files.size(), false), replaced(files.size(), false);
    auto tmpOf = [&](size_t i) { return fs::path(files[i].first + ".studio-new"); };
    auto dropTemps = [&]() {
        for (size_t i = 0; i < files.size(); i++) fs::remove(tmpOf(i), ec);
    };
    // 1. nothing is touched when a file cannot be replaced: a read-only file is refused before any write
    for (size_t i = 0; i < files.size(); i++) {
        const fs::path f = files[i].first;
        existed[i] = fs::exists(f, ec);
        if (!existed[i]) continue;
        if (!fs::is_regular_file(f, ec) || (fs::status(f, ec).permissions() & fs::perms::owner_write) == fs::perms::none) {
            why = trf("%s is read-only: nothing was changed", f.string().c_str());
            return false;
        }
        before[i] = readFile(f);
    }
    // 2. every new text goes to a temporary file beside its file
    for (size_t i = 0; i < files.size(); i++) {
        std::ofstream o(tmpOf(i), std::ios::binary | std::ios::trunc);
        o << files[i].second;
        o.close();
        if (!o.good()) {
            dropTemps();
            why = trf("could not write %s: nothing was changed", files[i].first.c_str());
            return false;
        }
        if (existed[i]) fs::permissions(tmpOf(i), fs::status(files[i].first, ec).permissions(), ec);
    }
    // 3. the renames; a failure puts the files already replaced back from their originals
    for (size_t i = 0; i < files.size(); i++) {
        fs::rename(tmpOf(i), files[i].first, ec);
        if (!ec) {
            replaced[i] = true;
            continue;
        }
        const std::string msg = ec.message();
        std::string left;
        for (size_t k = 0; k < i; k++) {
            if (!replaced[k]) continue;
            std::string w2;
            bool back = true;
            if (existed[k]) back = writeFileAtomic(fs::path(files[k].first), before[k], w2);
            else fs::remove(files[k].first, ec);
            if (!back) left += " " + files[k].first;
        }
        dropTemps();
        why = trf("could not replace %s: %s", files[i].first.c_str(), msg.c_str());
        if (!left.empty()) why += " " + trf("and these could not be put back:%s", left.c_str());
        return false;
    }
    return true;
}

// ---- languages ----

const char *recordLangCode(int lang) { return lang >= 0 && lang < kTextLangCount ? kTextLangs[lang] : ""; }

std::string recordLangLabel(int lang) {
    switch (lang) {
    case 0: return std::string(tr("English")) + " (eng)";
    case 1: return std::string(tr("Spanish, Spain")) + " (spa)";
    case 2: return std::string(tr("Spanish, Latin America")) + " (es-419)";
    case 3: return std::string(tr("French")) + " (fra)";
    case 4: return std::string(tr("Italian")) + " (ita)";
    case 5: return std::string(tr("German")) + " (ger)";
    }
    return "";
}

namespace {

// The enemies whose first technique (BattleTableEntry.techs[0], "1" in an enemy's "techs" of content/digimon.json) is
// each technique id. SKLNAM holds only "a" for most of them because the game never names them: an enemy's normal attack
// is announced as "Attack!" (MFIGHT 8, first_tech.c); SKLNAM is read for it only in the last battle (enemy_attack.c).
// Read again when the exported file changes (File > Export the game's data...).
const std::map<int, std::vector<std::string>> &enemyFirstTechUsers() {
    static std::map<int, std::vector<std::string>> users;
    static std::string seenPath;
    static fs::file_time_type seenTime{};
    const fs::path file = fs::path(dataDir()) / "content" / "digimon.json";
    std::error_code ec;
    const fs::file_time_type time = fs::last_write_time(file, ec);
    if (ec) {
        users.clear();
        seenPath.clear();
        return users;
    }
    if (file.string() == seenPath && time == seenTime) return users;
    seenPath = file.string();
    seenTime = time;
    users.clear();
    const std::string text = readFile(file);
    ExtJson j;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return users;
    const ExtJson *entries = extJsonGet(&j, "entries");
    for (int i = 0; entries != nullptr && entries->t == 2 && i < entries->n; i++) {
        const ExtJson *e = &entries->v[i];
        if (strMember(e, "kind") == "partner") continue;
        const ExtJson *techs = extJsonGet(e, "techs");
        const ExtJson *first = techs != nullptr ? extJsonGet(techs, "1") : nullptr;
        if (first == nullptr || first->t != 1 || first->str == nullptr) continue;
        const std::string ref = first->str;
        if (ref.rfind("dw3:tech/", 0) != 0) continue;
        const std::string name = strMember(e, "eng");
        if (!name.empty()) users[std::atoi(ref.c_str() + 9)].push_back(name);
    }
    extJsonFree(&j);
    return users;
}

} // namespace

bool recordEnemyNormalAttack(int id) {
    const auto &users = enemyFirstTechUsers();
    const auto it = users.find(id);
    return it != users.end() && !it->second.empty();
}

namespace {

// The original techniques the game names "a" (SKLNAM holds one letter for them): the normal and enemy attacks, which the battle menu's "Attack" covers; the
// others are the "Techniques" of its tech menu. Read again when the exported file changes.
const std::set<int> &attackIds() {
    static std::set<int> ids;
    static std::string seenPath;
    static fs::file_time_type seenTime{};
    const fs::path file = fs::path(dataDir()) / "content" / "techs.json";
    std::error_code ec;
    const fs::file_time_type time = fs::last_write_time(file, ec);
    if (ec) {
        ids.clear();
        seenPath.clear();
        return ids;
    }
    if (file.string() == seenPath && time == seenTime) return ids;
    seenPath = file.string();
    seenTime = time;
    ids.clear();
    const std::string text = readFile(file);
    ExtJson j;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return ids;
    const ExtJson *entries = extJsonGet(&j, "entries");
    for (int i = 0; entries != nullptr && entries->t == 2 && i < entries->n; i++) {
        const ExtJson *e = &entries->v[i];
        const std::string key = entries->keys[i];
        if (key.rfind("dw3:tech/", 0) == 0 && strMember(e, "eng").size() < 2) ids.insert(std::atoi(key.c_str() + 9));
    }
    extJsonFree(&j);
    return ids;
}

// DIGIMON_DATA row -> skills[0]: each partner form's basic attack (first_tech.c). The table is compiled into the port (digimon_access.h); skills sits at
// offset 0x1C of a row (game_state.h DigimonData), read by offset because the Studio does not include the engine's headers.
extern "C" const void *pcDigimonRef(int row);
const std::map<int, int> &basicAttackRows() {
    static std::map<int, int> rows; // tech id -> DIGIMON_DATA row + 1
    if (!rows.empty()) return rows;
    for (int r = 0; r < 52; r++) {
        const unsigned char *d = static_cast<const unsigned char *>(pcDigimonRef(r));
        if (d == nullptr) continue;
        const int tech = d[0x1C] | (d[0x1D] << 8);
        if (tech >= 1 && tech <= 52) rows[tech] = r + 1;
    }
    return rows;
}

} // namespace

std::string recordFieldPlain(ContentType type, const std::string &name) {
    const std::string p = type == ContentType::Card ? cardPlain(name) : plainOf(name);
    return p == name ? "" : p;
}

bool recordIsAttack(int id) { return attackIds().count(id) != 0; }

std::string recordPlainFallback(ContentType type, int id) {
    if (type == ContentType::Card) return trf("Card %d (no name in the game)", id);
    if (type == ContentType::Digimon) return trf("Digimon %d (no name in the game)", id);
    if (type == ContentType::Item) return trf("Item %d (no name in the game)", id);
    // An attack: the game names it "a" and never shows the name (the battle menu's "Attack"). Named by who uses it.
    if (id == 438) return tr("Galacticmon's technique 3 (final form)"); // enemy_turn.c:450-470
    if (id == 129 || id == 130) return trf("Unused drain (%d)", id);   // script 6, effect 8: no Digimon row, no code uses them
    const auto &basic = basicAttackRows();
    const auto row = basic.find(id);
    if (row != basic.end()) { // a partner form's skills[0]
        const std::string form = mechFormName(row->second);
        if (!form.empty()) return trf("Basic attack of %s", form.c_str());
    }
    const auto &users = enemyFirstTechUsers();
    const auto it = users.find(id);
    if (it == users.end() || it->second.empty()) return trf("Unused attack (%d)", id);
    std::string who = it->second[0];
    if (it->second.size() > 1) who += " +" + std::to_string(it->second.size() - 1);
    return trf("Attack of %s", who.c_str());
}

bool recordFieldHasNames(ContentType type, const std::string &field) {
    if (type == ContentType::Digimon) return field == "family"; // a Digimon's family by name too (mechFamilyLabel)
    return type == ContentType::Tech && (field == "element" || field == "icon" || field == "kind" || field == "effect" || field == "family" || field == "scriptStage" ||
                                         field == "scriptEffect" || field == "scriptSound");
}

namespace {
// The named techniques that use each value of scriptEffect (the exported reference), in the order of the file.
const std::map<long, std::vector<std::string>> &effectUsers() {
    static std::map<long, std::vector<std::string>> users;
    static std::string seen;
    const std::string file = (fs::path(dataDir()) / "content" / "techs.json").string();
    if (seen == file && !users.empty()) return users;
    seen = file;
    users.clear();
    const std::string text = readFile(file);
    ExtJson j;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return users;
    const ExtJson *entries = extJsonGet(&j, "entries");
    for (int i = 0; entries != nullptr && entries->t == 2 && i < entries->n; i++) {
        const ExtJson *e = &entries->v[i], *v = extJsonGet(e, "scriptEffect");
        const std::string name = strMember(e, "eng");
        if (v != nullptr && v->t == 0 && name.size() >= 2) users[static_cast<long>(v->num)].push_back(name);
    }
    extJsonFree(&j);
    return users;
}
} // namespace

// scriptStage, scriptEffect and scriptSound: the stage (an arena of FILE_FIGHT_STAGES) is 33 + element * 3 (+1 when the element power is high) for an element
// technique (counterattack.c); the effect is an effect sheet, named by the techniques that use it; the sound is an entry of FIGHTSTG_battleSounds, named as the
// sound test names it.
std::string recordScriptValueName(const std::string &field, long v) {
    if (v == 0 && field != "scriptSound") return tr("None");
    if (field == "scriptStage") return mechArenaName(v);
    if (field == "scriptSound") {
        const std::string n = techSoundFileName(static_cast<int>(v));
        return n.empty() ? trf("Sound %ld", v) : trf("Sound %s (%ld)", n.c_str(), v);
    }
    const auto &users = effectUsers();
    const auto it = users.find(v);
    if (it == users.end() || it->second.empty()) return trf("Effect %ld", v);
    if (it->second.size() > 6) return trf("Effect %ld: shared by %d techniques", v, static_cast<int>(it->second.size()));
    std::string who = it->second[0];
    if (it->second.size() > 1) who += " +" + std::to_string(it->second.size() - 1);
    return trf("Effect %ld: %s", v, who.c_str());
}

// battle.h 36-43 and 249-271, tech_action.c:699-716, tech_screen.c:116, damage.c:48-58.
std::string recordValueName(ContentType type, const std::string &field, long v) {
    if (!recordFieldHasNames(type, field)) return "";
    if (type == ContentType::Digimon) return mechFamilyLabel(static_cast<int>(v));
    if (field == "scriptStage" || field == "scriptEffect" || field == "scriptSound") return recordScriptValueName(field, v);
    const std::string inferred = std::string(" ") + tr("(inferred)");
    if (field == "element") return v < 2 ? tr("None") : v <= 8 ? mechElementName(static_cast<int>(v) - 2) : "";
    if (field == "family") return mechFamilyLabel(static_cast<int>(v));
    if (field == "icon") { // the technique's type: which formula and which menu icon it uses
        switch (v) {
        case 2: return tr("Physical");
        case 3: return tr("Magic");
        case 4: return tr("Item or healing");
        case 5: return tr("Support");
        case 6: return tr("Field (raises the field's element)");
        default: return "";
        }
    }
    if (field == "kind") { // only the field menu reads it: 3 asks for a partner, any other value takes the whole team
        switch (v) {
        case 1: return tr("Field") + inferred;
        case 2: return tr("Attack or effect") + inferred;
        case 3: return tr("One partner");
        case 4: return tr("Whole side") + inferred;
        default: return "";
        }
    }
    if (v < 2) return tr("None");
    const std::string guess = inferred;
    switch (v) { // "effect": battle.h TECH_EFFECT_*; the ones with no constant are named by the techniques that use them
    case 2: return tr("Poison");
    case 3: return tr("Paralysis");
    case 4: return tr("Confusion");
    case 5: return tr("Sleep");
    case 6: return tr("Knock-out");
    case 7: return tr("Not read by any game code");
    case 8: return tr("HP drain");
    case 9: return tr("Multiple hits");
    case 10: return tr("Only the enemy that lists it first");
    case 11: return tr("Critical hit");
    case 12: return tr("Steal an item");
    case 13: return tr("Cannot switch or run away");
    case 14: return tr("Cannot digivolve");
    case 15: return tr("Heal HP") + guess;
    case 16: return tr("Self-recovery") + guess;
    case 17: return tr("Cure poison") + guess;
    case 18: return tr("Cure paralysis") + guess;
    case 19: return tr("Cure confusion") + guess;
    case 20: return tr("Cure every status") + guess;
    case 21: return tr("Revive") + guess;
    case 22: return tr("Raise attack") + guess;
    case 23: return tr("Raise defense") + guess;
    case 24: return tr("Raise speed") + guess;
    case 25: return tr("Soul charge") + guess;
    case 26: return tr("Lower attack");
    case 27: return tr("Lower defense");
    case 28: return tr("Lower speed") + guess;
    case 29: return tr("MP drain");
    case 30: return tr("Heal the enemy") + guess;
    case 31: return tr("Two magic hits");
    case 32: return tr("Raise one status");
    case 33: return tr("Raise each status");
    case 34: return tr("Raise every status");
    case 35: return tr("Ends the battle");
    case 36: return tr("Restore the side") + guess;
    default: return "";
    }
}

// ---- RecordDoc ----

void RecordDoc::buildFields() {
    if (type_ == ContentType::Digimon) {
        buildFieldsDigimon();
        return;
    }
    // keep what the mod already gave when the base changes
    std::map<std::string, std::pair<char, long>> kept;
    for (size_t i = 0; i < fields_.size(); i++) kept[fields_[i].name] = {set_[i], value_[i]};
    fields_.clear();
    orig_.clear();
    value_.clear();
    set_.clear();
    for (int i = 0; i < fieldCount(type_); i++) {
        RecordField f;
        if (type_ == ContentType::Card) {
            const char *name = nullptr;
            cardExtFieldAt(i, &name, &f.lo, &f.hi);
            f.name = name;
            if (f.name == "effect.like") continue; // its own row (the effect copied from an original option card)
        } else if (type_ == ContentType::Item) {
            const char *name = nullptr;
            itemExtFieldAt(i, &name, &f.lo, &f.hi);
            f.name = name;
        } else {
            TechExtFieldInfo info;
            techExtFieldAt(i, &info);
            f.name = info.name;
            f.lo = info.lo;
            f.hi = info.hi;
            f.fromOriginals = info.onlyOriginalValues != 0;
            if (f.fromOriginals) {
                long vals[256];
                const int n = techExtFieldValues(info.name, vals, 256);
                f.allowed.assign(vals, vals + n);
            }
        }
        long o = 0;
        if (!fieldOfId(type_, baseId_, f.name, o)) continue; // an effect field of an item that is not usable
        f.plain = type_ == ContentType::Card ? cardPlain(f.name) : plainOf(f.name);
        f.note = type_ == ContentType::Card ? cardNote(f.name) : noteOf(f.name);
        const auto k = kept.find(f.name);
        fields_.push_back(f);
        orig_.push_back(o);
        set_.push_back(k != kept.end() ? k->second.first : 0);
        value_.push_back(k != kept.end() ? k->second.second : o);
    }
    loader_.assign(fields_.size(), 0);
}

const char *RecordDoc::textKey(int kind) const {
    if (kind == 1) return "description";
    return type_ == ContentType::Card || type_ == ContentType::Digimon ? "title" : "name";
}

bool RecordDoc::open(const std::string &mod, ContentType type, const std::string &key, const ContentIndex *names, std::string &why) {
    close();
    if (type != ContentType::Item && type != ContentType::Tech && type != ContentType::Card && type != ContentType::Digimon) {
        why = tr("only items, techniques, cards and Digimon have this form");
        return false;
    }
    if (type == ContentType::Card) ensureCardBase();
    type_ = type;
    names_ = names;
    mod_ = mod;
    key_ = key;
    if (type == ContentType::Digimon) return openDigimon(why);
    if (mod.empty()) { // an original: its number is in the name
        baseId_ = originalNamed(type, key);
        if (!inRange(type, baseId_)) {
            why = trf("%s is not an original %s", key.c_str(), nounOf(type));
            return false;
        }
        buildFields();
        for (int l = 0; l < kRecordLangs; l++) {
            text_[0][l] = gameText(type, 0, l, baseId_);
            text_[1][l] = gameText(type, 1, l, baseId_);
        }
        open_ = true;
        snapshot_ = entryText();
        return true;
    }
    const std::string prefix = mod + ":";
    if (key.rfind(prefix, 0) != 0) {
        why = trf("%s is not an entry of %s", key.c_str(), mod.c_str());
        return false;
    }
    short_ = key.substr(prefix.size());
    const std::string dir = modDirOf(mod);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    const bool card = type == ContentType::Card;
    file_ = card ? (fs::path(dir) / "cards" / short_ / "card.json").string() : (fs::path(dir) / "content" / fileOf(type)).string();
    const std::string text = readFile(file_);
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) {
        why = trf("%s is not valid JSON", file_.c_str());
        return false;
    }
    const ExtJson *nw = card ? nullptr : extJsonGet(&j, "new");
    const ExtJson *e = card ? &j : (nw != nullptr ? extJsonGet(nw, short_.c_str()) : nullptr);
    if (e == nullptr || e->t != 2) {
        extJsonFree(&j);
        why = trf("%s has no entry %s", file_.c_str(), short_.c_str());
        return false;
    }
    baseId_ = baseOf(e, type);
    if (!inRange(type, baseId_)) {
        extJsonFree(&j);
        why = trf("%s has no valid base: an original %s, by its name or its number", key.c_str(), nounOf(type));
        return false;
    }
    buildFields();
    std::vector<std::string> notes;
    const auto notAccepted = [&](const std::string &what) { notes.push_back(trf("\"%s\" in the file is not accepted by the game and is left out when you save", what.c_str())); };
    for (int i = 0; i < e->n; i++) {
        const std::string k = e->keys[i];
        const ExtJson &v = e->v[i];
        if (k == "base") continue;
        if (card && k == "format") {
            format_ = v.t == 1 && v.str != nullptr ? v.str : "";
            continue;
        }
        if (card && k == "name") {
            name_ = v.t == 1 && v.str != nullptr ? v.str : "";
            continue;
        }
        if (k == textKey(0) || k == textKey(1)) {
            for (int l = 0; l < kRecordLangs; l++) text_[k == textKey(0) ? 0 : 1][l] = strMember(&v, recordLangCode(l));
            continue;
        }
        if (card && k == "effect" && v.t == 2) {
            for (int c = 0; c < v.n; c++) {
                const std::string ek = v.keys[c];
                const ExtJson &ev = v.v[c];
                const int f = fieldOf("effect." + ek);
                if (ek == "like") {
                    int id = ev.t == 0 && extWhole(ev.num, 1, 100000) ? static_cast<int>(ev.num) : (ev.t == 1 && ev.str != nullptr ? originalNamed(type, ev.str) : -1);
                    if (id > 0 && fieldCheck(type, "effect.like", id)) like_ = id;
                    else notAccepted("effect.like");
                } else if (ek == "script") {
                    std::vector<long> steps;
                    bool ok = ev.t == 4;
                    for (int q = 0; ok && q < ev.n; q++) {
                        ok = ev.v[q].t == 0;
                        if (ok) steps.push_back(static_cast<long>(ev.v[q].num));
                    }
                    char w[160];
                    if (ok && cardExtScriptCheck(steps.data(), static_cast<int>(steps.size()), w, sizeof w)) {
                        scriptSet_ = true;
                        script_ = steps;
                    } else {
                        notAccepted("effect.script");
                    }
                } else if (f >= 0 && ev.t == 0 && fieldCheck(type, "effect." + ek, ev.num)) {
                    set_[static_cast<size_t>(f)] = 1;
                    value_[static_cast<size_t>(f)] = static_cast<long>(ev.num);
                } else {
                    notAccepted("effect." + ek);
                }
            }
            continue;
        }
        const bool effectBlock = k == "effect" && type == ContentType::Item && v.t == 2;
        if (effectBlock) {
            for (int c = 0; c < v.n; c++) {
                const int f = fieldOf(std::string("effect.") + v.keys[c]);
                if (f >= 0 && v.v[c].t == 0 && fieldCheck(type, fields_[static_cast<size_t>(f)].name, v.v[c].num)) {
                    set_[static_cast<size_t>(f)] = 1;
                    value_[static_cast<size_t>(f)] = static_cast<long>(v.v[c].num);
                } else {
                    notes.push_back(trf("\"effect\": \"%s\" in the file is not accepted by the game and is left out when you save", v.keys[c]));
                }
            }
            continue;
        }
        const int f = fieldOf(k);
        if (f >= 0 && v.t == 0 && fieldCheck(type, k, v.num)) {
            set_[static_cast<size_t>(f)] = 1;
            value_[static_cast<size_t>(f)] = static_cast<long>(v.num);
            continue;
        }
        if (f >= 0 || k == "effect") {
            notAccepted(k);
            continue;
        }
        ExtJsonBuf b;
        std::memset(&b, 0, sizeof b);
        extJsonPutValue(&b, &v, card ? 1 : 3);
        extra_.push_back({k, b.data != nullptr ? b.data : ""});
        extJsonBufFree(&b);
    }
    extJsonFree(&j);
    open_ = true;
    snapshot_ = entryText();
    problems_ = notes;
    return true;
}

void RecordDoc::close() {
    *this = RecordDoc();
}

std::string RecordDoc::title() const {
    return !text_[0][0].empty() ? text_[0][0] : key_;
}

std::string RecordDoc::baseName() const {
    if (names_ != nullptr) {
        const ContentEntry *e = contentAt(*names_, type_, "", std::string("dw3:") + kindWord(type_) + "/" + std::to_string(baseId_));
        if (e != nullptr) return e->title;
    }
    return recordPlainFallback(type_, baseId_);
}

bool RecordDoc::setBase(int id, std::string &why) {
    if (!editable() || !inRange(type_, id)) {
        why = baseRule(type_);
        return false;
    }
    baseId_ = id;
    buildFields();
    return true;
}

int RecordDoc::fieldOf(const std::string &name) const {
    for (size_t i = 0; i < fields_.size(); i++)
        if (fields_[i].name == name) return static_cast<int>(i);
    return -1;
}

std::string RecordDoc::editText(int f) const { return set_[static_cast<size_t>(f)] ? std::to_string(value_[static_cast<size_t>(f)]) : ""; }

long RecordDoc::result(int f) const { return set_[static_cast<size_t>(f)] ? value_[static_cast<size_t>(f)] : orig_[static_cast<size_t>(f)]; }

bool RecordDoc::setField(int f, const std::string &text, std::string &why) {
    char nullptr_why[200];
    if (!editable()) {
        why = tr("this is an original of the game: read-only");
        return false;
    }
    const size_t i = static_cast<size_t>(f);
    std::string t = text;
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (t.empty()) {
        set_[i] = 0;
        return true;
    }
    const RecordField &fd = fields_[i];
    bool digits = t.size() <= 9;
    for (char c : t) digits = digits && std::isdigit(static_cast<unsigned char>(c));
    const double v = digits ? std::atof(t.c_str()) : -1.0;
    const bool digi = type_ == ContentType::Digimon;
    if (!digits || !(digi ? digimonExtFieldCheck(partner_ ? 1 : 0, fd.name.c_str(), v, nullptr_why, sizeof nullptr_why) != 0 : fieldCheck(type_, fd.name, v))) {
        if (!digits || v < static_cast<double>(fd.lo) || v > static_cast<double>(fd.hi)) why = trf("a whole number from %ld to %ld", fd.lo, fd.hi);
        else if (digi) why = trf("%ld is not a value any original %s has: pick one from the list", static_cast<long>(v), partner_ ? tr("partner form") : tr("enemy"));
        else why = trf("%ld is not a value any original technique uses: pick one from the list", static_cast<long>(v));
        return false;
    }
    set_[i] = 1;
    value_[i] = static_cast<long>(v);
    return true;
}

void RecordDoc::revertField(int f) { set_[static_cast<size_t>(f)] = 0; }

void RecordDoc::setText(int kind, int lang, const std::string &s) {
    if (editable() && kind >= 0 && kind < 2 && lang >= 0 && lang < kRecordLangs) text_[kind][lang] = s;
}

std::string RecordDoc::originalText(int kind, int lang) const { return gameText(type_, kind, lang, baseId_); }

RecordFit RecordDoc::fit(int lang) const {
    RecordFit r;
    r.budget = kDescriptionBudget;
    const std::string &d = text_[1][lang];
    r.fits = true;
    if (d.empty()) {
        r.checked = true;
        return r;
    }
    TrOptions o;
    if (!trEngineMetrics(&o)) return r;
    char *raw = tcUglify(d.c_str());
    uint8_t *enc = nullptr;
    size_t el = 0;
    char err[200];
    if (raw != nullptr && tcEncode(raw, &enc, &el, err, sizeof err) == 0) r.px = trMaxLine(&o, enc, el);
    else r.px = -1;
    std::free(raw);
    std::free(enc);
    if (r.px < 0) return r; // a character the game's font has no glyph for
    // the text layer's own fit (what the game shows): its metrics are the same table, set up once
    if (!tdReflowActive()) {
        static const char layout[] = "{\"format\": \"layout-v1\", \"files\": {\"ITMINF\": {\"maxWidthPx\": 280, \"maxLines\": 1}}}";
        tdReflowConfigure(layout, sizeof layout - 1, nullptr);
    }
    char shown[512];
    const int rc = tdFitLine(d.c_str(), kDescriptionBudget, shown, sizeof shown);
    r.checked = rc >= 0;
    r.fits = rc <= 0;
    if (rc == 1) r.shown = shown;
    return r;
}

std::vector<std::string> RecordDoc::textProblems() const {
    std::vector<std::string> out;
    for (int l = 0; l < kRecordLangs && type_ != ContentType::Digimon; l++) { // a Digimon's texts have no one-line box (DIGNAM and DIGINF are not reflowed)
        const RecordFit f = fit(l);
        if (f.checked && !f.fits) out.push_back(trf("The %s description is wider than the box (%d of %d px); the game shows \"%s\".", recordLangCode(l), f.px, f.budget, f.shown.c_str()));
    }
    if (editable() && !changesOriginal_ && text_[0][0].empty()) out.push_back(tr("The English name is required: the game rejects the whole record without it."));
    return out;
}

std::string RecordDoc::entryText() const {
    if (type_ == ContentType::Digimon) return entryTextDigimon();
    const bool card = type_ == ContentType::Card;
    const int D = card ? 1 : 3; // depth of the entry's members: a card is a file of its own, an item or technique an entry of "new"
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    extJsonBufPut(&b, "{");
    bool first = true;
    if (card) {
        extJsonPutKey(&b, D, first, "format");
        extJsonPutString(&b, formatOf(type_));
        first = false;
        extJsonPutKey(&b, D, first, "name");
        extJsonPutString(&b, (name_.empty() ? short_ : name_).c_str());
    }
    extJsonPutKey(&b, D, first && !card, "base");
    extJsonPutString(&b, (std::string("dw3:") + kindWord(type_) + "/" + std::to_string(baseId_)).c_str());
    bool effectOpen = false;
    for (size_t i = 0; i < fields_.size(); i++) {
        if (!set_[i] || fields_[i].name.rfind("effect.", 0) == 0) continue;
        extJsonPutKey(&b, D, false, fields_[i].name.c_str());
        extJsonPutNumber(&b, static_cast<double>(value_[i]));
    }
    const auto openEffect = [&]() {
        if (effectOpen) return;
        extJsonPutKey(&b, D, false, "effect");
        extJsonBufPut(&b, "{");
    };
    bool firstEffect = true;
    const auto effectKey = [&](const char *name) {
        openEffect();
        extJsonPutKey(&b, D + 1, firstEffect, name);
        firstEffect = false;
        effectOpen = true;
    };
    if (card && like_ > 0) { // first: the other effect fields override it (card_ext.c)
        effectKey("like");
        extJsonPutString(&b, (std::string("dw3:card/") + std::to_string(like_)).c_str());
    }
    for (size_t i = 0; i < fields_.size(); i++) {
        if (!set_[i] || fields_[i].name.rfind("effect.", 0) != 0) continue;
        effectKey(fields_[i].name.c_str() + 7);
        extJsonPutNumber(&b, static_cast<double>(value_[i]));
    }
    if (card && scriptSet_) {
        effectKey("script");
        extJsonBufPut(&b, "[");
        for (size_t i = 0; i < script_.size(); i++) {
            if (i > 0) extJsonBufPut(&b, ", ");
            extJsonPutNumber(&b, static_cast<double>(script_[i]));
        }
        extJsonBufPut(&b, "]");
    }
    if (effectOpen) extJsonPutClose(&b, D, 1, '}');
    for (int kind = 0; kind < 2; kind++) {
        bool any = false;
        for (int l = 0; l < kRecordLangs; l++) any = any || !text_[kind][l].empty();
        if (!any) continue;
        extJsonPutKey(&b, D, false, textKey(kind));
        extJsonBufPut(&b, "{");
        bool firstText = true;
        for (int l = 0; l < kRecordLangs; l++) {
            if (text_[kind][l].empty()) continue;
            extJsonPutKey(&b, D + 1, firstText, recordLangCode(l));
            extJsonPutString(&b, text_[kind][l].c_str());
            firstText = false;
        }
        extJsonPutClose(&b, D, 1, '}');
    }
    for (const Raw &r : extra_) {
        extJsonPutKey(&b, D, false, r.key.c_str());
        extJsonBufPut(&b, r.text.c_str());
    }
    extJsonPutClose(&b, D - 1, 1, '}');
    const std::string out = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

bool RecordDoc::changed() const { return editable() && entryText() != snapshot_; }

bool RecordDoc::writeFile(std::string &why) const {
    if (type_ == ContentType::Card || type_ == ContentType::Digimon) return writeCardFile(file_, entryText(), why);
    return writeContentFile(file_, type_, short_, entryText(), why);
}

void RecordDoc::verify() {
    if (type_ == ContentType::Digimon) {
        verifyDigimon();
        return;
    }
    checked_ = true;
    loaded_ = false;
    faceAccepted_ = false;
    problems_.clear();
    loaderScript_.clear();
    const bool card = type_ == ContentType::Card;
    const bool item = type_ == ContentType::Item;
    std::string log = captureStderr(card ? loadCards : item ? loadItems : loadTechs);
    const int id = card ? cardExtIdOf(key_.c_str()) : item ? itemExtIdOf(key_.c_str()) : techExtIdOf(key_.c_str());
    if (id >= 0) {
        loaded_ = true;
        for (size_t f = 0; f < fields_.size(); f++) {
            long v = 0;
            fieldOfId(type_, id, fields_[f].name, v);
            loader_[f] = v;
        }
        if (card) {
            long steps[64];
            const int n = cardExtScriptOf(id, steps, 64);
            loaderScript_.assign(steps, steps + n);
            // the face: the loader's picture is the mod's face.png when it took it (the Studio's base has no art of its own, so a face the loader read is all pixels)
            const unsigned char *img = cardExtImageBytes(id);
            const std::string png = readFile(facePath());
            PngImage pi{};
            char w[96];
            if (img != nullptr && !png.empty() && pngReadIndexed(reinterpret_cast<const uint8_t *>(png.data()), png.size(), &pi, w, sizeof w) == 0) {
                faceAccepted_ = pi.w == 32 && pi.h == 32 && std::memcmp(img + 12 + 8 + 0x20C + 12, pi.px, 1024) == 0;
                pngImageFree(&pi);
            }
        }
    }
    if (card) cardExtReset();
    else if (item) itemExtReset();
    else techExtReset();
    std::istringstream in(log);
    for (std::string line; std::getline(in, line);)
        if (line.find("\"" + key_ + "\"") != std::string::npos || (id < 0 && line.find(file_) != std::string::npos)) problems_.push_back(line);
    if (id < 0 && problems_.empty()) problems_.push_back(tr("The game did not load this record: the mod is turned off or is not a content mod (kind \"content\" in its mod.json)."));
}

bool RecordDoc::save(std::string &why) {
    if (!editable()) {
        why = tr("this is an original of the game: read-only");
        return false;
    }
    if (text_[0][0].empty() && !changesOriginal_) {
        why = tr("The English name is required: the game rejects the whole record without it.");
        return false;
    }
    if (!writeFile(why)) return false;
    snapshot_ = entryText();
    verify();
    return true;
}

// ---- cards ----

namespace {

std::string joinSteps(const std::vector<long> &v) {
    std::string out;
    for (size_t i = 0; i < v.size(); i++) out += (i ? ", " : "") + std::to_string(v[i]);
    return out;
}

} // namespace

bool RecordDoc::setLike(const std::string &text, std::string &why) {
    if (!editable() || type_ != ContentType::Card) return false;
    std::string t = text;
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (t.empty() || t == "0") {
        like_ = 0;
        return true;
    }
    bool digits = t.size() <= 9;
    for (char c : t) digits = digits && std::isdigit(static_cast<unsigned char>(c));
    char w[160];
    if (!digits || !cardExtFieldCheck("effect.like", std::atof(t.c_str()), w, sizeof w)) {
        why = trf("an original option card, 1 to %d", cardExtEffectMax());
        return false;
    }
    like_ = std::atol(t.c_str());
    return true;
}

std::string RecordDoc::scriptText() const { return scriptSet_ ? joinSteps(script_) : ""; }

std::string RecordDoc::originalScriptText() const {
    long steps[64];
    const int n = cardExtScriptOf(baseId_, steps, 64);
    return joinSteps(std::vector<long>(steps, steps + n));
}

std::string RecordDoc::resultScriptText() const {
    if (scriptSet_) return joinSteps(script_);
    long steps[64];
    const int n = like_ > 0 ? cardExtScriptOf(static_cast<int>(like_), steps, 64) : cardExtScriptOf(baseId_, steps, 64);
    return joinSteps(std::vector<long>(steps, steps + n));
}

bool RecordDoc::setScript(const std::string &text, std::string &why) {
    if (!editable() || type_ != ContentType::Card) return false;
    std::vector<long> steps;
    std::string cur;
    bool any = false, bad = false;
    for (size_t i = 0; i <= text.size(); i++) {
        const char c = i < text.size() ? text[i] : ',';
        if (std::isdigit(static_cast<unsigned char>(c))) {
            cur += c;
            any = true;
        } else if (c == ',' || c == ' ' || c == ';') {
            if (!cur.empty()) {
                steps.push_back(cur.size() > 9 ? 1000000 : std::atol(cur.c_str()));
                cur.clear();
            }
        } else {
            bad = true;
        }
    }
    if (!any && !bad) { // empty: the mod stops giving a script
        scriptSet_ = false;
        script_.clear();
        return true;
    }
    char w[160];
    if (bad || !cardExtScriptCheck(steps.data(), static_cast<int>(steps.size()), w, sizeof w)) {
        why = tr("a list of numbers, at most 39 steps, each 1 to 174, like 3, 7");
        return false;
    }
    scriptSet_ = true;
    script_ = steps;
    return true;
}

std::string RecordDoc::loaderScriptText() const { return joinSteps(loaderScript_); }

std::string RecordDoc::facePath() const {
    if (!editable() || type_ != ContentType::Card) return "";
    return (fs::path(file_).parent_path() / "face.png").string();
}

bool RecordDoc::hasFace() const {
    std::error_code ec;
    const std::string p = facePath();
    return !p.empty() && fs::exists(p, ec);
}

std::string RecordDoc::originalFacePath() const {
    char name[16];
    std::snprintf(name, sizeof name, "c%03d", baseId_);
    return (fs::path(dataDir()) / "cards" / name / "face.png").string();
}

bool RecordDoc::saveFace(const CardFace &face, std::string &why) {
    if (!editable() || type_ != ContentType::Card) {
        why = tr("this is an original of the game: read-only");
        return false;
    }
    std::vector<uint8_t> png;
    if (!cardFaceEncodePng(face, png, why)) return false;
    std::error_code ec;
    fs::create_directories(fs::path(file_).parent_path(), ec);
    std::ofstream f(facePath(), std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
    f.close();
    if (!f.good()) {
        why = trf("could not write %s", facePath().c_str());
        return false;
    }
    verify();
    return true;
}

std::vector<RecordDoc::TableRef> RecordDoc::tableRefs() const {
    std::vector<TableRef> out;
    if (!editable() || type_ != ContentType::Card) return out;
    const std::string dir = modDirOf(mod_);
    for (const char *table : {"card_shop_stock", "card_pack_slots", "card_opponents", "default_deck"}) {
        const std::string text = readFile(fs::path(dir) / "tables" / (std::string(table) + ".json"));
        ExtJson j = ExtJson();
        if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) continue;
        const ExtJson *rows = extJsonGet(&j, "rows");
        for (int i = 0; rows != nullptr && (rows->t == 2) && i < rows->n; i++)
            if (mentions(&rows->v[i], key_)) out.push_back({table, rows->keys[i]});
        extJsonFree(&j);
    }
    return out;
}

std::vector<RecordBase> recordBaseChoices(const ContentIndex &ix, ContentType type, const std::string &query) {
    std::vector<std::string> words;
    std::istringstream in(lower(query));
    for (std::string w; in >> w;) words.push_back(w);
    std::vector<RecordBase> out;
    for (int i : contentGroup(ix, "", type)) {
        const ContentEntry &e = ix.entries[static_cast<size_t>(i)];
        RecordBase b;
        b.id = originalNamed(type, e.key);
        b.title = e.title;
        b.detail = e.detail;
        b.top = e.itemTop;
        b.type = e.itemType;
        b.attack = e.attack;
        const std::string hay = lower(std::to_string(b.id) + " " + b.title + " " + b.detail + (b.top >= 0 ? " " + itemGroupSearch(ItemGroup{b.top, b.type, 0}) : ""));
        bool all = true;
        for (const std::string &w : words) all = all && hay.find(w) != std::string::npos;
        if (b.id > 0 && all && (type != ContentType::Digimon || recordDigimonBase(b.id))) out.push_back(b);
    }
    std::sort(out.begin(), out.end(), [](const RecordBase &a, const RecordBase &b) { return a.attack != b.attack ? !a.attack : a.id < b.id; });
    return out;
}

// ---- New... ----

namespace {

std::string humanise(const std::string &key) {
    std::string out;
    for (char c : key) out += (c == '-' || c == '_') ? ' ' : c;
    if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

bool keyTaken(const std::string &file, const std::string &key) {
    if (fs::path(file).filename() == "card.json" || fs::path(file).filename() == "digimon.json") return fs::exists(fs::path(file).parent_path().parent_path() / key);
    const std::string text = readFile(file);
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return false;
    const ExtJson *nw = extJsonGet(&j, "new");
    const bool taken = nw != nullptr && extJsonGet(nw, key.c_str()) != nullptr;
    extJsonFree(&j);
    return taken;
}

} // namespace

bool recordCreate(const std::string &mod, ContentType type, int baseId, const std::string &key, std::string &why) {
    if (type != ContentType::Item && type != ContentType::Tech && type != ContentType::Card && type != ContentType::Digimon) {
        why = tr("only items, techniques, cards and Digimon have this form");
        return false;
    }
    std::string kind;
    const std::string dir = modDirOf(mod, &kind);
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    if (kind != "content") {
        why = trf("%s is not a content mod: set \"kind\": \"content\" in its mod.json to add items, techniques or cards", mod.c_str());
        return false;
    }
    if (!extValidKey(key.c_str())) {
        why = tr("the key uses a to z, 0 to 9, - and _ (1 to 48 characters)");
        return false;
    }
    if (!inRange(type, baseId)) {
        why = baseRule(type);
        return false;
    }
    const bool card = type == ContentType::Card || type == ContentType::Digimon; // a folder with a file of its own
    if (type == ContentType::Card && cardExtKeyIsOriginal(key.c_str())) {
        why = tr("a key of c and three digits is an original card's picture folder, never a new card: pick another key");
        return false;
    }
    if (type == ContentType::Digimon && digimonExtKeyIsOriginal(key.c_str())) {
        why = tr("a key of d and three digits is an original Digimon's folder (it changes that Digimon), never a new one: pick another key");
        return false;
    }
    const fs::path file = type == ContentType::Digimon ? fs::path(dir) / "digimon" / key / "digimon.json" : card ? fs::path(dir) / "cards" / key / "card.json" : fs::path(dir) / "content" / fileOf(type);
    if (keyTaken(file.string(), key)) {
        why = card ? trf("cards/%s already exists in %s", key.c_str(), mod.c_str()) : trf("%s already has an entry called %s", fileOf(type), key.c_str());
        return false;
    }
    ExtJsonBuf b;
    std::memset(&b, 0, sizeof b);
    const int D = card ? 1 : 3;
    extJsonBufPut(&b, "{");
    if (card) {
        extJsonPutKey(&b, D, true, "format");
        extJsonPutString(&b, formatOf(type));
        extJsonPutKey(&b, D, false, "name");
        extJsonPutString(&b, key.c_str());
    }
    extJsonPutKey(&b, D, !card, "base");
    extJsonPutString(&b, (std::string("dw3:") + kindWord(type) + "/" + std::to_string(baseId)).c_str());
    extJsonPutKey(&b, D, false, card ? "title" : "name");
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, D + 1, true, "eng");
    extJsonPutString(&b, humanise(key).c_str());
    extJsonPutClose(&b, D, 1, '}');
    extJsonPutClose(&b, D - 1, 1, '}');
    const std::string entry = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    if (card) return writeCardFile(file, entry, why);
    return writeContentFile(file, type, key, entry, why);
}

std::string recordSuggestKey(const std::string &mod, ContentType type, const std::string &baseName, int baseId) {
    std::string slug;
    if (baseName.find("(no name") == std::string::npos) {
        for (char c : lower(baseName)) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
            if (ok) slug += c;
            else if (!slug.empty() && slug.back() != '-') slug += '-';
        }
        while (!slug.empty() && slug.back() == '-') slug.pop_back();
    }
    if (slug.empty()) slug = std::string("new-") + kindWord(type) + "-" + std::to_string(baseId);
    if (slug.size() > 40) slug.resize(40);
    const std::string dir = modDirOf(mod);
    const std::string file = dir.empty() ? "" : (type == ContentType::Digimon ? (fs::path(dir) / "digimon" / "x" / "digimon.json") : type == ContentType::Card ? (fs::path(dir) / "cards" / "x" / "card.json") : (fs::path(dir) / "content" / fileOf(type))).string();
    std::string key = slug;
    for (int n = 2; !file.empty() && keyTaken(file, key) && n < 100; n++) key = slug + "-" + std::to_string(n);
    return key;
}
