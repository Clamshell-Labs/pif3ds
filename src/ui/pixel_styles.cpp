#include <algorithm>
#include <cmath>
#include <iterator>

#include "ui/pixel_kit.h"

// The pieces of Johto Touch, Kanto Classic and Unova Sleek (D-132), by the rules
// of the design kit that drew their mockups (project files, ui-art-direction).
namespace pif::ui::px {

using namespace kit;

namespace {
template <int H>
struct LabelGlyph {
  int cp;
  int w;
  uint16_t rows[H];  // leftmost pixel in the highest bit
};
#include "ui/pixel_styles_art.inc"

constexpr uint32_t kNight = 0x101820FFu;  // Johto Touch's outline

int hex(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

void fill(Image& a, int x0, int y0, int w, int h, uint32_t c) {
  for (int y = y0; y < y0 + h; ++y)
    for (int x = x0; x < x0 + w; ++x)
      if (a.in(x, y)) a.at(x, y) = c;
}

void paint(Image& a, const Mask& m, uint32_t c, int x0 = 0, int y0 = 0) {
  for (int y = 0; y < m.h; ++y)
    for (int x = 0; x < m.w; ++x)
      if (m.get(x, y) && a.in(x0 + x, y0 + y)) a.at(x0 + x, y0 + y) = c;
}

Mask erode(const Mask& m, int times = 1) {
  Mask o = m;
  for (; times > 0; --times) {
    const Mask e = edge4(o);
    for (size_t i = 0; i < o.m.size(); ++i) o.m[i] = o.m[i] && !e.m[i];
  }
  return o;
}

// The pixels with a neighbour outside, corners included.
Mask edge8(const Mask& m) {
  Mask e(m.w, m.h);
  for (int y = 0; y < m.h; ++y)
    for (int x = 0; x < m.w; ++x) {
      bool inner = m.get(x, y);
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) inner = inner && m.get(x + dx, y + dy);
      e.set(x, y, m.get(x, y) && !inner);
    }
  return e;
}

Mask ellipse(int w, int h) {
  Mask m(w, h);
  const double a = w / 2.0, b = h / 2.0;
  for (int y = 0; y < h; ++y) {
    const double dy = (y + .5 - b) / b, hw = a * std::sqrt(std::max(0.0, 1 - dy * dy));
    for (int x = static_cast<int>(std::nearbyint(a - hw)); x < static_cast<int>(std::nearbyint(a + hw)); ++x) m.set(x, y, true);
  }
  return m;
}

template <int H>
const LabelGlyph<H>* find_glyph(const LabelGlyph<H>* font, int n, int cp) {
  for (int i = 0; i < n; ++i)
    if (font[i].cp == cp) return &font[i];
  return nullptr;
}

// The next letter as the font has it: capitals and é.
int next_letter(const char*& s) {
  const auto c = static_cast<unsigned char>(*s++);
  if (c == 0xC3 && static_cast<unsigned char>(*s) == 0xA9) return ++s, 0xE9;
  return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

template <int H, int N>
int label_width(const LabelGlyph<H> (&font)[N], const char* s, int gap) {
  int w = 1 - gap;  // the shadow's column, and no gap after the last one
  while (*s)
    if (const auto* g = find_glyph(font, N, next_letter(s))) w += g->w + gap;
  return w;
}

template <int H, int N>
Image set_label(const LabelGlyph<H> (&font)[N], const char* s, uint32_t ink, uint32_t shadow, int gap) {
  Image a(label_width(font, s, gap), H + 1);
  const int steps[4][2] = {{1, 0}, {0, 1}, {1, 1}, {0, 0}};
  for (int k = (shadow & 0xFF) ? 0 : 3; k < 4; ++k) {
    int x0 = steps[k][0];
    for (const char* p = s; *p;) {
      const auto* g = find_glyph(font, N, next_letter(p));
      if (!g) continue;
      for (int y = 0; y < H; ++y)
        for (int x = 0; x < g->w; ++x)
          if ((g->rows[y] >> (15 - x) & 1) && a.in(x0 + x, y + steps[k][1])) a.at(x0 + x, y + steps[k][1]) = k == 3 ? ink : shadow;
      x0 += g->w + gap;
    }
  }
  return a;
}
}  // namespace

// --- Johto Touch -----------------------------------------------------------------

Image dome(int w, int h, uint32_t base, int r, bool selected) {
  const int P = kRingPad;
  Image a(w + 2 * P, h + 2 * P);
  if (w < 8 || h < 8) return a;
  r = std::min(r, (h - 1) / 2);
  const uint32_t gloss = shade(base, 1.12);
  const int x0 = P, y0 = P, x1 = P + w - 1, y1 = P + h - 1;
  rr_fill(a, x0, y0, x1, y1, r, kNight);
  rr_fill(a, x0 + 1, y0 + 1, x1 - 1, y1 - 1, r - 1, shade(base, .72));
  rr_fill(a, x0 + 1, y0 + 1, x1 - 1, y1 - 3, r - 1, base);
  const int mid = (y0 + y1) / 2 - 1;
  rr_fill(a, x0 + 1, y0 + 1, x1 - 1, mid, r - 1, gloss);
  for (int x = x0 + 2; x <= x1 - 2; ++x)
    if ((x + mid + 1) % 2 == 0) a.at(x, mid + 1) = gloss;
  const std::vector<int>& corner = tk_corner(r);
  const int in = std::max(2, corner.size() > 1 ? corner[1] : 2) + 1;
  fill(a, x0 + in, y0 + 2, w - 2 * in, 1, shade(base, 1.35));
  finish_glossy(a, w, h, r, kNight, base, gloss);
  if (!selected) return a;
  return r == 10 ? ring_from_template(a, kJohtoRingCorners, kJohtoRingRuns) : ring_generic(a, 0xF8D030FFu, kNight);
}

Image orb(uint32_t base, bool selected) {
  const uint32_t pal[5] = {0, kNight, shade(base, .7), base, shade(base, 1.2)};
  Image a(kOrbPx + 2 * kRingPad, kOrbPx + 2 * kRingPad);
  for (int y = 0; y < kOrbPx; ++y)
    for (int x = 0; x < kOrbPx; ++x) a.at(kRingPad + x, kRingPad + y) = pal[hex(kOrb[y * kOrbPx + x])];
  return selected ? ring_generic(a, 0xF8D030FFu, kNight) : a;
}

Image ball_sheet(int w, int h, uint32_t ground, uint32_t line) {
  Image a(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) a.at(x, y) = kBallTile[(y % 32) * 32 + x % 32] == '2' ? line : ground;
  return a;
}

Image ball_ground(int w, int h, int ox, int oy) {
  Image a(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int sy = y + oy;
      a.at(x, y) = sy == 5 || sy == 233 ? 0x5870A0FFu
                   : sy < 5 || sy > 233 ? 0x18243AFFu
                                        : kBallTilePal[hex(kBallTile[(sy % 32) * 32 + (x + ox) % 32])];
    }
  return a;
}

Image gold_box(int w, int h) {
  Image a(w, h);
  if (w < 16 || h < 16) return a;
  const Mask m = tk_shape(w, h, 7);
  paint(a, m, 0x383028FFu);
  paint(a, erode(m, 1), 0xE0B040FFu);
  paint(a, erode(m, 2), 0xF8D868FFu);
  const Mask in = tk_shape(w - 10, h - 10, 4);
  paint(a, in, 0x383028FFu, 5, 5);
  paint(a, erode(in), 0xF8F8F8FFu, 5, 5);
  return a;
}

Image meadow(int w, int h) {
  Image a(w, h);
  if (w < 40 || h < 40) return a;
  const Mask m = rmask(w, h, 12);
  const int floor = h * 3 / 5;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      if (m.get(x, y)) a.at(x, y) = y < floor ? 0x88C8F0FFu : y == floor ? 0x489040FFu : 0x68B058FFu;
  paint(a, rmask(w * 5 / 8, h / 6, 11), 0x489040FFu, w * 3 / 16, h * 3 / 4);
  paint(a, edge4(m), 0x404040FFu);
  return a;
}

// --- Kanto Classic ---------------------------------------------------------------

Image window(int w, int h, uint32_t fill_c, uint32_t ring) {
  constexpr uint32_t kFrame = 0x384858FFu;
  Image a(w, h);
  if (w < 12 || h < 10) return a;
  const Mask m = tk_shape(w, h, 4);
  paint(a, m, kFrame);
  paint(a, erode(m, 1), ring);
  if (h < 24) {  // a slim frame, so that a line of text fits
    fill(a, 2, 2, w - 4, h - 4, fill_c);
    return a;
  }
  paint(a, erode(m, 3), kFrame);
  fill(a, 4, 4, w - 8, h - 8, fill_c);
  // The inner line closes at the corners (a hand correction).
  for (int x : {3, 4, w - 5, w - 4})
    for (int y : {3, 4, h - 5, h - 4})
      if ((x == 3 || x == w - 4) != (y == 3 || y == h - 4)) a.at(x, y) = kFrame;
  return a;
}

Image window_button(int w, int h, uint32_t colour, bool selected) {
  const bool cursor = selected && w >= 90 && h >= 24;
  Image a = window(w, h, selected ? 0xFFF8F0FFu : 0xF8F8F8FFu, selected && !cursor ? 0xF89040FFu : 0xA0B8D0FFu);
  if (const int line = window_line(h)) fill(a, 4, h - 4 - line, w - 8, line, colour);
  if (cursor && h >= 60) {
    for (int y = 0; y < 17; ++y) fill(a, 12, h / 2 - 10 + y, (y < 9 ? y : 16 - y) + 1, 1, 0x404040FFu);
  } else if (cursor) {
    a.over(arrow(), 8, (h - window_line(h) - 9) / 2);
  }
  return a;
}

Image stripes(int w, int h, int oy) {
  Image a(w, h);
  for (int y = 0; y < h; ++y) fill(a, 0, y, w, 1, (y + oy) % 4 >= 2 ? 0xB8CCE0FFu : 0xC8D8E8FFu);
  return a;
}

Image arrow() {
  Image a(6, 10);
  for (int y = 0; y < 9; ++y) fill(a, 0, y, (y < 5 ? y : 8 - y) + 1, 1, 0x404040FFu);
  for (int i = 0; i < 5; ++i) a.at(1 + i, 9 - i) = 0xC8C8C8FFu;
  return a;
}

Image dark_box(int w, int h) {
  Image a(w, h);
  if (w < 16 || h < 16) return a;
  fill(a, 0, 0, w, h, 0x283040FFu);
  const Mask m = tk_shape(w - 4, h - 4, 3);
  paint(a, m, 0xC8A850FFu, 2, 2);
  paint(a, erode(m, 2), 0x285068FFu, 2, 2);
  fill(a, 6, 6, w - 12, 1, 0x3A6880FFu);
  return a;
}

Image kanto_plate(int w, int h, uint32_t base) {
  Image a(w, h);
  if (w < 12 || h < 12) return a;
  const Mask m = tk_shape(w, h, 6), in = erode(m);
  paint(a, m, 0x182838FFu);
  paint(a, in, shade(base, 1.25));
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      if (in.get(x, y) && in.get(x - 1, y) && in.get(x, y - 1)) a.at(x, y) = base;
  return a;
}

Image callout(int w, int h, bool foe, bool tail, uint32_t fill_c) {
  Mask m(w + 2 * kTailX, h + kTailY);
  const Mask box = rmask(w, h, 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) m.set(kTailX + x, y, box.get(x, y));
  if (tail) {
    // It grows out of a square corner, 3:1 on one side and 1:1 on the other.
    for (int y = h - 5; y < h; ++y)
      for (int x = 0; x < 5; ++x) m.set(foe ? kTailX + w - 1 - x : kTailX + x, y, true);
    for (int k = 0; k <= 8; ++k)
      for (int x = 0; x <= 16 - 2 * k; ++x) m.set(foe ? kTailX + w - 1 + k - x : kTailX - k + x, h - 2 + k, true);
  }
  Image a(m.w, m.h);
  const Mask e = edge4(m);
  paint(a, m, fill_c);
  for (int x = 0; x < a.w; ++x)
    if (m.get(x, h - 2)) a.at(x, h - 2) = shade(fill_c, .88);
  paint(a, e, 0x384050FFu);
  return a;
}

// --- Unova Sleek -----------------------------------------------------------------

Image chamfer(int w, int h, uint32_t base, int cut, bool selected) {
  const int P = kRingPad, W = w + 2 * P, H = h + 2 * P;
  Image a(W, H);
  if (w < 8 || h < 8) return a;
  const int top = h < 24 ? 1 : 3, lip = h < 24 ? 2 : 4;
  Mask m(W, H);
  for (int y = 0; y < h; ++y)
    for (int x = std::max(0, cut - y); x < w - std::max(0, cut - (h - 1 - y)); ++x) m.set(P + x, P + y, true);
  const Mask e = edge8(m);
  const uint32_t dark = shade(base, .7), light = shade(base, 1.3);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      if (!m.get(x, y)) continue;
      const bool low = y >= P + h - 1 - lip;
      // The lip goes on along the inside of the lower right cut.
      const bool slope = y >= P + h - cut - 2 && x >= P + w - cut - 3 && e.get(x + 1, y);
      a.at(x, y) = e.get(x, y) ? 0x0C0D10FFu : low || slope ? dark : y < P + 1 + top ? light : base;
    }
  if (!selected) return a;
  Mask ring = m;
  for (int i = 0; i < kRingPad; ++i) ring = dilate(ring, 8);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
      if (ring.get(x, y) && !m.get(x, y)) a.at(x, y) = 0xF8F8F8FFu;
  return a;
}

Image slants(int w, int h, int period, uint32_t ground, uint32_t line, int ox, int oy) {
  Image a(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int d = ((x + ox) % period - (y + oy) % period + period) % period;
      a.at(x, y) = d < 2 ? line : ground;
    }
  return a;
}

Image pinstripes(int w, int h, int ox, int oy) { return slants(w, h, 6, 0x1A1C22FFu, 0x22252DFFu, ox, oy); }

Image fight_oval(int w, int h, bool selected) {
  Image a(w, h);
  if (w < 40 || h < 40) return a;
  paint(a, ellipse(w, h), selected ? 0xF8F8F8FFu : 0x40444EFFu);
  paint(a, ellipse(w - 6, h - 6), 0x0C0D10FFu, 3, 3);
  paint(a, ellipse(w - 12, h - 12), 0xC83030FFu, 6, 6);
  paint(a, ellipse(w - 12, h - 18), 0xE84040FFu, 6, 6);
  Mask shine = ellipse(w - 44, h / 2 + 2);
  for (int y = shine.h / 2; y < shine.h; ++y)
    for (int x = 0; x < shine.w; ++x) shine.set(x, y, false);
  paint(a, shine, 0xF06060FFu, 22, 10);
  return a;
}

Image disc(int w, int h) {
  Image a(w, h);
  if (w < 40 || h < 40) return a;
  paint(a, ellipse(w, h), 0x2A2D36FFu);
  paint(a, edge4(ellipse(w - 40, h - 40)), 0x3A3E4AFFu, 20, 20);
  return a;
}

// --- shared ----------------------------------------------------------------------

Image slant_plate(int w, int h, bool foe, uint32_t fill_c, uint32_t outline) {
  Mask m(w, h);
  for (int y = 0; y < h; ++y)  // two rows for each pixel, wide at the top
    for (int x = 0; x < w; ++x) m.set(x, y, foe ? x < w - y / 2 : x >= y / 2);
  Image a(w, h);
  paint(a, m, fill_c);
  if (!(outline & 0xFF)) return a;
  const Mask e = edge4(m);
  for (int y = h - 4; y < h - 1; ++y)
    for (int x = 0; x < w; ++x)
      if (m.get(x, y)) a.at(x, y) = shade(fill_c, y == h - 4 ? .95 : .87);
  paint(a, e, outline);
  return a;
}

Image slot(int w, int h, int r, uint32_t fill_c, uint32_t edge) {
  Image a(w, h);
  const Mask m = rmask(w, h, r);
  paint(a, m, fill_c);
  paint(a, edge4(m), edge);
  return a;
}

bool label_ok(const char* s, bool big) {
  if (!s || !*s) return false;
  while (*s) {
    const int cp = next_letter(s);
    if (big ? !find_glyph(kBigFont, std::size(kBigFont), cp) : !find_glyph(kLabelFont, std::size(kLabelFont), cp)) return false;
  }
  return true;
}

void label_size(const char* s, bool big, int* w, int* h) {
  *w = big ? label_width(kBigFont, s, 2) : label_width(kLabelFont, s, 1);
  *h = big ? 17 : 12;
}

Image label(const char* s, uint32_t ink, uint32_t shadow, bool big) {
  if (!label_ok(s, big)) return {};
  return big ? set_label(kBigFont, s, ink, shadow, 2) : set_label(kLabelFont, s, ink, shadow, 1);
}

Image icon(Icon i) {
  static constexpr struct {
    const char* px;
    const uint32_t* pal;
  } kIcons[] = {{kIconDex, kIconDexPal},   {kIconBall, kIconBallPal}, {kIconBag, kIconBagPal},   {kIconMap, kIconMapPal},
                {kIconQuests, kIconQuestsPal}, {kIconCard, kIconCardPal}, {kIconSave, kIconSavePal}, {kIconGear, kIconGearPal},
                {kIconQuit, kIconQuitPal}, {kIconClose, kIconClosePal}};
  static_assert(std::size(kIcons) == static_cast<size_t>(Icon::Count));
  Image a(16, 16);
  if (i >= Icon::Count) return a;
  for (int k = 0; k < 256; ++k) a.px[static_cast<size_t>(k)] = kIcons[static_cast<int>(i)].pal[hex(kIcons[static_cast<int>(i)].px[k])];
  return a;
}

}  // namespace pif::ui::px
