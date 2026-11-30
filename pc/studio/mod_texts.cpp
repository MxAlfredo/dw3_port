// The named texts of a mod; see mod_texts.h.
#include "mod_texts.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "i18n.h"
#include "stage_view.h"

extern "C" {
#include "../core/json.h"
}

namespace fs = std::filesystem;

const char *const kTextLangs[] = {"eng", "spa", "es-419", "fra", "ita", "ger"};
const int kTextLangCount = 6;

const std::string *TextTable::find(const std::string &name) const {
    for (const auto &l : lines)
        if (l.first == name) return &l.second;
    return nullptr;
}

void TextTable::set(const std::string &name, const std::string &text) {
    for (auto &l : lines) {
        if (l.first != name) continue;
        l.second = text;
        return;
    }
    lines.emplace_back(name, text);
    present = true;
}

void TextTable::erase(const std::string &name) {
    lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::pair<std::string, std::string> &l) { return l.first == name; }), lines.end());
}

bool ModTexts::operator==(const ModTexts &o) const {
    for (int i = 0; i < kTextLangCount; i++)
        if (!(lang[i] == o.lang[i])) return false;
    return true;
}

std::string ModTexts::shortName(const std::string &full, const std::string &mod) {
    std::string prefix = mod + ":";
    return full.compare(0, prefix.size(), prefix) == 0 ? full.substr(prefix.size()) : "";
}

std::string modDirOfStage(const StageView &v) { return fs::path(v.dir).parent_path().parent_path().string(); }

bool modTextsLoad(ModTexts &t, const std::string &modDir, std::string &err) {
    for (int i = 0; i < kTextLangCount; i++) {
        t.lang[i] = TextTable();
        fs::path p = fs::path(modDir) / "text" / kTextLangs[i] / "stages.json";
        std::ifstream f(p, std::ios::binary);
        if (!f) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        std::string text = ss.str();
        ExtJson root = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) {
            err = trf("%s is not JSON", p.string().c_str());
            return false;
        }
        const ExtJson *fmt = extJsonGet(&root, "format"), *about = extJsonGet(&root, "about"), *texts = extJsonGet(&root, "texts");
        if (fmt == nullptr || fmt->t != 1 || fmt->str == nullptr || std::string(fmt->str) != "stage-text-v1" || texts == nullptr || texts->t != 2) {
            err = trf("%s is not a stage-text-v1 file", p.string().c_str());
            extJsonFree(&root);
            return false;
        }
        t.lang[i].present = true;
        if (about != nullptr && about->t == 1 && about->str != nullptr) t.lang[i].about = about->str;
        for (int k = 0; k < texts->n; k++)
            if (texts->v[k].t == 1 && texts->v[k].str != nullptr) t.lang[i].lines.emplace_back(texts->keys[k], texts->v[k].str);
        extJsonFree(&root);
    }
    return true;
}

namespace {

std::string fileText(const TextTable &t) {
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "{");
    extJsonPutKey(&b, 1, 1, "format");
    extJsonPutString(&b, "stage-text-v1");
    if (!t.about.empty()) {
        extJsonPutKey(&b, 1, 0, "about");
        extJsonPutString(&b, t.about.c_str());
    }
    extJsonPutKey(&b, 1, 0, "texts");
    extJsonBufPut(&b, "{");
    bool first = true;
    for (const auto &l : t.lines) {
        extJsonPutKey(&b, 2, first, l.first.c_str());
        extJsonPutString(&b, l.second.c_str());
        first = false;
    }
    extJsonPutClose(&b, 1, !first, '}');
    extJsonPutClose(&b, 0, 1, '}');
    extJsonBufPut(&b, "\n");
    std::string out = b.data != nullptr && !b.failed ? b.data : "";
    extJsonBufFree(&b);
    return out;
}

} // namespace

bool modTextsSave(const ModTexts &now, const ModTexts &saved, const std::string &modDir, std::string &err) {
    for (int i = 0; i < kTextLangCount; i++) {
        if (now.lang[i] == saved.lang[i]) continue;
        fs::path dir = fs::path(modDir) / "text" / kTextLangs[i];
        std::error_code ec;
        if (now.lang[i].lines.empty() && !now.lang[i].present) {
            fs::remove(dir / "stages.json", ec);
            continue;
        }
        fs::create_directories(dir, ec);
        std::string text = fileText(now.lang[i]);
        std::ofstream f(dir / "stages.json", std::ios::binary | std::ios::trunc);
        if (text.empty() || !f.write(text.data(), static_cast<std::streamsize>(text.size()))) {
            err = trf("could not write %s", (dir / "stages.json").string().c_str());
            return false;
        }
    }
    return true;
}

namespace {

class SetTextCommand : public EditCommand {
public:
    SetTextCommand(int lang, std::string name, std::string text, const std::string *old, std::string label)
        : lang(lang), name(std::move(name)), text(std::move(text)), hadOld(old != nullptr), old(old != nullptr ? *old : ""), label_(std::move(label)) {}
    void apply(StageView &v) override { put(v, text.empty() ? nullptr : &text); }
    void revert(StageView &v) override { put(v, hadOld ? &old : nullptr); }
    const char *label() const override { return label_.c_str(); }

private:
    void put(StageView &v, const std::string *value) {
        TextTable &t = v.texts.lang[lang];
        if (value != nullptr) t.set(name, *value);
        else t.erase(name);
    }
    int lang;
    std::string name, text;
    bool hadOld;
    std::string old, label_;
};

} // namespace

std::unique_ptr<EditCommand> makeSetTextCommand(const StageView &v, int lang, const std::string &name, const std::string &text) {
    if (lang < 0 || lang >= kTextLangCount || name.empty()) return nullptr;
    const std::string *old = v.texts.lang[lang].find(name);
    if ((old == nullptr && text.empty()) || (old != nullptr && *old == text)) return nullptr;
    return std::unique_ptr<EditCommand>(new SetTextCommand(lang, name, text, old, trf("edit the %s text %s", kTextLangs[lang], name.c_str())));
}

bool saveStageAndTexts(StageView &v, std::string &err) {
    char why[256] = "";
    if (v.patch) { // a patch of an original stage: the file with its added items; the stage's planes are the original's
        if (!savePatchFile(v, err)) return false;
    } else if (coreStageSave(&v.stage, v.dir.c_str(), why, sizeof why) != 0) {
        err = why;
        return false;
    }
    std::string modDir = modDirOfStage(v);
    if (!modTextsSave(v.texts, v.savedTexts, modDir, err)) return false;
    v.savedTexts = v.texts;
    return true;
}

std::string newTextName(const StageView &v, const std::string &actorId) {
    std::string base = v.name + "-" + actorId;
    for (char &c : base) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '-';
    }
    for (int n = 1;; n++) {
        std::string name = base + "-" + std::to_string(n);
        if (v.texts.lang[0].find(name) == nullptr) return name;
    }
}
