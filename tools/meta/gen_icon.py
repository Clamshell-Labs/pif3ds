#!/usr/bin/env python3
"""Build meta/icon.png: the 48x48 HOME Menu icon.

The code-drawn splicer (tools/meta/splicer.py, not the banner's model), drawn at
the item icon's 45-degree angle and posterised to hand-picked 3-step ramps with a
1 px outline, over a Fusion Lab teal tile, with "PIF-3DS" in a 5x7 pixel face.
Everything sits on one 1x pixel grid (no scaling).

Requires Pillow and numpy. Usage: python3 tools/meta/gen_icon.py
"""
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))

import banner_scene as scene  # noqa: E402

OUT = ROOT / "meta" / "icon.png"
SIZE = 48

# Hue-shifted ramps: shadow, mid, light (shadows lean blue, lights lean warm).
RAMPS = {
    "white": [(136, 132, 184), (200, 200, 232), (248, 248, 255)],
    "lilac": [(112, 108, 160), (160, 156, 208), (208, 208, 240)],
    "lilac_dark": [(88, 84, 136), (128, 124, 176), (168, 164, 216)],
    "rim": [(120, 116, 168), (184, 184, 224), (232, 232, 252)],
    "gem": [(200, 144, 32), (240, 200, 56), (255, 240, 136)],
    "gem_dark": [(168, 112, 32), (208, 160, 40), (240, 200, 56)],
}
OUTLINE = (24, 32, 56)

BG_TOP = (72, 192, 200)      # Fusion Lab teal
BG_BOTTOM = (24, 127, 136)   # Fusion Lab deep teal
TEXT = (248, 248, 248)
TEXT_EDGE = (16, 60, 72)

GLYPHS = {
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "-": ["000", "000", "000", "111", "000", "000", "000"],
}


def ramp(name):
    def pick(level):  # level = diffuse term n . -L
        r = RAMPS[name]
        return r[0] if level < 0.25 else r[1] if level < 0.7 else r[2]
    return pick


def splicer_layer(box):
    """Rasterise the splicer orthographically into box = (x0, y0, x1, y1), keeping its aspect."""
    # Flatter than the banner (only a slight lean), like the item sprite.
    tilt = scene.rot_z(math.radians(45)) @ scene.rot_y(math.radians(-12))
    tris = scene.splicer_world_tris(angle=1.0, pos=(0.0, 0.0, 0.0), tilt=tilt)
    pts = np.concatenate([t for t, _ in tris])
    lo, hi = pts[:, :2].min(0), pts[:, :2].max(0)
    x0, y0, x1, y1 = box
    s = min((x1 - x0) / (hi[0] - lo[0]), (y1 - y0) / (hi[1] - lo[1]))
    cx, cy = (lo + hi) / 2

    def ortho(p, w, h):
        sx = (x0 + x1) / 2 + (p[:, 0] - cx) * s
        sy = (y0 + y1) / 2 - (p[:, 1] - cy) * s
        return np.stack([sx, sy], 1), -p[:, 2]

    flat = {name: ramp(name) for name in RAMPS}
    img, _ = scene.rasterise(tris, SIZE, SIZE, flat=flat, eye_proj=ortho)
    return img


def outline(img, colour):
    a = img[:, :, 3] > 0
    grow = a.copy()
    grow[1:, :] |= a[:-1, :]
    grow[:-1, :] |= a[1:, :]
    grow[:, 1:] |= a[:, :-1]
    grow[:, :-1] |= a[:, 1:]
    out = img.copy()
    out[grow & ~a] = (*colour, 255)
    return out


def text_layer(text, x, y):
    ink = np.zeros((SIZE, SIZE), bool)
    for ch in text:
        g = GLYPHS[ch]
        for r, row in enumerate(g):
            for c, bit in enumerate(row):
                if bit == "1":
                    ink[y + r, x + c] = True
        x += len(g[0]) + 1
    img = np.zeros((SIZE, SIZE, 4), np.uint8)
    img[ink] = (*TEXT, 255)
    return outline(img, TEXT_EDGE)


def text_width(text):
    return sum(len(GLYPHS[ch][0]) + 1 for ch in text) - 1


def background():
    """Two-tone teal with a 2-row checker dither seam, plus a 1 px darker rim."""
    img = np.zeros((SIZE, SIZE, 4), np.uint8)
    img[:] = (*BG_TOP, 255)
    img[30:] = (*BG_BOTTOM, 255)
    for y in (28, 29):
        for x in range(SIZE):
            if (x + y) % 2:
                img[y, x] = (*BG_BOTTOM, 255)
    for y in (30, 31):
        for x in range(SIZE):
            if (x + y) % 2 == 0 and y == 30:
                img[y, x] = (*BG_TOP, 255)
    return img


def main():
    bg = Image.fromarray(background(), "RGBA")
    spl = outline(splicer_layer((3, 2, 45, 34)), OUTLINE)
    bg.alpha_composite(Image.fromarray(spl, "RGBA"))
    label = "PIF-3DS"
    tx = (SIZE - text_width(label)) // 2
    bg.alpha_composite(Image.fromarray(text_layer(label, tx, 38), "RGBA"))
    bg.save(OUT)
    print(f"wrote {OUT.relative_to(ROOT)}")
    if "--preview" in sys.argv:
        prev = ROOT / "build" / "meta"
        prev.mkdir(parents=True, exist_ok=True)
        bg.resize((SIZE * 8, SIZE * 8), Image.NEAREST).save(prev / "icon_8x.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
