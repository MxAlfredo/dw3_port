// The place layer over slots (places.h).
#include "places.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "../core/stage_codes.h"
}
#include "behaviour.h"
#include "edit_commands.h"
#include "i18n.h"
#include "icons.h"
#include "pieces.h"
#include "theme.h"
#include "ui_widgets.h"

namespace {

struct Def {
    PlaceKind kind;
    const char *type;  // the slot type name (core/stage_codes.c)
    const char *label; // TR_NOOP
    const char *about; // TR_NOOP
    ColourFamily family; // the colour of the map comes from the family (theme.h)
    const char *icon;    // the Lucide glyph (icons.h)
};

// One row per kind; the colour is its family's, the glyph tells the kinds of a family apart. The explanations follow src/field/field_mode/trigger.c (FIELDSTG_offerTrigger, FIELDSTG_setOffTrigger).
const Def kDefs[] = {
    {PlaceKind::Exit, "exit", TR_NOOP("Exit"), TR_NOOP("Takes the player to another stage."), ColourFamily::Movement, ICON_LOG_OUT},
    {PlaceKind::DigHole, "warp-1", TR_NOOP("Dig hole"), TR_NOOP("A hole Digmon digs: plays the digging scene and takes the player underground."), ColourFamily::Movement, ICON_SHOVEL},
    {PlaceKind::SubPort, "warp-0", TR_NOOP("Submarimon port"), TR_NOOP("A port where Submarimon dives: plays the diving scene and takes the player under the water."), ColourFamily::Movement, ICON_ANCHOR},
    {PlaceKind::Fishing, "gauge", TR_NOOP("Fishing spot"), TR_NOOP("A spot to fish: starts the fishing gauge."), ColourFamily::Resource, ICON_FISH},
    {PlaceKind::ClimbUp, "climb-up", TR_NOOP("Climb up"), TR_NOOP("The player climbs up a ladder or a wall."), ColourFamily::Movement, ICON_ARROW_UP},
    {PlaceKind::ClimbDown, "climb-down", TR_NOOP("Climb down"), TR_NOOP("The player climbs down a ladder or a wall."), ColourFamily::Movement, ICON_ARROW_DOWN},
    {PlaceKind::Drop, "drop", TR_NOOP("Drop"), TR_NOOP("The player jumps down a ledge."), ColourFamily::Movement, ICON_ARROW_DOWN_TO_LINE},
    {PlaceKind::Depth, "depth", TR_NOOP("Depth"), TR_NOOP("Sets how deep the player stands while here (water, tunnels); nothing to press."), ColourFamily::Movement, ICON_WAVES},
    {PlaceKind::FloorSwitch, "map", TR_NOOP("Floor switch"), TR_NOOP("Changes which floor of the map the player walks on; nothing to press."), ColourFamily::Movement, ICON_LAYERS},
    {PlaceKind::EventTrigger, "event", TR_NOOP("Event trigger"), TR_NOOP("Starts an event (a cutscene or script) when the player steps here."), ColourFamily::Script, ICON_ZAP},
    {PlaceKind::Slide, "slide", TR_NOOP("Slide"), TR_NOOP("The player starts sliding in the direction of travel."), ColourFamily::Movement, ICON_TRENDING_DOWN},
    {PlaceKind::StopSlide, "stop-slide", TR_NOOP("Stop slide"), TR_NOOP("The player stops sliding."), ColourFamily::Movement, ICON_HAND},
    {PlaceKind::Launch, "launch", TR_NOOP("Launch"), TR_NOOP("Throws the player to a spot of the stage."), ColourFamily::Movement, ICON_ROCKET},
    {PlaceKind::LaunchOut, "launch-out", TR_NOOP("Launch out"), TR_NOOP("Throws the player to a spot and then on to another stage."), ColourFamily::Movement, ICON_ROCKET},
    {PlaceKind::Other, nullptr, TR_NOOP("Other spot"), TR_NOOP("A slot of a type the Studio has no name for."), ColourFamily::Neutral, ICON_CIRCLE_HELP},
};

const Def &defOf(PlaceKind k) {
    for (const Def &d : kDefs)
        if (d.kind == k) return d;
    return kDefs[sizeof kDefs / sizeof kDefs[0] - 1];
}

// The milestones that open the two gates the originals use, read in the source (see placeMilestoneName).
struct Milestone {
    int step;
    const char *what; // TR_NOOP
};
const Milestone kMilestones[] = {
    {15, TR_NOOP("the Digi-Egg of Sincerity")}, // wstag460.c endEvent370: GAME.progress = 0xF and ITEM(0, 0x10), the DE Sincerity
    {30, TR_NOOP("the Digi-Egg of Knowledge")}, // wstag526.c endEvent760: GAME.progress = 0x1E and ITEM(0, 0x11), the DE Knowledge
};

std::string argWords(const Arg &a) {
    if (!a.num) return a.s;
    char buf[40];
    std::snprintf(buf, sizeof buf, "%g", a.n);
    return buf;
}

std::string itemTitleOf(const std::string &key) {
    for (const RefEntry &e : itemEntries())
        if (e.key == key) return e.title.empty() ? key : e.title;
    return key;
}

// One condition row in words.
std::string requirementOf(const Row &r) {
    if (r.opaque) return r.json;
    const std::string kind = r.kind();
    const bool holds = r.a.size() < 3 || !r.a[2].num || r.a[2].n != 0; // the value: 1 asks that it holds, 0 that it does not
    if (kind == "item" && r.a.size() >= 2) {
        std::string title = itemTitleOf(argWords(r.a[1]));
        return holds ? trf("Needs the %s", title.c_str()) : trf("Only while the player does not have the %s", title.c_str());
    }
    if (kind == "special" && r.a.size() >= 2) {
        int lo = 0, hi = 0;
        if (specialProgressWindow(argWords(r.a[1]), &lo, &hi)) {
            if (holds) {
                if (hi >= 99) {
                    if (const char *what = placeMilestoneName(lo)) return trf("Opens when the story reaches step %d (%s is given)", lo, tr(what));
                    return trf("Opens when the story reaches step %d", lo);
                }
                return trf("Opens while the story is between steps %d and %d", lo, hi);
            }
            return hi >= 99 ? trf("Closes when the story reaches step %d", lo) : trf("Closed while the story is between steps %d and %d", lo, hi);
        }
        std::string meaning = modSpecialMeaning(argWords(r.a[1]));
        if (!meaning.empty()) return holds ? meaning : trf("not: %s", meaning.c_str());
    }
    std::string out;
    for (const Arg &a : r.a) {
        if (!out.empty()) out += ' ';
        out += argWords(a);
    }
    return out;
}

void setStage(CoreItem &it, int stage, int x, int y, int dir) {
    itemSetRestNumber(it, "stage", stage);
    it.x = x;
    it.y = y;
    it.dir = dir;
}

void setConditions(CoreItem &it, const std::vector<Row> &rows) {
    Behaviour b = behaviourOf(it);
    b.conditions = rows;
    behaviourStore(it, b);
}

Row row(const char *kind, const char *name, double value) {
    Row r;
    Arg k, n, v;
    k.s = kind;
    n.s = name;
    v.num = true;
    v.n = value;
    r.a = {k, n, v};
    return r;
}

} // namespace

const std::vector<PlaceKind> &allPlaceKinds() {
    static const std::vector<PlaceKind> k = [] {
        std::vector<PlaceKind> out;
        for (const Def &d : kDefs) out.push_back(d.kind);
        return out;
    }();
    return k;
}

const char *placeTypeName(PlaceKind kind) { return defOf(kind).type; }

PlaceKind placeKindOfJson(const ExtJson &rest) {
    const ExtJson *t = extJsonGet(&rest, "type");
    const char *name = nullptr;
    if (t != nullptr && t->t == 1) name = t->str;
    else if (t != nullptr && t->t == 0) name = scSlotTypeName(static_cast<int>(t->num)); // a number 1..14 is the name's place in the list
    if (name != nullptr) {
        for (const Def &d : kDefs)
            if (d.type != nullptr && std::strcmp(d.type, name) == 0) return d.kind;
        return PlaceKind::Other;
    }
    if (t != nullptr) return PlaceKind::Other;
    return extJsonGet(&rest, "event") != nullptr ? PlaceKind::EventTrigger : PlaceKind::Exit;
}

PlaceKind placeKindOf(const CoreItem &slot) { return placeKindOfJson(slot.rest); }

std::string placeSlotWords(const ExtJson &slot, const std::string &destination, const std::string &eventWords) {
    const PlaceKind kind = placeKindOfJson(slot);
    const std::string label = placeInfo(kind).label;
    if ((kind == PlaceKind::Exit || kind == PlaceKind::LaunchOut) && !destination.empty()) return trf("%s to %s", label.c_str(), destination.c_str());
    if (kind == PlaceKind::EventTrigger && !eventWords.empty()) return trf("%s: %s", label.c_str(), eventWords.c_str());
    return label;
}

PlaceInfo placeInfo(PlaceKind kind) {
    const Def &d = defOf(kind);
    PlaceInfo p;
    p.kind = d.kind;
    p.label = tr(d.label);
    p.about = tr(d.about);
    p.family = d.family;
    p.icon = d.icon;
    p.colourF = themeFamilyColour(d.family);
    p.colour = ImGui::ColorConvertFloat4ToU32(p.colourF);
    return p;
}

PlaceInfo placeInfo(const CoreItem &slot) { return placeInfo(placeKindOf(slot)); }

const char *placeMilestoneName(int progressStep) {
    for (const Milestone &m : kMilestones)
        if (m.step == progressStep) return m.what;
    return nullptr;
}

std::vector<std::string> placeRequirements(const CoreItem &slot, bool patchAdded) {
    std::vector<std::string> out;
    for (const Row &r : behaviourOf(slot).conditions) out.push_back(requirementOf(r));
    if (out.empty() && placeKindOf(slot) == PlaceKind::Fishing && patchAdded) out.push_back(tr("Needs the Fishing Pole (a fishing spot a patch adds asks for it by itself)"));
    return out;
}

const char *placeRequirementLine(PlaceKind kind) {
    switch (kind) {
    case PlaceKind::DigHole: return tr("Opens from story step 30");
    case PlaceKind::SubPort: return tr("Opens from story step 15");
    case PlaceKind::Fishing: return tr("Needs the Fishing Pole");
    default: return tr("No requirement: always open");
    }
}

const std::vector<PlaceKind> &placeableKinds() {
    static const std::vector<PlaceKind> k = {PlaceKind::Exit, PlaceKind::DigHole, PlaceKind::SubPort, PlaceKind::Fishing};
    return k;
}

std::unique_ptr<EditCommand> makePlaceCommand(const StageView &v, PlaceKind kind, int x, int y, int w, int h) {
    if (v.readOnly) return nullptr;
    if (kind == PlaceKind::Exit) return makeDrawExitCommand(v, x, y, w, h);
    const char *prefix = kind == PlaceKind::DigHole ? "dig-hole" : kind == PlaceKind::SubPort ? "port" : kind == PlaceKind::Fishing ? "fishing" : nullptr;
    if (prefix == nullptr) return nullptr;
    const std::string id = uniqueItemId(v, prefix, ItemKind::Slot);
    const std::string label = trf("place %s %s", placeInfo(kind).label, id.c_str());
    std::unique_ptr<EditCommand> slot = makeDrawSlotCommand(v, id, label, x, y, w, h, [kind](CoreItem &it) {
        itemSetRestString(it, "type", placeTypeName(kind));
        switch (kind) {
        case PlaceKind::DigHole: // the original's dig holes: the tunnels' stage 0x2E9 at (176, 248) facing 7, open from story step 30 (special 0x94)
            setStage(it, 745, 176, 248, 7);
            setConditions(it, {row("special", "0x94", 1)});
            break;
        case PlaceKind::SubPort: // the original's ports: the submarine area, stage 0x2E0 at (576, 216) facing 1, open from story step 15 (special 0x93)
            setStage(it, 736, 576, 216, 1);
            setConditions(it, {row("special", "0x93", 1)});
            break;
        default: // a fishing spot: the gauge reads no destination; every gauge slot of the game asks for the Fishing Pole (dw3:item/5)
            itemSetRestNumber(it, "arg", 0);
            setConditions(it, {row("item", "dw3:item/5", 1)});
            break;
        }
    });
    // The game paints a mark where Digmon digs and where Submarimon dives (a window of stage 330's picture, by reference): the matching
    // piece goes under the new slot in the same edit, centred on its rectangle. A stage that takes no pieces (a patch, no floor, no room
    // for another background part) gets the slot alone.
    const char *mark = kind == PlaceKind::DigHole ? "dig-hole-mark" : kind == PlaceKind::SubPort ? "submarimon-port-mark" : nullptr;
    const PieceDef *piece = mark != nullptr && slot != nullptr ? pieceFind(mark) : nullptr;
    if (piece == nullptr) return slot;
    int ox = 0, oy = 0;
    pieceFitOrigin(v, *piece, x + w / 2 - piece->art.w / 2, y + h / 2 - piece->art.h / 2, &ox, &oy);
    std::string why;
    std::unique_ptr<EditCommand> art = makePlacePieceCommand(v, *piece, ox, oy, why);
    if (art == nullptr) return slot;
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(std::move(slot));
    parts.push_back(std::move(art));
    return makeCompoundCommand(std::move(parts), label);
}

void drawPlaceGlyph(ImDrawList *dl, ImVec2 c, PlaceKind kind, ImU32 col, float r) { uiIconChip(dl, c, defOf(kind).icon, col, r); }
