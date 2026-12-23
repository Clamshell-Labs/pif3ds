#!/usr/bin/env python3
"""Turn a logo image into the launch screen record linked into the app.

Usage: python3 tools/meta/launch_logo.py <logo.png> <out.bin>

Same layout and limits as data.pak's LOGO record (D-061): u16 width, u16 height
(little endian), then RGBA8 rows; at most 240x160. `make launch-logo` runs this
on the Infinite Fusion logo; the result stays in build/ and is never committed.
Requires Pillow.
"""
import struct
import sys

from PIL import Image

MAX_W, MAX_H = 240, 160


def main(src, dst):
    logo = Image.open(src).convert("RGBA")
    bbox = logo.getchannel("A").getbbox()
    if bbox:
        logo = logo.crop(bbox)
    k = min(MAX_W / logo.width, MAX_H / logo.height, 1.0)
    size = (max(1, round(logo.width * k)), max(1, round(logo.height * k)))
    if size != logo.size:
        logo = logo.resize(size, Image.BOX)  # Pillow weighs the colours by alpha
    with open(dst, "wb") as f:
        f.write(struct.pack("<HH", *size) + logo.tobytes())
    print(f"wrote {dst} (logo {size[0]}x{size[1]})")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2]))
