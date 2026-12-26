#!/usr/bin/env python3
"""Make the Windows converter's .ico: the game's icon with a "convert" badge.

Usage: python3 tools/meta/converter_icon.py <art.png> <out.ico>

The tile is the one art_icon.py draws for the HOME Menu. The badge, two opposite
arrows on gold, sits in the corner the splicer leaves free and tells the two
apart. It is drawn by hand for each small size, because a scaled one blurs, and
with smooth edges for the large ones, like the splicer there.
Like the HOME Menu icon, the result stays in build/ and is never committed.
Requires Pillow.
"""
import sys

from PIL import Image, ImageDraw

import art_icon

INK = (10, 52, 60, 255)      # art_icon.EDGE_OUT
GOLD = (250, 208, 72, 255)
SHINE = (255, 238, 160, 255)
SHADE = (206, 146, 36, 255)

# The upper arrow; the lower one is the same turned around.
ARROW_BIG = ["......##...",
             "......####.",
             "###########",
             "###########",
             "......####.",
             "......##..."]
ARROW_MID = ["....#..",
             "....##.",
             "#######",
             "....##.",
             "....#.."]
ARROW_SMALL = ["...#.",
               "#####",
               "...#."]

# icon size: (arrow, gap between the arrows, padding to the outline, pixels from the tile's edge)
BADGES = {16: (ARROW_SMALL, 1, 0, 0), 20: (ARROW_SMALL, 1, 1, 0), 24: (ARROW_MID, 0, 1, 0),
          32: (ARROW_MID, 1, 1, 1), 40: (ARROW_BIG, 0, 1, 2), 48: (ARROW_BIG, 1, 1, 3)}
SCALED = (64, 128, 256)      # reduced from an 8x drawing


def pixel_badge(arrow, gap, pad):
    glyph = arrow + ["." * len(arrow[0])] * gap + [row[::-1] for row in arrow]
    h = len(glyph) + 2 * pad + 2
    w = h - (h - len(glyph[0])) % 2            # nearly square, with the glyph centred
    im = Image.new("RGBA", (w, h), INK)
    im.paste(GOLD, (1, 1, w - 1, h - 1))
    if pad:
        im.paste(SHINE, (1, 1, w - 1, 2))
        im.paste(SHADE, (1, h - 2, w - 1, h - 1))
    # round the corners: clear the outermost pixels and move the outline in
    clear = [(0, 0), (1, 0), (0, 1)] if h > 11 else [(0, 0)]
    for points, color in ((clear, (0, 0, 0, 0)), ([(1, 1)] if h > 11 else [], INK)):
        for x, y in points:
            for q in ((x, y), (w - 1 - x, y), (x, h - 1 - y), (w - 1 - x, h - 1 - y)):
                im.putpixel(q, color)
    ox, oy = (w - len(glyph[0])) // 2, (h - len(glyph)) // 2
    for y, row in enumerate(glyph):
        for x, c in enumerate(row):
            if c == "#":
                im.putpixel((ox + x, oy + y), INK)
    return im


def smooth_badge():
    """The badge for the 8x drawing, in the proportions of the 48 px one."""
    s = art_icon.S
    side = 17 * s
    im = Image.new("RGBA", (side, side), (0, 0, 0, 0))

    def layer(color, box, radius):
        m = Image.new("L", im.size, 0)
        ImageDraw.Draw(m).rounded_rectangle([round(v * s) for v in box], radius=round(radius * s), fill=255)
        im.paste(color, (0, 0), m)

    end = 17 - 1 / s
    layer(INK, (0, 0, end, end), 5)
    layer(SHADE, (1, 1, end - 1, end - 1), 4)
    layer(SHINE, (1, 1, end - 1, end - 1.8), 4)
    layer(GOLD, (1, 1.8, end - 1, end - 1.8), 3.6)
    d = ImageDraw.Draw(im)
    up = [(3, 4.8), (9, 4.8), (9, 2.9), (14, 5.8), (9, 8.7), (9, 6.8), (3, 6.8)]
    for points in (up, [(17 - x, 17 - y) for x, y in up]):
        d.polygon([(round(x * s), round(y * s)) for x, y in points], fill=INK)
    return im


def place(tile, b, edge):
    tile.alpha_composite(b, (tile.width - b.width - edge, tile.height - b.height - edge))
    return tile


def icons(art_path):
    big = art_icon.build(art_path)
    out = [place(big.resize((n, n), Image.LANCZOS), pixel_badge(*spec), edge)
           for n, (*spec, edge) in BADGES.items()]
    place(big, smooth_badge(), 3 * art_icon.S)
    return out + [big.resize((n, n), Image.LANCZOS) for n in SCALED]


def main(argv):
    if len(argv) != 3:
        sys.exit(__doc__)
    images = icons(argv[1])
    images[-1].save(argv[2], format="ICO", sizes=[i.size for i in images], append_images=images[:-1])
    print(f"wrote {argv[2]}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
