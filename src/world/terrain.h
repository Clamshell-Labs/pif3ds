#pragma once
#include <cstdint>

namespace pif::world {

// Terrain tag property bits, as exported into data.pak "TERR" from the game's
// GameData::TerrainTag.register calls. Order must match
// tools/exporter/lib/pif/data_export.rb TERRAIN_FLAGS.
enum TerrainFlag : uint32_t {
  kLedge = 1u << 0,
  kShowsGrassRustle = 1u << 1,
  kLandWildEncounters = 1u << 2,
  kDoubleWildEncounters = 1u << 3,
  kCanSurf = 1u << 4,
  kCanFish = 1u << 5,
  kCanDive = 1u << 6,
  kWaterfall = 1u << 7,
  kWaterfallCrest = 1u << 8,
  kDeepBush = 1u << 9,
  kMustWalk = 1u << 10,
  kIce = 1u << 11,
  kIgnorePassability = 1u << 12,
  kBridge = 1u << 13,
  kWaterCurrent = 1u << 14,
  kShowsReflections = 1u << 15,
};

constexpr int kTerrainSlots = 64;

struct TerrainTable {
  uint32_t flags[kTerrainSlots] = {};
  uint32_t get(uint8_t tag) const { return tag < kTerrainSlots ? flags[tag] : 0; }
};

}  // namespace pif::world
