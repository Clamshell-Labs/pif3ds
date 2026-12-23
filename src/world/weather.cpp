#include "world/weather.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace pif::world {

namespace {
struct Kind {
  float dx, dy;            // particles, pixels per second
  WeatherArt first;
  int count;               // pictures
  bool splash;             // the picture after them is a splash on the ground
  float tone_r, tone_g, tone_b;  // per unit of strength
  int fixed_r, fixed_g, fixed_b;
};
constexpr WeatherArt A(int i) { return static_cast<WeatherArt>(i); }
constexpr Kind kKinds[kWeatherCount] = {
    {0, 0, A(0), 0, false, 0, 0, 0, 0, 0, 0},
    {-600, 2400, WeatherArt::Rain1, 3, true, -0.75f, -0.75f, -0.75f, 0, 0, 0},
    {-2400, 2400, WeatherArt::Storm1, 3, true, -1.5f, -1.5f, -1.5f, 0, 0, 0},
    {-120, 120, WeatherArt::Hail1, 3, false, 0.5f, 0.5f, 0.5f, 0, 0, 0},
    {-480, 120, WeatherArt::Hail1, 3, false, 0.75f, 0.75f, 0.75f, 0, 0, 0},
    {-600, 320, WeatherArt::Sand1, 4, false, 0.5f, 0, -0.5f, 0, 0, 0},
    {-2400, 2400, WeatherArt::Storm1, 3, true, -1.5f, -1.5f, -1.5f, 0, 0, 0},
    {0, 0, A(0), 0, false, 0, 0, 0, 32, 32, 16},
    {0, 0, A(0), 0, false, 0, 0, 0, 0, 0, 0},
    {-500, 0, WeatherArt::Wind1, 5, false, 0, 0, 0, 0, 0, 0},
    {-500, 0, WeatherArt::Wind1, 5, false, 0, 0, 0, 0, 0, 0},
};
constexpr float kDt = 1.0f / 60;
constexpr float kTileDx = -400, kTileDy = 200;
constexpr int kTileSize = 128;
const Kind& kind(Weather w) { return kKinds[static_cast<int>(w) < kWeatherCount ? static_cast<int>(w) : 0]; }
bool windy(Weather w) { return w == Weather::Wind || w == Weather::StrongWinds; }
}  // namespace

int WeatherFx::rand(int n) {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return n > 0 ? static_cast<int>(rng_ % static_cast<uint32_t>(n)) : 0;
}

// reset_sprite_position: above or right of the screen, for as long as it needs
// to cross it; a splash anywhere, for a moment.
void WeatherFx::reset(int i, const uint16_t* art_w, const uint16_t* art_h) {
  Particle& p = particles_[i];
  const Kind& k = kind(type_);
  p.on = i < max_ && k.count > 0;
  p.life = 0;
  if (!p.on) return;
  const bool splash = k.splash && (i & 1);
  p.art = A(static_cast<int>(k.first) + (splash ? k.count : i % k.count));
  const int w = art_w[static_cast<int>(p.art)], h = art_h[static_cast<int>(p.art)];
  float x, y;
  p.opacity = 100;
  if (splash) {
    x = static_cast<float>(rand(kW + w * 2) - w);
    y = static_cast<float>(rand(kH + h * 2) - h);
    p.life = static_cast<float>(30 + rand(20)) * 0.01f;
    p.opacity = 0;
  } else if (std::fabs(k.dx) >= std::fabs(k.dy)) {
    const int slant = static_cast<int>(kW * std::fabs(k.dy / k.dx));
    x = static_cast<float>(kW + rand(kW));
    y = static_cast<float>(kH - rand(kH + h + slant));
    p.life = (x - kW / 2 + static_cast<float>(w + rand(kW * 8 / 5))) / std::fabs(k.dx);
  } else {
    const int slant = static_cast<int>(kH * std::fabs(k.dx / k.dy));
    x = static_cast<float>(rand(kW + w + slant) - w);
    y = static_cast<float>(-h - rand(kH));
    p.life = (-y + static_cast<float>(kH / 2 + rand(kH * 8 / 5))) / std::fabs(k.dy);
  }
  p.x = x + static_cast<float>(cam_x_);
  p.y = y + static_cast<float>(cam_y_);
}

void WeatherFx::update(Weather type, int power, int cam_x, int cam_y, const uint16_t* art_w, const uint16_t* art_h) {
  // Walking onto the next map moves the origin: the particles go along.
  if (const int dx = cam_x - cam_x_, dy = cam_y - cam_y_; std::abs(dx) > 48 || std::abs(dy) > 48)
    for (Particle& p : particles_) p.x += static_cast<float>(dx), p.y += static_cast<float>(dy);
  cam_x_ = cam_x;
  cam_y_ = cam_y;
  if (type != type_) {
    // The old particles go out; the new ones come in from the edges.
    for (Particle& p : particles_) p = Particle{};
    type_ = type;
    tile_x_ = tile_y_ = 0;
    until_flash_ = flash_ = 0;
  }
  // Game_Screen#weather: (power + 1) * MAX_SPRITES / 10. The 3DS screen shows
  // about twice as much of the map, so twice as many fall as evenly.
  constexpr int kMaxSprites = 60;
  const int strength = type == Weather::None ? 0 : std::clamp((power + 1) * kMaxSprites / 10, 0, kMaxSprites);
  max_ = strength * (kMaxParticles / kMaxSprites);
  if (type != Weather::None) {
    tone_type_ = type;
    tone_max_ = strength;
    strength_ = std::min(1.0f, strength_ + kDt);
  } else {
    strength_ = std::max(0.0f, strength_ - kDt * 2);
  }
  const Kind& k = kind(type_);
  for (int i = 0; i < kMaxParticles; ++i) {
    Particle& p = particles_[i];
    if (!p.on || (p.life -= kDt) <= 0) {
      reset(i, art_w, art_h);
      continue;
    }
    if (k.splash && (i & 1)) {
      p.opacity = p.life < 0.2f ? 255 : 0;
      continue;
    }
    const float dx = k.dx * kDt, dy = k.dy * kDt;
    p.x += dx;
    p.y += dy;
    if (type_ == Weather::Snow) {  // faster further down, and never quite straight
      static constexpr int kDrift[] = {2, 1, 0, -1}, kFall[] = {2, 1, 1, 0, 0, -1};
      p.x += dx * (p.y - static_cast<float>(cam_y_)) / (kH * 3) + static_cast<float>(kDrift[rand(4)]) * dx / 8;
      p.y += static_cast<float>(kFall[i % 6]) * dy / 10;
    }
    if (windy(type_)) {
      static constexpr int kFade[] = {-20, 0, -10, 10};
      p.opacity = static_cast<uint8_t>(std::clamp(p.opacity + kFade[rand(4)] + 5, 64, 160));
    }
    const int w = art_w[static_cast<int>(p.art)];
    if (p.x - static_cast<float>(cam_x_) < static_cast<float>(-w) || p.y - static_cast<float>(cam_y_) > kH)
      reset(i, art_w, art_h);
  }
  tile_x_ = std::fmod(tile_x_ + kTileDx * kDt, static_cast<float>(kTileSize));
  tile_y_ = std::fmod(tile_y_ + kTileDy * kDt, static_cast<float>(kTileSize));
  if (type_ == Weather::Storm) {
    if (until_flash_ <= 0) until_flash_ = (1 + rand(12)) * 30;  // half a second to six
    else if (--until_flash_ == 0) flash_ = flash_len_ = (2 + rand(3)) * 20;
  }
  if (flash_ > 0) --flash_;
}

bool WeatherFx::tile(float* x, float* y, uint8_t* opacity) const {
  if (type_ != Weather::Sandstorm) return false;
  *x = tile_x_;
  *y = tile_y_;
  *opacity = static_cast<uint8_t>(255 * strength_);
  return true;
}

void WeatherFx::tone(int* r, int* g, int* b) const {
  const Kind& k = kind(tone_type_);
  const float n = static_cast<float>(tone_max_);
  *r = static_cast<int>(strength_ * (k.tone_r * n + static_cast<float>(k.fixed_r)));
  *g = static_cast<int>(strength_ * (k.tone_g * n + static_cast<float>(k.fixed_g)));
  *b = static_cast<int>(strength_ * (k.tone_b * n + static_cast<float>(k.fixed_b)));
}

uint8_t WeatherFx::flash() const {
  return flash_ > 0 ? static_cast<uint8_t>(80 * flash_ / flash_len_) : 0;
}

}  // namespace pif::world
