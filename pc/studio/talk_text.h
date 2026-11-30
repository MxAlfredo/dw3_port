// The game's talk lines in the Studio's language, read at run time from the exported text (<data>/text/<language>/<x>s<file>.json):
// a stage's "textFile" and a talk's "entry" name one line. The Spanish interface shows the user's Spanish text (the es-419 folder when
// the export has it, else spa); the English one shows eng. A line the chosen language does not have falls back to English.
#ifndef DW3_STUDIO_TALK_TEXT_H
#define DW3_STUDIO_TALK_TEXT_H

#include <string>
#include <vector>

// The raw line (speaker and page codes in braces kept) of `entry` in the stage text file number `textFile`; empty when it is not exported.
std::string gameTalkLine(int textFile, int entry);

// Every line of the entry (a pack's part has several), raw; empty when it is not exported. gameTalkLine is the first one with words to read.
std::vector<std::string> gameTalkLines(int textFile, int entry);

// The speaker's name of a raw line ("{hablante}Kazuki{hablante}..."), empty when the line has none (or only a face code).
std::string talkSpeaker(const std::string &raw);

// What a line says for a label: the speaker and the codes in braces left out, the pages on one line, cut after about `maxChars` characters ("..." added).
std::string talkWords(const std::string &raw, size_t maxChars);

// Forget the cached files (the data folder changed).
void talkTextReload();

#endif
