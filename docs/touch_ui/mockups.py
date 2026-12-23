#!/usr/bin/env python3
"""Schematic mockups for docs/TOUCH_UI.md. No game assets: grey boxes stand
in for sprites and maps. Coordinates are the real 3DS pixel coordinates
(top 400x240, bottom 320x240); the PNGs are drawn at 2x for readability.

    python3 docs/touch_ui/mockups.py   # writes docs/touch_ui/*.png
"""
import os
from PIL import Image, ImageDraw, ImageFont

S = 2  # output scale
OUT = os.path.dirname(os.path.abspath(__file__))
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

# Theme tokens (same names as TOUCH_UI.md section 7.6)
BG = (16, 18, 26)
PANEL = (34, 38, 54)
PANEL_HI = (52, 58, 82)
EDGE = (84, 92, 124)
TEXT = (240, 240, 240)
DIM = (150, 156, 178)
ACCENT = (255, 200, 64)
PRIMARY = (64, 132, 228)
DANGER = (208, 72, 72)
OK = (72, 176, 96)
SCENE = (70, 96, 70)
TYPES = {"Electric": (232, 196, 40), "Rock": (176, 152, 80), "Water": (80, 132, 228),
         "Normal": (160, 160, 128), "Ground": (200, 168, 96), "Flying": (152, 140, 232),
         "Grass": (96, 184, 80), "Fire": (232, 112, 48)}

_fonts = {}


def font(px, bold=False):
    key = (px, bold)
    if key not in _fonts:
        _fonts[key] = ImageFont.truetype(BOLD if bold else FONT, px * S)
    return _fonts[key]


class Screen:
    def __init__(self, w, h, bg):
        self.w, self.h = w, h
        self.im = Image.new("RGB", (w * S, h * S), bg)
        self.d = ImageDraw.Draw(self.im)

    def rect(self, x, y, w, h, fill=None, outline=None, r=4, width=1):
        self.d.rounded_rectangle([x * S, y * S, (x + w) * S - 1, (y + h) * S - 1], radius=r * S,
                                 fill=fill, outline=outline, width=width * S)

    def text(self, x, y, s, px=10, color=TEXT, bold=False, anchor="la"):
        self.d.text((x * S, y * S), s, font=font(px, bold), fill=color, anchor=anchor)

    def button(self, x, y, w, h, label, sub=None, fill=PANEL, color=TEXT, glyph=None, focus=False,
               px=11, outline=EDGE):
        self.rect(x, y, w, h, fill=fill, outline=ACCENT if focus else outline, width=2 if focus else 1)
        cy = y + h / 2 - (5 if sub else 0)
        self.text(x + w / 2, cy, label, px, color, True, "mm")
        if sub:
            self.text(x + w / 2, cy + 13, sub, 8, DIM, False, "mm")
        if glyph:
            self.glyph(x + w - 13, y + 3, glyph)

    def glyph(self, x, y, g):
        w = 10 if len(g) == 1 else 6 + 5 * len(g)
        x = x + 10 - w
        self.d.rounded_rectangle([x * S, y * S, (x + w) * S, (y + 10) * S], radius=5 * S, fill=(0, 0, 0), outline=DIM)
        self.text(x + w / 2, y + 5, g, 7 if len(g) == 1 else 6, TEXT, True, "mm")

    def sprite(self, x, y, w, h, label):
        self.rect(x, y, w, h, fill=(90, 90, 110), outline=(130, 130, 150), r=2)
        self.d.line([x * S, y * S, (x + w) * S, (y + h) * S], fill=(110, 110, 130), width=S)
        self.d.line([x * S, (y + h) * S, (x + w) * S, y * S], fill=(110, 110, 130), width=S)
        self.text(x + w / 2, y + h / 2, label, 8, TEXT, False, "mm")

    def hp(self, x, y, w, frac):
        self.rect(x, y, w, 4, fill=(20, 20, 20), r=1)
        col = OK if frac > 0.5 else ACCENT if frac > 0.2 else DANGER
        self.rect(x, y, max(2, int(w * frac)), 4, fill=col, r=1)

    def footer(self, items):
        """Footer bar y 208..240: list of (x, w, label, glyph, style)."""
        self.rect(0, 208, 320, 32, fill=(24, 27, 38), r=0)
        for x, w, label, g, style in items:
            fill = PRIMARY if style == "primary" else PANEL
            self.button(x, 212, w, 24, label, fill=fill, glyph=g, px=10)

    def header(self, title, right=None):
        self.rect(0, 0, 320, 24, fill=(24, 27, 38), r=0)
        self.text(8, 12, title, 11, ACCENT, True, "lm")
        if right:
            self.text(312, 12, right, 9, DIM, False, "rm")

    def touch(self, x, y, label=None, left=False):
        """Draws a stylus/finger marker (annotation, not UI)."""
        r = 7
        self.d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], outline=(255, 80, 160), width=2 * S)
        self.d.ellipse([(x - 2) * S, (y - 2) * S, (x + 2) * S, (y + 2) * S], fill=(255, 80, 160))
        if label:
            if left:
                self.text(x - 10, y - 10, label, 8, (255, 120, 180), True, "ra")
            else:
                self.text(x + 10, y - 10, label, 8, (255, 120, 180), True)

    def arrow(self, x0, y0, x1, y1):
        self.d.line([x0 * S, y0 * S, x1 * S, y1 * S], fill=(255, 80, 160), width=2 * S)
        self.d.ellipse([(x1 - 3) * S, (y1 - 3) * S, (x1 + 3) * S, (y1 + 3) * S], fill=(255, 80, 160))


def scene_top(title="game view", dim=False):
    t = Screen(400, 240, SCENE)
    for gx in range(0, 400, 16):
        t.d.line([gx * S, 0, gx * S, 240 * S], fill=(64, 88, 64))
    for gy in range(0, 240, 16):
        t.d.line([0, gy * S, 400 * S, gy * S], fill=(64, 88, 64))
    t.sprite(192, 104, 16, 24, "")
    t.text(200, 20, title, 10, (220, 235, 220), True, "mm")
    if dim:
        ov = Image.new("RGBA", t.im.size, (0, 0, 0, 110))
        t.im = Image.alpha_composite(t.im.convert("RGBA"), ov).convert("RGB")
        t.d = ImageDraw.Draw(t.im)
    return t


def compose(name, title, top, bottom, notes=()):
    import textwrap
    pad = 24
    notes = [l for n in notes for l in textwrap.wrap(n, 78)]
    W = 400 * S + pad * 2 * S
    H = (240 + 240 + 24 + 40 + 14 * len(notes) + 12) * S
    im = Image.new("RGB", (W, H), (236, 236, 240))
    d = ImageDraw.Draw(im)
    d.text((pad * S, 10 * S), title, font=font(13 if len(title) < 52 else 11, True), fill=(30, 30, 40))
    y0 = 36 * S
    im.paste(top.im, (pad * S, y0))
    d.rectangle([pad * S - 2, y0 - 2, pad * S + 400 * S + 1, y0 + 240 * S + 1], outline=(40, 40, 50), width=2)
    by = y0 + 240 * S + 12 * S
    bx = pad * S + 40 * S
    im.paste(bottom.im, (bx, by))
    d.rectangle([bx - 2, by - 2, bx + 320 * S + 1, by + 240 * S + 1], outline=(40, 40, 50), width=2)
    ny = by + 240 * S + 10 * S
    for n in notes:
        d.text((pad * S, ny), n, font=font(9), fill=(50, 50, 60))
        ny += 14 * S
    im.save(os.path.join(OUT, name + ".png"))


# ---------------------------------------------------------------- overworld
def overworld():
    top = scene_top("Overworld: map at 1:1, message box when an event talks")
    b = Screen(320, 240, BG)
    b.header("Route 1", "Badges 0  ·  12:40")
    # party strip y 28..76
    names = ["Pikachu", "Onix/Pidgey", "Rattata", "", "", ""]
    for i in range(6):
        x = 6 + i * 52
        if names[i]:
            b.rect(x, 28, 48, 48, fill=PANEL, outline=EDGE)
            b.sprite(x + 8, 31, 32, 28, "icon")
            b.hp(x + 5, 64, 38, [0.9, 0.4, 0.15][i])
            b.text(x + 24, 72, "Lv" + str([7, 9, 4][i]), 7, DIM, False, "mm")
        else:
            b.rect(x, 28, 48, 48, outline=PANEL, r=4)
    # minimap y 80..168
    b.rect(6, 80, 308, 88, fill=(28, 40, 32), outline=EDGE)
    b.text(160, 124, "minimap (tap = full map overlay)", 9, DIM, False, "mm")
    b.rect(158, 110, 5, 5, fill=ACCENT, r=1)
    # dock y 176..236
    labels = [("Pokémon", "X"), ("Bag", None), ("Fuse", None), ("Save", None), ("More", None)]
    for i, (l, g) in enumerate(labels):
        b.button(6 + i * 62, 176, 58, 58, l, glyph=g, focus=(i == 0))
    b.touch(74, 52)
    compose("overworld", "Overworld: bottom = party at a glance, minimap, dock", top, b,
            ["Dock: 58x58 targets. X opens the dock with Pokémon focused (D-pad moves focus, B returns to walking).",
             "Party strip: tap opens that Pokémon's summary; drag one icon onto another swaps order."])


def choice():
    top = scene_top("Message box stays on top: \"Would you like to fuse them?\"")
    top.rect(8, 176, 384, 56, fill=(248, 248, 248), outline=(60, 60, 60))
    top.text(20, 190, "Would you like to fuse them?", 11, (40, 40, 40))
    b = Screen(320, 240, BG)
    b.header("Choose")
    b.button(8, 40, 148, 96, "Yes", glyph="A", focus=True, fill=PANEL_HI, px=16)
    b.button(164, 40, 148, 96, "No", glyph="B", px=16)
    b.text(160, 168, "More than 2 choices: one 304x36 row each (≤4),", 9, DIM, False, "mm")
    b.text(160, 182, "two columns of 148x36 for 5–8.", 9, DIM, False, "mm")
    b.touch(80, 90)
    compose("choice", "Event choices and Yes/No move to the bottom screen", top, b,
            ["While a message waits for A, the whole bottom screen is a \"tap to continue\" target (dock disabled)."])


# ---------------------------------------------------------------- summary M5
def summary():
    top = Screen(400, 240, (28, 32, 48))
    top.sprite(16, 24, 192, 192, "fusion sprite 96px at 2x")
    top.text(224, 30, "Pikanix", 16, TEXT, True)
    top.text(224, 52, "Lv 9   ♂", 11, DIM)
    top.rect(224, 70, 62, 16, fill=TYPES["Electric"], r=8)
    top.text(255, 78, "Electric", 9, (30, 30, 30), True, "mm")
    top.rect(292, 70, 62, 16, fill=TYPES["Rock"], r=8)
    top.text(323, 78, "Rock", 9, (30, 30, 30), True, "mm")
    top.text(224, 104, "Head", 9, DIM)
    top.sprite(224, 116, 40, 40, "")
    top.text(270, 136, "Pikachu", 10, TEXT, False, "lm")
    top.text(224, 166, "Body", 9, DIM)
    top.sprite(224, 178, 40, 40, "")
    top.text(270, 198, "Onix", 10, TEXT, False, "lm")
    b = Screen(320, 240, BG)
    tabs = ["Info", "Stats", "Moves", "Fusion"]
    for i, t in enumerate(tabs):
        b.button(i * 80, 0, 80, 32, t, fill=PANEL_HI if i == 1 else BG, outline=PANEL, px=11)
    b.rect(80, 29, 80, 3, fill=ACCENT, r=0)
    stats = [("HP", 31, 0.55), ("Attack", 18, 0.40), ("Defense", 34, 0.75), ("Sp. Atk", 15, 0.32),
             ("Sp. Def", 16, 0.34), ("Speed", 24, 0.52)]
    for i, (n, v, f) in enumerate(stats):
        y = 42 + i * 26
        col = OK if n == "Defense" else DANGER if n == "Sp. Atk" else TEXT
        b.text(12, y + 8, n, 10, col, False, "lm")
        b.text(118, y + 8, str(v), 10, TEXT, True, "rm")
        b.rect(128, y + 3, 176, 10, fill=PANEL, r=3)
        b.rect(128, y + 3, int(176 * f), 10, fill=PRIMARY, r=3)
    b.footer([(4, 56, "◀", "L", ""), (64, 56, "▶", "R", ""), (260, 56, "Back", "B", "")])
    b.arrow(250, 120, 190, 120)
    b.touch(190, 120, "swipe = next tab")
    compose("summary", "Summary (M5): identity on top, tabbed details below", top, b,
            ["Tabs 80x32 (tap, or swipe the content left/right; D-pad left/right). L/R or ◀ ▶ = previous/next Pokémon.",
             "Moves tab: tap a move to show its description on the top screen; drag a row onto another to reorder."])


# ---------------------------------------------------------------- battle M6
def battle_top(msg):
    t = Screen(400, 240, (120, 160, 200))
    t.rect(0, 150, 400, 90, fill=(140, 180, 110), r=0)
    t.sprite(250, 30, 96, 96, "foe 96px")
    t.sprite(50, 108, 96, 96, "back 96px")
    t.rect(16, 14, 150, 40, fill=(248, 248, 240), outline=(60, 60, 60))
    t.text(24, 24, "Pidgey  Lv5", 10, (30, 30, 30), True, "lm")
    t.hp(24, 38, 134, 0.7)
    t.rect(234, 140, 150, 44, fill=(248, 248, 240), outline=(60, 60, 60))
    t.text(242, 150, "Pikanix  Lv9", 10, (30, 30, 30), True, "lm")
    t.hp(242, 164, 134, 0.9)
    t.text(376, 176, "31/34", 8, (60, 60, 60), False, "rm")
    t.rect(8, 200, 384, 34, fill=(40, 44, 60), outline=(200, 200, 210))
    t.text(18, 217, msg, 11, TEXT, False, "lm")
    return t


def battle_command():
    b = Screen(320, 240, BG)
    b.button(8, 8, 304, 112, "FIGHT", fill=(170, 60, 60), px=20, focus=True)
    b.button(8, 128, 148, 60, "Bag", glyph=None)
    b.button(164, 128, 148, 60, "Pokémon")
    b.button(8, 196, 96, 38, "Run")
    b.button(112, 196, 200, 38, "Poké Ball ×5", sub=None, fill=(60, 64, 96), glyph="Y")
    compose("battle_command", "Battle (M6): command panel", battle_top("What will Pikanix do?"), b,
            ["FIGHT 304x112, Bag/Pokémon 148x60, Run 96x38. Wild battles add a quick-throw button for the last ball used (Y).",
             "D-pad: same layout, cursor starts on FIGHT. B behaves as upstream's command menu."])


def battle_moves():
    b = Screen(320, 240, BG)
    moves = [("Thunder Shock", "Electric", "30/30", "Super effective"), ("Rock Throw", "Rock", "15/15", ""),
             ("Growl", "Normal", "40/40", ""), ("Quick Attack", "Normal", "1/30", "")]
    for i, (n, t, pp, eff) in enumerate(moves):
        x, y = 8 + (i % 2) * 156, 8 + (i // 2) * 84
        c = TYPES[t]
        b.rect(x, y, 148, 78, fill=tuple(int(v * 0.55) for v in c), outline=ACCENT if i == 0 else c, width=2 if i == 0 else 1)
        b.text(x + 10, y + 18, n, 12, TEXT, True, "lm")
        b.rect(x + 10, y + 34, 58, 14, fill=c, r=7)
        b.text(x + 39, y + 41, t, 8, (30, 30, 30), True, "mm")
        b.text(x + 138, y + 41, "PP " + pp, 9, DANGER if pp.startswith("1/") else TEXT, False, "rm")
        if eff:
            b.text(x + 10, y + 64, eff, 8, ACCENT, True, "lm")
    b.footer([(4, 64, "Back", "B", ""), (244, 72, "Info", "Y", "")])
    b.rect(8, 178, 304, 26, fill=PANEL, r=4)
    b.text(160, 191, "Thunder Shock · Special · Pow 40 · Acc 100 · may paralyze", 8, DIM, False, "mm")
    b.touch(80, 46)
    compose("battle_moves", "Battle (M6): move buttons", battle_top("Pikanix used Thunder Shock!"), b,
            ["2x2 moves, 148x78 each, colored by type. Tap = use. Info (Y) toggles a details strip for the focused move.",
             "Effectiveness line only for species already seen this save (setting, default on)."])


# ---------------------------------------------------------------- party M7
def party():
    top = Screen(400, 240, (28, 32, 48))
    top.sprite(24, 24, 192, 192, "selected mon 2x")
    top.text(232, 40, "Onix/Pidgey", 15, TEXT, True)
    top.text(232, 62, "Lv 9  HP 12/40", 10, DIM)
    top.text(232, 84, "Holding: Oran Berry", 10, DIM)
    b = Screen(320, 240, BG)
    b.header("Pokémon", "drag to reorder")
    mons = [("Pikanix", 9, 0.9), ("Onix/Pidgey", 9, 0.3), ("Rattata", 4, 0.15), ("Pidgey", 3, 1.0), None, None]
    for i, m in enumerate(mons):
        x, y = 6 + (i % 2) * 156, 28 + (i // 2) * 60
        if not m:
            b.rect(x, y, 152, 56, outline=PANEL)
            continue
        b.rect(x, y, 152, 56, fill=PANEL_HI if i == 1 else PANEL, outline=ACCENT if i == 1 else EDGE, width=2 if i == 1 else 1)
        b.sprite(x + 4, y + 4, 40, 40, "")
        b.text(x + 50, y + 14, m[0], 10, TEXT, True, "lm")
        b.text(x + 146, y + 14, "Lv" + str(m[1]), 8, DIM, False, "rm")
        b.hp(x + 50, y + 30, 94, m[2])
    b.footer([(4, 64, "Back", "B", ""), (164, 72, "Summary", "A", ""), (240, 76, "Fuse", "X", "primary")])
    b.arrow(240, 130, 84, 72)
    b.touch(84, 72, "drop = swap")
    compose("party", "Party (M7): 2x3 cards, focused Pokémon on top", top, b,
            ["Tap a card = select (top updates) then an action sheet slides up: Summary, Switch, Item, Fuse with…, Unfuse, field moves.",
             "Drag a card onto another to swap. Buttons: A on a card, Switch, A on another card."])


def fusion():
    top = Screen(400, 240, (28, 32, 48))
    top.text(200, 16, "Preview", 10, DIM, True, "mm")
    top.sprite(16, 30, 192, 192, "result sprite 2x (live)")
    top.text(220, 36, "Pikanix", 16, ACCENT, True)
    top.text(220, 58, "Electric / Rock", 10, TEXT)
    rows = [("HP", 31, "+4"), ("Atk", 18, "-3"), ("Def", 34, "+21"), ("SpA", 15, "-7"), ("SpD", 16, "-2"), ("Spe", 24, "-8")]
    for i, (n, v, d) in enumerate(rows):
        y = 84 + i * 20
        top.text(220, y, n, 10, DIM)
        top.text(290, y, str(v), 10, TEXT, True, "ra")
        top.text(300, y, d + " vs head", 9, OK if d.startswith("+") else DANGER)
    b = Screen(320, 240, BG)
    b.header("DNA Splicers", "pick head and body")
    b.rect(8, 30, 132, 96, fill=PANEL, outline=TYPES["Electric"], width=2)
    b.text(74, 42, "HEAD", 10, ACCENT, True, "mm")
    b.sprite(50, 52, 48, 48, "Pikachu")
    b.text(74, 112, "name, type 1, Sp.A/Sp.D/HP", 7, DIM, False, "mm")
    b.button(144, 58, 32, 40, "⇄", glyph=None, px=14)
    b.rect(180, 30, 132, 96, fill=PANEL, outline=EDGE, width=2)
    b.text(246, 42, "BODY", 10, ACCENT, True, "mm")
    b.rect(222, 52, 48, 48, outline=DIM, r=4)
    b.text(246, 76, "drop here", 8, DIM, False, "mm")
    b.text(246, 112, "type 2, Atk/Def/Spe", 7, DIM, False, "mm")
    for i in range(6):
        x = 8 + i * 52
        b.rect(x, 140, 48, 56, fill=PANEL if i < 4 else BG, outline=EDGE if i < 4 else PANEL)
        if i < 4:
            b.sprite(x + 4, 144, 40, 36, "")
            b.text(x + 24, 189, ["Pikachu", "Onix", "Rattata", "Pidgey"][i], 7, DIM if i == 0 else TEXT, False, "mm")
    b.footer([(4, 64, "Cancel", "B", ""), (216, 100, "Fuse!", "START", "primary")])
    b.arrow(76, 168, 246, 76)
    b.touch(246, 76, "drag Onix to BODY", left=True)
    compose("fusion", "Fusion (M7): drag to head/body, live preview on the top screen", top, b,
            ["⇄ swaps head and body and the preview flips immediately. Buttons: A on a party icon fills the first empty slot;",
             "D-pad up into a slot then A clears it. Fuse! needs both slots; then the normal Yes/No confirm (as upstream)."])


def bag():
    top = scene_top("", dim=False)
    top = Screen(400, 240, (28, 32, 48))
    top.sprite(24, 40, 48, 48, "icon")
    top.text(88, 50, "Potion", 16, TEXT, True)
    top.text(88, 74, "×3", 11, DIM)
    top.text(24, 110, "A spray-type medicine for treating wounds.", 11, TEXT)
    top.text(24, 128, "It can be used to restore 20 HP to a Pokémon.", 11, TEXT)
    b = Screen(320, 240, BG)
    pockets = ["Items", "Meds", "Balls", "TMs", "Berries", "Key"]
    for i, p in enumerate(pockets):
        b.button(i * 53 + (1 if i else 0), 0, 53, 28, p, fill=PANEL_HI if i == 1 else BG, outline=PANEL, px=8)
    b.rect(54, 25, 53, 3, fill=ACCENT, r=0)
    items = [("Potion", 3), ("Antidote", 1), ("Paralyze Heal", 2), ("Awakening", 1), ("Super Potion", 1)]
    for i, (n, q) in enumerate(items):
        y = 32 + i * 34
        b.rect(4, y, 296, 32, fill=PANEL_HI if i == 0 else PANEL, outline=ACCENT if i == 0 else EDGE, width=2 if i == 0 else 1)
        b.sprite(10, y + 4, 24, 24, "")
        b.text(42, y + 16, n, 11, TEXT, False, "lm")
        b.text(292, y + 16, "×" + str(q), 10, DIM, False, "rm")
    b.rect(306, 32, 10, 168, fill=PANEL, r=4)
    b.rect(306, 32, 10, 70, fill=EDGE, r=4)
    b.footer([(4, 64, "Back", "B", ""), (164, 72, "Use", "A", "primary"), (240, 76, "Give", "X", "")])
    b.arrow(150, 170, 150, 110)
    b.touch(150, 110, "drag = scroll")
    compose("bag", "Bag (M7): pockets and list below, item details on top", top, b,
            ["Rows 296x32 (5 visible). Drag scrolls with momentum; tap selects; tapping the selected row again = Use.",
             "L/R or tapping a pocket tab changes pocket; swipe left/right on the list does too."])


def keyboard():
    top = scene_top("Naming: the message on top asks the question")
    b = Screen(320, 240, BG)
    b.header("Your name?", "7/12")
    b.rect(8, 30, 304, 36, fill=(248, 248, 248), r=4)
    b.text(16, 48, "Red_", 16, (30, 30, 30), True, "lm")
    rows = ["QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"]
    for r, row in enumerate(rows):
        off = 8 + r * 16
        for i, ch in enumerate(row):
            b.button(off + i * 30, 76 + r * 34, 28, 32, ch, px=11)
    b.button(8, 178, 56, 28, "⇧ abc", px=9)
    b.button(70, 178, 148, 28, "space", px=9)
    b.button(224, 178, 88, 28, "⌫", glyph="B", px=11)
    b.footer([(4, 92, "Default", "Y", ""), (224, 92, "OK", "START", "primary")])
    compose("keyboard", "Text entry (player name, nicknames)", top, b,
            ["Keys 28x32 (30 px pitch). D-pad moves a key cursor, A types, B deletes, START = OK."])


if __name__ == "__main__":
    overworld(); choice(); summary(); battle_command(); battle_moves(); party(); fusion(); bag(); keyboard()
    print("wrote", sorted(f for f in os.listdir(OUT) if f.endswith(".png")))
