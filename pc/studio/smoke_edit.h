// The headless proof of the edit path (--studio-test-move): moves one item through the same command the Inspector
// uses, undoes it, redoes it, saves, and loads the saved stage again to see the new position on disk.
#ifndef DW3_STUDIO_SMOKE_EDIT_H
#define DW3_STUDIO_SMOKE_EDIT_H

#include <memory>
#include <string>

#include "stage_view.h"

// Finds the item `id` (spawns, slots, actors, events), moves it by (dx, dy) and runs the checks. Prints
// "studio: edit <id> moved, undo ok, redo ok, saved" and "studio: reload ok"; false with a reason in err when a step fails.
bool runMoveTest(StageView &v, const std::string &id, int dx, int dy, std::string &err);

// The headless proof of the editing tools (--studio-test-edit): runs a scripted sequence through the command functions the
// tools use (paint a floor block and an area, place a spawn and an actor, draw an exit and give it a target, move things),
// undoes all of it and checks the stage is the loaded one, redoes all, saves, loads the saved folder again and checks
// every change is there and validation has no errors. Prints one line per step and "studio: edit script ok"; false with
// a reason in err when a step fails.
bool runEditTest(StageView &v, std::string &err);

// The headless proof of deleting, battles, targets and duplicating (--studio-test-edit2), through the command functions the
// Inspector and the tools use. It gives the stage a triggers.png and three slots when it lacks them (saved in the stage's
// folder, so run it on a scratch COPY of a mod), then: deletes the middle slot and checks the triggers plane (the slot's cells 0,
// later slots renumbered, undo/redo), paints "+ new area" (the battle entry comes with the first stroke), edits a battle,
// deletes a battle (areas.png and the later "area" numbers follow), sets an exit's target as a mod stage and as a number,
// duplicates a spawn, an exit and a battle. Then undoes all (equal to the stage it started from), redoes all, saves, loads
// again and validates. `pv` may be replaced by a freshly opened view. Prints one line per step and "studio: edit2 script ok".
bool runEditTest2(std::unique_ptr<StageView> &pv, std::string &err);

// The headless proof of hidden spots (--studio-test-hidden), on the opened stage or patch: lists the spots, moves one, adds one, duplicates and deletes
// the copy, deletes another, sets the weight of the first common prize to 7, undoes all (equal to the start), redoes all, saves, opens the folder again
// (equal) and reads the saved stage.json: hiddenSpots.add and the prize edit are there, 0 problems. Prints "studio: hidden script ok"; false with a
// reason in err. A mod stage must start with 5 spots (training-field:lower).
bool runHiddenTest(std::unique_ptr<StageView> &pv, std::string &err);

// The headless proof of art by reference (--studio-test-art, ADR-021), on a scratch copy of a mod stage that has "backgroundParts" and objects that name sheets: the parts
// and sheets read back (coreStageBackgroundParts, coreStageSheets), the picture the map shows has the first part's pixels from the original's exported background.png
// (skipped with a line when the player's data has no such stage), a frame of each sheet composes from the exported pieces, and a save and reopen keeps every number.
// Prints "studio: art script ok"; false with a reason in err.
bool runArtTest(std::unique_ptr<StageView> &pv, std::string &err);

// The headless proof of the place flow (--studio-test-places). On an original stage (read-only): finds the Submarimon port and the dig hole and checks
// their requirements in words (story step 15 / the Digi-Egg of Sincerity, step 30 / the Digi-Egg of Knowledge) and that they stand on the map. On a mod
// stage (run it on a scratch COPY): places a dig hole, a Submarimon port and a fishing spot through makePlaceCommand, checks type, destination and
// conditions, undoes all (equal to the start), redoes all, saves, reopens (equal) and validates. Prints "studio: places script ok".
bool runPlacesTest(std::unique_ptr<StageView> &pv, std::string &err);

// The save and the reopen the proofs share: coreStageSave of the stage into its folder (the history is marked clean), and a freshly opened view of that folder.
bool smokeSaveView(StageView &v, std::string &err);
bool smokeReopen(std::unique_ptr<StageView> &pv, std::string &err);

#endif
