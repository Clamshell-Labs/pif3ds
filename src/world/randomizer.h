#pragma once
#include <cstddef>
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"

// The game modes (052_InfiniteFusion/System/GameModes, 025-Randomizer): Remix
// and Expert Mode only read other tables; Randomized and Legendary Mode swap
// species, items and gym types here (D-123).
//
// The game shuffles once and keeps the results in the save. Here nothing is
// kept but a seed per kind (GameState::Modes): what a Pokémon or an item turns
// into is worked out from the seed each time it is asked, always the same.
// "Reshuffle" is a new seed. The settings are the game's own switches and
// variables, so events that look at them see what they expect.
namespace pif::world {

class GameState;
class ScriptData;
class SpriteFacts;

// Constants/CONSTANTS_Switches.rb and CONSTANTS_Variables.rb.
enum ModeSwitch : int {
  kSwBeatLeague = 12, kSwFirstRivalBattle = 46, kSwReversed = 47, kSwTrainersCustoms = 600, kSwGymCustoms = 662,
  kSwGymPersist = 663, kSwWildCustoms = 664, kSwGymsSeparately = 667, kSwGymEachBattle = 668, kSwGoods = 751,
  kSwItemsMapped = 752, kSwShopItems = 754, kSwFoundItems = 755, kSwGivenItems = 756, kSwGivenTms = 757, kSwTms = 758,
  kSwItemsGeneral = 759, kSwStartersFirstStage = 771, kSwExpert = 772, kSwWildArea = 777, kSwWild = 778, kSwGifts = 780,
  kSwHeldItems = 843, kSwEverRandomized = 855, kSwJohtoStarters = 884, kSwHoennStarters = 885, kSwSinnohStarters = 886,
  kSwKantoStarters = 887, kSwKalosStarters = 888, kSwMixedStarters = 889, kSwDontRandomize = 890, kSwBeatMtSilver = 918,
  kSwGymTypes = 921, kSwFuseEverything = 953, kSwStarters = 954, kSwStatics = 955, kSwWildGlobal = 956,
  kSwRandomizedMode = 957, kSwFoundTms = 959, kSwNewGamePlus = 972, kSwRemix = 974, kSwTrainers = 987,
  kSwLegendaries = 1031, kSwLegendary = 1129,
};
enum ModeVariable : int { kVarGym = 152, kVarTrainerRange = 195, kVarWildRange = 197, kVarRivalStarter = 250 };

// Which three starters Oak has; one switch each.
constexpr int kStarterSets = 6;
extern const char* const kStarterSetNames[kStarterSets];
void set_starter_set(GameState& gs, int set);

enum class GameMode : uint8_t { Classic, Remix, Expert, Randomized, Legendary };
constexpr int kGameModes = 5;
const char* game_mode_name(GameMode m);
GameMode game_mode(const GameState& gs);  // getCurrentGameModeSymbol
// apply_game_mode: a new game's switches, in place of another mode's.
// Randomized Mode also gets the settings its menus start with.
void apply_game_mode(GameState& gs, GameMode m, uint32_t seed);

class Randomizer {
 public:
  void init(const mon::MonData* mons, const ScriptData* items, GameState* gs) {
    mons_ = mons, items_ = items, gs_ = gs;
    for (Permutation& p : perm_) p.ready = false;
  }
  void set_sprites(const SpriteFacts* f) { sprites_ = f; }

  // The Pokédex' one-to-one mapping (psuedoBSTHash).
  uint32_t mapped(uint32_t species) const;
  // What a wild table's place holds instead in "Area" mode.
  uint32_t area(int map, int type, int index, uint32_t species) const;
  bool wild_area() const;    // the tables themselves are shuffled
  bool wild_global() const;  // every wild Pokémon goes through mapped()
  uint32_t gift(uint32_t species) const;           // tryRandomizeGiftPokemon
  uint32_t static_encounter(uint32_t species) const;  // pbWildBattle

  // GameData::Trainer#to_trainer's replacements, in its order. salt: another
  // one for each battle, for gyms that change every time.
  uint32_t trainer(uint32_t type, const char* name, int version, int index, uint32_t species, uint32_t salt) const;
  uint32_t reversed(uint32_t species) const;  // Reversed mode, also for the rival's starter
  uint16_t held_item(mon::Rng& rng) const;    // pbGetRandomHeldItem

  // A starter ball: 0 grass, 1 fire, 2 water. rival: the fusion the rival gets.
  uint32_t starter(int index) const;
  uint32_t rival_starter(int body, int head) const;

  // The gym's type, as a type's symbol hash, 0 when there is none.
  uint32_t gym_type(int gym) const;

  enum class Source : uint8_t { Found, Given, Shop };
  uint32_t item(uint32_t hash, Source from) const;

  // What is randomized, in one line (sumRandomOptions).
  void summary(char* out, size_t cap) const;

  static bool legendary(const mon::MonData& mons, uint32_t species);  // is_legendary
  static int legendary_count();
  uint16_t legendary_at(int i) const;  // LEGENDARIES_LIST

 private:
  struct Rules {
    int range = 50;            // stat total either way
    bool fusions = true;       // not only unfused Pokémon
    bool customs = false;      // only fusions someone drew
    bool legendaries = true;   // an ordinary one may turn into a legendary one
    bool egg_groups = false;   // it must share an egg group
    uint32_t type = 0;         // it must have this type
  };
  uint32_t pick(mon::Rng rng, uint32_t species, const Rules& r) const;  // getNewSpecies
  uint32_t legendary_fusion(mon::Rng rng, uint32_t species, bool gym) const;
  int total(uint32_t species) const;
  bool has_type(uint32_t species, uint32_t type) const;
  int groups(uint32_t species) const;
  bool drawn(uint32_t species) const;
  bool on(int sw) const;
  uint32_t baby(uint32_t species) const;
  uint32_t evolved(mon::Rng rng, uint32_t species) const;  // as far as it goes

  // Items or TMs, shuffled among themselves; made again when the seed changes.
  struct Permutation {
    static constexpr int kMax = 1200;
    bool ready = false;
    uint32_t seed = 0;
    int count = 0;
    uint16_t from[kMax] = {}, to[kMax] = {};  // item indices, from in rising order
  };
  const Permutation& permutation(bool tms) const;

  const mon::MonData* mons_ = nullptr;
  const ScriptData* items_ = nullptr;
  const SpriteFacts* sprites_ = nullptr;
  GameState* gs_ = nullptr;
  mutable Permutation perm_[2];
};

}  // namespace pif::world
