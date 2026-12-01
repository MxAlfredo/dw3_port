// The content index (World Editor W1a, ADR-020): every kind of content a mod can bring or change (stages, Digimon, partners,
// techniques, items, cards, tables, art, texts, audio, 3D models), listed per source (the original game and each mod) from the real
// files, so the Mods panel can browse, search and filter all of it and the Inspector can summarise an entry. It reads the
// exported data (portPath(PP_DATA)) and the mods' folders; it changes nothing except through contentCreateTable.
#ifndef DW3_STUDIO_CONTENT_INDEX_H
#define DW3_STUDIO_CONTENT_INDEX_H

#include <string>
#include <utility>
#include <vector>

#include "imgui.h"

struct StageBrowser;

enum class ContentType { Stage, Digimon, Partner, Tech, Item, Card, Table, Art, Text, Audio, Model, Character };
constexpr int kContentTypeCount = 12;

// Where an entry comes from: the original game, a mod's own new content, or a mod's entry that overrides an original one (a table
// patch, a patch of an original stage, a change of an original Digimon, the art of an original partner or sprite...).
enum class ContentOrigin { Original, Own, Changed };
enum class ContentFilter { All, Own, Original, Changed };

// The key prefix of a "3D models" entry that is a mod Digimon's model by reference ("by-reference:<digimon key>"): it opens the read-only viewer.
constexpr const char *kModelRefPrefix = "by-reference:";

struct ContentEntry {
    ContentType type = ContentType::Stage;
    std::string source;  // "" for the original game, else the mod's name
    ContentOrigin origin = ContentOrigin::Original;
    std::string key;     // what names it inside its source: "s330", "dw3:item/18", "betamon-pack:spark-bubble", "item_prices"
    std::string title;   // the name a person reads
    std::string detail;  // the dim second line
    std::string search;  // lower case text the search box looks in
    std::string path;    // the file or folder that holds it ("Open file")
    std::string thumb;   // a PNG that shows it (an original or mod sprite's first frame, a card's face); empty when it has none (W27)
    bool isFolder = false;
    bool attack = false; // a technique the game names "a" (recordIsAttack): the browser and the pickers list it apart, as "Attacks"
    int itemTop = -1, itemType = 0; // an item's group (item_groups.h): a mod's item takes its base's; -1 for anything else
    // Where the summary reads the fields from: a JSON file, the object `container`/`member` inside it ("entries"/"dw3:item/1"), or the whole file.
    std::string file, container, member;
};

// A starter team of a mod (a row of content/teams.json): listed under its own "Teams" node, not among the partners.
bool contentIsTeam(const ContentEntry &e);

struct ContentIndex {
    std::vector<ContentEntry> entries;
    std::vector<std::vector<int>> groups; // by group id (see contentGroup): indexes in entries
    std::vector<std::string> groupKeys;   // "<source>\n<type>" by group id
    bool exported = false;                // the data folder has the exported content
    int generation = 0;                   // how many times buildContentIndex made it: what lists derived from the files (the Battle browser's DNA animations) rebuild by
};

const char *contentTypeName(ContentType t);   // plural, in the Studio's language: "Stages"
const char *contentTypeNoun(ContentType t);   // singular, for "New ...": "stage"
const char *contentTypeIcon(ContentType t);   // a Lucide glyph (icons.h)
ImVec4 contentTypeColour(ContentType t);     // the theme's colour of its meaning family

// The entries of one source and type ("" for the original game), in the order of their files; empty when there are none.
const std::vector<int> &contentGroup(const ContentIndex &ix, const std::string &source, ContentType t);
// True when the entry shows under the filter (All, Own, Original, Changed); a mod's entry is Own or Changed, the game's is Original.
bool contentPasses(const ContentEntry &e, ContentFilter f);
// The indexes of the entries (every source and type) that pass the filter and whose text has every word of `query` (any case); an empty query
// takes them all. Ordered as the index.
std::vector<int> contentFind(const ContentIndex &ix, const std::string &query, ContentFilter f);
const ContentEntry *contentAt(const ContentIndex &ix, ContentType t, const std::string &source, const std::string &key);

// Builds the index from the exported data, the mods' folders and the stage lists the browser holds.
void buildContentIndex(StageBrowser &b);

// What the Inspector shows for an entry, read from its file: (label in plain words, value). The first rows are the entry's own fields.
// `ix` (when given) names what the entry refers to and puts a Digimon, partner or team in the words of the UI language (content_named.h).
std::vector<std::pair<std::string, std::string>> contentSummary(const ContentEntry &e, const ContentIndex *ix = nullptr);
// Which phase of the World Editor edits this kind of content ("Tables are edited in phase W1b"); empty for stages (they open in the Map).
std::string contentEditNote(ContentType t);

// "New...": empty when a new entry of this type can be made now, else why not ("arrives in W2"). A mod is always the target.
std::string contentNewReason(ContentType t);
// The tables of the original game a mod does not patch yet (names), for the Tables "New..." choice.
std::vector<std::string> contentFreeTables(const ContentIndex &ix, const std::string &mod);
// Makes <mod>/tables/<table>.json: a patch with no rows yet, in the format the game's own export of that table names ("item_prices-v1"). False with a
// reason when the table is not one of the game's, the mod has no folder or already patches it. Then run buildContentIndex again.
bool contentCreateTable(const std::string &mod, const std::string &table, std::string &why);

#endif
