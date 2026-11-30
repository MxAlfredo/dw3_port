// The columns and notes of the game's tables as a modder reads them; see table_labels.cpp.
#ifndef DW3_STUDIO_TABLE_LABELS_H
#define DW3_STUDIO_TABLE_LABELS_H

#include <string>

// "Digimon EXP" for the column digimonExp of battle_rewards, in the UI language; the generated name (plain) when nobody has named it.
std::string tableFieldTitle(const std::string &table, const std::string &field, const std::string &plain);
// One short sentence about the column in the UI language; the export's first sentence (English) when nobody has written one.
std::string tableFieldAbout(const std::string &table, const std::string &field, const std::string &note);
// When the game reads the table, short, in the UI language ("" never; the export's own words when the pattern is not known).
std::string tableWhenShort(const std::string &note);

// A note of the export (a column's, "key", "when" or "about") in the UI language, whole: English as exported; Spanish from table_notes_es.cpp, and the
// note itself when nobody has translated it (the table test lists those). `field` is the note's own name ("charisma", "step3", "about").
std::string tableNoteText(const std::string &table, const std::string &field, const std::string &note);
// True when the note has a Spanish text (what the test of the tables asks of every note the export carries).
bool tableNoteHasSpanish(const std::string &table, const std::string &field, const std::string &note);
// The Spanish text for one normalised key, nullptr when there is none (table_notes_es.cpp).
const char *tableNoteSpanish(const std::string &key);

#endif
