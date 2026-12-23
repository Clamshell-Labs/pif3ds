#pragma once
// battle.pak: the battles' backgrounds and what moves look like: the frames of
// Data/PkmnAnimations.rxdata, the cells of their sheets and the pictures they
// put behind and in front of the fight. Layout in docs/FORMATS.md, read by
// src/battle/fx_pack.h. No Ruby twin.
#include <string>
#include <vector>

#include "convert/game.h"
#include "convert/pack_writer.h"

namespace pif::convert {

struct BattleArtReport {
  int animations = 0, sheets = 0, pictures = 0, backgrounds = 0;
};

// False if the animations make no sense; a game without them gives a small pack.
bool battle_pack(Game& game, PackWriter* out, BattleArtReport* report);

// The sounds its animations play (Audio/SE/Anim).
std::vector<std::string> battle_sounds(Game& game);

}  // namespace pif::convert
