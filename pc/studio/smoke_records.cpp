// The headless proof of the item and technique forms; see smoke_records.h.
#include "smoke_records.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "card_face.h"
#include "i18n.h"
#include "records_model.h"

extern "C" {
#include "../core/json.h"
#include "../core/png_read.h"
#include "../core/png_write.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The message names the field's range: both limits, the lower one first.
bool namesRange(const std::string &why, long lo, long hi) {
    const size_t a = why.find(std::to_string(lo));
    return a != std::string::npos && why.find(std::to_string(hi), a + 1) != std::string::npos;
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

// A value of the exported reference (<data>/content/<file>.json): the independent source the form's "original" column is compared with.
bool referenceValue(const char *file, const std::string &key, const char *field, long &out) {
    char buf[PP_CAP];
    if (!portPath(PP_DATA, buf, sizeof buf)) return false;
    const std::string text = readAll((fs::path(buf) / "content" / file).string());
    ExtJson j = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return false;
    const ExtJson *e = extJsonGet(&j, "entries");
    const ExtJson *r = e != nullptr ? extJsonGet(e, key.c_str()) : nullptr;
    const ExtJson *v = r != nullptr ? extJsonGet(r, field) : nullptr;
    const bool ok = v != nullptr && v->t == 0;
    if (ok) out = static_cast<long>(v->num);
    extJsonFree(&j);
    return ok;
}

} // namespace

static bool runRecordsTestIn(StageBrowser &b, const std::function<void()> &rescan, std::string &err);

// The proof compares the Studio's English words (the names are built when the index is), so it runs in English whatever the Studio's language is.
bool runRecordsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    const StudioLang before = i18nLanguage();
    i18nSetLanguage(StudioLang::English);
    const bool ok = runRecordsTestIn(b, rescan, err);
    i18nSetLanguage(before);
    rescan();
    return ok;
}

static bool runRecordsTestIn(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack";
    std::string why;

    // 1. the base picker lists the game's names; a technique the game gives no name has the plain fallback (never the placeholder letter)
    const std::vector<RecordBase> techs = recordBaseChoices(b.content, ContentType::Tech, ""), items = recordBaseChoices(b.content, ContentType::Item, "");
    if (techs.size() != 443 || items.size() != 402) return fail(err, "the base picker lists " + std::to_string(techs.size()) + " techniques and " + std::to_string(items.size()) + " items, not 443 and 402");
    int nameless = 0, named = 0;
    for (const RecordBase &t : techs) {
        if (t.title.size() < 2) return fail(err, "technique " + std::to_string(t.id) + " is listed with the placeholder name \"" + t.title + "\"");
        if (t.title == recordPlainFallback(ContentType::Tech, t.id)) nameless++;
        else named++;
    }
    if (nameless == 0 || named == 0) return fail(err, "the technique names are all fallbacks or all real");
    const RecordBase *t225 = nullptr;
    for (const RecordBase &t : techs)
        if (t.id == 225) t225 = &t;
    if (t225 == nullptr || t225->title != recordPlainFallback(ContentType::Tech, 225)) return fail(err, "technique 225 does not have the plain fallback name");
    // an enemy's first technique (BattleTableEntry.techs[0]) has no name in SKLNAM: the game says "Attack!" (first_tech.c), so the Studio names its enemy
    if (t225->title.find("Betamon") == std::string::npos) return fail(err, "technique 225 is not named after its enemy: " + t225->title);
    // S19 / W24: the 244 techniques the game names "a" are the Attacks, listed apart after the named Techniques; techniques 1-52 are each partner form's basic attack
    // (DIGIMON_DATA skills[0], not the row), 129/130 the unused drain, 438 Galacticmon's third technique, the others "Attack of <enemy>".
    if (recordPlainFallback(ContentType::Tech, 4) != "Basic attack of Agumon" || recordPlainFallback(ContentType::Tech, 3) != "Basic attack of Kumamon") return fail(err, "techniques 4 and 3 are \"" + recordPlainFallback(ContentType::Tech, 4) + "\" and \"" + recordPlainFallback(ContentType::Tech, 3) + "\", not the basic attacks of Agumon and Kumamon");
    if (recordPlainFallback(ContentType::Tech, 438) != "Galacticmon's technique 3 (final form)" || recordPlainFallback(ContentType::Tech, 129) != "Unused drain (129)") return fail(err, "techniques 438 and 129 are not named by their use");
    if (t225->title.find("Attack of Betamon") != 0) return fail(err, "technique 225 is \"" + t225->title + "\", not \"Attack of Betamon\"");
    int attacks = 0;
    bool seenAttack = false;
    for (const RecordBase &t : techs) {
        if (t.attack != recordIsAttack(t.id)) return fail(err, "technique " + std::to_string(t.id) + ": the picker and recordIsAttack disagree");
        attacks += t.attack;
        if (t.attack) seenAttack = true;
        else if (seenAttack) return fail(err, "the picker lists named technique " + std::to_string(t.id) + " after the attacks");
    }
    if (attacks != 244 || recordIsAttack(56) || !recordIsAttack(1) || !recordIsAttack(438)) return fail(err, "the attacks are not the 244 the game names \"a\" (" + std::to_string(attacks) + ")");
    if (techs[0].attack) return fail(err, "the first listed technique is an attack");
    // the names of the technique fields (w24-names.md 4)
    if (recordValueName(ContentType::Tech, "element", 2) != "Fire" || recordValueName(ContentType::Tech, "element", 1) != "None" || recordValueName(ContentType::Tech, "icon", 2) != "Physical" ||
        recordValueName(ContentType::Tech, "kind", 3) != "One partner" || recordValueName(ContentType::Tech, "effect", 8) != "HP drain" || recordValueName(ContentType::Tech, "effect", 15).find("(inferred)") == std::string::npos ||
        recordValueName(ContentType::Tech, "family", 8).find("insects") == std::string::npos || recordValueName(ContentType::Tech, "family", 4).find("(inferred)") == std::string::npos ||
        !recordValueName(ContentType::Tech, "mp", 4).empty())
        return fail(err, "a technique field is not named: element 2 \"" + recordValueName(ContentType::Tech, "element", 2) + "\", element 1 \"" + recordValueName(ContentType::Tech, "element", 1) + "\", icon 2 \"" + recordValueName(ContentType::Tech, "icon", 2) + "\", kind 3 \"" + recordValueName(ContentType::Tech, "kind", 3) + "\", effect 8 \"" + recordValueName(ContentType::Tech, "effect", 8) + "\", effect 15 \"" + recordValueName(ContentType::Tech, "effect", 15) + "\", family 4 \"" + recordValueName(ContentType::Tech, "family", 4) + "\"");
    bool by225 = false; // the plain name is searchable too, in whichever language the Studio runs in
    for (const RecordBase &t : recordBaseChoices(b.content, ContentType::Tech, recordPlainFallback(ContentType::Tech, 225))) by225 = by225 || t.id == 225;
    if (!by225) return fail(err, "searching the plain name of technique 225 does not find it");
    const RecordBase *namedItem = nullptr;
    for (const RecordBase &i : items)
        if (i.title.size() >= 5) { namedItem = &i; break; }
    if (namedItem == nullptr) return fail(err, "no item has a name");
    std::string upper = namedItem->title;
    for (char &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    bool found = false;
    for (const RecordBase &i : recordBaseChoices(b.content, ContentType::Item, upper)) found = found || i.id == namedItem->id;
    if (!found) return fail(err, "the base picker does not find item " + std::to_string(namedItem->id) + " by its name \"" + upper + "\"");
    std::printf("records: base picker: %zu techniques (%d named, %d with the plain fallback, e.g. 225 = \"%s\"), %zu items (e.g. %d = \"%s\")\n", techs.size(), named, nameless, t225->title.c_str(),
                items.size(), namedItem->id, namedItem->title.c_str());

    // 2. an original opens read-only with the game's name and values
    RecordDoc d;
    if (!d.open("", ContentType::Item, "dw3:item/" + std::to_string(namedItem->id), &b.content, why)) return fail(err, "open original item: " + why);
    long refPrice = 0;
    const int fPrice = d.fieldOf("price");
    if (fPrice < 0 || d.editable() || d.title() != namedItem->title || d.setField(fPrice, "5", why)) return fail(err, "an original item must open read-only under its name");
    if (!referenceValue("items.json", "dw3:item/" + std::to_string(namedItem->id), "price", refPrice) || d.original(fPrice) != refPrice)
        return fail(err, "the original price is not the exported reference's");
    d.close();

    // 3. New item: from the first usable original (it has an effect), in a content mod; a mod that is not a content mod, a bad key and a taken key are refused
    int usable = 0;
    for (const RecordBase &i : items) {
        RecordDoc o;
        if (o.open("", ContentType::Item, "dw3:item/" + std::to_string(i.id), &b.content, why) && o.fieldOf("effect.amount") >= 0) { usable = i.id; break; }
    }
    if (usable == 0) return fail(err, "no usable item found");
    const std::string key = recordSuggestKey(mod, ContentType::Item, "Test Gadget", usable);
    if (key != "test-gadget") return fail(err, "the suggested key is " + key);
    if (recordCreate("training-field", ContentType::Item, usable, key, why) || !contains(why, "content")) return fail(err, "a mod that is not a content mod was accepted: " + why);
    if (recordCreate(mod, ContentType::Item, usable, "Bad Key", why)) return fail(err, "a bad key was accepted");
    if (recordCreate(mod, ContentType::Item, 9999, key, why)) return fail(err, "a base that is not an original was accepted");
    if (!recordCreate(mod, ContentType::Item, usable, key, why)) return fail(err, "New item: " + why);
    if (recordCreate(mod, ContentType::Item, usable, key, why)) return fail(err, "a taken key was accepted");
    rescan();
    const std::string full = mod + ":" + key;
    const ContentEntry *entry = contentAt(b.content, ContentType::Item, mod, full);
    if (entry == nullptr) return fail(err, full + " is not listed in the content index after New item");
    if (!d.open(mod, ContentType::Item, full, &b.content, why)) return fail(err, "open the new item: " + why);
    const int fSell = d.fieldOf("sellPrice"), fAmount = d.fieldOf("effect.amount"), fKind = d.fieldOf("effect.kind");
    if (fPrice < 0 || fSell < 0 || fAmount < 0 || fKind < 0 || d.baseId() != usable || d.changed() || d.text(0, 0) != "Test gadget") return fail(err, "the new item is not a clean copy of its base");
    std::printf("records: New item %s based on %d \"%s\": %d fields, name \"%s\"\n", full.c_str(), usable, d.baseName().c_str(), d.fields(), d.text(0, 0).c_str());

    // 4. edit: ranges name the limits, then price, sell price, effect and texts; save; the shim's loader makes the same values
    if (d.setField(fPrice, "70000", why) || !namesRange(why, 0, 65535)) return fail(err, "a price of 70000 was accepted or its message lacks the range: " + why);
    std::printf("records: out of range refused: %s\n", why.c_str());
    if (d.setField(fKind, "0", why) || !namesRange(why, 1, 17)) return fail(err, "an effect kind of 0 was accepted or its message lacks the range: " + why);
    if (d.setField(fPrice, "abc", why) || d.setField(fPrice, "-5", why)) return fail(err, "a text that is no whole number was accepted");
    if (d.changed()) return fail(err, "a refused value changed the record");
    if (!d.setField(fPrice, "777", why) || !d.setField(fSell, "123", why) || !d.setField(fAmount, "1234", why)) return fail(err, "set: " + why);
    d.setText(0, 0, "Test Gadget");
    d.setText(0, 2, "Cacharro de prueba");
    d.setText(1, 0, "A test item.");
    d.setText(1, 2, "Un objeto de prueba.");
    if (!d.changed() || d.result(fPrice) != 777 || d.original(fPrice) == 777) return fail(err, "the edit is not shown as a change");
    if (!d.save(why)) return fail(err, "save: " + why);
    if (!d.checked() || !d.loaded() || !d.problems().empty() || d.changed()) return fail(err, "the shim's loader did not accept the saved item: " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
    for (int f = 0; f < d.fields(); f++)
        if (d.loaderValue(f) != d.result(f)) return fail(err, "field " + d.field(f).name + ": the loader made " + std::to_string(d.loaderValue(f)) + ", the form says " + std::to_string(d.result(f)));
    if (d.loaderValue(fPrice) != 777 || d.loaderValue(fSell) != 123 || d.loaderValue(fAmount) != 1234) return fail(err, "the loader's values are not the edited ones");
    std::printf("records: saved %s; the shim's loader accepted it and made price %ld, sell price %ld, effect amount %ld (original price %ld)\n", d.file().c_str(), d.loaderValue(fPrice),
                d.loaderValue(fSell), d.loaderValue(fAmount), d.original(fPrice));

    // 5. round trip: reopen, edit the price again, revert the sell price; the other entry of the file and the member order survive
    d.close();
    if (!d.open(mod, ContentType::Item, full, &b.content, why)) return fail(err, "reopen: " + why);
    if (d.editText(fPrice) != "777" || d.editText(fSell) != "123" || d.editText(fAmount) != "1234" || d.text(0, 2) != "Cacharro de prueba" || d.text(1, 0) != "A test item." || d.changed())
        return fail(err, "the saved edits did not come back");
    if (!d.setField(fPrice, "888", why)) return fail(err, why);
    d.revertField(fSell);
    if (!d.save(why) || !d.loaded() || d.loaderValue(fPrice) != 888 || d.loaderValue(fSell) != d.original(fSell)) return fail(err, "second save: the loader did not take the new price or the reverted sell price");
    const std::string text = readAll(d.file());
    const std::string mine = text.substr(text.find("\"" + key + "\""));
    if (!contains(text, "betamon-ddna") || !contains(mine, "\"price\": 888") || contains(mine, "sellPrice") || !contains(text, "items-v1")) return fail(err, "the saved file lost the other entry or kept the reverted field");
    {
        RecordDoc other;
        if (!other.open(mod, ContentType::Item, mod + ":betamon-ddna", &b.content, why) || other.text(1, 2).empty() || other.editText(other.fieldOf("price")) != "0") return fail(err, "the other item of the file changed");
    }
    std::printf("records: round trip: price 777 -> 888 and the sell price reverted, saved and loaded; the file keeps betamon-ddna\n");
    d.close();

    // 6. a technique: based on one the game gives no name; fields, ranges and the loader
    const std::string tkey = mod + ":spark-bubble";
    if (!d.open(mod, ContentType::Tech, tkey, &b.content, why)) return fail(err, "open " + tkey + ": " + why);
    if (d.baseId() != 225 || d.baseName() != recordPlainFallback(ContentType::Tech, 225) || d.baseName() == "a") return fail(err, "spark-bubble's base is not shown with the plain fallback name");
    const int fMp = d.fieldOf("mp"), fPower = d.fieldOf("power"), fScript = d.fieldOf("script"), fIcon = d.fieldOf("icon"), fHits = d.fieldOf("hitCount");
    if (fMp < 0 || fPower < 0 || fScript < 0 || fIcon < 0 || fHits < 0 || d.editText(fMp) != "24" || d.editText(fPower) != "100") return fail(err, "the technique's fields are not read from its file");
    long refMp = 0;
    if (!referenceValue("techs.json", "dw3:tech/225", "mp", refMp) || d.original(fMp) != refMp) return fail(err, "the original mp is not the exported reference's");
    if (d.setField(fScript, "18", why) || !namesRange(why, 0, 17)) return fail(err, "script 18 was accepted or its message lacks the range: " + why);
    long unused = -1;
    for (long v = 0; v <= 255 && unused < 0; v++)
        if (std::find(d.field(fIcon).allowed.begin(), d.field(fIcon).allowed.end(), v) == d.field(fIcon).allowed.end()) unused = v;
    if (d.field(fIcon).allowed.empty() || unused < 0 || d.setField(fIcon, std::to_string(unused), why)) return fail(err, "an icon no original technique uses was accepted");
    std::printf("records: technique icon %ld refused: %s\n", unused, why.c_str());
    if (!d.setField(fIcon, std::to_string(d.field(fIcon).allowed.front()), why)) return fail(err, "an icon an original uses was refused: " + why);
    if (d.setField(fHits, std::to_string(d.field(fHits).hi + 1), why) || !namesRange(why, 0, d.field(fHits).hi)) return fail(err, "hitCount over the most an original does was accepted");
    d.revertField(fIcon);

    // 7. a description that overflows the game's box is flagged and the form shows what the game shows
    const std::string longText = "A crackling bubble of electricity that floods the whole field and keeps going until nobody is left standing";
    d.setText(1, 0, longText);
    const RecordFit over = d.fit(0);
    if (!over.checked || over.fits || over.px <= over.budget || over.shown.size() < 4 || over.shown.substr(over.shown.size() - 3) != "..." || d.textProblems().empty())
        return fail(err, "an overflowing description was not flagged");
    d.setText(1, 0, "A crackling bubble.");
    const RecordFit ok = d.fit(0);
    if (!ok.checked || !ok.fits || ok.px <= 0 || ok.px > ok.budget || !d.textProblems().empty()) return fail(err, "a short description was flagged");
    std::printf("records: description of %zu characters is %d of %d px: flagged, the game shows \"%s\"; a short one is %d px and fits\n", longText.size(), over.px, over.budget, over.shown.c_str(), ok.px);

    // 8. save the technique with a field changed and a member the form does not edit (learnedBy): the loader takes it and the member stays
    {
        std::string file = readAll(d.file());
        const size_t at = file.find("\"mp\": 24");
        if (at == std::string::npos) return fail(err, "spark-bubble's mp is not where the proof expects it");
        file.insert(at, "\"learnedBy\": { \"3\": { \"slot\": 2, \"level\": 5 }, \"9999\": { \"slot\": 3, \"level\": 5 } },\n      ");
        std::ofstream out(d.file(), std::ios::binary | std::ios::trunc);
        out << file;
    }
    d.close();
    if (!d.open(mod, ContentType::Tech, tkey, &b.content, why)) return fail(err, "reopen the technique: " + why);
    if (!d.setField(d.fieldOf("power"), "150", why)) return fail(err, why);
    d.setText(1, 0, longText);
    if (!d.save(why) || !d.loaded()) return fail(err, "the technique was not loaded: " + (d.problems().empty() ? why : d.problems()[0]));
    bool rejected = false; // the loader's own line about the Digimon the game does not have is shown with the record
    for (const std::string &p : d.problems()) rejected = rejected || (contains(p, "9999") && contains(p, "rejected"));
    if (!rejected) return fail(err, "the loader's rejection of learnedBy 9999 is not among the problems");
    if (d.loaderValue(d.fieldOf("power")) != 150 || d.loaderValue(d.fieldOf("mp")) != 24) return fail(err, "the loader's technique values are not the edited ones");
    if (!contains(readAll(d.file()), "learnedBy") || !contains(readAll(d.file()), "thunder-justice")) return fail(err, "the save dropped learnedBy or the other techniques");
    std::printf("records: technique saved: the loader made power %ld and mp %ld; learnedBy and the other techniques are kept; %zu text warning(s); the loader's own line: %s\n", d.loaderValue(d.fieldOf("power")),
                d.loaderValue(d.fieldOf("mp")), d.textProblems().size(), d.problems()[0].c_str());
    d.close();
    std::printf("studio: records script ok\n");
    return true;
}

// ---- the card form (--studio-test-cards) ----

namespace {

// A 64x64 truecolour picture of 4096 different colours, made here (not art): the red grows to the right, the green downward, the blue along the diagonal.
std::vector<uint8_t> testPicture(int w, int h) {
    std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *p = &rgb[(static_cast<size_t>(y) * w + x) * 3];
            p[0] = static_cast<uint8_t>(x * 255 / (w - 1));
            p[1] = static_cast<uint8_t>(y * 255 / (h - 1));
            p[2] = static_cast<uint8_t>((x + y) * 255 / (w + h - 2));
        }
    return rgb;
}

bool writePng(const std::string &path, const std::vector<uint8_t> &rgb, int w, int h) {
    uint8_t *out = nullptr;
    size_t len = 0;
    if (pngWriteRgb(rgb.data(), w, h, &out, &len) != 0) return false;
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(out), static_cast<std::streamsize>(len));
    std::free(out);
    return f.good();
}

} // namespace

bool runCardsTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    const std::string mod = "betamon-pack";
    std::string why;

    // 1. the base picker lists the game's card names
    const std::vector<RecordBase> cards = recordBaseChoices(b.content, ContentType::Card, "");
    if (cards.size() != 314) return fail(err, "the base picker lists " + std::to_string(cards.size()) + " cards, not 314");
    for (const RecordBase &c : cards)
        if (c.title.size() < 2) return fail(err, "card " + std::to_string(c.id) + " is listed with the name \"" + c.title + "\"");
    bool spear = false;
    for (const RecordBase &c : recordBaseChoices(b.content, ContentType::Card, "SACRED spear")) spear = spear || (c.id == 1 && c.title == "Sacred Spear");
    bool byNumber = false;
    for (const RecordBase &c : recordBaseChoices(b.content, ContentType::Card, "101")) byNumber = byNumber || c.id == 101;
    if (!spear || !byNumber) return fail(err, "the base picker does not find card 1 by its name or card 101 by its number");
    std::printf("records: card base picker: %zu cards (1 = \"%s\", 101 = \"%s\")\n", cards.size(), cards[0].title.c_str(), cards[100].title.c_str());

    // 2. an original opens read-only with the game's values (the export's, an independent source)
    RecordDoc d;
    if (!d.open("", ContentType::Card, "dw3:card/101", &b.content, why)) return fail(err, "open original card: " + why);
    long ref = 0;
    const int fAp = d.fieldOf("ap"), fHp = d.fieldOf("hp");
    if (d.editable() || fAp < 0 || d.setField(fAp, "5", why) || !referenceValue("cards.json", "dw3:card/101", "ap", ref) || d.original(fAp) != ref || d.original(fHp) <= 0 || d.text(0, 0) != "Wormmon")
        return fail(err, "an original card must open read-only with the export's values and its name");
    d.close();

    // 3. New card: refused for a mod that is not a content mod, a bad key, an original's picture folder name, a base that is no card, a taken key
    const std::string key = recordSuggestKey(mod, ContentType::Card, "Test Wormmon", 101);
    if (key != "test-wormmon") return fail(err, "the suggested key is " + key);
    if (recordCreate("training-field", ContentType::Card, 101, key, why) || !contains(why, "content")) return fail(err, "a mod that is not a content mod was accepted: " + why);
    if (recordCreate(mod, ContentType::Card, 101, "Bad Key", why)) return fail(err, "a bad key was accepted");
    if (recordCreate(mod, ContentType::Card, 101, "c012", why)) return fail(err, "an original's picture folder name was accepted as a new card");
    if (recordCreate(mod, ContentType::Card, 9999, key, why) || recordCreate(mod, ContentType::Card, 315, key, why)) return fail(err, "a base that is not an original card was accepted");
    if (!recordCreate(mod, ContentType::Card, 101, key, why)) return fail(err, "New card: " + why);
    if (recordCreate(mod, ContentType::Card, 101, key, why)) return fail(err, "a taken key was accepted");
    rescan();
    const std::string full = mod + ":" + key;
    if (contentAt(b.content, ContentType::Card, mod, full) == nullptr) return fail(err, full + " is not listed in the content index after New card");
    if (!d.open(mod, ContentType::Card, full, &b.content, why)) return fail(err, "open the new card: " + why);
    const int fColor = d.fieldOf("color"), fKind = d.fieldOf("kind"), fLevel = d.fieldOf("level"), fPrice = d.fieldOf("price"), fRank = d.fieldOf("rank"), fCond = d.fieldOf("effect.condition");
    if (fAp < 0 || fHp < 0 || fColor < 0 || fKind < 0 || fLevel < 0 || fPrice < 0 || fRank < 0 || fCond < 0 || d.baseId() != 101 || d.changed() || d.text(0, 0) != "Test wormmon" ||
        d.baseName() != "Wormmon" || d.original(fPrice) != 1)
        return fail(err, "the new card is not a clean copy of its base");
    std::printf("records: New card %s based on 101 \"%s\": %d fields, name \"%s\"\n", full.c_str(), d.baseName().c_str(), d.fields(), d.text(0, 0).c_str());

    // 4. ranges: the shim's own limits, named in the message; nothing changes on a refusal
    if (d.setField(fAp, "100", why) || !namesRange(why, 0, 99)) return fail(err, "an AP of 100 was accepted or its message lacks the range: " + why);
    std::printf("records: out of range refused: %s\n", why.c_str());
    if (d.setField(fCond, "256", why) || !namesRange(why, 0, 255)) return fail(err, "an effect condition of 256 was accepted or its message lacks the range: " + why);
    if (d.setField(fKind, "17", why) || !namesRange(why, 0, 16)) return fail(err, "a kind of 17 was accepted or its message lacks the range: " + why);
    if (d.setField(fColor, "0", why) || !namesRange(why, 1, 6)) return fail(err, "a colour of 0 was accepted or its message lacks the range: " + why);
    if (d.setField(fPrice, "32768", why) || d.setField(fAp, "abc", why) || d.setField(fAp, "-5", why)) return fail(err, "a bad price or a text that is no number was accepted");
    if (d.setLike("61", why) || !contains(why, "60")) return fail(err, "an effect copied from card 61 was accepted: " + why);
    if (d.setScript("3, 999", why) || d.setScript("3, x", why)) return fail(err, "a script with a step out of 1..174 was accepted");
    if (d.changed()) return fail(err, "a refused value changed the record");

    // 5. edit, save: the shim's loader makes the same values
    if (!d.setField(fAp, "40", why) || !d.setField(fHp, "33", why) || !d.setField(fLevel, "3", why) || !d.setField(fPrice, "120", why) || !d.setField(fRank, "200", why)) return fail(err, "set: " + why);
    d.setText(0, 0, "Test Wormmon");
    d.setText(0, 1, "Wormmon de prueba");
    d.setText(0, 2, "Wormmon de prueba");
    d.setText(1, 0, "A test card.");
    d.setText(1, 2, "Una carta de prueba.");
    if (!d.changed() || d.result(fAp) != 40 || d.original(fAp) == 40) return fail(err, "the edit is not shown as a change");
    if (!d.save(why)) return fail(err, "save: " + why);
    if (!d.checked() || !d.loaded() || !d.problems().empty() || d.changed()) return fail(err, "the shim's loader did not accept the saved card: " + (d.problems().empty() ? std::string("not loaded") : d.problems()[0]));
    for (int f = 0; f < d.fields(); f++)
        if (d.loaderValue(f) != d.result(f)) return fail(err, "field " + d.field(f).name + ": the loader made " + std::to_string(d.loaderValue(f)) + ", the form says " + std::to_string(d.result(f)));
    if (d.loaderValue(fAp) != 40 || d.loaderValue(fHp) != 33 || d.loaderValue(fPrice) != 120 || d.loaderValue(fRank) != 200) return fail(err, "the loader's values are not the edited ones");
    std::printf("records: saved %s; the shim's loader accepted it and made AP %ld, HP %ld, price %ld, rank %ld (original AP %ld, price %ld)\n", d.file().c_str(), d.loaderValue(fAp), d.loaderValue(fHp),
                d.loaderValue(fPrice), d.loaderValue(fRank), d.original(fAp), d.original(fPrice));
    {
        const std::string text = readAll(d.file());
        if (!contains(text, "cards-card-v1") || !contains(text, "\"name\": \"" + key + "\"") || !contains(text, "\"base\": \"dw3:card/101\"") || !contains(text, "\"title\"") || contains(text, "\"effect\""))
            return fail(err, "the saved card.json is not in the card format: " + text);
    }

    // 6. an option card: the effect (copied from card 12, then overridden) and its script, loaded back
    const std::string okey = "gold-test";
    if (!recordCreate(mod, ContentType::Card, 5, okey, why)) return fail(err, "New option card: " + why);
    rescan();
    RecordDoc o;
    if (!o.open(mod, ContentType::Card, mod + ":" + okey, &b.content, why)) return fail(err, "open the option card: " + why);
    const int oTarget = o.fieldOf("effect.target");
    RecordDoc twelve;
    if (!twelve.open("", ContentType::Card, "dw3:card/12", &b.content, why)) return fail(err, why);
    const long cond12 = twelve.original(twelve.fieldOf("effect.condition")), target5 = o.original(oTarget);
    if (!o.setLike("12", why) || !o.setField(oTarget, "2", why) || !o.setScript("3, 7", why) || !o.save(why)) return fail(err, "set the effect: " + why);
    if (!o.loaded() || !o.problems().empty()) return fail(err, "the loader did not accept the option card's effect: " + (o.problems().empty() ? std::string("not loaded") : o.problems()[0]));
    if (o.loaderValue(o.fieldOf("effect.condition")) != cond12 || o.loaderValue(oTarget) != 2 || o.loaderScriptText() != "3, 7")
        return fail(err, "the loader's effect is not card 12's with target 2 and script 3, 7 (condition " + std::to_string(o.loaderValue(o.fieldOf("effect.condition"))) + ", script " + o.loaderScriptText() + ")");
    if (o.resultScriptText() != "3, 7" || o.originalScriptText() == "3, 7") return fail(err, "the form's script lines are wrong");
    std::printf("records: option card %s: effect copied from card 12 (condition %ld), target %ld instead of %ld, script %s: loaded\n", okey.c_str(), o.loaderValue(o.fieldOf("effect.condition")),
                o.loaderValue(oTarget), target5, o.loaderScriptText().c_str());
    if (!contains(readAll(o.file()), "\"like\": \"dw3:card/12\"") || !contains(readAll(o.file()), "\"script\": [3, 7]")) return fail(err, "the option card's file lacks the effect members");
    o.close();
    twelve.close();

    // 7. the face: a picture of 4096 colours, 64x64, made here, becomes the 32x32 card face of at most 256 colours and the loader reads it
    const std::string tmp = (fs::temp_directory_path() / "dw3-card-face-test.png").string();
    const std::vector<uint8_t> big = testPicture(64, 64);
    if (!writePng(tmp, big, 64, 64)) return fail(err, "could not write the test picture " + tmp);
    FaceSource src;
    CardFace face;
    if (!cardFaceLoadFile(tmp, src, why) || src.w != 64 || src.h != 64) return fail(err, "the test picture was not read: " + why);
    if (!cardFaceReduce(src, face, why)) return fail(err, "reduce: " + why);
    if (face.px.size() != 1024 || face.colors < 2 || face.colors > 256 || face.sourceColors <= 256 || face.cropped || !face.resized || face.transparent)
        return fail(err, "the reduced face is not 32x32 with at most 256 colours cut from more: " + std::to_string(face.colors) + " colours from " + std::to_string(face.sourceColors));
    long err5 = 0, n = 0; // the picture is what the average of the 2x2 source pixels says, within what 5 bits and the palette cut allow
    const std::vector<uint8_t> shown = cardFaceRgba(face);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
            for (int c = 0; c < 3; c++) {
                int sum = 0;
                for (int dy = 0; dy < 2; dy++)
                    for (int dx = 0; dx < 2; dx++) sum += big[(static_cast<size_t>(y * 2 + dy) * 64 + x * 2 + dx) * 3 + c];
                err5 += std::abs(sum / 4 - shown[(static_cast<size_t>(y) * 32 + x) * 4 + c]);
                n++;
            }
    if (err5 / n > 12) return fail(err, "the reduced face is far from the picture: mean error " + std::to_string(err5 / n));
    if (d.faceAccepted() || d.hasFace()) return fail(err, "the card has a face before one was saved");
    if (!d.saveFace(face, why)) return fail(err, "save face: " + why);
    if (!d.hasFace() || !d.loaded() || !d.faceAccepted() || !d.problems().empty())
        return fail(err, "the shim's loader did not read the saved face: " + (d.problems().empty() ? std::string("not accepted") : d.problems()[0]));
    {
        const std::string png = readAll(d.facePath());
        PngImage pi{};
        char w[96];
        if (pngReadIndexed(reinterpret_cast<const uint8_t *>(png.data()), png.size(), &pi, w, sizeof w) != 0 || pi.w != 32 || pi.h != 32 || pi.nPal != face.colors)
            return fail(err, std::string("the saved face.png is not a 32x32 indexed picture of the reduced colours: ") + w);
        pngImageFree(&pi);
    }
    std::printf("records: face: 64x64 picture of %d colours reduced to 32x32 with %d colours (mean error %ld/255); saved %s and read by the loader\n", face.sourceColors, face.colors, err5 / n,
                d.facePath().c_str());
    // a picture that is not square is cut to a centred square; a picture with transparency keeps colour 0 clear
    {
        const std::vector<uint8_t> wide = testPicture(48, 32);
        FaceSource ws;
        CardFace wf;
        if (!writePng(tmp, wide, 48, 32) || !cardFaceLoadFile(tmp, ws, why) || !cardFaceReduce(ws, wf, why) || !wf.cropped || wf.resized) return fail(err, "a 48x32 picture was not cut to a square");
        FaceSource cs = ws;
        for (size_t i = 3; i < cs.rgba.size(); i += 4) cs.rgba[i] = ((i / 4) % 48 >= 8 && (i / 4) % 48 < 16) ? 0 : 255; // source columns 8..15: the left of the centred square
        CardFace tf;
        if (!cardFaceReduce(cs, tf, why) || !tf.transparent || tf.px[0] != 0 || tf.px[31] == 0) return fail(err, "transparency was not kept");
        std::vector<uint8_t> tp;
        if (!cardFaceEncodePng(tf, tp, why)) return fail(err, why);
        PngImage pi{};
        char w[96];
        if (pngReadIndexed(tp.data(), tp.size(), &pi, w, sizeof w) != 0 || pi.nAlpha < 1 || pi.alpha[0] != 0) return fail(err, "the transparent colour was not written to the PNG");
        pngImageFree(&pi);
    }
    std::error_code ec;
    fs::remove(tmp, ec);
    if (!writePng(tmp, std::vector<uint8_t>(12, 0), 2, 2)) return fail(err, "could not write the 2x2 picture");
    {
        FaceSource tiny;
        CardFace tf;
        if (!cardFaceLoadFile(tmp, tiny, why) || !cardFaceReduce(tiny, tf, why) || tf.px.size() != 1024 || tf.colors != 1) return fail(err, "a 2x2 picture was not enlarged to the card face");
    }
    fs::remove(tmp, ec);

    // 8. the table rows of this mod that name the card (read only: the form links to the table editor)
    {
        const std::string dir = fs::path(d.file()).parent_path().parent_path().parent_path().string();
        fs::create_directories(fs::path(dir) / "tables", ec);
        std::ofstream t(fs::path(dir) / "tables" / "card_shop_stock.json", std::ios::binary | std::ios::trunc);
        t << "{\"format\": \"card_shop_stock-v1\", \"rows\": {\"49\": {\"cards\": {\"add\": [\"" << full << "\"]}}, \"50\": {\"cards\": [1, 2]}}}\n";
        t.close();
        const std::vector<RecordDoc::TableRef> refs = d.tableRefs();
        if (refs.size() != 1 || refs[0].table != "card_shop_stock" || refs[0].row != "49") return fail(err, "the form does not list the shop row that names the card");
        std::printf("records: table rows naming %s: %s row %s\n", full.c_str(), refs[0].table.c_str(), refs[0].row.c_str());
    }

    // 9. round trip: reopen, edit the price again, revert the AP; the file keeps the face and the other card
    d.close();
    if (!d.open(mod, ContentType::Card, full, &b.content, why)) return fail(err, "reopen: " + why);
    if (d.editText(fAp) != "40" || d.editText(fPrice) != "120" || d.text(0, 2) != "Wormmon de prueba" || d.text(1, 0) != "A test card." || d.changed() || !d.hasFace())
        return fail(err, "the saved edits did not come back");
    if (!d.setField(fPrice, "250", why)) return fail(err, why);
    d.revertField(fAp);
    if (!d.save(why) || !d.loaded() || !d.faceAccepted() || d.loaderValue(fPrice) != 250 || d.loaderValue(fAp) != d.original(fAp)) return fail(err, "second save: the loader did not take the new price or the reverted AP");
    if (contains(readAll(d.file()), "\"ap\"") || !contains(readAll(d.file()), "\"price\": 250")) return fail(err, "the saved file kept the reverted field");
    RecordDoc again;
    if (!again.open(mod, ContentType::Card, mod + ":" + okey, &b.content, why) || again.like() != 12 || again.scriptText() != "3, 7") return fail(err, "the other card of the mod changed");
    std::printf("records: round trip: price 40 -> 250 and the AP reverted, saved and loaded; the face stays; the option card keeps its effect\n");
    d.close();
    std::printf("studio: cards script ok\n");
    return true;
}
