#pragma once
#include <cstdint>

#include "core/pack.h"

namespace pif::world {

class GameState;

// The town map (data.pak TMAP): its places by square, where Fly lands, and
// where each map of the game lies on it (BetterRegionMap.rb).
class TownMap {
 public:
  struct Place {
    int x = 0, y = 0;
    const char *name = "", *detail = "";
    int map = 0, fly_x = 0, fly_y = 0;  // map 0 = Fly can't land here
  };
  void load(const PackRecord& r);
  int count() const { return places_; }
  bool get(int i, Place* out) const;
  int at(int x, int y) const;  // the first place on a square, or -1
  bool locate(int map, int* x, int* y) const;

 private:
  const char* text(uint32_t offset) const;
  PackRecord rec_;
  int places_ = 0, maps_ = 0;
};

// pbCanUseFly: why Fly, Teleport and the Teleporter don't work here, or nullptr.
const char* fly_problem(const GameState& gs);
// The same for Dig, which leads where an Escape Rope would.
const char* dig_problem(const GameState& gs);

}  // namespace pif::world
