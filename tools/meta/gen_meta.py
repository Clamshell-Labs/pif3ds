#!/usr/bin/env python3
"""Regenerate meta/banner.png (flat fallback banner) and meta/banner.wav.

The icon comes from gen_icon.py and the 3D banner from gen_banner.py.

These are original placeholder graphics drawn procedurally here (no game art),
so they are safe to commit. Requires Pillow. Usage: python3 tools/meta/gen_meta.py
"""
import math
import struct
import sys
import wave
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
META = ROOT / "meta"

# 5x7 bitmap glyphs for the letters we need.
GLYPHS = {
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
}


def draw_text(img, text, x, y, scale, color):
    d = ImageDraw.Draw(img)
    for ch in text:
        for r, row in enumerate(GLYPHS[ch]):
            for c, bit in enumerate(row):
                if bit == "1":
                    d.rectangle([x + c * scale, y + r * scale, x + (c + 1) * scale - 1, y + (r + 1) * scale - 1], fill=color)
        x += 6 * scale


def two_circles(img, cx, cy, r):
    d = ImageDraw.Draw(img)
    d.ellipse([cx - r - r // 2, cy - r, cx + r // 2, cy + r], fill=(255, 200, 64, 255))
    d.ellipse([cx - r // 2, cy - r, cx + r + r // 2, cy + r], fill=(96, 160, 255, 255))
    d.ellipse([cx - r // 2, cy - r // 2, cx + r // 2, cy + r // 2], fill=(240, 240, 240, 255))


def main():
    META.mkdir(exist_ok=True)
    banner = Image.new("RGBA", (256, 128), (0, 0, 0, 0))
    ImageDraw.Draw(banner).rounded_rectangle([8, 8, 247, 119], radius=12, fill=(24, 28, 42, 255))
    two_circles(banner, 64, 64, 30)
    draw_text(banner, "PIF-3DS", 120, 52, 3, (240, 240, 240, 255))
    banner.save(META / "banner.png")

    # 1.0 s two-tone chime, 22050 Hz mono 16-bit.
    rate = 22050
    frames = bytearray()
    for i in range(rate):
        t = i / rate
        f = 660.0 if t < 0.25 else 990.0
        env = math.exp(-4.0 * (t % 0.25 if t < 0.25 else t - 0.25))
        frames += struct.pack("<h", int(9000 * env * math.sin(2 * math.pi * f * t)))
    with wave.open(str(META / "banner.wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(frames))
    return 0


if __name__ == "__main__":
    sys.exit(main())
