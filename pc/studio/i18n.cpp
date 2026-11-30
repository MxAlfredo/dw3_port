// Studio interface languages; see i18n.h.
#include "i18n.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct SpanishEntry {
    const char *english;
    const char *spanish;
};
extern const SpanishEntry kSpanishStrings[]; // strings_es.cpp, ends with {nullptr, nullptr}

namespace {

StudioLang gLang = StudioLang::English;
bool gLocked = false;

const std::unordered_map<std::string_view, const char *> &spanishTable() {
    static const std::unordered_map<std::string_view, const char *> table = [] {
        std::unordered_map<std::string_view, const char *> t;
        for (const SpanishEntry *e = kSpanishStrings; e->english != nullptr; e++) t.emplace(e->english, e->spanish);
        return t;
    }();
    return table;
}

// trId / winId results by the literal's address (node-based map: the c_str() pointers stay valid until clear()).
std::unordered_map<const char *, std::string> gIdLabels, gWinIds;

bool startsWithEs(const char *s) { return s != nullptr && s[0] == 'e' && s[1] == 's' && (s[2] == '\0' || s[2] == '_' || s[2] == '.' || s[2] == '@' || s[2] == ':'); }

} // namespace

void i18nSetLanguage(StudioLang lang) {
    if (lang == gLang) return;
    gLang = lang;
    gIdLabels.clear();
    gWinIds.clear();
}

StudioLang i18nLanguage() { return gLang; }

bool i18nParseLanguage(const char *text, StudioLang &out) {
    if (text == nullptr) return false;
    if (!std::strcmp(text, "en") || !std::strcmp(text, "eng") || !std::strcmp(text, "english")) { out = StudioLang::English; return true; }
    if (!std::strcmp(text, "es") || !std::strcmp(text, "spa") || !std::strcmp(text, "spanish")) { out = StudioLang::Spanish; return true; }
    return false;
}

const char *i18nLanguageCode(StudioLang lang) { return lang == StudioLang::Spanish ? "es" : "en"; }

StudioLang i18nDetectLanguage() {
    const char *list = std::getenv("LANGUAGE"); // "es:en": the first entry decides, like gettext
    if (list != nullptr && list[0] != '\0') return startsWithEs(list) ? StudioLang::Spanish : StudioLang::English;
    for (const char *name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char *v = std::getenv(name);
        if (v != nullptr && v[0] != '\0') return startsWithEs(v) ? StudioLang::Spanish : StudioLang::English;
    }
    return StudioLang::English;
}

void i18nLockLanguage(bool locked) { gLocked = locked; }
bool i18nLanguageLocked() { return gLocked; }

const char *tr(const char *english) {
    if (gLang == StudioLang::English || english == nullptr) return english;
    const auto &t = spanishTable();
    auto it = t.find(english);
    return it != t.end() ? it->second : english;
}

std::string trf(const char *englishFormat, ...) {
    const char *fmt = tr(englishFormat);
    va_list ap, copy;
    va_start(ap, englishFormat);
    va_copy(copy, ap);
    int n = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    std::string out;
    if (n > 0) {
        out.resize(static_cast<size_t>(n) + 1);
        std::vsnprintf(&out[0], out.size(), fmt, ap);
        out.resize(static_cast<size_t>(n));
    }
    va_end(ap);
    return out;
}

const char *trId(const char *english) {
    auto it = gIdLabels.find(english);
    if (it != gIdLabels.end()) return it->second.c_str();
    std::string shown = english;
    size_t hashes = shown.find("##");
    if (hashes != std::string::npos) shown.resize(hashes);
    std::string label = std::string(tr(shown.c_str())) + "###" + english;
    return gIdLabels.emplace(english, std::move(label)).first->second.c_str();
}

const char *winId(const char *english) {
    auto it = gWinIds.find(english);
    if (it != gWinIds.end()) return it->second.c_str();
    return gWinIds.emplace(english, std::string("###") + english).first->second.c_str();
}

size_t i18nSpanishCount() {
    size_t n = 0;
    for (const SpanishEntry *e = kSpanishStrings; e->english != nullptr; e++) n++;
    return n;
}

namespace {

// The conversion specifiers of a printf format, in order: "%d of %s" -> "ds". "%%" is not one.
std::string specifiersOf(const char *fmt) {
    std::string out;
    for (const char *p = fmt; *p != '\0'; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        std::string spec;
        while (*p != '\0' && std::strchr("-+ #0123456789.*hlLqjzt", *p) != nullptr) { if (*p == '*') spec += '*'; p++; }
        if (*p == '\0') break;
        out += spec;
        out += (*p == 'i' ? 'd' : *p);
    }
    return out;
}

} // namespace

int i18nCheckTable() {
    int problems = 0;
    std::unordered_map<std::string_view, int> seen;
    size_t n = 0;
    for (const SpanishEntry *e = kSpanishStrings; e->english != nullptr; e++, n++) {
        if (e->english[0] == '\0' || e->spanish == nullptr || e->spanish[0] == '\0') {
            std::fprintf(stderr, "studio: strings: empty entry for \"%s\"\n", e->english);
            problems++;
            continue;
        }
        if (seen[e->english]++ != 0) {
            std::fprintf(stderr, "studio: strings: duplicate key \"%s\"\n", e->english);
            problems++;
        }
        if (specifiersOf(e->english) != specifiersOf(e->spanish)) {
            std::fprintf(stderr, "studio: strings: the printf specifiers differ: \"%s\" / \"%s\"\n", e->english, e->spanish);
            problems++;
        }
    }
    std::printf("studio: strings: %zu Spanish entries, %d problems\n", n, problems);
    return problems == 0 ? 0 : 1;
}
