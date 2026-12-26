#pragma once
#include <cstdint>

namespace pif::mon {

// The hat a Pokémon wears (Pokemon#hat and its place). Everything is in the
// 3DS's pixels, half of the game's: the hat's picture is 80x80 and the sprite
// under it 96x96.
struct Hat {
  static constexpr int kMinX = -32, kMaxX = 44, kMinY = -60, kMaxY = 60, kStep = 2;
  uint32_t id = 0;  // as WearData::Item::id, 0 = none
  int8_t x = 0, y = 0;
  bool flip_x = false, flip_y = false;

  bool operator==(const Hat& o) const {
    return id == o.id && x == o.x && y == o.y && flip_x == o.flip_x && flip_y == o.flip_y;
  }
};

}  // namespace pif::mon
