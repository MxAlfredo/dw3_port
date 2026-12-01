#!/usr/bin/env python3
"""The Digimon Lab pictures of the betamon-pack's three forms (digimon/<form>/lab.png, 32x32, 4 bits, index 0 transparent).

Everything comes from the pack's own art (nothing from the game disc: ADR-001):
  betamon        the first cell of partners/betamon/portrait.png, as it is
  megaseadramon  the river MegaSeadramon's first frame (sprites/river-digimon/000.png), fitted into 32x32
  seadramon      the river frame 012 turned to face the other way and tinted blue-green: a stand-in made from the same art
A modder can overwrite the three lab.png files with any 32x32 indexed PNG (at most 16 colours, colour 0 transparent): the Studio's
"Lab picture" import makes one from any picture. Needs only Pillow. Run: python3 tools/make_lab_art.py
"""
import colorsys
import os
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PACK = os.path.normpath(os.path.join(HERE, ".."))
SIDE = 32


def fit(im):
    """RGBA of any size into a SIDE x SIDE RGBA: cropped to its pixels, scaled to fit, centred, feet at the bottom."""
    box = im.getchannel("A").point(lambda a: 255 if a >= 128 else 0).getbbox()
    im = im.crop(box)
    k = min(SIDE / im.width, SIDE / im.height)
    im = im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
    out = Image.new("RGBA", (SIDE, SIDE), (0, 0, 0, 0))
    out.paste(im, ((SIDE - im.width) // 2, SIDE - im.height))
    return out


def tint(im, hue):
    px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            r, g, b, a = px[x, y]
            h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
            r, g, b = (round(c * 255) for c in colorsys.hsv_to_rgb(hue, min(1, s * 1.1), v))
            px[x, y] = (r, g, b, a)
    return im


def save(im, path):
    """RGBA -> indexed 4-bit PNG: colour 0 transparent, at most 15 more colours (5 bits a channel, as the game keeps them)."""
    mask = im.getchannel("A").point(lambda a: 255 if a >= 128 else 0)
    rgb = Image.new("RGB", im.size, (0, 0, 0))
    rgb.paste(im.convert("RGB"), mask=mask)
    q = rgb.quantize(colors=15, method=Image.MEDIANCUT)
    pal = q.getpalette()[:45]
    out = Image.new("P", im.size, 0)
    out.putpalette([0, 0, 0] + [(c >> 3) << 3 | (c >> 5) for c in pal])
    qp, op, mp = q.load(), out.load(), mask.load()
    for y in range(im.height):
        for x in range(im.width):
            if mp[x, y]:
                op[x, y] = qp[x, y] + 1
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path, bits=4, transparency=0, optimize=False)


def main():
    cell = Image.open(os.path.join(PACK, "partners", "betamon", "portrait.png")).convert("RGBA").crop((0, 0, SIDE, SIDE))
    river = lambda n: Image.open(os.path.join(PACK, "sprites", "river-digimon", n)).convert("RGBA")
    mega = fit(river("000.png"))
    sea = tint(fit(river("012.png").transpose(Image.FLIP_LEFT_RIGHT)), 0.5)
    for name, im in (("betamon", cell), ("megaseadramon", mega), ("seadramon", sea)):
        save(im, os.path.join(PACK, "digimon", name, "lab.png"))
        print("digimon/%s/lab.png" % name)


if __name__ == "__main__":
    sys.exit(main())
