// The Studio's interface languages (English and Spanish). Every user-visible English text of the Studio goes through tr():
// the English text is its own key, so the code reads in English and English needs no table. The Spanish table is compiled in
// (strings_es.cpp); a text without a Spanish entry shows in English.
//
// ImGui ids must not depend on the language: a translated label that is also an id goes through trId() (the id stays the English
// text), a window title through trId() with its English name, and the code that finds a window by name through winId().
#ifndef DW3_STUDIO_I18N_H
#define DW3_STUDIO_I18N_H

#include <string>

enum class StudioLang { English, Spanish };

void i18nSetLanguage(StudioLang lang);
StudioLang i18nLanguage();
// "en" or "es" (also "eng", "spa", "english", "spanish"); false for anything else.
bool i18nParseLanguage(const char *text, StudioLang &out);
// The code saved in studio.ini and given to --studio-lang: "en" or "es".
const char *i18nLanguageCode(StudioLang lang);
// The language of the environment: Spanish when LC_ALL, LC_MESSAGES, LANG or LANGUAGE starts with "es", else English.
StudioLang i18nDetectLanguage();
// With a language given on the command line the studio.ini entry does not change it.
void i18nLockLanguage(bool locked);
bool i18nLanguageLocked();

// Marks an English text that is translated later (a table of names): the check reads it, the text stays as it is. Show it with tr().
#define TR_NOOP(english) english

// The text in the current language. `english` is also the key: write a literal (the check script reads it).
const char *tr(const char *english);
// The same with printf arguments; the Spanish text keeps the specifiers in the same order.
std::string trf(const char *englishFormat, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
// A label that is also an ImGui id: "Hecho###Done". The part after "##" of `english` (if any) is not shown, and the whole English
// text is the id. Only literals: the result is kept by the literal's address until the language changes.
const char *trId(const char *english);
// The id of a window or popup whose title is trId(english): "###Done". For DockBuilderDockWindow and FindWindowSettingsByID.
const char *winId(const char *english);

// Table access for the check (--studio-check-strings): how many Spanish entries there are.
size_t i18nSpanishCount();
// --studio-check-strings: walks the Spanish table (no empty or duplicate key, the same printf specifiers in both texts), prints
// "studio: strings: N Spanish entries, M problems" and returns the process exit code (0: sound).
int i18nCheckTable();

#endif
