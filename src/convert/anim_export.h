#pragma once
// ANIM (twin of tools/exporter/lib/pif/anim_export.rb): the map's small
// animations, such as the "!" over a trainer. Layout: docs/FORMATS.md.
#include <cstdint>
#include <string>
#include <vector>

#include "convert/game.h"

namespace pif::convert {

std::vector<uint8_t> anim_record(Game& game);
// The picture files they need, without folder and extension, and their sounds.
std::vector<std::string> anim_sheets(Game& game);
std::vector<std::string> anim_sounds(Game& game);

}  // namespace pif::convert
