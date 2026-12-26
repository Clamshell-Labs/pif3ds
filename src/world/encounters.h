#pragma once
#include <cstdint>

#include "core/pack.h"
#include "mon/mon_data.h"
#include "world/weather.h"
#include "mon/pokemon.h"

// Wild encounters: PokemonEncounters (012_Overworld/002_Battle triggering/
// 003_Overworld_WildEncounters.rb) and pbBattleOnStepTaken (001_Overworld.rb)
// over the ENCT record of data.pak (docs/FORMATS.md).
namespace pif::world {

// ENCT type numbers (tools/exporter/lib/pif/mon_export.rb ENCOUNTER_TYPES).
enum EncType : uint8_t {
  kEncLand, kEncLandDay, kEncLandNight, kEncLandMorning, kEncLandAfternoon, kEncLandEvening,
  kEncLand1, kEncLand2, kEncLand3,
  kEncCave, kEncCaveDay, kEncCaveNight, kEncCaveMorning, kEncCaveAfternoon, kEncCaveEvening,
  kEncWater, kEncWaterDay, kEncWaterNight, kEncWaterMorning, kEncWaterAfternoon, kEncWaterEvening,
  kEncOldRod, kEncGoodRod, kEncSuperRod, kEncRockSmash,
  kEncTypeCount
};

// Terrain tag numbers of the alternative grasses (GameData::TerrainTag).
constexpr int kTagGrassAlt1 = 24, kTagGrassAlt2 = 25, kTagGrassAlt3 = 26;

// What the encounter rules look at on the player's side.
struct EncounterContext {
  int terrain_tag = 0;          // number of the tag under the player
  uint32_t terrain_flags = 0;   // its TerrainFlag bits
  bool surfing = false, bicycle = false;
  bool black_flute = false, white_flute = false;
  uint32_t lead_item = 0;       // symbol hash
  int hour = 12;                // pbGetTimeNow.hour
  bool repel = false;
  bool has_lead = false;        // $Trainer.first_pokemon exists
  uint32_t lead_ability = 0;    // symbol hash
  int lead_level = 0;
  Weather weather = Weather::None;
  int able_count = 0;           // $Trainer.able_pokemon_count
  bool shaking_grass = false;   // pbPokeRadarOnShakingGrass: one always appears, whatever the Repel
};

struct WildEncounter {
  uint32_t species = 0;  // id_number, or a fusion id (body * NB_POKEMON + head)
  int level = 0;
  bool shiny = false;  // in the Poké Radar's sparkling grass
  int roamer = -1;  // the roaming Pokémon it is (GameState::roamers)
  uint32_t species2 = 0;  // a second one beside it (pbDoubleWildBattle)
  int level2 = 0;
};

class Encounters {
 public:
  // encm: Remix Mode's own tables; maps without any there keep enct's.
  bool load(const PackRecord& enct, const mon::MonData* mons, const PackRecord& encm = {});
  bool remix = false;  // SWITCH_MODERN_MODE, read by setup
  // PokemonEncounters#setup: the current map's tables; resets the step count.
  void setup(int map_id);
  void reset_step_count() {
    step_count_ = 0;
    chance_accumulator_ = 0;
  }
  bool has_type(int t) const { return t >= 0 && t < kEncTypeCount && tables_[t].count > 0; }
  // Every distinct species of a table (listPokemonInCurrentRoute).
  template <class F>
  void each_species(int t, F f) const {
    if (!has_type(t)) return;
    uint32_t met[256];
    int n = 0;
    for (int i = 0; i < tables_[t].count; ++i) {
      const uint32_t s = species_at(t, i);
      bool again = false;
      for (int k = 0; k < n; ++k) again |= met[k] == s;
      if (again) continue;
      met[n++] = s;
      f(s);
    }
  }
  bool has_land() const;
  bool has_cave() const;
  bool possible_here(const EncounterContext& c) const;  // encounter_possible_here?
  int encounter_type(const EncounterContext& c) const;   // -1 = none
  bool triggered(int type, const EncounterContext& c, bool by_step = true);
  // choose_wild_pokemon; more rolls (chance_rolls) make the rarer ones likelier.
  bool choose(int type, const EncounterContext& c, WildEncounter* out, int rolls = 1);
  bool allow(const WildEncounter& e, const EncounterContext& c);        // allow_encounter?
  // pbBattleOnStepTaken without the battle: true and *out when a wild
  // Pokémon appears (and the step count resets, as the battle intro does).
  // Classic mode; World adds the second one of a double battle.
  bool on_step_taken(const EncounterContext& c, WildEncounter* out);

  mon::Rng rng;  // Kernel.rand for the encounter rules
  bool force_fusion = false;  // SWITCH_FORCE_ALL_WILD_FUSIONS (Fusion Repel)
  // EncounterModifier: may put another Pokémon in the encounter's place.
  bool (*modify)(void* self, int type, WildEncounter* e) = nullptr;
  void* modify_self = nullptr;
  // The randomizer's area mode: what stands in a table's place `index` instead.
  uint32_t (*swap)(void* self, int type, int index, uint32_t species) = nullptr;
  void* swap_self = nullptr;
  bool fuse = true;     // wild fusions of two of a table's Pokémon (not with "Fuse everything")
  int fusion_rate = 5;  // VAR_WILD_FUSION_RATE (0 in the game means 5)

 private:
  struct Table {
    const uint8_t* entries = nullptr;  // count x 6 bytes
    int count = 0;
    int step_chance = 0;
  };
  uint32_t species_at(int t, int i) const {
    const uint8_t* e = tables_[t].entries + 6 * i;
    const uint32_t s = static_cast<uint32_t>(e[0] | e[1] << 8);
    return swap ? swap(swap_self, t, i, s) : s;
  }
  bool setup_from(const PackRecord& rec, int map_id);
  int rand(int n) { return rng.below(n); }
  int find_for_time(int base, int hour) const;

  PackRecord enct_, encm_;
  const mon::MonData* mons_ = nullptr;
  Table tables_[kEncTypeCount];
  int step_count_ = 0;
  int chance_accumulator_ = 0;
};

}  // namespace pif::world
