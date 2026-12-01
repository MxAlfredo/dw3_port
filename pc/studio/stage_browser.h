// The Mods panel: the mods the game found, and under each one the new stages (stage-v2 folders) it carries.
// Clicking a stage asks the Studio to open it.
#ifndef DW3_STUDIO_STAGE_BROWSER_H
#define DW3_STUDIO_STAGE_BROWSER_H

#include <string>
#include <vector>

#include "content_delete.h"
#include "content_index.h"
#include "stage_view.h"

extern const char *const kTreeWindow;

// An original stage of the game that the data export left in <data>/stages/ (stage-v1 version 5, docs/stages.md).
struct OriginalStage {
    std::string name;  // "s330"
    std::string title; // the place's name when the game has one for the stage ("Central Park"), else the stage's own name from stage.json ("WSTAG330"); empty when neither
    std::string area;  // the name of the area the stage belongs to ("South Sector", the game's area banner); empty when the game has none for it
};
// The list scanStages made last, or one made now when none was: lets code that has no StageBrowser (the test profile's pickers) name places too.
const std::vector<OriginalStage> &knownOriginalStages();

// Where the game keeps a stage's name: the entries of its area-name banner in the area (STAREA) and place (STNAME) text files. The host (pc/boot.c) knows the table;
// 0 when the stage has no banner. Set once before the first scan; without it the list shows WSTAGnnn.
typedef int (*PlaceLookup)(int stage, int *area, int *place);
void setPlaceLookup(PlaceLookup lookup);

// "s330", "S330": the folder of an original stage (a patch of it, or the export of it), never a new stage.
bool isOriginalStageName(const char *name);

// What the user asked for in the panel's buttons and context menus; the Studio runs it (dialogs, trash, rescan).
enum class BrowserAct { None, NewMod, NewStage, ToggleEnabled, OpenFolder, RenameMod, DeleteMod, RenameStage, DuplicateStage, DeleteStage, ExportZip, InstallZip, DeleteDigimon, DeletePartner, OpenStage, DeleteContent, RenameContent, DuplicateContent };
struct BrowserAction {
    BrowserAct act = BrowserAct::None;
    ContentTarget target; // DeleteContent / RenameContent / DuplicateContent (W38c): what the row model handed over (content_actions.h)
    std::string mod, stage; // DeleteDigimon / DeletePartner (W36a): `stage` is the folder name of the Digimon or partner inside `mod`
    bool enable = false; // ToggleEnabled: turn it on (true) or off (false)
};

// The entry of the content browser the Inspector summarises (not a stage: a stage opens in the Map).
struct ContentSel {
    bool active = false;
    ContentType type = ContentType::Item;
    std::string source, key;
};

struct StageBrowser {
    ContentIndex content;                              // every kind of content of the game and the mods; rebuilt by scanStages
    ContentSel sel;
    ContentFilter filter = ContentFilter::All;
    char search[128] = "";                             // the search box
    std::string openNodeOf;                            // "<mod or empty>\n<type number>": open that type's node at once (the screenshot)
    std::string notice;                                // the result of the last "New..." in the browser, shown under the bar
    std::string newTableMod;                           // the mod whose "New table" list is open
    std::string pendingTableMod, pendingTable;         // a table picked in that list; made after the rows were drawn
    bool recordNodes = false;                          // the proof: drawStageBrowser lists the kind nodes it drew in drawnNodes ("<source>|<name>")
    std::vector<std::string> drawnNodes;
    bool wantNewTable = false;                         // the "+" menu asked for the table list of newTableMod: the browser opens it
    std::vector<OriginalStage> originals; // filled by scanStages, ascending by name; empty when nothing is exported
    std::vector<std::vector<std::string>> stagesOfMod; // by index in modsReportAt; filled by scanStages
    std::vector<std::vector<std::string>> patchesOfMod; // by index in modsReportAt: the "sNNN" folders whose stage.json is a stage-patch-v1; filled by scanStages
    int selectedMod = -1;                              // index in modsReportAt, -1 for none
    bool drawn = false;                                // the panel has been drawn at least once
    BrowserAction action;                              // set by drawStageBrowser when a menu item was picked; the caller takes it and resets it
    std::string openMenuOf;                            // "<mod>" or "<mod>:<stage>": open its context menu at once (the screenshot)
};

// Also lists the exported original stages of <data>/stages/.
// Lists the folders of <mod>/stages/ that are new stages (stagesOfMod) and, apart, the patches of original stages (patchesOfMod: "s" + 3 digits with a stage-patch-v1 stage.json, docs/stages.md section 13).
void scanStages(StageBrowser &b);

// "enabled", "disabled" ... the state of a mod in words.
const char *modStatusWord(int status);

// The folder of an original stage: <data>/stages/<name>. Empty when the data folder is unknown.
std::string originalStageFolder(const std::string &name);

// The folder of a new stage: <mod dir>/stages/<name>. Empty when no such mod is in the report.
std::string stageFolder(const std::string &mod, const std::string &name);

// Draws the panel: the search and filters, the mods with their content, then the original game's. Opening a stage (double-click, Enter, the menu's Open) sets b.action to OpenStage.
void drawStageBrowser(StageBrowser &b, const char *modsDir, const StageView *open);

#endif
