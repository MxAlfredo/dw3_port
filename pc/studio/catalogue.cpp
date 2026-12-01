// The picker catalogues; see catalogue.h.
#include "actor_kinds.h"
#include "catalogue.h"

#include "i18n.h"
#include "talk_text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

namespace {

CharacterOkFn gOk = nullptr;
CharacterSpriteFn gSprite = nullptr;
std::unique_ptr<Catalogue> gCatalogue;

const int kCharacterLimit = 16384; // the characters from here up are the sprites mods bring (docs/stages.md section 11)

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
    std::string text = ss.str();
    out.ok = extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out.root) == 0;
    return out.ok;
}

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int numberOf(const ExtJson *j, int fallback = 0) { return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : fallback; }
std::string stringOf(const ExtJson *j) { return j != nullptr && j->t == 1 && j->str != nullptr ? j->str : ""; }

// The PNG that shows a sprite folder: the first frame of the animation the first set plays facing down. A folder without a usable
// sprite.json falls back to its lowest numbered PNG.
std::string thumbOfSpriteDir(const fs::path &dir) {
    Json j;
    if (loadJson(dir / "sprite.json", j)) {
        const ExtJson *frames = extJsonGet(&j.root, "frames"), *anims = extJsonGet(&j.root, "animations"), *sets = extJsonGet(&j.root, "sets"), *dirs = extJsonGet(&j.root, "directions");
        int frameId = -1;
        if (sets != nullptr && sets->t == 4 && sets->n > 0 && anims != nullptr && anims->t == 4) {
            int slot = 0;
            if (dirs != nullptr && dirs->t == 4 && dirs->n > 0) slot = numberOf(extJsonGet(&dirs->v[0], "slot"));
            const ExtJson *list = extJsonGet(&sets->v[0], "animations");
            if (list != nullptr && list->t == 4 && slot >= 0 && slot < list->n) {
                int animId = numberOf(&list->v[slot], -1);
                for (int i = 0; i < anims->n; i++) {
                    if (numberOf(extJsonGet(&anims->v[i], "id"), -2) != animId) continue;
                    const ExtJson *steps = extJsonGet(&anims->v[i], "steps");
                    if (steps != nullptr && steps->t == 4 && steps->n > 0) frameId = numberOf(extJsonGet(&steps->v[0], "frame"), -1);
                    break;
                }
            }
        }
        if (frames != nullptr && frames->t == 4) {
            for (int pass = 0; pass < 2; pass++)
                for (int i = 0; i < frames->n; i++) {
                    bool match = pass == 0 ? numberOf(extJsonGet(&frames->v[i], "id"), -2) == frameId : i == 0;
                    std::string png = stringOf(extJsonGet(&frames->v[i], "image"));
                    if (match && !png.empty() && fs::exists(dir / png)) return (dir / png).string();
                }
        }
    }
    std::error_code ec;
    std::string best;
    for (const fs::directory_entry &e : fs::directory_iterator(dir, ec)) {
        std::string n = e.path().filename().string();
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".png") == 0 && (best.empty() || n < best)) best = n;
    }
    return best.empty() ? "" : (dir / best).string();
}

// What the game's own dialogue calls each character: an actor's talk preview starts "{hablante}Leomon{hablante}...". The speaker of a line is
// not always the owner of the sprite (a stage's actor says its lines under many names), so every name is counted, per character, over every
// talk of every exported stage; the caller decides what a majority is. Only the exported stages are read, so this is exported data.
typedef std::map<int, std::map<std::string, int>> NameVotes;
NameVotes dialogueVotes(const fs::path &data) {
    NameVotes out;
    std::error_code ec;
    std::vector<fs::path> files;
    for (const fs::directory_entry &e : fs::directory_iterator(data / "stages", ec))
        if (e.is_directory()) files.push_back(e.path() / "stage.json");
    std::sort(files.begin(), files.end());
    static const std::string kTag = "{hablante}";
    for (const fs::path &p : files) {
        Json j;
        if (!loadJson(p, j)) continue;
        const ExtJson *actors = extJsonGet(&j.root, "actors");
        for (int i = 0; actors != nullptr && actors->t == 4 && i < actors->n; i++) {
            int ch = numberOf(extJsonGet(&actors->v[i], "character"), -1);
            const ExtJson *talks = extJsonGet(&actors->v[i], "talks");
            if (ch < 0 || talks == nullptr || talks->t != 4) continue;
            for (int t = 0; t < talks->n; t++) {
                std::string text = stringOf(extJsonGet(&talks->v[t], "preview"));
                const size_t a = text.find(kTag), b = a == std::string::npos ? a : text.find(kTag, a + kTag.size());
                if (b == std::string::npos || b - a - kTag.size() > 24) continue;
                const std::string name = talkSpeaker(text); // without the codes ({0209}...) the game's text puts in a name
                if (!name.empty()) out[ch][name]++;
            }
        }
    }
    return out;
}

// The name the talks agree on: the one that names at least two thirds of the character's named lines. False when there is none.
bool agreedName(const std::map<std::string, int> &votes, std::string &name, int &top, int &total) {
    top = total = 0;
    for (const auto &v : votes) {
        total += v.second;
        if (v.second > top || (v.second == top && v.first < name)) {
            top = v.second;
            name = v.first;
        }
    }
    return total > 0 && top * 3 >= total * 2;
}

// The ids of the characters the exported stages use: what is known of the game's characters when the host gave no hook.
std::vector<int> charactersOfStages(const fs::path &data) {
    std::vector<int> out;
    std::error_code ec;
    for (const fs::directory_entry &e : fs::directory_iterator(data / "stages", ec)) {
        Json j;
        if (!e.is_directory() || !loadJson(e.path() / "stage.json", j)) continue;
        const ExtJson *actors = extJsonGet(&j.root, "actors");
        for (int i = 0; actors != nullptr && actors->t == 4 && i < actors->n; i++) {
            int ch = numberOf(extJsonGet(&actors->v[i], "character"), -1);
            if (ch >= 0 && ch < kCharacterLimit) out.push_back(ch);
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// data/sprites/characters.json (sprites-characters-v1, the exporter writes it from the game's character table): the folder that shows each character,
// relative to the data folder: "sprites/<name>" or, for a partner's follower, the bundle's "partners/<key>/field".
struct CharacterLooks {
    std::map<int, std::string> folders;     // character -> "sprites/<name>" or "partners/<key>/field"
    std::map<int, std::string> partnerTitle; // character -> the partner's title, for a partner's follower (characters 3 to 10)
    std::map<std::string, std::string> titleOfSprite; // a sprite folder ("p008giru") that is a partner's field sprite -> the partner's title (partner.json "disc.files")
};

CharacterLooks characterLooks(const fs::path &data) {
    CharacterLooks out;
    Json j;
    if (!loadJson(data / "sprites" / "characters.json", j)) return out;
    const ExtJson *chars = extJsonGet(&j.root, "characters");
    if (chars == nullptr || chars->t != 2) return out;
    std::map<int, std::string> partnerKey, partnerTitle; // the partner bundle whose partner.json "disc": {"id": "dw3:partner/<n>"} is partner n
    std::error_code ec;
    for (const fs::directory_entry &e : fs::directory_iterator(data / "partners", ec)) {
        Json pj;
        if (!e.is_directory() || !loadJson(e.path() / "partner.json", pj)) continue;
        std::string id = stringOf(extJsonGet(extJsonGet(&pj.root, "disc"), "id"));
        std::string title = stringOf(extJsonGet(&pj.root, "title"));
        if (id.rfind("dw3:partner/", 0) == 0) {
            int n = std::atoi(id.c_str() + 12);
            partnerKey[n] = e.path().filename().string();
            partnerTitle[n] = title.empty() ? e.path().filename().string() : title;
        }
        const ExtJson *files = extJsonGet(extJsonGet(&pj.root, "disc"), "files");
        for (int i = 0; files != nullptr && files->t == 4 && i < files->n; i++) { // "DAT/FIELD/SPRT/P008GIRU.BIN": the folder is its lower case stem
            std::string f = stringOf(&files->v[i]);
            if (f.find("/FIELD/SPRT/") == std::string::npos) continue;
            size_t slash = f.rfind('/'), dot = f.rfind('.');
            if (dot != std::string::npos && dot > slash) out.titleOfSprite[lower(f.substr(slash + 1, dot - slash - 1))] = title;
        }
    }
    for (int i = 0; i < chars->n; i++) {
        int id = std::atoi(chars->keys[i]);
        std::string sprite = stringOf(extJsonGet(&chars->v[i], "sprite"));
        const ExtJson *p = extJsonGet(&chars->v[i], "partner");
        if (!sprite.empty() && extValidKey(sprite.c_str())) {
            out.folders[id] = "sprites/" + sprite;
        } else if (p != nullptr && partnerKey.count(numberOf(p, -1))) {
            out.folders[id] = "partners/" + partnerKey[numberOf(p, -1)] + "/field";
            out.partnerTitle[id] = partnerTitle[numberOf(p, -1)];
        }
    }
    return out;
}

void finishCharacter(CharacterEntry &c) {
    if (c.id >= 0) c.label = !c.name.empty() ? c.name : playerLookName(c.id) != nullptr ? std::string(playerLookName(c.id)) : trf("character %d", c.id); // the name; the number stays in `search`
    else c.label = c.sprite;
    c.search = lower(c.label + " " + std::to_string(c.id) + " " + c.folder);
}

// One look per sprite folder (a partner's follower sprite is its own look, apart from a folder of the same name): the characters sharing it look
// exactly the same, because the game keeps only the folder per character (L29). The look's name is the one most of its characters agree on.
void groupLooks(Catalogue &cat) {
    std::map<std::string, int> byKey;
    for (size_t i = 0; i < cat.characters.size(); i++) {
        CharacterEntry &c = cat.characters[i];
        const bool partner = c.nameFrom == CharacterEntry::NameFrom::Partner;
        std::string key = c.id < 0 ? "sprite:" + c.sprite : c.folder.empty() ? "id:" + std::to_string(c.id) : partner ? "partner:" + c.folder : c.folder;
        auto it = byKey.find(key);
        if (it == byKey.end()) {
            it = byKey.emplace(key, static_cast<int>(cat.looks.size())).first;
            CharacterLook l;
            l.key = key;
            l.partner = partner;
            l.folder = c.folder;
            l.first = static_cast<int>(i);
            l.thumbPng = c.thumbPng;
            cat.looks.push_back(std::move(l));
        }
        CharacterLook &l = cat.looks[it->second];
        c.look = it->second;
        if (c.id >= 0) l.ids.push_back(c.id);
        if (l.thumbPng.empty()) l.thumbPng = c.thumbPng;
    }
    for (CharacterLook &l : cat.looks) {
        const CharacterEntry &first = cat.characters[l.first];
        if (first.id < 0) {
            l.label = first.label;
            l.name = first.sprite.substr(first.sprite.find(':') + 1);
            l.search = first.search;
            continue;
        }
        std::map<std::string, int> votes; // the names its characters carry; the most common wins, the lowest id among equals
        for (int id : l.ids) {
            const CharacterEntry *c = findCharacter(cat, id, "");
            if (c != nullptr && !c->name.empty()) votes[c->name]++;
        }
        int best = 0;
        for (const auto &v : votes) best = std::max(best, v.second);
        for (int id : l.ids) { // the name most of them carry; among equals, the one of the lowest id
            const CharacterEntry *c = findCharacter(cat, id, "");
            if (c != nullptr && !c->name.empty() && votes[c->name] == best) {
                l.name = c->name;
                break;
            }
        }
        l.kind = actorKindOfCharacter(l.ids.front());
        std::string base = !l.name.empty() ? l.name : l.ids.size() == 1 && playerLookName(l.ids.front()) != nullptr ? std::string(playerLookName(l.ids.front())) : trf("character %d", l.ids.front());
        l.label = l.partner ? trf("%s (partner)", base.c_str()) : base;
        std::string ids;
        for (int id : l.ids) ids += " " + std::to_string(id);
        l.search = lower(l.label + " " + base + " character" + ids + " " + l.folder);
    }
}

void loadCharacters(Catalogue &cat, const fs::path &data, const std::vector<fs::path> &modDirs, const std::vector<std::string> &modNames) {
    NameVotes votes = dialogueVotes(data);
    std::vector<int> ids;
    if (gOk != nullptr) {
        for (int id = 1; id < kCharacterLimit; id++)
            if (gOk(id)) ids.push_back(id);
    } else {
        ids = charactersOfStages(data);
    }
    CharacterLooks looks = characterLooks(data);
    const std::map<int, std::string> &folders = looks.folders;
    for (int id : ids) {
        CharacterEntry c;
        c.id = id;
        char sprite[64] = "";
        auto f = folders.find(id);
        if (f != folders.end()) {
            c.thumbPng = thumbOfSpriteDir(data / f->second);
            if (f->second.rfind("sprites/", 0) == 0) c.folder = f->second.substr(8);
            else c.folder = f->second.substr(9, f->second.size() - 9 - 6); // "partners/<key>/field": the partner's key
        } else if (gSprite != nullptr && gSprite(id, sprite, sizeof sprite) && sprite[0] != '\0') c.thumbPng = thumbOfSpriteDir(data / "sprites" / sprite);
        // The name, by what can be proven: the partner's own title; the title of the partner whose field sprite this is; the name the character's talks agree on.
        auto pt = looks.partnerTitle.find(id);
        auto st = f != folders.end() && f->second.rfind("sprites/", 0) == 0 ? looks.titleOfSprite.find(c.folder) : looks.titleOfSprite.end();
        std::string agreed;
        int top = 0, total = 0;
        auto vv = votes.find(id);
        bool talks = vv != votes.end() && agreedName(vv->second, agreed, top, total);
        if (vv != votes.end() && !talks) agreedName(vv->second, agreed, top, total); // fills the counts for the tooltip
        c.nameVotes = top;
        c.nameTotal = total;
        if (pt != looks.partnerTitle.end()) {
            c.name = pt->second;
            c.nameFrom = CharacterEntry::NameFrom::Partner;
        } else if (st != looks.titleOfSprite.end()) {
            c.name = st->second;
            c.nameFrom = CharacterEntry::NameFrom::PartnerSprite;
        } else if (talks) {
            c.name = agreed;
            c.nameFrom = CharacterEntry::NameFrom::Talks;
        } else {
            c.nameFrom = total > 0 ? CharacterEntry::NameFrom::Disagree : CharacterEntry::NameFrom::None;
        }
        finishCharacter(c);
        cat.characters.push_back(std::move(c));
    }
    std::map<std::string, std::vector<int>> byFolder; // the characters that share a look
    for (const CharacterEntry &c : cat.characters)
        if (!c.folder.empty()) byFolder[c.folder].push_back(c.id);
    for (CharacterEntry &c : cat.characters)
        if (!c.folder.empty())
            for (int other : byFolder[c.folder])
                if (other != c.id) c.sameLook.push_back(other);
    for (size_t m = 0; m < modDirs.size(); m++) { // the sprites the mods bring: a folder of mods/<mod>/sprites that is not an original's
        std::error_code ec;
        std::vector<std::string> folders;
        for (const fs::directory_entry &e : fs::directory_iterator(modDirs[m] / "sprites", ec))
            if (e.is_directory() && fs::exists(e.path() / "sprite.json") && !fs::exists(data / "sprites" / e.path().filename()) && extValidKey(e.path().filename().string().c_str()))
                folders.push_back(e.path().filename().string());
        std::sort(folders.begin(), folders.end());
        for (const std::string &f : folders) {
            CharacterEntry c;
            c.sprite = modNames[m] + ":" + f;
            c.thumbPng = thumbOfSpriteDir(modDirs[m] / "sprites" / f);
            finishCharacter(c);
            cat.characters.push_back(std::move(c));
        }
    }
    for (const CharacterEntry &c : cat.characters)
        if (!c.thumbPng.empty()) cat.withSprites++;
    groupLooks(cat);
}

std::string levelText(const std::string &name, int level) { return name + "  " + trf("Lv %d", level); }

void loadEncounters(Catalogue &cat, const fs::path &data, const std::vector<fs::path> &modDirs, const std::vector<std::string> &modNames) {
    Json enc, ene;
    bool haveEnc = loadJson(data / "tables" / "field_encounters.json", enc), haveEne = loadJson(data / "tables" / "field_enemies.json", ene);
    cat.exported = haveEnc && haveEne;
    const ExtJson *eneRows = haveEne ? extJsonGet(&ene.root, "rows") : nullptr;
    const ExtJson *eneLabels = haveEne ? extJsonGet(&ene.root, "labels") : nullptr; // "labels": {"<row>": "Numemon"}, beside "notes"
    // the enemies by row of field_enemies, and a Digimon's name by its fighter id (the first row that has it)
    std::map<int, EnemyChoice> byRow;
    std::map<int, std::string> nameOfFighter;
    for (int i = 0; eneRows != nullptr && eneRows->t == 2 && i < eneRows->n; i++) {
        EnemyChoice e;
        e.row = std::atoi(eneRows->keys[i]);
        if (e.row <= 0) continue;
        const ExtJson &r = eneRows->v[i];
        e.fighter = numberOf(extJsonGet(&r, "fighter"));
        e.level = numberOf(extJsonGet(&r, "level"), 1);
        e.hp = numberOf(extJsonGet(&r, "hp"), 1);
        e.mp = numberOf(extJsonGet(&r, "mp"));
        e.strength = numberOf(extJsonGet(&r, "strength"), 16);
        e.name = eneLabels != nullptr ? stringOf(extJsonGet(eneLabels, eneRows->keys[i])) : "";
        if (e.name.empty()) e.name = trf("enemy %d", e.row);
        if (nameOfFighter.count(e.fighter) == 0) nameOfFighter[e.fighter] = e.name;
        byRow[e.row] = e;
        cat.enemies.push_back(e);
    }
    std::sort(cat.enemies.begin(), cat.enemies.end(), [](const EnemyChoice &a, const EnemyChoice &b) { return a.row < b.row; });

    const ExtJson *rows = haveEnc ? extJsonGet(&enc.root, "rows") : nullptr;
    const ExtJson *labels = haveEnc ? extJsonGet(&enc.root, "labels") : nullptr;
    for (int i = 0; rows != nullptr && rows->t == 2 && i < rows->n; i++) {
        int key = std::atoi(rows->keys[i]);
        if (key <= 0) continue; // the empty encounter
        EncounterEntry e;
        e.key = std::to_string(key);
        e.source = "game";
        for (const char *slot : {"enemy1", "enemy2", "enemy3"}) {
            int row = numberOf(extJsonGet(&rows->v[i], slot));
            auto it = byRow.find(row);
            if (row > 0 && it != byRow.end()) {
                e.members.push_back(levelText(it->second.name, it->second.level));
                e.enemyRefs.push_back("dw3:digimon/" + std::to_string(it->second.fighter));
            } else if (row > 0) {
                e.members.push_back(trf("enemy row %d", row));
                e.enemyRefs.push_back("");
            }
        }
        e.title = labels != nullptr ? stringOf(extJsonGet(labels, rows->keys[i])) : "";
        if (e.title.empty()) e.title = trf("encounter %s", e.key.c_str());
        e.search = lower("#" + e.key + " " + e.title);
        cat.encounters.push_back(std::move(e));
    }
    for (size_t m = 0; m < modDirs.size(); m++) { // the mods' own encounters: rows named "<mod>:<name>"
        Json j;
        if (!loadJson(modDirs[m] / "tables" / "field_encounters.json", j)) continue;
        const ExtJson *mr = extJsonGet(&j.root, "rows");
        for (int i = 0; mr != nullptr && mr->t == 2 && i < mr->n; i++) {
            std::string key = mr->keys[i];
            if (key.find(':') == std::string::npos) continue; // a patch of a game's encounter, not a new one
            EncounterEntry e;
            e.key = key;
            e.source = modNames[m];
            e.mod = modNames[m];
            const ExtJson *list = extJsonGet(&mr->v[i], "enemies");
            std::string title;
            for (int k = 0; list != nullptr && list->t == 4 && k < list->n; k++) {
                const ExtJson *who = extJsonGet(&list->v[k], "enemy");
                std::string name = who != nullptr && who->t == 1 ? stringOf(who) : trf("enemy %d", numberOf(who));
                if (who != nullptr && who->t == 0) {
                    auto f = nameOfFighter.find(static_cast<int>(who->num));
                    if (f != nameOfFighter.end()) name = f->second;
                }
                e.members.push_back(levelText(name, numberOf(extJsonGet(&list->v[k], "level"), 1)));
                e.enemyRefs.push_back(who != nullptr && who->t == 1 ? stringOf(who) : who != nullptr && who->t == 0 ? "dw3:digimon/" + std::to_string(static_cast<int>(who->num)) : std::string());
                title += (title.empty() ? "" : ", ") + name;
            }
            e.title = title.empty() ? key : title;
            e.search = lower(key + " " + e.title);
            cat.encounters.push_back(std::move(e));
        }
    }
}

std::unique_ptr<Catalogue> build() {
    std::unique_ptr<Catalogue> cat(new Catalogue());
    char data[PP_CAP];
    if (portPath(PP_DATA, data, sizeof data)) cat->dataDir = data;
    std::vector<fs::path> modDirs;
    std::vector<std::string> modNames;
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r->status != MODS_REP_ACTIVE) continue;
        modDirs.push_back(r->dir);
        modNames.push_back(r->name);
    }
    fs::path d = cat->dataDir;
    loadCharacters(*cat, d, modDirs, modNames);
    loadEncounters(*cat, d, modDirs, modNames);
    return cat;
}

} // namespace

void catalogueSetHooks(CharacterOkFn ok, CharacterSpriteFn sprite) {
    gOk = ok;
    gSprite = sprite;
    gCatalogue.reset();
}

const Catalogue &catalogue() {
    if (!gCatalogue) gCatalogue = build();
    return *gCatalogue;
}

void catalogueReload() { gCatalogue.reset(); }

const CharacterEntry *findCharacter(const Catalogue &c, int id, const std::string &sprite, const std::string &mod) {
    std::string full = !sprite.empty() && sprite.find(':') == std::string::npos && !mod.empty() ? mod + ":" + sprite : sprite;
    for (const CharacterEntry &e : c.characters)
        if (full.empty() ? e.id == id : e.sprite == full) return &e;
    return nullptr;
}

const CharacterEntry &characterForLook(const Catalogue &c, const CharacterLook &look, int currentId) {
    for (int id : look.ids)
        if (id == currentId) return *findCharacter(c, id, "");
    return c.characters[look.first];
}

bool spriteIdentity(const Catalogue &c, const std::string &folder, SpriteIdentity &out) {
    for (const CharacterLook &l : c.looks) {
        if (l.partner || l.folder != folder || l.first < 0) continue;
        out.name = l.name;
        out.from = c.characters[static_cast<size_t>(l.first)].nameFrom;
        out.thumbPng = l.thumbPng;
        return true;
    }
    return false;
}

std::string spriteDirThumb(const std::string &dir) { return thumbOfSpriteDir(fs::path(dir)); }

const EncounterEntry *findEncounter(const Catalogue &c, const std::string &key) {
    for (const EncounterEntry &e : c.encounters)
        if (e.key == key) return &e;
    return nullptr;
}
