// The texts of the whole game; see game_texts.h.
#include "game_texts.h"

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
#include "records_model.h"
#include "talk_text.h"

extern "C" {
#include "../core/json.h"
#include "../shim/port_paths.h"
#include "../shim/text_codec.h"
#include "../shim/text_data.h"
#include "../shim/text_reflow.h"
}

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string readAll(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// tdLangDir order: eng fra ita ger spa (TD_ENG..TD_SPA).
int tdLangOf(int lang) { return lang; }

// The key of a line inside a file: the part (-1 for a flat file) and the index.
long long keyOf(int part, int index) { return static_cast<long long>(part + 1) * 100000 + index; }

// The layout of the boxes (localization/layout.json, next to the es-419 overlay folder: the file tdStart reads); parsed once.
const TrLayout *layout() {
    static TrLayout lay;
    static bool tried = false, ok = false;
    if (!tried) {
        tried = true;
        char l10n[PP_CAP];
        if (portPathsL10n(l10n, sizeof l10n)) {
            const std::string text = readAll(fs::path(l10n).parent_path() / "layout.json");
            char err[200];
            std::memset(&lay, 0, sizeof lay);
            ok = !text.empty() && trLayoutParse(text.data(), text.size(), &lay, err, sizeof err) == 0;
        }
    }
    return ok ? &lay : nullptr;
}

// The bytes the game stores for a line: the {speaker-of:...} prefix a mod text may start with is not text (it is replaced by the label of another file's entry).
bool encodeLine(const std::string &line, std::vector<uint8_t> &out, std::string &why) {
    std::string text = line;
    char file[48];
    int entry = 0, bad = 0;
    const char *rest = nullptr;
    if (tcSpeakerRef(text.c_str(), file, sizeof file, &entry, &rest, &bad)) text = rest;
    char *raw = tcUglify(text.c_str());
    if (raw == nullptr) {
        why = tr("out of memory");
        return false;
    }
    uint8_t *enc = nullptr;
    size_t len = 0;
    char err[240];
    const int rc = tcEncode(raw, &enc, &len, err, sizeof err);
    std::free(raw);
    if (rc != 0) {
        why = err;
        std::free(enc);
        return false;
    }
    out.assign(enc, enc + len);
    std::free(enc);
    return true;
}

const TrEntryRule *entryRuleOf(const TrFileRule *rule, int part, int index) {
    for (int i = 0; i < rule->entryCount; i++)
        if (rule->entries[i].part == part && rule->entries[i].index == index) return &rule->entries[i];
    return nullptr;
}

struct Parsed {
    std::vector<std::pair<std::pair<int, int>, std::string>> strings; // (part, index), text
    std::string format;
};

// The strict reader of the game (text_codec.h) over a file's text.
bool parseFile(const std::string &text, Parsed &out, std::string &why) {
    TcJson j;
    std::memset(&j, 0, sizeof j);
    char err[300];
    if (tcJsonParse(text.data(), text.size(), &j, err, sizeof err) != 0) {
        why = err;
        return false;
    }
    out.format = j.format != nullptr ? j.format : "";
    for (int i = 0; i < j.count; i++) out.strings.push_back({{j.strings[i].part, j.strings[i].index}, j.strings[i].text != nullptr ? j.strings[i].text : ""});
    tcJsonFree(&j);
    return true;
}

} // namespace

const char *gameTextLangCode(int lang) { return lang >= 0 && lang < kGameTextLangs ? tdLangDir(tdLangOf(lang)) : ""; }

std::string gameTextLangLabel(int lang) {
    switch (lang) {
    case 0: return std::string(tr("English")) + " (eng)";
    case 1: return std::string(tr("French")) + " (fra)";
    case 2: return std::string(tr("Italian")) + " (ita)";
    case 3: return std::string(tr("German")) + " (ger)";
    case 4: return std::string(tr("Spanish")) + " (spa)";
    }
    return "";
}

int gameTextFiles() { return TD_FILES; }

// What a text file is for, in the UI language ("ITMNAM" -> "Item names"); the file's own name stays in the tooltips. The dialogue files are numbered by scene group.
std::string gameTextTitle(const std::string &base) {
    static const struct {
        const char *file, *title;
    } names[] = {{"AMTMAP", TR_NOOP("Map place names")},          {"ASKMAP", TR_NOOP("Map place names (second list)")}, {"CARDGM", TR_NOOP("Card game messages")},
                 {"CARDNM", TR_NOOP("Card names")},              {"CARDST", TR_NOOP("Card effect descriptions")},     {"CRDABM", TR_NOOP("Card album menu")},
                 {"CRDDEK", TR_NOOP("Card deck menu")},          {"CRDSHP", TR_NOOP("Card shop")},                    {"DGLABO", TR_NOOP("Digimon lab menu")},
                 {"DGNMET", TR_NOOP("Digimon choice menu")},     {"DIGINF", TR_NOOP("Digimon descriptions")},         {"DIGNAM", TR_NOOP("Digimon names")},
                 {"FGTRPT", TR_NOOP("Battle report")},           {"HTLNAM", TR_NOOP("Inn names")},                    {"ITMINF", TR_NOOP("Item descriptions")},
                 {"ITMNAM", TR_NOOP("Item names")},              {"ITSHOP", TR_NOOP("Item shop")},                    {"MEMCRD", TR_NOOP("Memory card messages")},
                 {"MFIGHT", TR_NOOP("Battle menu")},             {"NAMEDT", TR_NOOP("Name entry")},                   {"NAMEET", TR_NOOP("Online welcome texts")},
                 {"SHPNAM", TR_NOOP("Shop names")},              {"SKLINF", TR_NOOP("Technique descriptions")},       {"SKLNAM", TR_NOOP("Technique names")},
                 {"STAREA", TR_NOOP("Area names")},              {"STATUS", TR_NOOP("Status screen")},                {"STNAME", TR_NOOP("Place names")},
                 {"SYSTEM", TR_NOOP("System texts")},            {"TRAINI", TR_NOOP("Gym training screen")}};
    for (const auto &n : names)
        if (base == n.file) return tr(n.title);
    if (base.size() == 6 && base.compare(0, 4, "TALK") == 0) return trf("Character talk, part %d", std::atoi(base.c_str() + 4));
    if (base.size() == 6 && base.compare(0, 3, "DMG") == 0) return trf("Story dialogue, scene group %d", std::atoi(base.c_str() + 3));
    return base;
}
std::string gameTextBase(int file) { return file >= 0 && file < TD_FILES ? tdFileBase(file) : ""; }
int gameTextFileOf(const std::string &base) {
    std::string up = base;
    for (char &c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return tdFileFromBase(up.c_str());
}

std::string gameTextRel(int lang, int file) {
    char name[32];
    if (tdFileName(tdLangOf(lang), file, name, sizeof name) != 0) return "";
    std::string n = lower(name);
    n.resize(n.size() - 4); // ".bin"
    return std::string("text/") + gameTextLangCode(lang) + "/" + n + ".json";
}

std::string gameTextOriginalPath(int lang, int file) { return (fs::path(recordDataDir()) / gameTextRel(lang, file)).string(); }

std::vector<TextChip> textChips(const std::string &line) {
    std::vector<TextChip> out;
    std::string words;
    auto flush = [&]() {
        if (words.empty()) return;
        TextChip c;
        c.text = words;
        out.push_back(c);
        words.clear();
    };
    for (size_t i = 0; i < line.size(); i++) {
        if (line[i] == '\n') {
            flush();
            TextChip c;
            c.code = true;
            c.text = "\\n";
            c.tip = tr("Line break: the next words start a new line of the box.");
            out.push_back(c);
            continue;
        }
        if (line[i] == '{') {
            const size_t e = line.find('}', i);
            if (e != std::string::npos && e - i <= 64 && line.find('{', i + 1) > e) {
                flush();
                const std::string code = line.substr(i, e - i + 1);
                TextChip c;
                c.code = true;
                c.text = code;
                if (code == "{pagina}") {
                    c.text = tr("page");
                    c.tip = tr("{pagina}: waits for a button, then starts a new page of the box.");
                } else if (code == "{fin}") {
                    c.text = tr("end");
                    c.tip = tr("{fin}: the end of the text; it waits for a button and closes the box.");
                } else if (code == "{hablante}") {
                    c.text = tr("speaker");
                    c.tip = tr("{hablante}: the words between two of these are the speaker's name, shown above the box.");
                } else if (code.compare(0, 12, "{speaker-of:") == 0) {
                    c.tip = tr("The speaker's name taken from the player's own game text at run time, so no game text is in the mod.");
                } else {
                    c.tip = tr("A control code of the game, written as its bytes in hex (a face, a wait, the player's name, a number). Keep it as it is.");
                }
                out.push_back(c);
                i = e;
                continue;
            }
        }
        words += line[i];
    }
    flush();
    return out;
}

// ---- the document ----

std::string GameTexts::existingPath() const {
    if (modDir_.empty()) return "";
    const fs::path dir = fs::path(modDir_) / "text" / gameTextLangCode(lang_);
    std::error_code ec;
    const std::string want = lower(fs::path(gameTextRel(lang_, file_)).filename().string());
    for (const auto &e : fs::directory_iterator(dir, ec))
        if (lower(e.path().filename().string()) == want) return e.path().string();
    return "";
}

std::string GameTexts::path() const {
    const std::string have = existingPath();
    if (!have.empty() || modDir_.empty()) return have;
    return (fs::path(modDir_) / gameTextRel(lang_, file_)).string();
}

void GameTexts::close() {
    open_ = changed_ = verified_ = false;
    entries_.clear();
    problems_.clear();
}

bool GameTexts::open(const std::string &mod, int lang, int file, std::string &why) {
    close();
    if (lang < 0 || lang >= kGameTextLangs || file < 0 || file >= TD_FILES) {
        why = tr("That text file does not exist.");
        return false;
    }
    lang_ = lang;
    file_ = file;
    mod_ = mod;
    modDir_ = mod.empty() ? "" : recordModDir(mod);
    const std::string orig = gameTextOriginalPath(lang, file);
    const std::string text = readAll(orig);
    Parsed p;
    if (text.empty()) {
        why = trf("The export has no %s. Export the game's data first (File > Export the game's data...).", orig.c_str());
        return false;
    }
    if (!parseFile(text, p, why)) {
        why = trf("%s is not a text file: %s", orig.c_str(), why.c_str());
        return false;
    }
    std::map<long long, int> at;
    for (const auto &s : p.strings) {
        Entry e;
        e.part = s.first.first;
        e.index = s.first.second;
        e.original = s.second;
        at[keyOf(e.part, e.index)] = static_cast<int>(entries_.size());
        entries_.push_back(e);
    }
    const std::string mine = existingPath();
    if (!mine.empty()) {
        Parsed m;
        std::string reason;
        if (!parseFile(readAll(mine), m, reason)) {
            why = trf("%s is not a text file: %s", mine.c_str(), reason.c_str());
            close();
            return false;
        }
        for (const auto &s : m.strings) {
            const auto it = at.find(keyOf(s.first.first, s.first.second));
            if (it == at.end()) continue; // an entry the game's file does not have: the verification names it
            Entry &e = entries_[static_cast<size_t>(it->second)];
            if (s.second == e.original) continue;
            e.mod = s.second;
            e.has = true;
        }
    }
    open_ = true;
    return true;
}

namespace {

// The lines of a sibling file by index (the original ones): an info file's line is for the thing its name file's same line names.
const std::vector<std::string> &namesOf(const std::string &path) {
    static std::map<std::string, std::vector<std::string>> cache;
    auto it = cache.find(path);
    if (it != cache.end()) return it->second;
    std::vector<std::string> &out = cache[path];
    const std::string text = readAll(path);
    ExtJson root;
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) return out;
    const ExtJson *list = extJsonGet(&root, "strings");
    for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
        const ExtJson *idx = extJsonGet(&list->v[i], "index"), *t = extJsonGet(&list->v[i], "text");
        if (idx == nullptr || idx->t != 0 || t == nullptr || t->t != 1 || t->str == nullptr || idx->num < 0 || idx->num > 65535) continue;
        if (out.size() <= static_cast<size_t>(idx->num)) out.resize(static_cast<size_t>(idx->num) + 1);
        out[static_cast<size_t>(idx->num)] = t->str;
    }
    extJsonFree(&root);
    return out;
}

} // namespace

std::string GameTexts::numbers(int i) const {
    const Entry &e = at(i);
    return e.part >= 0 ? trf("part %d, line %d", e.part, e.index) : trf("%d", e.index);
}

// What the line is for, where the data says: the thing an info line describes (the name file's same line), or who speaks a dialogue line; the numbers otherwise.
std::string GameTexts::label(int i) const {
    const Entry &e = at(i);
    static const struct {
        const char *info, *name;
    } pairs[] = {{"ITMINF", "ITMNAM"}, {"SKLINF", "SKLNAM"}, {"DIGINF", "DIGNAM"}, {"CARDST", "CARDNM"}};
    const std::string base = gameTextBase(file_);
    for (const auto &p : pairs)
        if (base == p.info) {
            const std::vector<std::string> &names = namesOf(gameTextOriginalPath(lang_, gameTextFileOf(p.name)));
            if (static_cast<size_t>(e.index) < names.size() && names[static_cast<size_t>(e.index)].size() > 1) return trf("About %s", talkWords(names[static_cast<size_t>(e.index)], 40).c_str());
        }
    const std::string who = talkSpeaker(shown(i));
    if (!who.empty()) return trf("%s says (%s)", who.c_str(), numbers(i).c_str());
    return numbers(i);
}

void GameTexts::set(int i, const std::string &text) {
    Entry &e = entries_[static_cast<size_t>(i)];
    if (text == e.original && !e.has) return;
    if (text == e.original) {
        revert(i);
        return;
    }
    if (e.has && e.mod == text) return;
    e.mod = text;
    e.has = true;
    changed_ = true;
}

void GameTexts::revert(int i) {
    Entry &e = entries_[static_cast<size_t>(i)];
    if (!e.has) return;
    e.has = false;
    e.mod.clear();
    changed_ = true;
}

int GameTexts::overrides() const {
    int n = 0;
    for (const Entry &e : entries_) n += e.has ? 1 : 0;
    return n;
}

bool GameTexts::matches(int i, const std::string &query) const {
    if (query.empty()) return true;
    const Entry &e = at(i);
    const std::string hay = lower(label(i) + "\n" + e.original + "\n" + (e.has ? e.mod : ""));
    std::istringstream words(lower(query));
    std::string w;
    while (words >> w)
        if (hay.find(w) == std::string::npos) return false;
    return true;
}

TextFit GameTexts::fit(int i) const {
    TextFit f;
    const Entry &e = at(i);
    TrOptions o;
    if (!trEngineMetrics(&o)) {
        f.note = tr("The text layer's measures are not available here, so the width is not checked.");
        return f;
    }
    std::vector<uint8_t> enc, origEnc;
    std::string why;
    if (!encodeLine(shown(i), enc, why)) {
        f.ok = false;
        f.note = why;
        return f;
    }
    f.measured = true;
    f.px = trMaxLine(&o, enc.data(), enc.size());
    const TrLayout *lay = layout();
    const TrFileRule *rule = lay != nullptr ? trLayoutFind(lay, gameTextBase(file_).c_str()) : nullptr;
    const TrEntryRule *er = rule != nullptr ? entryRuleOf(rule, e.part, e.index) : nullptr;
    if (rule == nullptr || rule->noreflow || rule->maxWidth <= 0 || (er != nullptr && er->noreflow)) {
        f.note = rule == nullptr && lay == nullptr
                     ? tr("The layout of the boxes (localization/layout.json) was not found, so only the width is shown.")
                     : tr("The game does not wrap this file and the size of its box is not proven here: the width is shown for information.");
        return f;
    }
    const int lines = er != nullptr && er->maxLines > 0 ? er->maxLines : rule->maxLines;
    int width = er != nullptr && er->maxWidth > 0 ? er->maxWidth : rule->maxWidth;
    f.kind = TextFit::MessageBox;
    if (lines == 1) {
        f.kind = TextFit::OneLine;
        f.budget = width;
        f.ok = f.px <= width;
        if (!f.ok) f.note = trf("Too wide: %d px for a one-line box of %d px (the box cannot be wrapped).", f.px, width);
        return f;
    }
    // the way trReflowDoc takes the box: a line whose original fit a talk box gets the talk box's width
    if (!(er != nullptr && er->maxWidth > 0) && rule->tightWidth > 0 && encodeLine(e.original, origEnc, why) && trMaxLine(&o, origEnc.data(), origEnc.size()) <= rule->tightWidth) {
        width = rule->tightBudget > 0 ? rule->tightBudget : rule->tightWidth;
        f.kind = TextFit::TalkBox;
    }
    f.budget = width;
    TrBudget bud;
    bud.maxWidth = width;
    bud.maxLines = lines > 0 ? lines : 3;
    uint8_t *out = nullptr;
    size_t outLen = 0;
    int pages = 0, unfit = 0;
    const int rc = trReflow(&o, &bud, enc.data(), enc.size(), &out, &outLen, &pages, &unfit);
    std::free(out);
    if (rc == 0 && f.px > width) unfit = 1;
    f.pagesAdded = pages;
    if (rc < 0) {
        f.note = tr("It has a control code the layout cannot measure, so the game leaves it as it is.");
    } else if (unfit) {
        f.ok = false;
        f.note = trf("A word is wider than the box (%d px of %d px).", f.px, width);
    } else if (rc == 1) {
        f.note = pages > 0 ? trf("Wider than the box (%d px of %d px): the game wraps it and adds %d page break(s).", f.px, width, pages) : trf("Wider than the box (%d px of %d px): the game wraps it.", f.px, width);
    }
    return f;
}

// ---- save and read back ----

bool GameTexts::save(std::string &why) {
    if (!open_ || modDir_.empty()) {
        why = tr("Select a mod in the Mods panel first: the texts are written into it.");
        return false;
    }
    problems_.clear();
    verified_ = false;
    const std::string target = path();
    std::error_code ec;
    if (overrides() == 0) {
        fs::remove(target, ec);
        changed_ = false;
        verified_ = true;
        return true;
    }
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 1, 1, "file");
    char name[32];
    tdFileName(tdLangOf(lang_), file_, name, sizeof name);
    extJsonPutString(&b, name);
    extJsonPutKey(&b, 1, 0, "format");
    extJsonPutString(&b, TC_FORMAT_OVERLAY);
    extJsonPutKey(&b, 1, 0, "about");
    extJsonPutString(&b, "Only the lines this mod changes; the others are the game's (overlay-v1).");
    extJsonPutKey(&b, 1, 0, "strings");
    extJsonBufPut(&b, "[");
    bool first = true;
    for (const Entry &e : entries_) {
        if (!e.has) continue;
        extJsonPutSep(&b, 2, first);
        extJsonBufPut(&b, "{");
        extJsonPutKey(&b, 3, 1, "index");
        extJsonPutNumber(&b, e.index);
        if (e.part >= 0) {
            extJsonPutKey(&b, 3, 0, "part");
            extJsonPutNumber(&b, e.part);
        }
        extJsonPutKey(&b, 3, 0, "text");
        extJsonPutString(&b, e.mod.c_str());
        extJsonPutClose(&b, 2, 1, '}');
        first = false;
    }
    extJsonPutClose(&b, 1, !first, ']');
    extJsonPutClose(&b, 0, 1, '}');
    const std::string text = b.data != nullptr && !b.failed ? b.data : "";
    extJsonBufFree(&b);
    if (text.empty()) {
        why = tr("out of memory");
        return false;
    }
    std::string reason;
    if (!recordWriteWholeFile(target, text, reason)) {
        why = reason;
        return false;
    }
    changed_ = false;
    // read it back as the loader does
    const std::string back = readAll(target);
    Parsed p;
    if (!parseFile(back, p, reason)) {
        problems_.push_back(trf("The loader's reader refuses the file: %s", reason.c_str()));
        return true;
    }
    if (!tdJsonIsOverlay(back.data(), back.size())) problems_.push_back(tr("The loader would take this file as a whole text file and ask for every entry."));
    std::map<long long, int> at;
    for (int i = 0; i < count(); i++) at[keyOf(entries_[static_cast<size_t>(i)].part, entries_[static_cast<size_t>(i)].index)] = i;
    for (const auto &s : p.strings) {
        const auto it = at.find(keyOf(s.first.first, s.first.second));
        if (it == at.end()) {
            problems_.push_back(trf("Entry %d does not exist in the game's file.", s.first.second));
            continue;
        }
        std::vector<uint8_t> enc;
        std::string bad;
        if (!encodeLine(s.second, enc, bad)) problems_.push_back(trf("Line %s: %s", label(it->second).c_str(), bad.c_str()));
    }
    verified_ = problems_.empty();
    return true;
}
