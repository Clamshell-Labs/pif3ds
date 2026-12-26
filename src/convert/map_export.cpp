#include "convert/map_export.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>

#include "convert/chars.h"
#include "convert/limits.h"
#include "convert/png.h"

namespace pif::convert {

bool Table::load(const MNode& n) {
  *this = Table{};
  if (n.type != MType::UserData || n.s.size() < 20) return false;
  auto u32 = [&](size_t o) {
    return static_cast<uint32_t>(static_cast<uint8_t>(n.s[o])) | static_cast<uint32_t>(static_cast<uint8_t>(n.s[o + 1])) << 8 |
           static_cast<uint32_t>(static_cast<uint8_t>(n.s[o + 2])) << 16 | static_cast<uint32_t>(static_cast<uint8_t>(n.s[o + 3])) << 24;
  };
  xsize = static_cast<int>(u32(4));
  ysize = static_cast<int>(u32(8));
  zsize = static_cast<int>(u32(12));
  if (xsize < 0 || ysize < 0 || zsize < 0) xsize = ysize = zsize = 0;
  const size_t count = std::min<size_t>(u32(16), (n.s.size() - 20) / 2);
  data.resize(count);
  for (size_t i = 0; i < count; ++i)
    data[i] = static_cast<int16_t>(static_cast<uint8_t>(n.s[20 + 2 * i]) | static_cast<uint8_t>(n.s[21 + 2 * i]) << 8);
  return true;
}

namespace {

constexpr int kAtlasW = 512, kAtlasMaxH = 1024, kTile = 16, kSrc = 32;
constexpr int kAutotileIds = 48, kFirstStatic = 384, kDefaultFrameMs = 250;
constexpr uint16_t kNone = 0xFFFF;
constexpr int kFlagAnim = 1, kFlagEmpty = 2, kFlagSnapEdges = 1, kFlagDark = 2, kFlagCanBike = 4, kFlagAlwaysBike = 8, kFlagOutdoor = 16;
constexpr int kTagDeepWater = 5;  // the only can_dive terrain tag

bool transparent(const Image& img) {
  for (size_t i = 3; i < img.rgba.size(); i += 4)
    if (img.rgba[i]) return false;
  return true;
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// "Home door", but not "OutdoorLight".
bool names_door(const std::string& name) {
  for (size_t at = name.find("door"); at != std::string::npos; at = name.find("door", at + 1))
    if (at < 3 || name.compare(at - 3, 3, "out") != 0) return true;
  return false;
}

// RMXP tile ids to 16 px frames (TileSource).
class TileSource {
 public:
  struct Tile {
    std::vector<Image> frames;
    int frame_ms = 0;
  };

  TileSource(Game& game, const Marshal& tm, const MNode& tileset) : game_(game), tm_(tm), tileset_(tileset) {}

  bool open(std::string* error) {
    patterns_ = game_.constant("AUTOTILE_PATTERNS");
    const std::string name = to_s(tm_, tm_.ivar(tileset_, "tileset_name"));
    sheet_ = game_.tileset_sheet(name);
    if (sheet_) return true;
    *error = "tileset graphic " + (name.empty() ? "(no name)" : name) + " not found";
    return false;
  }

  const Tile* tile(int id) {
    auto it = cache_.find(id);
    if (it != cache_.end()) return it->second.get();
    std::unique_ptr<Tile> t = build(id);
    const Tile* out = t.get();
    cache_[id] = std::move(t);
    return out;
  }

 private:
  std::unique_ptr<Tile> build(int id) {
    if (id < kAutotileIds) return nullptr;
    auto t = std::make_unique<Tile>();
    if (id >= kFirstStatic) {
      t->frames.push_back(static16(id));
    } else {
      std::vector<Image> frames32;
      if (!autotile32(id, &frames32, &t->frame_ms)) return nullptr;
      bool exact = true;
      for (const Image& f : frames32) t->frames.push_back(f.half(&exact));
    }
    for (const Image& f : t->frames)
      if (!transparent(f)) return t;
    return nullptr;
  }

  Image static16(int id) const {
    const int idx = id - kFirstStatic, row = idx / 8;
    return row >= sheet_->h / kTile ? Image(kTile, kTile) : sheet_->crop((idx % 8) * kTile, row * kTile, kTile, kTile);
  }

  const Image* autotile_sheet(const std::string& name) {
    auto it = autotiles_.find(name);
    if (it == autotiles_.end()) {
      auto img = std::make_unique<Image>();
      if (!game_.image("Autotiles", name, img.get())) img.reset();
      it = autotiles_.emplace(name, std::move(img)).first;
    }
    return it->second.get();
  }

  bool autotile32(int id, std::vector<Image>* out, int* ms) {
    const int slot = id / kAutotileIds - 1;
    const std::string name = to_s(tm_, tm_.item(tm_.ivar(tileset_, "autotile_names"), static_cast<size_t>(slot)));
    if (name.empty()) return false;
    const Image* sheet = autotile_sheet(name);
    if (!sheet) return false;
    // /\[\s*(\d+?)\s*\]\s*$/ : frame time in 1/20 s.
    *ms = kDefaultFrameMs;
    {
      size_t e = name.size();
      while (e > 0 && std::isspace(static_cast<unsigned char>(name[e - 1]))) --e;
      if (e > 0 && name[e - 1] == ']') {
        size_t q = e - 1;
        while (q > 0 && std::isspace(static_cast<unsigned char>(name[q - 1]))) --q;
        const size_t de = q;
        while (q > 0 && std::isdigit(static_cast<unsigned char>(name[q - 1]))) --q;
        const size_t ds = q;
        while (q > 0 && std::isspace(static_cast<unsigned char>(name[q - 1]))) --q;
        if (de > ds && q > 0 && name[q - 1] == '[') *ms = static_cast<int>(clamp(std::atoll(name.substr(ds, de - ds).c_str()), 0, 1000)) * 50;
      }
    }
    const int pattern = id % kAutotileIds;
    if (sheet->h == kSrc) {
      const int frames = std::max(sheet->w / kSrc, 1);
      for (int f = 0; f < frames; ++f) out->push_back(sheet->crop(f * kSrc, 0, kSrc, kSrc));
      return true;
    }
    const int frames = std::max(sheet->w / (3 * kSrc), 1);
    const bool expanded = sheet->h == kSrc * 6;
    for (int f = 0; f < frames; ++f) {
      if (expanded && (pattern == 1 || pattern == 2 || pattern == 4 || pattern == 8)) {
        const int col = (pattern == 2 || pattern == 4) ? 1 : 0;
        const int row = (pattern == 1 || pattern == 2) ? 4 : 5;
        out->push_back(sheet->crop(f * kSrc * 3 + col * kSrc, row * kSrc, kSrc, kSrc));
      } else {
        out->push_back(compose(*sheet, pattern, f));
      }
    }
    return true;
  }

  Image compose(const Image& sheet, int pattern, int frame) const {
    Image out(kSrc, kSrc);
    const int half = kSrc / 2;
    if (!patterns_ || patterns_->kind != RValue::Kind::Array) return out;
    const size_t a = static_cast<size_t>(pattern >> 3), b = static_cast<size_t>(pattern & 7);
    if (a >= patterns_->items.size() || b >= patterns_->items[a].items.size()) return out;
    const RValue& chunks = patterns_->items[a].items[b];
    for (size_t i = 0; i < chunks.items.size(); ++i) {
      const int c = static_cast<int>(clamp(chunks.items[i].i, 1, 48)) - 1;
      const int sx = (c % 6) * half + frame * kSrc * 3, sy = (c / 6) * half;
      out.blit(sheet.crop(sx, sy, half, half), static_cast<int>(i % 2) * half, static_cast<int>(i / 2) * half);
    }
    return out;
  }

  Game& game_;
  const Marshal& tm_;
  const MNode& tileset_;
  const RValue* patterns_ = nullptr;
  const Image* sheet_ = nullptr;  // the tileset at half size
  std::map<int, std::unique_ptr<Tile>> cache_;
  std::map<std::string, std::unique_ptr<Image>> autotiles_;
};

const MNode* custom_route(const Marshal& m, const MNode& pg) {
  return to_i(m.ivar(pg, "move_type")) == 3 ? &m.ivar(pg, "move_route") : nullptr;
}

// "Trainer(n)" -> n, "Counter(n)" -> 0x80 | n (case-insensitive, anywhere in the name).
int sight(const std::string& name) {
  const std::string l = lower(name);
  for (int kind = 0; kind < 2; ++kind) {
    const std::string key = kind == 0 ? "trainer(" : "counter(";
    for (size_t p = 0; (p = l.find(key, p)) != std::string::npos; ++p) {
      size_t q = p + key.size();
      const size_t d = q;
      while (q < l.size() && std::isdigit(static_cast<unsigned char>(l[q]))) ++q;
      if (q == d || q >= l.size() || l[q] != ')') continue;
      const int n = std::min(std::atoi(l.substr(d, q - d).c_str()), 0x7F);
      return kind == 0 ? n : (0x80 | n);
    }
  }
  return 0;
}

}  // namespace

// The map below (dive_map_id), the map above, and one bit per tile of the map
// above: deep water, where the player can surface. Maps that dive into one the
// game doesn't have count as shallow.
void MapExport::dive_record(std::vector<Record>* out) {
  if (!game_.exists("Data/map_metadata.dat")) return;
  const Marshal* md = game_.load("map_metadata.dat");
  if (!md) return;
  auto there = [&](int64_t id) {
    char name[40];
    std::snprintf(name, sizeof name, "Data/Map%03d.rxdata", static_cast<int>(id));
    return id > 0 && id <= kMaxMapId && game_.exists(name);
  };
  int64_t below = 0, above = 0;
  for (const auto& kv : md->root().pairs) {
    const int64_t id = to_i(md->at(kv.first)), to = to_i(md->ivar(md->at(kv.second), "dive_map_id"));
    if (id == id_ && there(to)) below = to;
    if (to == id_ && !above && there(id)) above = id;
  }
  if (!below && !above) return;
  Bytes rec;
  if (!above) {
    rec.u16(below).u16(0).u16(0).u16(0);
  } else {
    const Marshal* mm = game_.map(static_cast<int>(above));
    const Marshal* tsm = game_.load("Tilesets.rxdata");
    Table data, tags;
    if (!mm || !tsm || !data.load(mm->ivar(mm->root(), "data")) || !data.is_map()) return;
    tags.load(tsm->ivar(tsm->item(tsm->root(), static_cast<size_t>(to_i(mm->ivar(mm->root(), "tileset_id")))), "terrain_tags"));
    const size_t n = static_cast<size_t>(data.xsize) * data.ysize;
    rec.u16(below).u16(above).u16(data.xsize).u16(data.ysize);
    std::vector<uint8_t> bits((n + 7) / 8);
    for (size_t i = 0; i < n; ++i)
      for (int l = 2; l >= 0; --l) {
        const size_t id = static_cast<size_t>(data.data[static_cast<size_t>(l) * n + i]);
        const int tag = id < tags.data.size() ? tags.data[id] : 0;
        if (tag == 0 || tag == 4 || tag == 13 || tag == 39 || tag == 40) continue;  // none, bridges, neutral
        if (tag == kTagDeepWater) bits[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
        break;
      }
    rec.raw(bits);
  }
  out->push_back({"DIVE", std::move(rec.b)});
}

bool MapExport::build(std::vector<Record>* out) {
  const Marshal* mm = game_.map(id_);
  const Marshal* tsm = game_.load("Tilesets.rxdata");
  const Marshal* infos = game_.load("MapInfos.rxdata");
  if (!mm || !tsm || !infos) {
    error_ = game_.error();
    return false;
  }
  const MNode& map = mm->root();
  const int64_t tileset_id = to_i(mm->ivar(map, "tileset_id"));
  const MNode& tileset = tsm->item(tsm->root(), static_cast<size_t>(tileset_id));
  if (tileset.type == MType::Nil) {
    error_ = "map " + std::to_string(id_) + ": tileset " + std::to_string(tileset_id) + " missing";
    return false;
  }
  TileSource tiles(game_, *tsm, tileset);

  Table data;
  if (!data.load(mm->ivar(map, "data"))) {
    error_ = "map " + std::to_string(id_) + ": no tile data";
    return false;
  }
  if (!data.is_map()) {
    error_ = "map " + std::to_string(id_) + ": unexpected layer count";
    return false;
  }
  const int w = data.xsize, h = data.ysize, layers = 3;

  // ---- events (EventExport) ----
  std::vector<std::pair<int64_t, const MNode*>> events;
  for (const auto& kv : mm->ivar(map, "events").pairs) events.push_back({to_i(mm->at(kv.first)), &mm->at(kv.second)});
  std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<std::string> sheet_names;
  std::vector<int> event_tiles;
  common_events_.clear();
  auto push_unique = [](auto& v, const auto& x) {
    if (std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x);
  };
  for (const auto& e : events) {
    for (int pi : mm->ivar(*e.second, "pages").items) {
      const MNode& pg = mm->at(pi);
      const MNode& list = mm->ivar(pg, "list");
      std::vector<std::string> route_sheets;
      for (int ci : list.items) {
        const MNode& c = mm->at(ci);
        const int64_t code = to_i(mm->ivar(c, "code"));
        if (code == 117) push_unique(common_events_, to_i(mm->item(mm->ivar(c, "parameters"), 0)));
        if (code == 209) EventCompiler::route_graphics(*mm, mm->item(mm->ivar(c, "parameters"), 1), &route_sheets);
        if (code == 355 && to_s(*mm, mm->item(mm->ivar(c, "parameters"), 0)).find("pbBattleChallengeGraphic") != std::string::npos)
          for (const char* sheet : frontier_sheets()) push_unique(route_sheets, std::string(sheet));
      }
      if (const MNode* r = custom_route(*mm, pg)) EventCompiler::route_graphics(*mm, *r, &route_sheets);
      for (const std::string& s : route_sheets) push_unique(sheet_names, s);
      const MNode& g = mm->ivar(pg, "graphic");
      const std::string name = to_s(*mm, mm->ivar(g, "character_name"));
      const int tile = static_cast<int>(to_i(mm->ivar(g, "tile_id")));
      if (tile >= kFirstStatic) push_unique(event_tiles, tile);
      else if (!name.empty()) push_unique(sheet_names, name);
    }
  }

  // ---- tiles ----
  std::set<int> uniq_set(data.data.begin(), data.data.end());
  uniq_set.insert(event_tiles.begin(), event_tiles.end());
  const std::vector<int> uniq(uniq_set.begin(), uniq_set.end());
  if (!tiles.open(&error_)) {
    error_ = "map " + std::to_string(id_) + ": " + error_;
    return false;
  }
  std::map<int, uint16_t> local;
  for (size_t i = 0; i < uniq.size(); ++i) local[uniq[i]] = static_cast<uint16_t>(i);
  Table passages, priorities, terrain;
  passages.load(tsm->ivar(tileset, "passages"));
  priorities.load(tsm->ivar(tileset, "priorities"));
  terrain.load(tsm->ivar(tileset, "terrain_tags"));

  std::vector<const Image*> atlas_imgs;
  std::map<std::vector<uint8_t>, int> atlas_index;
  auto add_img = [&](const Image& img) {
    auto it = atlas_index.find(img.rgba);
    if (it != atlas_index.end()) return it->second;
    atlas_imgs.push_back(&img);
    const int idx = static_cast<int>(atlas_imgs.size()) - 1;
    atlas_index.emplace(img.rgba, idx);
    return idx;
  };
  Bytes ttab, anim, anfr;
  int anim_count = 0, frame_count = 0;
  for (int id : uniq) {
    const TileSource::Tile* t = id >= 0 ? tiles.tile(id) : nullptr;
    int flags = 0, ref = kNone;
    if (!t) {
      flags |= kFlagEmpty;
    } else if (t->frames.size() == 1) {
      ref = add_img(t->frames[0]);
    } else {
      flags |= kFlagAnim;
      ref = anim_count++;
      anim.u16(frame_count).u16(static_cast<int64_t>(t->frames.size())).u16(t->frame_ms).u16(0);
      for (const Image& f : t->frames) {
        anfr.u16(add_img(f));
        ++frame_count;
      }
    }
    auto val = [&](const Table& tb) { const int16_t* v = tb.at(static_cast<size_t>(id)); return v ? *v : 0; };
    ttab.u16(id).u8(val(passages)).u8(val(priorities)).u8(val(terrain)).u8(flags).u16(ref);
  }
  const int per_row = kAtlasW / kTile;
  const int rows = (static_cast<int>(atlas_imgs.size()) + per_row - 1) / per_row;
  const int atlas_h = std::max(rows, 1) * kTile;  // the runtime rounds the texture up to a power of two
  if (atlas_h > kAtlasMaxH) {
    error_ = "map " + std::to_string(id_) + ": too many atlas tiles";
    return false;
  }
  Image atlas(kAtlasW, atlas_h);
  for (size_t i = 0; i < atlas_imgs.size(); ++i)
    atlas.blit(*atlas_imgs[i], static_cast<int>(i % per_row) * kTile, static_cast<int>(i / per_row) * kTile);

  // ---- characters ----
  CharacterAtlas chars;
  std::map<std::string, int> sheet_index;
  for (const std::string& n : sheet_names) {
    Image img;
    if (!game_.image("Characters", n, &img)) continue;
    const int idx = chars.add(img, n);
    if (idx >= 0) sheet_index[n] = idx;
  }

  // ---- EVNT ----
  Bytes evs, pages;
  int page_count = 0;
  for (const auto& e : events) {
    const MNode& ev = *e.second;
    const MNode& pgs = mm->ivar(ev, "pages");
    const std::string ev_name = to_s(*mm, mm->ivar(ev, "name"));
    evs.u16(to_i(mm->ivar(ev, "id"))).u16(to_i(mm->ivar(ev, "x"))).u16(to_i(mm->ivar(ev, "y")));
    evs.u16(page_count).u16(static_cast<int64_t>(pgs.items.size())).u16(sight(ev_name));
    bool door = names_door(lower(ev_name));
    for (int pi : pgs.items) {
      const std::string cn = lower(to_s(*mm, mm->ivar(mm->ivar(mm->at(pi), "graphic"), "character_name")));
      if (cn.rfind("door", 0) == 0) door = true;
    }
    for (int pi : pgs.items) {
      const MNode& pg = mm->at(pi);
      const MNode& c = mm->ivar(pg, "condition");
      const MNode& g = mm->ivar(pg, "graphic");
      int cond = 0;
      if (truthy(mm->ivar(c, "switch1_valid"))) cond |= 1;
      if (truthy(mm->ivar(c, "switch2_valid"))) cond |= 2;
      if (truthy(mm->ivar(c, "variable_valid"))) cond |= 4;
      if (truthy(mm->ivar(c, "self_switch_valid"))) cond |= 8;
      const std::string ch = to_s(*mm, mm->ivar(c, "self_switch_ch"));
      const size_t sc = std::string("ABCD").find(ch);
      const int self_ch = ch.empty() || sc == std::string::npos ? 0 : static_cast<int>(sc);
      const std::string name = to_s(*mm, mm->ivar(g, "character_name"));
      const int tile = static_cast<int>(to_i(mm->ivar(g, "tile_id")));
      int sheet = kNone, loc = kNone;
      if (tile >= kFirstStatic) {
        loc = local[tile];
      } else if (!name.empty()) {
        auto it = sheet_index.find(name);
        if (it != sheet_index.end()) sheet = it->second;
      }
      int flags = 0;
      if (truthy(mm->ivar(pg, "walk_anime"))) flags |= 1;
      if (truthy(mm->ivar(pg, "step_anime"))) flags |= 2;
      if (truthy(mm->ivar(pg, "direction_fix"))) flags |= 4;
      if (truthy(mm->ivar(pg, "through"))) flags |= 8;
      if (truthy(mm->ivar(pg, "always_on_top"))) flags |= 16;
      if (door) flags |= 32;
      if (!name.empty()) flags |= 64;
      pages.u8(cond).u8(self_ch).u16(to_i(mm->ivar(c, "switch1_id"))).u16(to_i(mm->ivar(c, "switch2_id")));
      pages.u16(to_i(mm->ivar(c, "variable_id"))).u16(clamp(to_i(mm->ivar(c, "variable_value")), 0, 0xFFFF));
      pages.u16(sheet).u16(loc).u8(to_i(mm->ivar(g, "direction"))).u8(to_i(mm->ivar(g, "pattern")));
      pages.u8(to_i(mm->ivar(g, "opacity"))).u8(to_i(mm->ivar(pg, "trigger"))).u8(to_i(mm->ivar(pg, "move_type")));
      pages.u8(to_i(mm->ivar(pg, "move_speed"))).u8(to_i(mm->ivar(pg, "move_frequency"))).u8(flags);
      pages.u16(0).u16(0).u16(0).u8(0).u8(0).u16(0);
    }
    page_count += static_cast<int>(pgs.items.size());
  }
  Bytes evnt;
  evnt.u16(static_cast<int64_t>(events.size())).u16(page_count).u32(0).raw(evs.b).raw(pages.b);

  // ---- ESCR ----
  EventCompiler compiler(*mm, cov_, &sheet_index, [this](const std::string& n) { return game_.constant(n); }, audio_);
  std::vector<std::pair<std::vector<uint8_t>, int>> blobs;
  for (const auto& e : events) {
    for (int pi : mm->ivar(*e.second, "pages").items) {
      const MNode& pg = mm->at(pi);
      std::vector<uint8_t> blob;
      int route = -1;
      if (!compiler.compile(mm->ivar(pg, "list"), custom_route(*mm, pg), &blob, &route, &error_)) return false;
      blobs.push_back({std::move(blob), route});
    }
  }
  Bytes escr_index, escr_body;
  const size_t escr_off = 4 + 8 * blobs.size();
  for (const auto& b : blobs) {
    escr_index.u32(static_cast<int64_t>(escr_off + escr_body.size())).u16(static_cast<int64_t>(b.first.size()));
    escr_index.u16(b.second >= 0 ? b.second : kNone);
    escr_body.raw(b.first);
  }
  Bytes escr;
  escr.u16(static_cast<int64_t>(blobs.size())).u16(0).raw(escr_index.b).raw(escr_body.b);

  // ---- CONN ----
  Bytes conn;
  std::vector<std::array<int64_t, 3>> conns;
  if (game_.exists("Data/map_connections.dat")) {
    if (const Marshal* cm = game_.load("map_connections.dat")) {
      auto dims = [&](int64_t mid, int64_t* dw, int64_t* dh) {
        return game_.map_size(static_cast<int>(mid), dw, dh);
      };
      auto edge = [&](int64_t mid, const std::string& e, int64_t coord, int64_t* x, int64_t* y) {
        int64_t dw = 0, dh = 0;
        if (!dims(mid, &dw, &dh)) return false;
        if (e == "N" || e == "n") *x = coord, *y = 0;
        else if (e == "S" || e == "s") *x = coord, *y = dh;
        else if (e == "W" || e == "w") *x = 0, *y = coord;
        else if (e == "E" || e == "e") *x = dw, *y = coord;
        else return false;
        return true;
      };
      for (int ci : cm->root().items) {
        const MNode& c = cm->at(ci);
        auto it = [&](size_t k) -> const MNode& { return cm->item(c, k); };
        int64_t ax, ay, bx, by;
        if (!edge(to_i(it(0)), to_s(*cm, it(1)), to_i(it(2)), &ax, &ay) ||
            !edge(to_i(it(3)), to_s(*cm, it(4)), to_i(it(5)), &bx, &by))
          continue;
        if (to_i(it(0)) == id_) conns.push_back({to_i(it(3)), ax - bx, ay - by});
        else if (to_i(it(3)) == id_) conns.push_back({to_i(it(0)), bx - ax, by - ay});
      }
    }
  }
  conn.u16(static_cast<int64_t>(conns.size())).u16(0);
  for (const auto& c : conns) conn.u16(c[0]).u16(c[1]).u16(c[2]).u16(0);

  // ---- header ----
  Bytes layr;
  for (int16_t id : data.data) layr.u16(local[id]);
  const std::string name = to_s(*infos, infos->ivar(infos->get_int(infos->root(), id_), "name"));
  int map_flags = 0;
  int64_t weather = 0, weather_chance = 0;
  if (game_.exists("Data/map_metadata.dat"))
    if (const Marshal* md = game_.load("map_metadata.dat")) {
      const MNode& meta = md->get_int(md->root(), id_);
      if (meta.type != MType::Nil && truthy(md->ivar(meta, "snap_edges"))) map_flags |= kFlagSnapEdges;
      if (meta.type != MType::Nil && truthy(md->ivar(meta, "dark_map"))) map_flags |= kFlagDark;
      if (meta.type != MType::Nil && (truthy(md->ivar(meta, "can_bicycle")) || truthy(md->ivar(meta, "outdoor_map"))))
        map_flags |= kFlagCanBike;
      if (meta.type != MType::Nil && truthy(md->ivar(meta, "always_bicycle"))) map_flags |= kFlagAlwaysBike;
      if (meta.type != MType::Nil && truthy(md->ivar(meta, "outdoor_map"))) {
        map_flags |= kFlagOutdoor;
        // GameData::Weather, by id_number (as far as maps, events and roaming Pokémon use them).
        static const char* const kWeathers[] = {"None",      "Rain",      "Storm", "Snow", "Blizzard",   "Sandstorm",
                                                "HeavyRain", "Sunny",     "Fog",   "Wind", "StrongWinds"};
        const MNode& w = md->ivar(meta, "weather");
        if (w.items.size() == 2)
          for (int k = 0; k < static_cast<int>(std::size(kWeathers)); ++k)
            if (md->item(w, 0).s == kWeathers[k]) weather = k, weather_chance = to_i(md->item(w, 1));
      }
    }
  Bytes hdr;
  hdr.u16(id_).u16(w).u16(h).u16(tileset_id).u16(static_cast<int64_t>(uniq.size()));
  hdr.u16(static_cast<int64_t>(atlas_imgs.size())).u16(kAtlasW).u16(atlas_h).u16(anim_count).u16(frame_count);
  hdr.u16(layers).u16(map_flags);

  out->push_back({"MHDR", std::move(hdr.b)});
  out->push_back({"NAME", std::vector<uint8_t>(name.begin(), name.end())});
  out->push_back({"LAYR", std::move(layr.b)});
  out->push_back({"TTAB", std::move(ttab.b)});
  out->push_back({"ANIM", std::move(anim.b)});
  out->push_back({"ANFR", std::move(anfr.b)});
  out->push_back({"ATLS", std::move(atlas.rgba)});
  out->push_back({"EVNT", std::move(evnt.b)});
  out->push_back({"ESCR", std::move(escr.b)});
  out->push_back({"CONN", std::move(conn.b)});
  dive_record(out);
  if (weather > 0) {
    Bytes b;
    b.u16(weather).u16(weather_chance);
    out->push_back({"MWTH", std::move(b.b)});
  }
  if (!chars.empty()) {
    std::vector<uint8_t> chdr, chtx;
    if (!chars.build(&chdr, &chtx, &error_)) {
      error_ = "map " + std::to_string(id_) + ": " + error_;
      return false;
    }
    out->push_back({"CHDR", std::move(chdr)});
    out->push_back({"CHTX", std::move(chtx)});
  }
  return true;
}

}  // namespace pif::convert
