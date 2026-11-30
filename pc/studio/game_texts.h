// The texts of the whole game, per mod (World Editor W6, ADR-020): every line of the game's 50 text files that a mod can override, in the language the
// loader reads for it. The original lines are the exported ones (<data>/text/<language>/<file>.json); the mod's are <mod>/text/<language>/<file>.json.
//
// Nothing here is a second parser or a second set of rules. The files are the shim's text-v1 / overlay-v1 documents (text_codec.h: tcJsonParse is the strict
// reader the game uses, tcUglify and tcEncode turn a line into the bytes the game stores, so a character the game cannot write is refused with the
// loader's own words); Save writes the lines that differ from the original in the overlay-v1 format (tdJsonIsOverlay: the loader accepts a partial
// file in it, a text-v1 file must list every entry) and reads the file back through the same reader and encoder. The box check is the text layer's own:
// the widths come from trEngineMetrics (the glyph tables measureText uses) and the boxes from localization/layout.json (trLayoutParse), applied the way
// trReflowDoc applies them when the game starts; a file the layout has no box for is measured for information only.
#ifndef DW3_STUDIO_GAME_TEXTS_H
#define DW3_STUDIO_GAME_TEXTS_H

#include <string>
#include <vector>

// The languages the loader reads from a mod: tdLangDir order (eng fra ita ger spa). es-419 is not a mod language: text_data.c tdModFiles looks for
// text/spa/ and the Spanish file of a mod wins over the es-419 overlay too, so one Spanish file serves both Spanish variants of the game.
constexpr int kGameTextLangs = 5;
const char *gameTextLangCode(int lang);     // "eng", "fra", "ita", "ger", "spa"
std::string gameTextLangLabel(int lang);    // "French (fra)", in the Studio's language

int gameTextFiles();                        // 50
std::string gameTextTitle(const std::string &base); // what the file is for ("Item names"), the base itself when unknown
std::string gameTextBase(int file);         // "AMTMAP", "ITMINF", "TALK03"
int gameTextFileOf(const std::string &base); // any case; -1 for an unknown name
// "<mod>/text/<language>/<file>.json" as the game writes it (lower case, the language's letter and "s" before the name): "text/spa/ssitminf.json".
std::string gameTextRel(int lang, int file);
std::string gameTextOriginalPath(int lang, int file); // <data>/<gameTextRel>

// How a line sits in its box. kind: what is known about the box.
struct TextFit {
    enum Kind { Info, OneLine, TalkBox, MessageBox };
    Kind kind = Info;
    bool measured = false; // the text layer's metrics were available
    bool ok = true;
    int px = 0;            // the widest line, as the text layer measures it
    int budget = 0;        // the box's width (0: not known)
    int pagesAdded = 0;    // page breaks the game adds when it wraps the line
    std::string note;      // for people: what the check says (empty when nothing to say)
};

// One piece of a line for display: plain words, or a control code of the game shown as a chip.
struct TextChip {
    bool code = false;
    std::string text; // the words, or the chip's label ("page", "{0202}")
    std::string tip;  // what the code does (empty for words)
};
std::vector<TextChip> textChips(const std::string &line);

class GameTexts {
public:
    struct Entry {
        int part = -1;      // the part of a pack (the stages' dmg files), -1 for a flat file
        int index = 0;
        std::string original;
        std::string mod;    // the mod's line, valid when `has`
        bool has = false;   // the mod gives this line
    };

    // Reads the original file of `lang` and the mod's file when it has one (a text-v1 file that lists every entry counts only the lines that differ from the original).
    // False with a reason when the export has no such file or the mod's file is not a text file.
    bool open(const std::string &mod, int lang, int file, std::string &why);
    void close();
    bool isOpen() const { return open_; }
    int lang() const { return lang_; }
    int file() const { return file_; }
    const std::string &mod() const { return mod_; }
    std::string path() const;            // the mod's file (the one that exists, else where Save writes it)
    int count() const { return static_cast<int>(entries_.size()); }
    const Entry &at(int i) const { return entries_[static_cast<size_t>(i)]; }
    const std::string &shown(int i) const { return entries_[static_cast<size_t>(i)].has ? entries_[static_cast<size_t>(i)].mod : entries_[static_cast<size_t>(i)].original; }
    // "3" or "part 2, line 3": what a person calls the entry.
    std::string label(int i) const;
    // "part 2, line 3" or "3": the numbers of the entry (the label is what it is for when the data says).
    std::string numbers(int i) const;
    // Sets the mod's line; the original text (or "" when the entry has no change) takes it back to the original.
    void set(int i, const std::string &text);
    void revert(int i);
    bool changed() const { return changed_; }
    int overrides() const;               // lines the mod gives (saved or not)
    TextFit fit(int i) const;            // the line the game will show, in its box
    // The words of every entry the search matches: every word of `query` in the original, the mod's line or the number (any case).
    bool matches(int i, const std::string &query) const;

    // Writes <mod>/text/<language>/<file>.json (overlay-v1, only the lines that differ; the file is removed when none does), then reads it back with the
    // loader's reader and encoder and keeps what they say in problems(). False with a reason when the file cannot be written; problems are not a failure of the write.
    bool save(std::string &why);
    bool verified() const { return verified_; }
    const std::vector<std::string> &problems() const { return problems_; }

private:
    std::string existingPath() const;
    bool open_ = false, changed_ = false, verified_ = false;
    int lang_ = 0, file_ = 0;
    std::string mod_, modDir_;
    std::vector<Entry> entries_;
    std::vector<std::string> problems_;
};

#endif
