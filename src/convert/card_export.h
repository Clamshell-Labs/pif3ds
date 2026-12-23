#pragma once
// CARD (twin of tools/exporter/lib/pif/card_export.rb): the Trainer Card's
// backgrounds, and the pictures the card is drawn from. Layout: docs/FORMATS.md.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "convert/game.h"

namespace pif::convert {

std::vector<uint8_t> card_record(Game& game);
// Name in PICT and path under Graphics/, for the pictures the game has.
std::vector<std::pair<std::string, std::string>> card_pictures(Game& game);

}  // namespace pif::convert
