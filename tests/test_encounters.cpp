// Wild encounter rules over a hand-built ENCT record. The full check against
// the game's own PokemonEncounters is `make encounter-golden`.
#include <cstdio>
#include <cstring>
#include <vector>

#include "test.h"
#include "world/encounters.h"
#include "world/terrain.h"

using namespace pif;
using namespace pif::world;

namespace {
void put16(std::vector<uint8_t>& b, int v) {
  b.push_back(static_cast<uint8_t>(v));
  b.push_back(static_cast<uint8_t>(v >> 8));
}
void put32(std::vector<uint8_t>& b, uint32_t v) {
  put16(b, static_cast<int>(v & 0xFFFF));
  put16(b, static_cast<int>(v >> 16));
}

// Map 5: Land (species 1, 100%, Lv 2-4), LandNight (species 2, Lv 7).
std::vector<uint8_t> make_enct() {
  std::vector<uint8_t> b;
  put16(b, 1);
  put16(b, 0);
  put16(b, 5);
  put16(b, 2);
  put32(b, 12);
  b.insert(b.end(), {kEncLand, 21, 1, 0});
  put16(b, 1);
  b.insert(b.end(), {100, 2, 4, 0});
  b.insert(b.end(), {kEncLandNight, 21, 1, 0});
  put16(b, 2);
  b.insert(b.end(), {100, 7, 7, 0});
  return b;
}
}  // namespace

PIF_TEST(encounters_time_of_day_and_terrain) {
  std::vector<uint8_t> bytes = make_enct();
  PackRecord r;
  r.data = bytes.data();
  r.size = static_cast<uint32_t>(bytes.size());
  Encounters e;
  PIF_EXPECT_EQ(e.load(r, nullptr), true);
  e.setup(5);
  EncounterContext c;
  c.terrain_flags = kLandWildEncounters;
  c.able_count = 1;
  c.hour = 12;
  PIF_EXPECT_EQ(e.possible_here(c), true);
  PIF_EXPECT_EQ(e.encounter_type(c), static_cast<int>(kEncLand));  // no LandDay table: plain Land
  c.hour = 22;
  PIF_EXPECT_EQ(e.encounter_type(c), static_cast<int>(kEncLandNight));
  c.terrain_flags = 0;
  PIF_EXPECT_EQ(e.possible_here(c), false);
  c.terrain_flags = kLandWildEncounters | kIce;
  PIF_EXPECT_EQ(e.possible_here(c), false);
  e.setup(6);  // no tables
  c.terrain_flags = kLandWildEncounters;
  PIF_EXPECT_EQ(e.encounter_type(c), -1);
}

PIF_TEST(encounters_steps_species_levels) {
  std::vector<uint8_t> bytes = make_enct();
  PackRecord r;
  r.data = bytes.data();
  r.size = static_cast<uint32_t>(bytes.size());
  Encounters e;
  e.load(r, nullptr);
  e.setup(5);
  EncounterContext c;
  c.terrain_flags = kLandWildEncounters;
  c.able_count = 1;
  c.hour = 12;
  int found = 0, first = -1;
  for (int i = 0; i < 2000; ++i) {
    WildEncounter w;
    if (!e.on_step_taken(c, &w)) continue;
    if (first < 0) first = i;
    ++found;
    PIF_EXPECT_EQ(w.species, 1u);  // a fusion of 1 with itself stays species 1 (no mons data)
    PIF_EXPECT_EQ(w.level >= 2 && w.level <= 4, true);
  }
  // Step chance 21 with the count reset after each encounter: about one in ten steps.
  PIF_EXPECT_EQ(found > 100 && found < 400, true);
  PIF_EXPECT_EQ(first >= 0, true);
  c.able_count = 0;  // no able Pokémon: never
  WildEncounter w;
  for (int i = 0; i < 200; ++i) PIF_EXPECT_EQ(e.on_step_taken(c, &w), false);
}
