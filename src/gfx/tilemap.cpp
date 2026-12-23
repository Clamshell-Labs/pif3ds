#include "gfx/tilemap.h"

#include <initializer_list>

#include "core/swizzle.h"

namespace pif::gfx {

namespace {
uint32_t next_pow2(uint32_t v) {
  uint32_t p = 8;
  while (p < v) p <<= 1;
  return p;
}
}  // namespace

bool TilemapRenderer::load(const world::MapData& map, Arena& arena) {
  return begin(map, arena) && upload(1 << 30);
}

bool TilemapRenderer::upload(int max_rows) {
  if (!loaded_) return false;
  if (uploaded_rows_ >= tex_h_) return true;
  const int end = uploaded_rows_ + max_rows < tex_h_ ? uploaded_rows_ + max_rows : tex_h_;
  swizzle_rgba8_rows(static_cast<uint32_t*>(atlas_.data), atlas_.width, map_->atlas_rgba(), map_->atlas_w(),
                     map_->atlas_h(), static_cast<uint32_t>(uploaded_rows_), static_cast<uint32_t>(end));
  uploaded_rows_ = end;
  if (uploaded_rows_ < tex_h_) return false;
  C3D_TexFlush(&atlas_);
  return true;
}

bool TilemapRenderer::begin(const world::MapData& map, Arena& arena) {
  unload();
  map_ = &map;
  const uint32_t w = texture_dim(map.atlas_w());
  const uint32_t h = texture_dim(map.atlas_h());
  if (!C3D_TexInit(&atlas_, static_cast<u16>(w), static_cast<u16>(h), GPU_RGBA8)) return false;
  tex_h_ = static_cast<int>(h);
  uploaded_rows_ = 0;
  C3D_TexSetFilter(&atlas_, GPU_NEAREST, GPU_NEAREST);
  C3D_TexSetWrap(&atlas_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

  subtex_ = arena.alloc_array<Tex3DS_SubTexture>(map.atlas_tiles());
  if (!subtex_) {
    C3D_TexDelete(&atlas_);
    return false;
  }
  const int per_row = static_cast<int>(w) / kTile;
  for (int i = 0; i < map.atlas_tiles(); ++i) {
    const float x0 = static_cast<float>((i % per_row) * kTile);
    const float y0 = static_cast<float>((i / per_row) * kTile);
    Tex3DS_SubTexture& s = subtex_[i];
    s.width = kTile;
    s.height = kTile;
    s.left = x0 / w;
    s.right = (x0 + kTile) / w;
    s.top = 1.0f - y0 / h;
    s.bottom = 1.0f - (y0 + kTile) / h;
  }
  row_prio_ = arena.alloc_array<uint8_t>(static_cast<size_t>(map.height()));
  if (!row_prio_) {
    C3D_TexDelete(&atlas_);
    return false;
  }
  for (int y = 0; y < map.height(); ++y) {
    uint8_t mask = 0;
    for (int layer = 0; layer < 3; ++layer)
      for (int x = 0; x < map.width(); ++x) {
        const world::TileInfo t = map.tile(map.cell(x, y, layer));
        if (t.priority > 0 && t.priority < 8 && !(t.flags & world::kTileEmpty)) mask |= static_cast<uint8_t>(1u << t.priority);
      }
    row_prio_[y] = mask;
  }
  minimap_ok_ = false;
  loaded_ = true;
  return true;
}

void TilemapRenderer::unload() {
  if (!loaded_) return;
  C3D_TexDelete(&atlas_);
  if (minimap_ok_) C3D_TexDelete(&minimap_);
  minimap_ok_ = false;
  loaded_ = false;
  map_ = nullptr;
  subtex_ = nullptr;
  row_prio_ = nullptr;
}

void TilemapRenderer::draw_cells(int tx0, int tx1, int ty0, int ty1, int sx, int sy, int prio,
                                  uint32_t time_ms) const {
  const world::MapData& m = *map_;
  if (tx0 < 0) tx0 = 0;
  if (ty0 < 0) ty0 = 0;
  if (tx1 > m.width()) tx1 = m.width();
  if (ty1 > m.height()) ty1 = m.height();
  C2D_Image img{&atlas_, nullptr};
  for (int layer = 0; layer < 3; ++layer) {
    for (int ty = ty0; ty < ty1; ++ty) {
      for (int tx = tx0; tx < tx1; ++tx) {
        const world::TileInfo t = m.tile(m.cell(tx, ty, layer));
        if (t.priority != prio) continue;
        const uint16_t a = m.atlas_for(t, time_ms);
        if (a == world::kNoRef) continue;
        img.subtex = &subtex_[a];
        C2D_DrawImageAt(img, static_cast<float>(sx + tx * kTile), static_cast<float>(sy + ty * kTile), 0.5f);
      }
    }
  }
}

namespace {
int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
}  // namespace

void TilemapRenderer::draw_ground(int sx, int sy, int view_w, int view_h, uint32_t time_ms) const {
  if (!ready()) return;
  draw_cells(floor_div(-sx, kTile), floor_div(view_w - sx + kTile - 1, kTile), floor_div(-sy, kTile),
             floor_div(view_h - sy + kTile - 1, kTile), sx, sy, 0, time_ms);
}

void TilemapRenderer::draw_row(int row, int priority, int sx, int sy, int view_w, uint32_t time_ms) const {
  if (!ready() || row < 0 || row >= map_->height()) return;
  draw_cells(floor_div(-sx, kTile), floor_div(view_w - sx + kTile - 1, kTile), row, row + 1, sx, sy, priority,
             time_ms);
}

void TilemapRenderer::draw_tile(uint16_t local, int x, int y, uint32_t time_ms) const {
  if (!ready() || local >= map_->tile_count()) return;
  const uint16_t a = map_->atlas_for(map_->tile(local), time_ms);
  if (a == world::kNoRef) return;
  C2D_Image img{&atlas_, &subtex_[a]};
  C2D_DrawImageAt(img, static_cast<float>(x), static_cast<float>(y), 0.5f);
}

void TilemapRenderer::ensure_minimap() const {
  if (loaded_ && !minimap_ok_) build_minimap();
}

void TilemapRenderer::build_minimap() const {
  const world::MapData& m = *map_;
  const uint32_t w = next_pow2(static_cast<uint32_t>(m.width()));
  const uint32_t h = next_pow2(static_cast<uint32_t>(m.height()));
  if (!C3D_TexInit(&minimap_, static_cast<u16>(w), static_cast<u16>(h), GPU_RGBA8)) return;
  minimap_ok_ = true;
  auto* px = static_cast<uint32_t*>(minimap_.data);
  for (uint32_t i = 0; i < w * h; ++i) px[i] = 0;
  const world::PassState s;
  for (int y = 0; y < m.height(); ++y) {
    for (int x = 0; x < m.width(); ++x) {
      uint32_t terr = 0;
      for (int l = 0; l < 3; ++l) terr |= m.terrain_flags(x, y, l);
      bool open = false;
      for (int d : {world::kDown, world::kLeft, world::kRight, world::kUp}) open |= m.player_passable(x, y, d, s);
      uint32_t c = open ? 0xD8D0B8FFu : 0x404850FFu;
      if (terr & world::kCanSurf) c = 0x3870D0FFu;
      else if (terr & world::kLandWildEncounters) c = open ? 0x58B048FFu : 0x2F6028FFu;
      px[morton_offset(static_cast<uint32_t>(x), static_cast<uint32_t>(y), w)] = c;
    }
  }
  C3D_TexFlush(&minimap_);
  C3D_TexSetFilter(&minimap_, GPU_NEAREST, GPU_NEAREST);
  minimap_sub_.width = static_cast<u16>(m.width());
  minimap_sub_.height = static_cast<u16>(m.height());
  minimap_sub_.left = 0.0f;
  minimap_sub_.top = 1.0f;
  minimap_sub_.right = static_cast<float>(m.width()) / w;
  minimap_sub_.bottom = 1.0f - static_cast<float>(m.height()) / h;
}

int TilemapRenderer::minimap_scale_for(int max_w, int max_h) const {
  if (!map_) return 1;
  int s = max_w / map_->width();
  const int sy = max_h / map_->height();
  if (sy < s) s = sy;
  return s < 1 ? 1 : s;
}

void TilemapRenderer::draw_minimap(float x, float y, float scale, int ox, int oy, int w, int h) const {
  if (!loaded_ || !minimap_ok_) return;
  Tex3DS_SubTexture sub = minimap_sub_;
  const float tw = minimap_.width, th = minimap_.height;
  sub.width = static_cast<u16>(w);
  sub.height = static_cast<u16>(h);
  sub.left = ox / tw;
  sub.right = (ox + w) / tw;
  sub.top = 1.0f - oy / th;
  sub.bottom = 1.0f - (oy + h) / th;
  C2D_Image img{&minimap_, &sub};
  C2D_DrawImageAt(img, x, y, 0.5f, nullptr, scale, scale);
}

}  // namespace pif::gfx
