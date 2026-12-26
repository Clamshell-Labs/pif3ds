#include "app/battler_cache.h"

#include "core/swizzle.h"
#include "mon/breeding.h"
#include "mon/shiny.h"

namespace pif::app {

bool BattlerCache::init(mon::SpritePack* pack, const mon::MonData* data) {
  pack_ = pack;
  data_ = data;
  for (C3D_Tex& t : tex_) {
    if (!C3D_TexInit(&t, kTexPx, kTexPx, GPU_RGBA8)) return false;
    C3D_TexSetFilter(&t, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&t, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
  }
  sub_.width = mon::kSpritePx;
  sub_.height = mon::kSpritePx;
  sub_.left = 0.0f;
  sub_.right = static_cast<float>(mon::kSpritePx) / kTexPx;
  sub_.top = 1.0f;
  sub_.bottom = 1.0f - static_cast<float>(mon::kSpritePx) / kTexPx;
  ready_ = true;
  return true;
}

void BattlerCache::shutdown() {
  if (!ready_) return;
  for (C3D_Tex& t : tex_) C3D_TexDelete(&t);
  ready_ = false;
}

bool BattlerCache::load(uint16_t body, uint16_t head, uint8_t pick) {
  if (body < mon::kEggArt || body > mon::kTripleEggArt) return pack_->load(body, head, &scratch_, pick);
  uint32_t size = 0;
  const uint8_t* art = data_ ? data_->egg_art(body - mon::kEggArt, &size) : nullptr;
  return art && pack_->decode(art, size, &scratch_);
}

int BattlerCache::battler(uint16_t body, uint16_t head, uint8_t pick, uint8_t shiny) {
  return battler_in_hat(body, head, pick, shiny, mon::Hat{});
}

int BattlerCache::battler_in_hat(uint16_t body, uint16_t head, uint8_t pick, uint8_t shiny, const mon::Hat& hat) {
  if (!ready_ || !pack_ || !pack_->is_open()) return -1;
  const uint32_t key = (static_cast<uint32_t>(head) << 16) | body;
  ++clock_;
  int victim = 0;
  for (int i = 0; i < kSlots; ++i) {
    if (slots_[i].key == key && slots_[i].pick == pick && slots_[i].shiny == shiny && slots_[i].hat == hat) {
      slots_[i].used = clock_;
      return i;
    }
    if (slots_[i].used < slots_[victim].used) victim = i;
  }
  if (!load(body, head, pick)) return -1;
  if (shiny && data_) mon::turn_hue(&scratch_, mon::shiny_hue(body, head, shiny, data_->nb_pokemon()));
  // Indexed pixels straight into the tiled texture (0xRRGGBBAA texels).
  auto* dst = static_cast<uint32_t*>(tex_[victim].data);
  for (int y = 0; y < kTexPx; ++y)
    for (int x = 0; x < kTexPx; ++x) {
      const bool in = x < mon::kSpritePx && y < mon::kSpritePx;
      dst[morton_offset(x, y, kTexPx)] = in ? scratch_.palette[scratch_.pixels[y * mon::kSpritePx + x]] : 0;
    }
  // add_hat_to_bitmap: over the sprite, cut off at its edges.
  const Picture* pic = hat.id && hats_ ? hats_->hat(hat.id) : nullptr;
  for (int y = 0; pic && y < pic->h; ++y)
    for (int x = 0; x < pic->w; ++x) {
      const int dx = hat.x + x, dy = hat.y + y;
      const uint8_t* c = pic->rgba.get() + ((hat.flip_y ? pic->h - 1 - y : y) * pic->w + (hat.flip_x ? pic->w - 1 - x : x)) * 4;
      if (c[3] < 128 || dx < 0 || dy < 0 || dx >= mon::kSpritePx || dy >= mon::kSpritePx) continue;
      dst[morton_offset(dx, dy, kTexPx)] = static_cast<uint32_t>(c[0]) << 24 | c[1] << 16 | c[2] << 8 | 255;
    }
  C3D_TexFlush(&tex_[victim]);
  int x0 = mon::kSpritePx, y0 = mon::kSpritePx, x1 = -1, y1 = -1;
  for (int y = 0; y < mon::kSpritePx; ++y)
    for (int x = 0; x < mon::kSpritePx; ++x)
      if (scratch_.pixels[y * mon::kSpritePx + x]) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
      }
  slots_[victim].box = x1 < 0 ? ui::Rect{0, 0, 96, 96}
                              : ui::Rect{static_cast<int16_t>(x0), static_cast<int16_t>(y0),
                                         static_cast<int16_t>(x1 - x0 + 1), static_cast<int16_t>(y1 - y0 + 1)};
  slots_[victim].key = key;
  slots_[victim].pick = pick;
  slots_[victim].shiny = shiny;
  slots_[victim].hat = hat;
  slots_[victim].used = clock_;
  return victim;
}

bool BattlerCache::loaded(uint16_t body, uint16_t head, uint8_t pick, uint8_t shiny) {
  const uint32_t key = (static_cast<uint32_t>(head) << 16) | body;
  for (const Slot& s : slots_)
    if (s.key == key && s.pick == pick && s.shiny == shiny && !s.hat.id) return true;
  return false;
}

ui::Rect BattlerCache::bounds(int handle) {
  return handle >= 0 && handle < kSlots ? slots_[handle].box : ui::Rect{0, 0, 96, 96};
}

const char* BattlerCache::author(uint16_t body, uint16_t head, uint8_t pick) {
  return pack_ && pack_->is_open() ? pack_->author(body, head, pick) : nullptr;
}

int BattlerCache::alternates(uint16_t body, uint16_t head, uint8_t* picks, int max) {
  return pack_ && pack_->is_open() ? pack_->alternates(body, head, picks, max) : 0;
}

C2D_Image BattlerCache::image(int handle) {
  return C2D_Image{&tex_[handle < 0 || handle >= kSlots ? 0 : handle], &sub_};
}

}  // namespace pif::app
