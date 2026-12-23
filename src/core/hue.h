#pragma once
#include <cstddef>
#include <cstdint>

namespace pif {

// Turns the colour of n RGBA8 pixels by this many degrees around the colour
// wheel (Bitmap#hue_change).
inline void turn_hue_rgba(uint8_t* px, size_t n, int degrees) {
  const float turn = static_cast<float>(((degrees % 360) + 360) % 360) / 60;
  for (size_t i = 0; i < n; ++i, px += 4) {
    const int r = px[0], g = px[1], b = px[2];
    const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (hi == lo) continue;
    const float d = static_cast<float>(hi - lo);
    float h = hi == r ? static_cast<float>(g - b) / d : hi == g ? 2 + static_cast<float>(b - r) / d : 4 + static_cast<float>(r - g) / d;
    h += turn;
    // Each channel is at most, at least or on its way between them.
    static const float kPeak[3] = {0, 2, 4};
    for (int c = 0; c < 3; ++c) {
      float away = h - kPeak[c];
      while (away > 3) away -= 6;
      while (away < -3) away += 6;
      if (away < 0) away = -away;
      const float part = away <= 1 ? 1 : away >= 2 ? 0 : 2 - away;
      px[c] = static_cast<uint8_t>(static_cast<float>(lo) + d * part + 0.5f);
    }
  }
}

}  // namespace pif
