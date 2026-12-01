// The piece library; see pieces.h.
#include "pieces.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

extern "C" {
#include "../core/json.h"
#include "../core/png_write.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}
#include "catalogue.h"
#include "edit_commands.h"
#include "i18n.h"
#include "kick_tree.h"
#include "pieces_found.h"
#include "places.h"
#include "stage_browser.h"

namespace {

// The starter catalogue: numbers only (pieces_builtin.inc).
const char *const kBuiltinJson =
#include "pieces_builtin.inc"
    ;

// The words of the starter pieces, in the Studio's language (the numbers are in pieces_builtin.inc).
struct BuiltinText {
    const char *id, *name, *about;
};
const BuiltinText kBuiltinTexts[] = {
    {"palm-tree", TR_NOOP("Palm tree (kick tree)"), TR_NOOP("A tree the player can kick for a prize. Its picture is the game's own (the kick tree sprite); the prizes are the stage's.")},
    {"launch-tower", TR_NOOP("Launch tower"), TR_NOOP("The rocket tower of stage 330 (frame 0 of its sheet, the object 83). The picture comes from your disc.")},
    {"net-panels", TR_NOOP("Net panels"), TR_NOOP("Four net panels stepped along an edge, as the objects 85 to 88 of stage 330 stand (frames 2 to 5).")},
    {"desert-boulder", TR_NOOP("Desert boulder"), TR_NOOP("A big rock that blocks the way: its picture is frame 0 of the sheet of stage 555, with the closed floor cells under its foot as the original has them.")},
    {"cactus-flowers-a", TR_NOOP("Flowering cactus A"), TR_NOOP("A tall cactus with a yellow and a red flower that blocks the way (frame 1 of stage 555, closed cells at its foot).")},
    {"cactus-flowers-b", TR_NOOP("Flowering cactus B"), TR_NOOP("A short cactus with two flowers that blocks the way (frame 2 of stage 555, closed cells at its foot).")},
    {"cactus-tall-a", TR_NOOP("Tall cactus A"), TR_NOOP("A tall cactus that blocks the way (frame 3 of stage 555, closed cells at its foot).")},
    {"cactus-tall-b", TR_NOOP("Tall cactus B"), TR_NOOP("A second tall cactus that blocks the way (frame 4 of stage 555, closed cells at its foot).")},
    {"leaning-column-a", TR_NOOP("Leaning column A"), TR_NOOP("A broken stone column leaning to the left, with the closed cells of its base (frame 2 of stage 635).")},
    {"leaning-column-b", TR_NOOP("Leaning column B"), TR_NOOP("A tall broken stone column leaning to the right, with the closed cells of its base (frame 3 of stage 635).")},
    {"leaning-column-c", TR_NOOP("Leaning column C"), TR_NOOP("A broken stone column leaning slightly, with the closed cells of its base (frame 4 of stage 635).")},
    {"rocket-slim", TR_NOOP("Slim rocket"), TR_NOOP("A rocket standing on its fins, with the closed cells of its base (frame 0 of stage 640).")},
    {"rocket-tall", TR_NOOP("Tall rocket"), TR_NOOP("A taller rocket standing on its fins, with the closed cells of its base (frame 7 of stage 395).")},
    {"speckled-boulder", TR_NOOP("Speckled boulder"), TR_NOOP("A small speckled rock that blocks the way (frame 5 of stage 395, closed cells at its foot).")},
    {"writing-desk", TR_NOOP("Writing desk"), TR_NOOP("A sloped desk with a paper and a pen, with the closed cells of its base (frame 2 of stage 675).")},
    {"wooden-signpost", TR_NOOP("Wooden signpost"), TR_NOOP("A signpost with two boards on a thin pole; only the pole blocks (frame 1 of stage 330).")},
    {"slim-palm-short", TR_NOOP("Slim palm (short)"), TR_NOOP("A thin palm on a pole; only its foot blocks (frame 6 of stage 505).")},
    {"slim-palm-tall", TR_NOOP("Slim palm (tall)"), TR_NOOP("A taller thin palm on a pole; only its foot blocks (frame 9 of stage 505).")},
    {"dark-tower", TR_NOOP("Dark tower"), TR_NOOP("A very tall dark tower drawn above everything, as a backdrop (frame 0 of stage 810). It has no collision: paint the floor under it yourself.")},
    {"dig-hole-mark", TR_NOOP("Dig hole mark"), TR_NOOP("The ring of reddish earth with a dark hole that the game paints where Digmon digs (a window of the picture of stage 330, from your disc). It has no collision. Placing a dig hole adds it.")},
    {"submarimon-port-mark", TR_NOOP("Submarimon port mark"), TR_NOOP("The stone slab on four posts that the game paints where Submarimon dives (a window of the picture of stage 330, from your disc). It has no collision. Placing a Submarimon port adds it.")},
    {"red-beacon", TR_NOOP("Red beacon"), TR_NOOP("A pulsing red beacon on a round base, drawn flat on the ground (frames 3 to 8 of stage 450). It has no collision.")},
    {"neon-pad-pink", TR_NOOP("Pink neon pad"), TR_NOOP("A pink striped light pad on the floor (frame 0 of stage 540). It has no collision.")},
    {"neon-ring-magenta", TR_NOOP("Magenta neon ring"), TR_NOOP("A magenta hexagon ring with a pink pad (frame 3 of stage 540). It has no collision.")},
    {"neon-ring-yellow", TR_NOOP("Yellow neon ring"), TR_NOOP("A yellow hexagon ring with a yellow-green pad (frame 7 of stage 540). It has no collision.")},
    {"neon-ring-green", TR_NOOP("Green neon ring"), TR_NOOP("A green hexagon ring with a green pad (frame 14 of stage 540). It has no collision.")},
    {"water-sparkle", TR_NOOP("Water sparkle"), TR_NOOP("A small glint that twinkles on water (frames 68 to 70 of stage 330). It has no collision.")},
    {"water-sparkle-wide", TR_NOOP("Water sparkle (wide)"), TR_NOOP("A wider glint that twinkles on water (frames 50 to 52 of stage 330). It has no collision.")},
    {"cyan-panel-light", TR_NOOP("Cyan panel light"), TR_NOOP("A small cyan panel that glows in turn (frames 50 to 57 of stage 220). It has no collision.")},
    {"green-mat-platform", TR_NOOP("Green mat platform"), TR_NOOP("A low stone platform with a green mat on it (frame 0 of stage 280, closed cells at its foot, as the original has them).")},
    {"emblem-pedestal", TR_NOOP("Emblem pedestal"), TR_NOOP("A big ring emblem on a stepped pedestal (frame 5 of stage 300, closed cells at its foot, as the original has them).")},
    {"pipe-tank", TR_NOOP("Tank with pipes"), TR_NOOP("A red tank wrapped in white pipes (frame 2 of stage 395, closed cells at its foot, as the original has them).")},
    {"red-table-a", TR_NOOP("Red table A"), TR_NOOP("A red table with a few dishes on it (frame 0 of stage 470, closed cells at its foot, as the original has them).")},
    {"red-table-b", TR_NOOP("Red table B"), TR_NOOP("A second red table with dishes (frame 1 of stage 470, closed cells at its foot, as the original has them).")},
    {"carved-idol", TR_NOOP("Carved stone idol"), TR_NOOP("A big carved idol with red marks (frame 0 of stage 570, closed cells at its foot, as the original has them).")},
    {"gear-machine", TR_NOOP("Gear machine"), TR_NOOP("A round gear machine on a striped hazard platform (frame 0 of stage 575, closed cells at its foot, as the original has them).")},
    {"marked-panel-a", TR_NOOP("Marked stone panel A"), TR_NOOP("A stone panel with a red mark (frame 0 of stage 630, closed cells at its foot, as the original has them).")},
    {"marked-panel-b", TR_NOOP("Marked stone panel B"), TR_NOOP("A stone panel crossed by a red mark (frame 1 of stage 630, closed cells at its foot, as the original has them).")},
    {"cactus-stacked", TR_NOOP("Stacked cactus"), TR_NOOP("A round cactus with flowers, stacked in three (frame 0 of stage 635, closed cells at its foot, as the original has them).")},
    {"cactus-slim", TR_NOOP("Slim cactus"), TR_NOOP("A tall thin cactus (frame 1 of stage 635, closed cells at its foot, as the original has them).")},
    {"ring-sculpture", TR_NOOP("Ring sculpture"), TR_NOOP("A ring sculpture on a brick pyramid (frame 2 of stage 660, closed cells at its foot, as the original has them).")},
    {"inset-table", TR_NOOP("Table with a blue inset"), TR_NOOP("A wooden table with a blue inset (frame 1 of stage 675, closed cells at its foot, as the original has them).")},
    {"washbasin", TR_NOOP("Washbasin"), TR_NOOP("A small counter with a basin (frame 2 of stage 676, closed cells at its foot, as the original has them).")},
    {"display-table", TR_NOOP("Display table"), TR_NOOP("A low table with a green box and a stone (frame 1 of stage 700, closed cells at its foot, as the original has them).")},
    {"leafy-pole", TR_NOOP("Leafy pole"), TR_NOOP("A thin pole with a tuft of leaves (frame 5 of stage 505, closed cells at its foot, as the original has them).")},
    {"crate-green-gem", TR_NOOP("Crate with a green gem"), TR_NOOP("A wooden crate with a green gem on top (frame 8 of stage 210). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"mushroom-stand", TR_NOOP("Mushroom stand"), TR_NOOP("A stand of colourful mushrooms on legs (frame 9 of stage 210). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"potion-shelf", TR_NOOP("Potion shelf"), TR_NOOP("A small shelf of coloured bottles (frame 8 of stage 255). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"long-table", TR_NOOP("Long table"), TR_NOOP("A long brown table with small blue items (frame 1 of stage 270). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"gadget-tray", TR_NOOP("Gadget tray"), TR_NOOP("A tray of small gadgets (frame 4 of stage 270). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"hook-stand", TR_NOOP("Hook stand"), TR_NOOP("A curved black hook on a small yellow base (frame 0 of stage 285). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"globe-trophy", TR_NOOP("Globe trophy"), TR_NOOP("A golden globe on a dark stand (frame 3 of stage 290). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"rune-cube", TR_NOOP("Rune cube"), TR_NOOP("A big dark green cube with round runes (frame 4 of stage 290). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"emblem-pedestal-small", TR_NOOP("Small emblem pedestal"), TR_NOOP("A ring emblem on a small yellow and black pedestal (frame 4 of stage 305). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"pad-boxes", TR_NOOP("Pad boxes"), TR_NOOP("Two black boxes with round red and white pads (frame 2 of stage 315). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"crossed-signpost", TR_NOOP("Crossed signpost"), TR_NOOP("A wooden post with two crossed boards (frame 3 of stage 355). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"machine-table", TR_NOOP("Machine on a table"), TR_NOOP("A white machine on a wooden table (frame 0 of stage 425). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"barrel", TR_NOOP("Barrel"), TR_NOOP("A small wooden barrel (frame 1 of stage 430). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"control-box", TR_NOOP("Control box"), TR_NOOP("A small control box with buttons and a screen (frame 3 of stage 430). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"arrow-signpost", TR_NOOP("Arrow signpost"), TR_NOOP("A yellow arrow sign on a wooden post (frame 0 of stage 485). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"pod-plant", TR_NOOP("Pod plant"), TR_NOOP("A big orange pod covered with green growths (frame 3 of stage 490). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"orange-vase", TR_NOOP("Orange vase"), TR_NOOP("A tall orange vase (frame 18 of stage 490). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"parasol-desk", TR_NOOP("Parasol desk"), TR_NOOP("A small desk under an orange parasol (frame 2 of stage 505). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"black-pole", TR_NOOP("Black pole"), TR_NOOP("A tall black pole (frame 4 of stage 520). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"stone-lantern", TR_NOOP("Stone lantern"), TR_NOOP("A stone figure with a red lamp (frame 3 of stage 520). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"cyan-lamp", TR_NOOP("Cyan lamp"), TR_NOOP("A small lamp with a cyan glow on the ground (frame 0 of stage 525). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"brown-rock", TR_NOOP("Brown rock"), TR_NOOP("A big pointed brown rock (frame 2 of stage 565). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"clay-figure", TR_NOOP("Clay figure"), TR_NOOP("A tall carved clay figure (frame 1 of stage 660). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"brass-machine", TR_NOOP("Brass machine"), TR_NOOP("A brass machine with an open top and round ends (frame 2 of stage 710). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"stone-chimney", TR_NOOP("Stone chimney"), TR_NOOP("A stone chimney on a stepped base (frame 0 of stage 720). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"spiked-drill", TR_NOOP("Spiked drill"), TR_NOOP("A spiked drill pod lying on its side (frame 0 of stage 725). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"big-camera", TR_NOOP("Big camera"), TR_NOOP("A big grey camera-like block (frame 0 of stage 730). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"crystal-pillar", TR_NOOP("Crystal pillar"), TR_NOOP("A tall green crystal pillar (frame 60 of stage 715). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"wood-table-a", TR_NOOP("Wooden table A"), TR_NOOP("A low plain wooden table (frame 0 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"wood-table-b", TR_NOOP("Wooden table B"), TR_NOOP("A low wooden table with a dry branch and a stone (frame 1 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"wood-table-c", TR_NOOP("Wooden table C"), TR_NOOP("A low wooden table with a lantern (frame 4 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"wood-table-d", TR_NOOP("Wooden table D"), TR_NOOP("A low wooden table with red fruit (frame 6 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"totem-post", TR_NOOP("Totem post"), TR_NOOP("A thick wooden post wrapped in a pale band (frame 13 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"rail-fence", TR_NOOP("Rail fence"), TR_NOOP("A short wooden fence with a rail (frame 15 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"arm-post", TR_NOOP("Post with an arm"), TR_NOOP("A wooden post with a short arm (frame 16 of stage 360). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"stone-pillar", TR_NOOP("Stone pillar"), TR_NOOP("A tall carved stone pillar (frame 5 of stage 555). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"date-palm", TR_NOOP("Date palm"), TR_NOOP("A palm with hanging red dates; only its trunk blocks (frame 0 of stage 385). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"gravestone", TR_NOOP("Gravestone"), TR_NOOP("A dark gravestone with a round top (frame 10 of stage 480). Its foot block is approximate: the original's foot is fused with a bigger closed zone, so edit it if it does not fit.")},
    {"palm-backdrop", TR_NOOP("Palm backdrop"), TR_NOOP("A tall palm drawn behind everything (depth 2) (frame 13 of stage 340). It has no collision.")},
    {"palm-backdrop-b", TR_NOOP("Palm backdrop B"), TR_NOOP("A palm with a yellow lamp drawn behind everything (depth 2) (frame 4 of stage 385). It has no collision.")},
    {"bush-backdrop", TR_NOOP("Bush backdrop"), TR_NOOP("A thick green bush drawn behind everything (depth 2) (frame 9 of stage 450). It has no collision.")},
    {"dead-tree-backdrop", TR_NOOP("Dead tree backdrop"), TR_NOOP("A bare tree with a red fruit drawn behind everything (depth 2) (frame 45 of stage 480). It has no collision.")},
    {"lamp-pole-backdrop", TR_NOOP("Magenta lamp pole backdrop"), TR_NOOP("A tall magenta lamp pole drawn behind everything (depth 2) (frame 15 of stage 661). It has no collision.")},
    {"striped-shop-sign", TR_NOOP("Striped shop sign"), TR_NOOP("A lettered shop sign with orange stripes (the lettering is the game's art; nothing of it is in this file) (frame 0 of stage 445). It has no collision.")},
    {"lettered-banner", TR_NOOP("Yellow lettered banner"), TR_NOOP("A flat yellow lettered banner (the lettering is the game's art; nothing of it is in this file) (frame 71 of stage 385). It has no collision.")},
    {"water-wheel", TR_NOOP("Water wheel"), TR_NOOP("A turning wheel with a metal hub (frames 6 to 8 of stage 200). It has no collision.")},
    {"turning-fan", TR_NOOP("Turning fan"), TR_NOOP("A fan that spins (dark green blades) (frames 5 to 10 of stage 615). It has no collision.")},
    {"halo-pale", TR_NOOP("Pale halo"), TR_NOOP("A soft round halo that pulses; the original draws it blended at a quarter of its light (frames 71 to 74 of stage 450). It has no collision.")},
    {"halo-pale-b", TR_NOOP("Pale halo B"), TR_NOOP("A second soft halo that pulses, blended like the first (frames 6 to 9 of stage 480). It has no collision.")},
    {"shimmer-a", TR_NOOP("Blue shimmer A"), TR_NOOP("A thin blue streak that glints (3 frames, blended) (frames 35 to 37 of stage 320). It has no collision.")},
    {"shimmer-b", TR_NOOP("Blue shimmer B"), TR_NOOP("A pale splash that glints (4 frames, blended) (frames 38 to 41 of stage 320). It has no collision.")},
    {"shimmer-c", TR_NOOP("Blue shimmer C"), TR_NOOP("Two parallel streaks that glint (4 frames, blended) (frames 42 to 45 of stage 320). It has no collision.")},
    {"shimmer-d", TR_NOOP("Blue shimmer D"), TR_NOOP("Fine parallel streaks that glint (4 frames, blended) (frames 46 to 49 of stage 320). It has no collision.")},
};

int numberOf(const ExtJson *j, int def) { return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : def; }

bool rectOf(const ExtJson *j, PRect &r) {
    if (j == nullptr || j->t != 4 || j->n != 4) return false;
    for (int i = 0; i < 4; i++)
        if (j->v[i].t != 0) return false;
    r.x = static_cast<int>(j->v[0].num);
    r.y = static_cast<int>(j->v[1].num);
    r.w = static_cast<int>(j->v[2].num);
    r.h = static_cast<int>(j->v[3].num);
    return true;
}

std::string quoted(const std::string &s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", c);
            out += b;
        } else {
            out += static_cast<char>(c);
        }
    }
    return out + "\"";
}

std::string rectText(const PRect &r) {
    return "[" + std::to_string(r.x) + "," + std::to_string(r.y) + "," + std::to_string(r.w) + "," + std::to_string(r.h) + "]";
}

bool isCategory(const std::string &c) {
    static const char *const names[] = {"drops", "ladders", "stairs", "bridges", "buildings", "props", "decals"};
    for (const char *n : names)
        if (c == n) return true;
    return false;
}

bool readPiece(const ExtJson &o, PieceDef &p, std::string &err) {
    const ExtJson *id = extJsonGet(&o, "id"), *cat = extJsonGet(&o, "category");
    if (id == nullptr || id->t != 1 || id->str == nullptr || !extValidKey(id->str)) {
        err = "a piece needs an \"id\" of 1 to 48 characters (a-z, 0-9, - and _)";
        return false;
    }
    p.id = id->str;
    const std::string where = "piece " + p.id + ": ";
    if (cat == nullptr || cat->t != 1 || !isCategory(cat->str)) {
        err = where + "\"category\" must be drops, ladders, stairs, bridges, buildings, props or decals";
        return false;
    }
    p.category = cat->str;
    const ExtJson *name = extJsonGet(&o, "name"), *about = extJsonGet(&o, "about");
    if (name != nullptr && name->t == 1 && name->str != nullptr) p.name = name->str;
    if (about != nullptr && about->t == 1 && about->str != nullptr) p.about = about->str;
    if (const ExtJson *art = extJsonGet(&o, "art")) {
        const ExtJson *st = extJsonGet(art, "stage");
        if (!rectOf(extJsonGet(art, "rect"), p.art) || st == nullptr || st->t != 0 || p.art.w < 1 || p.art.h < 1 || p.art.x < 0 || p.art.y < 0 || numberOf(st, 0) < 1 || numberOf(st, 0) > 65535) {
            err = where + "\"art\" must be {\"stage\": N, \"rect\": [x, y, w, h]} (whole pixels, w and h from 1)";
            return false;
        }
        p.hasArt = true;
        p.artStage = numberOf(st, 0);
        if (const ExtJson *mk = extJsonGet(art, "mask")) {
            const ExtJson *add = mk->t == 2 ? extJsonGet(mk, "add") : nullptr, *sub = mk->t == 2 ? extJsonGet(mk, "subtract") : nullptr, *rows = mk->t == 2 ? extJsonGet(mk, "rows") : nullptr;
            if ((add == nullptr && rows == nullptr) || (add != nullptr && (add->t != 4 || add->n < 1)) || (sub != nullptr && sub->t != 4) || (rows != nullptr && (rows->t != 4 || rows->n < 1))) {
                err = where + "\"mask\" must be {\"add\": [polygon, ...], \"subtract\": [polygon, ...], \"rows\": [[y, x0, x1], ...]} (add or rows; subtract is optional)";
                return false;
            }
            for (int i = 0; rows != nullptr && i < rows->n; i++) {
                const ExtJson &r = rows->v[i];
                if (r.t != 4 || r.n != 3 || r.v[0].t != 0 || r.v[1].t != 0 || r.v[2].t != 0 || r.v[2].num <= r.v[1].num || r.v[0].num < 0 || r.v[1].num < 0) {
                    err = where + "a mask row is [y, x0, x1] with x1 greater than x0";
                    return false;
                }
                p.maskRows.push_back({static_cast<int>(r.v[0].num), static_cast<int>(r.v[1].num), static_cast<int>(r.v[2].num)});
            }
            for (const ExtJson *l : {add, sub}) {
                for (int i = 0; l != nullptr && i < l->n; i++) {
                    std::vector<std::pair<int, int>> poly;
                    if (l->v[i].t != 4 || l->v[i].n < 3) {
                        err = where + "a mask polygon needs at least 3 points [x, y]";
                        return false;
                    }
                    for (int k = 0; k < l->v[i].n; k++) {
                        const ExtJson &pt = l->v[i].v[k];
                        if (pt.t != 4 || pt.n != 2 || pt.v[0].t != 0 || pt.v[1].t != 0) {
                            err = where + "a point of a mask polygon is [x, y]";
                            return false;
                        }
                        poly.push_back({static_cast<int>(pt.v[0].num), static_cast<int>(pt.v[1].num)});
                    }
                    (l == add ? p.maskAdd : p.maskSub).push_back(std::move(poly));
                }
            }
        }
    }
    if (const ExtJson *fl = extJsonGet(&o, "floor")) {
        if (fl->t != 4) {
            err = where + "\"floor\" must be a list";
            return false;
        }
        for (int i = 0; i < fl->n; i++) {
            const ExtJson &e = fl->v[i];
            PieceStamp st;
            const ExtJson *val = extJsonGet(&e, "value"), *poly = extJsonGet(&e, "poly");
            st.value = numberOf(val, -1);
            if (val == nullptr || st.value < 0 || st.value > 255) {
                err = where + "a floor stamp needs a \"value\" from 0 to 255";
                return false;
            }
            if (poly != nullptr) {
                if (poly->t != 4 || poly->n < 3) {
                    err = where + "a \"poly\" stamp needs at least 3 points [x, y]";
                    return false;
                }
                st.isPoly = true;
                for (int k = 0; k < poly->n; k++) {
                    const ExtJson &pt = poly->v[k];
                    if (pt.t != 4 || pt.n != 2 || pt.v[0].t != 0 || pt.v[1].t != 0) {
                        err = where + "a point of a \"poly\" stamp is [x, y]";
                        return false;
                    }
                    st.poly.push_back({static_cast<int>(pt.v[0].num), static_cast<int>(pt.v[1].num)});
                }
            } else if (!rectOf(extJsonGet(&e, "rect"), st.r) || st.r.w < 1 || st.r.h < 1) {
                err = where + "a floor stamp needs a \"rect\" [x, y, w, h] or a \"poly\"";
                return false;
            }
            p.floor.push_back(st);
        }
    }
    if (const ExtJson *sl = extJsonGet(&o, "slots")) {
        if (sl->t != 4) {
            err = where + "\"slots\" must be a list";
            return false;
        }
        for (int i = 0; i < sl->n; i++) {
            const ExtJson &e = sl->v[i];
            PieceSlot s;
            const ExtJson *nm = extJsonGet(&e, "name"), *ty = extJsonGet(&e, "type"), *ar = extJsonGet(&e, "arg"), *fc = extJsonGet(&e, "facing");
            if (nm == nullptr || nm->t != 1 || ty == nullptr || ty->t != 1 || !rectOf(extJsonGet(&e, "rect"), s.rect) || s.rect.w < 1 || s.rect.h < 1) {
                err = where + "a slot needs \"name\", \"type\" and \"rect\" [x, y, w, h]";
                return false;
            }
            s.name = nm->str;
            s.type = ty->str;
            if (s.type != "drop" && s.type != "climb-up" && s.type != "climb-down" && s.type != "exit") {
                err = where + "a slot's \"type\" is drop, climb-up, climb-down or exit";
                return false;
            }
            if (ar != nullptr) {
                s.hasArg = true;
                s.arg = numberOf(ar, 0);
            }
            s.facing = numberOf(fc, -1);
            if (const ExtJson *to = extJsonGet(&e, "to")) {
                if (to->t != 4 || to->n != 3 || to->v[0].t != 0 || to->v[1].t != 0 || to->v[2].t != 0) {
                    err = where + "a slot's \"to\" is [x, y, dir]";
                    return false;
                }
                s.hasDest = true;
                s.destX = static_cast<int>(to->v[0].num);
                s.destY = static_cast<int>(to->v[1].num);
                s.destDir = static_cast<int>(to->v[2].num);
            }
            if (const ExtJson *ex = extJsonGet(&e, "extra")) {
                if (ex->t != 2) {
                    err = where + "a slot's \"extra\" is an object of numbers";
                    return false;
                }
                for (int k = 0; k < ex->n; k++)
                    if (ex->v[k].t == 0) s.extra.push_back({ex->keys[k], static_cast<int>(ex->v[k].num)});
            }
            p.slots.push_back(s);
        }
    }
    if (const ExtJson *ob = extJsonGet(&o, "objects")) {
        if (ob->t != 4) {
            err = where + "\"objects\" must be a list";
            return false;
        }
        for (int i = 0; i < ob->n; i++) {
            const ExtJson &e = ob->v[i];
            const ExtJson *at = extJsonGet(&e, "at");
            PieceObject po;
            po.sheet = numberOf(extJsonGet(&e, "sheet"), 0);
            po.frame = numberOf(extJsonGet(&e, "frame"), -1);
            po.depth = numberOf(extJsonGet(&e, "depth"), 4);
            po.margin = numberOf(extJsonGet(&e, "margin"), 100);
            if (po.sheet < 1 || po.frame < 0 || at == nullptr || at->t != 4 || at->n != 2) {
                err = where + "an object needs \"sheet\", \"frame\" and \"at\" [dx, dy]";
                return false;
            }
            po.dx = numberOf(&at->v[0], 0);
            po.dy = numberOf(&at->v[1], 0);
            po.hasSortY = extJsonGet(&e, "sortY") != nullptr;
            po.sortY = numberOf(extJsonGet(&e, "sortY"), 0);
            po.anim = numberOf(extJsonGet(&e, "anim"), 0);
            if (const ExtJson *cy = extJsonGet(&e, "cycle")) {
                if (cy->t != 4 || cy->n != 3 || cy->v[0].t != 0 || cy->v[1].t != 0 || cy->v[2].t != 0) {
                    err = where + "an object's \"cycle\" is [first, last, delay]";
                    return false;
                }
                po.hasCycle = true;
                po.cycleFirst = static_cast<int>(cy->v[0].num);
                po.cycleLast = static_cast<int>(cy->v[1].num);
                po.cycleDelay = static_cast<int>(cy->v[2].num);
            }
            p.objects.push_back(po);
        }
    }
    if (const ExtJson *ff = extJsonGet(&o, "floorFromArt")) {
        if (ff->t != 3 || !p.hasArt) {
            err = where + "\"floorFromArt\" is true or false and needs the piece to have an \"art\"";
            return false;
        }
        p.floorFromArt = ff->num != 0;
    }
    if (const ExtJson *hs = extJsonGet(&o, "hiddenSpots")) {
        if (hs->t != 4) {
            err = where + "\"hiddenSpots\" must be a list of [dx, dy]";
            return false;
        }
        for (int i = 0; i < hs->n; i++) {
            if (hs->v[i].t != 4 || hs->v[i].n != 2) {
                err = where + "a hidden spot is [dx, dy]";
                return false;
            }
            p.hiddenSpots.push_back({numberOf(&hs->v[i].v[0], 0), numberOf(&hs->v[i].v[1], 0)});
        }
    }
    if (const ExtJson *ac = extJsonGet(&o, "actors")) {
        if (ac->t != 4) {
            err = where + "\"actors\" must be a list";
            return false;
        }
        for (int i = 0; i < ac->n; i++) {
            const ExtJson &e = ac->v[i];
            const ExtJson *at = extJsonGet(&e, "at"), *rest = extJsonGet(&e, "rest");
            if (at == nullptr || at->t != 4 || at->n != 2 || rest == nullptr || rest->t != 2) {
                err = where + "an actor needs \"at\" [dx, dy] and \"rest\" (an object)";
                return false;
            }
            PieceActor a;
            a.dx = numberOf(&at->v[0], 0);
            a.dy = numberOf(&at->v[1], 0);
            if (const ExtJson *d = extJsonGet(&e, "dir")) {
                a.hasDir = true;
                a.dir = numberOf(d, 0);
            }
            char *text = nullptr;
            size_t len = 0;
            if (extJsonWrite(rest, &text, &len) != 0) {
                err = where + "an actor's \"rest\" cannot be read";
                return false;
            }
            a.rest.assign(text, len);
            std::free(text);
            p.actors.push_back(std::move(a));
        }
    }
    if (const ExtJson *st = extJsonGet(&o, "stretch")) {
        const ExtJson *step = st->t == 2 ? extJsonGet(st, "step") : nullptr, *from = st->t == 2 ? extJsonGet(st, "from") : nullptr;
        if (!pieceStretchAllowed(p.category) || !p.hasArt) {
            err = where + "only a piece of stairs, ladders, bridges or drops with a picture can have a \"stretch\"";
            return false;
        }
        if (step == nullptr || step->t != 4 || step->n != 2 || step->v[0].t != 0 || step->v[1].t != 0 || from == nullptr || from->t != 4 || from->n != 2 || from->v[0].t != 0 || from->v[1].t != 0) {
            err = where + "\"stretch\" must be {\"step\": [sx, sy], \"from\": [x, y]} (whole pixels, in the art)";
            return false;
        }
        p.stretch.on = true;
        p.stretch.sx = static_cast<int>(step->v[0].num);
        p.stretch.sy = static_cast<int>(step->v[1].num);
        p.stretch.fx = static_cast<int>(from->v[0].num);
        p.stretch.fy = static_cast<int>(from->v[1].num);
        if (p.stretch.sx == 0 && p.stretch.sy == 0) {
            err = where + "the \"step\" of a stretch cannot be [0, 0]";
            return false;
        }
        if (std::abs(p.stretch.sx) > p.art.w || std::abs(p.stretch.sy) > p.art.h) {
            err = where + "the \"step\" of a stretch is bigger than the picture";
            return false;
        }
    }
    return true;
}

std::vector<PieceDef> gCatalogue;
bool gLoaded = false;

void loadCatalogue() {
    gCatalogue.clear();
    std::string err;
    std::vector<PieceDef> builtin;
    if (!piecesParse(kBuiltinJson, builtin, err)) std::fprintf(stderr, "studio: the starter pieces are wrong: %s\n", err.c_str());
    for (PieceDef &p : builtin) {
        p.builtin = true;
        for (const BuiltinText &t : kBuiltinTexts)
            if (p.id == t.id) {
                p.name = t.name; // the English text; pieceName() translates it
                p.about = t.about;
            }
        gCatalogue.push_back(p);
    }
    const std::string file = pieceUserFile();
    std::ifstream f(file, std::ios::binary);
    if (f) {
        std::stringstream ss;
        ss << f.rdbuf();
        std::vector<PieceDef> mine;
        if (piecesParse(ss.str(), mine, err)) {
            for (PieceDef &p : mine) {
                p.builtin = false;
                gCatalogue.push_back(p);
            }
        } else {
            std::fprintf(stderr, "studio: your pieces (%s) are not read: %s\n", file.c_str(), err.c_str());
        }
    }
    gLoaded = true;
}

} // namespace

const char *pieceGroup(const PieceDef &p) {
    if (p.category == "drops" || p.category == "ladders" || p.category == "stairs" || p.category == "bridges") return "movement";
    return p.category == "buildings" ? "buildings" : "props";
}

PRect pieceBounds(const PieceDef &p) {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool any = false;
    auto grow = [&](int ax, int ay, int bx, int by) {
        if (!any) {
            x0 = ax;
            y0 = ay;
            x1 = bx;
            y1 = by;
            any = true;
        } else {
            x0 = std::min(x0, ax);
            y0 = std::min(y0, ay);
            x1 = std::max(x1, bx);
            y1 = std::max(y1, by);
        }
    };
    if (p.hasArt && p.artParts.empty()) grow(0, 0, p.art.w, p.art.h);
    for (const ArtPart &a : p.artParts) grow(a.dx, a.dy, a.dx + a.from.w * std::max(a.rx, 1), a.dy + a.from.h * std::max(a.ry, 1));
    for (const std::vector<PieceStamp> *stamps : {&p.floor, &p.floor1})
        for (const PieceStamp &s : *stamps) {
            for (const auto &run : s.runs) grow(run[1], run[0], run[2], run[0] + 1);
            if (!s.isPoly && !s.isRuns) grow(s.r.x, s.r.y, s.r.x + s.r.w, s.r.y + s.r.h);
            for (const auto &pt : s.poly) grow(pt.first, pt.second, pt.first + 1, pt.second + 1);
        }
    for (const PieceSlot &s : p.slots) grow(s.rect.x, s.rect.y, s.rect.x + s.rect.w, s.rect.y + s.rect.h);
    for (const PieceObject &o : p.objects) grow(o.dx, o.dy, o.dx + 1, o.dy + 1);
    for (const auto &h : p.hiddenSpots) grow(h.first, h.second, h.first + 1, h.second + 1);
    for (const PieceActor &a : p.actors) grow(a.dx, a.dy, a.dx + 1, a.dy + 1);
    PRect r;
    r.x = x0;
    r.y = y0;
    r.w = x1 - x0;
    r.h = y1 - y0;
    return r;
}

bool piecesParse(const std::string &text, std::vector<PieceDef> &out, std::string &err) {
    ExtJson root = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) {
        err = "not JSON";
        return false;
    }
    const ExtJson *fmt = extJsonGet(&root, "format"), *list = extJsonGet(&root, "pieces");
    bool ok = true;
    if (fmt == nullptr || fmt->t != 1 || std::strcmp(fmt->str, "pieces-v1") != 0 || list == nullptr || list->t != 4) {
        err = "\"format\" must be \"pieces-v1\" and \"pieces\" a list";
        ok = false;
    }
    for (int i = 0; ok && i < list->n; i++) {
        PieceDef p;
        if (!readPiece(list->v[i], p, err)) {
            ok = false;
            break;
        }
        out.push_back(std::move(p));
    }
    extJsonFree(&root);
    return ok;
}

std::string piecesToJson(const std::vector<PieceDef> &list) {
    std::string s = "{\n \"format\": \"pieces-v1\",\n \"pieces\": [\n";
    for (size_t i = 0; i < list.size(); i++) {
        const PieceDef &p = list[i];
        s += "  {\"id\": " + quoted(p.id) + ", \"name\": " + quoted(p.name) + ", \"about\": " + quoted(p.about) + ", \"category\": " + quoted(p.category);
        if (p.hasArt) {
            s += ", \"art\": {\"stage\": " + std::to_string(p.artStage) + ", \"rect\": " + rectText(p.art);
            if (p.hasMask()) {
                auto polys = [](const std::vector<std::vector<std::pair<int, int>>> &l) {
                    std::string t = "[";
                    for (size_t a = 0; a < l.size(); a++) {
                        t += a ? ",[" : "[";
                        for (size_t q = 0; q < l[a].size(); q++) t += (q ? "," : "") + std::string("[") + std::to_string(l[a][q].first) + "," + std::to_string(l[a][q].second) + "]";
                        t += "]";
                    }
                    return t + "]";
                };
                s += ", \"mask\": {";
                bool first = true;
                if (!p.maskAdd.empty()) {
                    s += "\"add\": " + polys(p.maskAdd);
                    first = false;
                }
                if (!p.maskSub.empty()) {
                    s += std::string(first ? "" : ", ") + "\"subtract\": " + polys(p.maskSub);
                    first = false;
                }
                if (!p.maskRows.empty()) {
                    s += std::string(first ? "" : ", ") + "\"rows\": [";
                    for (size_t q = 0; q < p.maskRows.size(); q++) s += (q ? "," : "") + std::string("[") + std::to_string(p.maskRows[q].y) + "," + std::to_string(p.maskRows[q].x0) + "," + std::to_string(p.maskRows[q].x1) + "]";
                    s += "]";
                }
                s += "}";
            }
            s += "}";
        }
        if (!p.floor.empty()) {
            s += ",\n   \"floor\": [";
            for (size_t k = 0; k < p.floor.size(); k++) {
                const PieceStamp &st = p.floor[k];
                s += k ? ", " : "";
                if (st.isPoly) {
                    s += "{\"poly\": [";
                    for (size_t q = 0; q < st.poly.size(); q++) s += (q ? "," : "") + std::string("[") + std::to_string(st.poly[q].first) + "," + std::to_string(st.poly[q].second) + "]";
                    s += "], ";
                } else {
                    s += "{\"rect\": " + rectText(st.r) + ", ";
                }
                s += "\"value\": " + std::to_string(st.value) + "}";
            }
            s += "]";
        }
        if (p.floorFromArt) s += ",\n   \"floorFromArt\": true";
        if (!p.slots.empty()) {
            s += ",\n   \"slots\": [";
            for (size_t k = 0; k < p.slots.size(); k++) {
                const PieceSlot &sl = p.slots[k];
                s += (k ? ", " : "") + std::string("{\"name\": ") + quoted(sl.name) + ", \"type\": " + quoted(sl.type);
                if (sl.hasArg) s += ", \"arg\": " + std::to_string(sl.arg);
                s += ", \"rect\": " + rectText(sl.rect);
                if (sl.facing >= 0) s += ", \"facing\": " + std::to_string(sl.facing);
                if (sl.hasDest) s += ", \"to\": [" + std::to_string(sl.destX) + "," + std::to_string(sl.destY) + "," + std::to_string(sl.destDir) + "]";
                if (!sl.extra.empty()) {
                    s += ", \"extra\": {";
                    for (size_t q = 0; q < sl.extra.size(); q++) s += (q ? ", " : "") + quoted(sl.extra[q].first) + ": " + std::to_string(sl.extra[q].second);
                    s += "}";
                }
                s += "}";
            }
            s += "]";
        }
        if (!p.objects.empty()) {
            s += ",\n   \"objects\": [";
            for (size_t k = 0; k < p.objects.size(); k++) {
                const PieceObject &o = p.objects[k];
                s += (k ? ", " : "") + std::string("{\"sheet\": ") + std::to_string(o.sheet) + ", \"frame\": " + std::to_string(o.frame) + ", \"at\": [" + std::to_string(o.dx) + "," + std::to_string(o.dy) +
                     "], \"depth\": " + std::to_string(o.depth) + ", \"margin\": " + std::to_string(o.margin) +
                     (o.hasSortY ? ", \"sortY\": " + std::to_string(o.sortY) : "") + (o.anim != 0 ? ", \"anim\": " + std::to_string(o.anim) : "") +
                     (o.hasCycle ? ", \"cycle\": [" + std::to_string(o.cycleFirst) + "," + std::to_string(o.cycleLast) + "," + std::to_string(o.cycleDelay) + "]" : "") + "}";
            }
            s += "]";
        }
        if (!p.hiddenSpots.empty()) {
            s += ",\n   \"hiddenSpots\": [";
            for (size_t k = 0; k < p.hiddenSpots.size(); k++) s += (k ? "," : "") + std::string("[") + std::to_string(p.hiddenSpots[k].first) + "," + std::to_string(p.hiddenSpots[k].second) + "]";
            s += "]";
        }
        if (!p.actors.empty()) {
            s += ",\n   \"actors\": [";
            for (size_t k = 0; k < p.actors.size(); k++) {
                const PieceActor &a = p.actors[k];
                s += (k ? ",\n    " : "") + std::string("{\"at\": [") + std::to_string(a.dx) + "," + std::to_string(a.dy) + "]" + (a.hasDir ? ", \"dir\": " + std::to_string(a.dir) : "") + ", \"rest\": " + a.rest + "}";
            }
            s += "]";
        }
        if (p.stretch.on)
            s += ",\n   \"stretch\": {\"step\": [" + std::to_string(p.stretch.sx) + "," + std::to_string(p.stretch.sy) + "], \"from\": [" + std::to_string(p.stretch.fx) + "," + std::to_string(p.stretch.fy) + "]}";
        s += i + 1 < list.size() ? "},\n" : "}\n";
    }
    return s + " ]\n}\n";
}

std::string pieceUserFile() {
    const char *base = portPathsBase();
    return base != nullptr && base[0] != '\0' ? std::string(base) + "/studio-pieces.json" : std::string();
}

const std::vector<PieceDef> &pieceCatalogue() {
    if (!gLoaded) loadCatalogue();
    return gCatalogue;
}

void pieceCatalogueReload() { gLoaded = false; }

const PieceDef *pieceFind(const std::string &id) {
    for (const PieceDef &p : pieceCatalogue())
        if (p.id == id) return &p;
    return piecesFoundFind(id); // a "Found in the game" candidate (W10b), once the scan ran
}

std::string pieceName(const PieceDef &p) {
    const std::string &n = p.name.empty() ? p.id : p.name;
    return p.builtin ? tr(n.c_str()) : n;
}

std::string pieceAbout(const PieceDef &p) { return p.builtin ? tr(p.about.c_str()) : p.about; }

std::string pieceNameForObject(int sheet, int frame) {
    if (frame < 0) return "";
    for (const PieceDef &p : pieceCatalogue())
        for (const PieceObject &o : p.objects)
            if (o.sheet == sheet && o.frame == frame) return pieceName(p);
    return "";
}

std::string pieceMakeId(const std::string &name) {
    std::string id;
    for (unsigned char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) id += static_cast<char>(c);
        else if (c >= 'A' && c <= 'Z') id += static_cast<char>(c - 'A' + 'a');
        else if (!id.empty() && id.back() != '-') id += '-';
    }
    while (!id.empty() && id.back() == '-') id.pop_back();
    if (id.empty()) id = "piece";
    if (id.size() > 36) id.resize(36);
    std::string out = id;
    for (int n = 2; pieceFind(out) != nullptr; n++) out = id + "-" + std::to_string(n);
    return out;
}

bool pieceSaveUser(const PieceDef &p, std::string &why) {
    const std::string file = pieceUserFile();
    if (file.empty()) {
        why = tr("The user folder is not known, so the piece cannot be saved.");
        return false;
    }
    if (p.stretch.on && (!pieceStretchAllowed(p.category) || !p.hasArt)) {
        why = tr("Only stairs, ladders, bridges and drops with a picture can be stretched: a prop, a building or a decal never.");
        return false;
    }
    if (p.stretch.on && ((p.stretch.sx == 0 && p.stretch.sy == 0) || std::abs(p.stretch.sx) > p.art.w || std::abs(p.stretch.sy) > p.art.h)) {
        why = tr("The middle segment of the stretch is empty or longer than the piece.");
        return false;
    }
    std::vector<PieceDef> mine;
    {
        std::ifstream f(file, std::ios::binary);
        if (f) {
            std::stringstream ss;
            ss << f.rdbuf();
            std::string err;
            if (!piecesParse(ss.str(), mine, err)) {
                why = trf("Your pieces file is not valid (%s): %s", err.c_str(), file.c_str());
                return false;
            }
        }
    }
    PieceDef q = p;
    q.builtin = false;
    bool replaced = false;
    for (PieceDef &m : mine)
        if (m.id == q.id) {
            m = q;
            replaced = true;
        }
    if (!replaced) mine.push_back(q);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ec);
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    o << piecesToJson(mine);
    if (!o) {
        why = trf("Could not write %s", file.c_str());
        return false;
    }
    pieceCatalogueReload();
    return true;
}

namespace {

// Reads the modder's own pieces file; an absent file is an empty list. False with a reason when the file is not valid.
bool readUserPieces(const std::string &file, std::vector<PieceDef> &mine, std::string &why) {
    mine.clear();
    std::ifstream f(file, std::ios::binary);
    if (!f) return true;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string err;
    if (!piecesParse(ss.str(), mine, err)) {
        why = trf("Your pieces file is not valid (%s): %s", err.c_str(), file.c_str());
        return false;
    }
    return true;
}

bool writeUserPieces(const std::string &file, const std::vector<PieceDef> &mine, std::string &why) {
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    o << piecesToJson(mine);
    if (!o) {
        why = trf("Could not write %s", file.c_str());
        return false;
    }
    pieceCatalogueReload();
    return true;
}

} // namespace

bool pieceDeleteUser(const std::string &id, std::string &why) {
    const PieceDef *known = pieceFind(id);
    if (known != nullptr && known->builtin) {
        why = tr("The starter pieces cannot be deleted: only your own pieces (Mine).");
        return false;
    }
    const std::string file = pieceUserFile();
    std::vector<PieceDef> mine;
    if (file.empty()) {
        why = tr("The user folder is not known, so the piece cannot be saved.");
        return false;
    }
    if (!readUserPieces(file, mine, why)) return false;
    const size_t before = mine.size();
    mine.erase(std::remove_if(mine.begin(), mine.end(), [&](const PieceDef &m) { return m.id == id; }), mine.end());
    if (mine.size() == before) {
        why = tr("That piece is not in your pieces (Mine).");
        return false;
    }
    return writeUserPieces(file, mine, why);
}

bool pieceRenameUser(const std::string &id, const std::string &name, std::string &why) {
    const PieceDef *known = pieceFind(id);
    if (known != nullptr && known->builtin) {
        why = tr("The starter pieces cannot be renamed: only your own pieces (Mine).");
        return false;
    }
    std::string clean = name;
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    clean.erase(0, std::min(clean.find_first_not_of(' '), clean.size()));
    if (clean.empty()) {
        why = tr("The name is empty.");
        return false;
    }
    const std::string file = pieceUserFile();
    std::vector<PieceDef> mine;
    if (file.empty()) {
        why = tr("The user folder is not known, so the piece cannot be saved.");
        return false;
    }
    if (!readUserPieces(file, mine, why)) return false;
    bool found = false;
    for (PieceDef &m : mine)
        if (m.id == id) {
            m.name = clean;
            found = true;
        }
    if (!found) {
        why = tr("That piece is not in your pieces (Mine).");
        return false;
    }
    return writeUserPieces(file, mine, why);
}

// ---- Save as piece ---------------------------------------------------------------------------------------------

namespace {

bool inside(int x0, int y0, int x1, int y1, const PRect &r) { return x0 >= r.x && y0 >= r.y && x1 <= r.x + r.w && y1 <= r.y + r.h; }

} // namespace

std::vector<PieceSlot> pieceSlotsInRegion(const std::vector<OriginalSlot> &slots, const PRect &r) {
    std::vector<PieceSlot> found;
    for (const OriginalSlot &o : slots) {
        if (!inside(o.rect.x, o.rect.y, o.rect.x + o.rect.w, o.rect.y + o.rect.h, r)) continue;
        PieceSlot s;
        s.type = o.type;
        s.rect = {o.rect.x - r.x, o.rect.y - r.y, o.rect.w, o.rect.h};
        s.facing = o.facing;
        if (o.type != "exit") {
            if (!o.hasArg) continue;
            s.hasArg = true;
            s.arg = o.arg;
        }
        found.push_back(s);
    }
    int nDrop = 0, nDoor = 0;
    for (PieceSlot &s : found) {
        if (s.type == "drop") s.name = "drop" + std::string(nDrop++ ? std::to_string(nDrop) : "");
        else if (s.type == "exit") s.name = "door" + std::string(nDoor++ ? std::to_string(nDoor) : "");
    }
    for (PieceSlot &d : found) { // a climb-down pairs with the nearest climb-up of the same arg below it
        if (d.type != "climb-down") continue;
        PieceSlot *best = nullptr;
        for (PieceSlot &u : found)
            if (u.type == "climb-up" && u.arg == d.arg && u.rect.y > d.rect.y && (best == nullptr || u.rect.y < best->rect.y)) best = &u;
        d.name = "down";
        if (best != nullptr) best->name = "up";
    }
    for (PieceSlot &s : found)
        if (s.name.empty()) s.name = s.type == "climb-up" ? "up" : "down";
    return found;
}

bool pieceFromOriginal(const StageView &orig, const PRect &region, const std::string &name, const std::string &category, PieceDef &out, std::string &why) {
    const int stage = coreStageOriginalNumber(&orig.stage);
    if (!orig.readOnly || stage < 1) {
        why = tr("Save as piece works on an original stage.");
        return false;
    }
    PRect r = region;
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    r.w = std::min(r.w, orig.mapW - r.x);
    r.h = std::min(r.h, orig.mapH - r.y);
    if (r.w < 16 || r.h < 16) {
        why = tr("The region is too small: drag a rectangle of at least 16 x 16 px.");
        return false;
    }
    PieceDef p;
    p.name = name;
    p.id = pieceMakeId(name);
    p.category = category;
    p.hasArt = true;
    p.artStage = stage;
    p.art = r;
    p.floorFromArt = true; // the exact cells of the original's floor.png / floor1.png under the region are read when the piece is placed (ADR-021 am. 1); nothing is generated
    std::vector<OriginalSlot> raw;
    for (int i = 0; i < orig.stage.slots.n; i++) {
        const CoreItem &it = orig.stage.slots.v[i];
        const PlaceKind k = placeKindOf(it);
        if (k != PlaceKind::ClimbUp && k != PlaceKind::ClimbDown && k != PlaceKind::Drop && k != PlaceKind::Exit) continue;
        int x0, y0, x1, y1;
        if (!slotRect(orig, i, &x0, &y0, &x1, &y1)) continue;
        OriginalSlot s;
        s.type = placeTypeName(k);
        s.rect = {x0, y0, x1 - x0, y1 - y0};
        const int cell = planeValue(orig, LAYER_TRIGGERS, (x0 + x1) / 2, (y0 + y1) / 2);
        s.facing = cell > 0 ? (cell >> 5) & 7 : -1;
        const ExtJson *a = extJsonGet(&it.rest, "arg");
        if (a != nullptr && a->t == 0) {
            s.hasArg = true;
            s.arg = static_cast<int>(a->num);
        }
        raw.push_back(s);
    }
    p.slots = pieceSlotsInRegion(raw, r);
    out = std::move(p);
    return true;
}

// ---- placing ---------------------------------------------------------------------------------------------------

namespace {

// Builds a compound edit part by part: each part is made against the stage as the parts before it leave it (ids, list positions), so it is applied
// as it is made and taken back at the end; the compound applies them again when it runs.
class Builder {
public:
    explicit Builder(const StageView &view) : v(const_cast<StageView &>(view)), selected(view.selected) {}
    ~Builder() {
        if (!finished) rollback();
    }
    bool add(std::unique_ptr<EditCommand> c) {
        if (c == nullptr) return false;
        c->apply(v);
        parts.push_back(std::move(c));
        return true;
    }
    std::unique_ptr<EditCommand> finish(const std::string &label) {
        rollback();
        finished = true; // the parts are kept for the compound
        if (parts.empty()) return nullptr;
        return makeCompoundCommand(std::move(parts), label);
    }
    StageView &view() { return v; }

private:
    void rollback() {
        for (size_t i = parts.size(); i-- > 0;) parts[i]->revert(v);
        v.selected = selected;
    }
    StageView &v;
    ItemRef selected;
    std::vector<std::unique_ptr<EditCommand>> parts;
    bool finished = false;
};

// Fills the stamp over `buf` (a w x h window of the floor whose top left is (bx, by) on the map). The origin of the stamp is (ox, oy).
void rasterise(const PieceStamp &s, int ox, int oy, int bx, int by, int w, int h, std::vector<uint8_t> &buf) {
    auto put = [&](int x, int y) {
        if (x >= bx && y >= by && x < bx + w && y < by + h) buf[static_cast<size_t>(y - by) * w + (x - bx)] = static_cast<uint8_t>(s.value);
    };
    if (s.isRuns) {
        for (const auto &run : s.runs)
            for (int x = run[1]; x < run[2]; x++) put(ox + x, oy + run[0]);
        return;
    }
    if (!s.isPoly) {
        for (int y = oy + s.r.y; y < oy + s.r.y + s.r.h; y++)
            for (int x = ox + s.r.x; x < ox + s.r.x + s.r.w; x++) put(x, y);
        return;
    }
    const size_t n = s.poly.size();
    int y0 = INT32_MAX, y1 = INT32_MIN;
    for (const auto &pt : s.poly) {
        y0 = std::min(y0, pt.second);
        y1 = std::max(y1, pt.second);
    }
    for (int y = y0; y < y1; y++) { // the centre of each pixel row against the edges (even-odd)
        const double yc = y + 0.5;
        std::vector<double> xs;
        for (size_t i = 0; i < n; i++) {
            const auto &a = s.poly[i], &b = s.poly[(i + 1) % n];
            if ((a.second <= yc) == (b.second <= yc)) continue;
            xs.push_back(a.first + (yc - a.second) * (b.first - a.first) / static_cast<double>(b.second - a.second));
        }
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2)
            for (int x = static_cast<int>(std::ceil(xs[i] - 0.5)); x < static_cast<int>(std::ceil(xs[i + 1] - 0.5)); x++) put(ox + x, oy + y);
    }
}

// The window of the floor that the stamps of the piece touch, clipped to the map.
bool floorWindow(const StageView &v, const std::vector<PieceStamp> &stamps, int ox, int oy, PRect &win) {
    int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (const PieceStamp &s : stamps) {
        if (s.isRuns) {
            for (const auto &run : s.runs) {
                x0 = std::min(x0, ox + run[1]);
                y0 = std::min(y0, oy + run[0]);
                x1 = std::max(x1, ox + run[2]);
                y1 = std::max(y1, oy + run[0] + 1);
            }
        } else if (s.isPoly) {
            for (const auto &pt : s.poly) {
                x0 = std::min(x0, ox + pt.first);
                y0 = std::min(y0, oy + pt.second);
                x1 = std::max(x1, ox + pt.first);
                y1 = std::max(y1, oy + pt.second);
            }
        } else {
            x0 = std::min(x0, ox + s.r.x);
            y0 = std::min(y0, oy + s.r.y);
            x1 = std::max(x1, ox + s.r.x + s.r.w);
            y1 = std::max(y1, oy + s.r.y + s.r.h);
        }
    }
    if (x0 > x1) return false;
    x0 = std::max(x0, 0);
    y0 = std::max(y0, 0);
    x1 = std::min(x1, v.mapW);
    y1 = std::min(y1, v.mapH);
    if (x1 <= x0 || y1 <= y0) return false;
    win = {x0, y0, x1 - x0, y1 - y0};
    return true;
}

// The stamps of the piece over the window as values: the value of every stamped cell, -1 for the rest (so a stamp of the value the cell already holds still counts as stamped).
std::vector<int> stampOf(const std::vector<PieceStamp> &stamps, int ox, int oy, const PRect &win) {
    std::vector<uint8_t> buf(static_cast<size_t>(win.w) * win.h, 255); // 255 is never a floor value of a stamp
    for (const PieceStamp &s : stamps) rasterise(s, ox, oy, win.x, win.y, win.w, win.h, buf);
    std::vector<int> out(buf.size());
    for (size_t i = 0; i < buf.size(); i++) out[i] = buf[i] == 255 ? -1 : buf[i];
    return out;
}

// "value*count" tokens over the cells in order, "-" for -1: the run-length text the records keep (floors are mostly flat, so a window is a few tokens).
std::string rleEncode(const std::vector<int> &cells) {
    std::string out;
    for (size_t i = 0; i < cells.size();) {
        size_t j = i;
        while (j < cells.size() && cells[j] == cells[i]) j++;
        if (!out.empty()) out += ' ';
        out += (cells[i] < 0 ? std::string("-") : std::to_string(cells[i])) + "*" + std::to_string(j - i);
        i = j;
    }
    return out;
}

bool rleDecode(const std::string &text, size_t expect, std::vector<int> &out) {
    out.clear();
    std::istringstream in(text);
    std::string tok;
    while (in >> tok) {
        const size_t star = tok.find('*');
        if (star == std::string::npos || star == 0 || star + 1 >= tok.size()) return false;
        int val = -1;
        if (tok.substr(0, star) != "-") {
            char *end = nullptr;
            val = static_cast<int>(std::strtol(tok.c_str(), &end, 10));
            if (end != tok.c_str() + star || val < 0 || val > 254) return false;
        }
        char *end2 = nullptr;
        const long n = std::strtol(tok.c_str() + star + 1, &end2, 10);
        if (*end2 != '\0' || n < 1 || out.size() + static_cast<size_t>(n) > expect) return false;
        out.insert(out.end(), static_cast<size_t>(n), val);
    }
    return out.size() == expect;
}

bool windowFits(const PngImage *img, const PRect &w) { return img != nullptr && w.w > 0 && w.h > 0 && w.x >= 0 && w.y >= 0 && w.x + w.w <= img->w && w.y + w.h <= img->h; }

std::vector<int> readWindow(const PngImage *img, const PRect &w) {
    std::vector<int> out(static_cast<size_t>(w.w) * w.h);
    for (int y = 0; y < w.h; y++)
        for (int x = 0; x < w.w; x++) out[static_cast<size_t>(y) * w.w + x] = img->px[static_cast<size_t>(w.y + y) * img->w + w.x + x];
    return out;
}

// Paints the stamp (the cells that are not -1) into the floor window as the floor is now; null when nothing would change.
std::unique_ptr<EditCommand> floorStampCommand(const StageView &v, LayerId layer, const PRect &win, const std::vector<int> &stamp, const std::string &label) {
    const PngImage *img = planeOf(v, layer);
    if (!windowFits(img, win) || stamp.size() != static_cast<size_t>(win.w) * win.h) return nullptr;
    std::vector<int> now = readWindow(img, win);
    std::vector<uint8_t> before(now.begin(), now.end()), after = before;
    for (size_t i = 0; i < stamp.size(); i++)
        if (stamp[i] >= 0) after[i] = static_cast<uint8_t>(stamp[i]);
    if (after == before) return nullptr;
    return makePaintBufferCommand(layer, win.x, win.y, win.w, win.h, std::move(before), std::move(after), label);
}

// Takes the stamp back: every stamped cell that still holds its stamp goes back to the value it had before the piece (a cell painted since is left as it is).
std::unique_ptr<EditCommand> floorUnstampCommand(const StageView &v, LayerId layer, const PRect &win, const std::string &stampRle, const std::string &beforeRle, const std::string &label) {
    const PngImage *img = planeOf(v, layer);
    std::vector<int> stamp, was;
    const size_t n = static_cast<size_t>(win.w) * win.h;
    if (!windowFits(img, win) || !rleDecode(stampRle, n, stamp) || !rleDecode(beforeRle, n, was)) return nullptr;
    std::vector<int> now = readWindow(img, win);
    std::vector<uint8_t> before(now.begin(), now.end()), after = before;
    for (size_t i = 0; i < n; i++)
        if (stamp[i] >= 0 && now[i] == stamp[i] && was[i] >= 0) after[i] = static_cast<uint8_t>(was[i]);
    if (after == before) return nullptr;
    return makePaintBufferCommand(layer, win.x, win.y, win.w, win.h, std::move(before), std::move(after), label);
}

std::string jsonStr(const std::string &s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 32) out += c;
    }
    return out + "\"";
}

// One background part of a record as JSON text ("repeat" only above 1).
std::string partJson(const BgPartSpec &b) {
    std::ostringstream o;
    o << "{\"stage\": " << b.stage << ", \"from\": [" << b.fx << ", " << b.fy << ", " << b.fw << ", " << b.fh << "], \"to\": [" << b.tx << ", " << b.ty << "]";
    if (b.rx > 1 || b.ry > 1) o << ", \"repeat\": [" << std::max(b.rx, 1) << ", " << std::max(b.ry, 1) << "]";
    if (!b.mask.empty()) o << ", \"mask\": " << jsonStr(b.mask);
    o << "}";
    return o.str();
}

// One record as JSON text (the shape documented in pieces.h).
std::string recordJson(const PieceRecord &r) {
    std::ostringstream o;
    o << "{\"id\": " << jsonStr(r.id) << ", \"piece\": " << jsonStr(r.piece) << ", \"at\": [" << r.x << ", " << r.y << "], \"bounds\": [" << r.bounds.x << ", " << r.bounds.y << ", " << r.bounds.w << ", "
      << r.bounds.h << "]";
    if (r.hasPart) o << ", \"part\": " << partJson(r.part);
    if (!r.more.empty()) {
        o << ", \"parts\": [";
        for (size_t i = 0; i < r.more.size(); i++) o << (i ? ", " : "") << partJson(r.more[i]);
        o << "]";
    }
    if (r.stretch > 0) o << ", \"stretch\": " << r.stretch;
    auto names = [&](const char *key, const std::vector<std::string> &l) {
        if (l.empty()) return;
        o << ", \"" << key << "\": [";
        for (size_t i = 0; i < l.size(); i++) o << (i ? ", " : "") << jsonStr(l[i]);
        o << "]";
    };
    names("slots", r.slots);
    names("objects", r.objects);
    names("actors", r.actors);
    if (!r.spots.empty()) {
        o << ", \"hiddenSpots\": [";
        for (size_t i = 0; i < r.spots.size(); i++) o << (i ? ", " : "") << "[" << r.spots[i].first << ", " << r.spots[i].second << "]";
        o << "]";
    }
    if (r.hasFloor)
        o << ", \"floor\": {\"rect\": [" << r.win.x << ", " << r.win.y << ", " << r.win.w << ", " << r.win.h << "], \"stamp\": " << jsonStr(r.stamp) << ", \"before\": " << jsonStr(r.before) << "}";
    if (r.hasFloor1)
        o << ", \"floor1\": {\"rect\": [" << r.win1.x << ", " << r.win1.y << ", " << r.win1.w << ", " << r.win1.h << "], \"stamp\": " << jsonStr(r.stamp1) << ", \"before\": " << jsonStr(r.before1) << "}";
    if (r.copiedFloor) o << ", \"copiedFloor\": true";
    o << "}";
    return o.str();
}

bool wholeList(const ExtJson *j, size_t n, int *out) {
    if (j == nullptr || j->t != 4 || j->n != static_cast<int>(n)) return false;
    for (size_t i = 0; i < n; i++) {
        if (j->v[i].t != 0) return false;
        out[i] = static_cast<int>(j->v[i].num);
    }
    return true;
}

bool partFromJson(const ExtJson &pt, BgPartSpec &b) {
    int from[4], to[2];
    const ExtJson *st = pt.t == 2 ? extJsonGet(&pt, "stage") : nullptr;
    if (st == nullptr || st->t != 0 || !wholeList(extJsonGet(&pt, "from"), 4, from) || !wholeList(extJsonGet(&pt, "to"), 2, to)) return false;
    b = BgPartSpec();
    b.stage = static_cast<int>(st->num);
    b.fx = from[0];
    b.fy = from[1];
    b.fw = from[2];
    b.fh = from[3];
    b.tx = to[0];
    b.ty = to[1];
    if (const ExtJson *rp = extJsonGet(&pt, "repeat")) {
        int rr[2];
        if (!wholeList(rp, 2, rr)) return false;
        b.rx = rr[0];
        b.ry = rr[1];
    }
    if (const ExtJson *mk = extJsonGet(&pt, "mask")) {
        if (mk->t != 1 || mk->str == nullptr) return false;
        b.mask = mk->str;
    }
    return true;
}

bool recordFromJson(const ExtJson &e, PieceRecord &r) {
    if (e.t != 2) return false;
    const ExtJson *id = extJsonGet(&e, "id"), *pc = extJsonGet(&e, "piece");
    int at[2], bd[4];
    if (id == nullptr || id->t != 1 || id->str == nullptr || id->str[0] == '\0' || pc == nullptr || pc->t != 1 || pc->str == nullptr || !wholeList(extJsonGet(&e, "at"), 2, at) ||
        !wholeList(extJsonGet(&e, "bounds"), 4, bd))
        return false;
    r = PieceRecord();
    r.id = id->str;
    r.piece = pc->str;
    r.x = at[0];
    r.y = at[1];
    r.bounds = {bd[0], bd[1], bd[2], bd[3]};
    if (const ExtJson *pt = extJsonGet(&e, "part")) {
        if (!partFromJson(*pt, r.part)) return false;
        r.hasPart = true;
    }
    if (const ExtJson *l = extJsonGet(&e, "parts")) {
        if (l->t != 4) return false;
        for (int i = 0; i < l->n; i++) {
            BgPartSpec b;
            if (!partFromJson(l->v[i], b)) return false;
            r.more.push_back(b);
        }
    }
    if (const ExtJson *sn = extJsonGet(&e, "stretch")) {
        if (sn->t != 0 || sn->num < 1 || sn->num > 1000) return false;
        r.stretch = static_cast<int>(sn->num);
    }
    for (const char *key : {"slots", "objects", "actors"}) {
        const ExtJson *l = extJsonGet(&e, key);
        if (l == nullptr) continue;
        if (l->t != 4) return false;
        for (int i = 0; i < l->n; i++) {
            if (l->v[i].t != 1 || l->v[i].str == nullptr) return false;
            (key[0] == 's' ? r.slots : key[0] == 'o' ? r.objects : r.actors).push_back(l->v[i].str);
        }
    }
    if (const ExtJson *l = extJsonGet(&e, "hiddenSpots")) {
        if (l->t != 4) return false;
        for (int i = 0; i < l->n; i++) {
            int xy[2];
            if (!wholeList(&l->v[i], 2, xy)) return false;
            r.spots.push_back({xy[0], xy[1]});
        }
    }
    for (const char *key : {"floor", "floor1"}) {
        const ExtJson *f = extJsonGet(&e, key);
        if (f == nullptr) continue;
        int rc[4];
        const ExtJson *sm = f->t == 2 ? extJsonGet(f, "stamp") : nullptr, *bf = f->t == 2 ? extJsonGet(f, "before") : nullptr;
        if (sm == nullptr || sm->t != 1 || bf == nullptr || bf->t != 1 || sm->str == nullptr || bf->str == nullptr || !wholeList(extJsonGet(f, "rect"), 4, rc)) return false;
        const bool second = key[5] == '1';
        (second ? r.hasFloor1 : r.hasFloor) = true;
        (second ? r.win1 : r.win) = {rc[0], rc[1], rc[2], rc[3]};
        (second ? r.stamp1 : r.stamp) = sm->str;
        (second ? r.before1 : r.before) = bf->str;
    }
    if (const ExtJson *cf = extJsonGet(&e, "copiedFloor")) r.copiedFloor = cf->t == 3 && cf->num != 0;
    return true;
}

// Every entry of "pieces" as JSON text, malformed ones too: a command that changes one record writes the others back as they are.
std::vector<std::string> entryTexts(const StageView &v) {
    std::vector<std::string> out;
    const ExtJson *l = extJsonGet(&v.stage.other, "pieces");
    for (int i = 0; l != nullptr && l->t == 4 && i < l->n; i++) {
        char *text = nullptr;
        size_t len = 0;
        if (extJsonWrite(&l->v[i], &text, &len) == 0) out.emplace_back(text, len);
        std::free(text);
    }
    return out;
}

int entryIndexOf(const StageView &v, const std::string &id) {
    const ExtJson *l = extJsonGet(&v.stage.other, "pieces");
    for (int i = 0; l != nullptr && l->t == 4 && i < l->n; i++) {
        const ExtJson *x = l->v[i].t == 2 ? extJsonGet(&l->v[i], "id") : nullptr;
        if (x != nullptr && x->t == 1 && x->str != nullptr && id == x->str) return i;
    }
    return -1;
}

std::string listJson(const std::vector<std::string> &texts) {
    if (texts.empty()) return "";
    std::string out = "[";
    for (size_t i = 0; i < texts.size(); i++) out += (i ? ",\n" : "") + texts[i];
    return out + "]";
}

// The index in "backgroundParts" of the entry that is exactly this part (the last one: it is drawn on top); -1 when none.
int partIndexOf(const StageView &v, const BgPartSpec &s) {
    const ExtJson *l = extJsonGet(&v.stage.other, "backgroundParts");
    for (int i = l != nullptr && l->t == 4 ? l->n - 1 : -1; i >= 0; i--) {
        const ExtJson &e = l->v[i];
        int from[4], to[2];
        const ExtJson *st = e.t == 2 ? extJsonGet(&e, "stage") : nullptr;
        const ExtJson *mk = e.t == 2 ? extJsonGet(&e, "mask") : nullptr;
        if (st == nullptr || st->t != 0 || (mk != nullptr ? mk->t != 1 || mk->str == nullptr || s.mask != mk->str : !s.mask.empty()) || !wholeList(extJsonGet(&e, "from"), 4, from) || !wholeList(extJsonGet(&e, "to"), 2, to)) continue;
        const ExtJson *rp = extJsonGet(&e, "repeat");
        int rr[2] = {1, 1};
        if (rp != nullptr && !wholeList(rp, 2, rr)) continue;
        if (std::max(rr[0], 1) != std::max(s.rx, 1) || std::max(rr[1], 1) != std::max(s.ry, 1)) continue;
        if (static_cast<int>(st->num) == s.stage && from[0] == s.fx && from[1] == s.fy && from[2] == s.fw && from[3] == s.fh && to[0] == s.tx && to[1] == s.ty) return i;
    }
    return -1;
}

int itemIndexById(const StageView &v, ItemKind k, const std::string &id) {
    for (int i = 0; i < itemCount(v, k); i++) {
        const CoreItem *it = itemOf(v, ItemRef{k, i});
        if (it != nullptr && it->id != nullptr && id == it->id) return i;
    }
    return -1;
}

int spotIndexAt(const StageView &v, int x, int y) {
    for (int i = itemCount(v, ItemKind::HiddenSpot) - 1; i >= 0; i--) {
        const CoreItem *it = itemOf(v, ItemRef{ItemKind::HiddenSpot, i});
        if (it != nullptr && it->hasX && it->hasY && it->x == x && it->y == y) return i;
    }
    return -1;
}

std::string newRecordId(const std::vector<PieceRecord> &list, const std::string &piece) {
    std::string id;
    for (int n = 1; id.empty(); n++) {
        const std::string cand = piece + "-" + std::to_string(n);
        if (pieceRecordFind(list, cand) == nullptr) id = cand;
    }
    return id;
}

} // namespace

std::vector<uint8_t> pieceMaskPixels(const PieceDef &p) {
    const size_t n = static_cast<size_t>(std::max(p.art.w, 0)) * static_cast<size_t>(std::max(p.art.h, 0));
    if (!p.hasMask()) return std::vector<uint8_t>(n, 1);
    std::vector<uint8_t> buf(n, 0);
    for (const MaskRun &r : p.maskRows)
        for (int x = std::max(r.x0, 0); x < std::min(r.x1, p.art.w); x++)
            if (r.y >= 0 && r.y < p.art.h) buf[static_cast<size_t>(r.y) * p.art.w + x] = 1;
    PieceStamp st;
    st.isPoly = true;
    st.value = 1;
    for (const auto &poly : p.maskAdd) {
        st.poly = poly;
        rasterise(st, 0, 0, 0, 0, p.art.w, p.art.h, buf);
    }
    st.value = 0;
    for (const auto &poly : p.maskSub) {
        st.poly = poly;
        rasterise(st, 0, 0, 0, 0, p.art.w, p.art.h, buf);
    }
    return buf;
}

namespace {
// The cells of `img` under the piece's art that lie inside its cut-out, as row runs of equal value (piece coordinates), one stamp per value. `any` is set when a cell is not 0.
std::vector<PieceStamp> copiedRuns(const PngImage &img, const PieceDef &p, const std::vector<uint8_t> &mask, bool *any) {
    std::map<int, std::vector<std::array<int, 3>>> byValue;
    for (int y = 0; y < p.art.h; y++) {
        const int sy = p.art.y + y;
        if (sy < 0 || sy >= img.h) continue;
        for (int x = 0; x < p.art.w; x++) {
            const int sx = p.art.x + x;
            if (sx < 0 || sx >= img.w || mask[static_cast<size_t>(y) * p.art.w + x] == 0) continue;
            const int v = img.px[static_cast<size_t>(sy) * img.w + sx];
            if (v != 0 && any != nullptr) *any = true;
            auto &runs = byValue[v];
            if (!runs.empty() && runs.back()[0] == y && runs.back()[2] == x) runs.back()[2] = x + 1;
            else runs.push_back({y, x, x + 1});
        }
    }
    std::vector<PieceStamp> out;
    for (auto &kv : byValue) {
        PieceStamp st;
        st.isRuns = true;
        st.value = kv.first;
        st.runs = std::move(kv.second);
        out.push_back(std::move(st));
    }
    return out;
}
} // namespace

bool pieceResolveFloor(const PieceDef &p, PieceDef &out, std::string &why) {
    out = p;
    if (!p.floorFromArt || !p.hasArt) return true;
    PngImage fl = {}, fl1 = {};
    if (!stageReadOriginalFloor(p.artStage, fl)) {
        why = trf("The floor of stage %d is not in your exported game data, so the piece cannot copy its collision.", p.artStage);
        return false;
    }
    const std::vector<uint8_t> mask = pieceMaskPixels(p);
    out.floor = copiedRuns(fl, p, mask, nullptr);
    out.floor.insert(out.floor.end(), p.floor.begin(), p.floor.end()); // stamps the piece also generates go over the copied cells
    pngImageFree(&fl);
    if (stageReadOriginalFloor1(p.artStage, fl1)) {
        out.floor1 = copiedRuns(fl1, p, mask, nullptr);
        pngImageFree(&fl1);
    }
    return true;
}

std::vector<uint8_t> pieceMaskPng(const PieceDef &p) {
    if (!p.hasArt || !p.hasMask() || p.art.w < 1 || p.art.h < 1) return {};
    const std::vector<uint8_t> px = pieceMaskPixels(p);
    static const uint8_t palette[6] = {0, 0, 0, 255, 255, 255};
    uint8_t *out = nullptr;
    size_t len = 0;
    if (pngWriteIndexed(px.data(), p.art.w, p.art.h, 4, palette, 2, nullptr, 0, &out, &len) != 0) return {};
    std::vector<uint8_t> bytes(out, out + len);
    std::free(out);
    return bytes;
}

std::string pieceMaskFileName(const std::string &recordId) {
    std::string name = "piece-";
    for (char c : recordId) name += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ? c : '-';
    return name + ".png";
}

void pieceFitOrigin(const StageView &v, const PieceDef &p, int x, int y, int *ox, int *oy) {
    const PRect b = pieceBounds(p);
    *ox = std::max(-b.x, std::min(x, v.mapW - (b.x + b.w)));
    *oy = std::max(-b.y, std::min(y, v.mapH - (b.y + b.h)));
}

// ---- stretch (W15d) ----------------------------------------------------------------------------------------------------------------------------------------------------------------

bool pieceStretchAllowed(const std::string &c) { return c == "drops" || c == "ladders" || c == "stairs" || c == "bridges"; }

int pieceStretchMax() { return 24; }

namespace {

long long floorDiv(long long a, long long b) {
    long long q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
    return q;
}

long long stepLen2(const PieceStretch &s) { return static_cast<long long>(s.sx) * s.sx + static_cast<long long>(s.sy) * s.sy; }

// How far the point is along the step, from the line through the stretch's origin (a whole step is stepLen2).
long long projOf(const PieceStretch &s, int x, int y) { return static_cast<long long>(x - s.fx) * s.sx + static_cast<long long>(y - s.fy) * s.sy; }

// -1 before the middle segment, 0 inside it, 1 after it.
int bandOfPoint(const PieceStretch &s, int x, int y) {
    const long long k = floorDiv(projOf(s, x, y), stepLen2(s));
    return k < 0 ? -1 : k == 0 ? 0 : 1;
}

// The range of projOf over the pixels of a rectangle (its four corner pixels).
void projRange(const PieceStretch &s, const PRect &r, long long *lo, long long *hi) {
    const int xs[2] = {r.x, r.x + std::max(r.w, 1) - 1}, ys[2] = {r.y, r.y + std::max(r.h, 1) - 1};
    *lo = INT64_MAX;
    *hi = INT64_MIN;
    for (int a : xs)
        for (int b : ys) {
            const long long t = projOf(s, a, b);
            *lo = std::min(*lo, t);
            *hi = std::max(*hi, t);
        }
}

} // namespace

std::vector<ArtPart> pieceArtParts(const PieceDef &p) {
    if (!p.artParts.empty()) return p.artParts;
    std::vector<ArtPart> out;
    if (!p.hasArt) return out;
    ArtPart a;
    a.from = p.art;
    if (p.hasMask()) a.mask = pieceMaskPixels(p);
    out.push_back(a);
    return out;
}

PieceDef pieceStretched(const PieceDef &p, int n) {
    if (!p.stretch.on || !p.hasArt || n <= 1) return p;
    n = std::min(n, pieceStretchMax());
    const PieceStretch &st = p.stretch;
    const int W = p.art.w, H = p.art.h;
    const long long D = stepLen2(st);
    const int ex = st.sx * (n - 1), ey = st.sy * (n - 1); // what lies after the middle segment moves by this
    PieceDef q = p;
    q.artParts.clear();
    // ---- the picture: the start, the middle (a repeat when it is a whole strip of an axis, copies otherwise) and the end, each with its own cut-out ----
    const std::vector<uint8_t> mask = pieceMaskPixels(p);
    const bool axis = st.sx == 0 || st.sy == 0;
    for (int band = -1; band <= 1; band++) {
        int x0 = W, y0 = H, x1 = -1, y1 = -1;
        bool any = false;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (bandOfPoint(st, x, y) != band) continue;
                if (mask[static_cast<size_t>(y) * W + x] != 0) any = true;
                if (!axis && mask[static_cast<size_t>(y) * W + x] == 0) continue; // a diagonal part is as small as its pixels
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
        if (!any || x1 < x0) continue;
        ArtPart a;
        a.from = {p.art.x + x0, p.art.y + y0, x1 - x0 + 1, y1 - y0 + 1};
        a.mask.assign(static_cast<size_t>(a.from.w) * a.from.h, 0);
        bool full = true;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const bool on = bandOfPoint(st, x, y) == band && mask[static_cast<size_t>(y) * W + x] != 0;
                a.mask[static_cast<size_t>(y - y0) * a.from.w + (x - x0)] = on ? 1 : 0;
                if (!on) full = false;
            }
        if (full) a.mask.clear();
        if (band < 0) {
            a.dx = x0;
            a.dy = y0;
            q.artParts.push_back(a);
        } else if (band > 0) {
            a.dx = x0 + ex;
            a.dy = y0 + ey;
            q.artParts.push_back(a);
        } else if (axis && ((st.sx == 0 && a.from.h == std::abs(st.sy)) || (st.sy == 0 && a.from.w == std::abs(st.sx)))) { // a whole strip: ONE part with a repeat
            a.dx = x0 + std::min(0, ex);
            a.dy = y0 + std::min(0, ey);
            a.rx = st.sy == 0 ? n : 1;
            a.ry = st.sx == 0 ? n : 1;
            q.artParts.push_back(a);
        } else { // copies, each moved by one more step
            for (int k = 0; k < n; k++) {
                ArtPart c = a;
                c.dx = x0 + st.sx * k;
                c.dy = y0 + st.sy * k;
                q.artParts.push_back(c);
            }
        }
    }
    // ---- the floor (and the second floor): every cell of the stretched piece looks up the cell of the plain piece it repeats ----
    auto stretchStamps = [&](const std::vector<PieceStamp> &stamps) {
        std::vector<PieceStamp> result;
        if (stamps.empty()) return result;
        int bx0 = INT32_MAX, by0 = INT32_MAX, bx1 = INT32_MIN, by1 = INT32_MIN;
        for (const PieceStamp &s : stamps) {
            if (s.isRuns) {
                for (const auto &run : s.runs) {
                    bx0 = std::min(bx0, run[1]);
                    by0 = std::min(by0, run[0]);
                    bx1 = std::max(bx1, run[2]);
                    by1 = std::max(by1, run[0] + 1);
                }
            } else if (s.isPoly) {
                for (const auto &pt : s.poly) {
                    bx0 = std::min(bx0, pt.first);
                    by0 = std::min(by0, pt.second);
                    bx1 = std::max(bx1, pt.first);
                    by1 = std::max(by1, pt.second);
                }
            } else {
                bx0 = std::min(bx0, s.r.x);
                by0 = std::min(by0, s.r.y);
                bx1 = std::max(bx1, s.r.x + s.r.w);
                by1 = std::max(by1, s.r.y + s.r.h);
            }
        }
        if (bx0 >= bx1 || by0 >= by1) return result;
        const int bw = bx1 - bx0, bh = by1 - by0;
        std::vector<uint8_t> base(static_cast<size_t>(bw) * bh, 255);
        for (const PieceStamp &s : stamps) rasterise(s, 0, 0, bx0, by0, bw, bh, base);
        const int wx0 = std::min(bx0, bx0 + ex), wy0 = std::min(by0, by0 + ey), wx1 = std::max(bx1, bx1 + ex), wy1 = std::max(by1, by1 + ey);
        std::map<int, std::vector<std::array<int, 3>>> byValue;
        for (int y = wy0; y < wy1; y++) {
            for (int x = wx0; x < wx1; x++) {
                const long long k = floorDiv(projOf(st, x, y), D);
                const int m = k < 0 ? 0 : k < n ? static_cast<int>(k) : n - 1;
                const int qx = x - m * st.sx - bx0, qy = y - m * st.sy - by0;
                if (qx < 0 || qy < 0 || qx >= bw || qy >= bh) continue;
                const uint8_t v = base[static_cast<size_t>(qy) * bw + qx];
                if (v == 255) continue;
                auto &runs = byValue[v];
                if (!runs.empty() && runs.back()[0] == y && runs.back()[2] == x) runs.back()[2] = x + 1;
                else runs.push_back({y, x, x + 1});
            }
        }
        for (auto &kv : byValue) {
            PieceStamp ps;
            ps.isRuns = true;
            ps.value = kv.first;
            ps.runs = std::move(kv.second);
            result.push_back(std::move(ps));
        }
        return result;
    };
    if (!p.floor.empty()) {
        std::vector<PieceStamp> f = stretchStamps(p.floor);
        if (!f.empty()) q.floor = std::move(f);
    }
    if (!p.floor1.empty()) {
        std::vector<PieceStamp> f = stretchStamps(p.floor1);
        if (!f.empty()) q.floor1 = std::move(f);
    }
    // ---- what stands in or after the middle ----
    auto after = [&](int x, int y) { return bandOfPoint(st, x, y) > 0; };
    for (PieceSlot &sl : q.slots) {
        long long lo, hi;
        projRange(st, sl.rect, &lo, &hi);
        const bool climb = sl.type == "climb-up" || sl.type == "climb-down";
        if (climb && hi >= 0 && lo < D) { // a climb strip that touches the middle grows with it
            const int nx0 = std::min(sl.rect.x, sl.rect.x + ex), ny0 = std::min(sl.rect.y, sl.rect.y + ey);
            const int nx1 = std::max(sl.rect.x + sl.rect.w, sl.rect.x + sl.rect.w + ex), ny1 = std::max(sl.rect.y + sl.rect.h, sl.rect.y + sl.rect.h + ey);
            sl.rect = {nx0, ny0, nx1 - nx0, ny1 - ny0};
        } else if (after(sl.rect.x + sl.rect.w / 2, sl.rect.y + sl.rect.h / 2)) {
            sl.rect.x += ex;
            sl.rect.y += ey;
        }
    }
    for (PieceObject &o : q.objects)
        if (after(o.dx, o.dy)) {
            o.dx += ex;
            o.dy += ey;
            if (o.hasSortY) o.sortY += ey; // the y-sort line is an offset from the origin
        }
    for (PieceActor &a : q.actors)
        if (after(a.dx, a.dy)) {
            a.dx += ex;
            a.dy += ey;
        }
    for (auto &h : q.hiddenSpots)
        if (after(h.first, h.second)) {
            h.first += ex;
            h.second += ey;
        }
    return q;
}

PRect pieceBoundsStretched(const PieceDef &p, int n) { return pieceBounds(pieceStretched(p, n)); }

namespace {
// The indexed PNG of a cut-out given as pixels (1 = drawn); empty when it cannot be written.
std::vector<uint8_t> maskPngOf(const std::vector<uint8_t> &px, int w, int h) {
    static const uint8_t palette[6] = {0, 0, 0, 255, 255, 255};
    uint8_t *out = nullptr;
    size_t len = 0;
    if (w < 1 || h < 1 || pngWriteIndexed(px.data(), w, h, 4, palette, 2, nullptr, 0, &out, &len) != 0) return {};
    std::vector<uint8_t> bytes(out, out + len);
    std::free(out);
    return bytes;
}

// Everything the piece (already stretched, when it is) generates at (ox, oy) into the builder; fills the record's parts, slots, objects, actors, spots and floor. False with a reason in why.
bool generatePiece(Builder &b2, const PieceDef &p, int ox, int oy, PieceRecord &rec, const std::string &label, std::string &why) {
    if (p.hasArt) {
        const std::vector<ArtPart> aps = pieceArtParts(p);
        std::vector<BgPartSpec> specs;
        for (size_t k = 0; k < aps.size(); k++) {
            const ArtPart &ap = aps[k];
            BgPartSpec spec;
            spec.stage = p.artStage;
            spec.fx = ap.from.x;
            spec.fy = ap.from.y;
            spec.fw = ap.from.w;
            spec.fh = ap.from.h;
            spec.tx = ox + ap.dx;
            spec.ty = oy + ap.dy;
            spec.rx = ap.rx;
            spec.ry = ap.ry;
            if (!ap.mask.empty()) { // the cut-out goes into the stage's folder as an indexed PNG next to the part that names it; parts with the same cut-out share the file
                for (size_t j = 0; j < k && spec.mask.empty(); j++)
                    if (aps[j].mask == ap.mask && aps[j].from.w == ap.from.w && aps[j].from.h == ap.from.h) spec.mask = specs[j].mask;
                if (spec.mask.empty()) {
                    spec.mask = k == 0 ? pieceMaskFileName(rec.id) : pieceMaskFileName(rec.id + "-" + std::to_string(k));
                    if (!b2.add(makeSetStageFileCommand(b2.view(), spec.mask, maskPngOf(ap.mask, ap.from.w, ap.from.h), label))) {
                        why = tr("The piece's cut-out could not be written into the stage.");
                        return false;
                    }
                }
            }
            specs.push_back(spec);
        }
        if (!b2.add(makeBackgroundPartsCommand(b2.view(), {}, specs, label))) {
            why = tr("The stage's background parts are not a list the Studio can add to.");
            return false;
        }
        rec.hasPart = !specs.empty();
        if (!specs.empty()) {
            rec.part = specs[0];
            rec.more.assign(specs.begin() + 1, specs.end());
        }
    }
    PRect win;
    if (!p.floor.empty() && floorWindow(b2.view(), p.floor, ox, oy, win)) {
        const std::vector<int> stamp = stampOf(p.floor, ox, oy, win);
        rec.hasFloor = true;
        rec.win = win;
        rec.stamp = rleEncode(stamp);
        rec.before = rleEncode(readWindow(planeOf(b2.view(), LAYER_FLOOR), win));
        b2.add(floorStampCommand(b2.view(), LAYER_FLOOR, win, stamp, label));
    }
    if (!p.floor1.empty() && floorWindow(b2.view(), p.floor1, ox, oy, win)) { // the second floor under the art (W10a): a stage with none gets one only when a copied cell is not 0
        const std::vector<int> stamp = stampOf(p.floor1, ox, oy, win);
        const bool any = std::any_of(stamp.begin(), stamp.end(), [](int c) { return c > 0; });
        if (any && planeOf(b2.view(), LAYER_FLOOR1) == nullptr) b2.add(makeAddFloor1Command(b2.view(), label));
        if (planeOf(b2.view(), LAYER_FLOOR1) != nullptr && windowFits(planeOf(b2.view(), LAYER_FLOOR1), win)) {
            rec.hasFloor1 = true;
            rec.win1 = win;
            rec.stamp1 = rleEncode(stamp);
            rec.before1 = rleEncode(readWindow(planeOf(b2.view(), LAYER_FLOOR1), win));
            b2.add(floorStampCommand(b2.view(), LAYER_FLOOR1, win, stamp, label));
        }
    }
    rec.copiedFloor = p.floorFromArt && p.hasArt;
    for (const PieceSlot &s : p.slots) {
        std::string id; // <piece>-<slot>-<n>: the first n that no item of the stage uses
        for (int n = 1; id.empty() || itemIdTaken(b2.view(), id.c_str(), ItemRef()); n++) id = p.id + "-" + s.name + "-" + std::to_string(n);
        const PieceSlot sl = s;
        const int cx = ox + s.rect.x + s.rect.w / 2, cy = oy + s.rect.y + s.rect.h / 2;
        if (b2.add(makeDrawSlotCommand(b2.view(), id, label, ox + s.rect.x, oy + s.rect.y, s.rect.w, s.rect.h, [sl, cx, cy](CoreItem &it) {
                if (sl.type != "exit") itemSetRestString(it, "type", sl.type.c_str());
                if (sl.hasArg) itemSetRestNumber(it, "arg", sl.arg);
                if (sl.type == "climb-up" || sl.type == "climb-down") { // where the strip stands: the original's climb slots carry its centre (map-rules.md section 3)
                    it.x = cx;
                    it.y = cy;
                }
                if (sl.facing >= 0) {
                    it.area.hasFacing = 1;
                    it.area.facing = sl.facing;
                }
                if (sl.hasDest) { // a door: where it leads
                    it.hasX = it.hasY = it.hasDir = 1;
                    it.x = sl.destX;
                    it.y = sl.destY;
                    it.dir = sl.destDir;
                }
                for (const auto &kv : sl.extra) itemSetRestNumber(it, kv.first.c_str(), kv.second);
            })))
            rec.slots.push_back(id);
    }
    for (const PieceObject &o : p.objects) {
        ItemBox box;
        std::string id;
        for (int n = 1; id.empty() || itemIdTaken(b2.view(), id.c_str(), ItemRef()); n++) id = p.id + "-" + std::to_string(n);
        box.item.id = static_cast<char *>(std::malloc(id.size() + 1));
        std::memcpy(box.item.id, id.c_str(), id.size() + 1);
        box.item.hasX = box.item.hasY = 1;
        box.item.x = std::max(0, std::min(ox + o.dx, b2.view().mapW - 1));
        box.item.y = std::max(0, std::min(oy + o.dy, b2.view().mapH - 1));
        itemSetRestNumber(box.item, "frame", o.frame);
        itemSetRestNumber(box.item, "sheet", o.sheet);
        itemSetRestNumber(box.item, "depth", o.depth);
        itemSetRestNumber(box.item, "margin", o.margin);
        if (o.hasSortY) itemSetRestNumber(box.item, "sortY", oy + o.sortY); // an offset from the piece's origin: the piece can stand anywhere
        if (o.anim != 0) itemSetRestNumber(box.item, "anim", o.anim);
        if (o.hasCycle) {
            itemSetRestNumber(box.item, "cycle", 1);
            itemSetRestNumber(box.item, "cycleFirst", o.cycleFirst);
            itemSetRestNumber(box.item, "cycleLast", o.cycleLast);
            itemSetRestNumber(box.item, "cycleDelay", o.cycleDelay);
        }
        if (b2.add(makeInsertItemCommand(b2.view(), ItemKind::Object, box.item, label))) rec.objects.push_back(id);
    }
    for (const PieceActor &a : p.actors) { // a character that stood inside the region: its members as they were, at its place relative to the piece
        ItemBox box;
        std::string id;
        for (int n = 1; id.empty() || itemIdTaken(b2.view(), id.c_str(), ItemRef()); n++) id = p.id + "-actor-" + std::to_string(n);
        box.item.id = static_cast<char *>(std::malloc(id.size() + 1));
        std::memcpy(box.item.id, id.c_str(), id.size() + 1);
        box.item.hasX = box.item.hasY = 1;
        box.item.x = std::max(0, std::min(ox + a.dx, b2.view().mapW - 1));
        box.item.y = std::max(0, std::min(oy + a.dy, b2.view().mapH - 1));
        if (a.hasDir) {
            box.item.hasDir = 1;
            box.item.dir = a.dir;
        }
        ExtJson rest = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(a.rest.data()), a.rest.size(), &rest) == 0) {
            for (int k = 0; rest.t == 2 && k < rest.n; k++) {
                char *text = nullptr;
                size_t len = 0;
                if (extJsonWrite(&rest.v[k], &text, &len) == 0) itemSetRestJson(box.item, rest.keys[k], std::string(text, len));
                std::free(text);
            }
            extJsonFree(&rest);
        }
        if (b2.add(makeInsertItemCommand(b2.view(), ItemKind::Actor, box.item, label))) rec.actors.push_back(id);
    }
    for (const auto &h : p.hiddenSpots) {
        if (!b2.add(makePlaceItemCommand(b2.view(), ItemKind::HiddenSpot, ox + h.first, oy + h.second))) continue;
        const CoreItem *sp = itemOf(b2.view(), ItemRef{ItemKind::HiddenSpot, itemCount(b2.view(), ItemKind::HiddenSpot) - 1});
        if (sp != nullptr) rec.spots.push_back({sp->x, sp->y});
    }
    return true;
}
} // namespace

std::unique_ptr<EditCommand> makePlacePieceCommand(const StageView &v, const PieceDef &p0, int x, int y, std::string &why) {
    if (v.readOnly || v.patch) {
        why = tr("Pieces go into a mod stage: copy the original stage first (File > Copy as new stage...).");
        return nullptr;
    }
    if (planeOf(v, LAYER_FLOOR) == nullptr || v.mapW <= 0) {
        why = tr("The stage has no floor to put the piece on.");
        return nullptr;
    }
    PieceDef use; // the piece with the original's own floor cells under its art, when it has them (W10a)
    if (!pieceResolveFloor(p0, use, why)) return nullptr;
    const PieceDef &p = use;
    const PRect b = pieceBounds(p);
    if (b.w > v.mapW || b.h > v.mapH) {
        why = tr("The piece is bigger than the map.");
        return nullptr;
    }
    int ox = 0, oy = 0;
    pieceFitOrigin(v, p, x, y, &ox, &oy);
    Builder b2(v);
    const std::string label = trf("place piece %s", pieceName(p).c_str());
    PieceRecord rec; // what the piece generated, to find exactly that later
    rec.piece = p.id;
    rec.x = ox;
    rec.y = oy;
    rec.bounds = {ox + b.x, oy + b.y, b.w, b.h};
    rec.id = newRecordId(pieceRecords(v), p.id);
    rec.stretch = p.stretch.on ? 1 : 0; // a stretchable piece starts at one middle segment: the picture as it was cut
    if (!generatePiece(b2, p, ox, oy, rec, label, why)) return nullptr;
    if (!rec.hasPart && !rec.hasFloor && rec.slots.empty() && rec.objects.empty() && rec.actors.empty() && rec.spots.empty()) {
        why = tr("Nothing to place.");
        return nullptr;
    }
    std::vector<std::string> texts = entryTexts(b2.view());
    texts.push_back(recordJson(rec));
    if (!b2.add(makeSetStageMemberCommand(b2.view(), "pieces", listJson(texts), label))) {
        why = tr("The stage's pieces are not a list the Studio can add to.");
        return nullptr;
    }
    return b2.finish(label);
}

std::vector<PieceRecord> pieceRecords(const StageView &v) {
    std::vector<PieceRecord> out;
    const ExtJson *l = extJsonGet(&v.stage.other, "pieces");
    for (int i = 0; l != nullptr && l->t == 4 && i < l->n; i++) {
        PieceRecord r;
        if (recordFromJson(l->v[i], r)) out.push_back(std::move(r));
    }
    return out;
}

const PieceRecord *pieceRecordFind(const std::vector<PieceRecord> &list, const std::string &id) {
    for (const PieceRecord &r : list)
        if (r.id == id) return &r;
    return nullptr;
}

const PieceDef *pieceRecordDef(const PieceRecord &r) { return pieceFind(r.piece); }

std::string pieceRecordTitle(const PieceRecord &r) {
    const PieceDef *d = pieceRecordDef(r);
    return d != nullptr ? pieceName(*d) : r.piece;
}

std::string pieceRecordAt(const StageView &v, int mx, int my) {
    const std::vector<PieceRecord> list = pieceRecords(v);
    for (size_t i = list.size(); i-- > 0;) { // the last one placed is on top
        const PRect &b = list[i].bounds;
        if (mx >= b.x && my >= b.y && mx < b.x + b.w && my < b.y + b.h) return list[i].id;
    }
    return "";
}

bool pieceOwnsPart(const StageView &v, const CoreBackgroundPart &q) {
    auto is = [&q](const BgPartSpec &b) {
        return b.stage == q.stage && b.fx == q.fx && b.fy == q.fy && b.fw == q.fw && b.fh == q.fh && b.tx == q.tx && b.ty == q.ty && std::max(b.rx, 1) == std::max(q.rx, 1) && std::max(b.ry, 1) == std::max(q.ry, 1);
    };
    for (const PieceRecord &r : pieceRecords(v)) {
        if (r.hasPart && is(r.part)) return true;
        for (const BgPartSpec &b : r.more)
            if (is(b)) return true;
    }
    return false;
}

namespace {
// True when the item is one the record generated.
bool generatedBy(const StageView &v, const PieceRecord &r, ItemRef item) {
    const CoreItem *it = itemOf(v, item);
    if (it == nullptr) return false;
    if (item.kind == ItemKind::HiddenSpot) {
        for (const auto &s : r.spots)
            if (it->hasX && it->hasY && it->x == s.first && it->y == s.second) return true;
        return false;
    }
    if (it->id == nullptr || (item.kind != ItemKind::Slot && item.kind != ItemKind::Object && item.kind != ItemKind::Actor)) return false;
    for (const std::string &id : item.kind == ItemKind::Slot ? r.slots : item.kind == ItemKind::Object ? r.objects : r.actors)
        if (id == it->id) return true;
    return false;
}
} // namespace

bool pieceSelectAt(StageView &v, int mx, int my, ItemRef hit) {
    v.pieceSelected = false;
    v.pieceSelId.clear();
    const std::vector<PieceRecord> list = pieceRecords(v);
    std::string pick;
    if (hit.kind != ItemKind::None) { // an item wins, except one a piece itself generated
        for (size_t i = list.size(); i-- > 0 && pick.empty();)
            if (generatedBy(v, list[i], hit)) pick = list[i].id;
        if (pick.empty()) return false;
    } else {
        pick = pieceRecordAt(v, mx, my);
        if (pick.empty()) return false;
    }
    v.pieceSelected = true;
    v.pieceSelId = pick;
    v.selected = ItemRef();
    return true;
}

void pieceSelectRecord(StageView &v, const std::string &id) {
    v.selected = ItemRef();
    v.pieceSelected = true;
    v.pieceSelId = id;
}

int pieceSelection(const StageView &v, PieceRecord *out) {
    if (!v.pieceSelected || v.selected.kind != ItemKind::None) return -1; // an item picked since wins
    const std::vector<PieceRecord> list = pieceRecords(v);
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].id == v.pieceSelId) {
            if (out != nullptr) *out = list[i];
            return static_cast<int>(i);
        }
    return -1;
}

bool pieceRemoveSelected(StageView &v, std::string &why) {
    PieceRecord r;
    if (pieceSelection(v, &r) < 0) {
        why = tr("There is no placed piece here.");
        v.pieceSelected = false;
        return false;
    }
    std::unique_ptr<EditCommand> c = makeRemovePieceCommand(v, r.id, why);
    if (c == nullptr) return false;
    v.history.run(v, std::move(c));
    v.pieceSelected = false;
    return true;
}

bool pieceMoveSelected(StageView &v, int dx, int dy, std::string &why) {
    PieceRecord r;
    if (pieceSelection(v, &r) < 0) {
        why = tr("There is no placed piece here.");
        return false;
    }
    std::unique_ptr<EditCommand> c = makeMovePieceCommand(v, r.id, dx, dy, why);
    if (c == nullptr) return false;
    v.history.run(v, std::move(c));
    return true;
}

namespace {
// Takes back the floor, the slots, the objects, the characters and the kick trees a record generated (each is looked up on the stage as the steps before leave it).
void addRemoveGenerated(Builder &b, const PieceRecord &rr, const std::string &label) {
    const PieceRecord *r = &rr;
    if (r->hasFloor) b.add(floorUnstampCommand(b.view(), LAYER_FLOOR, r->win, r->stamp, r->before, label));
    if (r->hasFloor1) b.add(floorUnstampCommand(b.view(), LAYER_FLOOR1, r->win1, r->stamp1, r->before1, label));
    for (const std::string &sid : r->slots) { // each is looked up on the stage as the parts before leave it
        const int i = itemIndexById(b.view(), ItemKind::Slot, sid);
        if (i >= 0) b.add(makeDeleteItemCommand(b.view(), ItemRef{ItemKind::Slot, i}));
    }
    for (const std::string &oid : r->objects) {
        const int i = itemIndexById(b.view(), ItemKind::Object, oid);
        if (i >= 0) b.add(makeDeleteItemCommand(b.view(), ItemRef{ItemKind::Object, i}));
    }
    for (const std::string &aid : r->actors) {
        const int i = itemIndexById(b.view(), ItemKind::Actor, aid);
        if (i >= 0) b.add(makeDeleteItemCommand(b.view(), ItemRef{ItemKind::Actor, i}));
    }
    for (const auto &sp : r->spots) {
        const int i = spotIndexAt(b.view(), sp.first, sp.second);
        if (i >= 0) b.add(makeDeleteItemCommand(b.view(), ItemRef{ItemKind::HiddenSpot, i}));
    }
}

// Takes back the picture parts of a record and their cut-out files.
void addRemoveParts(Builder &b, const PieceRecord &r, const std::string &label) {
    std::vector<BgPartSpec> all;
    if (r.hasPart) all.push_back(r.part);
    all.insert(all.end(), r.more.begin(), r.more.end());
    std::vector<std::string> masks;
    for (const BgPartSpec &sp : all) {
        const int i = partIndexOf(b.view(), sp);
        if (i >= 0) b.add(makeRemoveBackgroundPartCommand(b.view(), i));
        if (!sp.mask.empty() && std::find(masks.begin(), masks.end(), sp.mask) == masks.end()) masks.push_back(sp.mask);
    }
    for (const std::string &m : masks) b.add(makeSetStageFileCommand(b.view(), m, {}, label)); // a cut-out goes with its piece (undo brings it back)
}
} // namespace

std::unique_ptr<EditCommand> makeRemovePieceCommand(const StageView &v, const std::string &id, std::string &why) {
    const std::vector<PieceRecord> list = pieceRecords(v);
    const PieceRecord *r = pieceRecordFind(list, id);
    if (v.readOnly || v.patch || r == nullptr) {
        why = tr("There is no placed piece here.");
        return nullptr;
    }
    const std::string label = trf("remove piece %s", pieceRecordTitle(*r).c_str());
    Builder b(v);
    addRemoveGenerated(b, *r, label);
    addRemoveParts(b, *r, label);
    std::vector<std::string> texts = entryTexts(b.view());
    const int e = entryIndexOf(b.view(), id);
    if (e >= 0) texts.erase(texts.begin() + e);
    b.add(makeSetStageMemberCommand(b.view(), "pieces", listJson(texts), label));
    return b.finish(label);
}

std::unique_ptr<EditCommand> makeMovePieceCommand(const StageView &v, const std::string &id, int dx, int dy, std::string &why) {
    const std::vector<PieceRecord> list = pieceRecords(v);
    const PieceRecord *r = pieceRecordFind(list, id);
    if (v.readOnly || v.patch || r == nullptr) {
        why = tr("There is no placed piece here.");
        return nullptr;
    }
    dx = std::max(-r->bounds.x, std::min(dx, v.mapW - (r->bounds.x + r->bounds.w))); // the piece stays on the map
    dy = std::max(-r->bounds.y, std::min(dy, v.mapH - (r->bounds.y + r->bounds.h)));
    if (dx == 0 && dy == 0) return nullptr;
    const std::string label = trf("move piece %s", pieceRecordTitle(*r).c_str());
    PieceRecord nr = *r;
    nr.x += dx;
    nr.y += dy;
    nr.bounds.x += dx;
    nr.bounds.y += dy;
    nr.part.tx += dx;
    nr.part.ty += dy;
    for (BgPartSpec &m : nr.more) {
        m.tx += dx;
        m.ty += dy;
    }
    nr.win.x += dx;
    nr.win.y += dy;
    nr.win1.x += dx;
    nr.win1.y += dy;
    Builder b(v);
    for (int plane = 0; plane < 2; plane++) { // the floor, then the second floor: the old cells go back, then the stamp goes down at the new place over whatever is there now
        const LayerId layer = plane == 0 ? LAYER_FLOOR : LAYER_FLOOR1;
        if (!(plane == 0 ? r->hasFloor : r->hasFloor1)) continue;
        const PRect &was = plane == 0 ? r->win : r->win1;
        PRect &win = plane == 0 ? nr.win : nr.win1;
        const std::string &stampRle = plane == 0 ? r->stamp : r->stamp1;
        std::string &beforeRle = plane == 0 ? nr.before : nr.before1;
        std::vector<int> stamp;
        b.add(floorUnstampCommand(b.view(), layer, was, stampRle, plane == 0 ? r->before : r->before1, label));
        if (!windowFits(planeOf(b.view(), layer), win) || !rleDecode(stampRle, static_cast<size_t>(win.w) * win.h, stamp)) {
            why = tr("The piece's floor does not fit there.");
            return nullptr;
        }
        beforeRle = rleEncode(readWindow(planeOf(b.view(), layer), win));
        b.add(floorStampCommand(b.view(), layer, win, stamp, label));
    }
    // A slot's x and y are where it leads (an exit) except for a climb strip, whose x and y are its own centre on this map (see makePlacePieceCommand); an object or a kick tree stands at x, y.
    auto shift = [dx, dy](CoreItem &it) {
        if (it.hasArea) {
            it.area.x += dx;
            it.area.y += dy;
        }
        const ExtJson *ty = extJsonGet(&it.rest, "type");
        const bool climb = ty != nullptr && ty->t == 1 && ty->str != nullptr && (!std::strcmp(ty->str, "climb-up") || !std::strcmp(ty->str, "climb-down"));
        if (it.hasX && it.hasY && (!it.hasArea || climb)) {
            it.x += dx;
            it.y += dy;
        }
    };
    for (const std::string &sid : r->slots) {
        const int i = itemIndexById(b.view(), ItemKind::Slot, sid);
        if (i >= 0) b.add(makeEditItemCommand(b.view(), ItemRef{ItemKind::Slot, i}, label, shift));
    }
    for (const std::string &oid : r->objects) {
        const int i = itemIndexById(b.view(), ItemKind::Object, oid);
        if (i >= 0)
            b.add(makeEditItemCommand(b.view(), ItemRef{ItemKind::Object, i}, label, [&shift, dy](CoreItem &it) {
                shift(it);
                const ExtJson *sy = extJsonGet(&it.rest, "sortY");
                if (sy != nullptr && sy->t == 0 && sy->num != 0) itemSetRestNumber(it, "sortY", static_cast<int>(sy->num) + dy); // the y-sort line moves with the piece
            }));
    }
    for (const std::string &aid : r->actors) {
        const int i = itemIndexById(b.view(), ItemKind::Actor, aid);
        if (i >= 0) b.add(makeEditItemCommand(b.view(), ItemRef{ItemKind::Actor, i}, label, shift));
    }
    for (auto &sp : nr.spots) {
        const int i = spotIndexAt(b.view(), sp.first, sp.second);
        if (i >= 0) b.add(makeEditItemCommand(b.view(), ItemRef{ItemKind::HiddenSpot, i}, label, shift));
        sp.first += dx;
        sp.second += dy;
    }
    if (r->hasPart) {
        std::vector<BgPartSpec> was{r->part}, now{nr.part};
        was.insert(was.end(), r->more.begin(), r->more.end());
        now.insert(now.end(), nr.more.begin(), nr.more.end());
        for (size_t k = 0; k < was.size(); k++) {
            const int i = partIndexOf(b.view(), was[k]);
            if (i < 0) continue;
            std::map<int, std::vector<BgPartSpec>> replace;
            replace[i].push_back(now[k]);
            b.add(makeBackgroundPartsSpliceCommand(b.view(), replace, label)); // the same place in the drawing order
        }
    }
    std::vector<std::string> texts = entryTexts(b.view());
    const int e = entryIndexOf(b.view(), id);
    if (e >= 0) texts[static_cast<size_t>(e)] = recordJson(nr);
    b.add(makeSetStageMemberCommand(b.view(), "pieces", listJson(texts), label));
    return b.finish(label);
}

std::unique_ptr<EditCommand> makeStretchPieceCommand(const StageView &v, const std::string &id, int n, std::string &why) {
    const std::vector<PieceRecord> list = pieceRecords(v);
    const PieceRecord *r = pieceRecordFind(list, id);
    if (v.readOnly || v.patch || r == nullptr) {
        why = tr("There is no placed piece here.");
        return nullptr;
    }
    const PieceDef *d = pieceRecordDef(*r);
    if (d == nullptr || !d->stretch.on || r->stretch < 1) {
        why = tr("This piece cannot be made longer or shorter: only stairs, ladders, bridges and drops you saved with a stretch can.");
        return nullptr;
    }
    if (n < 1 || n > pieceStretchMax()) {
        why = trf("A piece takes from 1 to %d segments.", pieceStretchMax());
        return nullptr;
    }
    if (n == r->stretch) return nullptr;
    PieceDef resolved;
    if (!pieceResolveFloor(*d, resolved, why)) return nullptr;
    const PieceDef use = pieceStretched(resolved, n);
    const PRect b = pieceBounds(use);
    if (b.w > v.mapW || b.h > v.mapH) {
        why = tr("The piece is bigger than the map.");
        return nullptr;
    }
    const std::string label = trf("resize piece %s", pieceRecordTitle(*r).c_str());
    Builder bd(v);
    addRemoveGenerated(bd, *r, label); // everything the old length generated goes, then the new length is generated at the same place and under the same id
    addRemoveParts(bd, *r, label);
    std::vector<std::string> texts = entryTexts(bd.view());
    const int e = entryIndexOf(bd.view(), id);
    int ox = 0, oy = 0;
    pieceFitOrigin(bd.view(), use, r->x, r->y, &ox, &oy);
    PieceRecord rec;
    rec.id = r->id;
    rec.piece = r->piece;
    rec.x = ox;
    rec.y = oy;
    rec.bounds = {ox + b.x, oy + b.y, b.w, b.h};
    rec.stretch = n;
    if (!generatePiece(bd, use, ox, oy, rec, label, why)) return nullptr;
    if (e >= 0) texts[static_cast<size_t>(e)] = recordJson(rec);
    else texts.push_back(recordJson(rec));
    if (!bd.add(makeSetStageMemberCommand(bd.view(), "pieces", listJson(texts), label))) {
        why = tr("The stage's pieces are not a list the Studio can add to.");
        return nullptr;
    }
    return bd.finish(label);
}

bool pieceStretchHandle(const StageView &v, const PieceRecord &r, int *hx, int *hy, int *sx, int *sy) {
    (void)v;
    const PieceDef *d = pieceRecordDef(r);
    if (d == nullptr || !d->stretch.on || r.stretch < 1) return false;
    const PRect &b = r.bounds;
    *sx = d->stretch.sx;
    *sy = d->stretch.sy;
    *hx = *sx > 0 ? b.x + b.w : *sx < 0 ? b.x : b.x + b.w / 2;
    *hy = *sy > 0 ? b.y + b.h : *sy < 0 ? b.y : b.y + b.h / 2;
    return true;
}

bool pieceStretchSelected(StageView &v, int n, std::string &why) {
    PieceRecord r;
    if (pieceSelection(v, &r) < 0) {
        why = tr("There is no placed piece here.");
        return false;
    }
    std::unique_ptr<EditCommand> c = makeStretchPieceCommand(v, r.id, n, why);
    if (c == nullptr) return false;
    v.history.run(v, std::move(c));
    return true;
}

void pieceRecordWarnings(const StageView &v, std::vector<std::pair<std::string, std::string>> &out) {
    const ExtJson *l = extJsonGet(&v.stage.other, "pieces");
    for (int i = 0; l != nullptr && l->t == 4 && i < l->n; i++) {
        PieceRecord r;
        if (!recordFromJson(l->v[i], r) || pieceFind(r.piece) != nullptr || r.piece.rfind("object-s", 0) == 0 || r.piece.rfind("found-s", 0) == 0) continue; // an object's footprint record (W10b) is not a library piece
        out.push_back({"/pieces/" + std::to_string(i) + "/piece", trf("the piece \"%s\" is not in your piece library: the record still moves and removes what it placed", r.piece.c_str())});
    }
}

PieceUse pieceUserUse(const std::string &id, const StageView *open) {
    PieceUse use;
    auto countList = [&](const ExtJson *l) {
        int n = 0;
        for (int i = 0; l != nullptr && l->t == 4 && i < l->n; i++) {
            PieceRecord r;
            if (recordFromJson(l->v[i], r) && r.piece == id) n++;
        }
        return n;
    };
    std::error_code ec;
    std::string openDir;
    if (open != nullptr) {
        use.inOpen = countList(extJsonGet(&open->stage.other, "pieces"));
        openDir = std::filesystem::weakly_canonical(open->dir, ec).string();
    }
    for (int m = 0; m < modsReportCount(); m++) {
        const ModsReport *r = modsReportAt(m);
        if (r == nullptr || r->dir[0] == '\0') continue;
        const std::filesystem::path stages = std::filesystem::path(r->dir) / "stages";
        for (const auto &e : std::filesystem::directory_iterator(stages, ec)) {
            if (!e.is_directory(ec)) continue;
            if (!openDir.empty() && std::filesystem::weakly_canonical(e.path(), ec).string() == openDir) continue; // the open stage counts from memory
            std::ifstream f(e.path() / "stage.json", std::ios::binary);
            if (!f) continue;
            std::stringstream ss;
            ss << f.rdbuf();
            const std::string text = ss.str();
            if (text.find("\"pieces\"") == std::string::npos) continue;
            ExtJson root = ExtJson();
            if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) continue;
            const int n = countList(extJsonGet(&root, "pieces"));
            extJsonFree(&root);
            if (n > 0) {
                use.inOthers += n;
                use.stages.push_back(std::string(r->name) + ":" + e.path().filename().string());
            }
        }
    }
    return use;
}

// ---- objects of the originals ------------------------------------------------------------------------------------

const std::vector<ObjectVariant> &objectVariants(int stage) {
    static std::map<int, std::vector<ObjectVariant>> cache;
    auto it = cache.find(stage);
    if (it != cache.end()) return it->second;
    std::vector<ObjectVariant> &out = cache[stage];
    char name[16];
    std::snprintf(name, sizeof name, "s%03d", stage);
    const std::string folder = originalStageFolder(name);
    if (folder.empty()) return out;
    std::ifstream f(folder + "/stage.json", std::ios::binary);
    if (!f) return out;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    ExtJson root = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &root) != 0) return out;
    const ExtJson *objs = extJsonGet(&root, "objects");
    for (int i = 0; objs != nullptr && objs->t == 4 && i < objs->n; i++) {
        const ExtJson &o = objs->v[i];
        const ExtJson *k = extJsonGet(&o, "kind");
        const int anim = numberOf(extJsonGet(&o, "anim"), 0);
        if (anim == 255 || (k != nullptr && k->t == 1 && std::strcmp(k->str, "hidden-spot") == 0)) continue; // the kick trees
        ObjectVariant v;
        v.stage = stage;
        v.frame = numberOf(extJsonGet(&o, "frame"), -1);
        if (v.frame < 0) continue;
        v.depth = numberOf(extJsonGet(&o, "depth"), 4);
        v.margin = std::max(1, numberOf(extJsonGet(&o, "margin"), 100));
        v.anim = anim;
        v.cycle = numberOf(extJsonGet(&o, "cycle"), 0);
        v.cycleFirst = numberOf(extJsonGet(&o, "cycleFirst"), 0);
        v.cycleLast = numberOf(extJsonGet(&o, "cycleLast"), 0);
        v.cycleDelay = numberOf(extJsonGet(&o, "cycleDelay"), 0);
        v.at.push_back({numberOf(extJsonGet(&o, "x"), 0), numberOf(extJsonGet(&o, "y"), 0)});
        const int sortAbs = numberOf(extJsonGet(&o, "sortY"), 0);
        v.hasSortY = sortAbs != 0;
        v.sortOff = sortAbs != 0 ? sortAbs - numberOf(extJsonGet(&o, "y"), 0) : 0;
        bool seen = false;
        for (ObjectVariant &w : out)
            if (w.frame == v.frame && w.depth == v.depth && w.margin == v.margin && w.anim == v.anim && w.cycle == v.cycle && w.cycleFirst == v.cycleFirst &&
                w.cycleLast == v.cycleLast && w.cycleDelay == v.cycleDelay && w.hasSortY == v.hasSortY && w.sortOff == v.sortOff) {
                w.uses++;
                w.at.push_back(v.at[0]);
                seen = true;
            }
        if (!seen) {
            v.uses = 1;
            out.push_back(v);
        }
    }
    extJsonFree(&root);
    std::stable_sort(out.begin(), out.end(), [](const ObjectVariant &a, const ObjectVariant &b) { return a.uses > b.uses; });
    return out;
}

const std::vector<int> &objectStagesWithData() {
    static std::vector<int> list;
    static bool done = false;
    if (done) return list;
    for (const OriginalStage &s : knownOriginalStages()) {
        const int n = s.name.size() >= 2 ? std::atoi(s.name.c_str() + 1) : 0;
        if (n > 0 && !objectVariants(n).empty()) list.push_back(n);
    }
    std::sort(list.begin(), list.end());
    done = !list.empty(); // an export that arrives later is looked at again
    return list;
}

const ObjectFootprint &objectFootprint(const ObjectVariant &o) {
    static std::map<std::string, ObjectFootprint> cache;
    const std::string key = std::to_string(o.stage) + "/" + std::to_string(o.frame) + "/" + std::to_string(o.sortOff) + "/" + std::to_string(o.depth) + "/" + std::to_string(o.anim);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    ObjectFootprint &fp = cache[key];
    if (o.depth <= 2) { // a backdrop or a decal (depth 2, like the starter pieces' rule) never blocks
        fp.ok = true;
        return fp;
    }
    KickTreeImage im;
    std::string why;
    PngImage fl = {};
    if (!stageFrameCompose(catalogue().dataDir, o.stage, o.frame, im, why) || !stageReadOriginalFloor(o.stage, fl)) {
        pngImageFree(&fl);
        cache.erase(key); // not exported yet: try again at the next use
        static ObjectFootprint none;
        return none;
    }
    struct Cand {
        int cells;
        std::vector<std::array<int, 3>> runs;
    };
    const int foot = o.hasSortY ? o.sortOff : 0; // the base lies around the sort line (the foot) when the game sorts the object, else around its point
    std::vector<Cand> cands;
    for (const auto &at : o.at) {
        Cand c{0, {}};
        for (int py = 0; py < im.h; py++) {
            const int dy = py - im.originY, wy = at.second + dy;
            if (dy < foot - kObjectBaseUp || dy > foot + kObjectBaseDown || wy < 0 || wy >= fl.h) continue;
            int open = -1;
            for (int px = 0; px <= im.w; px++) {
                const int dx = px - im.originX, wx = at.first + dx;
                const bool closed = px < im.w && im.rgba[(static_cast<size_t>(py) * im.w + px) * 4 + 3] != 0 && wx >= 0 && wx < fl.w && fl.px[static_cast<size_t>(wy) * fl.w + wx] == 0;
                if (closed && open < 0) open = dx;
                if (!closed && open >= 0) {
                    c.runs.push_back({dy, open, dx});
                    c.cells += dx - open;
                    open = -1;
                }
            }
        }
        if (c.cells > 0) cands.push_back(std::move(c));
    }
    pngImageFree(&fl);
    fp.ok = true;
    if (!cands.empty()) {
        std::stable_sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.cells < b.cells; });
        Cand &mid = cands[cands.size() / 2];
        fp.cells = mid.cells;
        fp.runs = std::move(mid.runs);
    }
    return fp;
}

std::unique_ptr<EditCommand> makePlaceObjectCommand(const StageView &v, const ObjectVariant &o, int x, int y, std::string &why) {
    if (v.readOnly || v.mapW <= 0) {
        why = tr("Objects go into a mod stage: copy the original stage first (File > Copy as new stage...).");
        return nullptr;
    }
    const ObjectFootprint *fpp = v.patch ? nullptr : &objectFootprint(o); // a patch adds static objects: no collision
    if (fpp != nullptr && fpp->cells > 0 && planeOf(v, LAYER_FLOOR) != nullptr) { // the collision travels with the object (ADR-021 am. 1): a piece-like record stamps and later takes back the footprint
        PieceDef p;
        p.id = "object-s" + std::to_string(o.stage) + "-f" + std::to_string(o.frame);
        p.name = trf("Object frame %d of stage %d", o.frame, o.stage);
        p.category = "props";
        PieceStamp st;
        st.isRuns = true;
        st.value = 0;
        st.runs = fpp->runs;
        p.floor.push_back(std::move(st));
        PieceObject po;
        po.sheet = o.stage;
        po.frame = o.frame;
        po.depth = o.depth;
        po.margin = o.margin;
        po.anim = o.anim;
        po.hasSortY = o.hasSortY;
        po.sortY = o.sortOff;
        if (o.cycle == 1 && o.animated()) {
            po.hasCycle = true;
            po.cycleFirst = o.cycleFirst;
            po.cycleLast = o.cycleLast;
            po.cycleDelay = o.cycleDelay;
        }
        p.objects.push_back(po);
        return makePlacePieceCommand(v, p, x, y, why);
    }
    if (v.patch && o.stage != coreStageOriginalNumber(&v.stage)) { // the game's objects.add draws a frame of the stage's own sheet
        why = tr("A patch adds objects of its own stage's sheet only: choose a frame of this stage in the Assets dock.");
        return nullptr;
    }
    ItemBox box;
    const std::string id = uniqueItemId(v, "obj", ItemKind::Object);
    box.item.id = static_cast<char *>(std::malloc(id.size() + 1));
    std::memcpy(box.item.id, id.c_str(), id.size() + 1);
    box.item.hasX = box.item.hasY = 1;
    box.item.x = std::max(0, std::min(x, v.mapW - 1));
    box.item.y = std::max(0, std::min(y, v.mapH - 1));
    itemSetRestNumber(box.item, "frame", o.frame);
    if (v.patch) { // static, no collision: the patch file holds the frame, the depth and, when it is on, "sorted"
        if (o.depth != 4) itemSetRestNumber(box.item, "depth", o.depth);
        return makeInsertItemCommand(v, ItemKind::Object, box.item, trf("place object %s", id.c_str()));
    }
    itemSetRestNumber(box.item, "sheet", o.stage); // the sheet of that original stage (ADR-021)
    itemSetRestNumber(box.item, "depth", o.depth);
    if (o.anim != 0) itemSetRestNumber(box.item, "anim", o.anim);
    itemSetRestNumber(box.item, "margin", o.margin);
    if (o.hasSortY) itemSetRestNumber(box.item, "sortY", box.item.y + o.sortOff); // drawn sorted against the player at the same distance under its y as the original's
    if (o.cycle == 1 && o.animated()) { // the first palette cycle; a stage that mixes sheets takes no clutRow or cycle 2 and 3, so those are left out
        itemSetRestNumber(box.item, "cycle", 1);
        itemSetRestNumber(box.item, "cycleFirst", o.cycleFirst);
        itemSetRestNumber(box.item, "cycleLast", o.cycleLast);
        itemSetRestNumber(box.item, "cycleDelay", o.cycleDelay);
    }
    return makeInsertItemCommand(v, ItemKind::Object, box.item, trf("place object %s", id.c_str()));
}
