#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"

// Level-up evolution checks (Pokemon#check_evolution_on_level_up in
// 014_Pokemon/001_Pokemon.rb). Level, LevelMale, LevelFemale, LevelDay,
// LevelNight, DayHoldItem, HasMove and Tyrogue's three stat methods are the
// level-up methods the species scope uses; other methods never pass.
namespace pif::mon {

struct EvolutionCheck {
  uint32_t target = 0;       // species to evolve into (id_number or fusion id), 0 = none
  bool both_halves = false;  // a fusion whose body and head can both evolve
  uint32_t evolve_head = 0;  // ... the fusion with only the head evolved
  uint32_t evolve_body = 0;  // ... and with only the body evolved
};

// For a fusion with both halves ready, target stays 0 and the player picks
// (prompt_evolution_choice: "Evolve head!", "Evolve body!", "Don't evolve").
// day: PBDayNight.isDay?
EvolutionCheck check_evolution_on_level_up(const MonData& data, const Pokemon& p, bool day);
// Pokemon#check_evolution_on_use_item: evolution stones. A fusion takes its
// first evolution that passes; nothing is asked.
EvolutionCheck check_evolution_on_item(const MonData& data, const Pokemon& p, uint32_t item, bool day);

// Applies an evolution (PokemonEvolutionScene#pbEvolutionSuccess without the
// screen): new species, stats recalculated keeping the HP lost. An item it
// had to hold is used up. Moves to
// learn come from evolution_moves().
bool evolve(const MonData& data, Pokemon* p, uint32_t new_species);

// Moves the new species learns on evolving: level 0 entries and those at the
// current level, in learnset order. Returns the count written to out.
int evolution_moves(const MonData& data, const Pokemon& p, uint16_t* out, int max);

}  // namespace pif::mon
