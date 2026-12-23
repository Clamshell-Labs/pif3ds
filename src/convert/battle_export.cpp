#include "convert/battle_export.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

#include "convert/audio_export.h"
#include "convert/marshal_scan.h"
#include "core/hue.h"
#include "core/swizzle.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {

constexpr int kNone = 0xFFFF;   // no picture, sheet or animation
constexpr int kBlank = 0xFFFE;  // a picture the game names but doesn't have
constexpr int kCell = 192, kColumns = 5;
constexpr size_t kMaxAnims = 4096, kMaxFrames = 255, kMaxCels = 60, kMaxAllCels = 1000000, kMaxTimings = 255;
constexpr int kMaxTexture = 1024;

// Cel fields (AnimFrame).
enum { X, Y, ZoomX, Angle, Mirror, Blend, Visible, Pattern, Opacity, ZoomY = 11, ColorRed, ToneRed = 16, Priority = 25, Focus = 26 };

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

std::string bare(std::string s) {
  if (s.size() > 4 && lower(s.substr(s.size() - 4)) == ".png") s.resize(s.size() - 4);
  return s;
}

struct Animations {
  std::vector<uint8_t> buf;
  MarshalScan m;
  std::vector<MarshalScan::Ref> all;
  bool ok = true;

  explicit Animations(Game& game) {
    if (!game.files().read("Data/PkmnAnimations.rxdata", buf)) return;
    ok = m.open(buf.data(), buf.size());
    if (ok) all = m.items(m.ivar(m.root(), "array"));
    if (all.size() > kMaxAnims) all.resize(kMaxAnims);
  }
  std::vector<MarshalScan::Ref> frames(MarshalScan::Ref a) const { return m.items(m.ivar(a, "array")); }
};

// --- pictures -----------------------------------------------------------------

// Whether nearly every 2x2 block from (px, py) on is one colour: art drawn at
// half the size it is stored at. The part that is, of the blocks that show.
double blocks(const Image& i, int px, int py) {
  int64_t same = 0, all = 0;
  const auto* d = reinterpret_cast<const uint8_t(*)[4]>(i.rgba.data());
  for (int y = py; y + 1 < i.h; y += 2)
    for (int x = px; x + 1 < i.w; x += 2) {
      const uint8_t* p[4] = {d[y * i.w + x], d[y * i.w + x + 1], d[(y + 1) * i.w + x], d[(y + 1) * i.w + x + 1]};
      if (!p[0][3] && !p[1][3] && !p[2][3] && !p[3][3]) continue;
      ++all;
      if (std::memcmp(p[0], p[1], 4) == 0 && std::memcmp(p[0], p[2], 4) == 0 && std::memcmp(p[0], p[3], 4) == 0) ++same;
    }
  return all ? static_cast<double>(same) / static_cast<double>(all) : 1;
}

// Where the blocks begin: some sheets were drawn one pixel off.
void phase(const Image& i, int* px, int* py) {
  double best = blocks(i, 0, 0);
  *px = *py = 0;
  for (int k = 1; k < 4 && best < 0.99; ++k)
    if (const double b = blocks(i, k & 1, k >> 1); b > best + 0.05) best = b, *px = k & 1, *py = k >> 1;
}

// The colour of the four pixels at (x, y), each as strong as it is solid.
void average(const Image& i, int x, int y, uint8_t* out) {
  int sum[3] = {}, a = 0;
  for (int k = 0; k < 4; ++k) {
    const int sx = x + (k & 1), sy = y + (k >> 1);
    if (sx >= i.w || sy >= i.h) continue;
    const uint8_t* p = &i.rgba[static_cast<size_t>(sy * i.w + sx) * 4];
    for (int c = 0; c < 3; ++c) sum[c] += p[c] * p[3];
    a += p[3];
  }
  for (int c = 0; c < 3; ++c) out[c] = static_cast<uint8_t>(a ? (sum[c] + a / 2) / a : 0);
  out[3] = static_cast<uint8_t>((a + 2) / 4);
}

Image halved(const Image& i, int px = 0, int py = 0) {
  Image o(i.w / 2, i.h / 2);
  for (int y = 0; y < o.h; ++y)
    for (int x = 0; x < o.w; ++x) average(i, x * 2 + px, y * 2 + py, &o.rgba[static_cast<size_t>(y * o.w + x) * 4]);
  return o;
}

Image cropped(const Image& i, int x, int y, int w, int h) {
  Image o(w, h);
  for (int r = 0; r < h && y + r < i.h; ++r)
    if (x < i.w) std::memcpy(&o.rgba[static_cast<size_t>(r * w) * 4], &i.rgba[static_cast<size_t>((y + r) * i.w + x) * 4], static_cast<size_t>(std::min(w, i.w - x)) * 4);
  return o;
}

// A backdrop is shown one of its pixels to one of the screen's. Those drawn in
// 2x2 blocks would look twice as coarse as everything else, so their steps are
// smoothed out; the rest are left as they are.
void smooth(Image* i) {
  if (blocks(*i, 0, 0) < 0.9 || i->w < 4 || i->h < 4) return;
  const Image s = halved(*i);
  for (int y = 0; y < i->h; ++y)
    for (int x = 0; x < i->w; ++x) {
      const int x0 = std::min(x / 2, s.w - 1), y0 = std::min(y / 2, s.h - 1);
      const int x1 = std::clamp(x0 + (x & 1 ? 1 : -1), 0, s.w - 1), y1 = std::clamp(y0 + (y & 1 ? 1 : -1), 0, s.h - 1);
      const uint8_t* p[4] = {&s.rgba[static_cast<size_t>(y0 * s.w + x0) * 4], &s.rgba[static_cast<size_t>(y0 * s.w + x1) * 4],
                             &s.rgba[static_cast<size_t>(y1 * s.w + x0) * 4], &s.rgba[static_cast<size_t>(y1 * s.w + x1) * 4]};
      static const int kPart[4] = {9, 3, 3, 1};
      int sum[3] = {}, a = 0;
      for (int k = 0; k < 4; ++k) {
        for (int c = 0; c < 3; ++c) sum[c] += p[k][c] * p[k][3] * kPart[k];
        a += p[k][3] * kPart[k];
      }
      uint8_t* o = &i->rgba[static_cast<size_t>(y * i->w + x) * 4];
      for (int c = 0; c < 3; ++c) o[c] = static_cast<uint8_t>(a ? (sum[c] + a / 2) / a : 0);
      o[3] = static_cast<uint8_t>((a + 8) / 16);
    }
}

// The pictures as the console's textures, each its own zlib stream.
struct Pictures {
  Bytes rows, data;
  int count = 0;
  bool ok = true;

  std::vector<uint8_t> pack(const std::vector<uint8_t>& raw) {
    uLongf n = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> z(n);
    if (compress2(z.data(), &n, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK) ok = false;
    z.resize(n);
    return z;
  }
  uint32_t store(const std::vector<uint8_t>& z) {
    const auto at = static_cast<uint32_t>(data.size());
    data.raw(z);
    return at;
  }
  int add(const Image& i) {
    if (i.empty() || i.w > kMaxTexture || i.h > kMaxTexture || count >= kBlank) return kNone;
    const uint32_t tw = texture_dim(static_cast<uint32_t>(i.w)), th = texture_dim(static_cast<uint32_t>(i.h));
    bool solid = true;
    for (size_t k = 3; k < i.rgba.size() && solid; k += 4) solid = i.rgba[k] == 255;
    std::vector<uint8_t> tex(static_cast<size_t>(tw) * th * (solid ? 2 : 4));
    for (int y = 0; y < i.h; ++y)
      for (int x = 0; x < i.w; ++x) {
        const uint8_t* p = &i.rgba[static_cast<size_t>(y * i.w + x) * 4];
        const size_t at = morton_offset(static_cast<uint32_t>(x), static_cast<uint32_t>(y), tw);
        if (solid) {
          const int v = (p[0] * 31 + 127) / 255 << 11 | (p[1] * 63 + 127) / 255 << 5 | (p[2] * 31 + 127) / 255;
          tex[at * 2] = static_cast<uint8_t>(v);
          tex[at * 2 + 1] = static_cast<uint8_t>(v >> 8);
        } else {
          for (int c = 0; c < 4; ++c) tex[at * 4 + static_cast<size_t>(c)] = p[3 - c];
        }
      }
    const std::vector<uint8_t> z = pack(tex);
    rows.u32(store(z)).u32(static_cast<int64_t>(z.size())).u16(tw).u16(th).u16(i.w).u16(i.h).u8(solid ? 0 : 1).u8(0).u16(0);
    return count++;
  }
};

class Export {
 public:
  explicit Export(Game& game) : game_(game) {
    for (const std::string& rel : game.files().list("Graphics/Animations")) files_[bare(lower(rel.substr(rel.rfind('/') + 1)))] = bare(rel.substr(rel.rfind('/') + 1));
  }

  bool animations(BattleArtReport* report);
  void moves();
  void backgrounds(BattleArtReport* report);
  bool finish(PackWriter* out) {
    return pics_.ok && out->add("BPIC", std::move(pics_.rows.b)) && out->add("BSHT", std::move(sheet_rows_.b)) &&
           out->add("BCEL", std::move(cells_.b)) && out->add("BANX", std::move(index_.b)) && out->add("BMOV", std::move(moves_.b)) &&
           out->add("BCOM", std::move(common_.b)) && out->add("BMAP", std::move(maps_.b)) && out->add("BENV", std::move(env_.b)) &&
           out->add("BDAT", std::move(pics_.data.b));
  }

 private:
  bool load(const std::string& name, Image* out) const {
    const auto it = files_.find(bare(lower(name)));
    return it != files_.end() && game_.image("Animations", it->second, out);
  }
  int plane(const std::string& name);
  int sheet(const std::string& name, int hue, const std::set<int>& patterns);
  int battleback(const char* dir, const std::string& name);
  void times(const char* dir, const std::string& name, int out[3]);

  Game& game_;
  Pictures pics_;
  std::map<std::string, std::string> files_;  // Graphics/Animations: lower-cased name => name
  std::map<std::string, int> planes_, backs_;
  std::vector<int> anims_;  // 1 where the game has an animation
  std::map<std::pair<std::string, int>, int> sheets_;
  int cell_count_ = 0;
  Bytes sheet_rows_, cells_, index_, moves_, common_, maps_, env_;
};

// What an animation puts behind or in front of everything, repeated over the screen.
int Export::plane(const std::string& name) {
  const auto [it, fresh] = planes_.emplace(bare(lower(name)), kBlank);
  if (!fresh) return it->second;
  Image i;
  if (!load(name, &i) || i.empty()) return kBlank;
  if (i.w > 640 || i.h > 512) i = halved(i);
  if (i.w > 512 || i.h > 512) i = cropped(i, 0, 0, std::min(i.w, 512), std::min(i.h, 512));
  smooth(&i);
  return it->second = pics_.add(i);
}

// A sheet's cells at half size, cut to what shows and put side by side.
int Export::sheet(const std::string& name, int hue, const std::set<int>& patterns) {
  const auto [it, fresh] = sheets_.emplace(std::make_pair(bare(lower(name)), hue), kNone);
  if (!fresh) return it->second;
  Image big;
  if (patterns.empty() || !load(name, &big)) return kNone;
  int px, py;
  phase(big, &px, &py);
  struct Cut {
    int pattern, ox, oy, x = 0, y = 0;
    Image pic;
  };
  std::vector<Cut> cuts;
  for (int p : patterns) {
    const int x = p % kColumns * kCell, y = p / kColumns * kCell;
    if (x >= big.w || y >= big.h) continue;
    const Image c = halved(cropped(big, x, y, kCell, kCell), px, py);
    int l = c.w, t = c.h, r = 0, b = 0;
    for (int cy = 0; cy < c.h; ++cy)
      for (int cx = 0; cx < c.w; ++cx)
        if (c.rgba[static_cast<size_t>(cy * c.w + cx) * 4 + 3]) l = std::min(l, cx), t = std::min(t, cy), r = std::max(r, cx + 1), b = std::max(b, cy + 1);
    if (l < r) cuts.push_back({p, l, t, 0, 0, cropped(c, l, t, r - l, b - t)});
  }
  big = Image{};
  if (cuts.empty()) return kNone;
  // Rows of falling height, in the narrowest texture that isn't taller than wide.
  std::stable_sort(cuts.begin(), cuts.end(), [](const Cut& a, const Cut& b) { return a.pic.h > b.pic.h; });
  int width = 128, height = 0;
  for (;; width *= 2) {
    int x = 0, y = 0, row = 0;
    for (Cut& c : cuts) {
      if (x + c.pic.w > width) x = 0, y += row + 1, row = 0;
      c.x = x, c.y = y;
      x += c.pic.w + 1;
      row = std::max(row, c.pic.h);
    }
    height = y + row;
    if (height <= width || width >= kMaxTexture) break;
  }
  if (height > kMaxTexture) return kNone;
  Image all(width, height);
  for (const Cut& c : cuts) all.blit(c.pic, c.x, c.y);
  if (hue % 360) turn_hue_rgba(all.rgba.data(), all.rgba.size() / 4, hue);
  const int pic = pics_.add(all);
  if (pic == kNone) return kNone;
  sheet_rows_.u16(pic).u16(static_cast<int64_t>(cuts.size())).u32(cell_count_);
  for (const Cut& c : cuts) cells_.u8(c.pattern).u8(c.ox).u8(c.oy).u8(c.pic.w).u8(c.pic.h).u8(0).u16(c.x).u16(c.y);
  cell_count_ += static_cast<int>(cuts.size());
  return it->second = static_cast<int>(sheet_rows_.size() / 8 - 1);
}

bool Export::animations(BattleArtReport* report) {
  const Animations a(game_);
  if (!a.ok) return false;
  const MarshalScan& m = a.m;
  anims_.assign(a.all.size(), 0);
  // The cells every animation takes from its sheet, so each sheet is cut once.
  std::map<std::pair<std::string, int>, std::set<int>> used;
  size_t cels = 0;
  auto sheet_key = [&](MarshalScan::Ref r) {
    return std::make_pair(bare(lower(m.text(m.ivar(r, "graphic")))), ((m.integer(m.ivar(r, "hue")) % 360) + 360) % 360);
  };
  std::vector<Bytes> bodies(a.all.size());
  for (size_t n = 0; n < a.all.size(); ++n) {
    if (m.is_nil(a.all[n])) continue;
    std::vector<MarshalScan::Ref> frames = a.frames(a.all[n]);
    if (frames.size() > kMaxFrames) frames.resize(kMaxFrames);
    std::set<int>& patterns = used[sheet_key(a.all[n])];
    Bytes starts, body;
    int count = 0;
    bool shows = false;
    for (MarshalScan::Ref f : frames) {
      starts.u16(count);
      const std::vector<MarshalScan::Ref> slots = m.items(f);
      for (size_t s = 0; s < std::min(slots.size(), kMaxCels); ++s) {
        const std::vector<MarshalScan::Ref> c = m.items(slots[s]);
        if (c.size() <= Focus || m.integer(c[Visible]) != 1) continue;
        if (++cels > kMaxAllCels || ++count > 0xFFFF) return false;
        const int pattern = m.integer(c[Pattern]);
        if (pattern >= 0 && pattern < 250) patterns.insert(pattern);
        shows = shows || pattern >= 0 || s > 1;
        auto val = [&](int k, int lo, int hi) { return std::clamp(m.integer(c[static_cast<size_t>(k)]), lo, hi); };
        for (int k : {X, Y, ZoomX, ZoomY, Angle}) body.u16(val(k, -32768, 32767));
        body.u8(static_cast<int64_t>(s)).u8(pattern == -1 ? 255 : pattern == -2 ? 254 : std::clamp(pattern, 0, 253)).u8(val(Opacity, 0, 255));
        body.u8((val(Mirror, 0, 1)) | val(Blend, 0, 2) << 1 | val(Priority, 0, 3) << 3).u8(val(Focus, 0, 4));
        for (int k = 0; k < 4; ++k) body.u8(val(ColorRed + k, 0, 255));
        body.u8(val(ToneRed + 3, 0, 255));
        for (int k = 0; k < 3; ++k) body.u16(val(ToneRed + k, -255, 255));
        body.u16(0);
      }
    }
    starts.u16(count);
    std::vector<MarshalScan::Ref> timings = m.items(m.ivar(a.all[n], "timing"));
    if (timings.size() > kMaxTimings) timings.resize(kMaxTimings);
    if (frames.empty() || (!shows && timings.empty() && frames.size() < 2)) continue;  // an empty slot of the editor's
    Bytes head;
    head.u8(static_cast<int64_t>(frames.size())).u8(static_cast<int64_t>(timings.size()));
    for (MarshalScan::Ref t : timings) {
      const int type = std::clamp(m.integer(m.ivar(t, "timingType")), 0, 255);
      const std::string name = m.text(m.ivar(t, "name"));
      auto val = [&](const char* k, int lo, int hi) { return std::clamp(m.integer(m.ivar(t, k)), lo, hi); };
      int set = 0, bit = 1;
      for (const char* k : {"colorRed", "colorGreen", "colorBlue", "colorAlpha", "opacity", "bgX", "bgY"}) {
        if (!m.is_nil(m.ivar(t, k))) set |= bit;
        bit *= 2;
      }
      head.u8(val("frame", 0, 255)).u8(type).u8(type == 0 ? val("volume", 0, 100) : 0).u8(type == 0 ? val("pitch", 0, 255) : 0);
      head.u32(type == 0 && !name.empty() ? AudioExport::key("anim", name) : 0);
      head.u16((type == 1 || type == 3) && !name.empty() ? plane(name) : kNone);
      head.u16(val("bgX", -4096, 4096)).u16(val("bgY", -4096, 4096)).u8(val("duration", 0, 255)).u8(set);
      for (const char* k : {"colorRed", "colorGreen", "colorBlue", "colorAlpha", "opacity"}) head.u8(val(k, 0, 255));
      head.u8(0).u16(0);
    }
    bodies[n] = std::move(head.raw(starts.b).raw(body.b));
    anims_[n] = 1;
    ++report->animations;
  }
  for (const auto& [k, patterns] : used)
    if (sheet(k.first, k.second, patterns) != kNone) ++report->sheets;
  for (size_t n = 0; n < bodies.size(); ++n) {
    if (!anims_[n]) {
      index_.u32(0).u32(0).u32(0);
      continue;
    }
    Bytes full;
    const auto it = sheets_.find(sheet_key(a.all[n]));
    full.u16(it == sheets_.end() ? kNone : it->second).raw(bodies[n].b);
    const std::vector<uint8_t> z = pics_.pack(full.b);
    index_.u32(pics_.store(z)).u32(static_cast<int64_t>(z.size())).u32(static_cast<int64_t>(full.size()));
    const std::string name = m.text(m.ivar(a.all[n], "name"));
    if (name.compare(0, 7, "Common:") == 0) common_.u32(symbol_hash(name.substr(7).c_str())).u32(static_cast<int64_t>(n));
  }
  return true;
}

// pbFindMoveAnimation for every move, with its stand-ins by type.
void Export::moves() {
  static const std::map<std::string, std::vector<const char*>> kDefault = {
      {"NORMAL", {"TACKLE", "SONICBOOM", "DEFENSECURL", "EXPLOSION", "SWIFT", "TAILWHIP"}},
      {"FIGHTING", {"MACHPUNCH", "AURASPHERE", "DETECT", "", "", ""}},
      {"FLYING", {"WINGATTACK", "GUST", "ROOST", "", "AIRCUTTER", "FEATHERDANCE"}},
      {"POISON", {"POISONSTING", "SLUDGE", "ACIDARMOR", "", "ACID", "POISONPOWDER"}},
      {"GROUND", {"SANDTOMB", "MUDSLAP", "", "EARTHQUAKE", "EARTHPOWER", "MUDSPORT"}},
      {"ROCK", {"ROCKTHROW", "POWERGEM", "ROCKPOLISH", "ROCKSLIDE", "", "SANDSTORM"}},
      {"BUG", {"TWINEEDLE", "BUGBUZZ", "QUIVERDANCE", "", "STRUGGLEBUG", "STRINGSHOT"}},
      {"GHOST", {"LICK", "SHADOWBALL", "GRUDGE", "", "", "CONFUSERAY"}},
      {"STEEL", {"IRONHEAD", "MIRRORSHOT", "IRONDEFENSE", "", "", "METALSOUND"}},
      {"FIRE", {"FIREPUNCH", "EMBER", "SUNNYDAY", "", "INCINERATE", "WILLOWISP"}},
      {"WATER", {"CRABHAMMER", "WATERGUN", "AQUARING", "", "SURF", "WATERSPORT"}},
      {"GRASS", {"VINEWHIP", "MEGADRAIN", "COTTONGUARD", "RAZORLEAF", "", "SPORE"}},
      {"ELECTRIC", {"THUNDERPUNCH", "THUNDERSHOCK", "CHARGE", "", "DISCHARGE", "THUNDERWAVE"}},
      {"PSYCHIC", {"ZENHEADBUTT", "CONFUSION", "CALMMIND", "", "SYNCHRONOISE", "MIRACLEEYE"}},
      {"ICE", {"ICEPUNCH", "ICEBEAM", "MIST", "", "POWDERSNOW", "HAIL"}},
      {"DRAGON", {"DRAGONCLAW", "DRAGONRAGE", "DRAGONDANCE", "", "TWISTER", ""}},
      {"DARK", {"PURSUIT", "DARKPULSE", "HONECLAWS", "", "SNARL", "EMBARGO"}},
      {"FAIRY", {"TACKLE", "FAIRYWIND", "MOONLIGHT", "", "SWIFT", "SWEETKISS"}}};
  // GameData::Target: how many it hits (2 = several); the rest hit none.
  static const std::map<std::string, int> kTargets = {
      {"NearAlly", 1}, {"UserOrNearAlly", 1}, {"UserAndAllies", 2}, {"NearFoe", 1}, {"RandomNearFoe", 1},
      {"AllNearFoes", 2}, {"Foe", 1}, {"AllFoes", 2}, {"NearOther", 1}, {"AllNearOthers", 2}, {"Other", 1}, {"AllBattlers", 2}};
  std::vector<uint8_t> buf;
  Marshal table;
  const Marshal* mv = game_.exists("Data/moves.dat") ? game_.load("moves.dat") : nullptr;
  if (!mv || !game_.files().read("Data/move2anim.dat", buf) || !table.parse(buf.data(), buf.size())) return;
  std::map<std::string, int64_t> numbers;
  for (const auto& [k, v] : mv->root().pairs)
    if (mv->at(k).type == MType::Symbol) numbers[mv->at(k).s] = to_i(mv->ivar(mv->at(v), "id_number"));
  // An animation and whether it is one made for the foe's side; -1 = none.
  struct Found {
    int anim = kNone;
    bool foe = false;
  };
  auto listed = [&](int side, int64_t id) {
    const MNode& n = id < 0 ? Marshal::nil() : table.item(table.item(table.root(), static_cast<size_t>(side)), static_cast<size_t>(id));
    return n.type == MType::Int && n.i >= 0 && static_cast<uint64_t>(n.i) < anims_.size() ? static_cast<int>(n.i) : kNone;
  };
  auto find = [&](int side, const std::string& move) {
    Found f;
    const auto it = numbers.find(move);
    if (move.empty() || it == numbers.end()) return f;
    if (side == 1) f.anim = listed(1, it->second), f.foe = f.anim != kNone;
    if (f.anim == kNone) f.anim = listed(0, it->second);
    return f;
  };
  std::map<uint32_t, std::vector<uint8_t>> rows;
  for (const auto& [k, v] : mv->root().pairs) {
    if (mv->at(k).type != MType::Symbol) continue;
    const MNode& move = mv->at(v);
    Bytes row;
    int flags = 0;
    for (int side = 0; side < 2; ++side) {
      Found f = find(side, mv->at(k).s);
      if (f.anim != kNone) flags |= 1 << side;  // its own: later hits have the next ones
      const auto type = kDefault.find(mv->ivar(move, "type").s);
      if (f.anim == kNone && type != kDefault.end()) {
        const std::string aim = mv->ivar(move, "target").s;
        const auto t = kTargets.find(aim);
        const int hits = t == kTargets.end() ? 0 : t->second;
        size_t kind = static_cast<size_t>(clamp(to_i(mv->ivar(move, "category")), 0, 2));
        if (hits > 1 || aim == "FoeSide" || aim == "BothSides") kind += 3;
        if (kind == 2 && hits > 0) kind += 3;
        f = find(side, type->second[kind]);
        if (f.anim == kNone && kind >= 3) f = find(side, type->second[kind - 3]);
        if (f.anim == kNone) f = find(side, type->second[2]);
      }
      if (f.anim == kNone) f = find(side, "TACKLE");
      if (f.foe) flags |= 4;
      row.u16(f.anim);
    }
    row.u8(flags).u8(0);
    rows[symbol_hash(mv->at(k).s.c_str())] = std::move(row.b);
  }
  for (const auto& [hash, row] : rows) moves_.u32(hash).raw(row);
}

int Export::battleback(const char* dir, const std::string& name) {
  const std::string key = std::string(dir) + "/" + lower(name);
  const auto [it, fresh] = backs_.emplace(key, kNone);
  if (!fresh) return it->second;
  Image i;
  if (!game_.files().exists("Graphics/Battlebacks/" + key + ".png") || !game_.image("Battlebacks/" + std::string(dir), lower(name), &i) || i.empty()) return kNone;
  if (std::strcmp(dir, "base") == 0) {
    i = halved(i);
  } else {
    if (i.w > 512 || i.h > 512) i = cropped(i, 0, 0, std::min(i.w, 512), std::min(i.h, 512));
    smooth(&i);
  }
  return it->second = pics_.add(i);
}

// By day, in the evening and at night (getBackdropSpriteFullPath).
void Export::times(const char* dir, const std::string& name, int out[3]) {
  static const char* const kTime[3] = {"", "_eve", "_night"};
  out[0] = name.empty() ? kNone : battleback(dir, name);
  for (int t = 1; t < 3; ++t) {
    out[t] = name.empty() ? kNone : battleback(dir, name + kTime[t]);
    if (out[t] == kNone) out[t] = out[0];
  }
}

// Which background each map's battles have (pbPrepareBattle), and which ground.
void Export::backgrounds(BattleArtReport* report) {
  static const std::map<std::string, const char*> kEnvBack = {
      {"Cave", "cave"}, {"Grass", "field"}, {"Rock", "mountain"}, {"Underwater", "underwater"},
      {"StillWater", "water"}, {"MovingWater", "water"}, {"Forest", "forest"}};
  static const std::map<std::string, const char*> kEnvBase = {
      {"Grass", "grass"}, {"TallGrass", "grass"}, {"MovingWater", "water"}, {"StillWater", "water"}, {"Sand", "sand"},
      {"ForestGrass", "grass"}, {"Snow", "snow"}, {"Ice", "ice"}, {"Bridge", "bridge"}};
  auto put = [&](Bytes& b, const int v[3]) { b.u16(v[0]).u16(v[1]).u16(v[2]); };
  // What the bases of a background are named after: "city-rustboro" uses "city".
  auto simple = [](const std::string& n) { return n.substr(0, n.find('-')); };
  auto base_of = [&](const std::string& name, int out[3]) {
    times("base", name, out);
    if (out[0] == kNone) times("base", "indoora", out);
  };
  auto map_row = [&](int64_t id, const std::string& back, const std::string& water, const std::string& env) {
    int v[3];
    maps_.u16(id);
    times("battlebg", back, v);
    if (v[0] == kNone) times("battlebg", "indoora", v);
    put(maps_, v);
    const auto own = kEnvBase.find(env);
    base_of(own != kEnvBase.end() ? own->second : simple(back), v);
    put(maps_, v);
    base_of(simple(back), v);
    put(maps_, v);
    times("battlebg", water, v);
    put(maps_, v);
    base_of(simple(water), v);
    put(maps_, v);
  };
  if (const Marshal* md = game_.exists("Data/map_metadata.dat") ? game_.load("map_metadata.dat") : nullptr)
    for (const auto& [k, v] : md->root().pairs) {
      const MNode& key = md->at(k);
      const MNode& map = md->at(v);
      if (key.type != MType::Int || key.i <= 0 || key.i > 0xFFFF) continue;
      const std::string env = md->ivar(map, "battle_environment").s;
      const bool outdoor = truthy(md->ivar(map, "outdoor_map"));
      std::string back = lower(md->ivar(map, "battle_background").s);
      if (back.empty())
        if (const auto it = kEnvBack.find(env); it != kEnvBack.end()) back = it->second;
      if (back.empty() && outdoor && truthy(md->ivar(map, "teleport_destination")) && truthy(md->ivar(map, "announce_location"))) back = "city";
      if (back.empty()) back = outdoor ? "field" : "indoora";
      std::string water = lower(md->ivar(map, "battle_background_water").s);
      map_row(key.i, back, water.empty() ? "water" : water, env);
    }
  map_row(0, "indoora", "water", "");  // any other map
  // The ground by terrain tag number (GameData::TerrainTag#battle_environment).
  static const struct {
    const char* base;  // "" = the background's own
    int tags[9];
  } kTags[] = {{"grass", {2, 10, 14, 24, 25, 26, 37, 47}}, {"sand", {3, 38, 41}}, {"water", {5, 6, 7, 27, 42}},
               {"ice", {12}}, {"snow", {44}}, {"", {15, 16, 28, 43, 45}}};
  int env[64][3];
  for (auto& e : env) e[0] = e[1] = e[2] = kNone;
  for (const auto& t : kTags)
    for (int tag : t.tags)
      if (tag) {
        if (*t.base) times("base", t.base, env[tag]);
        if (env[tag][0] == kNone) env[tag][0] = env[tag][1] = env[tag][2] = kBlank;
      }
  for (const auto& e : env) put(env_, e);
  for (const auto& [name, pic] : backs_)
    if (pic != kNone) ++report->backgrounds;
  report->pictures = pics_.count;
}

}  // namespace

bool battle_pack(Game& game, PackWriter* out, BattleArtReport* report) {
  Export e(game);
  if (!e.animations(report)) return false;
  e.moves();
  e.backgrounds(report);
  return e.finish(out);
}

std::vector<std::string> battle_sounds(Game& game) {
  std::set<std::string> names;
  const Animations a(game);
  if (a.ok)
    for (MarshalScan::Ref r : a.all)
      for (MarshalScan::Ref t : a.m.items(a.m.ivar(r, "timing")))
        if (a.m.integer(a.m.ivar(t, "timingType")) == 0)
          if (std::string n = a.m.text(a.m.ivar(t, "name")); !n.empty()) names.insert(std::move(n));
  return {names.begin(), names.end()};
}

}  // namespace pif::convert
