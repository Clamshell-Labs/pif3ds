#pragma once
#include <cstddef>
#include <cstdint>

#include "mon/medicine.h"
#include "mon/pokemon.h"

// Items used on one Pokémon from the Bag that are no medicine
// (013_Items/002_Item_Effects.rb and Items/New Items effects.rb).
namespace pif::mon {

// The Incubators, Transgender Stone, Rage Candy Bar and Gracidea.
bool is_special_item(uint32_t item);
bool is_incubator(uint32_t item);  // the only ones for eggs
// Applies one and writes upstream's message. The caller takes the item away on Used.
UseResult use_special_item(uint32_t item, const MonData& data, Pokemon* p, const char* name, char* msg, size_t cap);

// The abilities a capsule can change p to, as Pokemon#ability_index values: the
// other normal one for the Ability Capsule, the hidden ones for the Secret Capsule.
constexpr int kMaxAbilityChoices = 4;
int capsule_abilities(uint32_t item, const MonData& data, const Pokemon& p, uint8_t out[kMaxAbilityChoices]);
bool is_capsule(uint32_t item);
uint16_t ability_at(const MonData& data, const Pokemon& p, int index);  // ABIL index
void set_ability(const MonData& data, Pokemon* p, int index);

// Mist Stone: any of its evolutions, whatever they need. Slowpoke Tail: makes a
// Shellder a Slowbro fusion. The species id, or 0.
uint32_t forced_evolution(uint32_t item, const MonData& data, const Pokemon& p, Rng& rng);
bool forces_evolution(uint32_t item);

}  // namespace pif::mon
