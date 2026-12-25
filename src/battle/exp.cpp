// PokeBattle_Battle: 004_Battle_ExpAndMoveLearning. The player's side gains
// EVs and EXP from each fainted or caught foe, levels up and learns moves.
// No Pokérus or shadow Pokémon in scope.
#include <cmath>
#include <cstdio>

#include "battle/items.h"
#include "battle/battle.h"

namespace pif::battle {

namespace {
constexpr int kEvStatLimit = 252;
constexpr int kEvLimit = 510;

const char* to_word(int n) {
  static const char* kWords[] = {"zero", "one", "two", "three", "four", "five", "six"};
  return n >= 0 && n <= 6 ? kWords[n] : "many";
}
}  // namespace

// pbGainExp
void Battle::gain_exp() {
  if (!(internal_battle || exp_gain_forced) || !exp_gain) return;
  if (wild && all_fainted(1) && !all_fainted(0)) scene->wild_battle_success();
  const SideParty& p1 = party[0];
  const int mine = team_start[0][1];  // a partner's Pokémon gain nothing
  for (Battler& b : battlers) {
    if (!b.pokemon || !opposes(b.index)) continue;
    if (b.participant_count == 0) continue;
    if (!b.fainted() && !b.captured) continue;
    int num_partic = 0;
    for (int k = 0; k < b.participant_count; ++k) {
      const int pi = b.participants[k];
      if (pi < mine && able(p1[pi])) ++num_partic;
    }
    const bool exp_all = peer && peer->has_item("EXPALL"_h);
    bool share[kMaxSideParty] = {};
    int sharers = 0;
    for (int i = 0; i < mine && !exp_all; ++i) {
      if (!able(p1[i])) continue;
      share[i] = data->item_hash(p1[i].item) == "EXPSHARE"_h || initial_items[0][i] == "EXPSHARE"_h;
      sharers += share[i];
    }
    if (num_partic > 0 || sharers > 0 || exp_all) {
      for (int i = 0; i < mine; ++i) {
        if (!able(p1[i]) || !(b.has_participant(i) || share[i])) continue;
        gain_evs_one(i, b);
        gain_exp_one(i, b, num_partic, share, sharers, exp_all);
      }
      bool told = false;
      for (int i = 0; i < mine && exp_all; ++i) {
        if (!able(p1[i]) || b.has_participant(i)) continue;
        if (!told) display("Your party Pokémon in waiting also got Exp. Points!");
        told = true;
        gain_evs_one(i, b);
        gain_exp_one(i, b, num_partic, share, sharers, exp_all, false);
      }
    }
    b.participant_count = 0;
  }
}

// pbGainEVsOne
void Battle::gain_evs_one(int idx_party, Battler& defeated) {
  Pokemon& pkmn = party[0][idx_party];
  mon::Species s;
  mon::compose(*data, defeated.pokemon->body, defeated.pokemon->head, &s);
  int total = 0;
  for (int k = 0; k < mon::kStatCount; ++k) total += pkmn.ev[k];
  int evs[mon::kStatCount];
  for (int k = 0; k < mon::kStatCount; ++k) evs[k] = s.evs[k];
  if (!item_ev_gain(data->item_hash(pkmn.item), evs)) item_ev_gain(initial_items[0][idx_party], evs);
  if (pkmn.ball == mon::kVirusBall)  // Pokérus, cured or not
    for (int& e : evs) e *= 2;
  for (int k = 0; k < mon::kStatCount; ++k) {
    int gain = evs[k];
    if (gain > kEvStatLimit - pkmn.ev[k]) gain = kEvStatLimit - pkmn.ev[k];
    if (gain > kEvLimit - total) gain = kEvLimit - total;
    if (gain < 0) gain = 0;
    pkmn.ev[k] = static_cast<uint8_t>(pkmn.ev[k] + gain);
    total += gain;
  }
}

// pbGainExpOne (SPLIT_EXP_BETWEEN_GAINERS and SCALED_EXP_FORMULA are on in gen 5)
void Battle::gain_exp_one(int idx_party, Battler& defeated, int num_partic, const bool exp_share[kMaxSideParty], int sharers,
                          bool exp_all, bool show_message) {
  Pokemon& pkmn = party[0][idx_party];
  mon::Species sp;
  mon::compose(*data, pkmn.body, pkmn.head, &sp);
  const uint32_t max_exp = data->min_exp(sp.growth, data->max_level());
  if (pkmn.exp >= max_exp) {
    mon::calc_stats(*data, sp, &pkmn);
    return;
  }
  mon::Species ds;
  mon::compose(*data, defeated.pokemon->body, defeated.pokemon->head, &ds);
  const int level = defeated.level;
  const int a = level * ds.base_exp;
  const bool partic = defeated.has_participant(idx_party), share = exp_share[idx_party];
  int exp = 0;
  if (sharers > 0 && (partic || share)) {
    if (num_partic == 0) {
      exp = a / sharers;
    } else {
      if (partic) exp = a / (2 * num_partic);
      if (share) exp += a / (2 * sharers);
    }
  } else if (partic) {
    exp = a / num_partic;
  } else if (exp_all) {
    exp = a / 2;
  }
  if (exp <= 0) return;
  if (trainer_battle()) exp = static_cast<int>(std::floor(exp * 1.5));
  exp /= 5;
  double adjust = (2 * level + 10.0) / (pkmn.level + level + 10.0);
  adjust = std::sqrt(std::pow(adjust, 5));
  exp = static_cast<int>(std::floor(exp * adjust));
  if (partic || share) exp += 1;
  const bool outsider = pkmn.owner_id != player_id || (pkmn.fused() && pkmn.body == pkmn.head);
  if (outsider) exp = static_cast<int>(std::floor(exp * 1.5));
  int boosted = item_exp_gain(data->item_hash(pkmn.item), exp);
  if (boosted < 0) boosted = item_exp_gain(initial_items[0][idx_party], exp);
  if (boosted >= 0) exp = boosted;
  // IF 6.9: at or over the badge level cap a Pokémon gains 60% (the "level caps"
  // challenge option, which makes it 0, isn't offered; hard mode's 1.1x cap neither).
  const int cap = data->level_cap(badge_count);
  if (cap > 0 && pkmn.level >= cap) exp = static_cast<int>(std::floor(exp * 0.6));
  uint32_t exp_final = pkmn.exp + static_cast<uint32_t>(exp);
  if (exp_final > max_exp) exp_final = max_exp;
  const int gained = static_cast<int>(exp_final - pkmn.exp);
  if (gained <= 0) return;
  char name[kNameBytes];
  std::snprintf(name, sizeof name, "%s", mon_name(pkmn));
  if (show_message)
    displayf(outsider ? "{1} got a boosted {2} Exp. Points!" : "{1} got {2} Exp. Points!", name, itoa(gained));
  int cur = pkmn.level;
  const int new_level = data->level_for_exp(sp.growth, exp_final);
  Battler* battler = find_battler(idx_party, 0);
  for (;;) {
    const uint32_t level_max = data->min_exp(sp.growth, cur + 1);
    pkmn.exp = level_max < exp_final ? level_max : exp_final;
    // exp_gained_since_fused += expGained, inside the level-up loop as in
    // upstream, so a fusion that levels up banks the gain once per level.
    if (pkmn.fused()) {
      pkmn.body_exp += static_cast<uint32_t>(gained);
      pkmn.head_exp += static_cast<uint32_t>(gained);
    }
    ++cur;
    if (cur > new_level) {
      pkmn.level = static_cast<uint8_t>(new_level);
      mon::calc_stats(*data, sp, &pkmn);
      if (battler) battler->update(false);
      break;
    }
    pkmn.level = static_cast<uint8_t>(cur);
    if (battler && battler->pokemon) {
      // Pokemon#changeHappiness("levelup")
      int gain = pkmn.happiness < 100 ? 5 : pkmn.happiness < 200 ? 4 : 3;
      if (pkmn.obtain_map == map_id) ++gain;
      const int h = pkmn.happiness + gain;
      pkmn.happiness = static_cast<uint8_t>(h > 255 ? 255 : h);
    }
    mon::calc_stats(*data, sp, &pkmn);
    if (battler) battler->update(false);
    if (battler) common_animation("LevelUp", battler);
    displayf("{1} grew to Lv. {2}!", name, itoa(cur));
    scene->level_up(pkmn, cur);
    const int n = mon::learnset_size(sp);
    for (int i = 0; i < n; ++i) {
      const mon::LevelMove lm = mon::learnset_move(sp, i);
      if (lm.level == cur) learn_move(idx_party, lm.move);
    }
  }
}

// pbLearnMove
void Battle::learn_move(int idx_party, uint16_t new_move) {
  Pokemon& pkmn = party[0][idx_party];
  char name[kNameBytes];
  std::snprintf(name, sizeof name, "%s", mon_name(pkmn));
  Battler* battler = find_battler(idx_party, 0);
  MoveInfo mi;
  if (!data->move(new_move, &mi)) return;
  int count = 0;
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    if (pkmn.moves[i] == new_move) return;
    if (pkmn.moves[i] != kNone16) ++count;
  }
  if (count < mon::kMaxMoves) {
    pkmn.moves[count] = new_move;
    pkmn.pp[count] = mi.pp;
    pkmn.pp_ups[count] = 0;
    displayf("{1} learned {2}!", name, mi.name);
    if (battler && battler->move_count < 4) {
      make_move(battler->moves[battler->move_count], new_move, mi.pp, count);
      ++battler->move_count;
    }
    return;
  }
  for (;;) {
    displayf("{1} wants to learn {2}, but it already knows {3} moves.", name, mi.name, to_word(count));
    char q[kMsgBytes];
    format(q, sizeof q, "Forget a move to learn {1}?", mi.name);
    if (display_confirm(q)) {
      display("Which move should be forgotten?");
      const int forget = scene->forget_move(pkmn, new_move);
      if (forget >= 0 && forget < mon::kMaxMoves) {
        const char* old_name = move_name(pkmn.moves[forget]);
        mon::add_learned_move(&pkmn, pkmn.moves[forget]);
        pkmn.moves[forget] = new_move;
        pkmn.pp[forget] = mi.pp;
        pkmn.pp_ups[forget] = 0;
        if (battler) {
          // Upstream gives the battler a new move object; a choice made this
          // round still holds the old one and uses it.
          Choice& ch = choices[battler->index];
          if (ch.move == &battler->moves[forget]) {
            replaced_moves[battler->index] = battler->moves[forget];
            replaced_moves[battler->index].real_slot = -1;  // its PP is no longer the Pokémon's
            ch.move = &replaced_moves[battler->index];
          }
          make_move(battler->moves[forget], new_move, mi.pp, forget);
        }
        display("1, 2, and... ... ... Ta-da!");
        displayf("{1} forgot how to use {2}. And...", name, old_name);
        displayf("{1} learned {2}!", name, mi.name);
        return;
      }
    }
    format(q, sizeof q, "Give up on learning {1}?", mi.name);
    if (display_confirm(q)) {
      displayf("{1} did not learn {2}.", name, mi.name);
      return;
    }
  }
}

}  // namespace pif::battle
