#pragma once
#include <citro2d.h>

#include <cstdint>

#include "core/arena.h"
#include "world/map.h"

namespace pif::gfx {

// Draws a MapData with citro2d. The atlas is uploaded once at load (swizzled
// into a linear-memory texture); per frame we only emit one quad per visible,
// non-empty tile. Subtexture rects live in the caller's arena.
class TilemapRenderer {
 public:
  static constexpr int kTile = 16;

  // load() = begin() + upload everything. begin() allocates the texture and
  // tables; upload(max_rows) swizzles up to max_rows more atlas rows and
  // returns true once the texture is complete (draws are skipped until then).
  bool load(const world::MapData& map, Arena& arena);
  bool begin(const world::MapData& map, Arena& arena);
  bool upload(int max_rows);
  bool ready() const { return loaded_ && uploaded_rows_ >= tex_h_; }
  int pending_rows() const { return loaded_ ? tex_h_ - uploaded_rows_ : 0; }
  void unload();

  // The map's (0,0) is drawn at screen pixel (sx, sy). The view is
  // view_w x view_h. Tiles are emitted layer by layer, like RMXP.
  //
  // Priority-0 tiles (z = 0, under every character):
  void draw_ground(int sx, int sy, int view_w, int view_h, uint32_t time_ms) const;
  // Tiles of one row with one priority (1..5), sorted against characters by
  // the caller (TilemapRenderer#refresh_tile_z in Essentials).
  void draw_row(int row, int priority, int sx, int sy, int view_w, uint32_t time_ms) const;
  // One tile (local index) at screen (x, y): events with tile graphics.
  void draw_tile(uint16_t local, int x, int y, uint32_t time_ms) const;
  // Bit p set if row has a drawable tile of priority p.
  uint8_t row_priorities(int row) const { return row_prio_ ? row_prio_[row] : 0; }

  // Minimap: one texel per map tile, coloured by passability/terrain.
  // Draws the w×h tiles from (ox, oy).
  void draw_minimap(float x, float y, float scale, int ox, int oy, int w, int h) const;
  int minimap_scale_for(int max_w, int max_h) const;

  bool loaded() const { return loaded_; }
  // Minimap: built on demand (only the current map shows one).
  void ensure_minimap() const;

 private:
  void build_minimap() const;

  const world::MapData* map_ = nullptr;
  mutable C3D_Tex atlas_{};  // citro2d takes non-const texture pointers
  mutable C3D_Tex minimap_{};
  void draw_cells(int tx0, int tx1, int ty0, int ty1, int sx, int sy, int prio, uint32_t time_ms) const;

  Tex3DS_SubTexture* subtex_ = nullptr;  // one per atlas tile
  uint8_t* row_prio_ = nullptr;          // one per map row
  mutable Tex3DS_SubTexture minimap_sub_{};
  bool loaded_ = false;
  mutable bool minimap_ok_ = false;
  int tex_h_ = 0, uploaded_rows_ = 0;
};

}  // namespace pif::gfx
