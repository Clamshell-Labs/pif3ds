#include "mon/shiny.h"

#include <cstdlib>

#include "core/hue.h"

namespace pif::mon {

namespace {
constexpr int kHueOffset = 75, kMinimum = 40, kFullTurn = 360, kTooClose = 20;  // SHINY_HUE_OFFSET and calculateShinyHueOffset's

// SHINY_COLOR_OFFSETS: the species with an angle of their own.
constexpr int16_t kOwn[][2] = {
    {1, -30}, {2, -85}, {3, -50}, {4, 40}, {5, 60}, {6, 130}, {7, 25}, {8, 15}, {9, 50},
    {10, -50}, {11, -80}, {12, 95}, {129, 36}, {130, 150}, {332, 140}, {342, 50}, {388, 160}, {389, 136}};

int own(int species) {
  for (const auto& o : kOwn)
    if (o[0] == species) return o[1];
  return 0;
}
}  // namespace

int shiny_hue(uint16_t body, uint16_t head, uint8_t shiny, int nb) {
  if (!shiny) return 0;
  const bool of_body = shiny & kShinyBody, of_head = shiny & kShinyHead;
  const int number = static_cast<int>(head ? static_cast<uint32_t>(body) * static_cast<uint32_t>(nb) + head : base_id(body));
  if (!head) {
    if (const int o = own(number)) return o;
  } else {
    const int b = own(body), h = own(head);
    if (of_body && of_head && b && h) return b + h;
    if (of_head && h) return h;
    if (of_body && b) return b;
  }
  // calculateShinyHueOffsetDefaultMethod
  int offset = number;
  if (head && of_head && !of_body) offset = head;
  else if (head && of_body && !of_head) offset = std::abs(body - head) > kTooClose ? body : body + kMinimum;
  offset += kHueOffset;
  if (offset > nb) offset /= kFullTurn;
  if (offset < kMinimum || std::abs(kFullTurn - offset) < kMinimum) offset = kMinimum;
  return offset;
}

void turn_hue(IndexedSprite* s, int degrees) {
  if (degrees % 360 == 0) return;
  // The game's engine wraps the angle at 359, not 360 (Bitmap::hueChange).
  degrees = (degrees % 359 + 359) % 359;
  for (int c = 1; c <= s->colours; ++c) {
    const uint32_t v = s->palette[c];
    uint8_t px[4] = {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
    turn_hue_rgba(px, 1, degrees);
    s->palette[c] = static_cast<uint32_t>(px[0]) << 24 | static_cast<uint32_t>(px[1]) << 16 | static_cast<uint32_t>(px[2]) << 8 | px[3];
  }
}

}  // namespace pif::mon
