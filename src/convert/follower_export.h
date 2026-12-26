#pragma once
// FLWR (twin of tools/exporter/lib/pif/follower_export.rb): the events that can
// walk behind the player (pbAddDependency2) and their sheets. Layout:
// docs/FORMATS.md, read by world::ScriptData.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "convert/game.h"

namespace pif::convert {

std::vector<uint8_t> follower_record(Game& game);
// Name in PICT and path under Graphics/, for the sheets the game has.
std::vector<std::pair<std::string, std::string>> follower_pictures(Game& game);
// The common events with what they say.
const std::vector<int64_t>& follower_common_events();

}  // namespace pif::convert
