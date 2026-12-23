#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"

// Eggs: the Day Care's compatibility and the egg it gives
// (012_Overworld/007_Overworld_DayCare.rb), gift eggs and hatching.
namespace pif::mon {

constexpr int kEggLevel = 1;  // Settings::EGG_LEVEL

// Pokemon.new(species, EGG_LEVEL) as an egg (pbGenerateEgg).
bool create_egg(const MonData& data, uint32_t species_id, uint32_t owner_id, Rng& rng, Pokemon* out);

// pbDayCareGetCompat: 0 (cannot breed) to 3.
int breeding_compat(const MonData& data, const Pokemon& a, const Pokemon& b);
// In percent, every 256 steps.
int egg_chance(int compat, bool oval_charm);

// Species#get_baby_species; the parents' items matter only for incenses.
uint32_t baby_species(const MonData& data, const Pokemon& p, uint32_t item1 = 0, uint32_t item2 = 0, bool check_items = false);

// pbDayCareGenerateEgg.
bool breed(const MonData& data, const Pokemon& a, const Pokemon& b, uint32_t owner_id, bool shiny_charm, Rng& rng,
           Pokemon* out);

// pbHatch: the egg becomes the player's Pokémon. hidden_map: the route where
// hidden abilities turn up today.
void hatch(const MonData& data, Pokemon* p, uint32_t owner_id, int map_id, bool hidden_map, Rng& rng);

// The Egg Move Teacher: the egg moves of the species' baby form that p
// doesn't know. Pokemon#has_egg_move? counts them all.
int egg_moves(const MonData& data, const Pokemon& p, uint16_t* out, int max);

// The picture of p for ui::SpriteSource and SpritePack: an egg has its own.
constexpr uint16_t kEggArt = 0xE000;  // + species; 0 the plain egg
constexpr uint16_t kEggCracks = kEggArt + 1000, kTripleEggArt = kEggArt + 1005;
inline uint16_t art_body(const Pokemon& p) {
  if (!p.egg()) return p.body;
  return p.body >= kTripleBase ? kTripleEggArt : static_cast<uint16_t>(kEggArt + (p.head ? 0 : p.body));
}
inline uint16_t art_head(const Pokemon& p) { return p.egg() ? 0 : p.head; }
inline uint8_t art_pick(const Pokemon& p) { return p.egg() ? 0 : p.sprite; }

}  // namespace pif::mon
