// Running and catching: 008_Battle_Action_Running, the Poké Ball parts of
// 007_Battle_Action_UseItem / 010_Battle_Phase_Command, 001_PokeBattle_
// BattleCommon (pbThrowPokeBall, pbCaptureCalc) and 005_BallHandlers.
// The other battle items are in battle_items.cpp.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "battle/items.h"
#include "battle/battle_items.h"
#include "battle/abilities.h"
#include "battle/battle.h"
#include "core/symbol.h"

namespace pif::battle {

namespace {
bool starts_with_vowel(const char* s) {
  const char c = (s && *s >= 'A' && *s <= 'Z') ? static_cast<char>(*s - 'A' + 'a') : (s ? *s : 0);
  return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}
}  // namespace

// Lure (encounter type), Moon (family evolutions), Dream and the add-on
// balls of 052_AddOns are not in scope: the port cannot throw them.
bool is_poke_ball(uint32_t item) {
  const int i = ball_index(item);
  return i >= 0 && item != "LUREBALL"_h && item != "MOONBALL"_h;
}

// --- running (pbRun) ------------------------------------------------------------

int Battle::run(int idx, bool during_battle) {
  Battler& battler = battlers[idx];
  if (battler.opposes()) {
    if (trainer_battle()) return 0;
    choices[idx] = Choice{Choice::Run, 0, nullptr, -1, 0};
    return -1;
  }
  if (trainer_battle()) {
    if (display_confirm("Would you like to forfeit the match and quit now?")) {
      displayf("{1} forfeited the match!", player_name);
      decision = internal_battle ? 2 : 3;
      return 1;
    }
    return 0;
  }
  if (!can_run_flag) {
    display("You can't escape!");
    return 0;
  }
  if (!during_battle) {
    if (battler.has_type(T.GHOST)) {  // MORE_TYPE_EFFECTS (gen 5+)
      display("You got away safely!");
      decision = 3;
      return 1;
    }
    if (battler.ability_active() && ability_run_from_battle(battler)) {
      show_ability_splash(battler);
      hide_ability_splash(battler);
      display("You got away safely!");
      decision = 3;
      return 1;
    }
    if (battler.item_active() && item_run_from_battle(battler)) {
      displayf("{1} fled using its {2}!", battler.this_name(), battler.item_name());
      decision = 3;
      return 1;
    }
    if (battler.effects[Trapping] > 0 || battler.effects[MeanLook] >= 0 || battler.effects[Ingrain] ||
        field_effects[FairyLock] > 0) {
      display("You can't escape!");
      return 0;
    }
    for (Battler& b : battlers) {
      if (b.fainted() || !b.opposes(idx) || !b.ability_active()) continue;
      if (ability_trapping_target(b, battler)) {
        displayf("{1} prevents escape with {2}!", b.this_name(), b.ability_name());
        return 0;
      }
    }
  }
  // Unmodified Speed, not pbSpeed.
  if (!during_battle) ++run_command;
  const int speed_player = battler.speed;
  int speed_enemy = 1;
  for (Battler& b : battlers)
    if (!b.fainted() && b.opposes(idx) && b.speed > speed_enemy) speed_enemy = b.speed;
  int rate;
  if (speed_player > speed_enemy) {
    rate = 256;
  } else {
    rate = (speed_player * 128) / speed_enemy;
    rate += run_command * 30;
  }
  if (rate >= 256 || random(256) < rate) {  // pbAIRandom
    display("You got away safely!");
    decision = 3;
    return 1;
  }
  display("You couldn't get away!");
  return -1;
}

// --- the Bag command (pbItemMenu) ----------------------------------

bool Battle::item_menu(int idx, bool first_action) {
  if (!internal_battle && !items_forced) {
    display("Items can't be used here.");
    return false;
  }
  for (;;) {
    uint32_t item = 0;
    int target = -1;
    if (!scene->item_menu(*this, idx, &item, &target)) return false;
    if (battle_item_target(item) != ItemTarget::None) {
      const ItemTarget kind = battle_item_target(item);
      int member = battlers[idx].pokemon_index, move = -1;
      if (kind == ItemTarget::Pokemon || kind == ItemTarget::Move) {
        member = scene->choose_party_member(*this, "Use on which Pokémon?");
        if (member < 0 || member >= party_size(idx)) continue;
      }
      if (kind == ItemTarget::Move) {
        const Pokemon& p = party_of(idx)[member];
        const char* names[mon::kMaxMoves];
        int n = 0;
        while (n < mon::kMaxMoves && p.moves[n] != kNone16) {
          names[n] = move_name(p.moves[n]);
          ++n;
        }
        move = n > 0 ? scene->choose("Restore which move?", names, n, n) : n;
        if (move < 0 || move >= n) continue;
      }
      if (!can_use_item(item, idx, member, move, true)) continue;
      choices[idx] = Choice{Choice::UseItem, member, nullptr, move, 0, item};
      if (peer && !battle_item_kept(item)) peer->consume_item(item);
      return true;
    }
    if (!is_poke_ball(item) || target < 0 || target >= kMaxBattlers) continue;
    Battler& b = battlers[target];
    if (!b.pokemon) continue;
    // ItemHandlers::CanUseInBattle for Poké Balls
    if (peer && peer->storage_full()) {
      display("There is no room left in the PC!");
      continue;
    }
    if (!first_action) {
      display("It's impossible to aim without being focused!");
      continue;
    }
    if (b.semi_invulnerable()) {
      display("It's no good! It's impossible to aim at a Pokémon that's not in sight!");
      continue;
    }
    int foes = 0;
    for (Battler& o : battlers)
      if (!o.fainted() && o.pokemon && opposes(o.index, idx)) ++foes;
    if (foes > 1) {
      display(foes == 2 ? "It's no good! It's impossible to aim when there are two Pokémon!"
                        : "It's no good! It's impossible to aim when there are more than one Pokémon!");
      continue;
    }
    // pbRegisterItem: the ball leaves the Bag now and comes back if the choice
    // is cancelled.
    choices[idx] = Choice{Choice::UseItem, target, nullptr, -1, 0, item};
    if (peer) peer->consume_item(item);
    return true;
  }
}

void Battle::return_unused_item(int idx) {
  if (choices[idx].kind != Choice::UseItem || !choices[idx].item) return;
  if (battle_item_kept(choices[idx].item)) return;
  if (owned_by_player(idx)) {
    if (peer) peer->return_item(choices[idx].item);
  } else if (const int team = owner_index(idx); opposes(idx) && foe_item_count[team] < kMaxFoeItems) {
    foe_items[team][foe_item_count[team]++] = choices[idx].item;
  }
}

// pbAttackPhaseItems
void Battle::attack_phase_items() {
  Battler* prio[kMaxBattlers];
  const int n = priority(prio);
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    Choice& ch = choices[b.index];
    if (ch.kind != Choice::UseItem || b.fainted()) continue;
    b.last_move_failed = false;
    if (!ch.item) continue;
    if (is_poke_ball(ch.item)) {
      const int target = ch.index < 0 ? b.index : ch.index;  // pbUsePokeBallInBattle
      const uint32_t ball = ch.item;
      ch.item = 0;
      throw_poke_ball(target, ball);
    } else {
      use_item(b, ch);
    }
    if (decision > 0) return;
  }
}

// --- pbThrowPokeBall ---------------------------------------------------------------

void Battle::throw_poke_ball(int idx, uint32_t ball) {
  Battler* battler = opposes(idx) ? &battlers[idx] : battlers[idx].direct_opposing(true);
  if (battler->fainted()) {
    for (Battler& b : battlers) {
      if (&b == battler || b.fainted() || !b.pokemon || opposes(b.index) != opposes(battler->index)) continue;
      battler = &b;
      break;
    }
  }
  const char* item_name = peer ? peer->item_name(ball) : "Poké Ball";
  const char* article = starts_with_vowel(item_name) ? "{1} threw an {2}!" : "{1} threw a {2}!";
  displayf(article, player_name, item_name);
  if (battler->fainted()) {
    display("But there was no target...");
    return;
  }
  if (trainer_battle()) {
    scene->throw_and_deflect(ball);
    display("The Trainer blocked your Poké Ball! Don't be a thief!");
    return;
  }
  Pokemon& pkmn = *battler->pokemon;
  critical_capture = false;
  const int shakes = capture_calc(pkmn, *battler, safari ? safari_catch_rate : -1, ball);
  scene->throw_ball(ball, shakes, critical_capture, battler->index);
  switch (shakes) {
    case 0: display("Oh no! The Pokémon broke free!"); return;
    case 1: display("Aww! It appeared to be caught!"); return;
    case 2: display("Aargh! Almost had it!"); return;
    case 3: display("Gah! It was so close, too!"); return;
    default: break;
  }
  if (caught_count >= kMaxParty) return;
  // The caught Pokémon leaves the wild party (pbRemoveFromParty); the battler
  // keeps pointing at it for the EXP below, as upstream keeps the object.
  Pokemon& caught = caught_mons[caught_count++];
  caught = pkmn;
  pkmn = Pokemon{};
  battler->pokemon = &caught;
  displayf("Gotcha! {1} was caught!", mon_name(caught));
  scene->throw_success();
  battler->captured = true;  // GAIN_EXP_FOR_CAPTURE (gen 5+)
  if (!safari) gain_exp();
  battler->captured = false;
  battler->reset();
  if (all_fainted(battler->index)) decision = trainer_battle() ? 1 : 4;
  // BallHandlers.onCatch
  if (ball == "HEALBALL"_h) {
    caught.hp = caught.stats[mon::kHp];
    caught.status = Status::None;
    caught.status_count = 0;
    for (int m = 0; m < mon::kMaxMoves; ++m) {
      if (caught.moves[m] == mon::kNone16) continue;
      mon::MoveInfo mi;
      if (data->move(caught.moves[m], &mi)) caught.pp[m] = static_cast<uint8_t>(mi.pp * (5 + caught.pp_ups[m]) / 5);
    }
  } else if (ball == "FRIENDBALL"_h) {
    caught.happiness = 200;
  } else if (ball == "GENDERBALL"_h) {
    if (caught.gender < 2) caught.gender ^= 1;
  } else if (ball == "ABILITYBALL"_h) {
    mon::set_last_hidden_ability(*data, &caught);
  } else if (ball == "SHINYBALL"_h) {
    caught.shiny = 1;
  } else if (ball == "PERFECTBALL"_h) {
    static constexpr int kOrder[] = {mon::kAtk, mon::kSpAtk, mon::kSpDef, mon::kSpeed, mon::kDef, mon::kHp};
    const int first = random(6), second = random(6);
    caught.iv[kOrder[first]] = caught.iv[kOrder[second]] = 31;
  }  // the Virus Ball (Pokérus) works through Pokemon::ball; the Boost Ball has no effect in the game either
  caught.ball = static_cast<uint8_t>(ball_index(ball));
  // pbOnLeavingBattle
  if (caught.hp > caught.stats[mon::kHp]) caught.hp = caught.stats[mon::kHp];
  scene->hide_capture_ball(idx);
}

// pbCaptureCalc: 4 = caught.
int Battle::capture_calc(const Pokemon& pkmn, Battler& battler, int catch_rate_in, uint32_t ball) {
  mon::Species s;
  mon::compose(*data, pkmn.body, pkmn.head, &s);
  double catch_rate = catch_rate_in >= 0 ? catch_rate_in : s.catch_rate;
  catch_rate = modify_catch_rate(ball, catch_rate, battler, s);
  const int a = battler.totalhp;
  const int b = battler.hp;
  double xf = ((3 * a - 2 * b) * catch_rate) / (3 * a);
  if (battler.status == Status::Sleep || battler.status == Status::Frozen) xf *= 2.5;
  else if (battler.status != Status::None) xf *= 1.5;
  int x = static_cast<int>(std::floor(xf));
  if (x < 1) x = 1;
  if (x >= 255 || ball == "MASTERBALL"_h) return 4;
  const int y = static_cast<int>(std::floor(65536 / std::pow(255.0 / x, 0.1875)));
  // The game makes the last ball in the Bag likelier to be a critical capture.
  const bool last_ball = peer ? !peer->has_item(ball) : false;
  // IF 6.9: on the last ball a critical capture has a flat x*6/12 chance and
  // always succeeds (it no longer depends on the Pokédex or a shake roll).
  if (last_ball) {
    const int c = x * 6 / 12;
    if ((c > 0 && random(256) < c) || pkmn.shiny) {
      critical_capture = true;
      return 4;
    }
  }
  int shakes = 0;
  for (int i = 0; i < 4; ++i) {
    if (shakes < i) break;
    if (random(65536) < y) ++shakes;
  }
  return shakes;
}

// BallHandlers::ModifyCatchRate (NEW_POKE_BALL_CATCH_RATES is off in gen 5).
double Battle::modify_catch_rate(uint32_t ball, double rate, Battler& battler, const mon::Species& s) {
  switch (ball) {
    case "GREATBALL"_h: case "SAFARIBALL"_h: case "SPORTBALL"_h: return rate * 1.5;
    case "ULTRABALL"_h: return rate * 2;
    case "NETBALL"_h:
      if (battler.has_type(T.BUG) || battler.has_type(T.WATER)) rate *= 3;
      return rate;
    case "DIVEBALL"_h:
      if (environment == Environment::Underwater) rate *= 3.5;
      return rate;
    case "NESTBALL"_h:
      if (battler.level <= 30) rate *= std::max((41 - battler.level) / 10.0, 1.0);
      return rate;
    case "REPEATBALL"_h:
      if (peer && peer->owned(battler.species)) rate *= 3;
      return rate;
    case "TIMERBALL"_h: return rate * std::min(1 + (0.3 * turn_count), 4.0);
    case "DUSKBALL"_h:
      if (time_of_day == 2) rate *= 3.5;
      return rate;
    case "QUICKBALL"_h:
      if (turn_count == 0) rate *= 5;
      return rate;
    case "FASTBALL"_h:
      if (s.base[mon::kSpeed] >= 100) rate *= 4;
      return std::min(rate, 255.0);
    case "TRADEBALL"_h: return std::floor(rate * 0.8 * 10) / 10;
    case "ABILITYBALL"_h: return std::floor(rate * 0.6 * 10) / 10;
    case "VIRUSBALL"_h: return std::floor(rate * 0.4 * 10) / 10;
    case "SHINYBALL"_h: return std::floor(rate * 0.2 * 10) / 10;
    case "PERFECTBALL"_h: return std::floor(rate * 0.1 * 10) / 10;
    case "LEVELBALL"_h: {
      int maxlevel = 0;
      for (Battler& b : battlers)
        if (!b.fainted() && b.pokemon && !opposes(b.index) && b.level > maxlevel) maxlevel = b.level;
      if (maxlevel >= battler.level * 4) rate *= 8;
      else if (maxlevel >= battler.level * 2) rate *= 4;
      else if (maxlevel > battler.level) rate *= 2;
      return std::min(rate, 255.0);
    }
    case "HEAVYBALL"_h: {
      if (rate == 0) return 0;
      const int w = battler.pb_weight();
      if (w >= 4096) rate += 40;
      else if (w >= 3072) rate += 30;
      else if (w >= 2048) rate += 20;
      else rate -= 20;
      rate = std::max(rate, 1.0);
      return std::min(rate, 255.0);
    }
    case "LOVEBALL"_h:
      for (Battler& b : battlers) {
        if (b.fainted() || !b.pokemon || opposes(b.index)) continue;
        if (b.species != battler.species) continue;
        if (b.gender == battler.gender || b.gender == 2 || battler.gender == 2) continue;
        rate *= 8;
        break;
      }
      return std::min(rate, 255.0);
    default: return rate;
  }
}

}  // namespace pif::battle

namespace pif::battle {

// pbRecordAndStoreCaughtPokemon with IF's promptCaughtPokemonAction. IF
// asks for no nickname after a catch (its override never calls
// PokeBattle_BattleCommon#pbStorePokemon, which would); we do, at the point
// pbNicknameAndStore does for gifts (D-073). A party with
// room takes the catch silently. A full party gets "Your team is full!":
// "Add to your party" picks a member to send to the PC (cancelling asks
// again); "Store to PC" (also B) stores the catch with upstream's messages.
void Battle::record_and_store_caught() {
  for (int i = 0; i < caught_count; ++i) {
    Pokemon& pkmn = caught_mons[i];
    const uint32_t species = pkmn.species_id(data->nb_pokemon());
    if (peer) peer->set_seen(species);
    if (peer && !peer->owned(species)) {
      peer->set_owned(species);
      if (peer->has_pokedex()) {
        displayf("{1}'s data was added to the Pokédex.", mon_name(pkmn));
        if (scene) scene->dex_entry(pkmn);
      }
    }
    if (!peer) continue;
    mon::Species sp;
    char nick[mon::kNicknameBytes] = {};
    if (scene && mon::compose(*data, pkmn.body, pkmn.head, &sp) && scene->nickname(pkmn, sp.name, nick, sizeof nick))
      mon::set_nickname(&pkmn, sp, nick);
    bool swapped = false;
    if (peer->party_size() >= kMaxParty && scene && peer->keep_or_release()) {
      char free_it[48];
      std::snprintf(free_it, sizeof free_it, "Release this %s", mon_name(pkmn));
      const char* const options[2] = {"Release a party member", free_it};
      while (!swapped) {
        if (scene->choose("Your team is full!", options, 2, 1) != 0) break;
        const int idx = scene->choose_party_member(*this, "Choose a Pokémon to release.");
        if (idx >= 0) swapped = peer->release_for(idx, pkmn);
      }
      continue;
    }
    if (peer->party_size() >= kMaxParty && !peer->storage_full() && scene) {
      static const char* const kOptions[2] = {"Add to your party", "Store to PC"};
      while (!swapped) {
        if (scene->choose("Your team is full!", kOptions, 2, 1) != 0) break;
        const int idx = scene->choose_party_member(*this, "Choose a Pokémon to send to the PC.");
        if (idx >= 0) swapped = peer->swap_into_party(idx, pkmn);
      }
    }
    if (swapped) continue;
    const int box = peer->store_pokemon(pkmn);
    if (box >= 0) {
      displayf("{1} was transferred to someone's PC.", mon_name(pkmn));
      char n[16];
      std::snprintf(n, sizeof n, "Box %d", box + 1);
      displayf("It was stored in box \"{1}.\"", n);
    }
  }
  caught_count = 0;
}

}  // namespace pif::battle
