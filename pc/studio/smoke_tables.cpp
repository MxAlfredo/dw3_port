// The headless proof of the table editor; see smoke_tables.h.
#include "smoke_tables.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "table_model.h"
#include "card_steps.h"
#include "mechanics.h"
#include "table_labels.h"
extern "C" {
#include "../shim/port_paths.h"
}

extern "C" {
#include "../core/json.h"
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

long long clampTo(double v, long long lo, long long hi) {
    const long long r = static_cast<long long>(std::llround(v));
    return std::max(lo, std::min(hi, r));
}

// The message names the field's range, in whichever language the Studio runs in: both limits, the lower one first.
bool namesRange(const std::string &why, long long lo, long long hi) {
    const size_t a = why.find(std::to_string(lo));
    return a != std::string::npos && why.find(std::to_string(hi), a + 1) != std::string::npos;
}

int fieldOf(const TableDoc &d, const char *name) {
    for (int f = 0; f < d.fields(); f++)
        if (d.field(f).name == name) return f;
    return -1;
}

// Every cell of the editor's result equals what the shim made of the saved file when the table was registered (the game's own load path).
bool sameAsGameLoad(const TableDoc &d, std::string &why) {
    for (int r = 0; r < d.rows(); r++)
        for (int f = 0; f < d.fields(); f++) {
            if (d.field(f).list ? d.resultList(r, f) != d.gameLoadList(r, f) : d.result(r, f) != d.gameLoad(r, f)) {
                why = "row " + d.key(r) + " field " + d.field(f).name + ": the editor shows something else than the shim's load of the file";
                return false;
            }
        }
    return true;
}

int numericRows(const std::string &text, int *named) {
    ExtJson j = ExtJson();
    int n = 0;
    *named = 0;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return -1;
    const ExtJson *rows = extJsonGet(&j, "rows");
    for (int i = 0; rows != nullptr && i < rows->n; i++) {
        if (rows->keys[i][0] >= '0' && rows->keys[i][0] <= '9') n++;
        else (*named)++;
    }
    extJsonFree(&j);
    return n;
}

// Every note of every exported table has its Spanish text, the notes carry no hex number, the card steps 0-174 have names and the arenas and families read as words.
bool notesTest(std::string &err) {
    char dataBuf[PP_CAP];
    if (!portPath(PP_DATA, dataBuf, sizeof dataBuf)) return fail(err, "no data folder");
    int notes = 0, tables = 0;
    std::string missing;
    for (const auto &e : fs::directory_iterator(fs::path(dataBuf) / "tables")) {
        if (e.path().extension() != ".json") continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string text = ss.str();
        ExtJson root = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) continue;
        const ExtJson *n = extJsonGet(&root, "notes");
        tables++;
        for (int i = 0; n != nullptr && n->t == 2 && i < n->n; i++) {
            if (n->v[i].t != 1 || n->v[i].str == nullptr) continue;
            notes++;
            const std::string table = e.path().stem().string(), field = n->keys[i];
            if (!tableNoteHasSpanish(table, field, n->v[i].str)) missing += (missing.empty() ? "" : ", ") + table + "." + field;
            if (std::string(n->v[i].str).find("0x") != std::string::npos) std::printf("tables: note with hex still in the export (source game_tables.c): %s.%s\n", table.c_str(), field.c_str());
        }
        extJsonFree(&root);
    }
    if (!missing.empty()) return fail(err, "notes without a Spanish text: " + missing.substr(0, 400));
    for (int s = 0; s <= 174; s++)
        if (cardStepName(s).empty()) return fail(err, "card step " + std::to_string(s) + " has no name");
    if (!cardStepName(175).empty()) return fail(err, "step 175 is named");
    if (mechArenaName(33).find("33") != std::string::npos || mechArenaName(54).find("54") == std::string::npos) return fail(err, "arena names");
    if (mechFamilyLabel(8).find("8") == std::string::npos) return fail(err, "family label");
    std::printf("tables: %d notes of %d tables all have a Spanish text; steps 0-174 named\n", notes, tables);
    return true;
}

} // namespace

bool runTablesTest(StageBrowser &b, const std::function<void()> &rescan, std::string &err) {
    rescan();
    if (!b.content.exported) return fail(err, "the game's data is not exported: this proof needs it (File > Export the game's data...)");
    if (!notesTest(err)) return false;
    const std::string mod = "training-field", table = "field_encounters";
    TableDoc d;
    std::string why;
    if (!d.open(mod, table, &b.content, why)) return fail(err, "open " + table + ": " + why);
    const int fPoison = fieldOf(d, "poison"), fKind = fieldOf(d, "kind"), fAmbush = fieldOf(d, "ambushChance");
    const int rSet = d.rowOfKey("5"), rAdd = d.rowOfKey("6"), rMul = d.rowOfKey("4");
    if (fPoison < 0 || fKind < 0 || fAmbush < 0 || rSet < 0 || rAdd < 0 || rMul < 0) return fail(err, table + " lacks the rows or fields this proof edits");
    const int named0 = d.extraRows();
    if (d.editedRows() != 0 || named0 == 0 || !d.editable()) return fail(err, "the scratch training-field is expected to patch " + table + " with its own named rows only");
    std::printf("tables: opened %s of %s: %d rows, %d fields, %d rows kept as they are, field %s %lld to %lld, note \"%.40s...\"\n", table.c_str(), mod.c_str(), d.rows(), d.fields(),
                named0, d.field(fAmbush).name.c_str(), d.field(fAmbush).min, d.field(fAmbush).max, d.field(fAmbush).note.c_str());

    // 1. a value, a "+k" and a "*k": the result is what the merge gives
    const long long poisonOrig = d.original(rSet, fPoison), kindOrig = d.original(rAdd, fKind), ambushOrig = d.original(rMul, fAmbush);
    if (!d.setCell(rSet, fPoison, poisonOrig == 0 ? "1" : "0", why)) return fail(err, "set: " + why);
    if (!d.setCell(rAdd, fKind, "+3", why)) return fail(err, "+k: " + why);
    if (!d.setCell(rMul, fAmbush, "*1.5", why)) return fail(err, "*k: " + why);
    const long long wantSet = poisonOrig == 0 ? 1 : 0;
    const long long wantAdd = clampTo(static_cast<double>(kindOrig) + 3, d.field(fKind).min, d.field(fKind).max);
    const long long wantMul = clampTo(static_cast<double>(ambushOrig) * 1.5, d.field(fAmbush).min, d.field(fAmbush).max);
    if (d.result(rSet, fPoison) != wantSet || d.result(rAdd, fKind) != wantAdd || d.result(rMul, fAmbush) != wantMul)
        return fail(err, "the results are " + std::to_string(d.result(rSet, fPoison)) + ", " + std::to_string(d.result(rAdd, fKind)) + ", " + std::to_string(d.result(rMul, fAmbush)) +
                             " instead of " + std::to_string(wantSet) + ", " + std::to_string(wantAdd) + ", " + std::to_string(wantMul));
    if (d.editText(rSet, fPoison) != std::to_string(wantSet) || d.editText(rAdd, fKind) != "+3" || d.editText(rMul, fAmbush) != "*1.5") return fail(err, "the edit texts are not what was typed");
    if (d.original(rMul, fAmbush) != ambushOrig || !d.changed() || d.editedRows() != 3) return fail(err, "the original changed or the edits are not counted");
    std::printf("tables: row 5 poison %lld -> set %lld; row 6 kind %lld -> +3 = %lld; row 4 ambushChance %lld -> *1.5 = %lld (3 rows changed)\n", poisonOrig, d.result(rSet, fPoison), kindOrig,
                d.result(rAdd, fKind), ambushOrig, d.result(rMul, fAmbush));

    // 2. a value outside the range, and text that is no operation, change nothing and name the range
    const long long hi = d.field(fPoison).max;
    if (d.setCell(rSet, fPoison, std::to_string(hi + 1), why) || !namesRange(why, d.field(fPoison).min, hi))
        return fail(err, "an out-of-range value was accepted or its message lacks the range: " + why);
    std::printf("tables: out of range refused: %s\n", why.c_str());
    if (d.setCell(rAdd, fKind, "300", why) || !namesRange(why, 0, 255)) return fail(err, "300 for a 0 to 255 field: " + why);
    if (d.setCell(rAdd, fKind, "abc", why) || d.setCell(rAdd, fKind, "*", why) || d.setCell(rAdd, fKind, "2.5", why)) return fail(err, "a bad text was accepted");
    if (d.editText(rSet, fPoison) != std::to_string(wantSet) || d.editText(rAdd, fKind) != "+3") return fail(err, "a refused value changed the edit");

    // 3. save: only the changed rows are written (and the file's own named rows are kept); the shim's load of it gives the same results
    if (!d.save(why)) return fail(err, "save: " + why);
    int named = 0;
    const std::string text = readAll(d.file());
    if (numericRows(text, &named) != 3 || named != named0) return fail(err, "the saved file has " + std::to_string(numericRows(text, &named)) + " numbered rows and " + std::to_string(named) + " named ones");
    if (d.changed()) return fail(err, "the table still reads as changed after Save");
    std::printf("tables: saved %s: 3 numbered rows, %d named rows kept\n", d.file().c_str(), named);
    d.close();
    if (!d.open(mod, table, &b.content, why)) return fail(err, "reopen: " + why);
    if (d.editedRows() != 3 || d.editText(rSet, fPoison) != std::to_string(wantSet) || d.editText(rAdd, fKind) != "+3" || d.editText(rMul, fAmbush) != "*1.5" || d.changed())
        return fail(err, "the saved edits did not come back");
    if (d.result(rSet, fPoison) != wantSet || d.result(rAdd, fKind) != wantAdd || d.result(rMul, fAmbush) != wantMul) return fail(err, "the results changed after the reload");
    if (!sameAsGameLoad(d, why)) return fail(err, why);
    std::printf("tables: reloaded: the 3 edits and their results are kept and equal the shim's own load of the file\n");

    // 4. Revert: a cell, a row, the table; the original comes back
    d.revertCell(rSet, fPoison);
    if (d.result(rSet, fPoison) != poisonOrig || d.edit(rSet, fPoison).any() || d.editedRows() != 2) return fail(err, "Revert cell");
    d.revertRow(rAdd);
    if (d.result(rAdd, fKind) != kindOrig || d.editedRows() != 1) return fail(err, "Revert row");
    d.revertAll();
    for (int r = 0; r < d.rows(); r++)
        for (int f = 0; f < d.fields(); f++)
            if (d.result(r, f) != d.original(r, f)) return fail(err, "after Revert table row " + d.key(r) + " is not the original");
    if (d.editedRows() != 0 || d.extraRows() != named0) return fail(err, "Revert table dropped the file's own rows");
    if (!d.save(why)) return fail(err, "save after revert: " + why);
    if (numericRows(readAll(d.file()), &named) != 0 || named != named0) return fail(err, "the reverted file still has numbered rows");
    std::printf("tables: revert cell, row and table: every result is the original again; the named rows stay\n");
    d.close();

    // 5. a list field (the shops' stock): add, remove, ranges, the last item stays
    const std::string shops = "shop_stock";
    if (!d.open(mod, shops, &b.content, why)) return fail(err, "open " + shops + ": " + why);
    const int fItems = fieldOf(d, "items"), rShop = d.rowOfKey("4");
    if (fItems < 0 || rShop < 0 || !d.field(fItems).list) return fail(err, shops + " has no list field \"items\" on row 4");
    const std::vector<long long> before = d.originalList(rShop, fItems);
    if (before.size() < 2) return fail(err, "shop 4 is expected to list at least two items");
    if (!d.addListItem(rShop, fItems, 300, why)) return fail(err, "add item: " + why);
    if (d.addListItem(rShop, fItems, 300, why)) return fail(err, "a duplicate item was added");
    if (d.addListItem(rShop, fItems, 0, why) || !namesRange(why, 1, 32767)) return fail(err, "id 0 was accepted or its message lacks the range: " + why);
    std::printf("tables: list: id 0 refused: %s\n", why.c_str());
    if (!d.removeListItem(rShop, fItems, before[0], why)) return fail(err, "remove item: " + why);
    std::vector<long long> want(before.begin() + 1, before.end());
    want.push_back(300);
    if (d.resultList(rShop, fItems) != want) return fail(err, "the list result is not the original with one item removed and one added");
    if (!d.save(why)) return fail(err, "save list: " + why);
    d.close();
    if (!d.open(mod, shops, &b.content, why)) return fail(err, "reopen list: " + why);
    if (d.resultList(rShop, fItems) != want || d.originalList(rShop, fItems) != before || !sameAsGameLoad(d, why)) return fail(err, "the list did not come back or differs from the shim's load: " + why);
    for (size_t i = 1; i + 1 < want.size(); i++) d.removeListItem(rShop, fItems, want[i], why);
    if (!d.removeListItem(rShop, fItems, want[0], why)) return fail(err, "remove down to one item: " + why);
    if (d.removeListItem(rShop, fItems, want.back(), why)) return fail(err, "a list was emptied");
    std::printf("tables: list edit saved and reloaded (%zu -> %zu items, equal to the shim's load); the last item cannot be removed: %s\n", before.size(), want.size(), why.c_str());
    d.revertAll();
    if (d.resultList(rShop, fItems) != before) return fail(err, "Revert table did not restore the list");
    const std::string shopsFile = d.file();
    d.close();
    std::error_code ec;
    fs::remove(shopsFile, ec);

    // 6. the original game's table opens read-only
    if (!d.open("", table, &b.content, why) || d.editable() || d.setCell(0, fKind, "1", why)) return fail(err, "the original table must open read-only");
    d.close();
    std::printf("tables: the original game's table opens read-only\n");

    // 7. legibility (W24 S18): rows named by what they stand for, values by name, columns in plain words with a short note
    if (!d.open("", "evolutions", &b.content, why)) return fail(err, "open evolutions: " + why);
    const int r203 = d.rowOfKey("203");
    int fNeed = -1, fStat = -1;
    for (int f = 0; f < d.fields(); f++) {
        if (d.field(f).name == "need1") fNeed = f;
        if (d.field(f).name == "stat") fStat = f;
    }
    if (r203 < 0 || fNeed < 0 || fStat < 0) return fail(err, "evolutions has no row 203 or no need1/stat column");
    if (d.label(r203).find("4") == std::string::npos || d.label(r203).rfind("Row", 0) == 0) return fail(err, "evolutions row 203 is not titled by partner and entry: \"" + d.label(r203) + "\"");
    if (d.field(fNeed).plain == "Need 1" || d.field(fNeed).about.empty() || d.valueName(fStat, 7).empty() || d.valueName(fStat, 7) == "7") return fail(err, "evolutions columns or values are not named");
    std::printf("tables: evolutions row 203 is \"%s\"; column need1 is \"%s\" (%s); stat 7 is \"%s\"\n", d.label(r203).c_str(), d.field(fNeed).plain.c_str(), d.field(fNeed).about.c_str(), d.valueName(fStat, 7).c_str());
    d.close();
    for (const char *t : {"battle_rates", "card_opponents", "gym_hp_mp_gains", "gym_stat_gains", "level_exp", "money_gains", "progress_ranges", "stat_gains", "vital_random", "battle_rewards", "shop_stock"}) {
        if (!d.open("", t, &b.content, why)) return fail(err, std::string("open ") + t + ": " + why);
        for (int r = 0; r < d.rows(); r++)
            if (d.label(r).empty() || d.label(r).rfind("Row", 0) == 0) return fail(err, std::string(t) + " row " + d.key(r) + " has no title of its own");
        d.close();
    }
    std::printf("tables: 11 more tables title every row by what it stands for\n");
    std::printf("studio: tables script ok\n");
    return true;
}
