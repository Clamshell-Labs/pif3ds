#pragma once
#include <cstdint>

#include "mon/mon_data.h"

// Species as the game sees them: a base species, or a fusion composed on the
// fly from a body and a head exactly like GameData::FusedSpecies
// (048_Fusion/FusedSpecies.rb; rules in docs/FINDINGS.md section 3).
namespace pif::mon {

constexpr int kNameBytes = 40;

struct Species {
  uint32_t id = 0;   // id_number: base id, or body * NB_POKEMON + head
  uint16_t body = 0;
  uint16_t head = 0;  // 0 = not a fusion
  char name[kNameBytes] = {};
  uint8_t type1 = 0, type2 = 0;
  uint8_t base[kStatCount] = {};
  uint8_t evs[kStatCount] = {};
  uint16_t base_exp = 0;
  uint8_t growth = 0;
  GenderKind gender_kind = GenderKind::Ratio;
  uint8_t female_chance = 0;
  uint8_t catch_rate = 0;
  uint8_t happiness = 0;
  uint16_t abilities[2] = {kNone16, kNone16};
  uint16_t hidden[4] = {kNone16, kNone16, kNone16, kNone16};
  BaseSpecies body_data;  // sprite offsets, height etc. come from the body
  BaseSpecies head_data;  // == body_data when not fused

  bool fused() const { return head != 0; }
};

// Splits a fusion id_number into body and head (getBodyID / getHeadID).
// Returns false for a base id (<= nb).
bool split_fusion_id(uint32_t id, int nb, uint16_t* body, uint16_t* head);

// head == 0 composes the base species. False if a part is not in scope.
bool compose(const MonData& data, uint16_t body, uint16_t head, Species* out);
bool compose_id(const MonData& data, uint32_t id, Species* out);

// Level-up learnset: the body's list, then the head's, not merged or sorted
// (calculate_moveset).
int learnset_size(const Species& s);
LevelMove learnset_move(const Species& s, int i);

// Evolutions: each half evolves on its own (calculate_evolutions). Targets
// are id_numbers (fusion ids for fusions).
struct SpeciesEvolution {
  uint32_t target;
  uint32_t method;
  int32_t param;
};
int evolution_total(const Species& s);
SpeciesEvolution evolution_at(const MonData& data, const Species& s, int i);

}  // namespace pif::mon
