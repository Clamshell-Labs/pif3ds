#pragma once
#include <cstdint>

#include "core/symbol.h"

// What a map has behind it and over it: Game_Map's panorama and fogs, which
// events set (Change Map Settings). Offsets are in the game's own pixels, two
// to one of the 3DS's.
namespace pif::world {

struct Fog {
  uint32_t name = 0;  // symbol hash of "Fogs/<file>", 0 = none
  uint8_t blend = 0;  // 0 over, 1 added, 2 subtracted
  float opacity = 0;
  int sx = 0, sy = 0;     // speed
  float ox = 0, oy = 0;

  // Game_Map#update, 40 times a second in the game.
  void update() {
    ox -= static_cast<float>(sx) / 12;
    oy -= static_cast<float>(sy) / 12;
  }
};

struct Backdrop {
  uint32_t panorama = 0;  // symbol hash of "Panoramas/<file>"
  int16_t hue = 0;        // its colours turned by this many degrees
  Fog fog, fog2;
  uint16_t zoom = 200;    // of the fogs, in percent
  float to_opacity = 0;
  int opacity_frames = 0;
  float tone[3] = {}, to_tone[3] = {};
  int tone_frames = 0;

  void fade(int opacity, int frames) {
    to_opacity = static_cast<float>(opacity);
    opacity_frames = frames;
    if (frames <= 0) fog.opacity = to_opacity;
  }
  void start_tone(int r, int g, int b, int frames) {
    to_tone[0] = static_cast<float>(r), to_tone[1] = static_cast<float>(g), to_tone[2] = static_cast<float>(b);
    tone_frames = frames;
    if (frames <= 0)
      for (int i = 0; i < 3; ++i) tone[i] = to_tone[i];
  }
  // addWaterCausticsEffect: light moving over the sea floor.
  void caustics() {
    fog = Fog{symbol_hash("Fogs/caustic1"), 0, 8, 2, 2, 0, 0};
    fog2 = Fog{symbol_hash("Fogs/caustic1"), 0, 8, -3, 0, 0, 0};
    zoom = 200;
  }
  void update() {
    fog.update();
    fog2.update();
    if (tone_frames > 0) {
      for (int i = 0; i < 3; ++i) tone[i] += (to_tone[i] - tone[i]) / static_cast<float>(tone_frames);
      --tone_frames;
    }
    if (opacity_frames > 0) {
      fog.opacity += (to_opacity - fog.opacity) / static_cast<float>(opacity_frames);
      --opacity_frames;
    }
  }
};

}  // namespace pif::world
