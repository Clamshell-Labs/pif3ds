#pragma once
#include <cstddef>
#include <cstdint>

#include "mon/pokemon.h"

// Items used on a Pokémon from the Bag outside battle: the HP, status, PP
// and stat medicine of 013_Items/002_Item_Effects.rb (ItemHandlers::UseOnPokemon),
// ported like the battle move functions. Messages are upstream's.
namespace pif::mon {

enum class UseResult : uint8_t { NotHandled, NoEffect, Used };

// True when the item has a handler here (the Bag offers "Use" for it).
bool is_medicine(uint32_t item);
// Applies the item to p and writes upstream's message to msg. name is the
// Pokémon's display name. NoEffect leaves p unchanged ("It won't have any
// effect.") and the caller keeps the item.
// data is needed for PP and stat items, move for the items of needs_move.
struct UseContext {
  const MonData* data = nullptr;
  int map_id = 0;
  int move = -1;
  bool no_healing = false, no_reviving = false;  // challenge options
};
UseResult use_medicine(uint32_t item, Pokemon* p, const char* name, char* msg, size_t cap,
                       const UseContext& ctx = UseContext{});
// Ether, PP Up...: the question to ask ("Restore which move?"), or null.
const char* medicine_move_prompt(uint32_t item);

}  // namespace pif::mon
