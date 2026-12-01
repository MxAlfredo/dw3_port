// W36a (S26): deleting what a mod added. A Digimon of a mod (a partner form or an enemy), or a whole partner package (the partner, its forms, its starter team, its
// unlock quest rows and its art), moves to the trash and the mod's references to it are cleaned. No ImGui here: the confirm dialog (manage_ui), the editors' buttons and
// the headless proofs all call these.
//
//   plan = contentDeletePlan(...)     reads the files and says exactly what would move and what would be edited (nothing is changed)
//   contentDeleteText(plan)           the same, as the lines of the confirm dialog
//   contentDeleteRun(plan, result)    does it: the references are cleaned through the models that write them (PartnerDoc, DnaDoc, the encounters and tables writers),
//                                     then each folder goes through moveToTrash (the system trash, else <mods>/.trash/): nothing is deleted for good
//
// Only a mod's own content can be deleted: an original (or a "d<nnn>" folder, a change to an original) is refused with the reason. A reference the Studio cannot clean
// safely (another partner that STARTS as the form, another mod's file, a model donor) is never edited silently: the plan lists it as a warning, and the result lists what
// still names the deleted thing after the run.
#ifndef DW3_STUDIO_CONTENT_DELETE_H
#define DW3_STUDIO_CONTENT_DELETE_H

#include <string>
#include <vector>

#include "content_index.h"

// Digimon: one form or enemy (digimon/<key>/); Partner: the whole package; Content (W38c): any other thing a mod added, described by a ContentTarget.
enum class DeleteWhat { Digimon, Partner, Content };

struct DeleteStep {
    std::string file;  // the file that is edited, relative to its mod ("partners/betamon/partner.json")
    std::string entry; // the entry of it that goes ("evolution link to betamon-pack:seadramon")
};

struct DeletePlan {
    DeleteWhat what = DeleteWhat::Digimon;
    std::string mod, key; // key: the folder name inside the mod ("seadramon"), not "<mod>:<key>"
    std::string title;    // what it is, for the dialog ("Seadramon")
    ContentType type = ContentType::Item; // Content
    std::string noun;     // Content: what kind of thing it is ("technique"), for the dialog
    std::vector<std::string> folders;   // absolute paths that move to the trash
    std::vector<DeleteStep> cleanups;   // the references that are cleaned
    std::vector<std::string> warnings;  // what names it and is not cleaned (never silently broken)
    std::vector<std::string> names;     // Content: the "<mod>:<key>" others may write for it (read again after the run)

    // What contentDeleteRun does for each cleanup (parallel to `cleanups`).
    struct Action {
        enum Kind { EvolutionLink, EvolutionNeed, EncounterCells, DnaPair, Team, SpecialRow, RemoveEntry } kind = EvolutionLink;
        std::string a, b; // the owner (a partner key, a pair key, a team key, a row name) and the thing it names; RemoveEntry: the file and the entry's key
        ContentType type = ContentType::Item; // RemoveEntry: which kind of file it is
    };
    std::vector<Action> actions;
};

struct DeleteResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> trashed;   // where each folder went
    std::vector<std::string> cleaned;   // what was edited, one line each
    std::vector<std::string> leftovers; // files that still name the deleted thing after the run (warnings, not errors)
};

// `key` is the folder name ("seadramon") or the full name ("betamon-pack:seadramon"); a Partner's is the partner's folder under partners/. False with the reason in `why`
// (an original, a name that is not in the mod, a mod that is not there).
bool contentDeletePlan(DeleteWhat what, const std::string &mod, const std::string &key, DeletePlan &plan, std::string &why);
// W38c: what the row model deletes, whatever the kind. A target either has `entryFile` (an entry of a shared content file: items, techniques, teams), or
// `path` (a file or folder that holds it all: a card, table, text, picture, sound, model, effect), and `names`: the "<mod>:<key>" the other files may write for it (listed as warnings).
struct ContentTarget {
    ContentType type = ContentType::Item;
    std::string noun, mod, key; // key: "<mod>:<name>" or the file's own name
    std::string path;           // the folder or file that goes to the trash (never a shared file)
    std::string entryFile, entryKey; // an entry that is taken out of this content file (entryKey as the file writes it: the bare name, without the "<mod>:")
    std::vector<std::string> names;
    std::string note;           // an extra warning ("the Digimon keeps ...")
};
bool contentDeleteTargetPlan(const ContentTarget &t, DeletePlan &plan, std::string &why);

// The JSON text of the entry `key` of `container` ("new" for items, techniques and teams, "pairs" for DNA) in the content file, members at depth 2; empty when it is not there.
std::string contentEntryText(const std::string &file, const std::string &key, const char *container = "new");

// Where a mod's files name `names` (quoted "<mod>:<key>", or the forms contentNamesOfPath says): one row per file. "Show usages" lists these; `folders` and `skipFile`s are left out.
struct ContentUsage {
    std::string mod, file; // the file relative to the mod
    std::string name;      // which of the names it holds
};
std::vector<ContentUsage> contentUsages(const std::vector<std::string> &names, const std::vector<std::string> &skipFolders = {}, const std::vector<std::string> &skipFiles = {});

// The names the files of the mods may write for a file or folder of `mod` that a loader reads by name: a sprite (`"sprite": "<name>"`, bare or "<mod>:<name>"), an emote ("<mod>:<name>"), the rows of
// special_conditions. Forms: a plain name is a quoted string; "key=value" a member `"key": "value"`; "key=value@mod" only in the files of that mod. Empty for what the game names by number (a text, a sound).
std::vector<std::string> contentNamesOfPath(const std::string &mod, const std::string &path);

// The confirm dialog's lines: what moves to the trash (and where), what is cleaned, the warnings.
std::string contentDeleteText(const DeletePlan &plan);
bool contentDeleteRun(const DeletePlan &plan, DeleteResult &out);

// A window (the editors, the wizard's result) asks the Studio to open the confirm dialog for a delete; the Studio takes the request once a frame.
void contentDeleteRequest(DeleteWhat what, const std::string &mod, const std::string &key);
bool contentDeleteTake(DeleteWhat &what, std::string &mod, std::string &key);

#endif
