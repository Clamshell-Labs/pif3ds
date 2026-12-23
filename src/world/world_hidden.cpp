// The map where wild Pokémon may have their hidden abilities (HiddenAbilityMaps.rb).
#include <cstdio>
#include <iterator>

#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kVarHiddenMap = 226, kSteps = 1500;
constexpr int16_t kAlways[] = {178, 655, 570, 356};
constexpr int16_t kMaps[] = {
    8, 109, 431, 446, 402, 403, 467, 468, 10, 23, 167, 16, 19, 78, 185, 86, 491, 90, 40, 342, 490, 102, 103, 104, 105,
    106, 1, 12, 413, 445, 484, 485, 486, 140, 350, 146, 149, 304, 356, 307, 409, 351, 495, 154, 349, 322, 323, 544,
    198, 144, 155, 444, 58, 59, 229, 52, 53, 54, 55, 98, 173, 174, 181, 187, 95, 159, 162, 437, 440, 438, 57, 171,
    528, 265, 288, 364, 329, 335, 254, 261, 262, 266, 230, 145, 147, 258, 284, 283, 267, 586, 285, 286, 287, 300, 311,
    47, 580, 529, 635, 638, 646, 560, 559, 526, 600, 564, 594, 566, 562, 619, 563, 603, 561, 597, 633, 640, 641, 621,
    312, 670, 692, 643, 523, 698, 602, 642, 623, 569, 588, 573, 362, 645, 651, 376, 762};
}  // namespace

bool World::hidden_ability_map() const {
  const int map = gs_->map_id;
  for (int m : kAlways)
    if (m == map) return true;
  return map == gs_->variable(kVarHiddenMap);
}

// Events.onMapUpdate: another map every 1,500 steps, the first at once.
void World::step_hidden_map() {
  if (gs_->variable(kVarHiddenMap) > 0 && ++gs_->hidden_map_steps < kSteps) return;
  gs_->hidden_map_steps = 0;
  // rand(length - 1), as in the game: the last one never comes up.
  gs_->set_variable(kVarHiddenMap, kMaps[gs_->mon_rng.below(static_cast<int>(std::size(kMaps)) - 1)]);
}

void World::dream_mirror() {
  static char text[160];
  const int map = gs_->variable(kVarHiddenMap);
  const char* name = gs_->been_to(map) && scripts_ ? scripts_->map_name(map) : "";
  std::snprintf(text, sizeof text, "You peeked into the Dream Mirror... You can see a faint glimpse of %s in the reflection.",
                *name ? name : "an unknown location");
  say(text);
}

}  // namespace pif::world
