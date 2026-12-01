// The headless proof of the content browser; see smoke_browser.h.
#include "smoke_browser.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "art_ui.h"
#include "content_index.h"
#include "game_texts.h"
#include "i18n.h"
#include "original_copy.h"
#include "purposes.h"
#include "usage.h"

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

bool has(const ContentIndex &ix, const std::vector<int> &found, ContentType t, const std::string &source, const std::string &key) {
    for (int i : found) {
        const ContentEntry &e = ix.entries[i];
        if (e.type == t && e.source == source && e.key == key) return true;
    }
    return false;
}

bool isPng(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    char sig[8] = {};
    in.read(sig, 8);
    return in.gcount() == 8 && static_cast<unsigned char>(sig[0]) == 0x89 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G';
}

bool contains(const std::string &hay, const std::string &needle) { return hay.find(needle) != std::string::npos; }

std::string modDir(const std::string &mod) {
    for (int i = 0; i < modsReportCount(); i++)
        if (mod == modsReportAt(i)->name) return modsReportAt(i)->dir;
    return "";
}

} // namespace

bool runBrowserTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    const ContentIndex &ix = b.content;
    if (!ix.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");

    // 1. every kind of content lists entries of the original game
    std::string line;
    for (int t = 0; t < kContentTypeCount; t++) {
        const size_t n = contentGroup(ix, "", static_cast<ContentType>(t)).size();
        if (n == 0) return fail(err, std::string("no original ") + contentTypeName(static_cast<ContentType>(t)) + " listed");
        line += std::string(" ") + contentTypeName(static_cast<ContentType>(t)) + "=" + std::to_string(n);
    }
    std::printf("browser: originals:%s\n", line.c_str());

    // 2. the search finds an item and a Digimon by name (any case), and nothing for a made-up word
    for (ContentType t : {ContentType::Item, ContentType::Digimon}) {
        const ContentEntry *pick = nullptr;
        for (int i : contentGroup(ix, "", t))
            if (ix.entries[i].title.size() >= 5 && ix.entries[i].title != ix.entries[i].key) {
                pick = &ix.entries[i];
                break;
            }
        if (pick == nullptr) return fail(err, std::string("no named original ") + contentTypeName(t));
        std::string upper = pick->title;
        for (char &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const std::vector<int> found = contentFind(ix, upper, ContentFilter::All);
        if (!has(ix, found, t, "", pick->key)) return fail(err, "search \"" + upper + "\" does not find " + pick->key);
        const std::vector<int> onlyOriginal = contentFind(ix, upper, ContentFilter::Original);
        const std::vector<int> onlyOwn = contentFind(ix, upper, ContentFilter::Own);
        for (int i : onlyOriginal)
            if (!ix.entries[i].source.empty()) return fail(err, "the Original filter lists a mod's entry");
        for (int i : onlyOwn)
            if (ix.entries[i].origin != ContentOrigin::Own) return fail(err, "the Own filter lists something else");
        std::printf("browser: search \"%s\" -> %zu entries (%s found)\n", upper.c_str(), found.size(), pick->key.c_str());
        const auto summary = contentSummary(*pick);
        bool named = false;
        for (const auto &row : summary)
            if (row.second == pick->title) named = true;
        if (!named) return fail(err, "the summary of " + pick->key + " does not show its name");
    }
    if (!contentFind(ix, "zzzqqxx", ContentFilter::All).empty()) return fail(err, "a made-up word found something");
    if (!has(ix, contentFind(ix, "betamon-pack", ContentFilter::All), ContentType::Stage, "betamon-pack", "s330")) return fail(err, "search \"betamon-pack\" does not find the mod's s330");

    // 3. "changed" shows betamon-pack's overrides (needs the mod in the scratch folder)
    const std::vector<int> changed = contentFind(ix, "", ContentFilter::Changed);
    for (int i : changed)
        if (ix.entries[i].origin != ContentOrigin::Changed || ix.entries[i].source.empty()) return fail(err, "the Changed filter lists an entry that is not a mod's override");
    if (!has(ix, changed, ContentType::Stage, "betamon-pack", "s330")) return fail(err, "Changed does not show betamon-pack's patch of s330");
    if (!has(ix, changed, ContentType::Table, "betamon-pack", "field_encounters") || !has(ix, changed, ContentType::Table, "betamon-pack", "special_conditions"))
        return fail(err, "Changed does not show betamon-pack's table patches");
    if (has(ix, changed, ContentType::Partner, "betamon-pack", "betamon-pack:betamon")) return fail(err, "Changed lists a new partner");
    const std::vector<int> own = contentFind(ix, "", ContentFilter::Own);
    if (!has(ix, own, ContentType::Partner, "betamon-pack", "betamon-pack:betamon") || has(ix, own, ContentType::Stage, "betamon-pack", "s330"))
        return fail(err, "Own does not split new content from overrides");
    std::printf("browser: changed %zu entries (betamon-pack s330 and its tables), own %zu\n", changed.size(), own.size());

    // 3b. S19: the original techniques are two lists, the 199 the game names and the 244 attacks it names "a"; a mod's own are techniques
    {
        int named = 0, attacks = 0, modAttacks = 0;
        for (int i : contentGroup(ix, "", ContentType::Tech)) (ix.entries[static_cast<size_t>(i)].attack ? attacks : named)++;
        for (const ContentEntry &e : ix.entries) modAttacks += e.type == ContentType::Tech && !e.source.empty() && e.attack;
        if (named != 199 || attacks != 244 || modAttacks != 0) return fail(err, "the techniques are " + std::to_string(named) + " named and " + std::to_string(attacks) + " attacks, not 199 and 244");
        std::printf("browser: techniques %d, attacks %d (listed apart)\n", named, attacks);
    }

    // 4. New...: the kinds that have a writer are on, the others say which phase brings them
    if (!contentNewReason(ContentType::Stage).empty() || !contentNewReason(ContentType::Table).empty()) return fail(err, "New stage or New table is off");
    if (!contentNewReason(ContentType::Art).empty()) return fail(err, "New art is off (W5 has its importer)");
    if (!contentNewReason(ContentType::Item).empty() || !contentNewReason(ContentType::Tech).empty() || !contentNewReason(ContentType::Card).empty() || !contentNewReason(ContentType::Digimon).empty() || !contentNewReason(ContentType::Partner).empty())
        return fail(err, "New item, New technique, New card, New Digimon or New partner is off (W2a, W2b, W3 and W4 have their writers)");
    for (ContentType t : {ContentType::Text, ContentType::Audio})
        if (!contentNewReason(t).empty()) return fail(err, std::string("New ") + contentTypeNoun(t) + " is off (W6 has its window)");
    const std::string mod = "training-field";
    const std::string dir = modDir(mod);
    if (dir.empty()) return fail(err, "the scratch folder has no training-field mod");
    const std::string table = "item_prices";
    const std::vector<std::string> free = contentFreeTables(ix, mod);
    bool offered = false;
    for (const std::string &t : free) offered = offered || t == table;
    if (!offered) return fail(err, "New table does not offer " + table + " (the scratch mod must not patch it yet)");
    std::string why;
    if (!contentCreateTable(mod, table, why)) return fail(err, "New table: " + why);
    const fs::path file = fs::path(dir) / "tables" / (table + ".json");
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    ExtJson j = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return fail(err, "the new table file is not JSON");
    const ExtJson *fmt = extJsonGet(&j, "format"), *rows = extJsonGet(&j, "rows");
    const bool good = fmt != nullptr && fmt->t == 1 && std::string(fmt->str) == "item_prices-v1" && rows != nullptr && rows->t == 2 && rows->n == 0;
    extJsonFree(&j);
    if (!good) return fail(err, "the new table file is not an item_prices-v1 patch with a \"rows\" object");
    if (contentCreateTable(mod, table, why)) return fail(err, "a second New table was accepted");
    if (contentCreateTable(mod, "not_a_table", why) || contentCreateTable(mod, "../mod", why)) return fail(err, "a table the game does not have was accepted");
    rescan();
    const ContentEntry *made = contentAt(b.content, ContentType::Table, mod, table);
    if (made == nullptr || made->origin != ContentOrigin::Changed) return fail(err, "the new table does not show in the browser as a changed table");
    std::printf("browser: New table made tables/%s.json in %s (format item_prices-v1, no rows), a second one refused: %s\n", table.c_str(), mod.c_str(), why.c_str());
    // 5. W27 (S21): the rows say what they are, the originals' sprites have a name and a picture, can be viewed and copied to a mod as a base
    {
        char dataBuf[PP_CAP];
        if (!portPath(PP_DATA, dataBuf, sizeof dataBuf)) return fail(err, "no data folder");
        const std::string data = dataBuf;
        // 5a. a text file's row is named by what it holds, and its stem stays in the detail and the search
        const ContentEntry *text = contentAt(ix, ContentType::Text, "", "esdmg200");
        if (text == nullptr) return fail(err, "no original text file esdmg200");
        if (text->title != gameTextTitle("DMG200") || text->title == text->key || !contains(text->title, "2")) return fail(err, "the text row is \"" + text->title + "\", not the readable name");
        if (!contains(text->detail, "esdmg200")) return fail(err, "the text row's detail lost the file's stem: " + text->detail);
        if (!has(ix, contentFind(ix, "esdmg200", ContentFilter::All), ContentType::Text, "", "esdmg200")) return fail(err, "search \"esdmg200\" does not find the text row");
        std::printf("browser: text esdmg200 -> \"%s\" (%s)\n", text->title.c_str(), text->detail.c_str());
        // 5b. original sprites: a name, a picture, and the raw folder in the detail's reach (search)
        int named = 0, withThumb = 0, sprites = 0;
        std::string firstNamed;
        for (int i : contentGroup(ix, "", ContentType::Art)) {
            const ContentEntry &e = ix.entries[static_cast<size_t>(i)];
            if (e.key.find('/') != std::string::npos) continue;
            sprites++;
            if (e.title.size() > e.key.size() + 3 && e.title.compare(e.title.size() - e.key.size() - 1, e.key.size() + 1, e.key + ")") == 0) {
                named++;
                if (firstNamed.empty()) firstNamed = e.key;
            }
            if (!e.thumb.empty() && fs::exists(e.thumb) && isPng(e.thumb)) withThumb++;
        }
        if (named == 0) return fail(err, "no original sprite row carries a character's name");
        if (withThumb != sprites) return fail(err, std::to_string(sprites - withThumb) + " original sprite rows have no picture that resolves");
        const ContentEntry *p047 = contentAt(ix, ContentType::Art, "", "p047leom");
        if (p047 != nullptr) std::printf("browser: sprite p047leom -> \"%s\"\n", p047->title.c_str());
        if (!has(ix, contentFind(ix, firstNamed, ContentFilter::All), ContentType::Art, "", firstNamed)) return fail(err, "search by the raw sprite folder finds nothing");
        std::printf("browser: %d original sprites, %d named by their character, all %d with a picture (first named: %s)\n", sprites, named, withThumb, firstNamed.c_str());
        // 5c. view an original sprite read-only
        artEditorViewOriginalSprite(firstNamed);
        std::string viewed;
        int frames = 0, clips = 0;
        if (!artEditorViewState(viewed, frames, clips) || viewed != firstNamed || frames <= 0 || clips <= 0) return fail(err, "the read-only view of " + firstNamed + " did not load frames and animations");
        std::printf("browser: view %s read-only: %d frames, %d animations\n", firstNamed.c_str(), frames, clips);
        // 5d. copy it to a mod as a base: made once, a second copy refused, the mod's row shows it
        std::string why2;
        if (!copyOriginalSprite(data, firstNamed, dir, why2)) return fail(err, "copy of " + firstNamed + ": " + why2);
        if (!fs::exists(fs::path(dir) / "sprites" / firstNamed / "sprite.json")) return fail(err, "the copy has no sprite.json");
        if (copyOriginalSprite(data, firstNamed, dir, why2)) return fail(err, "a second copy was accepted (it must never overwrite)");
        std::string again = why2, other;
        if (copyOriginalSprite(data, "no-such-sprite", dir, other) || copyOriginalSprite(data, "../x", dir, other)) return fail(err, "a sprite the game does not have was copied");
        rescan();
        const ContentEntry *copied = contentAt(b.content, ContentType::Art, mod, firstNamed);
        if (copied == nullptr || copied->origin != ContentOrigin::Changed || copied->thumb.empty()) return fail(err, "the copy does not show as a changed sprite with a picture");
        std::printf("browser: copied %s into %s; a second copy refused: %s\n", firstNamed.c_str(), mod.c_str(), again.c_str());
        // 5e. an original partner's art goes only into a partner folder the mod has
        std::string partnerName;
        for (int i : contentGroup(ix, "", ContentType::Partner))
            if (ix.entries[static_cast<size_t>(i)].isFolder && ix.entries[static_cast<size_t>(i)].file.empty()) {
                partnerName = ix.entries[static_cast<size_t>(i)].key;
                break;
            }
        if (partnerName.empty()) return fail(err, "no original partner folder");
        if (modHasPartnerFolder(dir, partnerName) || copyOriginalPartnerArt(data, partnerName, dir, why2)) return fail(err, "partner art was copied into a mod with no such partner");
        fs::create_directories(fs::path(dir) / "partners" / partnerName);
        if (!copyOriginalPartnerArt(data, partnerName, dir, why2)) return fail(err, "partner copy: " + why2);
        if (!fs::exists(fs::path(dir) / "partners" / partnerName / "portrait.png")) return fail(err, "the partner copy has no portrait.png");
        if (copyOriginalPartnerArt(data, partnerName, dir, why2)) return fail(err, "a second partner copy was accepted");
        std::printf("browser: partner %s art copied into %s/partners/%s/; second refused, no folder refused\n", partnerName.c_str(), mod.c_str(), partnerName.c_str());
        // 5f. menus, sound banks and card faces: named where the source proves it, raw (and said so) where it does not
        const ContentEntry *lab = contentAt(ix, ContentType::Art, "", "menus/stdglb"), *unproven = contentAt(ix, ContentType::Art, "", "menus/ststat");
        if (lab == nullptr || unproven == nullptr || menuScreenPurpose("stdglb") == nullptr) return fail(err, "the menu screens stdglb and ststat are not listed");
        if (lab->title != menuScreenPurpose("stdglb") || !contains(lab->detail, "stdglb")) return fail(err, "stdglb is not named by its purpose: " + lab->title);
        if (unproven->title != "ststat" || !contains(unproven->detail, "ststat") || !contains(unproven->detail, tr("use not proven"))) return fail(err, "ststat is named without proof: " + unproven->title + " / " + unproven->detail);
        const ContentEntry *battle = contentAt(ix, ContentType::Audio, "", "BATL00"), *bgm = contentAt(ix, ContentType::Audio, "", "BGM001");
        if (battle == nullptr || bgm == nullptr || !contains(battle->title, "(BATL00)") || bgm->title != "BGM001") return fail(err, "the sound banks are named wrongly");
        const ContentEntry *face = contentAt(ix, ContentType::Art, "", "cards/c001");
        if (face == nullptr || face->thumb.empty() || !isPng(face->thumb) || contentAt(ix, ContentType::Art, "", "cards/faces") != nullptr) return fail(err, "card faces are not listed one by one with their picture");
        std::printf("browser: stdglb -> \"%s\", ststat stays \"%s\" (%s), BATL00 -> \"%s\", card c001 -> \"%s\"\n", lab->title.c_str(), unproven->title.c_str(), unproven->detail.c_str(), battle->title.c_str(), face->title.c_str());
        // 5g. an original exit names a game MODE, not a stage: mode 541 leads into stage 330
        const char *slotText = "{\"type\": 1, \"arg\": 541}";
        ExtJson slot = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(slotText), std::strlen(slotText), &slot) != 0) return fail(err, "the test slot is not JSON");
        const int stage = usageExitStage(slot);
        extJsonFree(&slot);
        if (stage != 330) return fail(err, "an exit into mode 541 leads to stage " + std::to_string(stage) + ", not 330");
        std::printf("browser: exit arg 541 -> stage %d\n", stage);
    }
    std::printf("studio: browser script ok\n");
    return true;
}
