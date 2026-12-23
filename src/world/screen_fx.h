#pragma once
#include <cstdint>

namespace pif::world {

// What events do to the view: the camera away from the player (Scroll Map),
// Screen Shake and Screen Flash (Game_Map#start_scroll, Game_Screen).
struct ScreenFx {
  // The corner of the PC's view of the map, in twelfths of our pixels, once an
  // event has moved it. It stays there until the player moves.
  static constexpr int kUnit = 12;
  bool away = false;
  int x = 0, y = 0;
  int scroll_left = 0;  // twelfths of a pixel
  uint8_t scroll_dir = 0, scroll_speed = 0;

  int shake_power = 0, shake_speed = 0, shake_frames = 0, shake_way = 1;
  float shake = 0;  // the PC's pixels
  int flash_frames = 0;
  uint8_t flash_rgb[3] = {};
  float flash = 0;  // 0-255

  void start_shake(int power, int speed, int frames) { shake_power = power, shake_speed = speed, shake_frames = frames; }
  void start_flash(int r, int g, int b, int a, int frames);
  // One of our frames of Game_Screen#update.
  void update();
};

}  // namespace pif::world
