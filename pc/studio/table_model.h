// The model of the table editor (World Editor W1b, ADR-020): one table of the game (data/tables/<table>.json, the port's reference export of the
// original values with their ranges and notes) and one mod's patch of it (<mod>/tables/<table>.json). It holds the mod's edits per cell, says what the
// game will use (the result), and saves the patch.
//
// The result is NOT computed here. The table is registered with the shim's own merge (shim/table_mods.c: the same parser, "*k"/"+k"/"-k", clamping,
// list edits and mod order the game applies at load) over a copy of the original rows, the mod's edits are handed to it as the mod's patch text
// (tmSetPatch) and the rows it leaves are what the editor shows. The editor never re-implements the merge.
#ifndef DW3_STUDIO_TABLE_MODEL_H
#define DW3_STUDIO_TABLE_MODEL_H

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct ContentIndex;

// A column of the table, read from the reference export's "notes" (the range is in the note's own words: "Valid: 0 to 999999.").
struct TableField {
    std::string name;      // as the files write it: "digimonExp"
    std::string plain;     // for people: "Digimon exp"
    std::string note;      // what it is (the export's note, with the range)
    std::string about;     // one short sentence about it in the UI language
    long long min = 0, max = 0;
    bool list = false;     // a list of ids (the shops' stock) instead of one number
    int listMax = 0;
};

// What the mod does to one cell: nothing, replaces it, multiplies it ("*k") or adds to it ("+k", "-k"); for a list field the whole list, or items to add and remove.
struct CellEdit {
    enum Kind { None, Set, Mul, Add } kind = None;
    double value = 0;
    bool listSet = false;
    std::vector<long long> list, add, remove;
    bool any() const { return kind != None || listSet || !add.empty() || !remove.empty(); }
};

class TableDoc {
public:
    TableDoc();
    ~TableDoc();
    TableDoc(const TableDoc &) = delete;
    TableDoc &operator=(const TableDoc &) = delete;

    // Reads the reference export and the mod's patch (when the file exists; `mod` empty: only the original, read-only) and registers the table with the shim.
    // `names` may be null; it gives the plain names of the rows and list items the export has no label for.
    bool open(const std::string &mod, const std::string &table, const ContentIndex *names, std::string &why);
    void close();
    bool isOpen() const { return open_; }
    bool editable() const { return !mod_.empty(); }
    const std::string &mod() const { return mod_; }
    const std::string &table() const { return table_; }
    const std::string &keyNote() const { return keyNote_; }
    const std::string &whenNote() const { return whenNote_; }
    // The same notes whole in the UI language (table_labels.h tableNoteText), for the hovers
    std::string keyNoteText() const;
    std::string whenNoteText() const;
    std::string file() const; // <mod>/tables/<table>.json

    int rows() const { return static_cast<int>(keys_.size()); }
    int fields() const { return static_cast<int>(fields_.size()); }
    const TableField &field(int f) const { return fields_[f]; }
    const std::string &key(int r) const { return keys_[r]; }
    std::string label(int r) const;      // "Pharaohmon", empty when the game names nothing for the row
    std::string itemName(int f, long long id) const; // a list item's name ("Digimushroom"), empty for none
    std::string valueName(int f, long long id) const; // the name a number of a scalar field stands for (the fighter of an enemy row, the enemy of an encounter), empty for none
    int rowOfKey(const std::string &key) const;

    long long original(int r, int f) const { return orig_[r][f]; }
    const std::vector<long long> &originalList(int r, int f) const { return origList_[r][f]; }
    long long result(int r, int f) const;                // what the game uses with every active mod
    std::vector<long long> resultList(int r, int f) const;
    const CellEdit &edit(int r, int f) const { return edits_[r][f]; }
    std::string editText(int r, int f) const;            // "12", "*1.5", "+3", "-3"; empty for none
    std::string problem(int r, int f) const;             // why the game will ignore this edit (a value outside the range...); empty when it is fine
    bool rowEdited(int r) const;
    int editedRows() const;
    bool changed() const;                                // different from the file on disk
    std::string otherMods() const;                       // the other active mods that patch this table, "mods/a, mods/b"; empty for none
    // What the shim's own load of the mod's file gave at open (the game's path: it reads the file itself, before the editor hands it the model's text):
    // the proof compares the editor's result with it.
    long long gameLoad(int r, int f) const { return loaded_[r][f]; }
    const std::vector<long long> &gameLoadList(int r, int f) const { return loadedList_[r][f]; }
    int extraRows() const { return static_cast<int>(extraRows_.size()); } // rows of the file this editor keeps as they are ("*", a mod's new encounter...)

    // Editing (the mod's patch only). Each is false with the reason in why and changes nothing. `text`: "12" replaces, "=-3" replaces with a negative,
    // "*1.5" multiplies, "+3" and "-3" add, "" reverts.
    bool setCell(int r, int f, const std::string &text, std::string &why);
    bool addListItem(int r, int f, long long id, std::string &why);
    bool removeListItem(int r, int f, long long id, std::string &why);
    bool setList(int r, int f, const std::vector<long long> &ids, std::string &why);
    void revertCell(int r, int f);
    void revertRow(int r);
    void revertAll();
    bool save(std::string &why);                         // writes the patch (only the changed rows); false with the reason
    // The patch as it would be written now.
    std::string patchText() const;

private:
    struct Impl;
    Impl *d_ = nullptr;
    bool open_ = false;
    std::string mod_, table_, keyNote_, whenNote_;
    std::vector<TableField> fields_;
    std::vector<std::string> keys_, labels_;
    std::vector<std::vector<long long>> orig_;
    std::vector<std::vector<std::vector<long long>>> origList_;
    std::vector<std::vector<CellEdit>> edits_;
    std::vector<std::pair<std::string, std::string>> topExtras_; // other members of the file, as JSON text
    std::vector<std::pair<std::string, std::string>> extraRows_; // rows this editor keeps as they are, as JSON text
    std::vector<std::vector<std::pair<std::string, std::string>>> extraFields_; // by row: fields the table does not have
    std::map<long long, std::string> itemNames_;
    std::map<int, std::map<long long, std::string>> valueNames_; // by field
    std::vector<std::vector<long long>> loaded_;
    std::vector<std::vector<std::vector<long long>>> loadedList_;
    std::string saved_;                                  // the text on disk (or what an empty patch is)
    std::string error_;
    bool commitList(int r, int f, const CellEdit &next, const std::vector<long long> &expected, std::string &why);
    void refresh();
    std::string serialise(bool withExtras) const;
};

// The field name for people: "digimonExp" -> "Digimon exp".
std::string tablePlainName(const std::string &name);

#endif
