// The darkness that spreads over Kanto from the Pokémon Tower (DarkraiQuest.rb).
#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kSwitchDarkness = 701;  // and one for each stage after it
// KANTO_OUTDOOR_MAPS by the first stage that darkens them; the fourth darkens all.
constexpr int16_t kStage1[] = {
    106, 12, 409, 351, 495, 154, 159, 8, 9, 1, 387, 50, 108, 349, 350, 512, 400, 401, 402, 403, 467, 468, 469};
constexpr int16_t kStage2[] = {
    16, 413, 155, 438, 146, 437, 143, 19, 36, 95, 436, 167, 140, 398, 399};
constexpr int16_t kStage3[] = {
    440, 444, 712, 517, 57, 227, 56, 58, 480, 228, 472, 98, 827, 445, 484, 485, 486, 487};
constexpr int16_t kStage4[] = {
    78, 185, 86, 90, 655, 40, 490, 171, 145, 147, 42, 79, 303, 380, 102, 103, 105, 496, 104, 494, 491, 529, 777,
    781, 782, 783};

template <size_t N>
bool has(const int16_t (&maps)[N], int map) {
  for (int m : maps)
    if (m == map) return true;
  return false;
}
}  // namespace

// darknessEffectOnMap
bool World::kanto_dark(int map) const {
  const GameState& gs = *gs_;
  if (!gs.switch_on(kSwitchDarkness)) return false;
  const bool all = gs.switch_on(kSwitchDarkness + 4);
  return ((all || gs.switch_on(kSwitchDarkness + 1)) && has(kStage1, map)) ||
         ((all || gs.switch_on(kSwitchDarkness + 2)) && has(kStage2, map)) ||
         ((all || gs.switch_on(kSwitchDarkness + 3)) && has(kStage3, map)) || (all && has(kStage4, map));
}

// pbDayNightTint. Darkrai's darkness tints every map under the sky, also those
// it hasn't reached.
DayTone World::day_tone() const {
  if (current_ < 0 || !slots_[current_].used || !slots_[current_].map.outdoor()) return {};
  return world::day_tone(gs_->hour * 60 + gs_->minute, gs_->switch_on(kSwitchDarkness));
}

// The map the player is on, which is dark by itself or because of the quest, whose darkness also
// falls while the player stands in it (apply_darkness).
void World::update_place() {
  const int slot = current_;
  if (slot < 0 || !slots_[slot].used) return;
  GameState& gs = *gs_;
  const int map = slots_[slot].map_id;
  const bool quest = kanto_dark(map), dark = quest || slots_[slot].map.dark();
  gs.darkness_falls = dark && !gs.dark_map && map == dark_checked_;
  dark_checked_ = map;
  gs.map_id = map;  // also after walking onto the next map
  if (map > 0 && map < 1024) gs.visited[map >> 3] |= static_cast<uint8_t>(1 << (map & 7));
  gs.outdoor = slots_[slot].map.outdoor();
  if (scripts_) scripts_->town_map().locate(map, &gs.town_x, &gs.town_y);
  gs.kanto_dark = quest;
  // Events that hide the player show them again, in some cases on another map.
  // Only behind the telescope (Nightsky) do they stay hidden on their own.
  if (player_.opacity < 255 && !main_.running() && !transferring() && map != 827 && map != 830) player_.opacity = 255;
  gs.dark_map = dark;
  if (!dark || gs.darkness_falls) gs.flash_used = false;
}

}  // namespace pif::world
