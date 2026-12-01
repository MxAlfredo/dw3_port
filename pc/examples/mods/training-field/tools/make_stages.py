#!/usr/bin/env python3
"""Generate the map layers, the picture by reference and stage.json of the training-field example mod.

The layout, the collision and the battle zones are original (ADR-001). The picture is NOT drawn here: each material of the layout
(grass, tall grass, sand, packed earth, water) is a small window of Central Park's own background (stage 330) that the game reads from the
player's disc when it loads the stage (`backgroundParts`, ADR-021): the mod keeps only the window numbers and masks that are our own
shapes. Python standard library only:

    python3 make_stages.py            # writes ../stages/lower/ and ../stages/upper/ (the tables, texts and the sign sprite too)

Each stage gets background.png (a plain colour, covered by the parts), m-*.png (masks), floor.png (collision), areas.png (battle zones)
and stage.json (`stage-v2`). The picture and the layers come from ONE layout (rectangles and ellipses in pixels), so a cliff you see is a
wall you cannot walk through and a patch of tall grass you see is the battle area 2. The output is deterministic: running it again gives
the same bytes. The script also checks that the start, the exits and every battle area can be reached on foot (a flood fill on a grid of
8 px cells that are completely walkable).

Layer values (docs/stages.md section 13): floor 0 closed, 1 flat, 2 to 7 a slope (16 + n = the same slope mirrored in x);
areas 0 no battles, n = the n-th entry of stage.json "battles". The exits are rectangles of the map ("slots" with
an "area"), so they fire wherever the player stands in them and presses cross.

The layout follows the rules measured on the game's own stages (docs/modding/map-rules.md): terraces whose cliffs are closed
walls; ramps and stairs are ONE diagonal band of the floor value 5 or 6 whose axis follows the walking step of that value, with
both short ends flat over the full width and both long sides closed rails; heights are multiples of 16; a cliff without a slope is a
ladder (a pair of climb-up / climb-down strips on flat floor against a wall of 16 x arg - 7 px) or a drop (a wall of 16 x arg - 17 px);
lakes are closed with an organic outline and have 16-28 px fishing strips on the shore; no wall is thinner than 17 px across or
9 px high between walkable ground. Every one of those rules is checked when the script runs (Stage.check_*), and the layout is built
twice to check the output is the same. The decoration (palms that are the kick trees, signposts, a launch tower, water sparkles) is the
Studio's built-in sprite pieces (pc/studio/pieces_builtin.inc), placed by id.
"""
import hashlib
import json
import math
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
MOD = os.path.normpath(os.path.join(HERE, ".."))


# ---------------------------------------------------------------------------------------------- PNG output
def write_png(path, w, h, rows, palette, trns=None):
    """Indexed 8-bit PNG (colour type 3, filter 0). rows: list of bytes-like, one per pixel row. trns: the palette's alpha bytes (tRNS), e.g. b"\\0" = index 0 clear."""

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    plte = b"".join(bytes(c) for c in palette)
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
    png += chunk(b"PLTE", plte)
    if trns:
        png += chunk(b"tRNS", bytes(trns))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


# ---------------------------------------------------------------------------------------------- the player's own export (read at generation time only)
# The seabed and the tunnel take their FLOOR from an original stage by reference ("floorParts", resolved by the game at load time from the player's export). The generator
# reads that export here ONLY to choose the places of the exits and to run its reach checks: numbers (coordinates) end up in the repo, never cells (ADR-001).
EXPORT = os.environ.get("DW3_DATA") or os.path.join(os.path.expanduser("~"), ".local", "share", "dw3port", "dw3", "data")


def read_indexed_png(path):
    """(w, h, rows) of an 8-bit indexed PNG, one bytearray per row (colour type 3, not interlaced: what the port's export writes)."""
    with open(path, "rb") as f:
        b = f.read()
    i, idat = 8, b""
    while i < len(b):
        n = struct.unpack(">I", b[i:i + 4])[0]
        kind, data = b[i + 4:i + 8], b[i + 8:i + 8 + n]
        i += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", data[:10])
        elif kind == b"IDAT":
            idat += data
    if ctype != 3 or depth != 8:
        raise SystemExit("%s is not an 8-bit indexed PNG" % path)
    raw, rows, prev, o = zlib.decompress(idat), [], bytearray(w), 0
    for _ in range(h):
        ft, line = raw[o], bytearray(raw[o + 1:o + 1 + w])
        o += 1 + w
        for x in range(w):
            a = line[x - 1] if x else 0
            up = prev[x]
            c = prev[x - 1] if x else 0
            if ft == 1:
                line[x] = (line[x] + a) & 255
            elif ft == 2:
                line[x] = (line[x] + up) & 255
            elif ft == 3:
                line[x] = (line[x] + (a + up) // 2) & 255
            elif ft == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else (up if pb <= pc else c))) & 255
        rows.append(line)
        prev = line
    return w, h, rows


# ---------------------------------------------------------------------------------------------- noise
def noise(x, y, s=0):
    """A small integer hash: the same (x, y, s) always gives the same value 0..65535."""
    v = (x * 73856093) ^ (y * 19349663) ^ (s * 83492791)
    v = (v ^ (v >> 13)) * 1274126177 & 0xFFFFFFFF
    return (v ^ (v >> 16)) & 0xFFFF


# ---------------------------------------------------------------------------------------------- materials
# The layout paints with named colours (the keys below). Each key is one MATERIAL: at the end the picture is rebuilt from
# originals' own pixels by reference (ADR-001, ADR-021): a material is a small window of Central Park's (stage 330) picture
# that tiles, copied over the map with `backgroundParts`, cut to our shapes by masks made of our own numbers.
MATERIALS = ["grass", "dgrass", "dirt", "earth", "water"]
# material -> (source window x, y, size) in the picture of stage 330 (data/stages/s330/background.png); the window stays inside
# one 128 x 128 tile of that picture (so it has at most 256 colours) and its size divides 128 (so a cell never crosses a tile).
SOURCE_STAGE = 330
# THE MATERIAL TABLE (one place; the Studio's material assets can be made from it):
#   material  source window in stage 330's picture      cell  colours  used for
#   grass     (402, 768) 32 x 32                        32    74       the meadow and every terrace top: repeated over the whole map first (one part)
#   dgrass    (348, 318) 32 x 32                        32    51       tall grass (battle area 2)
#   dirt      (432, 376) 64 x 64                        64    75       paths, pads, the ramp and the stairs (the band itself), the shore and the drop markers
#   earth     (740, 352) 32 x 32                        32    25       cliff faces and the rails of a ramp
#   water     (1536, 400) 128 x 128                     128   13       the sea around the island and the ponds
# A material is drawn as `backgroundParts` entries {"stage": 330, "from": [window], "to": [cell], "mask": "m-<material>-<hash>.png",
# "repeat": [nx, ny]}: whole cells are blocks with `repeat`; a cell that the layout covers only in part carries a mask (an indexed PNG of the
# cell, 1 where the material shows) made from the layout's own polygons; equal masks side by side are one part with `repeat` too. The
# window stays inside one 128 x 128 tile of the picture and the sum of the colours of the materials in a tile stays under 256.
WINDOWS = {
    "grass": (402, 768, 32),    # the meadow's plain turf
    "dgrass": (348, 318, 32),    # a darker turf, for the tall grass
    "dirt": (432, 376, 64),      # the sandy dirt of the paths (also the paving and the steps)
    "earth": (740, 352, 32),     # packed earth: the cliff faces
    "water": (1536, 400, 128),   # deep water
}
# the ladder of stage 330 (data/stages/s330/background.png, beside its stone platform): rails and rungs, the rungs repeat every 8 px
LADDER = (800, 296, 24, 80)
KEY_MATERIAL = {
    "grass": "grass", "grass_light": "grass", "grass_dark": "grass", "top": "grass", "top_edge": "grass",
    "tall": "dgrass", "tall_blade": "dgrass", "tall_tip": "dgrass",
    "path": "dirt", "path_light": "dirt", "path_dark": "dirt", "path_edge": "dirt", "shore": "dirt",
    "stone": "earth", "stone_light": "dirt", "stone_dark": "dirt", "pad": "dirt", "pad_dark": "dirt", "arrow": "dirt",
    "rock": "earth", "rock_light": "earth", "rock_dark": "earth", "wood": "earth", "wood_dark": "earth", "wood_light": "earth",
    "water": "water", "water_light": "water", "water_dark": "water", "lily": "water", "lily_light": "water",
    "tree_ground": "water", "tree_dark": "water", "tree_mid": "water", "tree_light": "water",
}
# one theme: every key has its own colour, so a colour tells the material it was painted for
def _theme():
    out = {}
    for i, key in enumerate(KEY_MATERIAL):
        c = (0, i, 0)
        out[key] = [c, c] if key in ("grass", "top") else c
    return out
LOWER = UPPER = _theme()
COLOR_MATERIAL = {(0, i, 0): MATERIALS.index(m) for i, m in enumerate(KEY_MATERIAL.values())}



# ---------------------------------------------------------------------------------------------- the marks of a dig hole and a Submarimon port
# What the originals draw at a warp (L181, measured on the exported data): NOTHING in the stage's object table (no sheet object lies at the
# trigger cells) but the picture itself. A dig hole (warp-1: slots 9-11 of stage 330, cells 624..687 x 496..528) is a ring of reddish earth
# with a dark hole in the middle, about 76 x 40 px, painted in the background around (655, 512). A Submarimon port (warp-0: slots 8 and 22
# of stage 330, cells 768..853 x 1054..1085) is a stone slab on four posts standing in the water, about 100 x 50 px, around (808, 1062).
# Both are copied from stage 330's picture by reference (ADR-021), each cut by a mask that is our own numbers (an ellipse; a diamond plus
# four small boxes for the posts).
def _hole_inside(x, y):
    return ((x - 655) / 30.0) ** 2 + ((y - 512) / 15.0) ** 2 <= 1.0


def _port_inside(x, y):
    if abs(x - 808) / 51.0 + abs(y - 1062) / 24.0 <= 1.0:
        return True
    for px, py in ((748, 1064), (808, 1032), (868, 1064), (808, 1090)):   # the four posts
        if abs(x - px) <= 8 and abs(y - py) <= 8:
            return True
    return False


DECALS = {
    "hole": {"box": (624, 496, 688, 530), "centre": (655, 512), "inside": _hole_inside},
    "port": {"box": (738, 1022, 880, 1100), "centre": (808, 1062), "inside": _port_inside},
}


# ---------------------------------------------------------------------------------------------- sprite pieces
def load_pieces():
    """The built-in pieces of the Mod Studio's Assets dock (pc/studio/pieces_builtin.inc): objects of an original stage's sheet and the
    closed cells under their foot, numbers only. The tool places them by id so a stage's decoration is the same as one made in the Studio."""
    path = os.path.join(HERE, "..", "..", "..", "..", "studio", "pieces_builtin.inc")
    with open(path, encoding="utf-8") as f:
        text = f.read()
    doc = json.loads(text[text.index('R"PIECES(') + len('R"PIECES('):text.index(')PIECES"')])
    return {p["id"]: p for p in doc["pieces"]}


PIECES = load_pieces()


# ---------------------------------------------------------------------------------------------- layout
class Stage:
    """One map: a canvas (indexes into the palette), the floor layer, the areas layer and masks of what was drawn."""

    def __init__(self, name, w, h, theme, seed):
        self.name, self.w, self.h, self.t, self.seed = name, w, h, theme, seed
        self.canvas = [bytearray(w) for _ in range(h)]
        self.floor = [bytearray([1]) * w for _ in range(h)]
        self.areas = [bytearray(w) for _ in range(h)]
        self.pathmask = [bytearray(w) for _ in range(h)]
        self.rects = {}  # name -> (x, y, w, h) in px, for stage.json
        self.nobattle = [bytearray(w) for _ in range(h)]   # 1 where no battle may start (slopes, landings, strips)
        self.watermask = [bytearray(w) for _ in range(h)]  # 1 on water
        self.stairmask = [bytearray(w) for _ in range(h)]  # 1 where a slope run drew its steps or landing
        self.objects = []                                   # the sprite pieces placed (stage.json "objects")
        self.objects = []                                   # the sprite pieces placed (stage.json "objects")
        self.runs = []                                      # the slope runs, for the checks
        self.report = []                                    # what the checks verified, printed at the end

    def put(self, x, y, color):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.canvas[y][x] = COLOR_MATERIAL[tuple(color)]

    def inside(self, x, y):
        return 0 <= x < self.w and 0 <= y < self.h

    # --- ground
    def place(self, piece, x, y):
        """Put the built-in piece `piece` with its top-left corner at (x, y): its foot closes the floor under it and its objects join the stage."""
        p = PIECES[piece]
        for f in p.get("floor", []):
            rx, ry, rw, rh = f["rect"]
            for yy in range(y + ry, y + ry + rh):
                for xx in range(x + rx, x + rx + rw):
                    if self.inside(xx, yy):
                        self.floor[yy][xx] = f["value"]
                        self.areas[yy][xx] = 0
        for o in p.get("objects", []):
            obj = {"id": "deco-%d" % (len(self.objects) + 1), "sheet": o["sheet"], "frame": o["frame"], "x": x + o["at"][0], "y": y + o["at"][1],
                   "depth": o["depth"], "margin": o["margin"]}
            if "sortY" in o:
                obj["sortY"] = y + o["sortY"]
            if "cycle" in o:
                obj.update(cycle=1, cycleFirst=o["cycle"][0], cycleLast=o["cycle"][1], cycleDelay=o["cycle"][2])
            self.objects.append(obj)

    def palm(self, spot):
        """A date palm whose foot is the kick-tree spot (21, 49 inside the piece)."""
        self.place("date-palm", spot[0] - 21, spot[1] - 49)

    def decal(self, shape, centre):
        """Draw the original's mark `shape` (DECALS) with its centre at `centre`: parts of stage 330's own picture by reference, cut by a
        mask of our own numbers (a shape the original's mark fits in). One part each."""
        d = DECALS[shape]
        bx0, by0, bx1, by1 = d["box"]
        dx, dy = centre[0] - d["centre"][0], centre[1] - d["centre"][1]
        rows = [bytearray(1 if d["inside"](x, y) else 0 for x in range(bx0, bx1)) for y in range(by0, by1)]
        if not (self.inside(bx0 + dx, by0 + dy) and self.inside(bx1 - 1 + dx, by1 - 1 + dy)):
            self.fail("the %s mark centred at %s leaves the map" % (shape, centre))
        self.extra_parts.append({"from": [bx0, by0, bx1 - bx0, by1 - by0], "to": [bx0 + dx, by0 + dy], "mask": rows, "name": shape})

    # --- water lilies
    def slope_run(self, foot, value, rises, width, mirror=False, gap=36, pocket=14, rail=18):
        """A ramp or a flight of stairs, as in the originals: ONE diagonal band of the floor value `value` (5 or 6; 16 + n when
        `mirror`) whose axis follows the walking step of that value (map-rules.md 1.1), long enough to rise `rises[k]` px (heights
        are multiples of 16), `width` px wide. Several rises are flights with a flat landing of `gap` px between them. Both short
        ends are flat over the full width (a `pocket` of flat floor, the landing); both long sides are closed rails `rail` px
        thick, with no curb inside the band. `foot` = the centre of the lower end of the first flight. Returns the record the
        checks read. The picture is the same band: steps on the slope, plain stone on the landings, a balustrade on the rails."""
        t = self.t
        sx, sy = self.NE_STEP[value]
        n = math.hypot(sx, sy)
        ux, uy = (-sx if mirror else sx) / n, sy / n
        pxx, pyy = -uy, ux                       # the perpendicular
        gain = -sy - (-self.NE_FLAT[1] / self.NE_FLAT[0]) * sx   # px of height per frame, beyond what flat ground would give
        segs, cur = [("flat", -pocket, 0.0, 0)], 0.0
        for k, r in enumerate(rises):
            length = r / gain * n
            segs.append(("slope", cur, cur + length, r))
            cur += length
            if k < len(rises) - 1:
                segs.append(("flat", cur, cur + gap, 0))
                cur += gap
        segs.append(("flat", cur, cur + pocket, 0))
        a_lo, a_hi = -float(pocket), cur + pocket
        run = {"foot": foot, "u": (ux, uy), "p": (pxx, pyy), "w": width, "segs": segs, "a_lo": a_lo, "a_hi": a_hi,
               "value": value + (16 if mirror else 0), "rail": rail, "step": (-sx if mirror else sx, sy), "gain": gain, "norm": n}
        half = width / 2.0
        reach = half + rail
        corners = [(foot[0] + a * ux + b * pxx, foot[1] + a * uy + b * pyy) for a in (a_lo, a_hi) for b in (-reach, reach)]
        for yy in range(int(min(c[1] for c in corners)) - 1, int(max(c[1] for c in corners)) + 2):
            for xx in range(int(min(c[0] for c in corners)) - 1, int(max(c[0] for c in corners)) + 2):
                if not self.inside(xx, yy):
                    continue
                a, b = self.axial(run, xx, yy)
                if not (a_lo <= a < a_hi):
                    continue
                ab = abs(b)
                if ab >= reach:
                    continue
                self.areas[yy][xx] = 0
                self.nobattle[yy][xx] = 1
                if ab >= half:                    # the balustrade: closed
                    color = t["stone_light"] if ab < half + 2 else (t["stone_dark"] if ab >= reach - 2 else t["stone"])
                    self.put(xx, yy, color)
                    self.floor[yy][xx] = 0
                    continue
                seg = next(sg for sg in segs if sg[1] <= a < sg[2])
                self.stairmask[yy][xx] = 1
                if seg[0] == "slope":
                    k = int(a - seg[1]) % 8       # a tread: 6 px of light stone and 2 px of shadow, across the band
                    color = t["stone_dark"] if ab >= half - 2 else (t["stone_light"] if k < 6 else t["stone_dark"])
                    self.floor[yy][xx] = run["value"]
                else:
                    n2 = noise(xx, yy, self.seed + 41)
                    color = t["stone_dark"] if ab >= half - 2 else (t["path_light"] if n2 % 7 == 0 else t["path"])
                    self.floor[yy][xx] = 1
                self.put(xx, yy, color)
        self.runs.append(run)
        return run

    @staticmethod
    def axial(run, x, y):
        """(a, b) of the centre of pixel (x, y) in the frame of a slope run: a along its axis from the foot, b across it."""
        dx, dy = x + 0.5 - run["foot"][0], y + 0.5 - run["foot"][1]
        return dx * run["u"][0] + dy * run["u"][1], dx * run["p"][0] + dy * run["p"][1]

    def open_at(self, x, y, r=10):
        """True when every pixel within r px of (x, y) is walkable: a place for a character, a tree or a spot."""
        return all(self.floor[yy][xx] for yy in range(y - r, y + r + 1) for xx in range(x - r, x + r + 1) if self.inside(xx, yy))

    # --- the rules of the originals, checked (docs/modding/map-rules.md). Each check raises SystemExit with the place that breaks it.
    def fail(self, text):
        raise SystemExit("%s: %s" % (self.name, text))

    def check_runs(self):
        """Slope runs (rules 1.1 to 1.5, 2.1, 7.1): heights, size, the slope band alone on its value, both ends flat over the full
        width, both long sides closed (no curb, no walkable ground), the walk along the axis climbs what was designed, and the
        picture is the band."""
        done = 0
        for run in self.runs:
            half, rail, ux, uy = run["w"] / 2.0, run["rail"], run["u"][0], run["u"][1]
            if not 36 <= run["w"] <= 53:
                self.fail("a slope band is %d px wide (the originals: 36-53)" % run["w"])
            for kind, lo, hi, rise in run["segs"]:
                if kind != "slope":
                    continue
                if rise % 16 or not 16 <= rise <= 128:
                    self.fail("a slope rises %d px (multiples of 16, 16 to 128)" % rise)
                if not 2.05 <= (hi - lo) / rise <= 2.95:
                    self.fail("a slope %d px long for %d px of rise (the originals: about 2.1 to 2.9 times)" % (hi - lo, rise))
                angle = math.degrees(math.atan2(-uy, abs(ux)))
                if not 30 <= angle <= 55:
                    self.fail("the axis of a slope is at %d degrees (the originals: 30-55)" % angle)
                # the walk: press north-east along the band, frame by frame, with probes at the sides
                px, py = run["foot"][0] + (lo + 1) * ux, run["foot"][1] + (lo + 1) * uy
                height, frames = 0.0, 0
                while True:
                    a, b = self.axial(run, int(px), int(py))
                    if a >= hi:
                        break
                    if frames > 400:
                        self.fail("a slope is never left walking along it")
                    for ddx, ddy in ((0, 0), (7, 0), (-7, 0), (0, 4), (0, -4)):
                        if self.floor[int(py) + ddy][int(px) + ddx] == 0:
                            self.fail("walking along a slope hits a closed cell at (%d, %d)" % (px + ddx, py + ddy))
                    if self.floor[int(py)][int(px)] != run["value"]:
                        self.fail("walking along a slope leaves its band at (%d, %d)" % (px, py))
                    px, py, frames = px + run["step"][0], py + run["step"][1], frames + 1
                    height += run["gain"]
                if abs(height - rise) > 3:
                    self.fail("walking a slope climbs %.1f px, designed %d" % (height, rise))
            # every pixel of the band: neighbours are closed, or the flat end of the run (never flat on the sides)
            for yy in range(self.h):
                for xx in range(self.w):
                    v = self.floor[yy][xx]
                    if v != run["value"]:
                        continue
                    a, b = self.axial(run, xx, yy)
                    if abs(b) >= half + 1.5 or not run["a_lo"] - 1.5 <= a < run["a_hi"] + 1.5:
                        continue                          # another run's pixel
                    for ddx, ddy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        nx, ny = xx + ddx, yy + ddy
                        nv = self.floor[ny][nx] if self.inside(nx, ny) else 0
                        if nv in (0, v):
                            continue
                        na, nb = self.axial(run, nx, ny)
                        if nv == 1 and abs(nb) < half + 0.01 and not any(sg[0] == "slope" and sg[1] <= na < sg[2] for sg in run["segs"]):
                            continue                      # the flat end (or a landing), across the full width
                        self.fail("a slope pixel (%d, %d) touches walkable ground at its side (%d, %d)" % (xx, yy, nx, ny))
            # the far ends of the run open onto flat ground over the full width; the rails are closed over their whole length
            for a in (run["a_lo"] - 3, run["a_hi"] + 3):
                for k in range(-int(half) + 2, int(half) - 1, 2):
                    x, y = int(run["foot"][0] + a * ux + k * run["p"][0]), int(run["foot"][1] + a * uy + k * run["p"][1])
                    if self.floor[y][x] != 1:
                        self.fail("a run does not open onto flat ground over its full width at (%d, %d)" % (x, y))
            for a in range(int(run["a_lo"]) + 2, int(run["a_hi"]) - 2, 4):
                for k in range(int(half) + 2, int(half + rail) - 1, 3):
                    for sign in (-1, 1):
                        x, y = int(run["foot"][0] + a * ux + sign * k * run["p"][0]), int(run["foot"][1] + a * uy + sign * k * run["p"][1])
                        if self.floor[y][x] != 0:
                            self.fail("the side of a run is walkable at (%d, %d)" % (x, y))
            # the picture is the band: every slope pixel of the floor is stone-step art, and the art's pixels are the band or a landing
            done += 1
        for yy in range(self.h):
            for xx in range(self.w):
                v = self.floor[yy][xx]
                if (2 <= v <= 7 or 18 <= v <= 23) and not self.stairmask[yy][xx]:
                    self.fail("a slope value at (%d, %d) has no steps drawn" % (xx, yy))
        return done

    def check_walls(self, min_x=17, min_y=9, span_x=15, span_y=12):
        """Rule 6.1: no straight wall thinner than 17 px across (x) or 9 px (y) between walkable ground. A thin run only counts
        when it extends: the 5 probes of a runner are 14 px apart, so a short run at the tip of a lake or a rock is not crossable."""
        w, h = self.w, self.h
        thin_h = [bytearray(w) for _ in range(h)]
        thin_v = [bytearray(w) for _ in range(h)]
        for y in range(h):
            row = self.floor[y]
            x = 0
            while x < w:
                if row[x] == 0 and x > 0 and row[x - 1]:
                    e = x
                    while e < w and row[e] == 0:
                        e += 1
                    if e < w and e - x < min_x:
                        for k in range(x, e):
                            thin_h[y][k] = 1
                    x = e
                else:
                    x += 1
        for x in range(w):
            y = 0
            while y < h:
                if self.floor[y][x] == 0 and y > 0 and self.floor[y - 1][x]:
                    e = y
                    while e < h and self.floor[e][x] == 0:
                        e += 1
                    if e < h and e - y < min_y:
                        for k in range(y, e):
                            thin_v[k][x] = 1
                    y = e
                else:
                    y += 1
        for grid, axis, span, label in ((thin_h, 1, span_y, "thinner than %d px in x" % min_x), (thin_v, 0, span_x, "thinner than %d px in y" % min_y)):
            seen = set()
            for y in range(h):
                for x in range(w):
                    if not grid[y][x] or (x, y) in seen:
                        continue
                    comp, todo = [(x, y)], [(x, y)]
                    seen.add((x, y))
                    while todo:
                        cx, cy = todo.pop()
                        for ddx, ddy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                            nx, ny = cx + ddx, cy + ddy
                            if 0 <= nx < w and 0 <= ny < h and grid[ny][nx] and (nx, ny) not in seen:
                                seen.add((nx, ny))
                                comp.append((nx, ny))
                                todo.append((nx, ny))
                    ext = max(p[axis] for p in comp) - min(p[axis] for p in comp) + 1
                    if ext >= span:
                        self.fail("a wall %s between walkable ground near (%d, %d), over %d px" % (label, x, y, ext))
        return True

    def make_areas(self, zone, safe):
        """Area 1 on every walkable pixel inside `zone` = (x, y, w, h) that is not in a `safe` rectangle; area 2 stays
        where tall grass was drawn (and was not paved over); safe rectangles and closed pixels have none."""
        zx, zy, zw, zh = zone
        for y in range(self.h):
            for x in range(self.w):
                if not self.floor[y][x] or not (zx <= x < zx + zw and zy <= y < zy + zh):
                    self.areas[y][x] = 0
                elif self.areas[y][x] != 2:
                    self.areas[y][x] = 1
                if self.nobattle[y][x] or any(sx <= x < sx + sw and sy <= y < sy + sh for sx, sy, sw, sh in safe):
                    self.areas[y][x] = 0

    # --- checks and output
    B = 8  # the blocks of the walk check are 8 px: a slanted band would not fit in 16 px blocks

    def flood(self, start, links=()):
        """The 8 px blocks (all 64 pixels walkable) reached on foot from `start`. `links` = (a, b) rectangles joined by a ladder:
        touching one, the player is also at the other (the climb-up goes a to b, the climb-down b to a)."""
        B = self.B
        cw, ch = self.w // B, self.h // B
        open_ = [[all(self.floor[cy * B + j][cx * B + i] for j in range(B) for i in range(B)) for cx in range(cw)] for cy in range(ch)]
        sx, sy = start[0] // B, start[1] // B
        if not open_[sy][sx]:
            self.fail("the start (%d, %d) is not on a walkable cell" % (start[0], start[1]))
        seen = {(sx, sy)}
        todo = [(sx, sy)]
        while True:
            while todo:
                cx, cy = todo.pop()
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = cx + dx, cy + dy
                    if 0 <= nx < cw and 0 <= ny < ch and open_[ny][nx] and (nx, ny) not in seen:
                        seen.add((nx, ny))
                        todo.append((nx, ny))
            for a, b in links:
                for p, q in ((a, b), (b, a)):
                    if self.touches(seen, p) and not self.touches(seen, q):
                        cell = ((q[0] + q[2] // 2) // B, (q[1] + q[3] // 2) // B)
                        if open_[cell[1]][cell[0]]:
                            seen.add(cell)
                            todo.append(cell)
            if not todo:
                return seen

    def touches(self, seen, r):
        x, y, w, h = r
        return any(((x + i) // self.B, (y + j) // self.B) in seen for j in range(0, h, 4) for i in range(0, w, 4))

    def reach(self, start, targets, links=(), cut=None):
        """Every target rectangle can be reached on foot from the start (ladders counted), both battle areas are, and what is in
        `cut` (label -> why) cannot be reached WITHOUT the ladders: the cliff really separates the levels."""
        seen = self.flood(start, links)
        for label, r in targets.items():
            if not self.touches(seen, r):
                self.fail("%s cannot be reached on foot from the start" % label)
        B = self.B
        for aid in (1, 2):
            if not any(self.areas[cy * B + 4][cx * B + 4] == aid for cx, cy in seen):
                self.fail("battle area %d cannot be reached on foot" % aid)
        if cut:
            plain = self.flood(start)
            for label, why in cut.items():
                if self.touches(plain, targets[label]):
                    self.fail("%s: %s" % (label, why))
        self.report.append("reach: start to %d targets, both battle areas%s" % (len(targets), ", the levels split without the ladder" if cut else ""))
        return len(seen)

    def check_open(self, things):
        """Rule 7.1: characters and kick trees stand on open floor (10 px all around)."""
        for label, (x, y) in things:
            if not self.open_at(x, y, 10):
                self.fail("%s at (%d, %d) is not on open floor" % (label, x, y))
        self.report.append("open floor under %d characters and kick trees" % len(things))

    def compose(self, outdir):
        """The picture: `backgroundParts` of stage 330's materials, cut by masks made here (our numbers). A grass window is
        repeated over the whole map first; every other material then covers its own cells: whole cells in blocks with
        `repeat`, cells it only partly covers with a mask of that cell. Returns the list of parts."""
        parts, masks = [], {}
        for name in os.listdir(outdir):
            if name.startswith("m-") and name.endswith(".png"):
                os.remove(os.path.join(outdir, name))
        for mi, material in enumerate(MATERIALS):
            wx, wy, size = WINDOWS[material]
            if self.w % size or self.h % size:
                raise SystemExit("the map size is not a multiple of the %s window (%d px)" % (material, size))
            cols, rows = self.w // size, self.h // size
            kinds = [[None] * cols for _ in range(rows)]   # None: nothing, "": the whole cell, else the name of its mask
            for cy in range(rows):
                for cx in range(cols):
                    x0, y0 = cx * size, cy * size
                    count = size * size if material == "grass" else sum(row[x0:x0 + size].count(mi) for row in self.canvas[y0:y0 + size])
                    if count == 0:
                        continue
                    if count == size * size:
                        kinds[cy][cx] = ""
                        continue
                    mask = bytearray()
                    for row in self.canvas[y0:y0 + size]:
                        mask += bytes(1 if v == mi else 0 for v in row[x0:x0 + size])
                    key = "m-%s-%s.png" % (material, hashlib.sha1(bytes(mask)).hexdigest()[:8])
                    masks[key] = (size, size, [mask[r * size:(r + 1) * size] for r in range(size)])
                    kinds[cy][cx] = key
            # cells with the same look (whole, or the same mask) side by side are one part with `repeat`: a row of equal cells,
            # then rows of the same run stacked; the mask repeats with the part, so a straight edge is one part too
            runs = {}
            for cy in range(rows):
                cx = 0
                while cx < cols:
                    k = kinds[cy][cx]
                    if k is None:
                        cx += 1
                        continue
                    e = cx
                    while e + 1 < cols and kinds[cy][e + 1] == k:
                        e += 1
                    runs.setdefault((cx, e, k), []).append(cy)
                    cx = e + 1
            for (c0, c1, k), ys in sorted(runs.items(), key=lambda kv: (kv[1][0], kv[0][0])):
                ys.sort()
                start = 0
                while start < len(ys):
                    end = start
                    while end + 1 < len(ys) and ys[end + 1] == ys[end] + 1:
                        end += 1
                    nx, ny = c1 - c0 + 1, ys[end] - ys[start] + 1
                    part = {"stage": SOURCE_STAGE, "from": [wx, wy, size, size], "to": [c0 * size, ys[start] * size]}
                    if k:
                        part["mask"] = k
                    if nx > 1 or ny > 1:
                        part["repeat"] = [nx, ny]
                    parts.append(part)
                    start = end + 1
        for material, pts in getattr(self, "own_areas", []):
            parts.extend(self.own_material_parts(material, pts, masks))
        for ex in getattr(self, "extra_parts", []):
            mh, mw = len(ex["mask"]), len(ex["mask"][0])
            key = "m-%s-%s.png" % (ex.get("name", "ladder"), hashlib.sha1(b"".join(bytes(r) for r in ex["mask"])).hexdigest()[:8])
            masks[key] = (mw, mh, ex["mask"])
            parts.append({"stage": SOURCE_STAGE, "from": ex["from"], "to": ex["to"], "mask": key})
        # list order is the drawing order: the grass base first (it is the first material), then the others
        for key, (cw, ch, rows_) in masks.items():
            write_png(os.path.join(outdir, key), cw, ch, rows_, [(0, 0, 0), (255, 255, 255)])
        self.part_stats = None
        return parts

    def own_area(self, material, pts):
        """Paint the polygon `pts` with a material of THIS mod (OWN_MATERIALS, materials/<name>.png), drawn over the stage-330 materials by
        `compose`. The floor is not touched: the check below makes sure it is flat and walkable everywhere under the shape, so what you see
        is still where you can walk."""
        covered = bytearray(self.w * self.h)

        def fn(x, y):
            covered[y * self.w + x] = 1
            if self.floor[y][x] != OWN_MATERIALS[material]["floor"]:
                self.fail("the %s area covers floor value %d at (%d, %d)" % (material, self.floor[y][x], x, y))
        self.fill(pts, fn)
        if not hasattr(self, "own_areas"):
            self.own_areas = []
        self.own_areas.append((material, pts))
        self.report.append("the %s area of this mod's own material is on floor %d only" % (material, OWN_MATERIALS[material]["floor"]))

    def own_material_parts(self, material, pts, masks):
        """`backgroundParts` of one own material over the polygon: a cell the shape covers whole is a plain block (`repeat` along a row), a cell
        it covers in part carries a mask (a PNG of that cell, 1 where the material shows) cut from the shape's own numbers (an isometric
        diamond or band, never a square patch). Masks go to `masks` (written next to the stage's other masks)."""
        size = OWN_MATERIALS[material]["size"]
        inside = [bytearray(self.w) for _ in range(self.h)]

        def fn(x, y):
            inside[y][x] = 1
        self.fill(pts, fn)
        out = []
        for cy in range(self.h // size):
            run = None     # [first cell, count] of equal whole cells
            for cx in range(self.w // size + 1):
                kind = None
                if cx < self.w // size:
                    rows_ = [bytes(inside[y][cx * size:(cx + 1) * size]) for y in range(cy * size, (cy + 1) * size)]
                    n = sum(sum(r) for r in rows_)
                    if n == size * size:
                        kind = ""
                    elif n:
                        key = "m-%s-%s.png" % (material, hashlib.sha1(b"".join(rows_)).hexdigest()[:8])
                        masks[key] = (size, size, rows_)
                        kind = key
                if run is not None and kind == "":
                    run[1] += 1
                    continue
                if run is not None:
                    part = {"material": "%s:%s" % (NAME, material), "to": [run[0] * size, cy * size]}
                    if run[1] > 1:
                        part["repeat"] = [run[1], 1]
                    out.append(part)
                    run = None
                if kind == "":
                    run = [cx, 1]
                elif kind:
                    out.append({"material": "%s:%s" % (NAME, material), "to": [cx * size, cy * size], "mask": kind})
        return out

    def save(self, outdir):
        os.makedirs(outdir, exist_ok=True)
        # the picture itself is only a plain colour: every pixel is covered by a part (compose)
        write_png(os.path.join(outdir, "background.png"), self.w, self.h, [bytes(self.w)] * self.h, [(16, 32, 64)])
        self.parts = self.compose(outdir)
        # floor.png: the index of a pixel is the cell's value (0 closed, 1 flat, 2-7 slopes, 16 + n mirrored); the colours are for people
        floor_colors = [(0, 0, 0), (255, 255, 255)] + [(255, 200 - 20 * k, 40 + 25 * k) for k in range(6)] + [(90, 90, 90)] * 8 + [(40, 120, 255)] + [(40, 120 - 10 * k, 255 - 25 * k) for k in range(8)]
        write_png(os.path.join(outdir, "floor.png"), self.w, self.h, self.floor, floor_colors[:24])
        write_png(os.path.join(outdir, "areas.png"), self.w, self.h, self.areas, [(0, 0, 0), (90, 200, 90), (30, 110, 30)])


# ---------------------------------------------------------------------------------------------- own material and emote (W23)
# One material and one emote drawn here from our own numbers (no game art): `materials/clay.png` (+ .json), a packed clay of the plaza around
# the start point, and `emotes/heart/` (two frames of a heart over the player when the ranger pays). The stage paints the clay with
# `backgroundParts` {"material": "training-field:clay", ...} cut to an isometric diamond by masks made in `own_material_parts`.
OWN_MATERIALS = {"clay": {"floor": 1, "size": 64, "category": "dirt",
                          "about": "Packed reddish clay of the start plaza, drawn by tools/make_stages.py from its own numbers (noise and pebbles); flat, walkable floor."}}
CLAY_PALETTE = [(150, 92, 58), (160, 100, 64), (141, 85, 53), (170, 110, 72), (129, 77, 48), (182, 122, 82), (112, 66, 42), (196, 140, 98), (98, 58, 38)]


def clay_pixels():
    """64 x 64 tile that repeats with no seam: the noise is read at coordinates wrapped to the tile and every pebble is wrapped too."""
    n = 64
    px = [bytearray(n) for _ in range(n)]
    for y in range(n):
        for x in range(n):
            v = noise(x, y, 11) & 0xFF
            px[y][x] = 0 if v < 96 else 1 if v < 150 else 2 if v < 200 else 3 if v < 236 else 4
    # fine cracks: a few short wavering dark lines
    for k in range(7):
        x, y = noise(k, 1, 21) % n, noise(k, 2, 21) % n
        for step in range(8 + noise(k, 3, 21) % 10):
            px[y % n][x % n] = 6
            x += 1 if noise(k, step, 22) & 1 else 0
            y += 1 if noise(k, step, 23) % 3 else 0
    # pebbles: a light 3 x 2 stone with a dark shadow underneath
    for k in range(11):
        x, y = noise(k, 5, 31) % n, noise(k, 6, 31) % n
        for dx, dy, c in ((0, 0, 7), (1, 0, 7), (2, 0, 5), (0, 1, 5), (1, 1, 5), (2, 1, 3), (0, 2, 8), (1, 2, 8), (2, 2, 8)):
            px[(y + dy) % n][(x + dx) % n] = c
    return n, px


def write_own_material(base):
    os.makedirs(os.path.join(base, "materials"), exist_ok=True)
    n, px = clay_pixels()
    write_png(os.path.join(base, "materials", "clay.png"), n, n, px, CLAY_PALETTE)
    m = OWN_MATERIALS["clay"]
    with open(os.path.join(base, "materials", "clay.json"), "w", encoding="utf-8") as f:
        json.dump({"floor": m["floor"], "category": m["category"], "about": m["about"]}, f, indent=2, ensure_ascii=False)
        f.write("\n")


def heart_frame(scale):
    """A 24 x 24 heart (the implicit curve (x^2 + y^2 - 1)^3 - x^2 y^3 = 0) with a dark outline and a light shine, index 0 clear. The ink stays
    inside the balloon's safe area: columns 4 to 19, rows 3 to 19 (the game's icons' own ink, `docs/modding/README.md` 6.11)."""
    n = 24
    cx, cy = 11.5, 11.2
    solid = [[False] * n for _ in range(n)]
    for y in range(n):
        for x in range(n):
            u, v = (x - cx) / scale, -(y - cy) / scale
            solid[y][x] = (u * u + v * v - 1) ** 3 - u * u * v ** 3 < 0
    rows = [bytearray(n) for _ in range(n)]
    for y in range(n):
        for x in range(n):
            if not solid[y][x]:
                continue
            edge = any(not (0 <= x + dx < n and 0 <= y + dy < n and solid[y + dy][x + dx]) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
            rows[y][x] = 1 if edge else 2
    # the shine: a short light stroke on the upper left lobe
    ys = [y for y in range(n) if any(rows[y])]
    xs = [x for x in range(n) if any(rows[y][x] for y in range(n))]
    sx, sy = xs[0] + 3, ys[0] + 3
    for dx, dy in ((0, 1), (0, 2), (1, 0), (1, 1), (2, 0)):
        if rows[sy + dy][sx + dx] == 2:
            rows[sy + dy][sx + dx] = 3
    if not (4 <= xs[0] and xs[-1] <= 19 and 3 <= ys[0] and ys[-1] <= 19):
        raise SystemExit("the heart's ink (cols %d-%d, rows %d-%d) is outside the safe area (cols 4-19, rows 3-19)" % (xs[0], xs[-1], ys[0], ys[-1]))
    return rows


HEART_PALETTE = [(0, 0, 0), (122, 16, 40), (226, 40, 70), (255, 170, 190)]


def write_heart(base):
    folder = os.path.join(base, "emotes", "heart")
    os.makedirs(folder, exist_ok=True)
    for k, scale in enumerate((5.9, 7.0)):    # a heart and a slightly bigger one: the balloon beats
        write_png(os.path.join(folder, "%d.png" % k), 24, 24, heart_frame(scale), HEART_PALETTE, trns=b"\x00")
    with open(os.path.join(folder, "emote.json"), "w", encoding="utf-8") as f:
        json.dump({"format": "emote-v1", "name": {"eng": "heart", "es-419": "corazón"}, "frames": ["0.png", "1.png"], "time": [18, 18]}, f, indent=2, ensure_ascii=False)
        f.write("\n")


# ---------------------------------------------------------------------------------------------- the sign sprite (docs/stages.md section 11, S9)
SIGN_W, SIGN_H = 32, 40
SIGN_PALETTE = [(0, 0, 0), (48, 30, 18), (94, 58, 30), (150, 98, 52), (196, 142, 80), (226, 188, 120), (62, 44, 32), (40, 74, 36), (74, 124, 52)]


def sign_pixels():
    """A wooden signpost: a post, a board of three planks with nails and a few dark strokes that look like writing, and a tuft of grass at its foot.
    Palette index 0 is transparent; 1 outline, 2 dark wood, 3 wood, 4 light wood, 5 highlight, 6 writing, 7 and 8 grass."""
    px = [[0] * SIGN_W for _ in range(SIGN_H)]

    def put(x, y, c):
        if 0 <= x < SIGN_W and 0 <= y < SIGN_H:
            px[y][x] = c

    def fill(x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                put(x, y, c)

    # the post (with an outline), standing from the board down to the ground
    fill(13, 19, 18, 36, 1)
    fill(14, 19, 17, 36, 3)
    fill(14, 19, 14, 36, 4)
    fill(17, 19, 17, 36, 2)
    # the board: 26 x 16, corners cut, three planks
    fill(3, 3, 28, 18, 1)
    for x, y in ((3, 3), (28, 3), (3, 18), (28, 18)):
        put(x, y, 0)
    for plank, (y0, y1) in enumerate(((4, 7), (8, 12), (13, 17))):
        fill(4, y0, 27, y1, 3)
        fill(4, y0, 27, y0, 5 if plank == 0 else 4)
        fill(4, y1, 27, y1, 2)
    for x in (5, 26):  # the nails
        for y in (5, 10, 15):
            put(x, y, 1)
    # the writing: short dark strokes on the two lower planks, and a small arrow-like mark on the top one
    for y, spans in ((9, ((7, 14), (17, 24))), (11, ((7, 11), (14, 24))), (14, ((7, 16), (19, 24))), (16, ((7, 12), (15, 20)))):
        for a, b in spans:
            fill(a, y, b, y, 6)
    fill(9, 5, 22, 5, 6)
    put(22, 4, 6)
    put(22, 6, 6)
    # a tuft of grass and a little shadow at the foot
    fill(9, 37, 22, 37, 1)
    for x in range(10, 22):
        put(x, 37, 2)
    for x, h, c in ((10, 3, 7), (12, 4, 8), (14, 2, 7), (17, 2, 7), (19, 4, 8), (21, 3, 7)):
        for y in range(36 - h + 1, 37):
            put(x, y, c)
    fill(12, 38, 19, 38, 1)
    return px


def write_sign(base):
    """mods/training-field/sprites/sign/: one frame and a sprite.json (sprite-v1). Every set plays the same still animation, in all five direction slots."""
    folder = os.path.join(base, "sprites", "sign")
    os.makedirs(folder, exist_ok=True)
    px = sign_pixels()
    rows = [bytes(r) for r in px]

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + r for r in rows)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", SIGN_W, SIGN_H, 8, 3, 0, 0, 0))
    png += chunk(b"PLTE", b"".join(bytes(c) for c in SIGN_PALETTE)) + chunk(b"tRNS", b"\x00")
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(os.path.join(folder, "000.png"), "wb") as f:
        f.write(png)
    doc = {
        "format": "sprite-v1",
        "source": "original (tools/make_stages.py)",
        "set_table": -1,
        "frames": [{"id": 0, "image": "000.png", "w": SIGN_W, "h": SIGN_H}],
        "animations": [{"id": 1, "loop": True, "ticks": 60, "steps": [{"frame": 0, "time": 60, "x": -SIGN_W // 2, "y": -(SIGN_H - 4)}]}],
        "sets": [{"id": i, "animations": [1, 1, 1, 1, 1]} for i in (1, 4, 5, 6, 7)],
        "directions": [{"dir": d, "slot": min(d, 4) if d <= 4 else 8 - d, "flip": d > 4} for d in range(8)],
        # 32 px, the width the game gives its own sign (an actor: FIELDSTG_actorWidths[63] = 0x20, wstag331.c "actor13"): the box a
        # signpost is read in is half this wide and a quarter this tall, so a narrower one is only found from beside it
        "actor_width": 32,
        "notes": "A wooden signpost, original art generated by tools/make_stages.py (nothing comes from the game disc).",
    }
    with open(os.path.join(folder, "sprite.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")


# ---------------------------------------------------------------------------------------------- the isometric layout
# The game is isometric: the ground is drawn on a 2:1 lattice. `P(u, v)` maps a point of the lattice to the screen: u runs south-east
# (2 px right per 1 px down), v runs south-west. Terraces are iso rhombuses (parallelograms of u and v ranges) whose cliff faces hang
# below the two FRONT edges (the south-west one and the south-east one); the back edges touch the water, which is closed, so they
# show no face. A drop or a climb is a strip of triggers.png cells laid along the south-west edge, as in the originals.
# The cast of a gauge slot is a vector added to the player's tile (actor.c FIELDSTG_startActorGauge: pos = tile + (arg, x)); the slot's
# facing is the direction of the strip's cells. Stage 330's own ten gauge slots show the sign of the vector follows the facing (0 south
# (0,+48), 1 south-west (-32,+40), 2 west (-80,+16), 3 north-west (-64,-24), 4 north (0,-40), 5 north-east (+96,-16), 7 south-east (+48,+40)),
# so the four iso facings of a 2:1 lattice cast along their own axis: fish_vector() gives k px along it, k chosen so the cast lands in the middle of the water
# for a player anywhere across the strip.
def fish_vector(facing, k):
    """The cast of a strip facing 1, 3, 5 or 7: k px along that facing's lattice axis (the 2:1 slope of the iso lattice)."""
    return {1: (-k, k // 2), 5: (k, -k // 2), 7: (k, k // 2), 3: (-k, -k // 2)}[facing]
EXIT_MIN_PX = 1500       # an exit zone is at least this many walkable px (L96: the original 48 x 24 was too small to hit)
FISH_MIN_PX = 330        # map-rules.md 4.1: no gauge strip of the originals has fewer walkable px
NEAR = lambda a, b: min((a - b) % 8, (b - a) % 8) <= 1    # FIELDSTG_nearDirs: two directions at most 45 degrees apart


class IsoStage(Stage):
    # the step of walking north-east on a slope cell (FIELDSTG_dirVectors, map-rules.md section 1) and on flat ground, in px per frame
    NE_STEP = {5: (2.45, -2.84), 6: (2.35, -2.98)}
    NE_FLAT = (2.83, -1.41)
    B = 8  # the blocks of the walk check are 8 px: a slanted band would not fit in 16 px blocks

    def __init__(self, name, w, h, origin):
        Stage.__init__(self, name, w, h, LOWER, 1)
        self.ox, self.oy = origin
        self.canvas = [bytearray([MATERIALS.index("water")]) * w for _ in range(h)]
        self.floor = [bytearray(w) for _ in range(h)]
        self.trig = [bytearray(w) for _ in range(h)]
        self.extra_parts = []     # parts with an own mask drawn over the materials (the ladder)
        self.slotdefs = []        # stage.json "slots", in order: the index of a slot is the number its trigger cells carry
        self.levels = {}          # name -> (u0, u1, v0, v1, face): the terraces, for the strips
        self.gauges = []          # the fishing strips: id, slot index, facing, walkable px
        self.exits = []           # (id, rect) of the exit zones

    # --- geometry
    def P(self, u, v):
        return (self.ox + u - v, self.oy + (u + v) / 2.0)

    def fill(self, pts, fn):
        """Call fn(x, y) for every pixel whose centre is inside the polygon `pts` (even-odd)."""
        ys = [p[1] for p in pts]
        for y in range(max(0, int(math.floor(min(ys)))), min(self.h, int(math.ceil(max(ys))) + 1)):
            cy, xs = y + 0.5, []
            for i in range(len(pts)):
                (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % len(pts)]
                if (y0 <= cy < y1) or (y1 <= cy < y0):
                    xs.append(x0 + (cy - y0) * (x1 - x0) / (y1 - y0))
            xs.sort()
            for k in range(0, len(xs) - 1, 2):
                for x in range(max(0, int(math.ceil(xs[k] - 0.5))), min(self.w, int(math.ceil(xs[k + 1] - 0.5)))):
                    fn(x, y)

    def rhomb(self, u0, u1, v0, v1):
        return [self.P(u0, v0), self.P(u1, v0), self.P(u1, v1), self.P(u0, v1)]

    def paint(self, pts, material, floor=None, area=None):
        m = MATERIALS.index(material)

        def fn(x, y):
            self.canvas[y][x] = m
            if floor is not None:
                self.floor[y][x] = floor
            if area is not None:
                self.areas[y][x] = area
        self.fill(pts, fn)

    # --- terraces
    def level(self, name, u0, u1, v0, v1, face, top="grass"):
        """A flat top (the rhombus u0..u1 x v0..v1) with its two front faces, `face` px tall, hanging under the south-west edge and
        the south-east edge: packed earth, closed. The top is open floor."""
        n, e, s, w = self.P(u0, v0), self.P(u1, v0), self.P(u1, v1), self.P(u0, v1)
        for a, b in ((w, s), (s, e)):
            self.paint([a, b, (b[0], b[1] + face), (a[0], a[1] + face)], "earth", floor=0, area=0)
        self.paint([n, e, s, w], top, floor=1)
        self.levels[name] = (u0, u1, v0, v1, face)

    def edge_y(self, name, x):
        """y of the south-west edge of a level at screen x."""
        u0, u1, v0, v1, face = self.levels[name]
        wx, wy = self.P(u0, v1)
        return wy + (x - wx) / 2.0

    def face_rows(self, name, x):
        """(top, foot) rows of the face of level `name` at column x: the first closed row under the edge and the first open row after it."""
        y = max(0, int(self.edge_y(name, x + 0.5)) - 12)
        while self.floor[y][x] != 0:
            y += 1
        top = y
        while self.floor[y][x] == 0:
            y += 1
        return top, y

    def strip(self, name, kind, xc, wide, thick, cell, below=False):
        """Trigger cells `cell` (direction << 5 | slot) in a band `thick` px tall along the south-west edge of level `name` over
        the columns xc - wide/2 .. xc + wide/2: above the edge (on the top), or below the foot of the face. Returns the rectangle
        that bounds it."""
        x0, x1 = int(xc - wide // 2), int(xc + wide // 2)
        ys = []
        for x in range(x0, x1):
            ftop, ffoot = self.face_rows(name, x)
            top = ffoot if below else ftop - thick
            for y in range(top, top + thick):
                if self.floor[y][x] != 1:
                    self.fail("the %s strip of %s is not on flat floor at (%d, %d)" % (kind, name, x, y))
                self.trig[y][x] = cell
                self.areas[y][x] = 0
                self.nobattle[y][x] = 1
                ys.append(y)
        # a margin of no battles around it
        for y in range(min(ys) - 8, max(ys) + 9):
            for x in range(x0 - 8, x1 + 8):
                if self.inside(x, y):
                    self.nobattle[y][x] = 1
        return (x0, min(ys), x1 - x0, max(ys) - min(ys) + 1)

    def drop(self, key, about, name, xc, arg, wide=56, thick=15):
        idx = len(self.slotdefs)
        face = self.levels[name][4]
        r = self.strip(name, "drop", xc, wide, thick, (1 << 5) | idx)
        self.slotdefs.append({"id": key, "about": about, "type": "drop", "arg": arg})
        self.mark_drop(name, xc, wide)
        return {"id": key, "arg": arg, "rect": r, "face": face}

    def mark_drop(self, name, xc, wide):
        """The marker the originals paint on a drop (a row of white-outlined pointed teeth, in the background art): measured on
        stages 355 (slot 4), 375 (5, 6), 395 (5) and 345 (1), the strip's bottom edge is the top of the wall and the teeth straddle
        that edge, about 6 px of them above it (on the lip) and 4 px on the face, following the edge. Teeth are 8 px wide, 10 tall."""
        for k in range(wide // 8):
            x0 = int(xc - wide // 2) + 8 * k
            for dy in range(10):
                tip = max(0, dy - 5)
                for dx in range(tip, 8 - tip):
                    edge = dx in (tip, 7 - tip) or dy in (0, 9) or (dy >= 5 and dx in (tip, tip + 1, 6 - tip, 7 - tip))
                    y = self.face_rows(name, x0 + dx)[0] - 6 + dy
                    self.canvas[y][x0 + dx] = MATERIALS.index("dirt" if edge else "earth")

    def climb(self, key, about_down, about_up, name, xc, arg, wide=48, thick=24):
        """A climb (map-rules.md 3.1; actor_control.c): the climb-down strip is on the top, flush above the south-west edge, 36 px
        wide and 18 tall; the climb-up strip is on the floor below, 16 px to the west, flush under the foot of the face. The game
        sets the player down at (x - 16, y + 24 + 16 x (arg - 1)) when climbing down and at (x + 16, y - 24 - 16 x (arg - 1))
        when climbing up, so the face must be 16 x arg + 1 px tall for both arrivals to fall inside the other strip."""
        i_down = len(self.slotdefs)
        top = self.strip(name, "climb-down", xc, wide, thick, (1 << 5) | i_down)
        cy_down = self.face_rows(name, xc)[0] - thick // 2
        self.slotdefs.append({"id": key + "-down", "about": about_down, "type": "climb-down", "arg": arg, "x": xc, "y": cy_down})
        i_up = len(self.slotdefs)
        bottom = self.strip(name, "climb-up", xc - 16, wide, thick, (5 << 5) | i_up, below=True)
        cy_up = self.face_rows(name, xc - 16)[1] + thick // 2
        self.slotdefs.append({"id": key + "-up", "about": about_up, "type": "climb-up", "arg": arg, "x": xc - 16, "y": cy_up})
        ux, uy = xc - 16 + 16, cy_up - 24 - 16 * (arg - 1)
        dx, dy = xc - 16, cy_down + 24 + 16 * (arg - 1)
        self.draw_ladder(name, xc - 8)
        if not (top[0] <= ux < top[0] + top[2] and self.trig[uy][ux] == (1 << 5 | i_down)):
            self.fail("climbing up ends at (%d, %d), outside the top strip" % (ux, uy))
        if self.trig[dy][dx] != (5 << 5 | i_up):
            self.fail("climbing down ends at (%d, %d), outside the bottom strip" % (dx, dy))
        return {"top": top, "bottom": bottom}

    def draw_ladder(self, name, xm):
        """The picture of a climb: a ladder over the face of `name`, 24 px wide and centred on column `xm`, from the lip to the foot. It is
        stage 330's own ladder (the one beside the climb of its stone platform: slots climb-up / climb-down, arg 5) by reference: one part
        with the window LADDER (24 x 80, a ladder whose rungs repeat every 8 px) cut by a mask of our own numbers, two rails and a rung every
        8 px, clipped to this face (rungs and the lip follow the 2:1 edge)."""
        wx, wy, ww, wh = LADDER
        left = xm - ww // 2
        rows = {x: self.face_rows(name, x) for x in range(left, left + ww)}
        y0 = min(t for t, f in rows.values())
        if max(f for t, f in rows.values()) - y0 > wh:
            self.fail("the ladder window (%d px tall) does not cover the face at columns %d..%d" % (wh, left, left + ww))
        mask = [bytearray(ww) for _ in range(wh)]
        for c in range(ww):
            top, foot = rows[left + c]
            rung = -2.0 + 0.5 * c                              # the rung that crosses this column, relative to the window (period 8; the phase of its copper pixels)
            for y in range(top, foot):
                r = y - y0
                near = (r - rung) % 8
                if c < 4 or c >= ww - 3 or 0 <= near < 2.0:
                    mask[r][c] = 1
        self.ladder = {"from": [wx, wy, ww, wh], "to": [left, y0], "mask": mask}
        self.extra_parts.append(self.ladder)

    def walkway(self, u0, u1, v_join, v_far, face=14, skip=6):  # v_join = the lattice line of the terrace rim it leaves
        """A causeway of sand over the sea, `u0..u1` wide, running along the lattice from the terrace at `v_join` to the map edge at
        `v_far` (the path that leaves the map: the exits of the two floors are its far ends, the original stages' convention).
        Its front side (u = u1) hangs a face of packed earth, closed; the top is flat open floor. Painted over what is there."""
        step = 1 if v_far > v_join else -1
        a, b = self.P(u1, v_join + step * skip), self.P(u1, v_far)
        self.paint([a, b, (b[0], b[1] + face), (a[0], a[1] + face)], "earth", floor=0, area=0)
        self.paint(self.rhomb(u0, u1, v_join - step * 60, v_far), "dirt", floor=1, area=0)

    def zone(self, u, v, w=96, h=48, core_w=48, core_h=20):
        """A rectangle centred on the lattice point (u, v), which must sit inside the map, and its centre (where a player arrives).
        The zone is wide (96 x 48, clamped to the map) so the whole end of the causeway changes the map, not a thin strip (owner, L96);
        the cells around the causeway it also covers are sea (closed), where nobody stands. Its core (48 x 20 around the centre)
        must be flat floor: the arrival spot and the walk into it."""
        cx, cy = self.P(u, v)
        cx, cy = int(round(cx)), int(round(cy))
        if not (0 <= cx < self.w and 0 <= cy < self.h):
            self.fail("an exit zone centre %s leaves the map" % ((cx, cy),))
        x0, y0 = max(0, cx - w // 2), max(0, cy - h // 2)
        x1, y1 = min(self.w, cx + w - w // 2), min(self.h, cy + h - h // 2)
        r = (x0, y0, x1 - x0, y1 - y0)
        for y in range(max(0, cy - core_h // 2), min(self.h, cy + core_h - core_h // 2)):
            for x in range(max(0, cx - core_w // 2), min(self.w, cx + core_w - core_w // 2)):
                if self.floor[y][x] != 1:
                    self.fail("the exit zone core around %s is not all flat floor (at %d, %d)" % ((cx, cy), x, y))
        return r, (cx, cy)

    def check_drops(self, drops):
        """Where the player lands (actor_control.c runDrop: x - 16, y + 16 x arg): open floor, for every cell of the strip."""
        for d in drops:
            idx = [i for i, s in enumerate(self.slotdefs) if s["id"] == d["id"]][0]
            n = 0
            for y in range(self.h):
                for x in range(self.w):
                    if self.trig[y][x] == ((1 << 5) | idx):
                        n += 1
                        if not self.inside(x - 16, y + 16 * d["arg"]) or self.floor[y + 16 * d["arg"]][x - 16] != 1:
                            self.fail("a player in drop %s at (%d, %d) lands at (%d, %d), not on flat floor" % (d["id"], x, y, x - 16, y + 16 * d["arg"]))
            if n < 330:
                self.fail("drop %s has only %d trigger cells" % (d["id"], n))
        self.report.append("%d drops: strips flush above the south-west edge, every landing on flat floor" % len(drops))

    # --- ground
    SHORE = 8   # px of closed sand between the water and the flat floor: the originals' gauge strips stand 8-10 px from it (map-rules.md 4.1)

    def pond(self, key_u0, u1, v0, v1):
        """A pond: a rhombus of water (closed) with a thin sand shore, on the iso lattice."""
        b = self.SHORE
        self.paint(self.rhomb(key_u0 - b, u1 + b, v0 - b, v1 + b), "dirt", floor=0, area=0)
        self.paint(self.rhomb(key_u0, u1, v0, v1), "water", floor=0, area=0)
        self.pond_box = (key_u0, u1, v0, v1)

    def tall(self, u0, u1, v0, v1):
        self.paint(self.rhomb(u0, u1, v0, v1), "dgrass", area=2)

    def sandpath(self, u0, u1, v0, v1):
        self.paint(self.rhomb(u0, u1, v0, v1), "dirt")

    def pad(self, u, v, size, area_rect=None):
        """A square pad of sand on the lattice (an exit)."""
        self.paint(self.rhomb(u, u + size, v, v + size), "dirt")
        cx, cy = self.P(u + size / 2.0, v + size / 2.0)
        return (int(cx) - 40, int(cy) - 20, 80, 40)    # an 80 x 40 px exit, centred on the pad (the pad's own rhombus is its core)

    def uv_of(self, x, y):
        """The lattice point (u, v) of the pixel centre (x, y): the inverse of P."""
        dx, dy = x + 0.5 - self.ox, y + 0.5 - self.oy
        return (dy + dx / 2.0, dy - dx / 2.0)

    def fish(self, key, about, facing, along, thick=24):
        """A fishing strip along a shore of the pond: a band `thick` px (in lattice units; 16-28 in the originals, a little more
        generous here) of flat floor that starts right at the pond's sand shore (8 px from the water) and runs along it over the lattice
        range `along` = (a, b), with its trigger cells facing the water. `facing` is 1 (the strip is on the pond's north-east... lower-v
        side: the player looks south-west, +v), 5 (higher-v side, looks north-east), 7 (lower-u side, looks south-east) or 3 (higher-u side,
        looks north-west). Every cell is flat floor and from every cell the cast lands on water. Returns the bounding rectangle."""
        u0, u1, v0, v1 = self.pond_box
        sh = self.SHORE
        lo, hi = along
        if facing == 1:
            ur, vr = (lo, hi), (v0 - sh - thick, v0 - sh)
        elif facing == 5:
            ur, vr = (lo, hi), (v1 + sh, v1 + sh + thick)
        elif facing == 7:
            ur, vr = (u0 - sh - thick, u0 - sh), (lo, hi)
        elif facing == 3:
            ur, vr = (u1 + sh, u1 + sh + thick), (lo, hi)
        else:
            self.fail("the fishing strip %s: facing %d is not one of the four iso facings" % (key, facing))
        idx = len(self.slotdefs)
        depth = (v1 - v0) if facing in (1, 5) else (u1 - u0)
        dx, dy = fish_vector(facing, int(sh + thick / 2.0 + depth / 2.0))
        xs, ys = [], []
        for y in range(self.h):
            for x in range(self.w):
                u, v = self.uv_of(x, y)
                if not (ur[0] <= u < ur[1] and vr[0] <= v < vr[1]):
                    continue
                if not self.inside(x, y) or self.floor[y][x] != 1:
                    self.fail("the fishing strip %s is not on flat floor at (%d, %d)" % (key, x, y))
                bx, by = x + dx, y + dy
                if not self.inside(bx, by) or self.floor[by][bx] != 0 or self.canvas[by][bx] != MATERIALS.index("water"):
                    self.fail("the cast of %s from (%d, %d) lands at (%d, %d), not on water" % (key, x, y, bx, by))
                self.trig[y][x] = (facing << 5) | idx
                self.areas[y][x] = 0
                xs.append(x)
                ys.append(y)
        n = len(xs)
        if n < FISH_MIN_PX:
            self.fail("the fishing strip %s has only %d walkable px (the originals' minimum is %d)" % (key, n, FISH_MIN_PX))
        for y in range(min(ys) - 12, max(ys) + 13):
            for x in range(min(xs) - 12, max(xs) + 13):
                if self.inside(x, y):
                    self.nobattle[y][x] = 1
        self.slotdefs.append({"id": key, "about": about, "type": "gauge", "arg": dx & 0xFFFF, "x": dy & 0xFFFF})
        self.gauges.append({"id": key, "idx": idx, "facing": facing, "px": n})
        return (min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1)

    def check_slots(self, start):
        """Every interactive slot is at least as big as the originals' and big enough to hit (owner, L96 and L100): an exit zone has
        EXIT_MIN_PX walkable px and does not hold the start; a drop, climb or fishing strip has the originals' minimum of cells
        (map-rules.md 3 and 4), all on flat floor (the strip builders fail otherwise) and facing the way the originals do. Reports the table."""
        count = {}
        for row in self.trig:
            for c in row:
                if c:
                    count[c] = count.get(c, 0) + 1
        lines = []
        for key, r in self.exits:
            n = sum(1 for y in range(r[1], r[1] + r[3]) for x in range(r[0], r[0] + r[2]) if self.floor[y][x] != 0)
            if n < EXIT_MIN_PX:
                self.fail("exit %s has only %d walkable px (minimum %d)" % (key, n, EXIT_MIN_PX))
            if start is not None and r[0] <= start[0] < r[0] + r[2] and r[1] <= start[1] < r[1] + r[3]:
                self.fail("the start %s is inside exit %s" % (start, key))
            lines.append("%s exit %dx%d, %d walkable px" % (key, r[2], r[3], n))
        mins = {"drop": 330, "climb-down": 36 * 18, "climb-up": 36 * 18, "gauge": FISH_MIN_PX}
        for i, sd in enumerate(self.slotdefs):
            if sd.get("type") in mins:
                cells = [(c >> 5, n) for c, n in count.items() if c & 31 == i]
                dirs = {d: n for d, n in cells}
                px = sum(dirs.values())
                if px < mins[sd["type"]]:
                    self.fail("slot %s has %d cells, the originals' minimum is %d" % (sd["id"], px, mins[sd["type"]]))
                lines.append("%s %s %d px facing %s" % (sd["id"], sd["type"], px, "/".join(str(d) for d in sorted(dirs))))
        self.report.append("slots: " + "; ".join(lines))

    def check_fish(self):
        """Every cell of every fishing strip carries its facing, and a player standing there who faces it (the game turns the player to the
        strip's direction on the press, but a slot fires only while the player faces near it) is accepted; none is smaller than the originals."""
        for g in self.gauges:
            cells = [(x, y) for y in range(self.h) for x in range(self.w) if self.trig[y][x] == ((g["facing"] << 5) | g["idx"])]
            if len(cells) != g["px"] or len(cells) < FISH_MIN_PX:
                self.fail("fishing strip %s: %d cells, expected %d (minimum %d)" % (g["id"], len(cells), g["px"], FISH_MIN_PX))
            for facing_of_player in (g["facing"], (g["facing"] + 1) % 8, (g["facing"] - 1) % 8):
                if not NEAR(g["facing"], facing_of_player):
                    self.fail("fishing strip %s does not accept a player facing %d" % (g["id"], facing_of_player))
        self.report.append("%d fishing strips (%s walkable px): flat floor, 8 px from the water, every cast lands on water, facing accepted by FIELDSTG_nearDirs" % (len(self.gauges), ", ".join(str(g["px"]) for g in self.gauges)))

    def exit_slot(self, key, about, rect_, facing=None, **dest):
        self.exits.append((key, rect_))
        for y in range(rect_[1] - 12, rect_[1] + rect_[3] + 12):
            for x in range(rect_[0] - 12, rect_[0] + rect_[2] + 12):
                if self.inside(x, y):
                    self.nobattle[y][x] = 1
        area = rect_json(rect_)
        if facing is not None:
            area["facing"] = facing
        self.slotdefs.append(dict({"id": key, "about": about}, **dest, area=area))
        return rect_

    def ramp(self, foot, value, rise, width, key=None):
        return self.slope_run(foot, value, [rise], width)

    def save(self, outdir):
        Stage.save(self, outdir)
        write_png(os.path.join(outdir, "triggers.png"), self.w, self.h, self.trig, [(i, i, i) for i in range(256)])


# ---------------------------------------------------------------------------------------------- the two floors
MUSIC = {"bank": 9, "track": 0}  # Central Park's field music (data/stages/s330/stage.json: soundBank 9, music MUSIC(9, 0))
NAME = "training-field"


def snap(s, hint, below=0, radius=60):
    """The nearest point to `hint` (a lattice point turned to pixels) that is open floor 10 px all around, and `below` px lower too."""
    for r in range(0, radius, 4):
        for dx in range(-r, r + 1, 4):
            for dy in (-r, r) if abs(dx) != r else range(-r, r + 1, 4):
                x, y = hint[0] + dx, hint[1] + dy
                if s.inside(x, y + below) and s.open_at(x, y, 10) and s.open_at(x, y + below, 10):
                    return (x, y)
    s.fail("no open floor near %s" % (hint,))
    return hint


def uv(s, u, v):
    x, y = s.P(u, v)
    return (int(round(x)), int(round(y)))


# The two floors join like the original stages do (map-rules.md section 8): each exit is where a path runs off the map edge, and the player
# arrives inside the partner's exit zone at the matching edge, walking on in the same direction (dir 5 = north-east, 1 = south-west; 0 = south).
# lower: the causeway leaves its north edge heading north-east; upper: its causeway comes in from the west edge heading north-east.
LOWER_ARRIVAL = (712, 22)     # centre of lower's exit zone (lattice point u 50, v -150): the player comes in here from the upper floor, facing south-west
UPPER_ARRIVAL = (34, 299)     # centre of upper's exit zone (lattice point u 60, v 410): the player comes in here from the lower floor, facing north-east

# The Submarimon ports (slot type warp-0) and the Digmon dig holes (warp-1) of the two floors (L178, L180, L181): (u, v, size) of each sand
# pad on the lattice, as pad() lays it. A port is the size of the original's slab (about 100 x 50 px = 50 lattice units) and a hole the
# size of its ring (about 72 x 36 px), and each wears the original's own mark (DECALS). A warp plays the diving or digging scene and leaves
# the field for the slot's stage at its x, y (field.c, the warp's leaveField). The trips go through the mod's OWN stages, because the
# originals' seabed and tunnel stages rewrite their exits from tables keyed by (place, placeArg) (L174): lower's port dives into the
# "seabed" at its west end and upper's at its east end, so the way between the floors is a swim; the hole digs into the "tunnel" the same
# way. Each asks for what the game's own ports and holes ask: story step 15 for Submarimon (special 0x93) and 30 for Digmon (special 0x94),
# the milestones of the DigiEggs of Sincerity and Knowledge (pc/studio/places.cpp). The exits of the seabed and the tunnel arrive on the
# centre of the matching pad, and the player stands in it and presses cross again to go back.
LOWER_ORIGIN, UPPER_ORIGIN = (512, 72), (384, 64)
LOWER_PORT, LOWER_HOLE = (30, 418, 52), (236, 136, 36)   # on the island's south-west shore, past the pond; on the grass behind the plaza
UPPER_PORT, UPPER_HOLE = (117, 53, 50), (12, 66, 36)   # on the lawn east of the ring; on the street before the ring
PORT_NEEDS = [["special", "0x93", 1]]
HOLE_NEEDS = [["special", "0x94", 1]]

# The mod's own swim and dig stages (768 x 512 px): the picture is an original stage's (825: a seabed; 865: a Circuit Board tunnel) by
# reference, tile by tile; the walkable route and the exits are our own numbers, drawn over the art's own ground. The route is a polyline
# (centre points, half width) and its two ends are the centres of the two exit zones (x, y, w, h): west = the floor of the lower port / hole,
# east = the upper one's. The player is dropped on the end he comes from, inside the exit zone, as in the originals.
# The exits sit where the original's own exits are: the strips of triggers.png of stage 825 / 865 (slot 1, the west end: x 88-175, y 376-423 / y 360-407; slot 0, the east end:
# x 544-607, y 196-231 / x 528-623, y 184-223), and every cell under them is walkable in the original's floor. The rectangles below are those strips (numbers only).
# Encounters: the originals' fights are far above this safari (levels 20 to 47), so the two areas have rows of their own at levels 11 to 14 (encounter_rows):
# the seabed's are aquatic Digimon (the originals' Dolphmon, Gesomon and Divermon among them), the tunnel's earth and machine ones (the original's Drimogemon).
SEABED = {"name": "seabed", "source": 825, "bank": 29, "track": 0, "tint": [84, 103, 150, 1], "look": 327, "pad": 0,
          "west": (88, 376, 88, 48), "east": (544, 196, 64, 36), "title": "Seabed", "fights": "seabed"}
TUNNEL = {"name": "tunnel", "source": 865, "bank": 30, "track": 0, "tint": [0, 0, 0, 0], "look": 326, "pad": 1,
          "west": (88, 360, 88, 48), "east": (528, 184, 96, 40), "title": "Tunnel", "fights": "tunnel"}


def centre_of(r):
    return (r[0] + r[2] // 2, r[1] + r[3] // 2)


def pad_centre(origin, pad):
    """The centre of the exit rectangle pad() returns for this pad: where a warp from the other floor puts the player."""
    u, v, size = pad
    cu, cv = u + size / 2.0, v + size / 2.0
    return (int(origin[0] + cu - cv), int(origin[1] + (cu + cv) / 2.0))


def warps(s, here, kind_name):
    """The port and the hole of one floor: the port dives into the seabed and the hole digs into the tunnel, at the end that is on this
    floor's side (lower = west, upper = east). Each wears the original's mark. Returns their rectangles."""
    side = "west" if kind_name == "lower" else "east"
    port = s.pad(*here[0])
    hole = s.pad(*here[1])
    sx, sy = centre_of(SEABED[side])
    tx, ty = centre_of(TUNNEL[side])
    facing = 5 if side == "west" else 1
    s.exit_slot("submarimon-port", "A Submarimon port: a stone slab on posts, like the game's own. Press cross to dive (needs story step 15, the DigiEgg of Sincerity): you swim through the seabed to the port of the %s floor." % ("upper" if side == "west" else "lower"),
                port, type="warp-0", stage="%s:seabed" % NAME, x=sx, y=sy, dir=facing, conditions=PORT_NEEDS)
    s.exit_slot("dig-hole", "A Digmon dig hole: a ring of reddish earth, like the game's own. Press cross to dig (needs story step 30, the DigiEgg of Knowledge): you crawl through the tunnel to the hole of the %s floor." % ("upper" if side == "west" else "lower"),
                hole, type="warp-1", stage="%s:tunnel" % NAME, x=tx, y=ty, dir=facing, conditions=HOLE_NEEDS)
    s.decal("port", (port[0] + 40, port[1] + 20))
    s.decal("hole", (hole[0] + 40, hole[1] + 20))
    return port, hole


class ArtStage(IsoStage):
    """A stage whose picture AND floor are an original stage's, by reference ("backgroundParts" and "floorParts"); only the exits and the encounters are ours."""

    def __init__(self, cfg):
        IsoStage.__init__(self, cfg["name"], 768, 512, (0, 0))
        self.cfg = cfg

    def load_floor(self):
        """The original's floor, read from the player's export, into self.floor: only what the exit and reach checks look at. The mod's own floor.png stays closed."""
        path = os.path.join(EXPORT, "stages", "s%03d" % self.cfg["source"], "floor.png")
        if not os.path.exists(path):
            raise SystemExit("%s: the export of stage %d is needed to place the exits and run the reach checks (%s is missing): run the game once, or set DW3_DATA" % (self.name, self.cfg["source"], path))
        w, h, rows = read_indexed_png(path)
        if (w, h) != (self.w, self.h):
            raise SystemExit("%s: the floor of stage %d is %d x %d, not %d x %d" % (self.name, self.cfg["source"], w, h, self.w, self.h))
        self.floor = rows

    def floor_parts(self):
        """The whole floor of the source: one part (no cell of it is stored here)."""
        return [{"stage": self.cfg["source"], "from": [0, 0, self.w, self.h], "to": [0, 0]}]

    def save(self, outdir):
        """The mod's own floor.png is closed everywhere: the cells come from the player's export when the game loads the stage."""
        composed, self.floor = self.floor, [bytearray(self.w) for _ in range(self.h)]
        try:
            IsoStage.save(self, outdir)
        finally:
            self.floor = composed

    def compose(self, outdir):
        for name in os.listdir(outdir):
            if name.startswith("m-") and name.endswith(".png"):
                os.remove(os.path.join(outdir, name))
        return [{"stage": self.cfg["source"], "from": [x, y, 128, 128], "to": [x, y]} for y in range(0, self.h, 128) for x in range(0, self.w, 128)]


def build_art(cfg):
    s = ArtStage(cfg)
    s.load_floor()
    what = "port" if cfg["pad"] == 0 else "hole"
    lx, ly = pad_centre(LOWER_ORIGIN, (LOWER_PORT, LOWER_HOLE)[cfg["pad"]])
    ux, uy = pad_centre(UPPER_ORIGIN, (UPPER_PORT, UPPER_HOLE)[cfg["pad"]])
    s.exit_slot("to-lower", "The west end of the route: press cross to come up through the %s of the lower floor." % what, cfg["west"],
                stage="%s:lower" % NAME, x=lx, y=ly, dir=0)
    s.exit_slot("to-upper", "The east end of the route: press cross to come up through the %s of the upper floor." % what, cfg["east"],
                stage="%s:upper" % NAME, x=ux, y=uy, dir=0)
    for key, r in s.exits:
        n = sum(1 for y in range(r[1], r[1] + r[3]) for x in range(r[0], r[0] + r[2]) if s.floor[y][x])
        if n < EXIT_MIN_PX:
            s.fail("exit %s has only %d walkable px (minimum %d)" % (key, n, EXIT_MIN_PX))
        cx, cy = centre_of(r)
        if not s.open_at(cx, cy, 10):
            s.fail("the arrival %s of exit %s is not on open floor" % ((cx, cy), key))
    start = centre_of(cfg["west"])
    seen = s.flood(start)
    for label, r in (("west exit", cfg["west"]), ("east exit", cfg["east"])):
        if not s.touches(seen, r):
            s.fail("the %s cannot be reached on foot from the west end" % label)
    seen2 = s.flood(centre_of(cfg["east"]))
    if not s.touches(seen2, cfg["west"]):
        s.fail("the west exit cannot be reached from the east end")
    s.report.append("reach: both ends reach each other on foot on the composed floor (%d 8 px blocks)" % len(seen))
    # battle area 1 everywhere but around the exits: the cells that are closed in the composed floor cannot be stood on, so no mask of the original's floor is written
    for y in range(s.h):
        for x in range(s.w):
            s.areas[y][x] = 0 if s.nobattle[y][x] else 1
    if not any(s.areas[cy * s.B + 4][cx * s.B + 4] == 1 for cx, cy in seen):
        s.fail("battle area 1 cannot be reached on foot")
    return s, start, len(seen)


def build_lower():
    s = IsoStage("lower", 1024, 640, LOWER_ORIGIN)
    s.level("island", 0, 470, 0, 470, 1)
    s.level("t1", 0, 280, 0, 250, 47)      # the west-front terrace, +48: a ramp and two drops on its south-west face
    s.level("t2", 0, 124, 0, 100, 65)      # the high terrace on top of it, +65: a climb and a drop
    s.sandpath(40, 470, 300, 356)          # the street along the front of the terrace
    s.sandpath(330, 382, 250, 470)         # the road to the south corner
    s.pond(60, 190, 368, 408)
    s.tall(330, 440, 40, 150)
    s.tall(230, 310, 360, 440)
    park = s.pad(335, 428, 42)
    s.walkway(24, 76, 0, -200)             # the causeway off the north-east edge of the high terrace: where the way up leaves the map
    # slot 0 and 1 are exits: the triggers of the strips are numbered after them
    s.exit_slot("park", "The sand pad at the south corner of the island: the way back to Central Park, beside the guide.", park, stage=330, x=952, y=412, dir=0)
    up, up_at = s.zone(50, -150)
    s.exit_slot("stairs-up", "The far end of the causeway that leaves the map to the north-east from the high terrace (cross, facing north-east): up to the upper floor, which begins where its own causeway comes in from the south-west.", up,
                stage="training-field:upper", x=UPPER_ARRIVAL[0], y=UPPER_ARRIVAL[1], dir=5, facing=5)
    if up_at != LOWER_ARRIVAL:
        s.fail("the lower exit zone is centred at %s, not at %s" % (up_at, LOWER_ARRIVAL))
    ramp = s.slope_run((335, 292), 6, [48], 48)
    drops = [
        s.drop("ledge-drop", "The south-west edge of the terrace (+48): press cross facing south-west to jump down to the street (no way back up this way; the ramp goes up).", "t1", 447, 4, thick=20),
        s.drop("drop-middle", "A second jump from the same edge of the terrace (+48).", "t1", 507, 4, thick=20),
        s.drop("drop-high", "The south-west edge of the high terrace (+65): press cross to jump down to the terrace below (the ladder goes back up).", "t2", 456, 5),
    ]
    cl = s.climb("ladder", "The top of the cliff of the high terrace: press cross facing the wall to climb down.", "The foot of the cliff of the high terrace: press cross facing the wall to climb up.", "t2", 510, 4)
    fish = {
        "north": s.fish("fish-pier", "A fishing spot on the north-east shore of the pond, the west half (its id keeps the name of an older pier; this spot has its own catches, see \"fishing\"): a 32 px band of flat floor along the shore; press cross facing the water (south-west).", 1, (60, 125), 32),
        "east": s.fish("fish-east", "A fishing spot on the north-east shore of the pond, the east half (the ramp's foot limits it to 24 px): a band of flat floor along the shore; press cross facing the water (south-west).", 1, (125, 190), 24),
        "south": s.fish("fish-south", "A fishing spot on the whole south-west shore of the pond: a 32 px band of flat floor along the shore; press cross facing the water (north-east).", 5, (60, 190), 32),
    }
    s.check_fish()
    s.check_walls()
    s.check_runs()
    s.check_drops(drops)
    port, hole = warps(s, (LOWER_PORT, LOWER_HOLE), "lower")
    s.make_areas((0, 0, s.w, s.h), [])
    start = uv(s, 356, 400)
    npcs = {"ranger": snap(s, uv(s, 356, 330)), "navi-lake": snap(s, uv(s, 90, 316)), "navi-hill": snap(s, uv(s, 130, 200))}
    trees = [snap(s, h, 14) for h in (uv(s, 210, 60), uv(s, 40, 205), uv(s, 85, 18), uv(s, 430, 220), uv(s, 300, 110))]
    for t in trees:
        s.palm(t)
    for u, v in ((340, 300), (150, 372)):
        x, y = uv(s, u, v)
        s.place("wooden-signpost", x - 8, y - 49)
    x, y = uv(s, 425, 330)
    s.place("launch-tower", x - 36, y - 100)
    for u, v in ((80, 380), (120, 392), (160, 378), (110, 400)):
        x, y = uv(s, u, v)
        s.place("water-sparkle-wide" if (u + v) % 2 else "water-sparkle", x - 12, y - 8)
    s.check_open(list(npcs.items()) + [("tree%d" % k, (t[0], t[1] + 14)) for k, t in enumerate(trees)] + [("start", start)])
    ground = (start[0] - 4, start[1] - 4, 8, 8)
    targets = {"exit to Central Park": park, "ranger": (npcs["ranger"][0] - 8, npcs["ranger"][1] + 8, 16, 8), "fishing north": fish["north"], "fishing south": fish["south"],
               "pond east": fish["east"], "drop strip": drops[0]["rect"], "ramp top (terrace)": uv(s, 130, 200) + (8, 8),
               "high drop strip": drops[2]["rect"], "causeway exit (high terrace)": up, "climb-down strip": cl["top"], "climb-up strip": cl["bottom"],
               "Submarimon port": port, "dig hole": hole}
    n = s.reach(start, targets, [(cl["bottom"], cl["top"])], cut={"causeway exit (high terrace)": "the high terrace is reached without the ladder",
                                                                   "climb-down strip": "the high terrace is reached without the ladder"})
    s.own_area("clay", s.rhomb(322, 392, 372, 424))     # the plaza of packed clay around the start point: an isometric diamond on the lattice's axes
    s.check_slots(start)
    s.rects = {"park": park, "up": up}
    s.npcs, s.trees = npcs, trees
    s.arrival = up_at          # where the player comes in from the upper floor (inside its own exit zone, the original convention)
    return s, start, n


def build_upper():
    s = IsoStage("upper", 768, 512, UPPER_ORIGIN)
    s.level("island", 0, 340, 0, 340, 1)
    s.level("t1", 0, 170, 0, 150, 31)      # the terrace, +32: a flight of stairs (value 5) and a drop on its south-west face
    s.sandpath(20, 340, 190, 246)          # the street along the front of the terrace
    s.sandpath(45, 75, 240, 290)           # from the street to the pad
    s.paint(s.rhomb(163, 287, 203, 327), "dirt")   # the training ring: a band of sand around a lawn
    s.paint(s.rhomb(191, 259, 231, 299), "grass")
    s.pond(215, 300, 30, 100)
    s.tall(250, 320, 130, 190)
    s.tall(90, 150, 260, 330)
    s.walkway(34, 86, 340, 470)            # the causeway off the south-west edge: the way down leaves the map here
    down, down_at = s.zone(60, 410)
    if down_at != UPPER_ARRIVAL:
        s.fail("the upper exit zone is centred at %s, not at %s" % (down_at, UPPER_ARRIVAL))
    s.exit_slot("stairs-down", "The far end of the causeway that leaves the map to the south-west (cross, facing south-west): back to the lower floor, which begins where its own causeway comes in from the north-east.", down,
                stage="training-field:lower", x=LOWER_ARRIVAL[0], y=LOWER_ARRIVAL[1], dir=1, facing=1)
    ramp = s.slope_run((262, 200), 5, [32], 40)
    drops = [s.drop("ledge-ne", "The south-west edge of the terrace (+32): press cross facing south-west to jump down to the street (the stairs go back up).", "t1", 376, 3, thick=18)]
    s.check_walls()
    s.check_runs()
    s.check_drops(drops)
    port, hole = warps(s, (UPPER_PORT, UPPER_HOLE), "upper")
    s.make_areas((0, 0, s.w, s.h), [])
    start = UPPER_ARRIVAL       # where the causeway of the lower floor puts you
    npcs = {"card": snap(s, uv(s, 180, 265)), "duel": snap(s, uv(s, 225, 265)), "navi-ring": snap(s, uv(s, 272, 265))}
    trees = [snap(s, h, 14) for h in (uv(s, 60, 60), uv(s, 100, 30), uv(s, 300, 205), uv(s, 100, 300))]
    for t in trees:
        s.palm(t)
    for u, v in ((190, 200), (300, 262)):
        x, y = uv(s, u, v)
        s.place("wooden-signpost", x - 8, y - 49)
    for u, v in ((235, 50), (260, 70), (280, 85)):
        x, y = uv(s, u, v)
        s.place("water-sparkle-wide" if (u + v) % 2 else "water-sparkle", x - 12, y - 8)
    s.check_open(list(npcs.items()) + [("tree%d" % k, (t[0], t[1] + 14)) for k, t in enumerate(trees)] + [("start", start)])
    targets = {"causeway exit": down, "card tamer": (npcs["card"][0] - 8, npcs["card"][1] + 6, 16, 8), "duel tamer": (npcs["duel"][0] - 8, npcs["duel"][1] + 6, 16, 8),
               "terrace top": uv(s, 100, 100) + (8, 8), "drop strip": drops[0]["rect"], "Submarimon port": port, "dig hole": hole}
    n = s.reach(start, targets)
    s.check_slots(None)       # the start of the upper floor is its arrival, inside the exit zone by the originals' convention
    s.rects = {"down": down}
    s.npcs, s.trees = npcs, trees
    return s, start, n


# ---------------------------------------------------------------------------------------------- encounters
FIGHT_STAGE = 1          # the battle arena of Central Park's own random battles (data/stages/s330/stage.json battles)
FIGHT_MUSIC = 1611137024  # its battle music
CARDMON = {"paralysis": 1, "confusion": 1, "sleep": 1, "steal": 1}  # the flags of the disc's Cardmon rows (encounters 327, 328)
DUEL = {"confusion": 1, "sleep": 1, "knockOut": 1, "runAway": 1}   # the flags of the Seiryu Leader's trio (encounter 3): no running away


def fighter(enemy, level, hp=None, mp=9999):
    """An enemy of a row: PS = 24 x level + 120 unless said (the disc's random rows), strength 16 (README: Encuentros nuevos)."""
    return {"enemy": enemy, "level": level, "hp": 24 * level + 120 if hp is None else hp, "mp": mp, "strength": 16}


def row(enemies, ambush=8, kind=1, flags=None):
    """A row: the rewards are the disc's formulas, summed over the enemies (EXP 5 x level, BIT 10 x level, Digimon EXP = level)."""
    lv = [e["level"] for e in enemies]
    out = {"enemies": enemies, "ambushChance": ambush, "kind": kind}
    for k, v in (flags or {}).items():
        out[k] = v
    out["rewards"] = {"money": 10 * sum(lv), "exp": 5 * sum(lv), "digimonExp": sum(lv)}
    return out


def encounter_rows():
    r = {}
    # random battles on the grass (T6): lower floor levels 8 to 11, upper 13 to 16
    r["lower-coelamon"] = row([fighter(49, 8)])
    r["lower-woodmon"] = row([fighter(222, 9)])
    r["lower-apemon"] = row([fighter(207, 10)])
    r["lower-triceramon"] = row([fighter(203, 10, hp=540)], ambush=4)
    r["lower-pair"] = row([fighter(132, 10), fighter(197, 11)])
    r["lower-minotarumon"] = row([fighter(172, 11)])
    r["upper-tyrannomon"] = row([fighter(8, 13)])
    r["upper-apemon"] = row([fighter(207, 14)])
    r["upper-redvegiemon"] = row([fighter(77, 15)])
    r["upper-shogungekomon"] = row([fighter(119, 16, mp=200)])
    r["upper-trio"] = row([fighter(172, 13), fighter(8, 14), fighter(207, 15)], ambush=4)
    # the seabed (W32): between the two floors, levels 11 to 14, aquatic Digimon (family 10); the original seabed's own Dolphmon, Gesomon and Divermon are among them
    r["seabed-shellmon"] = row([fighter(35, 11)])
    r["seabed-coelamon"] = row([fighter(49, 11)])
    r["seabed-gizamon"] = row([fighter(132, 12)])
    r["seabed-dolphmon"] = row([fighter(210, 12)])
    r["seabed-octomon"] = row([fighter(221, 13)])
    r["seabed-gesomon"] = row([fighter(220, 13)])
    r["seabed-divermon"] = row([fighter(241, 14)])
    r["seabed-pair"] = row([fighter(197, 12), fighter(132, 12)], ambush=4)
    # the tunnel (W32): the same band, earth and machine Digimon (families 5 and 6); the original tunnel's Drimogemon is one of them
    r["tunnel-giromon"] = row([fighter(41, 11)])
    r["tunnel-hagurumon"] = row([fighter(122, 11)])
    r["tunnel-drimogemon"] = row([fighter(38, 12)])
    r["tunnel-mamemon"] = row([fighter(13, 12)])
    r["tunnel-guardromon"] = row([fighter(412, 13)])
    r["tunnel-tankmon"] = row([fighter(76, 13)])
    r["tunnel-andromon"] = row([fighter(40, 14)])
    r["tunnel-pair"] = row([fighter(122, 12), fighter(41, 12)], ambush=4)
    # kick trees (T11): Cardmon plus other Digimon of each floor's band
    r["tree-cardmon"] = row([fighter(457, 9)], kind=5, flags=CARDMON)
    r["tree-mojyamon"] = row([fighter(52, 9)])
    r["tree-vegiemon"] = row([fighter(25, 10)])
    r["tree-numemon"] = row([fighter(11, 8)])
    r["tree-giromon"] = row([fighter(41, 11)])
    r["tree-mamemon"] = row([fighter(13, 11)])
    r["tree-upper-cardmon"] = row([fighter(458, 14)], kind=5, flags=CARDMON)
    r["tree-kokatorimon"] = row([fighter(50, 14)])
    r["tree-gekomon"] = row([fighter(110, 13)])
    r["tree-sukamon"] = row([fighter(39, 13)])
    r["tree-flarerizamon"] = row([fighter(69, 16)])
    r["tree-bluemeramon"] = row([fighter(104, 16)])
    # fishing in the lake: aquatic Digimon (family 10 in content/digimon.json) and the Cardmon of that family
    r["lake-betamon"] = row([fighter(4, 8)])
    r["lake-gizamon"] = row([fighter(132, 9)])
    r["lake-cardmon"] = row([fighter(460, 10)], kind=5, flags=CARDMON)
    r["lake-shellmon"] = row([fighter(35, 10)])
    r["lake-tortomon"] = row([fighter(208, 11)])
    r["lake-dolphmon"] = row([fighter(210, 11)])
    r["lake-octomon"] = row([fighter(221, 11)])
    # the duel with the champion of the ring: the upper floor's strongest trio, no running away
    r["duel-trio"] = row([fighter(8, 15), fighter(207, 16), fighter(77, 15)], ambush=0, kind=2, flags=DUEL)
    return r


def result(name, weight=None):
    out = {"encounter": "%s:%s" % (NAME, name), "stage": FIGHT_STAGE, "music": FIGHT_MUSIC}
    if weight and weight > 1:
        out["weight"] = weight
    return out


# ---------------------------------------------------------------------------------------------- dialogs
def mv(name, op, n):
    return ["mod-var", "%s:%s" % (NAME, name), op, n]


def mf(name, value=1):
    return ["mod-flag", "%s:%s" % (NAME, name), value]


def talk(text, conditions=None, actions=None):
    t = {"text": "%s:%s" % (NAME, text)}
    if conditions:
        t["conditions"] = conditions
    if actions:
        t["actions"] = actions
    return t


# the card battle against opponent 0x13: the port records the result the moment the battle ends in the variable dw3:card-won/13 (shim/ext_state.h), which
# outlives the game's temporary flags 00:10/00:11 (they are cleared when the player leaves the stage), so the quest does not depend on talking to the Tamer
# again before leaving
CARD_WON = ["mod-flag", "dw3:card-won/13", 1]
# the original's "item received" signal: the last action of a reward talk, after its item (docs/modding/README.md)
ITEM_RECEIVED = ["special", "0x13", 1]
SURVEY_ALL = [mf("seen-lake"), mf("seen-hill"), mf("seen-ring"), CARD_WON]
ITEM_TREE_BOOTS, ITEM_POLE, ITEM_REWARD = "dw3:item/4", "dw3:item/5", "dw3:item/47"
# game flags a card battle leaves (src/engine/game/events.c:739-748): 00:11 = a card battle just ended, 00:10 = the player won it
CARD_WON_FLAGS = [["flag", "00:10", 1], ["flag", "00:11", 1]]
CARD_LOST_FLAGS = [["flag", "00:10", 0], ["flag", "00:11", 1]]


def ranger_talks():
    return [
        talk("ranger-done", [mv("quest", ">=", 2)]),
        talk("ranger-complete", [mv("quest", ">=", 1)] + SURVEY_ALL,
             [["give-money", 300], ["item", ITEM_REWARD, 1], ["set-var", "%s:quest" % NAME, 2], ITEM_RECEIVED, ["run-event", "%s:heart" % NAME]]),
        talk("ranger-progress", [mv("quest", ">=", 1)]),
        talk("ranger-offer-tools", [["item", ITEM_TREE_BOOTS, 0]],
             [["item", ITEM_TREE_BOOTS, 1], ["item", ITEM_POLE, 1], ["set-var", "%s:quest" % NAME, 1], ["sound", "select"]]),
        talk("ranger-offer", None, [["set-var", "%s:quest" % NAME, 1], ["sound", "select"]]),
    ]


def navi_talks(text, seen):
    return [talk(text, [mv("quest", ">=", 1)], [mf(seen)]), talk(text)]


def setv(name, n):
    return ["set-var", "%s:%s" % (NAME, name), n]


# Rematches (docs/stages.md section 17). The `ask` action shows the game's own Yes/No panel after the talk's line and writes the answer into a variable
# (1 yes, 2 no); the character's talks are then chosen again, so the next talk reads the answer like any other condition.
ASK = ["ask", "%s:rematch" % NAME]


def card_talks():
    return [
        talk("card-lost", CARD_WON_FLAGS, [["flag", "00:11", 0], ["flag", "00:10", 0]]),
        talk("card-won", CARD_LOST_FLAGS, [["flag", "00:11", 0]]),
        talk("card-rematch-go", [mv("rematch", "==", 1)], [setv("rematch", 0), ["card-battle", "13:0", 1]]),
        talk("card-rematch-no", [mv("rematch", "==", 2)], [setv("rematch", 0)]),
        talk("card-again", [CARD_WON], [ASK]),
        talk("card-offer", None, [["card-battle", "13:0", 1]]),
    ]


# the duel: dw3:battle-won/training-field/duel-trio is set by the port when the battle that `start-battle` began is won (shim/ext_state.h; a lost battle goes to
# the title screen, so there is nothing to read for it). A rematch clears it first, so it tells whether THAT fight was won.
DUEL_WON = "dw3:battle-won/%s/duel-trio" % NAME
DUEL_PLAYED = "dw3:battle-played/%s/duel-trio" % NAME


def duel_talks():
    start = ["start-battle", "%s:duel-trio" % NAME, FIGHT_STAGE, FIGHT_MUSIC]
    return [
        talk("duel-rematch-go", [mv("rematch", "==", 1)], [["mod-flag", DUEL_WON, 0], setv("rematch", 3), start]),
        talk("duel-rematch-no", [mv("rematch", "==", 2)], [setv("rematch", 0)]),
        talk("duel-rematch-won", [mv("rematch", "==", 3), ["mod-flag", DUEL_WON, 1]], [setv("rematch", 0), ITEM_RECEIVED]),
        talk("duel-rematch-fled", [mv("rematch", "==", 3)], [setv("rematch", 0)]),
        talk("duel-after", [mf("duel-paid")], [ASK]),
        talk("duel-reward", [mf("duel-started"), ["mod-flag", DUEL_WON, 1]], [["give-money", 500], mf("duel-paid"), ITEM_RECEIVED]),
        talk("duel-fled", [mf("duel-started"), ["mod-flag", DUEL_PLAYED, 1]], [mf("duel-started", 0)]),
        talk("duel-offer", None, [mf("duel-started"), start]),
    ]


def actor(key, character, pos, direction, talks):
    """character: a number of the game's characters, or the name of a sprite of this mod (sprites/<name>/, docs/stages.md section 11)."""
    who = {"sprite": character} if isinstance(character, str) else {"character": character}
    return dict({"id": key}, **who, x=pos[0], y=pos[1], dir=direction, talks=talks)


# ---------------------------------------------------------------------------------------------- stage.json
LOWER_BATTLES = [
    {"id": "grass", "area": 1, "rate": 3, "slots": [  # the grass: levels 8 to 11, a pair now and then
        "lower-coelamon", "lower-woodmon", "lower-triceramon", "lower-coelamon",
        "lower-apemon", "lower-woodmon", "lower-pair", "lower-triceramon"]},
    {"id": "tall-grass", "area": 2, "rate": 4, "slots": [  # the tall grass: a little harder and more often
        "lower-minotarumon", "lower-apemon", "lower-pair", "lower-minotarumon",
        "lower-triceramon", "lower-pair", "lower-minotarumon", "lower-woodmon"]},
]
UPPER_BATTLES = [
    {"id": "grass", "area": 1, "rate": 3, "slots": [  # levels 13 to 16
        "upper-tyrannomon", "upper-apemon", "upper-redvegiemon", "upper-tyrannomon",
        "upper-apemon", "upper-redvegiemon", "upper-shogungekomon", "upper-trio"]},
    {"id": "tall-grass", "area": 2, "rate": 4, "slots": [
        "upper-trio", "upper-shogungekomon", "upper-trio", "upper-tyrannomon",
        "upper-apemon", "upper-shogungekomon", "upper-trio", "upper-redvegiemon"]},
]


SEABED_BATTLES = [
    {"id": "water", "area": 1, "rate": 3, "slots": [  # levels 11 to 14, the same rate as the floors' grass
        "seabed-shellmon", "seabed-dolphmon", "seabed-gizamon", "seabed-octomon",
        "seabed-coelamon", "seabed-gesomon", "seabed-divermon", "seabed-pair"]},
]
TUNNEL_BATTLES = [
    {"id": "earth", "area": 1, "rate": 3, "slots": [
        "tunnel-giromon", "tunnel-drimogemon", "tunnel-hagurumon", "tunnel-guardromon",
        "tunnel-mamemon", "tunnel-tankmon", "tunnel-andromon", "tunnel-pair"]},
]


def battles_json(table):
    out = []
    for area in table:
        out.append({
            "id": area["id"], "area": area["area"], "rate": area["rate"],
            "slots": [{"encounter": "training-field:" + name, "stage": FIGHT_STAGE, "music": FIGHT_MUSIC} for name in area["slots"]],
        })
    return out


def rect_json(r):
    return {"x": r[0], "y": r[1], "w": r[2], "h": r[3]}




def note_first(item, about):
    """`item` with its "about" note right after the id, where the Studio writes it."""
    out = {"id": item["id"], "about": about}
    out.update((k, v) for k, v in item.items() if k != "id")
    return out


def keep_notes(doc, path):
    """The "about" notes of the items already in `path` (written by hand or in the Studio), carried over by item id, so a
    new run of this tool keeps them. Items without an id, or ids that are gone, keep nothing."""
    try:
        with open(path, encoding="utf-8") as f:
            old = json.load(f)
    except (OSError, ValueError):
        return doc
    for key, items in doc.items():
        if not isinstance(items, list):
            continue
        notes = {it.get("id"): it["about"] for it in old.get(key, []) if isinstance(it, dict) and "about" in it}
        for i, it in enumerate(items):
            if isinstance(it, dict) and it.get("id") in notes and "about" not in it:
                rebuilt = {}
                for k, v in it.items():  # the note goes right after the id, where the Studio writes it
                    rebuilt[k] = v
                    if k == "id":
                        rebuilt["about"] = notes[it["id"]]
                items[i] = rebuilt
    return doc


def drop_slot(d):
    return {"id": d["id"], "about": d["about"], "type": "drop", "arg": d["arg"], "area": dict(rect_json(d["top"]), facing=d["facing"])}


def art_stage_json(cfg, start, s):
    """The seabed and the tunnel: picture and floor by reference, a swimmer (327) or a digger (326) as the first character, two exits, battles of our own."""
    return {
        "$schema": "../../../../../../docs/modding/schema/stage-v2.schema.json",
        "format": "stage-v2",
        "about": ("The %s of the training field (768 x 512 px), the way between the two floors for the Submarimon port / Digmon dig hole. Generated by tools/make_stages.py. "
                  "The picture (backgroundParts, tile by tile) and the FLOOR (floorParts: the whole floor of stage %d, so its fences and rocks block you) are stage %d's own by reference, "
                  "resolved by the game from your exported data; the exits (the places of the original's own strips) and the battles are this mod's own numbers. "
                  "Slot 0 'to-lower' (west end) and slot 1 'to-upper' (east end) come up on the matching pad of each floor. The player's look is character %d (the first character: "
                  "createParty takes the first of 1, 0x6A, 0x146, 0x147 whose conditions hold). Battle area 1 covers the map except around the exits; the encounters are the rows of "
                  "tables/field_encounters.json (levels 11 to 14)." % (cfg["name"], cfg["source"], cfg["source"], cfg["look"])),
        "fallback": {"stage": 330, "x": 952, "y": 412, "dir": 0},
        "spawns": [{"id": "start", "x": start[0], "y": start[1], "dir": 5},
                   {"id": "from-east", "about": "The east end, inside the exit zone to the upper floor.", "x": centre_of(cfg["east"])[0], "y": centre_of(cfg["east"])[1], "dir": 1}],
        "backgroundParts": s.parts,
        "floorParts": s.floor_parts(),
        "objects": [],
        "textFile": 211,
        "soundBank": cfg["bank"],
        "music": {"bank": cfg["bank"], "track": cfg["track"]},
        "spriteColor": cfg["tint"],
        "slots": s.slotdefs,
        "battles": battles_json(SEABED_BATTLES if cfg["fights"] == "seabed" else TUNNEL_BATTLES),
        "actors": [actor("player", cfg["look"], (0, 0), 0, [])],
    }


def stage_json(kind, start, s):
    doc = {
        "$schema": "../../../../../../docs/modding/schema/stage-v2.schema.json",
        "format": "stage-v2",
        "about": None,
        "fallback": {"stage": 330, "x": 952, "y": 412, "dir": 0},
        "spawns": [{"id": "start", "x": start[0], "y": start[1], "dir": 4 if kind == "lower" else 5}],
        "backgroundParts": s.parts,
        "objects": s.objects,
        "textFile": 211,
        "soundBank": 9,
        "music": MUSIC,
        "banner": {"area": "%s:banner-area" % NAME, "place": "%s:banner-%s" % (NAME, kind)},
    }
    if kind == "lower":
        doc["about"] = ("The lower floor of the training field (1024 x 640 px), an isometric island built on the game's 2:1 lattice (docs/modding/map-rules.md). Generated by tools/make_stages.py together with its PNGs. "
                        "The picture is stage 330's own turf, sand, earth and water by reference (backgroundParts, with masks of this mod's own numbers); the plain background.png is only a colour under them. "
                        "A terrace (+48) at the back of the island is reached by a ramp (floor value 6) up its south-west face, or left by two drops from that face; a higher terrace (+65) stands on it, reached only by a climb pair "
                        "(ladder-down / ladder-up) and left by a drop. A pond in the west with three fishing spots. Slots 0 'park' = the sand pad at the south corner, back to Central Park beside the guide; 1 'stairs-up' = the pad on the high terrace, to the upper floor; "
                        "then the drops and the climb (their strips are cells of triggers.png laid along the face, as in the originals) and the fishing spots. "
                        "Battle areas: 1 = the grass, 2 = the tall grass; the encounters are the rows of tables/field_encounters.json (levels 8 to 11).")
        doc["spawns"].append({"id": "from-upper", "about": "Where you come in from the upper floor: inside the exit zone at the end of the causeway, walking south-west.", "x": LOWER_ARRIVAL[0], "y": LOWER_ARRIVAL[1], "dir": 1})
        doc["slots"] = s.slotdefs
        doc["battles"] = battles_json(LOWER_BATTLES)
        # the heart over the player when the ranger pays (character 2 = the player: the one id proven for balloons); started by the ranger's reward talk
        doc["events"] = [{"id": "heart", "about": "The mod's own heart emote (emotes/heart) over the player for a couple of seconds; the ranger's reward talk runs it.",
                          "script": [["wait", 30], ["command", 803, "%s:heart" % NAME, 2], ["wait", 150], ["command", 803, 806, 2], ["end"]]}]
        n = s.npcs
        doc["actors"] = [
            actor("ranger", 69, n["ranger"], 2, ranger_talks()),
            actor("navi-lake", "sign", n["navi-lake"], 0, navi_talks("navi-lake", "seen-lake")),
            actor("navi-hill", "sign", n["navi-hill"], 0, navi_talks("navi-hill", "seen-hill")),
        ]
        doc["fishing"] = {
            "default": {"1": [result("lake-betamon", 3), result("lake-gizamon", 3), result("lake-cardmon", 2), {"item": "dw3:item/43"}, {"nothing": True}],
                        "2": [result("lake-shellmon", 3), result("lake-tortomon", 2), result("lower-coelamon", 2)]},
            "slots": [{"id": "fish-pier",
                       "1": [result("lake-gizamon", 2), result("lake-cardmon", 2), result("lake-shellmon", 2)],
                       "2": [result("lake-dolphmon", 3), result("lake-octomon", 2), result("lake-tortomon", 1)]}],
        }
        doc["hiddenSpots"] = {
            "add": [{"x": x, "y": y} for x, y in s.trees],
            "prize": {"common": [result("tree-cardmon", 3), result("tree-mojyamon", 2), result("tree-vegiemon", 2), result("tree-numemon", 1)],
                      "rare": [result("tree-giromon", 1), result("tree-mamemon", 1)]},
        }
    else:
        doc["about"] = ("The upper floor of the training field (768 x 512 px), an isometric island on the game's 2:1 lattice. Generated by tools/make_stages.py together with its PNGs; the picture is stage 330's own materials by reference. "
                        "Slot 0 'stairs-down' = the pad in the south-west, back to the lower floor. A terrace (+32) at the back is reached by a flight of stairs (a single diagonal band of floor value 5 with closed rails, docs/modding/map-rules.md) up its south-west face and left by a drop (slot 1, arg 3). "
                        "A training ring of sand with a lawn in the middle, a pond. Battle areas: 1 = the grass, 2 = the tall grass; the encounters are the rows of tables/field_encounters.json (levels 13 to 16). "
                        "Characters: a card player (card battle against opponent 0x13, level 15), the champion of the ring (a once-per-save duel with its own trio) and an info Navi.")
        doc["slots"] = s.slotdefs
        doc["battles"] = battles_json(UPPER_BATTLES)
        n = s.npcs
        doc["actors"] = [
            actor("card-tamer", 51, n["card"], 0, card_talks()),
            actor("ring-champion", 57, n["duel"], 0, duel_talks()),
            actor("navi-ring", "sign", n["navi-ring"], 0, navi_talks("navi-ring", "seen-ring")),
        ]
        doc["hiddenSpots"] = {
            "add": [{"x": x, "y": y} for x, y in s.trees],
            "prize": {"common": [result("tree-upper-cardmon", 3), result("tree-kokatorimon", 2), result("tree-gekomon", 2), result("tree-sukamon", 1)],
                      "rare": [result("tree-flarerizamon", 1), result("tree-bluemeramon", 1)]},
        }
    return doc


# ---------------------------------------------------------------------------------------------- texts (named lines, docs/stages.md section 8)
# English is required; es-419 (neutral Latin American Spanish, localization/es-419/GLOSSARY.md: "Tamer", tú) and spa (Spain) are optional.
# The lines are original: nothing here comes from the game's text (ADR-001).
TEXTS = {
    # the area name banner shown when a floor is entered (stage.json "banner"): the big line, then the floor
    "banner-area": {"eng": "Training Field", "es-419": "Campo de Entrenamiento", "spa": "Campo de Entrenamiento"},
    "banner-lower": {"eng": "Lower Floor", "es-419": "Planta Baja", "spa": "Planta Baja"},
    "banner-upper": {"eng": "Upper Floor", "es-419": "Planta Alta", "spa": "Planta Alta"},
    "locked": {
        "eng": "Looking for a good place to train? Not yet, Tamer. Beat the Seiryu Leader first, then come back and I will take you there.",
        "es-419": "¿Buscas un buen lugar para entrenar? Todavía no, Tamer. Primero vence al Líder Seiryu y luego vuelve; yo te llevaré.",
        "spa": "¿Buscas un buen lugar para entrenar? Todavía no, Domador. Primero vence al Líder Seiryu y luego vuelve; yo te llevaré.",
    },
    "offer": {
        "eng": "So you beat the Seiryu Leader! Then you are ready for the Training Field. Hold on tight, here we go!",
        "es-419": "¡Venciste al Líder Seiryu! Entonces ya estás listo para el Campo de Entrenamiento. ¡Sujétate fuerte, allá vamos!",
        "spa": "¡Venciste al Líder Seiryu! Entonces ya estás listo para el Campo de Entrenamiento. ¡Sujétate fuerte, allá vamos!",
    },
    "ranger-offer-tools": {
        "eng": "Welcome, Tamer! I am the ranger here. Read the signs at the lake, on the hill and upstairs, and beat the card player up there. Report back to me. Take these tools, on the house!",
        "es-419": "¡Bienvenido, Tamer! Soy el guardabosques de aquí. Lee los letreros del lago, de la colina y del piso de arriba, y vence al jugador de cartas de allá. Luego vuelve conmigo. ¡Toma estas herramientas, van por la casa!",
        "spa": "¡Bienvenido, Domador! Soy el guarda de aquí. Lee los carteles del lago, de la colina y de la planta de arriba, y gana al jugador de cartas de allí. Luego vuelve conmigo. ¡Toma estas herramientas, invita la casa!",
    },
    "ranger-offer": {
        "eng": "Welcome, Tamer! I am the ranger here. Read the signs at the lake, on the hill and upstairs, and beat the card player up there. Then report back to me.",
        "es-419": "¡Bienvenido, Tamer! Soy el guardabosques de aquí. Lee los letreros del lago, de la colina y del piso de arriba, y vence al jugador de cartas de allá. Luego vuelve conmigo.",
        "spa": "¡Bienvenido, Domador! Soy el guarda de aquí. Lee los carteles del lago, de la colina y de la planta de arriba, y gana al jugador de cartas de allí. Luego vuelve conmigo.",
    },
    "ranger-progress": {
        "eng": "How is the survey going? Read the signs at the lake, on the hill and upstairs, and beat the card player up there.",
        "es-419": "¿Cómo va el recorrido? Lee los letreros del lago, de la colina y del piso de arriba, y vence al jugador de cartas de allá.",
        "spa": "¿Cómo va el recorrido? Lee los carteles del lago, de la colina y de la planta de arriba, y gana al jugador de cartas de allí.",
    },
    "ranger-complete": {
        "eng": "You read every sign and beat the card player! Here is your reward, Tamer. The field is yours to train in!",
        "es-419": "¡Leíste todos los letreros y venciste al jugador de cartas! Aquí tienes tu recompensa, Tamer. ¡El campo es tuyo para entrenar!",
        "spa": "¡Has leído todos los carteles y has ganado al jugador de cartas! Aquí tienes tu recompensa, Domador. ¡El campo es tuyo para entrenar!",
    },
    "ranger-done": {
        "eng": "Thanks again, Tamer. Keep training, and watch out for the tall grass!",
        "es-419": "Gracias otra vez, Tamer. Sigue entrenando y cuidado con el pasto alto.",
        "spa": "Gracias otra vez, Domador. Sigue entrenando y ten cuidado con la hierba alta.",
    },
    "navi-lake": {
        "eng": "This is Pond Meadow. You can fish from the north-east shore (two spots) and the south-west shore. Bring a Fishing Pole!",
        "es-419": "Esta es la Pradera del Estanque. Puedes pescar en la orilla noreste (dos lugares) y en la suroeste. ¡Trae una Caña de pescar!",
        "spa": "Esta es la Pradera del Estanque. Puedes pescar en la orilla noreste (dos sitios) y en la suroeste. ¡Trae una caña de pescar!",
    },
    "navi-hill": {
        "eng": "This is the Terrace. Mind the trees up here: one of them hides a Digimon. Kick them to find out!",
        "es-419": "Esta es la Terraza. Cuidado con los árboles de aquí: uno esconde un Digimon. ¡Patéalos para averiguarlo!",
        "spa": "Esta es la Terraza. Cuidado con los árboles de aquí: uno esconde un Digimon. ¡Pátealos para averiguarlo!",
    },
    "navi-ring": {
        "eng": "This is the Training Ring. Tamers who want a card game or a duel can ask the ones standing around.",
        "es-419": "Este es el Anillo de Entrenamiento. Los Tamers que quieran un juego de cartas o un duelo pueden pedírselo a los que están por aquí.",
        "spa": "Este es el Anillo de Entrenamiento. Los Domadores que quieran una partida de cartas o un duelo pueden pedírselo a los que están por aquí.",
    },
    "card-offer": {
        "eng": "A card game, Tamer? I will not go easy on you!",
        "es-419": "¿Un juego de cartas, Tamer? ¡No me voy a contener!",
        "spa": "¿Una partida de cartas, Domador? ¡No voy a ser blando contigo!",
    },
    "card-lost": {
        "eng": "You beat me! Come back for a rematch whenever you like.",
        "es-419": "¡Me venciste! Vuelve a buscar la revancha cuando quieras.",
        "spa": "¡Me has ganado! Vuelve a por la revancha cuando quieras.",
    },
    "card-won": {
        "eng": "Ha! I won this time. Try again whenever you like.",
        "es-419": "¡Ja! Esta vez gané yo. Inténtalo otra vez cuando quieras.",
        "spa": "¡Ja! Esta vez he ganado yo. Inténtalo otra vez cuando quieras.",
    },
    "duel-offer": {
        "eng": "I am the champion of this ring. My three Digimon against yours, and no running away. Ready?",
        "es-419": "Soy el campeón de este anillo. Mis tres Digimon contra los tuyos, y nadie huye. ¿Listo?",
        "spa": "Soy el campeón de este anillo. Mis tres Digimon contra los tuyos, y nadie huye. ¿Listo?",
    },
    "duel-reward": {
        "eng": "You beat all three of my Digimon! What a fight! Here is the prize money. The ring is yours, champion.",
        "es-419": "¡Venciste a mis tres Digimon! ¡Qué pelea! Aquí tienes el dinero del premio. El anillo es tuyo, campeón.",
        "spa": "¡Has vencido a mis tres Digimon! ¡Qué pelea! Aquí tienes el dinero del premio. El anillo es tuyo, campeón.",
    },
    "duel-after": {
        "eng": "You are the champion now. Fancy a rematch against my three Digimon?",
        "es-419": "Ahora el campeón eres tú. ¿Quieres una revancha contra mis tres Digimon?",
        "spa": "Ahora el campeón eres tú. ¿Quieres una revancha contra mis tres Digimon?",
    },
    "duel-fled": {
        "eng": "Running away from the ring? Come back when you are ready to fight.",
        "es-419": "¿Huyendo del anillo? Vuelve cuando estés listo para pelear.",
        "spa": "¿Huyendo del anillo? Vuelve cuando estés listo para pelear.",
    },
    "duel-rematch-go": {
        "eng": "That is the spirit! Here we go!",
        "es-419": "¡Ese es el espíritu! ¡Allá vamos!",
        "spa": "¡Ese es el espíritu! ¡Allá vamos!",
    },
    "duel-rematch-no": {
        "eng": "No problem. Come back whenever you want to fight again.",
        "es-419": "Sin problema. Vuelve cuando quieras pelear otra vez.",
        "spa": "Sin problema. Vuelve cuando quieras pelear otra vez.",
    },
    "duel-rematch-won": {
        "eng": "You did it again! The ring is still yours, champion.",
        "es-419": "¡Lo hiciste otra vez! El anillo sigue siendo tuyo, campeón.",
        "spa": "¡Lo has hecho otra vez! El anillo sigue siendo tuyo, campeón.",
    },
    "duel-rematch-fled": {
        "eng": "Leaving in the middle of the fight? The ring will wait for you.",
        "es-419": "¿Te vas a media pelea? El anillo te esperará.",
        "spa": "¿Te vas a media pelea? El anillo te esperará.",
    },
    "card-again": {
        "eng": "Good game, Tamer! Do you want a rematch?",
        "es-419": "¡Buena partida, Tamer! ¿Quieres la revancha?",
        "spa": "¡Buena partida, Domador! ¿Quieres la revancha?",
    },
    "card-rematch-go": {
        "eng": "Here we go, then! Cards on the table!",
        "es-419": "¡Allá vamos, entonces! ¡Cartas sobre la mesa!",
        "spa": "¡Allá vamos, entonces! ¡Cartas sobre la mesa!",
    },
    "card-rematch-no": {
        "eng": "All right. I will be here whenever you feel like it.",
        "es-419": "Está bien. Aquí estaré cuando quieras.",
        "spa": "Vale. Aquí estaré cuando quieras.",
    },
}
SIGN_HEADER = "{speaker-of:TALK04:19}"
TEXT_ABOUT = {
    "eng": "The lines of the Training Field's characters (named texts, docs/stages.md section 8). English is required.",
    "es-419": "Las líneas de los personajes del Campo de Entrenamiento (es-419, texto propio de este mod).",
    "spa": "Las líneas de los personajes del Campo de Entrenamiento (español de España, texto propio de este mod; el es-419 tiene el suyo).",
}


def write_texts(base):
    for lang in ("eng", "es-419", "spa"):
        folder = os.path.join(base, "text", lang)
        os.makedirs(folder, exist_ok=True)
        # the signs' lines start with the game's own sign header (TALK04 entry 19, read from the player's disc at run time; docs/stages.md section 8)
        doc = {"format": "stage-text-v1", "about": TEXT_ABOUT[lang],
               "texts": {k: (SIGN_HEADER + v[lang] if k.startswith("navi-") else v[lang]) for k, v in sorted(TEXTS.items())}}
        with open(os.path.join(folder, "stages.json"), "w", encoding="utf-8") as f:
            json.dump(doc, f, indent=2, ensure_ascii=False)
            f.write("\n")


def write_tables(base):
    folder = os.path.join(base, "tables")
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "field_encounters.json"), "w", encoding="utf-8") as f:
        json.dump({"format": "field_encounters-v1", "rows": {"%s:%s" % (NAME, k): v for k, v in encounter_rows().items()}}, f, indent=2, ensure_ascii=False)
        f.write("\n")




def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(MOD, "stages")
    for kind, builder in (("lower", build_lower), ("upper", build_upper), ("seabed", lambda: build_art(SEABED)), ("tunnel", lambda: build_art(TUNNEL))):
        s, start, n = builder()
        again, _, _ = builder()
        if (s.floor, s.areas, s.canvas) != (again.floor, again.areas, again.canvas):
            raise SystemExit("%s: building the layout twice gives different layers" % kind)
        s.report.append("same layers and picture when built twice")
        folder = os.path.join(out, kind)
        s.save(folder)
        doc = stage_json(kind, start, s) if kind in ("lower", "upper") else art_stage_json(SEABED if kind == "seabed" else TUNNEL, start, s)
        doc = keep_notes(doc, os.path.join(folder, "stage.json"))
        with open(os.path.join(folder, "stage.json"), "w", encoding="utf-8") as f:
            json.dump(doc, f, indent=2, ensure_ascii=False)
            f.write("\n")
        print("%s: %d x %d px, %d background parts, %d walkable 8 px blocks reached from the start %s" % (kind, s.w, s.h, len(s.parts), n, start))
        for line in s.report:
            print("  checked: " + line)
    base = os.path.dirname(os.path.abspath(out))
    write_tables(base)
    write_texts(base)
    write_sign(base)
    write_own_material(base)
    write_heart(base)


if __name__ == "__main__":
    main()
