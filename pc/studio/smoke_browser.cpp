// The headless proof of the content browser; see smoke_browser.h.
#include "smoke_browser.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "content_index.h"

extern "C" {
#include "../core/json.h"
#include "../shim/mods.h"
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
    std::printf("studio: browser script ok\n");
    return true;
}
