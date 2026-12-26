#pragma once
#include <cstdint>

#include "core/pack.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"

// Trainer parties: the TRNR record of data.pak (docs/FORMATS.md), the
// trainers the exported maps battle, and GameData::Trainer#to_trainer
// (010_Data/002_PBS data/013_Trainer.rb) for classic mode without randomizers.
namespace pif::mon {

// TRNR species values with this bit set name a game variable that holds the
// species (the rival's starter, variables 1-3: Settings::*_PLACEHOLDER_*).
constexpr uint32_t kPlaceholderFlag = 0x80000000u;

struct TrainerInfo {
  uint32_t type_hash = 0;  // trainer type symbol hash (LEADER_Brock)
  const char* name = "";   // "Brock"
  const char* type_name = "";  // "Gym Leader"
  int version = 0;
  int skill = 0;        // the type's skill_level (battle AI)
  int type_gender = 0;  // 0 male, 1 female, 2 mixed
  int type_id = 0;      // the type's id_number (default natures)
  int base_money = 0;   // the type's base_money (prize money per level)
  const char* lose_text = "";  // the trainer's own end speech ("..." if none)
  int party_count = 0;
  const uint8_t* party = nullptr;  // party_count x mon_size bytes
  uint32_t mon_size = 20;          // 40 in TRNM and TRNX: named abilities, IVs, EVs, happiness
  int item_count = 0;
  uint32_t item(int i) const;  // what the trainer carries (symbol hashes, after the party)
};

class TrainerData {
 public:
  bool load(const PackRecord& trnr);  // TRNR, TRNM (Remix Mode) or TRNX (Expert Mode)
  int count() const { return count_; }
  bool at(int i, TrainerInfo* out) const;
  // An empty name finds the type's first trainer.
  bool find(uint32_t type_hash, const char* name, int version, TrainerInfo* out) const;

 private:
  PackRecord rec_;
  int count_ = 0;
  uint32_t mon_size_ = 20;
};

// The species a listed one becomes: the randomizer's say (index = its place in
// the party).
using SwapFn = uint32_t (*)(void* ctx, uint32_t species, int index);

// Resolves a placeholder's game variable to a species id (0 = unset).
using PlaceholderFn = uint32_t (*)(void* ctx, int variable);

// The trainer's party as to_trainer builds it: Pokemon.new (random personal
// id), the listed moves or the last four level-up moves, the listed ability
// index or the personal id's, gender from the trainer type unless listed,
// nature (species id + type id) % 25 unless listed, IVs level / 2 and EVs
// level * 3 / 2 (capped), full HP. Pokémon whose species isn't in scope (or
// an unset placeholder) are left out. force_level > 0 replaces the listed
// levels. swap (may be null) can put another species in a listed one's place,
// as the randomizer does; the Pokémon then gets level-up moves. hard raises the
// listed levels by 10%, but not the IVs and EVs, which follow the listed level.
// Returns the party size.
int build_trainer_party(const MonData& data, const TrainerInfo& t, PlaceholderFn placeholder, void* ctx,
                        uint32_t owner_id, Rng& rng, Pokemon out[kPartySize], int force_level = 0,
                        bool hard = false, SwapFn swap = nullptr);

}  // namespace pif::mon
