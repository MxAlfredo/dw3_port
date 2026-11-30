// The named texts of a mod's talks (docs/stages.md section 8, format stage-text-v1): text/<lang>/stages.json, one table per language.
// The Studio keeps them in memory with the open stage (StageView::texts), changes them through edit commands (so undo covers them) and
// writes the files that changed when the stage is saved.
#ifndef DW3_STUDIO_MOD_TEXTS_H
#define DW3_STUDIO_MOD_TEXTS_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "edit_history.h"

struct StageView;

// The language folders the game knows (shim/text_data.c), English first: it is the one every name must have.
extern const char *const kTextLangs[];
extern const int kTextLangCount;

// The lines of one language in file order (a file written by hand keeps its order).
struct TextTable {
    std::vector<std::pair<std::string, std::string>> lines; // name (without the "<mod>:"), text
    std::string about;                                      // the file's "about", kept
    bool present = false;                                   // the file exists (or has lines)
    const std::string *find(const std::string &name) const;
    void set(const std::string &name, const std::string &text);
    void erase(const std::string &name);
    bool operator==(const TextTable &o) const { return lines == o.lines && about == o.about && present == o.present; }
};

struct ModTexts {
    TextTable lang[6];
    bool operator==(const ModTexts &o) const;
    // "intro" of "betamon-pack:intro" (empty when the name is not of mod `mod`)
    static std::string shortName(const std::string &full, const std::string &mod);
};

// Reads <modDir>/text/<lang>/stages.json for each language that has one. False with a reason when a file is not stage-text-v1.
bool modTextsLoad(ModTexts &t, const std::string &modDir, std::string &err);
// Writes the languages of `now` that differ from `saved` (the folder is made). The files hold format, about and texts.
bool modTextsSave(const ModTexts &now, const ModTexts &saved, const std::string &modDir, std::string &err);

// The mod folder of an open stage: <mod>/stages/<name> -> <mod>.
std::string modDirOfStage(const StageView &v);

// Sets one line of the stage's texts (an empty text removes the name from that language). One undo step. Null when nothing would change.
std::unique_ptr<EditCommand> makeSetTextCommand(const StageView &v, int lang, const std::string &name, const std::string &text);

// Saves the open stage: its folder with the core, then the mod's text files that changed. True on success, else a reason in err.
bool saveStageAndTexts(StageView &v, std::string &err);

// A valid unused name for a new text of an actor: "<stage>-<actor>-<n>" in a-z 0-9 - _.
std::string newTextName(const StageView &v, const std::string &actorId);

#endif
