#include "world/new_game.h"

#include <algorithm>
#include <memory>
#include <new>

#include "mon/breeding.h"
#include "mon/fusion.h"
#include "world/randomizer.h"

namespace pif::world {
namespace {
constexpr int kCarriedLevel = 5;

struct Carried {
  mon::Pokemon pc[GameState::kBoxSize * GameState::kBoxes];
  char box_names[GameState::kBoxes][GameState::kBoxNameBytes];
  uint32_t outfits[GameState::kOutfits];
  int16_t dyes[GameState::kOutfits];
  int outfit_count;
  uint8_t box_papers[GameState::kBoxes];
  uint8_t papers_won[sizeof GameState::papers_won];
};
}  // namespace

bool start_new_game_plus(GameState* gs) {
  const std::unique_ptr<Carried> kept(new (std::nothrow) Carried);
  if (!kept) return false;
  for (const mon::Party* team : {gs->frontier.in_progress ? &gs->frontier.own : &gs->party, &gs->trip_party})
    for (int i = 0; i < team->count; ++i) gs->send_to_pc(team->mons[i]);
  for (const auto& d : gs->daycare)
    if (d.mon.exists()) gs->send_to_pc(d.mon);
  if (gs->kept.exists()) gs->send_to_pc(gs->kept);
  std::copy(std::begin(gs->pc), std::end(gs->pc), kept->pc);
  std::copy(&gs->box_names[0][0], &gs->box_names[0][0] + sizeof gs->box_names, &kept->box_names[0][0]);
  std::copy(std::begin(gs->outfits), std::end(gs->outfits), kept->outfits);
  std::copy(std::begin(gs->dyes), std::end(gs->dyes), kept->dyes);
  kept->outfit_count = gs->outfit_count;
  std::copy(std::begin(gs->box_papers), std::end(gs->box_papers), kept->box_papers);
  std::copy(std::begin(gs->papers_won), std::end(gs->papers_won), kept->papers_won);

  gs->~GameState();
  new (gs) GameState();
  std::copy(std::begin(kept->pc), std::end(kept->pc), gs->pc);
  std::copy(&kept->box_names[0][0], &kept->box_names[0][0] + sizeof gs->box_names, &gs->box_names[0][0]);
  std::copy(std::begin(kept->outfits), std::end(kept->outfits), gs->outfits);
  std::copy(std::begin(kept->dyes), std::end(kept->dyes), gs->dyes);
  gs->outfit_count = kept->outfit_count;
  std::copy(std::begin(kept->box_papers), std::end(kept->box_papers), gs->box_papers);
  std::copy(std::begin(kept->papers_won), std::end(kept->papers_won), gs->papers_won);
  gs->moves_kept = true;
  gs->new_game_plus = true;
  return true;
}

void settle_carried_pokemon(GameState& gs, const mon::MonData& data) {
  const int nb = data.nb_pokemon();
  for (mon::Pokemon& p : gs.pc) {
    if (!p.exists()) continue;
    p.owner_id = gs.trainer_id;
    if (p.egg()) continue;
    mon::Species s;
    const uint32_t species = mon::baby_species(data, p);
    if (!mon::compose_id(data, species, &s)) continue;
    p.body = s.body;
    p.head = s.head;
    p.level = p.obtain_level = kCarriedLevel;
    p.exp = data.min_exp(s.growth, kCarriedLevel);
    p.body_exp = p.head_exp = s.fused() ? p.exp : 0;
    p.sprite = 0;
    p.obtain_map = 0;
    p.ability = mon::ability_for_index(s, p.ability_index, p.personal_id);
    std::fill(std::begin(p.learned), std::end(p.learned), static_cast<uint16_t>(0));
    p.learned_n = 0;
    mon::reset_moves(data, s, &p);
    mon::seed_learned_moves(data, &p);
    mon::calc_stats(data, s, &p);
    p.hp = p.stats[mon::kHp];
    p.status = mon::Status::None;
    p.status_count = 0;
    gs.register_owned(p, nb);
  }
  gs.touch();
}

void add_legendary_eggs(GameState& gs, const mon::MonData& data) {
  Randomizer r;
  r.init(&data, nullptr, &gs);
  for (int i = 0; i < Randomizer::legendary_count(); ++i) {
    mon::Pokemon egg;
    const uint16_t species = r.legendary_at(i);
    if (!species || !mon::create_egg(data, species, gs.trainer_id, gs.mon_rng, &egg)) continue;
    egg.egg_steps = static_cast<uint16_t>(std::max(egg.egg_steps / 2, 1));
    gs.send_to_pc(egg);
  }
  gs.current_box = 0;
}

}  // namespace pif::world
