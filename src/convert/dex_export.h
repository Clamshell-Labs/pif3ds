#pragma once
// dex.pak: what the Pokédex says about each species, and the entries players
// wrote for fusions (Data/pokedex/dex.json, 23 MB). Layout in docs/FORMATS.md, read by
// src/mon/dex_pack.h. No Ruby twin.
#include <vector>

#include "convert/game.h"
#include "convert/pack_writer.h"

namespace pif::convert {

// scope: species numbers. Drops the game's decoded files (Game::release_caches)
// before it reads the entries, so nothing else has to fit next to them.
// False if the entries make no sense; a game without them gives a small pack.
bool dex_pack(Game& game, const std::vector<int>& scope, PackWriter* out, int* entries);

}  // namespace pif::convert
