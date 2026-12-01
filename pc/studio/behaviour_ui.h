// The Inspector's sections for an actor's behaviour (T5j): "Appears when" and "Talks". See behaviour.h for the model.
#ifndef DW3_STUDIO_BEHAVIOUR_UI_H
#define DW3_STUDIO_BEHAVIOUR_UI_H

#include <memory>
#include <string>
#include <vector>

#include "behaviour.h"

#include "stage_view.h"

struct StageBrowser;

// The Inspector's "Behaviour" section: one line for when the actor appears, a table of its talks (double-click opens one) and the buttons
// that open the dialog. `locked`: the buttons that change something are disabled; the dialog opens read-only.
void drawBehaviourSummary(StageView &v, const CoreItem &actor, bool locked);

// The UI-language word for a row kind of the vocabulary ("balloon" -> "globo"): the name the stage file writes stays as it is, this is what the modder reads.
const char *scriptKindWord(const char *name);
// The one-line help of a row kind (the vocabulary's English text) in the UI's language (World Editor S6).
const char *scriptKindHelp(const char *english);

// When the actor appears as one line for a tooltip: "always" or its condition rows joined by "; " (the text the Behaviour section shows).
std::string appearsWhenText(const CoreItem &actor);

// A talk's conditions or actions as the words of the table: "always" / "none" when empty, else the rows joined by "; " (never a bare count).
std::string talkRulesText(const std::vector<Row> &rows, bool conditions);

// The dialog where the behaviour is edited (RPG Maker's event pages): the page list on the left ("Appears when", then the talks) and the
// page on the right (a talk has the tabs Text, Conditions and Actions). Call it every frame from a window (it opens a modal popup);
// it draws nothing while it is closed. Every change is one command through v.history.run; "Discard changes" undoes back to where it opened.
// One undo step that sets the speaker label (see speakerOfText) of every text of the actor's talks that belongs to the stage's
// mod, in every language that has the text; null when nothing changes.
std::unique_ptr<EditCommand> makeSetSpeakerCommand(const StageView &v, const CoreItem &actor, const std::string &name);
// The label the actor's talks show: the first one found in their English texts; empty when none has one.
std::string speakerOfActor(const StageView &v, const CoreItem &actor);

// The searchable list button and the mod flag/counter combo of the dialog, for the Test profile section: true in the frame a value is chosen.
bool uiRefPicker(const char *id, const std::vector<RefEntry> &entries, const std::string &current, std::string &chosen, const char *emptyLabel = nullptr, float width = 0.0f, bool allowRaw = false); // width 0: as wide as the label
// The stages a warp or an exit can lead to (originals by number and place name, then the enabled mods' stages), for a uiRefPicker.
const std::vector<RefEntry> &uiStageEntries(const StageBrowser *browser);
bool uiFlagCombo(StageView &v, const char *id, const std::string &current, bool counter, std::string &chosen, const char *emptyLabel = nullptr, float width = 0.0f);

void drawBehaviourDialog(StageView *v, const StageBrowser *browser);

// Opens the dialog on the selected actor at that page (-1: "Appears when", n: talk n+1) the next time drawBehaviourDialog runs.
void behaviourOpenDialog(int page);
// The Flags panel's click on a talk: the same as behaviourOpenDialog(talk).
void behaviourFocusTalk(int talk);

#endif
