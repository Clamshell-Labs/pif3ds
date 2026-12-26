#pragma once
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "ui/painter.h"
#include "world/script.h"

// The Trainer Memo (PokemonSummary_Scene#drawPageTwo and #drawPageOneEgg):
// where, when and how the player got a Pokémon, and what it is like.
namespace pif::screens {

struct MemoText {
  static constexpr int kMax = 8;
  char line[kMax][64] = {};
  bool place[kMax] = {};  // a map's name, which the game writes in colour
  int n = 0;
};

// maps: for the names of maps; without it every place is far away.
void write_memo(const mon::MonData& data, const world::ScriptData* maps, const mon::Pokemon& m, MemoText* out);
void draw_memo(ui::Painter& p, const MemoText& t, float x, float y, int step, float size, float depth);

}  // namespace pif::screens
