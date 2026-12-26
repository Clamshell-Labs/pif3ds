#include "ui/pixel.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "ui/pixel_kit.h"

namespace pif::ui::px {

namespace {
#include "ui/pixel_art.inc"

// Python's float % (the design tools are Python; the results must match).
double pymod(double a, double b) {
  double r = std::fmod(a, b);
  if (r != 0.0 && ((b < 0) != (r < 0))) r += b;
  return r;
}

uint32_t pack(double r, double g, double b) {
  auto c = [](double v) { return static_cast<uint32_t>(std::nearbyint(v * 255.0)); };
  return (c(r) << 24) | (c(g) << 16) | (c(b) << 8) | 0xFFu;
}

bool same_rgb(uint32_t a, uint32_t b) { return (a >> 8) == (b >> 8); }

std::vector<int> sym(const std::vector<int>& p) {
  const int n = static_cast<int>(p.size());
  std::vector<int> out(p.size());
  for (int i = 0; i < n; ++i) {
    int first = n;
    for (int y = 0; y < n; ++y)
      if (p[y] <= i) {
        first = y;
        break;
      }
    out[i] = std::min(p[i], first);
  }
  return out;
}

}  // namespace

namespace kit {
// tk.CORNERS: the profile the drawing steps use before the outline is redrawn.
const std::vector<int>& tk_corner(int r) {
  static const std::map<int, std::vector<int>> k = {
      {0, {}},
      {1, {1}},
      {2, {2, 1}},
      {3, {3, 1, 1}},
      {4, {4, 2, 1, 1}},
      {5, {5, 3, 2, 1, 1}},
      {6, {6, 4, 3, 2, 1, 1}},
      {8, {8, 6, 4, 3, 2, 2, 1, 1}},
      {10, {10, 7, 5, 4, 3, 2, 2, 1, 1, 1}},
      {12, {12, 9, 7, 5, 4, 3, 3, 2, 1, 1, 1, 1}},
      {14, {14, 10, 8, 6, 5, 4, 3, 3, 2, 2, 1, 1, 1, 1}}};
  auto it = k.upper_bound(r);
  --it;  // the largest key <= r (r >= 0)
  return it->second;
}

Mask tk_shape(int w, int h, int r) {
  Mask m(w, h, true);
  const std::vector<int>& p = tk_corner(std::max(0, std::min(r, std::min(w, h) / 2)));
  for (size_t i = 0; i < p.size(); ++i) {
    const int ys[2] = {static_cast<int>(i), h - 1 - static_cast<int>(i)};
    for (int y : ys) {
      if (y < 0 || y >= h) continue;
      for (int x = 0; x < p[i] && x < w; ++x) m.set(x, y, false);
      for (int x = std::max(0, w - p[i]); x < w; ++x) m.set(x, y, false);
    }
  }
  return m;
}

// tk.rr(fill) with the box given inclusive, like the tools.
void rr_fill(Image& img, int x0, int y0, int x1, int y1, int r, uint32_t c) {
  const int w = x1 - x0 + 1, h = y1 - y0 + 1;
  if (w <= 0 || h <= 0) return;
  Mask m = tk_shape(w, h, r);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      if (m.get(x, y) && img.in(x0 + x, y0 + y)) img.at(x0 + x, y0 + y) = c;
}

Image ring_generic(const Image& a, uint32_t fill, uint32_t edge) {
  Mask inside(a.w, a.h);
  for (int y = 0; y < a.h; ++y)
    for (int x = 0; x < a.w; ++x) inside.set(x, y, (a.at(x, y) & 0xFF) != 0);
  Mask d = dilate(dilate(dilate(inside, 4), 8), 8);
  Mask e = edge4(d);
  Image res(a.w, a.h);
  for (int y = 0; y < a.h; ++y)
    for (int x = 0; x < a.w; ++x) {
      if (d.get(x, y) && !inside.get(x, y)) res.at(x, y) = fill;
      if (e.get(x, y)) res.at(x, y) = edge;
      if (inside.get(x, y)) res.at(x, y) = a.at(x, y);
    }
  return res;
}

// The hand-drawn r10 selection ring, stretched by its straight runs.
Image ring_from_template(const Image& a, const uint32_t* corners, const uint32_t* runs) {
  const int W = a.w, H = a.h, k = kRingK;
  Image out(W, H);
  for (int y = 0; y < kRingPad; ++y)
    for (int x = 0; x < W; ++x) {
      out.at(x, y) = runs[y];
      out.at(x, H - 1 - y) = runs[kRingPad + y];
    }
  for (int x = 0; x < kRingPad; ++x)
    for (int y = 0; y < H; ++y) {
      out.at(x, y) = runs[2 * kRingPad + x];
      out.at(W - 1 - x, y) = runs[3 * kRingPad + x];
    }
  const int ox[4] = {0, W - k, 0, W - k}, oy[4] = {0, 0, H - k, H - k};
  for (int c = 0; c < 4; ++c)
    for (int y = 0; y < k; ++y)
      for (int x = 0; x < k; ++x) out.at(ox[c] + x, oy[c] + y) = corners[(c * k + y) * k + x];
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
      if (a.at(x, y) & 0xFF) out.at(x, y) = a.at(x, y);
  return out;
}
// The hand corrections of the glossy buttons: the outline redrawn on the corner
// curve, and the dither seam kept only under a full gloss band.
void finish_glossy(Image& a, int w, int h, int r, uint32_t outline, uint32_t base, uint32_t gloss) {
  const int P = kRingPad, W = a.w, H = a.h;
  Mask m(W, H);
  {
    Mask rm = rmask(w, h, r);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) m.set(P + x, P + y, rm.get(x, y));
  }
  Mask e = edge4(m);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      uint32_t& c = a.at(x, y);
      if (m.get(x, y) && !(c & 0xFF)) c = outline;
      if (e.get(x, y)) c = outline;
      if (!m.get(x, y)) c = 0;
    }
  std::vector<uint8_t> isg(static_cast<size_t>(W * H));
  for (int i = 0; i < W * H; ++i) isg[i] = (a.px[i] & 0xFF) && same_rgb(a.px[i], gloss);
  auto G = [&](int x, int y) { return isg[static_cast<size_t>(y * W + x)] != 0; };
  for (int y = 1; y < H - 1; ++y)
    for (int x = 1; x < W - 1; ++x)
      if (G(x, y) && !G(x, y + 1) && same_rgb(a.at(x - 1, y), base) && same_rgb(a.at(x + 1, y), base) &&
          !(G(x - 1, y - 1) && G(x, y - 1) && G(x + 1, y - 1)))
        a.at(x, y) = base | 0xFF;
}
}  // namespace kit
using namespace kit;

void Image::over(const Image& src, int x0, int y0) {
  for (int y = 0; y < src.h; ++y)
    for (int x = 0; x < src.w; ++x) {
      const uint32_t c = src.at(x, y);
      if ((c & 0xFF) && in(x0 + x, y0 + y)) at(x0 + x, y0 + y) = c;
    }
}

uint32_t shade(uint32_t rgba, double k) {
  const double r = ((rgba >> 24) & 0xFF) / 255.0, g = ((rgba >> 16) & 0xFF) / 255.0,
               b = ((rgba >> 8) & 0xFF) / 255.0;
  // colorsys.rgb_to_hsv
  const double maxc = std::max(r, std::max(g, b)), minc = std::min(r, std::min(g, b));
  double h = 0, s = 0, v = maxc;
  if (minc != maxc) {
    s = (maxc - minc) / maxc;
    const double rc = (maxc - r) / (maxc - minc), gc = (maxc - g) / (maxc - minc), bc = (maxc - b) / (maxc - minc);
    if (r == maxc) h = bc - gc;
    else if (g == maxc) h = 2.0 + rc - bc;
    else h = 4.0 + gc - rc;
    h = pymod(h / 6.0, 1.0);
  }
  if (k < 1) {
    const double d = pymod(0.66 - h + .5, 1.0) - .5;
    h = pymod(h + d * (1 - k) * 0.35, 1.0);
    s = s > .08 ? std::min(1.0, s * (1 + (1 - k) * 0.35)) : s;
    v = v * k;
  } else if (k > 1) {
    const double d = pymod(0.15 - h + .5, 1.0) - .5;
    h = pymod(h + d * (k - 1) * 0.35, 1.0);
    s = s * (1 - (k - 1) * 0.6);
    v = std::min(1.0, v * k);
  }
  s = std::max(0.0, s);
  v = std::max(0.0, v);
  // colorsys.hsv_to_rgb
  if (s == 0.0) return pack(v, v, v);
  int i = static_cast<int>(h * 6.0);
  const double f = h * 6.0 - i, p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
  i %= 6;
  switch (i) {
    case 0: return pack(v, t, p);
    case 1: return pack(q, v, p);
    case 2: return pack(p, v, t);
    case 3: return pack(p, q, v);
    case 4: return pack(t, p, v);
    default: return pack(v, p, q);
  }
}

const std::vector<int>& profile(int r) {
  static std::map<int, std::vector<int>> cache = [] {
    std::map<int, std::vector<int>> m = {{10, {9, 7, 5, 4, 3, 2, 2, 1, 1}},
                                         {6, {5, 3, 2, 1, 1}},
                                         {8, {7, 5, 3, 2, 2, 1, 1}},
                                         {12, {11, 8, 7, 5, 4, 3, 3, 2, 1, 1, 1}},
                                         {14, {13, 10, 8, 6, 5, 4, 3, 3, 2, 2, 1, 1, 1}},
                                         {4, {3, 1, 1}},
                                         {2, {1}}};
    m[11] = sym({10, 7, 6, 4, 3, 3, 2, 1, 1, 1});
    m[13] = sym({12, 9, 7, 6, 5, 4, 3, 2, 2, 1, 1, 1});
    m[15] = sym({14, 11, 9, 7, 6, 5, 4, 3, 3, 2, 2, 1, 1, 1});
    m[17] = sym({16, 13, 10, 9, 7, 6, 5, 4, 4, 3, 2, 2, 1, 1, 1, 1});
    m[7] = sym({6, 4, 3, 2, 1, 1});
    return m;
  }();
  auto it = cache.find(r);
  if (it != cache.end()) return it->second;
  std::vector<int> p;
  if (r > 0) {
    const double R = r - 0.5;
    for (int i = 0; i < r - 1; ++i) {
      const double dy = R - (i + 0.5);
      p.push_back(static_cast<int>(std::nearbyint(R - std::sqrt(std::max(0.0, R * R - dy * dy)))));
    }
    while (!p.empty() && p.back() == 0) p.pop_back();
    p = sym(p);
  }
  return cache[r] = p;
}

Mask rmask(int w, int h, int r) {
  Mask m(w, h, true);
  const std::vector<int>& p = profile(std::min(r, std::min(w, h) / 2));
  for (size_t i = 0; i < p.size(); ++i) {
    const int ys[2] = {static_cast<int>(i), h - 1 - static_cast<int>(i)};
    for (int y : ys) {
      if (y < 0 || y >= h) continue;
      for (int x = 0; x < p[i] && x < w; ++x) m.set(x, y, false);
      for (int x = std::max(0, w - p[i]); x < w; ++x) m.set(x, y, false);
    }
  }
  return m;
}

Mask edge4(const Mask& m) {
  Mask e(m.w, m.h);
  for (int y = 0; y < m.h; ++y)
    for (int x = 0; x < m.w; ++x) {
      if (!m.get(x, y)) continue;
      const bool border = x == 0 || y == 0 || x == m.w - 1 || y == m.h - 1;
      const bool inner = !border && m.get(x - 1, y) && m.get(x + 1, y) && m.get(x, y - 1) && m.get(x, y + 1);
      e.set(x, y, !inner);
    }
  return e;
}

Mask dilate(const Mask& m, int conn) {
  Mask o = m;
  for (int y = 0; y < m.h; ++y)
    for (int x = 0; x < m.w; ++x) {
      if (m.get(x, y)) continue;
      bool hit = m.get(x - 1, y) || m.get(x + 1, y) || m.get(x, y - 1) || m.get(x, y + 1);
      if (!hit && conn == 8)
        hit = m.get(x - 1, y - 1) || m.get(x + 1, y - 1) || m.get(x - 1, y + 1) || m.get(x + 1, y + 1);
      if (hit) o.set(x, y, true);
    }
  return o;
}

int capsule_radius(int h, bool round_ends) { return std::min(round_ends ? (h - 1) / 2 : 4, 10); }

Image capsule(int w, int h, uint32_t base, bool selected, bool round_ends) {
  const int P = kRingPad, W = w + 2 * P, H = h + 2 * P;
  Image a(W, H);
  if (w < 4 || h < 4) return a;
  const int r = capsule_radius(h, round_ends);
  const uint32_t dark = shade(base, .42), gloss = shade(base, 1.1);
  // The drawing (the design tools' _capsule_raw) ...
  const int x0 = P, y0 = P, x1 = P + w - 1, y1 = P + h - 1;
  rr_fill(a, x0, y0, x1, y1, r, dark);
  rr_fill(a, x0 + 1, y0 + 1, x1 - 1, y1 - 1, r - 1, shade(base, .72));
  rr_fill(a, x0 + 1, y0 + 1, x1 - 1, y1 - 4, r - 1, base);
  const int mid = y0 + (y1 - y0) * 2 / 5;
  rr_fill(a, x0 + 1, y0 + 1, x1 - 1, mid, r - 1, gloss);
  for (int x = x0 + 2; x <= x1 - 2; ++x)
    if ((x + mid + 1) % 2 == 0) a.at(x, mid + 1) = gloss;
  {
    const int lo = std::min(x0 + r, x1 - r), hi = std::max(x0 + r, x1 - r);
    for (int x = lo; x <= hi; ++x) a.at(x, y0 + 2) = shade(base, 1.3);
  }
  finish_glossy(a, w, h, r, dark, base, gloss);
  if (!selected) return a;
  return r == 10 ? ring_from_template(a, kRingCorners, kRingRuns) : ring_generic(a, 0xF8F8F8FF, 0xF82020FF);
}

Image card(int w, int h, const CardStyle& s) {
  Image a(w, h);
  if (w < 3 || h < 3) return a;
  Mask m = rmask(w, h, s.r);
  Mask em = edge4(m);
  Mask inside(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) inside.set(x, y, m.get(x, y) && !em.get(x, y));
  Mask lip(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) lip.set(x, y, inside.get(x, y) && !inside.get(x, (y + 2) % h));
  Mask bev = edge4(inside);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      if (m.get(x, y)) a.at(x, y) = x < s.left ? s.left_fill : s.fill;
      if (lip.get(x, y)) a.at(x, y) = x < s.left ? s.left_lip : s.lip;
      if (bev.get(x, y) && !lip.get(x, y) && y < h / 2) a.at(x, y) = s.inner;
      if (em.get(x, y)) a.at(x, y) = s.outline;
    }
  return a;
}

Image card_selected(int w, int h, const CardStyle& s) {
  Image pad(w + 2 * kRingPad, h + 2 * kRingPad);
  pad.over(card(w, h, s), kRingPad, kRingPad);
  return ring_generic(pad, s.ring, s.ring_edge);
}

Image party_ball(int state, uint32_t edge, uint32_t empty) {
  static const char* const kRows[10] = {"..KKKKKK..", ".KrrrrrrK.", "KrhrrrrrrK", "KrrrKKrrrK", "KKKKwwKKKK",
                                        "KwwwKKwwwK", "KwwwwwwwsK", "KwwwwwwwsK", ".KwwwwssK.", "..KKKKKK.."};
  Image a(10, 10);
  const uint32_t top = state == 0 ? 0xF85838FF : 0x808080FF;
  for (int y = 0; y < 10; ++y)
    for (int x = 0; x < 10; ++x) {
      char ch = kRows[y][x];
      if (ch == '.') continue;
      if (state == 2 && ch == 'K' && y >= 3 && y <= 5 && x >= 1 && x <= 8) ch = 'w';
      uint32_t c = edge;
      if (state == 2) {
        if (ch != 'K') c = empty;
      } else if (ch == 'r') c = top;
      else if (ch == 'h') c = shade(top, 1.3);
      else if (ch == 'w') c = 0xF8F8F8FF;
      else if (ch == 's') c = 0xC8D0D8FF;
      a.at(x, y) = c;
    }
  return a;
}

Image plain_ball() {
  static const char* const kHalf[7] = {".....KKKK.....", "...KKrrrrKK...", "..KrhhrrrrrK..", ".KrhhrrrrrrrK.",
                                       ".KrrrrrrrrrrK.", "KrrrrrKKrrrrrK", "KKKKKKwwKKKKKK"};
  Image a(14, 14);
  for (int y = 0; y < 14; ++y)
    for (int x = 0; x < 14; ++x) {
      const char ch = kHalf[y < 7 ? y : 13 - y][x];
      if (ch == '.') continue;
      const bool low = y >= 7;
      a.at(x, y) = ch == 'K' ? 0x303038FF : ch == 'w' ? 0xF8F8F8FF : low ? (y > 10 ? 0xC0C4CCFF : 0xF0F0F0FF) : ch == 'h' ? 0xF89080FF : 0xE83830FF;
    }
  return a;
}

Image star() {
  static const char* const kRows[11] = {".....K.....", "....KhK....", "....KhK....", "KKKKhyyKKKK", "KhhyyyyyydK", ".KhyyyyydK.",
                                        "..KyyyydK..", "..KyyyydK..", ".KyydKyydK.", ".KydK.KydK.", ".KKK...KKK."};
  Image a(11, 11);
  for (int y = 0; y < 11; ++y)
    for (int x = 0; x < 11; ++x) {
      const char ch = kRows[y][x];
      if (ch != '.') a.at(x, y) = ch == 'K' ? 0x704010FF : ch == 'h' ? 0xFFF8B0FF : ch == 'y' ? 0xFFD030FF : 0xE89018FF;
    }
  return a;
}

Image oval(int w, int h, uint32_t fill) {
  Image im(w, h);
  const double a = w / 2.0, b = h / 2.0;
  auto inside = [&](int x, int y) {
    if (x < 0 || y < 0 || x >= w || y >= h) return false;
    const double dx = (x + 0.5 - a) / a, dy = (y + 0.5 - b) / b;
    return dx * dx + dy * dy <= 1.0;
  };
  const uint32_t rim = shade(fill, 0.72), light = shade(fill, 1.12);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      if (!inside(x, y)) continue;
      const bool edge = !inside(x - 1, y) || !inside(x + 1, y) || !inside(x, y - 1) || !inside(x, y + 1);
      // Inner ring two pixels in, lighter on the top half: a flat disc seen from above.
      const double dx = (x + 0.5 - a) / (a - 3), dy = (y + 0.5 - b) / (b - 3);
      const bool inner = dx * dx + dy * dy <= 1.0;
      im.at(x, y) = edge ? rim : (inner && y < h / 2 ? light : fill);
    }
  return im;
}

Image lattice(int w, int h) {
  Image im(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const bool dot = (x % 8 == 0 && y % 8 == 0) || (x % 8 == 4 && y % 8 == 4);
      im.at(x, y) = dot ? 0xD0DADAFFu : 0xE6EEEEFFu;
    }
  return im;
}

Image dna_ground(int w, int h, int ox, int oy) {
  Image a(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int tx = (x + ox) % kDnaW, ty = (y + oy) % kDnaH;
      const uint32_t t = kDnaTile[ty * kDnaW + tx];
      a.at(x, y) = (t & 0xFF) ? t : 0x48C0C8FFu;
    }
  return a;
}

}  // namespace pif::ui::px
