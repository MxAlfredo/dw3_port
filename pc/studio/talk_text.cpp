// The game's talk lines in the Studio's language; see talk_text.h.
#include "talk_text.h"

#include <cstdio>
#include <map>
#include <vector>

extern "C" {
#include "../core/json.h"
#include "../shim/port_paths.h"
}
#include "i18n.h"

namespace {

// The 50 text files in table order, without the language letter and the "S" (the same list as BASES in shim/text_data.c).
const char *const kBases[] = {
    "amtmap", "askmap", "cardgm", "cardnm", "cardst", "crdabm", "crddek", "crdshp", "dglabo", "dgnmet", "diginf", "dignam", "fgtrpt",
    "htlnam", "itminf", "itmnam", "itshop", "memcrd", "mfight", "namedt", "nameet", "shpnam", "sklinf", "sklnam", "starea", "status",
    "stname", "system", "talk00", "talk01", "talk02", "talk03", "talk04", "talk05", "talk06", "talk07", "talk08", "talk09", "traini",
    "dmg200", "dmg260", "dmg270", "dmg300", "dmg305", "dmg400", "dmg500", "dmg600", "dmg700", "dmg800", "dmg900",
};

// One exported text file. A flat file is a list of lines by index; a pack (the stages' "dmg" files) carries a "part" per string: an event's text
// entry is the part and its script's talks are the lines (index) of that part.
struct Doc {
    std::vector<std::string> flat;               // by "index" (the last part wins in a pack: use `parts` for those)
    std::vector<std::vector<std::string>> parts; // [part][index], only when the strings have a "part"
    bool pack = false;
};
std::map<std::string, Doc> gFiles; // by path; an empty document is a file that is missing

const Doc &docOf(const std::string &path) {
    auto it = gFiles.find(path);
    if (it != gFiles.end()) return it->second;
    Doc &out = gFiles[path];
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return out;
    std::string text;
    char buf[8192];
    while (size_t n = std::fread(buf, 1, sizeof buf, f)) text.append(buf, n);
    std::fclose(f);
    ExtJson root;
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) return out;
    const ExtJson *list = extJsonGet(&root, "strings");
    for (int i = 0; list != nullptr && list->t == 4 && i < list->n; i++) {
        const ExtJson *idx = extJsonGet(&list->v[i], "index"), *t = extJsonGet(&list->v[i], "text"), *part = extJsonGet(&list->v[i], "part");
        if (idx == nullptr || idx->t != 0 || t == nullptr || t->t != 1 || t->str == nullptr || idx->num < 0 || idx->num > 65535) continue;
        const size_t at = static_cast<size_t>(idx->num);
        if (out.flat.size() <= at) out.flat.resize(at + 1);
        out.flat[at] = t->str;
        if (part != nullptr && part->t == 0 && part->num >= 0 && part->num < 4096) {
            out.pack = true;
            const size_t p = static_cast<size_t>(part->num);
            if (out.parts.size() <= p) out.parts.resize(p + 1);
            if (out.parts[p].size() <= at) out.parts[p].resize(at + 1);
            out.parts[p][at] = t->str;
        }
    }
    extJsonFree(&root);
    return out;
}

// "talk02" for the stage text file number n: the game counts the English file of each row of 7 (shim/text_data.c tdStageTextK).
const char *baseOf(int textFile) {
    if (textFile < 1 || (textFile - 1) % 7 != 0) return nullptr;
    const int k = (textFile - 1) / 7;
    return k < static_cast<int>(sizeof kBases / sizeof kBases[0]) ? kBases[k] : nullptr;
}

// The lines an entry names in one language folder: a flat file's one line, or the lines of the pack's part.
std::vector<std::string> linesIn(const char *dir, char letter, const char *base, int entry) {
    std::vector<std::string> out;
    char data[PP_CAP];
    if (!portPath(PP_DATA, data, sizeof data) || entry < 0) return out;
    const Doc &doc = docOf(std::string(data) + "/text/" + dir + "/" + letter + "s" + base + ".json");
    const size_t e = static_cast<size_t>(entry);
    if (doc.pack) {
        if (e < doc.parts.size())
            for (const std::string &l : doc.parts[e])
                if (!l.empty()) out.push_back(l);
    } else if (e < doc.flat.size() && !doc.flat[e].empty()) {
        out.push_back(doc.flat[e]);
    }
    return out;
}

} // namespace

std::vector<std::string> gameTalkLines(int textFile, int entry) {
    const char *base = baseOf(textFile);
    std::vector<std::string> lines;
    if (base == nullptr) return lines;
    if (i18nLanguage() == StudioLang::Spanish) {
        lines = linesIn("es-419", 's', base, entry);
        if (lines.empty()) lines = linesIn("spa", 's', base, entry);
    }
    if (lines.empty()) lines = linesIn("eng", 'e', base, entry);
    return lines;
}

std::string gameTalkLine(int textFile, int entry) {
    const std::vector<std::string> lines = gameTalkLines(textFile, entry);
    for (const std::string &l : lines) // the first line with something to read (a pack's first line is often only "....")
        if (talkWords(l, 1000).size() >= 12) return l;
    return lines.empty() ? std::string() : lines[0];
}

std::string talkSpeaker(const std::string &raw) {
    const std::string mark = "{hablante}";
    const size_t a = raw.find(mark);
    if (a == std::string::npos) return "";
    const size_t b = raw.find(mark, a + mark.size());
    if (b == std::string::npos) return "";
    // the codes inside the name are markup, not letters ({0209} is the speaker's face): the same strip as the words of a line; a name of codes only is none
    return talkWords(raw.substr(a + mark.size(), b - a - mark.size()), 1000);
}

std::string talkWords(const std::string &raw, size_t maxChars) {
    std::string text = raw;
    const std::string mark = "{hablante}"; // the exported markup of the speaker: {hablante}Name{hablante}line
    const size_t a = text.find(mark);
    if (a != std::string::npos) {
        const size_t b = text.find(mark, a + mark.size());
        text = b != std::string::npos ? text.substr(b + mark.size()) : text.substr(a + mark.size());
    }
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '{') {
            const size_t e = text.find('}', i);
            if (e != std::string::npos) {
                const bool page = text.compare(i, e - i + 1, "{pagina}") == 0; // a new page reads as a space
                i = e;
                if (page && !out.empty() && out.back() != ' ') out += ' ';
                continue;
            }
        }
        const char c = text[i] == '\n' || text[i] == '\r' ? ' ' : text[i];
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > maxChars) {
        size_t cut = maxChars;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) cut--;
        out = out.substr(0, cut) + "...";
    }
    return out;
}

void talkTextReload() { gFiles.clear(); }
