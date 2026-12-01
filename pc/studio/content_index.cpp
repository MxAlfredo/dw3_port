// The content index; see content_index.h.
#include "content_index.h"
#include "content_named.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "i18n.h"
#include "table_labels.h"
#include "icons.h"
#include "item_groups.h"
#include "model_doc.h"
#include "records_model.h"
#include "stage_browser.h"
#include "emotes.h"
#include "catalogue.h"
#include "game_texts.h"
#include "previews.h"
#include "purposes.h"
#include "theme.h"

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool readJson(const fs::path &p, ExtJson &out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    return extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out) == 0;
}

// The string member `key` of an object ("" when absent or not a string); for {"eng": ...} objects pass the object and "eng".
std::string strOf(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

bool numOf(const ExtJson *o, const char *key, long &out) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    if (v == nullptr || v->t != 0) return false;
    out = static_cast<long>(v->num);
    return true;
}

// The English text of a {"eng": ..., "es-419": ...} member.
std::string engOf(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return strOf(v, "eng");
}

std::vector<std::string> subdirs(const fs::path &dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec) && it->path().filename().string()[0] != '.') out.push_back(it->path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> filesWith(const fs::path &dir, const char *ext) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && it->path().extension() == ext) out.push_back(it->path().stem().string());
    std::sort(out.begin(), out.end());
    return out;
}

int countFiles(const fs::path &dir, const char *ext, const char *prefix = "") {
    int n = 0;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (it->is_regular_file(ec) && it->path().extension() == ext && name.rfind(prefix, 0) == 0) n++;
    }
    return n;
}

// "mod:key" and an original's "dw3:item/18" resolve to a name through this map; filled from the originals first.
struct Builder {
    ContentIndex &ix;
    std::map<std::string, std::string> names; // "dw3:digimon/3" -> "Agumon"
    std::map<std::string, std::string> itemBase; // a mod's item (full key) -> its base as the mod writes it

    void add(ContentType t, const std::string &source, ContentOrigin o, const std::string &key, const std::string &title, const std::string &detail,
             const std::string &path, bool folder, const std::string &file = "", const std::string &container = "", const std::string &member = "") {
        ContentEntry e;
        e.type = t;
        e.source = source;
        e.origin = o;
        e.key = key;
        e.title = title.empty() ? key : title;
        e.detail = detail;
        e.path = path;
        e.isFolder = folder;
        e.file = file;
        e.container = container;
        e.member = member;
        e.search = lower(key + " " + e.title + " " + detail + " " + (source.empty() ? "original" : source));
        ix.entries.push_back(std::move(e));
    }
    std::string nameOf(const std::string &ref) const {
        auto it = names.find(ref);
        return it != names.end() ? it->second : ref;
    }
};

std::string basedOn(const Builder &b, const ExtJson *obj) {
    const ExtJson *base = obj != nullptr ? extJsonGet(obj, "base") : nullptr;
    std::string ref;
    if (base != nullptr && base->t == 1 && base->str != nullptr) ref = base->str;
    else if (base != nullptr && base->t == 0) ref = std::to_string(static_cast<long>(base->num));
    return ref.empty() ? "" : trf("based on %s", b.nameOf(ref).c_str());
}

// The item added last takes its group (item_groups.h): the words of the group join its search text, so "weapons" finds every weapon.
void setEntryGroup(ContentEntry &e, const ItemGroup &g);

void setItemGroup(Builder &b, const ItemGroup &g) {
    if (!g.ok() || b.ix.entries.empty()) return;
    setEntryGroup(b.ix.entries.back(), g);
}

void setEntryGroup(ContentEntry &e, const ItemGroup &g) {
    e.itemTop = g.top;
    e.itemType = g.type;
    e.search += " " + itemGroupSearch(g);
}

std::string join(const std::string &a, const std::string &b) { return a.empty() ? b : b.empty() ? a : a + ", " + b; }

// A text file's stem on disk is the language prefix and the file's base in lower case ("esdmg200": "es" + DMG200): what the file is for in the UI language,
// else the stem as it is.
std::string textTitle(const std::string &stem) {
    const int file = gameTextFileOf(stem.size() > 2 ? stem.substr(2) : "");
    return file >= 0 ? gameTextTitle(gameTextBase(file)) : stem;
}

// "item_prices" -> "Item prices": the table's own name in words, nothing more is claimed.
std::string tableTitle(const std::string &name) {
    std::string t = name;
    for (char &c : t)
        if (c == '_') c = ' ';
    if (!t.empty()) t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0])));
    return t;
}

// An original sprite folder: the character it shows ("Leomon (p047leom)"), what it is when the character table proves it, and the picture. Without a proven name the
// row keeps the folder and says only what the file is.
void originalSprite(Builder &b, const fs::path &data, const std::string &name) {
    const fs::path dir = data / "sprites" / name;
    SpriteIdentity id;
    const bool known = spriteIdentity(catalogue(), name, id);
    std::string kind = tr("field sprite");
    if (known && id.from == CharacterEntry::NameFrom::PartnerSprite) kind = tr("partner field sprite");
    std::string title = name;
    if (known && !id.name.empty()) title = id.name + " (" + name + ")";
    else if (known) kind += ", " + std::string(tr("no name proven"));
    b.add(ContentType::Art, "", ContentOrigin::Original, name, title, kind + ", " + trf("%d frames", countFiles(dir, ".png")), dir.string(), true);
    b.ix.entries.back().thumb = known && !id.thumbPng.empty() ? id.thumbPng : spriteDirThumb(dir.string());
}

// The original reference list data/content/<kind>.json: {"entries": {"dw3:item/1": {"eng": "...", ...}}}.
void originalContent(Builder &b, const fs::path &data, const char *file, ContentType t) {
    ExtJson j = ExtJson();
    const fs::path path = data / "content" / file;
    if (!readJson(path, j)) return;
    const ExtJson *e = extJsonGet(&j, "entries");
    for (int i = 0; e != nullptr && e->t == 2 && i < e->n; i++) {
        const ExtJson *o = &e->v[i];
        std::string name = strOf(o, "eng");
        long a = 0, c = 0;
        // The game's own text file holds a placeholder letter ("a") for 244 of the 443 techniques (SKLNAM, the same in every language): they have no name
        // in the game, so say that in plain words (the key stays searchable).
        if (name.size() < 2) {
            name.clear();
            if ((t == ContentType::Tech || t == ContentType::Item) && numOf(o, "id", a)) name = recordPlainFallback(t, static_cast<int>(a));
        }
        std::string detail;
        switch (t) {
        case ContentType::Digimon: {
            const std::string kind = strOf(o, "kind");
            detail = kind == "partner" ? tr("partner form") : tr("enemy");
            if (numOf(o, "hp", a)) detail = join(detail, trf("HP %ld", a));
            break;
        }
        case ContentType::Tech:
            if (numOf(o, "mp", a)) detail = trf("MP %ld", a);
            if (numOf(o, "power", c)) detail = join(detail, trf("power %ld", c));
            break;
        case ContentType::Item:
            if (numOf(o, "price", a)) detail = trf("price %ld", a);
            break;
        case ContentType::Card:
            if (numOf(o, "ap", a)) detail = trf("AP %ld", a);
            if (numOf(o, "hp", c)) detail = join(detail, trf("HP %ld", c));
            break;
        default: break;
        }
        if (!name.empty()) b.names[e->keys[i]] = name;
        b.add(t, "", ContentOrigin::Original, e->keys[i], name, detail, path.string(), false, path.string(), "entries", e->keys[i]);
        if (t == ContentType::Item) setItemGroup(b, itemGroupOfRef(e->keys[i]));
        if (t == ContentType::Tech && numOf(o, "id", a) && recordIsAttack(static_cast<int>(a))) b.ix.entries.back().attack = true;
    }
    extJsonFree(&j);
}

void originalTables(Builder &b, const fs::path &data) {
    for (const std::string &name : filesWith(data / "tables", ".json")) {
        if (name == "manifest") continue;
        const fs::path path = data / "tables" / (name + ".json");
        ExtJson j = ExtJson();
        std::string detail;
        if (readJson(path, j)) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            if (rows != nullptr && (rows->t == 2 || rows->t == 4)) detail = trf("%d rows", rows->n);
            extJsonFree(&j);
        }
        b.add(ContentType::Table, "", ContentOrigin::Original, name, tableTitle(name), join(name, detail), path.string(), false, path.string());
    }
}

bool isOriginalKey(const std::string &name, char letter);

void originalFolders(Builder &b, const fs::path &data) {
    for (const std::string &name : subdirs(data / "partners")) // one bundle per original partner (docs/modding/README.en.md 6.2f)
        b.add(ContentType::Partner, "", ContentOrigin::Original, name, std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])))) + name.substr(1),
              tr("original partner"), (data / "partners" / name).string(), true);
    for (const std::string &name : subdirs(data / "sprites")) originalSprite(b, data, name);
    for (const std::string &name : subdirs(data / "menus")) {
        const char *purpose = menuScreenPurpose(name.c_str());
        b.add(ContentType::Art, "", ContentOrigin::Original, "menus/" + name, purpose != nullptr ? std::string(purpose) : name,
              purpose != nullptr ? name + ", " + tr("menu screen") : name + ", " + tr("menu screen") + " (" + tr("use not proven") + ")", (data / "menus" / name).string(), true);
        b.ix.entries.back().thumb = previewFirstPng((data / "menus" / name).string()); // W28: the screen's first exported piece
    }
    { // every original card's picture on its own row, named by the card (the aggregate "Card faces" row hid them)
        std::error_code ec;
        for (const std::string &d : subdirs(data / "cards")) {
            const fs::path face = data / "cards" / d / "face.png";
            if (!isOriginalKey(d, 'c') || !fs::exists(face, ec)) continue;
            const std::string card = b.nameOf("dw3:card/" + std::to_string(std::atoi(d.c_str() + 1)));
            b.add(ContentType::Art, "", ContentOrigin::Original, "cards/" + d, card == "dw3:card/" + std::to_string(std::atoi(d.c_str() + 1)) ? d : card, d + ", " + tr("card face"),
                  (data / "cards" / d).string(), true);
            b.ix.entries.back().thumb = face.string();
        }
    }
    for (const std::string &name : filesWith(data / "text" / "eng", ".json")) {
        int n = 0;
        for (const std::string &l : subdirs(data / "text"))
            if (fs::exists(data / "text" / l / (name + ".json"))) n++;
        b.add(ContentType::Text, "", ContentOrigin::Original, name, textTitle(name), name + ", " + trf("%d languages", n), (data / "text" / "eng" / (name + ".json")).string(), false,
              (data / "text" / "eng" / (name + ".json")).string());
    }
    for (const std::string &name : subdirs(data / "digimon")) { // the exported model of each fighter: d<nnn>/model/model.json
        std::error_code ec;
        if (!isOriginalKey(name, 'd') || !fs::exists(data / "digimon" / name / "model" / "model.json", ec)) continue;
        const int id = std::atoi(name.c_str() + 1);
        b.add(ContentType::Model, "", ContentOrigin::Original, "dw3:model/" + std::to_string(id), b.nameOf("dw3:digimon/" + std::to_string(id)), tr("original model"),
              (data / "digimon" / name / "model").string(), true, (data / "digimon" / name / "model" / "model.json").string());
    }
    for (const std::string &name : subdirs(data / "audio")) {
        const char *purpose = audioBankPurpose(name.c_str());
        b.add(ContentType::Audio, "", ContentOrigin::Original, name, purpose != nullptr ? std::string(purpose) + " (" + name + ")" : name,
              trf("%d samples", countFiles(data / "audio" / name, ".wav", "vag_")) + ", " + trf("%d songs", countFiles(data / "audio" / name, ".mid")) +
                  (purpose != nullptr ? "" : std::string(", ") + tr("use not proven")),
              (data / "audio" / name).string(), true);
    }
}

bool isOriginalKey(const std::string &name, char letter) { // s330, c012, d383: a letter and three digits (reserved for the originals)
    return name.size() == 4 && name[0] == letter && std::isdigit(static_cast<unsigned char>(name[1])) && std::isdigit(static_cast<unsigned char>(name[2])) &&
           std::isdigit(static_cast<unsigned char>(name[3]));
}

// content/<kind>.json of a mod: {"new": {"<key>": {...}}}.
void modContent(Builder &b, const ModsReport *r, const char *file, ContentType t) {
    ExtJson j = ExtJson();
    const fs::path path = fs::path(r->dir) / "content" / file;
    if (!readJson(path, j)) return;
    const ExtJson *nw = extJsonGet(&j, "new");
    for (int i = 0; nw != nullptr && nw->t == 2 && i < nw->n; i++) {
        const ExtJson *o = &nw->v[i];
        std::string title = engOf(o, "name"), detail;
        long a = 0, c = 0;
        if (t == ContentType::Tech) {
            if (numOf(o, "mp", a)) detail = trf("MP %ld", a);
            if (numOf(o, "power", c)) detail = join(detail, trf("power %ld", c));
        } else if (t == ContentType::Item) {
            if (numOf(o, "price", a)) detail = trf("price %ld", a);
        } else if (t == ContentType::Partner) { // teams
            const ExtJson *p = extJsonGet(o, "partners");
            detail = tr("team") + (p != nullptr && p->t == 4 ? ", " + trf("%d partners", p->n) : "");
        }
        if (t != ContentType::Partner) detail = join(detail, basedOn(b, o));
        const std::string key = std::string(r->name) + ":" + nw->keys[i];
        b.add(t, r->name, ContentOrigin::Own, key, title, detail, path.string(), false, path.string(), "new", nw->keys[i]);
        if (t == ContentType::Item) { // a mod's item is in its base's group (the loader copies the base, kind and type included): set once every mod is read
            const ExtJson *base = extJsonGet(o, "base");
            if (base != nullptr && base->t == 1 && base->str != nullptr) b.itemBase[key] = base->str;
            else if (base != nullptr && base->t == 0) b.itemBase[key] = std::to_string(static_cast<long>(base->num));
        }
    }
    extJsonFree(&j);
}

// The "Main character" part entries of a source: the balloons, the satellite and the player's sprite (World Editor W12). `dir` is the mod's folder, empty for the game.
void characterEntries(Builder &b, const std::string &source, ContentOrigin origin, const fs::path &dir) {
    std::vector<EmoteUse> uses;
    if (!dir.empty()) uses = emoteUsesOfMod(dir.string());
    int balloons = 0, flashes = 0;
    for (const EmoteUse &u : uses) {
        if (u.kind <= 1) balloons++;
        else flashes++;
    }
    const auto count = [&](int n) { return n == 0 ? std::string(tr("no use in this mod's stages yet")) : n == 1 ? std::string(tr("1 use in this mod's stages")) : trf("%d uses in this mod's stages", n); };
    const std::string where = dir.empty() ? std::string() : dir.string();
    b.add(ContentType::Character, source, origin, "emotes", tr("Emotes and balloons"), dir.empty() ? std::string(tr("the pictures that float over a head")) : count(balloons), where, !dir.empty());
    b.add(ContentType::Character, source, origin, "satellite", tr("The satellite"), dir.empty() ? std::string(tr("the spark that follows the player")) : count(flashes), where, !dir.empty());
    b.add(ContentType::Character, source, origin, "player-sprite", tr("The player's sprite"), tr("the pictures the player is drawn with"), where, !dir.empty());
}

void modEntries(Builder &b, const ModsReport *r, const StageBrowser &sb, int modIndex, const fs::path &data) {
    const fs::path dir = r->dir;
    // stages: new ones and the patches of original stages
    if (modIndex < static_cast<int>(sb.stagesOfMod.size()))
        for (const std::string &st : sb.stagesOfMod[modIndex])
            b.add(ContentType::Stage, r->name, ContentOrigin::Own, st, st, tr("new stage"), (dir / "stages" / st).string(), true, (dir / "stages" / st / "stage.json").string());
    if (modIndex < static_cast<int>(sb.patchesOfMod.size()))
        for (const std::string &st : sb.patchesOfMod[modIndex]) {
            std::string title = st;
            for (const OriginalStage &o : sb.originals)
                if (o.name == st && !o.title.empty()) title = st + " " + o.title;
            b.add(ContentType::Stage, r->name, ContentOrigin::Changed, st, title, tr("patch of an original stage"), (dir / "stages" / st).string(), true,
                  (dir / "stages" / st / "stage.json").string());
        }
    // Digimon: d<nnn> changes an original one, any other folder is a new one
    for (const std::string &name : subdirs(dir / "digimon")) {
        const fs::path file = dir / "digimon" / name / "digimon.json";
        ExtJson j = ExtJson();
        const bool ok = readJson(file, j);
        const bool changes = isOriginalKey(name, 'd');
        std::string title = ok ? engOf(&j, "title") : "", detail;
        if (changes) {
            const std::string ref = "dw3:digimon/" + std::to_string(std::atoi(name.c_str() + 1));
            title = b.nameOf(ref);
            detail = tr("changes an original Digimon");
        } else if (ok) {
            detail = basedOn(b, &j);
        }
        b.add(ContentType::Digimon, r->name, changes ? ContentOrigin::Changed : ContentOrigin::Own, std::string(r->name) + ":" + name, title.empty() ? name : title,
              detail, (dir / "digimon" / name).string(), true, ok ? file.string() : "");
        if (ok) extJsonFree(&j);
    }
    // partners: partner.json makes a new one; art alone replaces an original partner's pictures
    for (const std::string &name : subdirs(dir / "partners")) {
        const fs::path file = dir / "partners" / name / "partner.json";
        ExtJson j = ExtJson();
        const bool ok = readJson(file, j);
        if (ok) {
            const std::string title = engOf(&j, "title");
            b.add(ContentType::Partner, r->name, ContentOrigin::Own, std::string(r->name) + ":" + name, title.empty() ? name : title, tr("new partner") + (basedOn(b, &j).empty() ? "" : ", " + basedOn(b, &j)),
                  (dir / "partners" / name).string(), true, file.string());
            extJsonFree(&j);
        } else {
            b.add(ContentType::Partner, r->name, ContentOrigin::Changed, std::string(r->name) + ":" + name, name, tr("replaces the art of an original partner"),
                  (dir / "partners" / name).string(), true);
        }
    }
    modContent(b, r, "teams.json", ContentType::Partner);
    { // DNA pairs (content/dna.json, W33b): listed under Partners, each record an entry that opens the mod's "DNA pairs" window
        ExtJson dj = ExtJson();
        const fs::path dpath = dir / "content" / "dna.json";
        if (readJson(dpath, dj)) {
            const ExtJson *pairs = extJsonGet(&dj, "pairs");
            for (int i = 0; pairs != nullptr && pairs->t == 2 && i < pairs->n; i++) {
                auto word = [&](const char *k) { // the name the browser knows for the reference (an original's), else the key after the colon
                    const ExtJson *v = extJsonGet(&pairs->v[i], k);
                    const std::string full = v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
                    const auto known = b.names.find(full);
                    if (known != b.names.end() && !known->second.empty()) return known->second;
                    return full.substr(full.find(':') == std::string::npos ? 0 : full.find(':') + 1);
                };
                const std::string out = word("digimon");
                b.add(ContentType::Partner, r->name, ContentOrigin::Own, std::string(r->name) + ":" + pairs->keys[i], std::string(tr("DNA")) + ": " + word("a") + " + " + word("b"),
                      std::string(tr("DNA pair")) + ", " + word("tech") + (out.empty() ? "" : " -> " + out), dpath.string(), false, dpath.string(), "pairs", pairs->keys[i]);
            }
            extJsonFree(&dj);
        }
    }
    modContent(b, r, "techs.json", ContentType::Tech);
    modContent(b, r, "items.json", ContentType::Item);
    // cards: c<nnn> is an original card's picture, any other folder a new card
    for (const std::string &name : subdirs(dir / "cards")) {
        const fs::path file = dir / "cards" / name / "card.json";
        ExtJson j = ExtJson();
        const bool ok = readJson(file, j);
        const bool changes = isOriginalKey(name, 'c');
        std::string title = ok ? engOf(&j, "title") : "";
        std::string detail;
        if (changes) {
            title = b.nameOf("dw3:card/" + std::to_string(std::atoi(name.c_str() + 1)));
            detail = tr("replaces the picture of an original card");
        } else if (ok) {
            detail = basedOn(b, &j);
        }
        b.add(ContentType::Card, r->name, changes ? ContentOrigin::Changed : ContentOrigin::Own, std::string(r->name) + ":" + name, title.empty() ? name : title, detail,
              (dir / "cards" / name).string(), true, ok ? file.string() : "");
        if (ok) extJsonFree(&j);
    }
    // tables: every file is a patch of the game's table of that name (a name the game has no table for is listed as the mod's own)
    for (const std::string &name : filesWith(dir / "tables", ".json")) {
        const fs::path file = dir / "tables" / (name + ".json");
        std::error_code ec;
        const bool original = fs::exists(data / "tables" / (name + ".json"), ec);
        ExtJson j = ExtJson();
        std::string detail = original ? tr("patch of an original table") : tr("table of the mod");
        if (readJson(file, j)) {
            const ExtJson *rows = extJsonGet(&j, "rows");
            if (rows != nullptr && (rows->t == 2 || rows->t == 4)) detail = join(detail, trf("%d rows", rows->n));
            extJsonFree(&j);
        }
        b.add(ContentType::Table, r->name, original ? ContentOrigin::Changed : ContentOrigin::Own, name, tableTitle(name), join(name, detail), file.string(), false, file.string());
    }
    // art: sprites, menu pieces, loose images
    for (const std::string &name : subdirs(dir / "sprites")) {
        std::error_code ec;
        const bool original = fs::exists(data / "sprites" / name, ec);
        b.add(ContentType::Art, r->name, original ? ContentOrigin::Changed : ContentOrigin::Own, name, name,
              std::string(original ? tr("recolours an original sprite") : tr("new sprite")) + ", " + trf("%d frames", countFiles(dir / "sprites" / name, ".png")),
              (dir / "sprites" / name).string(), true);
        b.ix.entries.back().thumb = spriteDirThumb((dir / "sprites" / name).string());
    }
    for (const std::string &name : subdirs(dir / "menus")) {
        const char *purpose = menuScreenPurpose(name.c_str());
        b.add(ContentType::Art, r->name, ContentOrigin::Changed, "menus/" + name, purpose != nullptr ? std::string(purpose) : name,
              purpose != nullptr ? name + ", " + tr("menu screen") : name + ", " + tr("menu screen") + " (" + tr("use not proven") + ")", (dir / "menus" / name).string(), true);
        b.ix.entries.back().thumb = previewFirstPng((dir / "menus" / name).string());
    }
    for (const std::string &name : subdirs(dir / "images"))
        b.add(ContentType::Art, r->name, ContentOrigin::Changed, "images/" + name, name, tr("loose images"), (dir / "images" / name).string(), true);
    // texts: one entry per file name, with the languages the mod writes it in
    std::map<std::string, std::string> langsOf;
    for (const std::string &lang : subdirs(dir / "text"))
        for (const std::string &name : filesWith(dir / "text" / lang, ".json")) langsOf[name] = join(langsOf[name], lang);
    for (const auto &kv : langsOf) {
        std::error_code ec;
        const bool original = fs::exists(data / "text" / "eng" / (kv.first + ".json"), ec);
        const std::string lang = kv.second.substr(0, kv.second.find(','));
        const fs::path file = dir / "text" / lang / (kv.first + ".json");
        b.add(ContentType::Text, r->name, original ? ContentOrigin::Changed : ContentOrigin::Own, kv.first, textTitle(kv.first), join(kv.first, kv.second), file.string(), false, file.string());
    }
    // 3D models: digimon/<key>/model/model.json (docs/modding/README.en.md 8.2)
    for (const std::string &key : subdirs(dir / "digimon")) {
        ModelDonors donors;
        if (!isOriginalKey(key, 'd') && modelDonorsOf(dir.string(), key, donors)) { // a "model" field: the model of an original fighter, by reference (the folder is not read)
            ExtJson dj = ExtJson();
            std::string title;
            if (readJson(dir / "digimon" / key / "digimon.json", dj)) {
                title = engOf(&dj, "title");
                extJsonFree(&dj);
            }
            std::string detail = trf("model of %s, by reference", b.nameOf("dw3:digimon/" + std::to_string(donors.model)).c_str());
            if (donors.motions >= 0 && donors.motions != donors.model) detail += ", " + trf("motions of %s", b.nameOf("dw3:digimon/" + std::to_string(donors.motions)).c_str());
            b.add(ContentType::Model, r->name, ContentOrigin::Own, kModelRefPrefix + key, title.empty() ? key : title, detail, (dir / "digimon" / key).string(), true,
                  (dir / "digimon" / key / "digimon.json").string());
            continue;
        }
        const fs::path file = dir / "digimon" / key / "model" / "model.json";
        ExtJson j = ExtJson();
        if (!readJson(file, j)) continue;
        const ExtJson *from = extJsonGet(&j, "from");
        const std::string detail = from != nullptr && from->t == 1 && from->str != nullptr ? trf("own model, starts from %s", from->str) : std::string(tr("own model, glTF and PNG"));
        extJsonFree(&j);
        b.add(ContentType::Model, r->name, ContentOrigin::Own, key, key, detail, (dir / "digimon" / key / "model").string(), true, file.string());
    }
    // audio: a bank folder replaces samples or songs of the original bank of that name
    for (const std::string &name : subdirs(dir / "audio")) {
        std::error_code ec;
        const bool original = fs::exists(data / "audio" / name, ec);
        const char *purpose = audioBankPurpose(name.c_str());
        b.add(ContentType::Audio, r->name, original ? ContentOrigin::Changed : ContentOrigin::Own, name, purpose != nullptr ? std::string(purpose) + " (" + name + ")" : name,
              trf("%d samples", countFiles(dir / "audio" / name, ".wav", "vag_")) + ", " + trf("%d songs", countFiles(dir / "audio" / name, ".wav", "seq_")),
              (dir / "audio" / name).string(), true);
    }
    characterEntries(b, r->name, ContentOrigin::Own, dir);
}

std::string groupKey(const std::string &source, ContentType t) { return source + "\n" + std::to_string(static_cast<int>(t)); }

// Flattens an object into rows: numbers and words as they are, a nested object or list on one line.
std::string flat(const ExtJson *v, int depth) {
    char buf[64];
    switch (v->t) {
    case 0:
        if (v->num == static_cast<double>(static_cast<long long>(v->num))) std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(v->num));
        else std::snprintf(buf, sizeof buf, "%g", v->num);
        return buf;
    case 1: return v->str != nullptr ? v->str : "";
    case 3: return v->str != nullptr && std::strcmp(v->str, "null") == 0 ? "-" : (v->num != 0 ? tr("yes") : tr("no"));
    case 2: {
        std::string out;
        for (int i = 0; i < v->n; i++) {
            if (!out.empty()) out += ", ";
            out += std::string(v->keys[i]) + " " + (depth < 2 ? flat(&v->v[i], depth + 1) : "...");
        }
        return out;
    }
    default: {
        std::string out;
        for (int i = 0; i < v->n; i++) out += (i ? ", " : "") + (depth < 2 ? flat(&v->v[i], depth + 1) : std::string("..."));
        return out;
    }
    }
}

// "hpGrowth" -> "hp growth", "sell_price" -> "sell price", "eng" -> "name".
std::string plainLabel(const std::string &key) {
    if (key == "eng") return tr("name");
    if (key == "mp") return tr("MP cost");
    if (key == "hp") return tr("HP");
    if (key == "ap") return tr("AP");
    if (key == "base") return tr("based on");
    if (key == "price") return tr("price");
    if (key == "sellPrice") return tr("sell price");
    if (key == "power") return tr("power");
    std::string out;
    for (size_t i = 0; i < key.size(); i++) {
        const char c = key[i];
        if (c == '_') out += ' ';
        else if (std::isupper(static_cast<unsigned char>(c)) && i > 0) {
            out += ' ';
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else out += c;
    }
    return out;
}

} // namespace

const char *contentTypeName(ContentType t) {
    switch (t) {
    case ContentType::Stage: return tr("Stages");
    case ContentType::Digimon: return tr("Digimon");
    case ContentType::Partner: return tr("Partners");
    case ContentType::Tech: return tr("Techniques");
    case ContentType::Item: return tr("Items");
    case ContentType::Card: return tr("Cards");
    case ContentType::Table: return tr("Tables");
    case ContentType::Art: return tr("Art");
    case ContentType::Text: return tr("Texts");
    case ContentType::Audio: return tr("Audio");
    case ContentType::Model: return tr("3D models");
    case ContentType::Character: return tr("Main character");
    }
    return "";
}

const char *contentTypeNoun(ContentType t) {
    switch (t) {
    case ContentType::Stage: return tr("stage");
    case ContentType::Digimon: return tr("Digimon");
    case ContentType::Partner: return tr("partner");
    case ContentType::Tech: return tr("technique");
    case ContentType::Item: return tr("item");
    case ContentType::Card: return tr("card");
    case ContentType::Table: return tr("table");
    case ContentType::Art: return tr("picture");
    case ContentType::Text: return tr("text");
    case ContentType::Audio: return tr("sound");
    case ContentType::Model: return tr("model");
    case ContentType::Character: return tr("part");
    }
    return "";
}

const char *contentTypeIcon(ContentType t) {
    switch (t) {
    case ContentType::Stage: return ICON_MAP_PIN;
    case ContentType::Digimon: return ICON_SWORDS;
    case ContentType::Partner: return ICON_USER;
    case ContentType::Tech: return ICON_ZAP;
    case ContentType::Item: return ICON_GIFT;
    case ContentType::Card: return ICON_LAYERS;
    case ContentType::Table: return ICON_GRID_2X2;
    case ContentType::Art: return ICON_BRUSH;
    case ContentType::Text: return ICON_PENCIL;
    case ContentType::Audio: return ICON_WAVES;
    case ContentType::Model: return ICON_BOX;
    case ContentType::Character: return ICON_USER;
    }
    return ICON_BOX;
}

ImVec4 contentTypeColour(ContentType t) {
    switch (t) {
    case ContentType::Stage: return themeFamilyColour(ColourFamily::Movement);
    case ContentType::Digimon:
    case ContentType::Model:
    case ContentType::Character:
    case ContentType::Partner: return themeFamilyColour(ColourFamily::Character);
    case ContentType::Tech:
    case ContentType::Card: return themeFamilyColour(ColourFamily::Combat);
    case ContentType::Item: return themeFamilyColour(ColourFamily::Resource);
    case ContentType::Table: return themeFamilyColour(ColourFamily::Script);
    default: return themeFamilyColour(ColourFamily::Object);
    }
}

const std::vector<int> &contentGroup(const ContentIndex &ix, const std::string &source, ContentType t) {
    static const std::vector<int> none;
    const std::string key = groupKey(source, t);
    for (size_t i = 0; i < ix.groupKeys.size(); i++)
        if (ix.groupKeys[i] == key) return ix.groups[i];
    return none;
}

bool contentPasses(const ContentEntry &e, ContentFilter f) {
    switch (f) {
    case ContentFilter::All: return true;
    case ContentFilter::Original: return e.origin == ContentOrigin::Original;
    case ContentFilter::Own: return e.origin == ContentOrigin::Own;
    case ContentFilter::Changed: return e.origin == ContentOrigin::Changed;
    }
    return true;
}

std::vector<int> contentFind(const ContentIndex &ix, const std::string &query, ContentFilter f) {
    std::vector<std::string> words;
    std::istringstream in(lower(query));
    for (std::string w; in >> w;) words.push_back(w);
    std::vector<int> out;
    for (size_t i = 0; i < ix.entries.size(); i++) {
        const ContentEntry &e = ix.entries[i];
        if (!contentPasses(e, f)) continue;
        bool all = true;
        for (const std::string &w : words)
            if (e.search.find(w) == std::string::npos) all = false;
        if (all) out.push_back(static_cast<int>(i));
    }
    return out;
}

const ContentEntry *contentAt(const ContentIndex &ix, ContentType t, const std::string &source, const std::string &key) {
    for (const ContentEntry &e : ix.entries)
        if (e.type == t && e.source == source && e.key == key) return &e;
    return nullptr;
}

void buildContentIndex(StageBrowser &sb) {
    ContentIndex &ix = sb.content;
    ix = ContentIndex();
    Builder b{ix, {}};
    char dataBuf[PP_CAP];
    const bool haveData = portPath(PP_DATA, dataBuf, sizeof dataBuf) != 0;
    const fs::path data = haveData ? fs::path(dataBuf) : fs::path();
    std::error_code ec;
    ix.exported = haveData && fs::exists(data / "content" / "items.json", ec);
    if (haveData) {
        originalContent(b, data, "digimon.json", ContentType::Digimon);
        originalContent(b, data, "techs.json", ContentType::Tech);
        originalContent(b, data, "items.json", ContentType::Item);
        originalContent(b, data, "cards.json", ContentType::Card);
        originalTables(b, data);
        originalFolders(b, data);
    }
    for (const OriginalStage &o : sb.originals)
        b.add(ContentType::Stage, "", ContentOrigin::Original, o.name, o.title.empty() ? o.name : o.name + " " + o.title, o.area, originalStageFolder(o.name), true,
              originalStageFolder(o.name) + "/stage.json");
    characterEntries(b, "", ContentOrigin::Original, fs::path());
    for (int m = 0; m < modsReportCount(); m++) {
        const ModsReport *r = modsReportAt(m);
        if (r->dir[0] != '\0') modEntries(b, r, sb, m, data);
    }
    for (ContentEntry &e : ix.entries) // a mod's item is in the group of its base, which may be another mod's item
        if (e.type == ContentType::Item && !e.source.empty()) {
            const auto it = b.itemBase.find(e.key);
            if (it != b.itemBase.end()) setEntryGroup(e, itemGroupOfBase(it->second, b.itemBase));
        }
    for (size_t i = 0; i < ix.entries.size(); i++) {
        const std::string key = groupKey(ix.entries[i].source, ix.entries[i].type);
        size_t g = 0;
        while (g < ix.groupKeys.size() && ix.groupKeys[g] != key) g++;
        if (g == ix.groupKeys.size()) {
            ix.groupKeys.push_back(key);
            ix.groups.emplace_back();
        }
        ix.groups[g].push_back(static_cast<int>(i));
    }
}

std::vector<std::pair<std::string, std::string>> contentSummary(const ContentEntry &e, const ContentIndex *ix) {
    std::vector<std::pair<std::string, std::string>> rows;
    if (ix != nullptr && (e.type == ContentType::Digimon || e.type == ContentType::Partner)) {
        rows = contentNamedSummary(e, *ix);
        if (!rows.empty()) {
            rows.emplace_back(tr("from"), e.source.empty() ? tr("the original game") : e.source);
            return rows;
        }
    }
    ExtJson j = ExtJson();
    const bool haveJson = !e.file.empty() && readJson(e.file, j);
    if (haveJson && e.type == ContentType::Model) { // W7: named rows (the donors by the fighter's name), not the file's raw members
        auto fighter = [&](const char *key) -> std::string {
            const std::string ref = strOf(&j, key);
            const size_t slash = ref.rfind('/');
            if (ref.empty() || slash == std::string::npos || ix == nullptr) return ref;
            const ContentEntry *f = contentAt(*ix, ContentType::Digimon, "", "dw3:digimon/" + ref.substr(slash + 1));
            return f != nullptr ? f->title + " (" + ref.substr(slash + 1) + ")" : ref;
        };
        if (!strOf(&j, "from").empty()) rows.emplace_back(tr("starts from"), fighter("from"));
        if (!strOf(&j, "template").empty()) rows.emplace_back(tr("template"), fighter("template"));
        if (!strOf(&j, "effects").empty()) rows.emplace_back(tr("effects"), fighter("effects"));
        const ExtJson *mo = extJsonGet(&j, "motions");
        if (mo != nullptr && mo->t == 2) rows.emplace_back(tr("motion slots"), std::to_string(mo->n));
        extJsonFree(&j);
        rows.emplace_back(tr("from"), e.source.empty() ? tr("the original game") : e.source);
        return rows;
    }
    if (haveJson && e.type == ContentType::Stage) { // a stage in words: what it is and how much it holds, never the file's raw members
        auto count = [&](const char *key) -> int {
            const ExtJson *v = extJsonGet(&j, key);
            return v != nullptr && v->t == 4 ? v->n : 0; // a list (core/json.h)
        };
        auto stageName = [](long number) -> std::string {
            char key[16];
            std::snprintf(key, sizeof key, "s%03ld", number);
            for (const OriginalStage &o : knownOriginalStages())
                if (o.name == key) return o.title.empty() ? o.name : o.name + " " + o.title;
            return key;
        };
        const std::string about = strOf(&j, "about");
        if (!about.empty()) rows.emplace_back(tr("about"), about);
        const ExtJson *fb = extJsonGet(&j, "fallback");
        const ExtJson *fbStage = fb != nullptr ? extJsonGet(fb, "stage") : nullptr;
        if (fbStage != nullptr && fbStage->t == 0) rows.emplace_back(tr("without the mod"), trf("the player goes to %s", stageName(static_cast<long>(fbStage->num)).c_str()));
        const ExtJson *num = extJsonGet(&j, "stage");
        if (num != nullptr && num->t == 0 && e.origin != ContentOrigin::Own) rows.emplace_back(tr("stage"), stageName(static_cast<long>(num->num)));
        const struct {
            const char *key, *label;
        } kCounts[] = {{"spawns", TR_NOOP("spawn points")}, {"slots", TR_NOOP("exits and spots")}, {"actors", TR_NOOP("characters")},
                       {"events", TR_NOOP("events")},      {"battles", TR_NOOP("battle zones")},   {"objects", TR_NOOP("map elements")},
                       {"backgroundParts", TR_NOOP("background parts")}, {"floorParts", TR_NOOP("floor parts from the original game")}};
        for (const auto &c : kCounts)
            if (count(c.key) > 0) rows.emplace_back(tr(c.label), std::to_string(count(c.key)));
        extJsonFree(&j);
        rows.emplace_back(tr("from"), e.source.empty() ? tr("the original game") : e.source);
        return rows;
    }
    if (haveJson) {
        const ExtJson *obj = &j;
        if (!e.container.empty()) {
            obj = extJsonGet(&j, e.container.c_str());
            obj = obj != nullptr ? extJsonGet(obj, e.member.c_str()) : nullptr;
        }
        if (e.type == ContentType::Table) {
            const ExtJson *rowsObj = extJsonGet(&j, "rows");
            if (rowsObj != nullptr) rows.emplace_back(tr("rows"), std::to_string(rowsObj->n));
            const ExtJson *notes = extJsonGet(&j, "notes");
            const std::string about = strOf(notes, "about");
            if (!about.empty()) rows.emplace_back(tr("about"), tableNoteText(e.key, "about", about));
            obj = nullptr;
        }
        for (int i = 0; obj != nullptr && obj->t == 2 && i < obj->n; i++) {
            const std::string k = obj->keys[i];
            if (k == "format" || k == "notes" || k == "$schema" || (k == "name" && obj->v[i].t == 1)) continue;
            if ((k == "title" || k == "name" || k == "description") && obj->v[i].t == 2) {
                const std::string eng = strOf(&obj->v[i], "eng");
                if (!eng.empty()) rows.emplace_back(k == "description" ? tr("description") : tr("name"), eng);
                continue;
            }
            if (e.type == ContentType::Tech && obj->v[i].t == 0) { // a technique's coded fields in words (records_model.h recordValueName)
                const std::string word = recordValueName(ContentType::Tech, k, static_cast<long>(obj->v[i].num));
                if (!word.empty()) {
                    const std::string plain = recordFieldPlain(e.type, k);
                rows.emplace_back(plain.empty() ? plainLabel(k) : plain, word);
                    continue;
                }
            }
            if (e.type == ContentType::Tech && k == "eng" && obj->v[i].t == 1 && std::strlen(obj->v[i].str != nullptr ? obj->v[i].str : "") < 2) { // an attack: the game names it "a"
                rows.emplace_back(plainLabel(k), e.title);
                continue;
            }
            if (k == "base" && ix != nullptr && obj->v[i].t == 1 && obj->v[i].str != nullptr) { // "dw3:tech/225" as the name a person reads
                const std::string ref = obj->v[i].str;
                const std::string src = ref.rfind("dw3:", 0) == 0 ? "" : ref.substr(0, ref.find(':'));
                std::string title;
                for (ContentType t : {ContentType::Tech, ContentType::Item, ContentType::Card, ContentType::Digimon}) {
                    const ContentEntry *be = contentAt(*ix, t, src, ref);
                    if (be != nullptr && !be->title.empty()) {
                        title = be->title;
                        break;
                    }
                }
                rows.emplace_back(plainLabel(k), title.empty() ? ref : title);
                continue;
            }
            {
                const std::string plain = e.type == ContentType::Item || e.type == ContentType::Tech || e.type == ContentType::Card ? recordFieldPlain(e.type, k) : "";
                rows.emplace_back(plain.empty() ? plainLabel(k) : plain, flat(&obj->v[i], 0));
            }
        }
        extJsonFree(&j);
    } else if (e.isFolder) {
        std::error_code ec;
        int files = 0;
        for (fs::recursive_directory_iterator it(e.path, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec)) files++;
        rows.emplace_back(tr("files"), std::to_string(files));
    }
    if (e.type == ContentType::Item && e.itemTop >= 0) // W14a: where the game files it
        rows.emplace_back(tr("group"), std::string(itemTopLabel(e.itemTop)) + (itemTopHasTypes(e.itemTop) ? " > " + itemTypeLabel(e.itemTop, e.itemType) : std::string()));
    rows.emplace_back(tr("from"), e.source.empty() ? tr("the original game") : e.source);
    return rows;
}

std::string contentEditNote(ContentType t) {
    switch (t) {
    case ContentType::Stage: return "";
    case ContentType::Table: return "";
    case ContentType::Item:
    case ContentType::Tech:
    case ContentType::Card: return "";
    case ContentType::Digimon: return "";
    case ContentType::Partner: return "";
    case ContentType::Art: return tr("Import a picture with New art... (any PNG, checked against the loader's rule and reduced to its palette); a sprite's frames and a gym training's timeline are edited from the buttons above.");
    case ContentType::Text: return tr("Edit the game's texts from the button above (or New text...): the original beside yours, the check of the box, and only the lines you change are written. Stage talks of your own are edited in the stage.");
    case ContentType::Model: return tr("Edit a model from the button above (or New model...): its donors and motion map beside the original, the baker's own lines and a 3D view of the result. Your glTF and PNG go in the model/ folder of the Digimon.");
    case ContentType::Audio: return tr("Replace a sound effect or a song from the button above (or New sound...); movies from New movie.... Each file is checked by the loader's own rules.");
    case ContentType::Character: return "";
    }
    return "";
}

std::string contentNewReason(ContentType t) {
    switch (t) {
    case ContentType::Stage:
    case ContentType::Table:
    case ContentType::Item:
    case ContentType::Tech:
    case ContentType::Card: return "";
    case ContentType::Digimon: return "";
    case ContentType::Partner: return "";
    case ContentType::Art: return "";
    case ContentType::Text:
    case ContentType::Model:
    case ContentType::Audio: return "";
    case ContentType::Character: return tr("The main character's parts are shown here; you add your own emotes in an event's script (\"balloon\" rows).");
    }
    return "";
}

std::vector<std::string> contentFreeTables(const ContentIndex &ix, const std::string &mod) {
    std::vector<std::string> out;
    for (int i : contentGroup(ix, "", ContentType::Table)) {
        bool taken = false;
        for (int k : contentGroup(ix, mod, ContentType::Table))
            if (ix.entries[k].key == ix.entries[i].key) taken = true;
        if (!taken) out.push_back(ix.entries[i].key);
    }
    return out;
}

bool contentCreateTable(const std::string &mod, const std::string &table, std::string &why) {
    std::string dir;
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) dir = modsReportAt(i)->dir;
    if (dir.empty()) {
        why = trf("the mod \"%s\" has no folder", mod.c_str());
        return false;
    }
    char dataBuf[PP_CAP];
    if (!portPath(PP_DATA, dataBuf, sizeof dataBuf)) {
        why = tr("the game's data is not exported yet");
        return false;
    }
    // the game's own export of the table names the format of its patches
    ExtJson ref = ExtJson();
    if (table.empty() || table.find_first_of("/\\.") != std::string::npos || !readJson(fs::path(dataBuf) / "tables" / (table + ".json"), ref)) {
        why = trf("\"%s\" is not one of the game's tables", table.c_str());
        return false;
    }
    const std::string format = strOf(&ref, "format");
    extJsonFree(&ref);
    if (format.empty()) {
        why = trf("\"%s\" is not one of the game's tables", table.c_str());
        return false;
    }
    const fs::path file = fs::path(dir) / "tables" / (table + ".json");
    std::error_code ec;
    if (fs::exists(file, ec)) {
        why = trf("the mod already patches %s", table.c_str());
        return false;
    }
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << "{\n  \"format\": \"" << format << "\",\n  \"rows\": {}\n}\n";
    out.close();
    if (!out.good()) {
        why = trf("could not write %s", file.string().c_str());
        return false;
    }
    return true;
}
