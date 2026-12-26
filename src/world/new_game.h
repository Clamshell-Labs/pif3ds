#pragma once
#include "mon/mon_data.h"
#include "world/game_state.h"

// What a new game starts with besides the game's own defaults (D-125): New
// Game+ (Game.start_new, 003_Game processing/001_StartGame.rb) and Legendary
// Mode's eggs.
namespace pif::world {

// Turns a won game into the start of the next one: everything is new but the
// Pokémon, which all wait in the PC, and the unlocked clothes and hats. False
// (and gs as it was) without memory for it.
bool start_new_game_plus(GameState* gs);

// ngp_clean_pc_data, once the new player has a name and an ID: the Pokémon that
// came along are theirs, at level 5 and at the first stage of their line.
void settle_carried_pokemon(GameState& gs, const mon::MonData& data);

// initializeLegendaryMode: an egg of every legendary Pokémon in the PC, each
// hatching in half the steps.
void add_legendary_eggs(GameState& gs, const mon::MonData& data);

}  // namespace pif::world
