#include "app/weather_layer.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "core/swizzle.h"

namespace pif::app {

WeatherLayer::~WeatherLayer() {
  while (loaded_ > 0) C3D_TexDelete(&tex_[--loaded_]);
}

void WeatherLayer::init(const PackRecord& wthr) {
  rec_ = wthr;
  if (!rec_ || rec_.size < 4 + 8u * kCount || (rec_.data[0] | rec_.data[1] << 8) != kCount) {
    rec_ = PackRecord{};
    return;
  }
  for (int i = 0; i < kCount; ++i) {
    const uint8_t* e = rec_.data + 4 + 8 * i;
    w_[i] = static_cast<uint16_t>(e[4] | e[5] << 8);
    h_[i] = static_cast<uint16_t>(e[6] | e[7] << 8);
  }
}

bool WeatherLayer::load() {
  if (tried_) return loaded_ == kCount;
  tried_ = true;
  if (!rec_) return false;
  for (int i = 0; i < kCount; ++i) {
    const uint8_t *rec = rec_.data, *e = rec + 4 + 8 * i;
    const uint32_t at = e[0] | e[1] << 8 | e[2] << 16 | static_cast<uint32_t>(e[3]) << 24;
    const uint32_t w = w_[i], h = h_[i];
    if (at + 4 > rec_.size || w == 0 || h == 0 || w > 256 || h > 256) return false;
    const uint32_t colours = rec[at] | rec[at + 1] << 8;
    if (at + 4 + colours * 4 + w * h > rec_.size) return false;
    const uint8_t *palette = rec + at + 4, *index = palette + colours * 4;
    uint32_t tw = 8, th = 8;
    while (tw < w) tw <<= 1;
    while (th < h) th <<= 1;
    auto* rgba = static_cast<uint8_t*>(std::malloc(w * h * 4));
    if (!rgba) return false;
    for (uint32_t k = 0; k < w * h; ++k) std::memcpy(rgba + k * 4, palette + (index[k] < colours ? index[k] : 0) * 4, 4);
    C3D_Tex& t = tex_[i];
    if (!C3D_TexInit(&t, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) {
      std::free(rgba);
      return false;
    }
    ++loaded_;
    C3D_TexSetFilter(&t, GPU_NEAREST, GPU_NEAREST);
    std::memset(t.data, 0, t.size);
    swizzle_rgba8(static_cast<uint32_t*>(t.data), tw, th, rgba, w, h);
    C3D_TexFlush(&t);
    std::free(rgba);
    sub_[i] = {static_cast<u16>(w), static_cast<u16>(h), 0.0f, 1.0f, static_cast<float>(w) / static_cast<float>(tw),
               1.0f - static_cast<float>(h) / static_cast<float>(th)};
  }
  return true;
}

void WeatherLayer::update(world::Weather type, int power, int cam_x, int cam_y) {
  if (type != world::Weather::None) load();
  fx_.update(type, power, cam_x, cam_y, w_, h_);
}

void WeatherLayer::draw(int cam_x, int cam_y) {
  using Fx = world::WeatherFx;
  if (loaded_ != kCount) return;
  auto put = [&](int art, float x, float y, uint8_t opacity) {
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, static_cast<float>(opacity) / 255);
    C2D_DrawImageAt(C2D_Image{&tex_[art], &sub_[art]}, std::floor(x), std::floor(y), 0.5f, &tint, 1.0f, 1.0f);
  };
  for (int i = 0; i < Fx::kMaxParticles; ++i) {
    const Fx::Particle& p = fx_.particle(i);
    const int art = static_cast<int>(p.art);
    const float x = p.x - static_cast<float>(cam_x), y = p.y - static_cast<float>(cam_y);
    if (!p.on || p.opacity == 0 || x >= Fx::kW || y >= Fx::kH || x <= -w_[art] || y <= -h_[art]) continue;
    put(art, x, y, p.opacity);
  }
  float tx, ty;
  uint8_t opacity;
  if (!fx_.tile(&tx, &ty, &opacity) || opacity == 0) return;
  constexpr int kTile = static_cast<int>(world::WeatherArt::SandTile);
  const float w = w_[kTile], h = h_[kTile];
  float x0 = std::fmod(tx - static_cast<float>(cam_x), w), y0 = std::fmod(ty - static_cast<float>(cam_y), h);
  if (x0 > 0) x0 -= w;
  if (y0 > 0) y0 -= h;
  for (float y = y0; y < Fx::kH; y += h)
    for (float x = x0; x < Fx::kW; x += w) put(kTile, x, y, opacity);
}

}  // namespace pif::app
