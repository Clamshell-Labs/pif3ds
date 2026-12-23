#include "world/screen_fx.h"

#include <algorithm>

#include "world/world.h"

namespace pif::world {

void ScreenFx::start_flash(int r, int g, int b, int a, int frames) {
  flash_rgb[0] = static_cast<uint8_t>(r);
  flash_rgb[1] = static_cast<uint8_t>(g);
  flash_rgb[2] = static_cast<uint8_t>(b);
  flash = static_cast<float>(a);
  flash_frames = frames;
  if (frames <= 0) flash = 0;
}

void ScreenFx::update() {
  if (flash_frames > 0) {
    flash = flash * static_cast<float>(flash_frames - 1) / static_cast<float>(flash_frames);
    --flash_frames;
  }
  if (shake_frames > 0 || shake != 0) {
    const float delta = static_cast<float>(shake_power * shake_speed * shake_way) / 10 * 40 / 60;
    if (shake_frames <= 1 && shake * (shake + delta) <= 0) shake = 0;
    else shake += delta;
    if (shake > static_cast<float>(shake_power * 2)) shake_way = -1;
    if (shake < static_cast<float>(-shake_power * 2)) shake_way = 1;
    if (shake_frames > 0) --shake_frames;
  }
}

bool World::start_scroll(int dir, int tiles, int speed) {
  if (fx_.scroll_left > 0) return false;
  if (!fx_.away) {
    camera(kPcViewW, kPcViewH, &fx_.x, &fx_.y);
    fx_.x *= ScreenFx::kUnit;
    fx_.y *= ScreenFx::kUnit;
    fx_.away = true;
  }
  fx_.scroll_dir = static_cast<uint8_t>(dir);
  fx_.scroll_left = tiles * kTilePx * ScreenFx::kUnit;
  fx_.scroll_speed = static_cast<uint8_t>(std::clamp(speed, 1, 6));
  return true;
}

void World::update_view() {
  fx_.update();
  if (fx_.scroll_left > 0) {
    const int step = fx_.scroll_left < 1 << fx_.scroll_speed ? fx_.scroll_left : 1 << fx_.scroll_speed;
    fx_.x += step * dir_dx(fx_.scroll_dir);
    fx_.y += step * dir_dy(fx_.scroll_dir);
    fx_.scroll_left -= step;
    if (const MapSlot* c = current(); c && c->map.snap_edges()) {
      const int max_x = c->map.width() * kTilePx - kPcViewW, max_y = c->map.height() * kTilePx - kPcViewH;
      fx_.x = std::clamp<int>(fx_.x, 0, (max_x < 0 ? 0 : max_x) * ScreenFx::kUnit);
      fx_.y = std::clamp<int>(fx_.y, 0, (max_y < 0 ? 0 : max_y) * ScreenFx::kUnit);
    }
  } else if (fx_.away && (player_.moved_last || player_.moved_this)) {
    fx_.away = false;  // Game_Player#update_screen_position
  }
}

}  // namespace pif::world
