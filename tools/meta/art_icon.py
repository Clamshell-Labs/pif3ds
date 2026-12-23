#!/usr/bin/env python3
"""Frame an artwork image as the 48x48 HOME Menu icon.

Usage: python3 tools/meta/art_icon.py <art.png> <out.png> [--preview <big.png>]

Draws a rounded tile with a diagonal Fusion Lab teal gradient, a soft top sheen
and a two-tone border, then the artwork (trimmed to its alpha, fitted with a
margin, with a soft drop shadow). Everything is drawn at 8x and reduced once
with Lanczos, so edges are smooth. No text. `make home-menu-art` runs this on
the DNA Splicer artwork; the result stays in build/ and is never committed.
Requires Pillow.
"""
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZE = 48
S = 8                      # supersampling factor
BIG = SIZE * S
RADIUS = 10 * S
BORDER = 2 * S

TOP_LEFT = (104, 220, 226)     # light Fusion Lab teal
BOTTOM_RIGHT = (20, 108, 118)  # deep teal
EDGE_OUT = (10, 52, 60)
EDGE_IN = (150, 236, 240)


def rounded_mask(size, inset, radius):
    m = Image.new("L", (size, size), 0)
    ImageDraw.Draw(m).rounded_rectangle([inset, inset, size - 1 - inset, size - 1 - inset],
                                        radius=radius, fill=255)
    return m


def gradient():
    # diagonal blend: t = (x + y) / (2 * BIG)
    small = Image.new("RGB", (64, 64))
    px = small.load()
    for y in range(64):
        for x in range(64):
            t = (x + y) / 126
            px[x, y] = tuple(round(a + (b - a) * t) for a, b in zip(TOP_LEFT, BOTTOM_RIGHT))
    return small.resize((BIG, BIG), Image.BICUBIC)


def build(art_path):
    tile = Image.new("RGBA", (BIG, BIG), (0, 0, 0, 0))
    # border: dark outer ring, then a thin light inner ring, then the gradient face
    tile.paste((*EDGE_OUT, 255), (0, 0), rounded_mask(BIG, 0, RADIUS))
    tile.paste((*EDGE_IN, 255), (0, 0), rounded_mask(BIG, BORDER, RADIUS - BORDER))
    face = rounded_mask(BIG, BORDER + S, RADIUS - BORDER - S)
    tile.paste(gradient(), (0, 0), face)

    # soft sheen across the top half
    sheen = Image.new("L", (BIG, BIG), 0)
    ImageDraw.Draw(sheen).ellipse([-BIG // 3, -BIG // 2, BIG + BIG // 3, BIG // 2], fill=60)
    sheen = ImageChops.multiply(sheen, face)
    tile.paste((255, 255, 255, 255), (0, 0), sheen)

    art = Image.open(art_path).convert("RGBA")
    bbox = art.getchannel("A").getbbox()
    if bbox:
        art = art.crop(bbox)
    box = BIG - 2 * (BORDER + 4 * S)
    k = min(box / art.width, box / art.height)
    art = art.resize((round(art.width * k), round(art.height * k)), Image.LANCZOS)
    x = (BIG - art.width) // 2
    y = (BIG - art.height) // 2

    shadow = Image.new("RGBA", (BIG, BIG), (0, 0, 0, 0))
    a = art.getchannel("A").point(lambda v: v * 0.45)
    shadow.paste((4, 36, 44, 255), (x + S, y + 2 * S), a)
    shadow = shadow.filter(ImageFilter.GaussianBlur(2 * S))
    shadow.putalpha(ImageChops.multiply(shadow.getchannel("A"), face))
    tile.alpha_composite(shadow)
    tile.alpha_composite(art, (x, y))
    return tile


def main(argv):
    if len(argv) not in (3, 5):
        sys.exit(__doc__)
    big = build(argv[1])
    big.resize((SIZE, SIZE), Image.LANCZOS).save(argv[2])
    print(f"wrote {argv[2]}")
    if len(argv) == 5 and argv[3] == "--preview":
        big.save(argv[4])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
