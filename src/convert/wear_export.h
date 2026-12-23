#pragma once
// What the player can wear: the WEAR record (names, prices and tags of every
// hat, hairstyle and piece of clothing) and wear.pak (their pictures, the
// game's own PNG files). Twin of tools/exporter/lib/pif/wear_export.rb;
// layouts in docs/FORMATS.md, read by src/world/wear.h.
#include <cstdint>
#include <string>
#include <vector>

#include "convert/game.h"
#include "convert/pack_writer.h"

namespace pif::convert {

std::vector<uint8_t> wear_record(Game& game);
// WIDX and WDAT, streamed from the game's files as the pack is written.
bool wear_pack(Game& game, PackWriter* out);

}  // namespace pif::convert
