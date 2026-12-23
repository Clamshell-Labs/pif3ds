#!/usr/bin/env python3
"""Write build/packs/ui.pak: the game's Power Green pixel fonts as 1x glyph atlases (D-062).

    python3 tools/skin/ui_pack.py --game /path/to/infinitefusion --out build/packs/ui.pak

The fonts are the user's own game files (Fonts/power green*.ttf), so like every
other pack this one is built on the user's PC and never committed. Power Green
is drawn on a 64-unit grid at 832 units per em: at 13 px (11 px for the small
cut) every outline edge lands on a whole pixel, so a 1-bit rasterisation is the
exact bitmap font the PC game shows.
"""
import argparse
import os
import struct
import sys
import zlib

from PIL import Image, ImageDraw, ImageFont

FONTS = [(b'FNT0', 'power green.ttf', 13), (b'FNT1', 'power green small.ttf', 11)]
CODEPOINTS = list(range(32, 127)) + list(range(160, 256)) + [0x2640, 0x2642, 0x2026, 0x2018, 0x2019, 0x201C, 0x201D,
                                                             0x25BC, 0x25B2, 0x25B6, 0x25C0, 0x2190, 0x2192, 0x2191,
                                                             0x2193, 0x00D7, 0x2605]


TRI_D = ['#######', '.#####.', '..###..', '...#...']
TRI_U = TRI_D[::-1]
TRI_R = ['#...', '##..', '###.', '####', '###.', '##..', '#...']
TRI_L = [r[::-1] for r in TRI_R]
HAND = {13: [(0x25BC, TRI_D, 5), (0x25B2, TRI_U, 5), (0x25B6, TRI_R, 3), (0x25C0, TRI_L, 3),
             (0x2026, ['#.#.#'], 10), (0x2018, ['.#', '#.', '#.'], 1), (0x2019, ['.#', '.#', '#.'], 1),
             (0x201C, ['.#.#', '#.#.', '#.#.'], 1), (0x201D, ['.#.#', '.#.#', '#.#.'], 1)],
        11: [(0x25BC, ['#####', '.###.', '..#..'], 4), (0x25B2, ['..#..', '.###.', '#####'], 4),
             (0x25B6, ['#..', '##.', '###', '##.', '#..'], 2), (0x25C0, ['..#', '.##', '###', '.##', '..#'], 2),
             (0x2026, ['#.#.#'], 8), (0x2018, ['.#', '#.'], 1), (0x2019, ['.#', '#.'], 1),
             (0x201C, ['.#.#', '#.#.'], 1), (0x201D, ['.#.#', '#.#.'], 1)]}


def glyphs(path, size):
    f = ImageFont.truetype(path, size)
    out = []
    for cp in CODEPOINTS:
        ch = chr(cp)
        try:
            if cp != 32 and f.getmask(ch).getbbox() is None:
                continue
        except Exception:
            continue
        adv = int(round(f.getlength(ch)))
        W, H = adv + 16, size * 2 + 8
        im = Image.new('L', (W, H), 0)
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        d.text((4, 4), ch, font=f, fill=255, anchor='la')
        bb = im.getbbox()
        if bb is None:
            out.append((cp, None, 0, 0, adv))
            continue
        out.append((cp, im.crop(bb), bb[0] - 4, bb[1] - 4, adv))
    # A missing glyph comes out as the font's .notdef box: drop those (outside ASCII,
    # where the box happens to equal a real glyph), then add the few symbols the UI
    # needs that Power Green lacks, drawn by hand on the same grid.
    nd = Image.new('L', (size * 2, size * 2), 0)
    ImageDraw.Draw(nd).text((4, 4), chr(0xE000), font=f, fill=255, anchor='la')
    nd = nd.crop(nd.getbbox()).tobytes() if nd.getbbox() else b''
    out = [g for g in out if g[0] < 127 or g[1] is None or g[1].tobytes() != nd]
    have = {g[0] for g in out}
    for cp, rows, oy in HAND.get(size, []):
        if cp in have:
            continue
        im = Image.new('L', (len(rows[0]), len(rows)), 0)
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch == '#':
                    im.putpixel((x, y), 255)
        out.append((cp, im, 0, oy, len(rows[0]) + 1))
    return out, f


def atlas(gl):
    W = 256
    x = y = rowh = 0
    place = []
    for cp, im, ox, oy, adv in gl:
        if im is None:
            place.append((cp, 0, 0, 0, 0, ox, oy, adv))
            continue
        if x + im.width > W:
            x, y, rowh = 0, y + rowh + 1, 0
        place.append((cp, x, y, im.width, im.height, ox, oy, adv))
        x += im.width + 1
        rowh = max(rowh, im.height)
    H = y + rowh
    a = Image.new('L', (W, max(1, H)), 0)
    for (cp, im, *_), (_, px, py, *_r) in zip(gl, place):
        if im is not None:
            a.paste(im, (px, py))
    return a, place


def record(path, size):
    gl, f = glyphs(path, size)
    a, place = atlas(gl)
    asc, desc = f.getmetrics()
    head = struct.pack('<HBBHH', len(place), size, asc, a.width, a.height)
    tab = b''.join(struct.pack('<IHHBBbbBBH', cp, x, y, w, h, ox, oy, adv, 0, 0) for cp, x, y, w, h, ox, oy, adv in
                   sorted(place))
    return head + tab + bytes(1 if v else 0 for v in a.tobytes())


def write_pack(out, recs, kind=5):
    toc_off = 32
    body = b''
    entries = []
    off = toc_off + 16 * len(recs)
    off = (off + 15) // 16 * 16
    data_start = off
    for cc, payload in recs:
        entries.append((cc, data_start + len(body), len(payload)))
        body += payload
        body += b'\0' * ((16 - len(body) % 16) % 16)
    toc = b''.join(struct.pack('<4sIII', cc, o, n, 0) for cc, o, n in entries)
    rest = toc + b'\0' * (data_start - toc_off - len(toc)) + body
    total = 32 + len(rest)
    crc = zlib.crc32(rest) & 0xFFFFFFFF
    head = struct.pack('<4sHHIIII8s', b'PIFK', 1, kind, len(recs), toc_off, crc, total, b'\0' * 8)
    with open(out, 'wb') as fh:
        fh.write(head + rest)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True)
    ap.add_argument('--out', required=True)
    o = ap.parse_args()
    recs = []
    for cc, name, size in FONTS:
        p = os.path.join(o.game, 'Fonts', name)
        if not os.path.exists(p):
            print(f'ui_pack: {p} missing, skipping', file=sys.stderr)
            continue
        recs.append((cc, record(p, size)))
    if not recs:
        return 1
    write_pack(o.out, recs)
    print(f'ui.pak: {len(recs)} fonts -> {o.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
