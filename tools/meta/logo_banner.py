#!/usr/bin/env python3
"""Fit a logo image into the 256x128 HOME Menu banner image.

Usage: python3 tools/meta/logo_banner.py <logo.png> <out.png>

The logo is scaled (Lanczos) to fit inside the banner with a small margin and
centred on a transparent background. `make logo-banner` runs this on the
Infinite Fusion logo; the result stays in build/ and is never committed.
Requires Pillow.
"""
import sys

from PIL import Image

W, H = 256, 128
MARGIN = 2


def main(src, dst):
    logo = Image.open(src).convert("RGBA")
    bbox = logo.getchannel("A").getbbox()
    if bbox:
        logo = logo.crop(bbox)
    k = min((W - 2 * MARGIN) / logo.width, (H - 2 * MARGIN) / logo.height)
    size = (max(1, round(logo.width * k)), max(1, round(logo.height * k)))
    logo = logo.resize(size, Image.LANCZOS)
    out = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    out.alpha_composite(logo, ((W - size[0]) // 2, (H - size[1]) // 2))
    out.save(dst)
    print(f"wrote {dst} (logo {size[0]}x{size[1]})")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2]))
