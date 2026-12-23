#pragma once
#include <cstdint>

#include "core/pack.h"

// The small animations on the map: "!" over someone's head, rustling grass,
// splashes (RPG::Animation, data.pak ANIM).
namespace pif::world {

enum : int {  // Settings::*_ANIMATION_ID
  kAnimGrass = 1, kAnimDust = 2, kAnimExclaim = 3, kAnimCutTree = 19, kAnimRockSmash = 20, kAnimPuddle = 31,
};

struct AnimCell {
  uint8_t pattern = 0, opacity = 255, blend = 0;
  bool mirror = false;
  int x = 0, y = 0, zoom = 100, angle = 0;  // the game's pixels, percent, degrees
};

struct MapAnimInfo {
  uint32_t sheet = 0;  // symbol hash of "Animations/<file>"
  int hue = 0;
  uint8_t position = 0;  // over someone's: 0 top, 1 middle, 2 bottom
  uint8_t fps = 20, frames = 0, sounds = 0;

  int cell_count(int frame) const;
  AnimCell cell(int frame, int i) const;
  // The i-th sound: when, and AIDX key.
  uint32_t sound(int i, int* frame, int* volume, int* pitch) const;

  const uint8_t* sounds_at = nullptr;
  const uint8_t* starts = nullptr;
  const uint8_t* cells = nullptr;
};

class AnimData {
 public:
  void load(const PackRecord& rec) { rec_ = rec; }
  bool get(int id, MapAnimInfo* out) const;  // false: not in the pack

 private:
  PackRecord rec_;
};

// One playing.
struct MapAnim {
  int16_t id = 0;      // 0 = free
  uint8_t height = 3;  // 0 on the ground, 1 over a character's feet, 2 over them, 3 over everything
  bool on_tile = false;
  int8_t slot = 0;
  int16_t ev = -1;       // over this event, or the player (-1)
  int16_t x = 0, y = 0;  // on_tile, in the slot's map
  uint32_t generation = 0;
  int16_t t = 0, frame = -1;
};

}  // namespace pif::world
