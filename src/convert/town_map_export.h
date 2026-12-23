#pragma once
// TMAP (twin of tools/exporter/lib/pif/town_map_export.rb): the places of the
// town map, where Fly lands and where each map lies on it, and the pictures it
// is drawn from. Layout: docs/FORMATS.md, read by src/world/town_map.h.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "convert/game.h"

namespace pif::convert {

std::vector<uint8_t> town_map_record(Game& game);
// Name in PICT and path under Graphics/, for the pictures the game has.
std::vector<std::pair<std::string, std::string>> town_map_pictures(Game& game);

}  // namespace pif::convert
