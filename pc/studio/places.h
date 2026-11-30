// The "place" layer over the stage's slots (T22, S16): every slot is one friendly kind of place (an exit, a dig hole, a Submarimon port, a fishing
// spot, a ladder...) with a name, a colour, a one-line explanation and its requirement in words. The stage format is unchanged: a place is a slot, its kind
// comes from the slot's "type" (core/stage_codes.c: exit, climb-up, climb-down, drop, depth, map, gauge, event, warp-1, warp-0, slide, stop-slide, launch,
// launch-out) and its requirement from the slot's "conditions" (what src/field/field_mode/trigger.c checks before it offers the slot).
#ifndef DW3_STUDIO_PLACES_H
#define DW3_STUDIO_PLACES_H

#include <memory>
#include <string>
#include <vector>

#include "edit_history.h"
#include "imgui.h"
#include "stage_view.h"
#include "theme.h"

enum class PlaceKind { Exit, DigHole, SubPort, Fishing, ClimbUp, ClimbDown, Drop, Depth, FloorSwitch, EventTrigger, Slide, StopSlide, Launch, LaunchOut, Other };

struct PlaceInfo {
    PlaceKind kind = PlaceKind::Exit;
    const char *label = "";   // "Dig hole", in the Studio's language
    const char *about = "";   // one line: what the place does
    ImU32 colour = 0; // the colour of the kind's family (theme.h)
    ImVec4 colourF;
    ColourFamily family = ColourFamily::Movement;
    const char *icon = ""; // the Lucide glyph on the map, in the combo and in the legend
};

// The kind of a slot: from its "type" (a name or a number 1..14); a slot without one is an exit, or an event trigger when it names an "event".
PlaceKind placeKindOf(const CoreItem &slot);
// The same from a slot's stage.json row (an original stage the Studio reads without opening it).
PlaceKind placeKindOfJson(const ExtJson &slot);
// What a slot of an original stage is, in words ("Exit to Central Park", "Dig hole", "Event trigger: <first words>"): the kind's label, the place an exit
// goes to and the words of the event a trigger starts, both given by the caller ("" when unknown).
std::string placeSlotWords(const ExtJson &slot, const std::string &destination, const std::string &eventWords);
PlaceInfo placeInfo(PlaceKind kind);
PlaceInfo placeInfo(const CoreItem &slot);
// Every kind of place, in menu order (the Layers legend lists them).
const std::vector<PlaceKind> &allPlaceKinds();
// The slot type name the game reads for a kind ("warp-1"); null for Other.
const char *placeTypeName(PlaceKind kind);

// What the place asks of the player, one line each, in words: the item ("Needs the Fishing Pole"), the story ("Opens when the story reaches step 15
// (the Digi-Egg of Sincerity is given)"), the other conditions as the Behaviour dialog words them. `patchAdded` is true for a slot a patch adds to an
// original stage (a gauge slot with no conditions then asks for the Fishing Pole by itself, shim/stage_mods.c). Empty list: nothing is needed.
std::vector<std::string> placeRequirements(const CoreItem &slot, bool patchAdded);
// The story step -> the event of the story that gives a Digi-Egg (src/field/stages/south_sector/wstag460.c endEvent370 and wstag526.c endEvent760); null when
// the step is not one of those two.
const char *placeMilestoneName(int progressStep);

// One line, in the Studio's language, of what a newly placed spot of that kind asks of the player (the requirement makePlaceCommand gives it).
const char *placeRequirementLine(PlaceKind kind);
// The kinds the "Place" flow creates, in menu order.
const std::vector<PlaceKind> &placeableKinds();
// A new place of that kind over the rectangle: a slot with the type, the usual destination and the requirement the originals use, one undo step, selected.
// Null where slots cannot be added or the rectangle is empty.
std::unique_ptr<EditCommand> makePlaceCommand(const StageView &v, PlaceKind kind, int x, int y, int w, int h);

// The marker of a kind at a point of the map: a round chip with the kind's icon (the icon tells the kinds apart without reading the label).
void drawPlaceGlyph(ImDrawList *dl, ImVec2 centre, PlaceKind kind, ImU32 colour, float radius);

#endif
