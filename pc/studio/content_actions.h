// The one verb set of every browser (W38c, S28): Open, New, Duplicate, Rename, Delete, Show usages, Open folder, Copy to my mod. A row of the Mods browser or the Battle browser is a RowTarget;
// rowVerbs says which verbs work on it now (and why not, for the others), rowRun does one. The right-click menu draws the eight items in this order for every kind of row; double-click and Enter
// are Open; F2, Del and Ctrl+D are Rename, Delete and Duplicate. The "+" menus of the workspaces list what each one creates (NewKind).
//
// Nothing is deleted or renamed here: Delete, Rename and Duplicate hand a BrowserAction to the Studio, which opens the preview dialog (manage_ui) and runs content_delete.h / content_copy.h.
#ifndef DW3_STUDIO_CONTENT_ACTIONS_H
#define DW3_STUDIO_CONTENT_ACTIONS_H

#include <array>
#include <string>
#include <vector>

#include "content_delete.h"
#include "content_index.h"
#include "stage_browser.h"
#include "workspaces.h"

enum class RowVerb { Open = 0, New, Duplicate, Rename, Delete, ShowUsages, OpenFolder, CopyToMod };
constexpr int kRowVerbCount = 8;

struct VerbState {
    bool enabled = false;
    std::string reason; // why not (the disabled item's tooltip); empty when enabled
};
using RowVerbs = std::array<VerbState, kRowVerbCount>;

// What a row stands for: a content entry (every kind the index lists) or one of the Battle browser's own kinds.
enum class RowKind { Content, SpriteEffect, EffectModel, BattleStage, GameDna, Mod };
struct RowTarget {
    RowKind kind = RowKind::Content;
    ContentEntry entry; // Content: the index entry. The other kinds fill source, key, title, origin and path (an effect's folder) only.
    int id = -1;        // an effect, effect model or battle stage number, a game DNA pair's index
    // Mod: entry.source is the mod's folder name (the Mods browser's mod rows use the same eight verbs).
};
RowTarget rowTargetOf(const ContentEntry &e);
RowTarget rowTargetOfMod(const std::string &mod);
RowTarget rowTargetOfEffect(RowKind kind, const std::string &source, const std::string &name, const std::string &title, ContentOrigin origin, int id);

// The menu's item text for the verb (translated, "New <kind>..." with this row's kind).
std::string rowVerbText(RowVerb v, const RowTarget &t);
RowVerbs rowVerbs(const StageBrowser &b, const RowTarget &t);
// Does the verb ("Open" selects and opens the editor in the kind's workspace; the others as above). Dialog verbs set b.action for the Studio.
void rowRun(StageBrowser &b, const RowTarget &t, RowVerb v);
// The workspace a kind opens in (a stage: Field; a Digimon, partner, team or DNA pair: Characters; item, card, technique, table, text: Data; art, audio: Media; models, effects, battle stages: Battle).
Workspace rowWorkspaceOf(const RowTarget &t);
// What the verbs hand to content_delete.h / content_copy.h.
ContentTarget rowContentTarget(const RowTarget &t);
// Show usages: the files of the mods that name it. Empty names: the kind has no such references.
std::vector<std::string> rowUsageNames(const RowTarget &t);
std::vector<ContentUsage> rowUsages(const RowTarget &t);
// Opens the usages list of the row (a dialog the Studio draws: contentActionsDraw).
void rowShowUsages(StageBrowser &b, const RowTarget &t);
// The Start tab's list of the documents opened lately in a workspace (Characters, Data, Media); a click opens one again. `wrap` is the tab's text width.
void contentActionsDrawRecent(Workspace w, float wrap);
int contentActionsRecentCount(Workspace w); // how many it lists (the proof)
// The usages dialog; call once a frame from the main loop.
void contentActionsDraw(StageBrowser &b);
bool contentUsagesOpen();
// The usage the user clicked in the dialog opens (as the row's Open does); true when there was one.
bool contentUsagesOpenEntry(StageBrowser &b, size_t index);

// ---- the "+" menus ----
enum class NewKind { Stage, Digimon, Enemy, Partner, Tech, Item, Card, Table, Text, Art, Audio, Movie, Model, SpriteEffect, EffectModel };
// What the "+" menu of the browser of this workspace lists, in order (Field: stage; Battle: technique script copy, sprite effect, effect model; Characters: Digimon, partner, enemy; Data: item, technique,
// card, table, text; Media: picture, sound, movie, 3D model). Empty for a workspace with no browser.
std::vector<NewKind> newKindsFor(Workspace w);
const char *newKindLabel(NewKind k); // English id, tr() it ("Stage", "Digimon (wizard)"...)
const char *newKindIcon(NewKind k);
// The mod the new thing goes into: the mod picked in the Mods browser, else the only mod; empty when there is none to choose.
std::string newTargetMod(const StageBrowser &b);
// Empty when it can be made now, else why not (the disabled item's tooltip).
std::string newKindReason(const StageBrowser &b, NewKind k);
// Makes it (opens its dialog, wizard or editor) in `mod`; false when newKindReason is not empty.
bool newKindRun(StageBrowser &b, NewKind k, const std::string &mod);
// The kind of "New <noun>" a content type means (the row menu's New).
bool newKindOfContent(ContentType t, NewKind &out);

#endif
