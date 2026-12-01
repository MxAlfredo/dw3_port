// W38c: see content_copy.h.
#include "content_copy.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "i18n.h"
#include "mod_manage.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
}

namespace fs = std::filesystem;

namespace {

std::string bareOf(const std::string &mod, const std::string &key) { return key.rfind(mod + ":", 0) == 0 ? key.substr(mod.size() + 1) : key; }

bool entryExists(const std::string &file, const std::string &key) {
    const std::string text = recordReadFile(file);
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return false;
    const ExtJson *nw = extJsonGet(&j, "new");
    bool found = false;
    for (int i = 0; nw != nullptr && nw->t == 2 && i < nw->n; i++) found = found || key == nw->keys[i];
    extJsonFree(&j);
    return found;
}

std::string rel(const fs::path &file, const fs::path &dir) {
    std::error_code ec;
    const fs::path r = fs::relative(file, dir, ec);
    return ec ? file.string() : r.generic_string();
}

// ---- references by kind ----
// A name like "mod:x" is written for an item, a technique, a card, a Digimon, a partner, a special condition, a flag... in the same shape, so a rename rewrites a reference only where the
// loaders read THAT kind. The positions, from the loaders (core/stage_codes.c, shim/stage_mods.c, shim/digimon_ext.c, shim/dna_ext.c, shim/game_tables.c):
//   item       "item": "<ref>" (a stage prize or result, an enemy's drop, the prize_items table)   ["item", "<ref>", 1] (a stage condition or action)   the rows of weapon_data, armor_data,
//              accessory_data and item_effects (keyed by the item)
//   technique  "tech": "<ref>" (a partner's skill, a DNA pair)   the values of "techs" (an enemy's slots 1..3)
//   card       "card": "<ref>", "cardN", "counterN" and "cards" (the card tables)   ["card", "<ref>", 1]
// One table per kind below; every other place that holds the same text is listed in the preview and left alone.

struct Frame {
    bool object = false, expectKey = true;
    std::string key;    // object: the key of the member being read
    std::string holder; // the key of the member that holds this object or array
    std::string head;   // array: its first element when it is a string
    int index = 0;      // array: the element being read
};

bool allDigits(const std::string &s, size_t from) {
    if (from >= s.size()) return false;
    for (size_t i = from; i < s.size(); i++)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

bool isItemTable(const std::string &relPath) {
    for (const char *t : {"weapon_data", "armor_data", "accessory_data", "item_effects"})
        if (relPath == std::string("tables/") + t + ".json") return true;
    return false;
}

// Is the string at this place a reference to an item (technique, card)?
bool itemPlace(const Frame &f, bool isKey, const std::string &rel) {
    if (isKey) return f.object && f.holder == "rows" && isItemTable(rel);
    return f.object ? f.key == "item" : f.index == 1 && f.head == "item";
}
bool techPlace(const Frame &f, bool isKey, const std::string &) {
    if (isKey) return false;
    return f.object ? f.key == "tech" || f.holder == "techs" : f.holder == "techs" || f.holder == "tech";
}
bool cardPlace(const Frame &f, bool isKey, const std::string &) {
    if (isKey) return false;
    if (!f.object) return (f.index == 1 && f.head == "card") || f.holder == "cards" || f.holder == "card";
    const std::string &k = f.key;
    return k == "card" || k == "cards" || (k.rfind("card", 0) == 0 && allDigits(k, 4)) || (k.rfind("counter", 0) == 0 && allDigits(k, 7));
}

typedef bool (*PlaceFn)(const Frame &, bool, const std::string &);
PlaceFn placeOf(ContentType t) { return t == ContentType::Item ? itemPlace : t == ContentType::Tech ? techPlace : cardPlace; }

struct RefHit {
    size_t begin = 0, end = 0; // the string token with its quotes
    int line = 1;
    bool ofKind = false;       // true: this place reads the kind, so it is rewritten
};

// Every string token of `text` equal to `quoted` ("\"mod:x\"" without the quotes in `name`), with whether its place reads `type`.
std::vector<RefHit> scanRefs(const std::string &text, const std::string &rel, ContentType type, const std::string &name) {
    std::vector<RefHit> hits;
    std::vector<Frame> st;
    const PlaceFn place = placeOf(type);
    int line = 1;
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (c == '\n') line++;
        else if (c == '{' || c == '[') {
            Frame f;
            f.object = c == '{';
            f.holder = st.empty() ? std::string() : st.back().object ? st.back().key : st.back().holder;
            st.push_back(f);
        } else if (c == '}' || c == ']') {
            if (!st.empty()) st.pop_back();
        } else if (c == ',') {
            if (!st.empty()) {
                if (st.back().object) st.back().expectKey = true;
                else st.back().index++;
            }
        } else if (c == ':') {
            if (!st.empty()) st.back().expectKey = false;
        } else if (c == '"') {
            size_t j = i + 1;
            std::string raw;
            for (; j < text.size() && text[j] != '"'; j++) {
                if (text[j] == '\\' && j + 1 < text.size()) {
                    raw += text[j++];
                }
                raw += text[j];
            }
            const int startLine = line;
            for (size_t k = i; k < j && k < text.size(); k++) line += text[k] == '\n';
            if (!st.empty()) {
                Frame &f = st.back();
                const bool isKey = f.object && f.expectKey;
                if (raw == name) {
                    RefHit h;
                    h.begin = i;
                    h.end = j + 1;
                    h.line = startLine;
                    h.ofKind = place(f, isKey, rel);
                    hits.push_back(h);
                }
                if (isKey) f.key = raw;
                else if (!f.object && f.index == 0) f.head = raw;
            }
            i = j;
        }
    }
    return hits;
}

// The text with the references of the kind changed to `to`; `hits` (when given) gets one preview line per place, "file:line: old -> new", and `others` the places that name it but do not read the kind.
std::string rewriteRefs(const std::string &text, const std::string &rel, ContentType type, const std::string &from, const std::string &to, std::vector<std::string> *hits, std::vector<std::string> *others) {
    const std::vector<RefHit> found = scanRefs(text, rel, type, from);
    std::string out;
    size_t at = 0;
    for (const RefHit &h : found) {
        if (!h.ofKind) {
            if (others != nullptr) others->push_back(rel + ":" + std::to_string(h.line));
            continue;
        }
        if (hits != nullptr) hits->push_back(rel + ":" + std::to_string(h.line) + ": \"" + from + "\" -> \"" + to + "\"");
        out.append(text, at, h.begin - at);
        out += "\"" + to + "\"";
        at = h.end;
    }
    out.append(text, at, std::string::npos);
    return out;
}

struct FileRewrite {
    fs::path path;
    std::string rel, before, after;
};

// Every .json file of the mod (a folder that starts with "." is skipped) that holds a reference of the kind, whatever its size; `others` the places that hold the same text for something else.
std::vector<FileRewrite> scanMod(const fs::path &dir, ContentType type, const std::string &from, const std::string &to, std::vector<std::string> &hits, std::vector<std::string> &others) {
    std::vector<FileRewrite> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        const std::string leaf = it->path().filename().string();
        if (it->is_directory(e2) && !leaf.empty() && leaf[0] == '.') {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(e2) || it->path().extension() != ".json") continue;
        FileRewrite f;
        f.path = it->path();
        f.rel = rel(f.path, dir);
        f.before = recordReadFile(f.path.string());
        if (f.before.find("\"" + from + "\"") == std::string::npos) continue;
        std::vector<std::string> h;
        f.after = rewriteRefs(f.before, f.rel, type, from, to, &h, &others);
        hits.insert(hits.end(), h.begin(), h.end());
        if (f.after != f.before) out.push_back(f);
    }
    std::sort(out.begin(), out.end(), [](const FileRewrite &a, const FileRewrite &b) { return a.rel < b.rel; });
    return out;
}

// What else of this mod has the same name ("a technique betamon too"): its references are not touched.
std::vector<std::string> sameNameElsewhere(const fs::path &dir, const std::string &mod, ContentType type, const std::string &bare) {
    std::vector<std::string> out;
    std::error_code ec;
    if (type != ContentType::Item && entryExists((dir / "content" / "items.json").string(), bare)) out.push_back(tr("item"));
    if (type != ContentType::Tech && entryExists((dir / "content" / "techs.json").string(), bare)) out.push_back(tr("technique"));
    if (type != ContentType::Card && fs::is_directory(dir / "cards" / bare, ec)) out.push_back(tr("card"));
    if (fs::is_directory(dir / "digimon" / bare, ec)) out.push_back(tr("Digimon"));
    if (fs::is_directory(dir / "partners" / bare, ec)) out.push_back(tr("partner"));
    if (recordReadFile((dir / "tables" / "special_conditions.json").string()).find("\"" + mod + ":" + bare + "\"") != std::string::npos) out.push_back(tr("special condition"));
    return out;
}

bool isCardFolder(const ContentTarget &t) { return t.type == ContentType::Card && t.entryFile.empty(); }

} // namespace

bool contentKeyValid(const std::string &n) {
    if (n.empty() || n.size() > 48) return false;
    for (unsigned char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    return true;
}

std::string contentCopyUnsupported(CopyHow how, ContentType type) {
    const bool rename = how == CopyHow::Rename;
    switch (type) {
    case ContentType::Item:
    case ContentType::Tech:
    case ContentType::Card: return "";
    case ContentType::Stage: return "";
    case ContentType::Digimon:
        return rename ? tr("A Digimon's name is in its folder, its partners, placements and model files: make a new one with + > Digimon and delete this one.")
                      : tr("A Digimon brings a model, art and links that a plain copy would share: make a new one based on it with + > Digimon.");
    case ContentType::Partner:
        return rename ? tr("A partner's name is in its folder, its forms, its team and its unlock quest: make a new partner with + > Partner and delete this one.")
                      : tr("A partner pack brings forms, a team and quest rows: make a new one with + > Partner.");
    case ContentType::Table: return tr("A table is named by the game's own table: a mod patches one table once.");
    case ContentType::Art: return tr("A picture or sprite is named by what it replaces in the game: import a new one with + > Picture.");
    case ContentType::Text: return tr("A text file is named by the game's own file.");
    case ContentType::Audio: return tr("A sound is named by the game's sound bank it replaces.");
    case ContentType::Model: return tr("A model belongs to its Digimon.");
    case ContentType::Character: return tr("This part belongs to the main character.");
    }
    return tr("Not supported for this kind.");
}

bool contentCopyPlan(CopyHow how, const ContentTarget &t, const std::string &newName, CopyPlan &plan, std::string &why) {
    plan = CopyPlan();
    plan.how = how;
    plan.target = t;
    if (t.mod.empty() || t.mod == "dw3") {
        why = how == CopyHow::Rename ? tr("That belongs to the original game: originals cannot be renamed. Duplicate it into a mod instead (Copy to my mod).") : tr("That belongs to the original game: use Copy to my mod.");
        return false;
    }
    why = contentCopyUnsupported(how, t.type);
    if (!why.empty()) return false;
    const std::string dirText = recordModDir(t.mod);
    if (dirText.empty()) {
        why = trf("there is no mod %s", t.mod.c_str());
        return false;
    }
    const fs::path dir = dirText;
    plan.from = bareOf(t.mod, t.key);
    plan.to = newName;
    if (!contentKeyValid(newName)) {
        why = tr("The name may only have the letters a-z, digits, - and _ (up to 48).");
        return false;
    }
    if (plan.to == plan.from) {
        why = tr("That is the name it has already.");
        return false;
    }
    std::error_code ec;
    const std::string fullTo = t.mod + ":" + plan.to;
    if (!t.entryFile.empty()) {
        if (contentEntryText(t.entryFile, t.entryKey).empty()) {
            why = trf("%s has no entry %s", rel(t.entryFile, dir).c_str(), t.key.c_str());
            return false;
        }
        if (entryExists(t.entryFile, plan.to)) {
            why = trf("%s already has an entry %s", rel(t.entryFile, dir).c_str(), fullTo.c_str());
            return false;
        }
        plan.steps.push_back(how == CopyHow::Rename ? trf("%s: the entry %s becomes %s", rel(t.entryFile, dir).c_str(), t.key.c_str(), fullTo.c_str())
                                                    : trf("%s: the entry %s is copied as %s", rel(t.entryFile, dir).c_str(), t.key.c_str(), fullTo.c_str()));
    } else if (isCardFolder(t)) {
        const fs::path from = dir / "cards" / plan.from, to = dir / "cards" / plan.to;
        if (!fs::is_directory(from, ec)) {
            why = trf("%s has no cards/%s/", t.mod.c_str(), plan.from.c_str());
            return false;
        }
        if (fs::exists(to, ec)) {
            why = trf("cards/%s/ exists already", plan.to.c_str());
            return false;
        }
        plan.steps.push_back(how == CopyHow::Rename ? trf("cards/%s/ becomes cards/%s/", plan.from.c_str(), plan.to.c_str()) : trf("cards/%s/ is copied as cards/%s/", plan.from.c_str(), plan.to.c_str()));
    } else {
        why = tr("Not supported for this kind.");
        return false;
    }
    if (how == CopyHow::Rename) {
        std::vector<std::string> others;
        for (const FileRewrite &f : scanMod(dir, t.type, t.key, fullTo, plan.hits, others)) plan.rewrites.push_back(f.rel);
        for (const std::string &o : others) plan.warnings.push_back(trf("Names it where no %s is read, not edited: %s", t.noun.c_str(), o.c_str()));
        for (const std::string &kind : sameNameElsewhere(dir, t.mod, t.type, plan.from)) plan.warnings.push_back(trf("This mod has a %s named %s too: what names that one is not edited.", kind.c_str(), plan.from.c_str()));
        for (const ContentUsage &u : contentUsages({t.key}))
            if (u.mod != t.mod) plan.warnings.push_back(trf("Still names it, not edited: %s", (u.mod + "/" + u.file).c_str()));
    }
    return true;
}

std::string contentCopyText(const CopyPlan &plan) {
    std::string text = plan.how == CopyHow::Rename ? trf("Renames the %s %s of %s to %s.", plan.target.noun.c_str(), plan.from.c_str(), plan.target.mod.c_str(), plan.to.c_str())
                                                   : trf("Makes a copy of the %s %s of %s named %s.", plan.target.noun.c_str(), plan.from.c_str(), plan.target.mod.c_str(), plan.to.c_str());
    text += "\n\n";
    for (const std::string &s : plan.steps) text += "  - " + s + "\n";
    if (!plan.hits.empty()) {
        text += std::string("\n") + trf("Writes the new name in these places of %s:", plan.target.mod.c_str()) + "\n";
        for (const std::string &h : plan.hits) text += "  - " + h + "\n";
    }
    if (!plan.warnings.empty()) {
        text += std::string("\n") + tr("Warnings:") + "\n";
        for (const std::string &w : plan.warnings) text += "  - " + w + "\n";
    }
    return text;
}

bool contentCopyRun(const CopyPlan &plan, ContentCopyResult &out) {
    out = ContentCopyResult();
    const ContentTarget &t = plan.target;
    const std::string dirText = recordModDir(t.mod);
    if (dirText.empty()) {
        out.error = trf("there is no mod %s", t.mod.c_str());
        return false;
    }
    const fs::path dir = dirText;
    const std::string fullTo = t.mod + ":" + plan.to;
    const bool rename = plan.how == CopyHow::Rename;
    std::string why;
    std::error_code ec;
    // 1. every new text is worked out first; nothing is written until all of them are ready
    std::vector<std::pair<std::string, std::string>> writes; // {file, new text}
    std::vector<std::pair<std::string, std::string>> originals;
    std::string selfNormal;
    if (!t.entryFile.empty()) {
        const std::string text = contentEntryText(t.entryFile, t.entryKey);
        if (text.empty() || entryExists(t.entryFile, plan.to)) {
            out.error = trf("%s changed since the dialog opened", rel(t.entryFile, dir).c_str());
            return false;
        }
        const std::string src = recordReadFile(t.entryFile);
        std::string added, result;
        if (!recordContentFileText(src, true, t.type, plan.to, text, false, added, why) || (rename && !recordContentFileText(added, true, t.type, t.entryKey, "", true, result, why))) {
            out.error = why;
            return false;
        }
        if (!rename) result = added;
        if (rename) result = rewriteRefs(result, rel(t.entryFile, dir), t.type, t.key, fullTo, nullptr, nullptr);
        writes.push_back({t.entryFile, result});
        originals.push_back({t.entryFile, src});
        selfNormal = fs::path(t.entryFile).lexically_normal().generic_string();
    } else {
        const fs::path from = dir / "cards" / plan.from, to = dir / "cards" / plan.to;
        if (!fs::is_directory(from, ec) || fs::exists(to, ec)) {
            out.error = trf("cards/%s/ changed since the dialog opened", plan.from.c_str());
            return false;
        }
    }
    if (rename) {
        std::vector<std::string> hits, others;
        for (const FileRewrite &f : scanMod(dir, t.type, t.key, fullTo, hits, others)) {
            if (f.path.lexically_normal().generic_string() == selfNormal) continue; // already rewritten above
            writes.push_back({f.path.string(), f.after});
            originals.push_back({f.path.string(), f.before});
            out.notes.push_back(trf("%s: %s is now %s", f.rel.c_str(), t.key.c_str(), fullTo.c_str()));
        }
    }
    // 2. all of them are written, or none
    if (!writes.empty() && !recordWriteFilesAtomic(writes, why)) {
        out.error = why;
        out.notes.clear();
        return false;
    }
    if (t.entryFile.empty()) {
        const fs::path from = dir / "cards" / plan.from, to = dir / "cards" / plan.to;
        if (rename) fs::rename(from, to, ec);
        else fs::copy(from, to, fs::copy_options::recursive, ec);
        if (ec) {
            out.error = trf("could not write cards/%s/: %s", plan.to.c_str(), ec.message().c_str());
            if (!originals.empty() && !recordWriteFilesAtomic(originals, why)) out.error += " " + why;
            out.notes.clear();
            return false;
        }
    }
    out.notes.insert(out.notes.begin(), plan.steps.empty() ? std::string() : plan.steps[0]);
    out.newKey = fullTo;
    out.ok = true;
    return true;
}
