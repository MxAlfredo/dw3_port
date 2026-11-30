// The mod's flags and counters (T5j, S9): every "mod-flag", "mod-var", "set-var" and "ask" name that the mod's stages use, where each one
// is read (conditions) and written (actions), and a warning for one that is read and never written or written and never read.
//
// There is no declaration of a flag in the data: a flag exists because a row names it. "+ new flag" only reserves a name for the pickers
// until a row uses it (kept for the session, not in the mod).
#ifndef DW3_STUDIO_FLAGS_PANEL_H
#define DW3_STUDIO_FLAGS_PANEL_H

#include <string>
#include <vector>

#include "stage_view.h"

extern const char *const kFlagsWindow;

// One place a flag is read or written. `index` is -1 and `openable` false for a stage the Studio cannot open the item of (a patch of an
// original stage, or a member that is not a list item).
struct FlagUse {
    std::string stage;          // the stage folder name ("training-field" has "lower", "upper")
    ItemKind kind = ItemKind::None;
    int index = -1;
    int talk = -1;              // the talk of an actor; -1: the item's own "conditions"
    bool openable = false;
    std::string where;          // "actor ranger, talk 2, conditions"
};

struct FlagInfo {
    std::string name;           // "<mod>:<name>"
    bool counter = false;       // used with mod-var, set-var or ask
    bool ownMod = false;        // the name starts with this mod's name
    bool reserved = false;      // "+ new flag", not used by any row yet
    std::vector<FlagUse> reads, writes;
};

struct FlagIndex {
    std::string mod;
    std::vector<FlagInfo> flags; // by name
};

// The index of the mod of the open stage (the open stage as it is now, the others as the files on disk), rebuilt when the stage changes.
const FlagIndex &flagIndex(const StageView &v);
// What a picker lists: the names a row can use. Counters are the names for mod-var and set-var, flags for mod-flag; a name that is both is a counter.
std::vector<std::string> flagNames(const StageView &v, bool counter);
// Reserves a name for the pickers ("+ new flag"). `name` is the part after "<mod>:"; false with a reason when it is not valid.
bool flagReserve(const StageView &v, const std::string &name, bool counter, std::string &why);
// The warning for a flag ("read but never written"), empty when there is none.
std::string flagWarning(const FlagInfo &f);

// A click on a use: open this stage, select the item and open the talk.
struct FlagsRequest {
    bool open = false;
    std::string stage;
    ItemRef item;
    int talk = -1;
};

// Keeps the Flags tab in front while on (the screenshot of the panel).
void flagsPanelShowTab(bool on);

void drawFlagsPanel(StageView *v, FlagsRequest &request);

#endif
