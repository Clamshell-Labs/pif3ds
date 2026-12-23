#include "app/backdrop_layer.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/picture_layer.h"
#include "core/image_decode.h"
#include "core/swizzle.h"

namespace pif::app {

namespace {
constexpr int kW = 400, kH = 240;                              // the top screen
constexpr int kLeft = (kW - 256) / 2, kTop = (kH - 192) / 2;  // where the PC's view of the map begins on it
constexpr int kLeast = 128;  // smaller pictures are repeated in their texture

int floor_to_int(float v) { return static_cast<int>(std::floor(v)); }
}  // namespace

BackdropLayer::~BackdropLayer() {
  for (Entry& e : cache_)
    if (e.ok) C3D_TexDelete(&e.tex);
}

bool BackdropLayer::load(Entry& e, uint32_t name, int hue, bool halve) {
  uint32_t size = 0;
  const uint8_t* file = find_picture(rec_, name, &size);
  Picture pic;
  if (!file || !decode_picture(file, size, halve, &pic) || pic.w <= 0 || pic.h <= 0 || pic.w > 512 || pic.h > 512) return false;
  if (hue % 360) turn_hue(&pic, hue);
  const int nx = (kLeast + pic.w - 1) / pic.w, ny = (kLeast + pic.h - 1) / pic.h;
  e.w = pic.w * std::max(nx, 1);
  e.h = pic.h * std::max(ny, 1);
  const uint32_t tw = texture_dim(static_cast<uint32_t>(e.w)), th = texture_dim(static_cast<uint32_t>(e.h));
  if (!C3D_TexInit(&e.tex, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) return false;
  C3D_TexSetFilter(&e.tex, GPU_NEAREST, GPU_NEAREST);
  auto* out = static_cast<uint32_t*>(e.tex.data);
  for (int y = 0; y < e.h; ++y)
    for (int x = 0; x < e.w; ++x) {
      const uint8_t* s = pic.rgba.get() + ((y % pic.h) * pic.w + x % pic.w) * 4;
      out[morton_offset(static_cast<uint32_t>(x), static_cast<uint32_t>(y), tw)] =
          static_cast<uint32_t>(s[0]) << 24 | s[1] << 16 | s[2] << 8 | s[3];
    }
  C3D_TexFlush(&e.tex);
  e.sub = {static_cast<u16>(e.w), static_cast<u16>(e.h), 0.0f, 1.0f, static_cast<float>(e.w) / static_cast<float>(tw),
           1.0f - static_cast<float>(e.h) / static_cast<float>(th)};
  return true;
}

const BackdropLayer::Entry* BackdropLayer::get(uint32_t name, int hue, bool halve) {
  if (!name) return nullptr;
  Entry* oldest = &cache_[0];
  for (Entry& e : cache_) {
    if (e.name == name && e.hue == hue) {
      e.used = clock_;
      return e.ok ? &e : nullptr;
    }
    if (e.used < oldest->used) oldest = &e;
  }
  if (oldest->ok) {
    if (oldest->used + 2 > clock_) return nullptr;  // the GPU may still draw it
    C3D_TexDelete(&oldest->tex);
  }
  *oldest = Entry{};
  oldest->ok = load(*oldest, name, hue, halve);
  oldest->name = name;
  oldest->hue = hue;
  oldest->used = clock_;
  return oldest->ok ? oldest : nullptr;
}

// Repeats a picture over the screen; one of its corners is at (x, y).
void BackdropLayer::tile(const Entry& e, float x, float y, float scale, float alpha, float dark) {
  const float w = static_cast<float>(e.w) * scale, h = static_cast<float>(e.h) * scale;
  if (w < 16 || h < 16) return;
  const float x0 = x - std::ceil(x / w) * w, y0 = y - std::ceil(y / h) * h;
  C2D_ImageTint tint;
  C2D_PlainImageTint(&tint, C2D_Color32f(0, 0, 0, alpha), dark);
  C2D_DrawParams d;
  d.center = {0, 0};
  d.depth = 0.5f;
  d.angle = 0;
  for (float ty = y0; ty < kH; ty += h)
    for (float tx = x0; tx < kW; tx += w) {
      d.pos = {tx, ty, w, h};
      C2D_DrawImage(C2D_Image{const_cast<C3D_Tex*>(&e.tex), &e.sub}, &d, &tint);
    }
}

void BackdropLayer::draw_behind(const world::Backdrop& b, int cam_x, int cam_y) {
  const Entry* e = get(b.panorama, b.hue, true);
  if (!e) return;
  // It moves half as fast as the map.
  tile(*e, static_cast<float>(kLeft - floor_to_int(static_cast<float>(cam_x + kLeft) / 2)),
       static_cast<float>(kTop - floor_to_int(static_cast<float>(cam_y + kTop) / 2)), 1, 1, 0);
}

void BackdropLayer::draw_fog(const world::Fog& f, const world::Backdrop& b, int cam_x, int cam_y) {
  if (f.opacity < 1) return;
  const Entry* e = get(f.name, 0, false);
  if (!e) return;
  // The one tone a fog gets is an even darkening.
  const float dark = std::clamp(-(b.tone[0] + b.tone[1] + b.tone[2]) / 3 / 255, 0.0f, 1.0f);
  if (f.blend) {
    C2D_Flush();
    C3D_AlphaBlend(f.blend == 1 ? GPU_BLEND_ADD : GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE,
                   GPU_ZERO, GPU_ONE);
  }
  tile(*e, static_cast<float>(-cam_x - floor_to_int(f.ox / 2)), static_cast<float>(-cam_y - floor_to_int(f.oy / 2)),
       static_cast<float>(b.zoom) / 200, std::min(f.opacity, 255.0f) / 255, dark);
  if (f.blend) {
    C2D_Flush();
    // As C2D_Prepare sets it.
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
  }
}

void BackdropLayer::draw_over(const world::Backdrop& b, int cam_x, int cam_y) {
  draw_fog(b.fog, b, cam_x, cam_y);
  draw_fog(b.fog2, b, cam_x, cam_y);
}

}  // namespace pif::app
