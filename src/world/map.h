#pragma once
#include <cstddef>
#include <cstdint>

#include "core/pack.h"
#include "world/terrain.h"

namespace pif::world {

// RMXP directions (numpad): 2 down, 4 left, 6 right, 8 up.
enum Dir : uint8_t { kDown = 2, kLeft = 4, kRight = 6, kUp = 8 };
inline int dir_dx(int d) { return d == kRight ? 1 : d == kLeft ? -1 : 0; }
inline int dir_dy(int d) { return d == kDown ? 1 : d == kUp ? -1 : 0; }

// One entry of the per-map tile table ("TTAB", 8 bytes each).
struct TileInfo {
  uint16_t raw_id;
  uint8_t passage;   // RMXP passage bits: 1 down, 2 left, 4 right, 8 up, 0x40 bush, 0x80 counter
  uint8_t priority;  // 0 = below characters
  uint8_t terrain;
  uint8_t flags;     // kTileAnim, kTileEmpty
  uint16_t ref;      // atlas index, or animation slot when kTileAnim
};
constexpr uint8_t kTileAnim = 1;
constexpr uint8_t kTileEmpty = 2;
constexpr uint16_t kNoRef = 0xFFFF;

struct AnimInfo {
  uint16_t first;     // index into anim frame list
  uint16_t count;
  uint16_t frame_ms;
};

// Seamless map connection: the other map's origin sits at (dx, dy) in this
// map's tile coordinates.
struct Connection {
  uint16_t map_id;
  int16_t dx, dy;
};

constexpr uint16_t kMapSnapEdges = 1;  // MHDR flags: camera clamps to the map
constexpr uint16_t kMapDark = 2;       // dark until Flash or the Lantern is used
constexpr uint16_t kMapCanBike = 4;    // pbCanUseBike?
constexpr uint16_t kMapAlwaysBike = 8; // the Cycling Road
constexpr uint16_t kMapOutdoor = 16;   // under the open sky: Fly and Teleport work

// Player movement state that changes passability (Game_Map#playerPassable?).
struct PassState {
  bool surfing = false;
  bool bicycle = false;
  int bridge = 0;  // $PokemonGlobal.bridge
};

enum class MapError { None, Pack, MissingRecord, BadRecord };

// Zero-copy view of a map pack. Pointers alias the pack buffer, which must
// outlive the MapData.
class MapData {
 public:
  MapError load(const PackView& pack, const TerrainTable* terrain);

  int width() const { return w_; }
  int height() const { return h_; }
  int map_id() const { return map_id_; }
  int tileset_id() const { return tileset_id_; }
  const char* name() const { return name_; }  // NUL-terminated copy (max 63 bytes)
  bool dark() const { return (flags_ & kMapDark) != 0; }
  bool can_bike() const { return (flags_ & (kMapCanBike | kMapAlwaysBike)) != 0; }
  int weather() const { return weather_; }  // GameData::Weather id_number, 0 = none
  int weather_chance() const { return weather_chance_; }  // percent
  bool always_bike() const { return (flags_ & kMapAlwaysBike) != 0; }
  bool outdoor() const { return (flags_ & kMapOutdoor) != 0; }
  bool snap_edges() const { return (flags_ & kMapSnapEdges) != 0; }

  int dive_below() const { return dive_below_; }  // the map Dive leads to, 0 = none
  int dive_above() const { return dive_above_; }  // the map to surface on, 0 = none
  bool can_surface(int x, int y) const;           // deep water above (x, y)

  int connection_count() const { return conn_count_; }
  Connection connection(int i) const;

  bool valid(int x, int y) const { return x >= 0 && y >= 0 && x < w_ && y < h_; }
  // Local tile index at (x, y, layer). Caller guarantees valid().
  uint16_t cell(int x, int y, int layer) const;
  TileInfo tile(uint16_t local) const;
  uint16_t tile_count() const { return tile_count_; }

  AnimInfo anim(uint16_t slot) const;
  uint16_t anim_frame_atlas(uint16_t frame_index) const;
  // Atlas index to draw for a tile at time t (ms), or kNoRef for nothing.
  uint16_t atlas_for(const TileInfo& t, uint32_t time_ms) const;

  uint16_t atlas_tiles() const { return atlas_tiles_; }
  uint16_t atlas_w() const { return atlas_w_; }
  uint16_t atlas_h() const { return atlas_h_; }
  const uint8_t* atlas_rgba() const { return atlas_; }

  uint32_t terrain_flags(int x, int y, int layer) const;

  // Port of Game_Map#playerPassable? (Data/Scripts/004_Game classes/004_Game_Map.rb).
  // d = 0 asks only whether the tile is fully blocked (used for jumps).
  bool player_passable(int x, int y, int d, const PassState& s) const;
  // Tiles-only part of Game_Character#passable? for the player: leave (x,y)
  // towards d and enter the next tile. Events and map connections are handled
  // by world::World.
  bool can_move(int x, int y, int d, const PassState& s) const;

  // Game_Map#bush? / #deepBush? for bush-depth drawing.
  bool bush(int x, int y, const PassState& s) const;
  bool deep_bush(int x, int y, const PassState& s) const;
  // Game_Map#counter?: talking across it reaches the event behind.
  bool counter(int x, int y) const;
  // Flags of the topmost tile's terrain tag, skipping None and
  // ignore_passability tags and bridges when not on one (Game_Map#terrain_tag).
  uint32_t terrain_at(int x, int y, const PassState& s) const;
  int terrain_tag_at(int x, int y, const PassState& s) const;  // the tag's number, 0 = none

 private:
  const uint8_t* layers_ = nullptr;
  const uint8_t* ttab_ = nullptr;
  const uint8_t* anim_ = nullptr;
  const uint8_t* anfr_ = nullptr;
  const uint8_t* atlas_ = nullptr;
  const uint8_t* conn_ = nullptr;
  int conn_count_ = 0;
  const uint8_t* dive_bits_ = nullptr;
  uint16_t dive_below_ = 0, dive_above_ = 0, dive_w_ = 0, dive_h_ = 0;
  uint16_t weather_ = 0, weather_chance_ = 0;
  uint16_t flags_ = 0;
  const TerrainTable* terrain_ = nullptr;
  int w_ = 0, h_ = 0, layers_count_ = 3;
  int map_id_ = 0, tileset_id_ = 0;
  uint16_t tile_count_ = 0, atlas_tiles_ = 0, atlas_w_ = 0, atlas_h_ = 0, anim_count_ = 0, anim_frames_ = 0;
  char name_[64] = {};
};

}  // namespace pif::world
