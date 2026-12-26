// League rematches (EliteFourRematches.rb): five ranks, each with a harder pool
// of Pokémon for the Elite Four and the Champion to pick a team from.
#include <algorithm>
#include <cstdio>

#include "audio/pack.h"
#include "core/bytes.h"
#include "core/symbol.h"
#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kRanks = 5;
constexpr int kRankSwitch[kRanks] = {1155, 1151, 1152, 1153, 1154};  // SWITCH_LEAGUE_TIER_1 to 5
constexpr int kVarRank = 350, kSwitchMtSilver = 918;
constexpr uint32_t kChampion = symbol_hash("CHAMPION");
constexpr uint32_t kMonSize = 24;
}  // namespace

// league_rematch_tiers_supported: not where the trainers aren't the usual ones.
bool World::league_ranks() const {
  const GameMode m = game_mode(*gs_);
  return m == GameMode::Classic ||
         (m == GameMode::Randomized && !gs_->switch_on(kSwTrainers) && !gs_->switch_on(kSwGymTypes));
}

// select_league_tier: the unlocked ranks, hardest first, then Cancel.
bool World::league_menu(Interpreter& in, Value* ret) {
  char names[kRanks][8];
  const char* ptr[kRanks + 1];
  int n = 0;
  for (int rank = league_ranks() ? kRanks : 0; rank >= 1; --rank) {
    if (!gs_->switch_on(kRankSwitch[rank - 1])) continue;
    std::snprintf(names[n], sizeof names[n], "Rank %d", rank);
    ptr[n] = names[n];
    ++n;
  }
  if (n == 0) {
    *ret = Value::of_int(-1);
    return true;
  }
  ptr[n] = "Cancel";
  show_message("Which League Rematch difficulty tier will you choose?", true);
  show_choices(ptr, n + 1, n);
  msg_owner_ = &in;
  in.await_message(Interpreter::Await::Choice);
  return false;
}

// What the menu's answer means: a rank, 0 for the first League run, -1 for Cancel.
int World::league_rank(int choice) const {
  int n = 0;
  for (int rank = league_ranks() ? kRanks : 0; rank >= 1; --rank)
    if (gs_->switch_on(kRankSwitch[rank - 1]) && n++ == choice) return rank;
  return n == 0 ? 0 : -1;
}

// unlock_new_league_tiers, after the credits: the rank after the one just
// beaten. Rank 3 also needs Mt. Silver. In the game rank 4 needs 16 gym leader
// rematches in the Fighting Arena, which doesn't work there; here rank 3 is enough.
bool World::unlock_league_rank(Interpreter& in) {
  if (!league_ranks()) return true;
  const int next = gs_->variable(kVarRank) + 1;
  if (next < 1 || next > kRanks || (next == 3 && !gs_->switch_on(kSwitchMtSilver))) return true;
  if (gs_->switch_on(kRankSwitch[next - 1])) return true;
  gs_->set_switch(kRankSwitch[next - 1], true);
  char text[96];
  std::snprintf(text, sizeof text, "\\me[Key item get]\\PN unlocked \\c[1]Rank %d League Rematches\\c[0]!", next);
  show_message(text, false);
  msg_owner_ = &in;
  in.await_message(Interpreter::Await::Fixed, 0);
  return false;
}

// eliteFourRematch: a random team from the class's pool, up to this rank.
bool World::league_battle(Interpreter& in, uint32_t type, const char* name, int rank, const char* speech, Value* ret) {
  *ret = Value::of_bool(false);
  const PackRecord rec = scripts_ ? scripts_->league() : PackRecord{};
  if (!rec || !mons_) return true;
  const int classes = rd16(rec.data);
  const uint8_t* pool = nullptr;
  int size = 0, total = 0;
  for (int i = 0; i < classes; ++i) {
    const uint8_t* e = rec.data + 4 + 8 * i;
    total = std::max(total, rd16(e + 4) + rd16(e + 6));
    if (rd32(e) != type) continue;
    pool = rec.data + 4 + 8 * classes + kMonSize * rd16(e + 4);
    size = rd16(e + 6);
  }
  if (!pool || 4 + 8u * static_cast<uint32_t>(classes) + kMonSize * static_cast<uint32_t>(total) > rec.size) return true;
  static constexpr int kBase[kRanks + 1] = {50, 50, 60, 70, 80, 100};
  const int base = kBase[std::clamp(rank, 0, kRanks)];
  mon::Rng& rng = gs_->mon_rng;
  const uint32_t owner = rng.next();
  int left[64], n = 0;
  for (int i = 0; i < size && n < 64; ++i)
    if (pool[kMonSize * static_cast<uint32_t>(i) + 5] <= rank) left[n++] = i;
  const int want = type != kChampion && rank >= 3 ? 6 : 5;  // the Champion always has his starter
  foe_team_ = mon::Party{};
  while (n > 0 && foe_team_.count < want) {
    const int k = rng.below(n);
    const uint8_t* e = pool + kMonSize * static_cast<uint32_t>(left[k]);
    left[k] = left[--n];
    mon::Pokemon p;
    mon::Species s;
    const int level = std::min(100, base + e[4]);
    if (!mon::create_pokemon(*mons_, rd32(e), level, owner, rng, &p) || !mon::compose(*mons_, p.body, p.head, &s)) continue;
    for (int m = 0; m < mon::kMaxMoves; ++m) {
      const uint16_t mv = static_cast<uint16_t>(rd16(e + 8 + 2 * m));
      mon::MoveInfo mi;
      const bool ok = mv != mon::kNone16 && mons_->move(mv, &mi);
      p.moves[m] = ok ? mv : mon::kNone16;
      p.pp[m] = ok ? mi.pp : 0;
      p.pp_ups[m] = 0;
    }
    p.item = mons_->item_number(rd32(e + 16));
    if (const uint16_t a = mons_->ability_by_hash(rd32(e + 20)); a != mon::kNone16) p.ability = a;
    if (e[6] != 0xFF) p.nature = e[6];
    mon::calc_stats(*mons_, s, &p);
    p.hp = p.stats[mon::kHp];
    foe_team_.add(p);
  }
  if (type == kChampion) {
    mon::Pokemon p;
    const uint32_t starter = species_from_value(Value::of_int(gs_->variable(kVarRivalStarter)));
    if (starter && mon::create_pokemon(*mons_, starter, std::min(100, base + 12), owner, rng, &p)) {
      p.item = mons_->item_number(symbol_hash("LEFTOVERS"));
      foe_team_.add(p);
    }
  }
  if (foe_team_.count == 0) return true;
  BattleRequest r;
  r.kind = BattleRequest::Kind::Trainer;
  r.trainer_type = type;
  std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", name);
  std::snprintf(r.end_speech, sizeof r.end_speech, "%s", *speech ? speech : "...");
  r.team = true;
  r.full_restores = rank >= 4 ? 6 : rank >= 2 ? 4 : 2;
  return request_battle(in, r, ret);
}

}  // namespace pif::world
