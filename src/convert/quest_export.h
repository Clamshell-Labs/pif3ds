#pragma once
// QUST and QSTL (twin of tools/exporter/lib/pif/quest_export.rb): the quests of
// Quests.rb and TRQuests.rb, and what the quest log shows with them. Layout:
// docs/FORMATS.md, read by world::ScriptData.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "convert/game.h"

namespace pif::convert {

std::vector<uint8_t> quest_record(Game& game);
// In QUST's order: where the quest is, and who gives it.
std::vector<uint8_t> quest_log_record(Game& game);
// Name in PICT and path under Graphics/, for the quest givers' sheets the game has.
std::vector<std::pair<std::string, std::string>> quest_pictures(Game& game);

// A walking sheet by its plain name in Graphics/Characters. Its frames are a
// quarter each way, at half size on this screen.
bool sheet_frame(Game& game, const std::string& name, int* frame_w, int* frame_h);

}  // namespace pif::convert
