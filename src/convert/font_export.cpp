#include "convert/font_export.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace pif::convert {

namespace {

// --- TrueType reading -------------------------------------------------------

struct Ttf {
  const std::vector<uint8_t>* d = nullptr;
  uint32_t head = 0, hhea = 0, maxp = 0, hmtx = 0, loca = 0, glyf = 0, cmap = 0;
  uint32_t glyf_len = 0;
  int upem = 0, loc_format = 0, num_glyphs = 0, num_hmetrics = 0, ascender = 0;

  uint8_t u8(uint32_t o) const { return o < d->size() ? (*d)[o] : 0; }
  uint16_t u16(uint32_t o) const { return static_cast<uint16_t>(u8(o) << 8 | u8(o + 1)); }
  int16_t s16(uint32_t o) const { return static_cast<int16_t>(u16(o)); }
  uint32_t u32(uint32_t o) const { return static_cast<uint32_t>(u16(o)) << 16 | u16(o + 2); }

  bool open(const std::vector<uint8_t>& data) {
    d = &data;
    if (data.size() < 12) return false;
    const int n = u16(4);
    for (int i = 0; i < n; ++i) {
      const uint32_t e = 12 + 16 * static_cast<uint32_t>(i);
      const uint32_t off = u32(e + 8), len = u32(e + 12);
      if (e + 16 > data.size() || off > data.size() || len > data.size() - off) return false;
      if (!std::memcmp(&data[e], "head", 4)) head = off;
      else if (!std::memcmp(&data[e], "hhea", 4)) hhea = off;
      else if (!std::memcmp(&data[e], "maxp", 4)) maxp = off;
      else if (!std::memcmp(&data[e], "hmtx", 4)) hmtx = off;
      else if (!std::memcmp(&data[e], "loca", 4)) loca = off;
      else if (!std::memcmp(&data[e], "glyf", 4)) glyf = off, glyf_len = len;
      else if (!std::memcmp(&data[e], "cmap", 4)) cmap = off;
    }
    if (!head || !hhea || !maxp || !hmtx || !loca || !glyf || !cmap) return false;
    upem = u16(head + 18);
    loc_format = s16(head + 50);
    num_glyphs = u16(maxp + 4);
    num_hmetrics = u16(hhea + 34);
    ascender = s16(hhea + 4);
    return upem > 0 && num_hmetrics > 0;
  }

  int advance(int gid) const {
    const int i = gid < num_hmetrics ? gid : num_hmetrics - 1;
    return u16(hmtx + 4 * static_cast<uint32_t>(i));
  }

  // Unicode (BMP) => glyph id through a format 4 subtable; 0 = missing.
  int glyph(uint32_t cp) const {
    const int n = u16(cmap + 2);
    uint32_t sub = 0;
    for (int i = 0; i < n; ++i) {
      const uint32_t e = cmap + 4 + 8 * static_cast<uint32_t>(i);
      const int pid = u16(e), eid = u16(e + 2);
      const uint32_t off = cmap + u32(e + 4);
      if (u16(off) != 4) continue;
      if ((pid == 3 && (eid == 1 || eid == 0)) || pid == 0) {
        sub = off;
        if (pid == 3 && eid == 1) break;
      }
    }
    if (!sub || cp > 0xFFFF) return 0;
    const int segs = u16(sub + 6) / 2;
    const uint32_t ends = sub + 14, starts = ends + 2 * segs + 2, deltas = starts + 2 * segs, ranges = deltas + 2 * segs;
    for (int i = 0; i < segs; ++i) {
      const uint32_t end = u16(ends + 2 * i);
      if (cp > end) continue;
      const uint32_t start = u16(starts + 2 * i);
      if (cp < start) return 0;
      const int delta = s16(deltas + 2 * i);
      const uint32_t ro = u16(ranges + 2 * i);
      if (!ro) return (static_cast<int>(cp) + delta) & 0xFFFF;
      const uint32_t at = ranges + 2 * i + ro + 2 * (cp - start);
      const int g = u16(at);
      return g ? (g + delta) & 0xFFFF : 0;
    }
    return 0;
  }

  bool glyph_range(int gid, uint32_t* off, uint32_t* len) const {
    if (gid < 0 || gid >= num_glyphs) return false;
    uint32_t a, b;
    if (loc_format == 0) {
      a = 2u * u16(loca + 2 * gid);
      b = 2u * u16(loca + 2 * gid + 2);
    } else {
      a = u32(loca + 4 * gid);
      b = u32(loca + 4 * gid + 4);
    }
    if (b < a || b > glyf_len) return false;
    *off = glyf + a;
    *len = b - a;
    return true;
  }
};

constexpr int kMaxParts = 64, kMaxPx = 64;
constexpr size_t kMaxPoints = 2048;  // of one glyph

struct Pt {
  double x, y;
  bool on;
};
using Contour = std::vector<Pt>;

// Outline of a glyph in font units (composites resolved, offsets only).
// `parts` limits the pieces of one glyph: composites of composites multiply.
void outline(const Ttf& t, int gid, double dx, double dy, std::vector<Contour>* out, int* parts, int depth = 0) {
  uint32_t off, len;
  if (depth > 8 || --*parts < 0 || !t.glyph_range(gid, &off, &len) || len < 10) return;
  const int nc = t.s16(off);
  if (nc < 0) {
    uint32_t p = off + 10;
    for (;;) {
      const int flags = t.u16(p), sub = t.u16(p + 2);
      p += 4;
      double ox = 0, oy = 0;
      if (flags & 1) {
        ox = t.s16(p), oy = t.s16(p + 2);
        p += 4;
      } else {
        ox = static_cast<int8_t>(t.u8(p)), oy = static_cast<int8_t>(t.u8(p + 1));
        p += 2;
      }
      if (!(flags & 2)) ox = oy = 0;  // point matching: not used by IF's fonts
      if (flags & 8) p += 2;
      else if (flags & 0x40) p += 4;
      else if (flags & 0x80) p += 8;
      outline(t, sub, dx + ox, dy + oy, out, parts, depth + 1);
      if (!(flags & 0x20) || *parts < 0) break;
    }
    return;
  }
  std::vector<int> ends(static_cast<size_t>(nc));
  for (int i = 0; i < nc; ++i) ends[static_cast<size_t>(i)] = t.u16(off + 10 + 2 * static_cast<uint32_t>(i));
  // Each contour starts where the last one ended; ends that go backwards would
  // use the same points over and over.
  size_t have = 0;
  for (const Contour& c : *out) have += c.size();
  if (!std::is_sorted(ends.begin(), ends.end()) || (nc && have + static_cast<size_t>(ends.back()) >= kMaxPoints)) return;
  const int npts = nc ? ends.back() + 1 : 0;
  uint32_t p = off + 10 + 2 * static_cast<uint32_t>(nc);
  p += 2 + t.u16(p);
  std::vector<uint8_t> flags;
  while (static_cast<int>(flags.size()) < npts) {
    const uint8_t f = t.u8(p++);
    flags.push_back(f);
    if (f & 8) {
      int r = t.u8(p++);
      while (r-- > 0 && static_cast<int>(flags.size()) < npts) flags.push_back(f);
    }
  }
  std::vector<double> xs(static_cast<size_t>(npts)), ys(static_cast<size_t>(npts));
  int v = 0;
  for (int i = 0; i < npts; ++i) {
    const uint8_t f = flags[static_cast<size_t>(i)];
    if (f & 2) v += (f & 16) ? t.u8(p) : -t.u8(p), p += 1;
    else if (!(f & 16)) v += t.s16(p), p += 2;
    xs[static_cast<size_t>(i)] = v;
  }
  v = 0;
  for (int i = 0; i < npts; ++i) {
    const uint8_t f = flags[static_cast<size_t>(i)];
    if (f & 4) v += (f & 32) ? t.u8(p) : -t.u8(p), p += 1;
    else if (!(f & 32)) v += t.s16(p), p += 2;
    ys[static_cast<size_t>(i)] = v;
  }
  int start = 0;
  for (int e : ends) {
    Contour c;
    for (int i = start; i <= e && i < npts; ++i)
      c.push_back({xs[static_cast<size_t>(i)] + dx, ys[static_cast<size_t>(i)] + dy, (flags[static_cast<size_t>(i)] & 1) != 0});
    if (!c.empty()) out->push_back(std::move(c));
    start = e + 1;
  }
}

// --- Rasterising -------------------------------------------------------------

struct Seg {
  double x0, y0, x1, y1;
};

void flatten(const std::vector<Contour>& cs, double scale, std::vector<Seg>* segs) {
  for (const Contour& c : cs) {
    // Expand implied on-curve points between two off-curve ones.
    std::vector<Pt> p;
    const size_t n = c.size();
    for (size_t i = 0; i < n; ++i) {
      const Pt& a = c[i];
      const Pt& b = c[(i + 1) % n];
      p.push_back(a);
      if (!a.on && !b.on) p.push_back({(a.x + b.x) / 2, (a.y + b.y) / 2, true});
    }
    size_t first = 0;
    while (first < p.size() && !p[first].on) first++;
    if (first == p.size()) continue;
    const size_t m = p.size();
    Pt cur = p[first];
    for (size_t k = 1; k <= m; ++k) {
      const Pt& q = p[(first + k) % m];
      if (q.on) {
        segs->push_back({cur.x * scale, cur.y * scale, q.x * scale, q.y * scale});
        cur = q;
        continue;
      }
      const Pt& e = p[(first + k + 1) % m];
      double px = cur.x, py = cur.y;
      for (int s = 1; s <= 16; ++s) {
        const double tt = s / 16.0, u = 1 - tt;
        const double x = u * u * cur.x + 2 * u * tt * q.x + tt * tt * e.x;
        const double y = u * u * cur.y + 2 * u * tt * q.y + tt * tt * e.y;
        segs->push_back({px * scale, py * scale, x * scale, y * scale});
        px = x, py = y;
      }
      cur = e;
      k++;
    }
  }
}

struct Bitmap {
  int w = 0, h = 0, left = 0, top = 0;  // top = pixel rows above the baseline
  std::vector<uint8_t> px;
  bool empty() const { return w == 0 || h == 0; }
};

// Pixels whose centres are inside (non-zero winding), cropped to what's set.
Bitmap raster(const std::vector<Seg>& segs) {
  Bitmap b;
  if (segs.empty()) return b;
  double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
  for (const Seg& s : segs) {
    x0 = std::min({x0, s.x0, s.x1}), x1 = std::max({x1, s.x0, s.x1});
    y0 = std::min({y0, s.y0, s.y1}), y1 = std::max({y1, s.y0, s.y1});
  }
  // Glyphs here are about 13 px: anything far out is a broken font.
  if (!(x0 > -kMaxPx && x1 < kMaxPx && y0 > -kMaxPx && y1 < kMaxPx)) return b;
  const int L = static_cast<int>(std::floor(x0)), R = static_cast<int>(std::ceil(x1));
  const int B = static_cast<int>(std::floor(y0)), T = static_cast<int>(std::ceil(y1));
  const int W = R - L, H = T - B;
  std::vector<uint8_t> full(static_cast<size_t>(W) * H, 0);
  std::vector<std::pair<double, int>> xs;
  for (int r = 0; r < H; ++r) {
    const double yc = T - r - 0.5;
    xs.clear();
    for (const Seg& s : segs) {
      if ((s.y0 <= yc) == (s.y1 <= yc)) continue;
      const double x = s.x0 + (yc - s.y0) * (s.x1 - s.x0) / (s.y1 - s.y0);
      xs.push_back({x, s.y1 > s.y0 ? 1 : -1});
    }
    std::sort(xs.begin(), xs.end());
    int wind = 0;
    for (size_t i = 0; i + 1 < xs.size(); ++i) {
      wind += xs[i].second;
      if (!wind) continue;
      for (int c = 0; c < W; ++c) {
        const double xc = L + c + 0.5;
        if (xc > xs[i].first && xc <= xs[i + 1].first) full[static_cast<size_t>(r) * W + c] = 1;
      }
    }
  }
  int mx0 = W, mx1 = -1, my0 = H, my1 = -1;
  for (int r = 0; r < H; ++r)
    for (int c = 0; c < W; ++c)
      if (full[static_cast<size_t>(r) * W + c]) mx0 = std::min(mx0, c), mx1 = std::max(mx1, c), my0 = std::min(my0, r), my1 = std::max(my1, r);
  if (mx1 < 0) return b;
  b.w = mx1 - mx0 + 1;
  b.h = my1 - my0 + 1;
  b.left = L + mx0;
  b.top = T - my0;
  b.px.resize(static_cast<size_t>(b.w) * b.h);
  for (int r = 0; r < b.h; ++r)
    for (int c = 0; c < b.w; ++c) b.px[static_cast<size_t>(r) * b.w + c] = full[static_cast<size_t>(my0 + r) * W + mx0 + c];
  return b;
}

struct Glyph {
  uint32_t cp;
  Bitmap bm;  // empty = nothing drawn (space)
  int ox, oy, adv;
};

struct Hand {
  uint32_t cp;
  std::vector<const char*> rows;
  int oy;
};

std::vector<Hand> hand_glyphs(int size) {
  const std::vector<const char*> d = {"#######", ".#####.", "..###..", "...#..."};
  const std::vector<const char*> u = {"...#...", "..###..", ".#####.", "#######"};
  const std::vector<const char*> r = {"#...", "##..", "###.", "####", "###.", "##..", "#..."};
  const std::vector<const char*> l = {"...#", "..##", ".###", "####", ".###", "..##", "...#"};
  if (size == 13)
    return {{0x25BC, d, 5}, {0x25B2, u, 5}, {0x25B6, r, 3}, {0x25C0, l, 3}, {0x2026, {"#.#.#"}, 10},
            {0x2018, {".#", "#.", "#."}, 1}, {0x2019, {".#", ".#", "#."}, 1},
            {0x201C, {".#.#", "#.#.", "#.#."}, 1}, {0x201D, {".#.#", ".#.#", "#.#."}, 1}};
  if (size == 11)
    return {{0x25BC, {"#####", ".###.", "..#.."}, 4}, {0x25B2, {"..#..", ".###.", "#####"}, 4},
            {0x25B6, {"#..", "##.", "###", "##.", "#.."}, 2}, {0x25C0, {"..#", ".##", "###", ".##", "..#"}, 2},
            {0x2026, {"#.#.#"}, 8}, {0x2018, {".#", "#."}, 1}, {0x2019, {".#", "#."}, 1},
            {0x201C, {".#.#", "#.#."}, 1}, {0x201D, {".#.#", "#.#."}, 1}};
  return {};
}

}  // namespace

bool FontExport::font_record(const std::vector<uint8_t>& ttf, int size, std::vector<uint8_t>* out) {
  Ttf t;
  if (!t.open(ttf)) return false;
  const double scale = static_cast<double>(size) / t.upem;
  // FreeType's scaled ascender, rounded up to whole pixels.
  const int asc = static_cast<int>(std::ceil(t.ascender * scale - 1e-9));
  auto render = [&](int gid) {
    std::vector<Contour> cs;
    int parts = kMaxParts;
    outline(t, gid, 0, 0, &cs, &parts);
    std::vector<Seg> segs;
    flatten(cs, scale, &segs);
    return raster(segs);
  };
  std::vector<uint32_t> cps;
  for (uint32_t c = 32; c < 127; ++c) cps.push_back(c);
  for (uint32_t c = 160; c < 256; ++c) cps.push_back(c);
  for (uint32_t c : {0x2640u, 0x2642u, 0x2026u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x25BCu, 0x25B2u, 0x25B6u,
                     0x25C0u, 0x2190u, 0x2192u, 0x2191u, 0x2193u, 0x00D7u, 0x2605u})
    cps.push_back(c);
  const Bitmap notdef = render(0);
  std::vector<Glyph> gl;
  for (uint32_t cp : cps) {
    if (cp == 0xAD) continue;  // soft hyphen: default-ignorable, FreeType draws nothing
    const int gid = t.glyph(cp);
    Bitmap bm = render(gid);
    if (cp != 32 && bm.empty()) continue;
    const int adv = static_cast<int>(std::floor(t.advance(gid) * scale + 0.5));
    if (bm.empty()) {
      gl.push_back({cp, bm, 0, 0, adv});
      continue;
    }
    // A missing glyph is the .notdef box: drop those outside ASCII.
    if (cp >= 127 && bm.px == notdef.px) continue;
    gl.push_back({cp, bm, bm.left, asc - bm.top, adv});
  }
  for (const Hand& h : hand_glyphs(size)) {
    if (std::any_of(gl.begin(), gl.end(), [&](const Glyph& g) { return g.cp == h.cp; })) continue;
    Bitmap bm;
    bm.w = static_cast<int>(std::strlen(h.rows[0]));
    bm.h = static_cast<int>(h.rows.size());
    for (const char* row : h.rows)
      for (int x = 0; x < bm.w; ++x) bm.px.push_back(row[x] == '#' ? 1 : 0);
    gl.push_back({h.cp, bm, 0, h.oy, bm.w + 1});
  }
  // Shelf packing into a 256-wide atlas, in glyph order (ui_pack.py atlas()).
  constexpr int kW = 256;
  struct Place {
    uint32_t cp;
    int x, y, w, h, ox, oy, adv;
  };
  std::vector<Place> place;
  int x = 0, y = 0, rowh = 0;
  for (const Glyph& g : gl) {
    if (g.bm.empty()) {
      place.push_back({g.cp, 0, 0, 0, 0, g.ox, g.oy, g.adv});
      continue;
    }
    if (x + g.bm.w > kW) x = 0, y += rowh + 1, rowh = 0;
    place.push_back({g.cp, x, y, g.bm.w, g.bm.h, g.ox, g.oy, g.adv});
    x += g.bm.w + 1;
    rowh = std::max(rowh, g.bm.h);
  }
  const int H = std::max(1, y + rowh);
  std::vector<uint8_t> atlas(static_cast<size_t>(kW) * H, 0);
  for (size_t i = 0; i < gl.size(); ++i) {
    const Bitmap& bm = gl[i].bm;
    for (int r = 0; r < bm.h; ++r)
      for (int c = 0; c < bm.w; ++c)
        if (bm.px[static_cast<size_t>(r) * bm.w + c]) atlas[static_cast<size_t>(place[i].y + r) * kW + place[i].x + c] = 1;
  }
  std::sort(place.begin(), place.end(), [](const Place& a, const Place& b) { return a.cp < b.cp; });
  Bytes b;
  b.u16(static_cast<int64_t>(place.size())).u8(size).u8(asc).u16(kW).u16(H);
  for (const Place& p : place)
    b.u32(p.cp).u16(p.x).u16(p.y).u8(p.w).u8(p.h).u8(p.ox & 0xFF).u8(p.oy & 0xFF).u8(p.adv).u8(0).u16(0);
  b.raw(atlas);
  *out = std::move(b.b);
  return true;
}

bool FontExport::build(std::vector<Record>* out) {
  const struct {
    const char* fourcc;
    const char* file;
    int size;
  } fonts[] = {{"FNT0", "Fonts/power green.ttf", 13}, {"FNT1", "Fonts/power green small.ttf", 11}};
  for (const auto& f : fonts) {
    std::vector<uint8_t> ttf, rec;
    if (!game_.files().read(f.file, ttf) || !font_record(ttf, f.size, &rec)) continue;
    out->push_back({f.fourcc, std::move(rec)});
  }
  return !out->empty();
}

}  // namespace pif::convert
