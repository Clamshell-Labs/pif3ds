#include "world/map.h"

#include <cstring>

#include "core/bytes.h"

namespace pif::world {

MapError MapData::load(const PackView& pack, const TerrainTable* terrain) {
  terrain_ = terrain;
  const PackRecord hdr = pack.find(fourcc("MHDR"));
  const PackRecord lay = pack.find(fourcc("LAYR"));
  const PackRecord tt = pack.find(fourcc("TTAB"));
  const PackRecord an = pack.find(fourcc("ANIM"));
  const PackRecord af = pack.find(fourcc("ANFR"));
  const PackRecord at = pack.find(fourcc("ATLS"));
  const PackRecord nm = pack.find(fourcc("NAME"));
  const PackRecord cn = pack.find(fourcc("CONN"));
  if (!hdr || !lay || !tt || !at) return MapError::MissingRecord;
  if (hdr.size < 24) return MapError::BadRecord;
  const uint8_t* h = hdr.data;
  map_id_ = rd16(h + 0);
  w_ = rd16(h + 2);
  h_ = rd16(h + 4);
  tileset_id_ = rd16(h + 6);
  tile_count_ = rd16(h + 8);
  atlas_tiles_ = rd16(h + 10);
  atlas_w_ = rd16(h + 12);
  atlas_h_ = rd16(h + 14);
  anim_count_ = rd16(h + 16);
  anim_frames_ = rd16(h + 18);
  layers_count_ = rd16(h + 20);
  flags_ = rd16(h + 22);
  if (layers_count_ != 3 || w_ <= 0 || h_ <= 0) return MapError::BadRecord;
  if (lay.size != static_cast<uint32_t>(w_ * h_ * layers_count_ * 2)) return MapError::BadRecord;
  if (tt.size != tile_count_ * 8u) return MapError::BadRecord;
  if (at.size != static_cast<uint32_t>(atlas_w_) * atlas_h_ * 4) return MapError::BadRecord;
  if ((an ? an.size : 0) != anim_count_ * 8u || (af ? af.size : 0) != anim_frames_ * 2u) return MapError::BadRecord;
  layers_ = lay.data;
  ttab_ = tt.data;
  anim_ = an.data;
  anfr_ = af.data;
  atlas_ = at.data;
  // Validate every reference once so per-frame code can skip checks.
  const uint32_t cells = static_cast<uint32_t>(w_ * h_ * layers_count_);
  for (uint32_t i = 0; i < cells; ++i)
    if (rd16(layers_ + i * 2) >= tile_count_) return MapError::BadRecord;
  for (uint16_t i = 0; i < tile_count_; ++i) {
    const TileInfo t = tile(i);
    if (t.flags & kTileEmpty) continue;
    if (t.flags & kTileAnim) {
      if (t.ref >= anim_count_) return MapError::BadRecord;
      const AnimInfo a = anim(t.ref);
      if (a.count == 0 || a.frame_ms == 0 || a.first + a.count > anim_frames_) return MapError::BadRecord;
    } else if (t.ref >= atlas_tiles_) {
      return MapError::BadRecord;
    }
  }
  for (uint16_t i = 0; i < anim_frames_; ++i)
    if (anim_frame_atlas(i) >= atlas_tiles_) return MapError::BadRecord;
  conn_ = nullptr;
  conn_count_ = 0;
  if (cn) {
    if (cn.size < 4) return MapError::BadRecord;
    const uint16_t c = rd16(cn.data);
    if (cn.size != 4u + c * 8u) return MapError::BadRecord;
    conn_ = cn.data + 4;
    conn_count_ = c;
  }
  dive_below_ = dive_above_ = 0;
  if (const PackRecord dv = pack.find(fourcc("DIVE"))) {
    if (dv.size < 8) return MapError::BadRecord;
    dive_below_ = rd16(dv.data);
    dive_above_ = rd16(dv.data + 2);
    dive_w_ = rd16(dv.data + 4);
    dive_h_ = rd16(dv.data + 6);
    if (dv.size != 8u + (static_cast<uint32_t>(dive_w_) * dive_h_ + 7) / 8) return MapError::BadRecord;
    dive_bits_ = dv.data + 8;
  }
  weather_ = weather_chance_ = 0;
  if (const PackRecord w = pack.find(fourcc("MWTH")); w && w.size >= 4) {
    weather_ = rd16(w.data);
    weather_chance_ = rd16(w.data + 2);
  }
  const size_t n = nm ? (nm.size < sizeof(name_) - 1 ? nm.size : sizeof(name_) - 1) : 0;
  if (n) std::memcpy(name_, nm.data, n);
  name_[n] = '\0';
  return MapError::None;
}

bool MapData::can_surface(int x, int y) const {
  if (!dive_above_ || x < 0 || y < 0 || x >= dive_w_ || y >= dive_h_) return false;
  const uint32_t i = static_cast<uint32_t>(y) * dive_w_ + x;
  return dive_bits_[i / 8] >> (i % 8) & 1;
}

uint16_t MapData::cell(int x, int y, int layer) const {
  return rd16(layers_ + ((static_cast<size_t>(layer) * h_ + y) * w_ + x) * 2);
}

Connection MapData::connection(int i) const {
  const uint8_t* p = conn_ + i * 8;
  return Connection{rd16(p), static_cast<int16_t>(rd16(p + 2)), static_cast<int16_t>(rd16(p + 4))};
}

TileInfo MapData::tile(uint16_t local) const {
  const uint8_t* p = ttab_ + local * 8u;
  return TileInfo{rd16(p), p[2], p[3], p[4], p[5], rd16(p + 6)};
}

AnimInfo MapData::anim(uint16_t slot) const {
  const uint8_t* p = anim_ + slot * 8u;
  return AnimInfo{rd16(p), rd16(p + 2), rd16(p + 4)};
}

uint16_t MapData::anim_frame_atlas(uint16_t i) const { return rd16(anfr_ + i * 2u); }

uint16_t MapData::atlas_for(const TileInfo& t, uint32_t time_ms) const {
  if (t.flags & kTileEmpty) return kNoRef;
  if (!(t.flags & kTileAnim)) return t.ref;
  const AnimInfo a = anim(t.ref);
  return anim_frame_atlas(static_cast<uint16_t>(a.first + (time_ms / a.frame_ms) % a.count));
}

uint32_t MapData::terrain_flags(int x, int y, int layer) const {
  return terrain_ ? terrain_->get(tile(cell(x, y, layer)).terrain) : 0;
}

bool MapData::player_passable(int x, int y, int d, const PassState& s) const {
  if (!valid(x, y)) return false;
  // Ruby: (1 << (d / 2 - 1)) & 0x0f, where 1 << -1 == 0 for d = 0.
  const uint8_t bit = d >= 2 ? static_cast<uint8_t>((1 << (d / 2 - 1)) & 0x0f) : 0;
  for (int layer = 2; layer >= 0; --layer) {
    const TileInfo t = tile(cell(x, y, layer));
    const uint32_t tf = terrain_ ? terrain_->get(t.terrain) : 0;
    // Ignore bridge tiles if not on a bridge.
    if ((tf & kBridge) && s.bridge == 0) continue;
    // Water is passable while surfing (except waterfalls).
    if (s.surfing && (tf & kCanSurf) && !(tf & kWaterfall)) return true;
    if ((tf & kBridge) && s.bridge > 0) return (t.passage & bit) == 0 && (t.passage & 0x0f) != 0x0f;
    if (!(tf & kIgnorePassability)) {
      if ((t.passage & bit) != 0 || (t.passage & 0x0f) == 0x0f) return false;
      if (t.priority == 0) return true;
    }
  }
  return true;
}

bool MapData::can_move(int x, int y, int d, const PassState& s) const {
  const int nx = x + dir_dx(d);
  const int ny = y + dir_dy(d);
  if (!valid(nx, ny)) return false;
  return player_passable(x, y, d, s) && player_passable(nx, ny, 10 - d, s);
}

bool MapData::bush(int x, int y, const PassState& s) const {
  if (!valid(x, y)) return false;
  for (int layer = 2; layer >= 0; --layer) {
    const TileInfo t = tile(cell(x, y, layer));
    if (terrain_ && (terrain_->get(t.terrain) & kBridge) && s.bridge > 0) return false;
    if ((t.passage & 0x40) == 0x40) return true;
  }
  return false;
}

bool MapData::counter(int x, int y) const {
  if (!valid(x, y)) return false;
  for (int layer = 2; layer >= 0; --layer)
    if ((tile(cell(x, y, layer)).passage & 0x80) == 0x80) return true;
  return false;
}

bool MapData::deep_bush(int x, int y, const PassState& s) const {
  if (!valid(x, y)) return false;
  for (int layer = 2; layer >= 0; --layer) {
    const TileInfo t = tile(cell(x, y, layer));
    const uint32_t tf = terrain_ ? terrain_->get(t.terrain) : 0;
    if ((tf & kBridge) && s.bridge > 0) return false;
    if ((tf & kDeepBush) && (t.passage & 0x40) == 0x40) return true;
  }
  return false;
}

int MapData::terrain_tag_at(int x, int y, const PassState& s) const {
  if (!valid(x, y)) return 0;
  for (int layer = 2; layer >= 0; --layer) {
    const TileInfo t = tile(cell(x, y, layer));
    if (t.terrain == 0) continue;
    const uint32_t tf = terrain_ ? terrain_->get(t.terrain) : 0;
    if (tf & kIgnorePassability) continue;
    if ((tf & kBridge) && s.bridge == 0) continue;
    return t.terrain;
  }
  return 0;
}

uint32_t MapData::terrain_at(int x, int y, const PassState& s) const {
  const int tag = terrain_tag_at(x, y, s);
  return tag && terrain_ ? terrain_->get(tag) : 0;
}

}  // namespace pif::world
