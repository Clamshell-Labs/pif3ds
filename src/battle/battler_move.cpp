// PokeBattle_Battler move use: 007_Battler_UseMove, 008_Battler_UseMove_Targeting,
// 009_Battler_UseMove_SuccessChecks and 010_Battler_UseMove_TriggerEffects,
// Disobedience and the Battle Arena/Palace hooks are out of scope.
#include <algorithm>
#include <cstring>

#include "battle/items.h"
#include "battle/abilities.h"
#include "battle/battle.h"
#include "battle/move.h"

namespace pif::battle {

namespace {
bool is_type(int t, int want) { return want >= 0 && t == want; }
}  // namespace

// --- 007 ------------------------------------------------------------------------

// pbProcessTurn
bool Battler::process_turn(bool try_flee) {
  if (fainted()) return false;
  Choice& choice = battle->choices[index];
  if (try_flee && battle->foe_flees && battle->wild && (index & 1) && battle->can_run(index)) {
    begin_turn();
    battle->displayf("{1} fled from battle!", this_name());
    battle->decision = 3;
    end_turn();
    return true;
  }
  if (choice.kind == Choice::Shift) {
    const int other = battle->side_size[index & 1] == 3 ? 2 + (index & 1) : index ^ 2;
    battle->swap_battlers(index, other);
    battle->displayf(battle->side_size[index & 1] == 2 ? "{1} moved across!" : "{1} moved to the center!", this_name());
    begin_turn();
    cancel_moves();
    last_round_moved = battle->turn_count;
    return true;
  }
  if (choice.kind != Choice::UseMove) {
    begin_turn();
    end_turn();
    return false;
  }
  if (effects[Pursuit]) {
    effects[Pursuit] = 0;
    cancel_moves();
    end_turn();
    battle->judge();
    return false;
  }
  use_move(choice, choice.move == &battle->struggle);
  battle->judge();
  return true;
}

// pbBeginTurn
void Battler::begin_turn() {
  effects[BeakBlast] = 0;
  effects[DestinyBondPrevious] = effects[DestinyBond];
  effects[DestinyBond] = 0;
  effects[Grudge] = 0;
  effects[MoveNext] = 0;
  effects[Quash] = 0;
  if (effects[Encore] > 0 && encored_move_index() < 0) {
    effects[Encore] = 0;
    effects[EncoreMove] = -1;
  }
}

// pbCancelMoves
void Battler::cancel_moves(bool full) {
  if (effects[Outrage] == 1 && can_confuse_self(false) && !full) {
    char msg[kMsgBytes];
    format(msg, sizeof(msg), "{1} became confused due to fatigue!", this_name());
    confuse(msg);
  }
  effects[TwoTurnAttack] = -1;
  effects[Rollout] = 0;
  effects[Outrage] = 0;
  effects[Uproar] = 0;
  effects[Bide] = 0;
  current_move = -1;
  effects[FuryCutter] = 0;
}

// pbEndTurn
void Battler::end_turn() {
  last_round_moved = battle->turn_count;
  if (effects[ChoiceBand] < 0 && has_active_item_any({"CHOICEBAND"_h, "CHOICESPECS"_h, "CHOICESCARF"_h})) {
    if (last_move_used >= 0 && has_move(last_move_used))
      effects[ChoiceBand] = last_move_used;
    else if (last_regular_move_used >= 0 && has_move(last_regular_move_used))
      effects[ChoiceBand] = last_regular_move_used;
  }
  effects[BeakBlast] = 0;
  if (effects[Charge] == 1) effects[Charge] = 0;
  effects[GemConsumed] = -1;
  effects[ShellTrap] = 0;
  for (Battler& b : battle->battlers)
    if (b.pokemon && !b.fainted()) b.continual_ability_checks();
}

// pbConfusionDamage
void Battler::confusion_damage(const char* msg) {
  damage_state.reset();
  damage_state.initial_hp = hp;
  Move cm;
  cm.confusion = true;
  cm.info.power = 40;
  cm.info.category = kPhysical;
  cm.info.type = kNoType;
  cm.info.accuracy = 100;
  cm.calc_type = mv::calc_type(cm, *this);
  damage_state.type_mod = mv::calc_type_mod(cm, cm.calc_type, *this, *this);
  mv::check_damage_absorption(cm, *this, *this);
  mv::calc_damage(cm, *this, *this);
  mv::reduce_damage(cm, *this, *this);
  set_hp(hp - damage_state.hp_lost);
  TargetList self;
  self.push(this);
  mv::animate_hit_and_hp_lost(cm, *this, self);
  battle->display(msg);
  mv::record_damage_lost(cm, *this, *this);
  mv::endure_ko_message(cm, *this);
  if (fainted()) faint();
  item_hp_heal_check();
}

// pbUseMoveSimple: a called move (Copycat, Future Sight, Mirror Move...).
void Battler::use_move_simple(int move_id, int target, int idx_move, bool special) {
  Choice choice;
  choice.kind = Choice::UseMove;
  choice.index = idx_move;
  Move called;
  if (idx_move >= 0) {
    choice.move = &moves[idx_move];
  } else {
    battle->make_move(called, static_cast<uint16_t>(move_id), -1, -1);
    called.pp = -1;
    choice.move = &called;
  }
  choice.target = target;
  use_move(choice, special);
}

// pbUseMove
void Battler::use_move(Choice& choice, bool special_usage) {
  const bool skip_accuracy = special_usage && choice.move != &battle->struggle;
  begin_turn();
  if (using_multi_turn_attack()) {
    Move& multi = multi_turn_move;  // a fresh move object, as upstream
    battle->make_move(multi, static_cast<uint16_t>(current_move), 0, -1);
    multi.pp = multi.info.pp;
    choice.move = &multi;
    special_usage = true;
  } else if (effects[Encore] > 0 && choice.index >= 0 && battle->can_show_commands(index)) {
    const int enc = encored_move_index();
    if (enc >= 0 && battle->can_choose_move(index, enc, false)) {
      if (choice.index != enc) {
        choice.index = enc;
        choice.move = &moves[enc];
        choice.target = -1;
      }
    }
  }
  if (!choice.move) return;
  // Run a move from the moveset on a copy and write it back afterwards,
  // unless Mimic or Transform replaced the moveset meanwhile.
  struct WriteBack {
    Battler& b;
    Move* slot;
    int gen;
    ~WriteBack() {
      if (slot && b.moves_gen == gen && slot->id == b.exec_move.id) *slot = b.exec_move;
    }
  };
  Move* slot = (choice.move >= moves && choice.move < moves + 4) ? choice.move : nullptr;
  if (slot) {
    exec_move = *slot;
    exec_slot = static_cast<int>(slot - moves);
    exec_gen = moves_gen;
  }
  WriteBack write_back{*this, slot, moves_gen};
  Move& move = slot ? exec_move : *choice.move;
  last_move_failed = false;
  if (!try_use_move(choice, move, special_usage, skip_accuracy)) {
    last_move_used = -1;
    last_move_used_type = -1;
    if (!special_usage) {
      last_regular_move_used = -1;
      last_regular_move_target = -1;
    }
    battle->gain_exp();
    cancel_moves();
    end_turn();
    return;
  }
  if (!special_usage) {
    if (!reduce_pp(move)) {
      battle->displayf("{1} used {2}!", this_name(), move.info.name);
      battle->display("But there was no PP left for the move!");
      last_move_used = -1;
      last_move_used_type = -1;
      last_regular_move_used = -1;
      last_regular_move_target = -1;
      last_move_failed = true;
      cancel_moves();
      end_turn();
      return;
    }
  }
  if (ability == "STANCECHANGE"_h) {
    if (mv::damaging(move)) stance_change(true);
    else if (move.code == 0x14B) stance_change(false);  // King's Shield
  }
  move.calc_type = mv::calc_type(move, *this);
  battle->mold_breaker = has_mold_breaker();
  if (mv::is_charging_turn(move, *this)) {
    effects[TwoTurnAttack] = move.id;
    current_move = move.id;
  } else {
    effects[TwoTurnAttack] = -1;
  }
  mv::change_usage_counters(move, *this, special_usage);
  if (has_active_item("METRONOME"_h) && !mv::calls_another(move)) {
    if (last_move_used == move.id && !last_move_failed)
      ++effects[Metronome];
    else
      effects[Metronome] = 0;
  }
  last_move_used = move.id;
  last_move_used_type = move.calc_type;
  if (!special_usage) {
    last_regular_move_used = move.id;
    last_regular_move_target = choice.target;
    bool seen = false;
    for (int i = 0; i < moves_used_count; ++i) seen |= moves_used[i] == move.id;
    if (!seen && moves_used_count < 8) moves_used[moves_used_count++] = move.id;
  }
  battle->last_move_used = move.id;
  battle->last_move_user = index;
  // pbFindUser / pbChangeUser: Snatch
  Battler* snatcher = nullptr;
  move.snatched = false;
  if (move.flag('d')) {
    int strength = 100;
    for (Battler& b : battle->battlers) {
      if (b.fainted() || b.effects[Snatch] == 0 || b.effects[Snatch] >= strength || b.effects[SkyDrop] >= 0) continue;
      snatcher = &b;
      strength = b.effects[Snatch];
    }
  }
  if (snatcher) {
    snatcher->effects[Snatch] = 0;
    move.snatched = true;
    battle->mold_breaker = snatcher->has_mold_breaker();
    choice.target = -1;
  }
  Battler& user = snatcher ? *snatcher : *this;
  TargetList targets;
  find_targets(move, user, targets, choice.target);
  change_targets(move, user, targets);
  if (!special_usage) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.opposes(user.index) && b.has_active_ability("PRESSURE"_h)) user.reduce_pp(move);
    }
    if (target_affects_foe_side(mv::target(move, user))) {
      for (Battler& b : battle->battlers)
        if (b.pokemon && !b.fainted() && b.opposes(user.index) && b.has_active_ability("PRESSURE"_h))
          user.reduce_pp(move);
    }
  }
  Battler* blockers[kMaxBattlers];
  const int nb = battle->priority(blockers, true);
  for (int i = 0; i < nb; ++i) {
    Battler& b = *blockers[i];
    if (!b.ability_active() || !ability_blocks_move(b, user, targets)) continue;
    battle->displayf("{1} used {2}!", user.this_name(), move.info.name);
    battle->show_ability_splash(b);
    battle->displayf("{1} cannot use {2}!", user.this_name(), move.info.name);
    battle->hide_ability_splash(b);
    user.last_move_failed = true;
    cancel_moves();
    end_turn();
    return;
  }
  mv::display_use_message(move, *this);
  if (move.snatched) {
    last_move_failed = true;  // this battler's, not the snatcher's
    battle->displayf("{1} snatched {2}'s move!", user.this_name(), this_name(true));
  }
  if (mv::move_failed(move, user, targets)) {
    user.last_move_failed = true;
    cancel_moves();
    end_turn();
    return;
  }
  mv::on_start_use(move, user, targets);
  if (user.status == Status::Frozen && move.flag('g')) {
    user.cure_status(false);
    battle->displayf("{1} melted the ice!", user.this_name());
  }
  if (user.effects[Powder] && is_type(move.calc_type, battle->T.FIRE)) {
    battle->display("When the flame touched the powder on the Pokémon, it exploded!");
    user.last_move_failed = true;
    const Weather w = battle->pb_weather();
    if (w != Weather::Rain && w != Weather::HeavyRain && user.takes_indirect_damage()) {
      const int old_hp = user.hp;
      user.reduce_hp(ruby_round(user.totalhp / 4.0), false);
      if (user.fainted()) user.faint();
      battle->gain_exp();
      user.item_hp_heal_check();
      if (user.abilities_on_damage_taken(old_hp)) user.effects_on_switch_in(true);
    }
    cancel_moves();
    end_turn();
    return;
  }
  if (mv::damaging(move)) {
    const Weather w = battle->pb_weather();
    if (w == Weather::HeavyRain && is_type(move.calc_type, battle->T.FIRE)) {
      battle->display("The Fire-type attack fizzled out in the heavy rain!");
      user.last_move_failed = true;
      cancel_moves();
      end_turn();
      return;
    }
    if (w == Weather::HarshSun && is_type(move.calc_type, battle->T.WATER)) {
      battle->display("The Water-type attack evaporated in the harsh sunlight!");
      user.last_move_failed = true;
      cancel_moves();
      end_turn();
      return;
    }
  }
  if (user.has_active_ability("PROTEAN"_h) && !mv::calls_another(move) && !move.snatched) {
    if (user.has_other_type(move.calc_type) && !battle->type_pseudo(move.calc_type)) {
      battle->show_ability_splash(user);
      user.change_types_to(move.calc_type);
      battle->displayf("{1} transformed into the {2} type!", user.this_name(),
                       battle->data->type_name(static_cast<uint8_t>(move.calc_type)));
      battle->hide_ability_splash(user);
      if (move.code == 0x10D && targets.n == 0) {
        choice.target = -1;
        find_targets(move, user, targets, -1);
      }
    }
  }
  int real_num_hits = 0;
  Battler* coater = nullptr;  // who sends back a move without targets
  bool magic_bounce = false;
  if (targets.n == 0 && target_num_targets(mv::target(move, user)) > 0 && !mv::works_with_no_targets(move)) {
    battle->display("But there was no target...");
    user.last_move_failed = true;
  } else {
    user.initial_hp = user.hp;
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      b.damage_state.reset();
      b.damage_state.initial_hp = b.hp;
      if (!success_check_against_target(move, user, b)) b.damage_state.unaffected = true;
    }
    if (targets.n == 0 && move.flag('c')) {  // Magic Coat / Magic Bounce on moves with no targets
      Battler* prio[kMaxBattlers];
      const int n = battle->priority(prio, true);
      for (int i = 0; i < n && !coater; ++i) {
        Battler& b = *prio[i];
        if (b.fainted() || !b.opposes(user.index) || b.semi_invulnerable()) continue;
        if (b.effects[MagicCoat]) {
          coater = &b;
          b.effects[MagicCoat] = 0;
        } else if (b.has_active_ability("MAGICBOUNCE"_h) && !battle->mold_breaker && !b.effects[MagicBounce]) {
          coater = &b;
          magic_bounce = true;
          b.effects[MagicBounce] = 1;
        }
      }
    }
    const int num_hits = mv::num_hits(move, user, targets);
    for (int i = 0; i < num_hits && !coater; ++i) {
      const bool success = process_move_hit(move, user, targets, i, skip_accuracy);
      if (!success) {
        if (i == 0 && targets.n > 0) {
          bool has_failed = false;
          for (int k = 0; k < targets.n; ++k) {
            Battler& t = *targets.b[k];
            if (t.damage_state.protected_) continue;
            has_failed = t.damage_state.unaffected;
            if (!t.damage_state.unaffected) break;
          }
          user.last_move_failed = has_failed;
        }
        break;
      }
      ++real_num_hits;
      if (user.fainted()) break;
      if (user.status == Status::Sleep || user.status == Status::Frozen) break;
      bool any_alive = false;
      for (int k = 0; k < targets.n; ++k) any_alive |= !targets.b[k]->fainted();
      if (!any_alive) break;
    }
    if (num_hits > 1) {
      if (mv::damaging(move)) {
        for (int k = 0; k < targets.n; ++k) {
          Battler& b = *targets.b[k];
          if (b.damage_state.unaffected || b.damage_state.substitute) continue;
          mv::effectiveness_message(move, user, b, targets.n);
        }
      }
      if (real_num_hits == 1)
        battle->display("Hit 1 time!");
      else if (real_num_hits > 1)
        battle->displayf("Hit {1} times!", battle->itoa(real_num_hits));
    }
    for (int k = 0; k < targets.n; ++k) {  // Magic Coat's bouncing back
      Battler& b = *targets.b[k];
      if (b.fainted() || (!b.damage_state.magic_coat && !b.damage_state.magic_bounce)) continue;
      const bool ability = b.damage_state.magic_bounce;
      if (ability) battle->show_ability_splash(b);
      battle->displayf("{1} bounced the {2} back!", b.this_name(), move.info.name);
      if (ability) battle->hide_ability_splash(b);
      TargetList back;
      find_targets(move, b, back, user.index);
      change_targets(move, b, back);
      if (!process_move_hit(move, b, back, 0, false)) b.last_move_failed = true;
      for (int i = 0; i < targets.n; ++i)
        if (targets.b[i]->fainted()) targets.b[i]->faint();
      if (user.fainted()) user.faint();
    }
    if (coater && !coater->fainted()) {
      user.last_move_failed = true;
      if (magic_bounce) battle->show_ability_splash(*coater);
      battle->displayf("{1} bounced the {2} back!", coater->this_name(), move.info.name);
      if (magic_bounce) battle->hide_ability_splash(*coater);
      TargetList none;
      if (!process_move_hit(move, *coater, none, 0, false)) coater->last_move_failed = true;
      if (user.fainted()) user.faint();
    }
    for (int k = 0; k < targets.n; ++k) mv::effect_after_all_hits(move, user, *targets.b[k]);
    for (int k = 0; k < targets.n; ++k)
      if (targets.b[k]->fainted()) targets.b[k]->faint();
    if (user.fainted()) user.faint();
    effects_after_move(user, targets, move, real_num_hits);
  }
  battle->mold_breaker = false;
  battle->gain_exp();
  end_turn();
  // Instruct
  for (Battler& b : battle->battlers) {
    if (!b.pokemon || b.fainted() || !b.effects[Instruct] || b.last_move_used < 0) continue;
    b.effects[Instruct] = 0;
    int slot = -1;
    for (int i = 0; i < b.move_count; ++i)
      if (b.moves[i].id == b.last_move_used) slot = i;
    if (slot < 0) continue;
    const int old_last_round_moved = b.last_round_moved;
    battle->displayf("{1} used the move instructed by {2}!", b.this_name(), user.this_name(true));
    b.effects[Instructed] = 1;
    b.use_move_simple(b.last_move_used, b.last_regular_move_target, slot, false);
    b.effects[Instructed] = 0;
    b.last_round_moved = old_last_round_moved;
    battle->judge();
    if (battle->decision > 0) return;
  }
  // Dancer
  if (!effects[Dancer] && !user.last_move_failed && real_num_hits > 0 && !move.snatched &&
      !(coater && !magic_bounce) && battle->check_global_ability("DANCER"_h) && move.flag('o')) {
    Battler* prio[kMaxBattlers];
    const int n = battle->priority(prio, true);
    Battler* dancers[kMaxBattlers];
    int nd = 0;
    for (int i = 0; i < n; ++i)
      if (prio[i]->index != user.index && prio[i]->has_active_ability("DANCER"_h)) dancers[nd++] = prio[i];
    const int move_id = move.id;
    while (nd > 0) {
      Battler& next = *dancers[--nd];
      const int old_last_round_moved = next.last_round_moved;
      const int old_outrage = next.effects[Outrage];
      if (next.effects[Outrage] > 0) ++next.effects[Outrage];
      const int old_current_move = next.current_move;
      int pre_target = choice.target;
      if (next.opposes(user.index) || !next.opposes(pre_target)) pre_target = user.index;
      battle->show_ability_splash(next);
      battle->hide_ability_splash(next);
      next.effects[Dancer] = 1;
      next.use_move_simple(move_id, pre_target);
      next.effects[Dancer] = 0;
      next.last_round_moved = old_last_round_moved;
      next.effects[Outrage] = old_outrage;
      next.current_move = old_current_move;
      battle->judge();
      if (battle->decision > 0) return;
    }
  }
}

// --- 008 ------------------------------------------------------------------------

// pbFindTargets
void Battler::find_targets(Move& m, Battler& user, TargetList& targets, int pre_target) {
  targets.clear();
  Battler* pre = pre_target >= 0 ? &battle->battlers[pre_target] : nullptr;
  switch (mv::target(m, user)) {
    case Target::NearAlly:
      if (!add_target(targets, user, pre, m)) add_target_random(targets, user, true, m);
      break;
    case Target::UserOrNearAlly:
      if (!add_target(targets, user, pre, m, true, true)) add_target(targets, user, &user, m, true, true);
      break;
    case Target::UserAndAllies:
      add_target(targets, user, &user, m, true, true);
      for (Battler& b : battle->battlers)
        if (!b.fainted() && !b.opposes(user.index)) add_target(targets, user, &b, m, false, true);
      break;
    case Target::NearFoe:
    case Target::NearOther:
      if (!add_target(targets, user, pre, m))
        add_target_random(targets, user, pre_target >= 0 && !user.opposes(pre_target), m);
      break;
    case Target::RandomNearFoe:
      add_target_random(targets, user, false, m);
      break;
    case Target::AllNearFoes:
      for (Battler& b : battle->battlers)
        if (b.pokemon && !b.fainted() && b.opposes(user.index)) add_target(targets, user, &b, m);
      break;
    case Target::Foe:
    case Target::Other:
      if (!add_target(targets, user, pre, m, false))
        add_target_random(targets, user, pre_target >= 0 && !user.opposes(pre_target), m, false);
      break;
    case Target::AllFoes:
      for (Battler& b : battle->battlers)
        if (b.pokemon && !b.fainted() && b.opposes(user.index)) add_target(targets, user, &b, m, false);
      break;
    case Target::AllNearOthers:
      for (Battler& b : battle->battlers)
        if (b.pokemon && !b.fainted()) add_target(targets, user, &b, m);
      break;
    case Target::AllBattlers:
      for (Battler& b : battle->battlers)
        if (b.pokemon && !b.fainted()) add_target(targets, user, &b, m, false, true);
      break;
    default:
      mv::add_target(m, targets, user);
      break;
  }
}

// pbChangeTargets
void Battler::change_targets(Move& m, Battler& user, TargetList& targets) {
  if (battle->switching) return;
  if (mv::cannot_redirect(m)) return;
  const Target td = mv::target(m, user);
  if (!target_can_target_one_foe(td) || targets.n != 1) return;
  const bool near_only = td != Target::Foe && td != Target::Other;
  Battler* prio[kMaxBattlers];
  const int n = battle->priority(prio, true);
  // Spotlight, then Follow Me and Rage Powder: the lowest number wins.
  for (const Effect e : {Spotlight, FollowMe}) {
    Battler* drawn = nullptr;
    int strength = 100;
    for (int i = 0; i < n; ++i) {
      Battler& b = *prio[i];
      if (b.fainted() || b.effects[SkyDrop] >= 0) continue;
      if (e == FollowMe && b.effects[RagePowder] && !user.affected_by_powder()) continue;
      if (b.effects[e] == 0 || b.effects[e] >= strength) continue;
      if (!b.opposes(user.index) || (near_only && !b.near(user))) continue;
      drawn = &b;
      strength = b.effects[e];
    }
    if (!drawn) continue;
    targets.clear();
    add_target(targets, user, drawn, m, near_only);
    return;
  }
  struct Draw {
    uint32_t ability;
    int type;
  };
  const Draw draws[2] = {{"LIGHTNINGROD"_h, battle->T.ELECTRIC}, {"STORMDRAIN"_h, battle->T.WATER}};
  for (const Draw& d : draws) {
    if (m.calc_type != d.type || d.type < 0) continue;
    if (targets.b[0]->has_active_ability(d.ability)) continue;
    for (int i = 0; i < n; ++i) {
      Battler& b = *prio[i];
      if (b.index == user.index || b.index == targets.b[0]->index) continue;
      if (!b.has_active_ability(d.ability)) continue;
      if (near_only && !b.near(user)) continue;
      battle->show_ability_splash(b);
      targets.clear();
      add_target(targets, user, &b, m, near_only);
      battle->displayf("{1} took the attack!", b.this_name());
      battle->hide_ability_splash(b);
      break;
    }
  }
}

// pbAddTarget
bool Battler::add_target(TargetList& targets, Battler& user, Battler* target, Move& m, bool near_only,
                         bool allow_user) {
  if (!target || !target->pokemon || (target->fainted() && !mv::cannot_redirect(m))) return false;
  if (!(allow_user && &user == target) && near_only && !user.near(*target)) return false;
  if (targets.contains(target->index)) return true;
  targets.push(target);
  return true;
}

// pbAddTargetRandomAlly, pbAddTargetRandomFoe. Upstream's inner pbAddTarget
// calls lose near_only and always want a near one.
void Battler::add_target_random(TargetList& targets, Battler& user, bool ally, Move& m, bool) {
  Battler* near[kMaxBattlers];
  int n = 0;
  for (Battler& b : battle->battlers)
    if (!b.fainted() && b.index != user.index && b.opposes(user.index) != ally && user.near(b)) near[n++] = &b;
  if (n > 0) add_target(targets, user, near[battle->random(n)], m);
}

// --- 009 ------------------------------------------------------------------------

// pbCanChooseMove?
bool Battler::can_choose_move(const Move& cm, bool command_phase, bool show, bool special) {
  Move& m = const_cast<Move&>(cm);
  if (effects[DisableMove] == m.id && !special) {
    if (show) battle->displayf("{1}'s {2} is disabled!", this_name(), m.info.name);
    return false;
  }
  if (effects[HealBlock] > 0 && mv::healing(m)) {
    if (show) battle->displayf("{1} can't use {2} because of Heal Block!", this_name(), m.info.name);
    return false;
  }
  if (battle->field_effects[Gravity] > 0 && mv::unusable_in_gravity(m)) {
    if (show) battle->displayf("{1} can't use {2} because of gravity!", this_name(), m.info.name);
    return false;
  }
  if (effects[ThroatChop] > 0 && m.flag('k')) {
    if (show) battle->displayf("{1} can't use {2} because of Throat Chop!", this_name(), m.info.name);
    return false;
  }
  if (effects[ChoiceBand] >= 0) {
    if (has_active_item_any({"CHOICEBAND"_h, "CHOICESPECS"_h, "CHOICESCARF"_h}) && has_move(effects[ChoiceBand])) {
      if (m.id != effects[ChoiceBand]) {
        if (show)
          battle->displayf("{1} allows the use of only {2}!", item_name(), battle->move_name(effects[ChoiceBand]));
        return false;
      }
    } else {
      effects[ChoiceBand] = -1;
    }
  }
  if (effects[Taunt] > 0 && mv::status_move(m)) {
    if (show) battle->displayf("{1} can't use {2} after the taunt!", this_name(), m.info.name);
    return false;
  }
  if (effects[Torment] && !effects[Instructed] && last_move_used >= 0 && m.id == last_move_used &&
      m.id != battle->struggle.id) {
    if (show) battle->displayf("{1} can't use the same move twice in a row due to the torment!", this_name());
    return false;
  }
  for (const Battler& o : battle->battlers) {
    if (o.fainted() || !o.opposes(index) || !o.effects[Imprison] || !o.has_move(m.id)) continue;
    if (show) battle->displayf("{1} can't use its sealed {2}!", this_name(), m.info.name);
    return false;
  }
  if (command_phase && has_active_item("ASSAULTVEST"_h) && mv::status_move(m)) {
    if (show) battle->displayf("The effects of the {1} prevent status moves from being used!", item_name());
    return false;
  }
  return mv::can_choose(m, *this, command_phase, show);
}

// pbTryUseMove (pbObedienceCheck? passes: no traded Pokémon in scope)
bool Battler::try_use_move(Choice& choice, Move& m, bool special, bool skip_accuracy) {
  (void)choice;
  if (!can_choose_move(m, false, true, special)) {
    last_move_failed = true;
    return false;
  }
  if (effects[SkyDrop] >= 0) return false;
  if (effects[HyperBeam] > 0) {
    battle->displayf("{1} must recharge!", this_name());
    return false;
  }
  if (skip_accuracy) return true;
  if (status == Status::Sleep) {
    set_status_count(status_count - 1);
    if (status_count <= 0) {
      cure_status();
    } else {
      continue_status_message();
      if (!mv::usable_when_asleep(m)) {
        last_move_failed = true;
        return false;
      }
    }
  } else if (status == Status::Frozen) {
    if (!m.flag('g')) {
      if (battle->random(100) < 20) {
        cure_status();
      } else {
        continue_status_message();
        last_move_failed = true;
        return false;
      }
    }
  }
  if (has_active_ability("TRUANT"_h)) {
    effects[Truant] = !effects[Truant];
    if (!effects[Truant]) {
      battle->show_ability_splash(*this);
      battle->displayf("{1} is loafing around!", this_name());
      last_move_failed = true;
      battle->hide_ability_splash(*this);
      return false;
    }
  }
  if (effects[Flinch]) {
    battle->displayf("{1} flinched and couldn't move!", this_name());
    if (ability_active()) ability_on_flinch(*this);
    last_move_failed = true;
    return false;
  }
  if (effects[Confusion] > 0) {
    --effects[Confusion];
    if (effects[Confusion] <= 0) {
      cure_confusion();
      battle->displayf("{1} snapped out of its confusion.", this_name());
    } else {
      battle->common_animation("Confusion", this);
      battle->displayf("{1} is confused!", this_name());
      if (battle->random(100) < 50) {  // gen 5: 50%
        confusion_damage("It hurt itself in its confusion!");
        last_move_failed = true;
        return false;
      }
    }
  }
  if (status == Status::Paralysis) {
    if (battle->random(100) < 25) {
      continue_status_message();
      last_move_failed = true;
      return false;
    }
  }
  if (effects[Attract] >= 0) {
    battle->common_animation("Attract", this);
    battle->displayf("{1} is in love with {2}!", this_name(), battle->battlers[effects[Attract]].this_name(true));
    if (battle->random(100) < 50) {
      battle->displayf("{1} is immobilized by love!", this_name());
      last_move_failed = true;
      return false;
    }
  }
  return true;
}

// pbSuccessCheckAgainstTarget
bool Battler::success_check_against_target(Move& m, Battler& user, Battler& target) {
  const int type_mod = mv::calc_type_mod(m, m.calc_type, user, target);
  target.damage_state.type_mod = type_mod;
  if (user.effects[TwoTurnAttack] >= 0) return true;
  if (mv::fails_against_target(m, user, target)) return false;
  if (battle->terrain == Terrain::Psychic && target.affected_by_terrain() && target.opposes(user.index) &&
      battle->choices[user.index].priority > 0) {
    battle->displayf("{1} surrounds itself with psychic terrain!", target.this_name());
    return false;
  }
  const int side = target.own_side();
  if (battle->side_effects[side][CraftyShield] && user.index != target.index && mv::status_move(m) &&
      !target_targets_all(mv::target(m, user))) {
    battle->common_animation("CraftyShield", &target);
    battle->displayf("Crafty Shield protected {1}!", target.this_name(true));
    target.damage_state.protected_ = true;
    return false;
  }
  if (battle->side_effects[side][WideGuard] && user.index != target.index &&
      target_num_targets(mv::target(m, user)) > 1 && mv::damaging(m)) {
    battle->common_animation("WideGuard", &target);
    battle->displayf("Wide Guard protected {1}!", target.this_name(true));
    target.damage_state.protected_ = true;
    return false;
  }
  if (m.flag('b')) {
    if (battle->side_effects[side][QuickGuard] && battle->choices[user.index].priority > 0) {
      battle->common_animation("QuickGuard", &target);
      battle->displayf("Quick Guard protected {1}!", target.this_name(true));
      target.damage_state.protected_ = true;
      return false;
    }
    if (target.effects[Protect]) {
      battle->common_animation("Protect", &target);
      battle->displayf("{1} protected itself!", target.this_name());
      target.damage_state.protected_ = true;
      return false;
    }
    if (target.effects[KingsShield] && mv::damaging(m)) {
      battle->common_animation("KingsShield", &target);
      battle->displayf("{1} protected itself!", target.this_name());
      target.damage_state.protected_ = true;
      if (mv::contact(m, user) && user.affected_by_contact_effect())
        if (user.can_lower_stat_stage(kAtk)) user.lower_stat_stage(kAtk, 2, nullptr);
      return false;
    }
    if (target.effects[SpikyShield]) {
      battle->common_animation("SpikyShield", &target);
      battle->displayf("{1} protected itself!", target.this_name());
      target.damage_state.protected_ = true;
      if (mv::contact(m, user) && user.affected_by_contact_effect()) {
        user.reduce_hp(user.totalhp / 8, false);
        battle->displayf("{1} was hurt!", user.this_name());
        user.item_hp_heal_check();
      }
      return false;
    }
    if (target.effects[BanefulBunker]) {
      battle->common_animation("BanefulBunker", &target);
      battle->displayf("{1} protected itself!", target.this_name());
      target.damage_state.protected_ = true;
      if (mv::contact(m, user) && user.affected_by_contact_effect())
        if (user.can_poison(&target, false)) user.poison(&target);
      return false;
    }
    if (battle->side_effects[side][MatBlock] && mv::damaging(m)) {
      battle->displayf("{1} was blocked by the kicked-up mat!", m.info.name);
      target.damage_state.protected_ = true;
      return false;
    }
  }
  if (m.flag('c') && !target.semi_invulnerable() && target.opposes(user.index)) {
    if (target.effects[MagicCoat]) {
      target.damage_state.magic_coat = true;
      target.effects[MagicCoat] = 0;
      return false;
    }
    if (target.has_active_ability("MAGICBOUNCE"_h) && !battle->mold_breaker && !target.effects[MagicBounce]) {
      target.damage_state.magic_bounce = true;
      target.effects[MagicBounce] = 1;
      return false;
    }
  }
  if (mv::immunity_by_ability(m, user, target)) return false;
  if (mv::damaging_now(m, *battle) && type_mod == 0) {
    battle->displayf("It doesn't affect {1}...", target.this_name(true));
    return false;
  }
  if (mv::damaging(m) && is_type(m.calc_type, battle->T.GROUND) && target.airborne() && !mv::hits_flying(m)) {
    if (target.has_active_ability("LEVITATE"_h) && !battle->mold_breaker) {
      battle->show_ability_splash(target);
      battle->displayf("{1} avoided the attack!", target.this_name());
      battle->hide_ability_splash(target);
      return false;
    }
    if (target.has_active_item("AIRBALLOON"_h)) {
      battle->displayf("{1}'s {2} makes Ground moves miss!", target.this_name(), target.item_name());
      return false;
    }
    if (target.effects[MagnetRise] > 0) {
      battle->displayf("{1} makes Ground moves miss with Magnet Rise!", target.this_name());
      return false;
    }
    if (target.effects[Telekinesis] > 0) {
      battle->displayf("{1} makes Ground moves miss with Telekinesis!", target.this_name());
      return false;
    }
  }
  if (m.flag('l') && target.has_type(battle->T.GRASS)) {  // MORE_TYPE_EFFECTS; gen 5: no Overcoat
    battle->displayf("It doesn't affect {1}...", target.this_name(true));
    return false;
  }
  if (target.effects[Substitute] > 0 && mv::status_move(m) && !mv::ignores_substitute(m, &user) &&
      user.index != target.index) {
    battle->displayf("{1} avoided the attack!", target.this_name(true));
    return false;
  }
  return true;
}

// pbSuccessCheckPerHit
bool Battler::success_check_per_hit(Move& m, Battler& user, Battler& target, bool skip_accuracy) {
  if (user.effects[TwoTurnAttack] >= 0) return true;
  if (user.effects[LockOn] > 0 && user.effects[LockOnPos] == target.index) return true;
  if (mv::override_success_check_per_hit(m, user, target)) return true;
  bool miss = false;
  bool hits_invul = user.has_active_ability("NOGUARD"_h) || target.has_active_ability("NOGUARD"_h);
  if (battle->future_sight) hits_invul = true;
  if (m.code == 0x09C) hits_invul = true;
  if (!hits_invul) {
    if (target.effects[TwoTurnAttack] >= 0) {
      if (target.in_two_turn_attack({0x0C9, 0x0CC, 0x0CE})) {
        if (!mv::hits_flying(m)) miss = true;
      } else if (target.in_two_turn_attack({0x0CA})) {
        if (!mv::hits_digging(m)) miss = true;
      } else if (target.in_two_turn_attack({0x0CB})) {
        if (!mv::hits_diving(m)) miss = true;
      } else if (target.in_two_turn_attack({0x0CD, 0x14D})) {
        miss = true;
      }
    }
    if (target.effects[SkyDrop] >= 0 && target.effects[SkyDrop] != user.index && !mv::hits_flying(m)) miss = true;
  }
  if (user.has_active_item("MANKEYPAW"_h) && battle->random(2) == 1) miss = true;  // IF's own item
  if (!miss) {
    if (skip_accuracy) return true;
    if (mv::accuracy_check(m, user, target)) return true;
  }
  return false;
}

// pbMissMessage
void Battler::miss_message(Move& m, Battler& user, Battler& target) {
  if (target_num_targets(mv::target(m, user)) > 1)
    battle->displayf("{1} avoided the attack!", target.this_name());
  else if (target.effects[TwoTurnAttack] >= 0)
    battle->displayf("{1} avoided the attack!", target.this_name());
  else if (!mv::miss_message(m, user, target))
    battle->displayf("{1}'s attack missed!", user.this_name());
}

// pbProcessMoveHit
bool Battler::process_move_hit(Move& m, Battler& user, TargetList& targets, int hit_num, bool skip_accuracy) {
  if (user.fainted()) return false;
  mv::initial_effect(m, user, targets, hit_num);
  int num_targets = 0;
  for (int i = 0; i < targets.n; ++i) targets.b[i]->damage_state.reset_per_hit();
  if (user.effects[ParentalBond] > 0) --user.effects[ParentalBond];
  if (hit_num == 0 || mv::success_check_per_hit(m)) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.damage_state.unaffected) continue;
      if (success_check_per_hit(m, user, b, skip_accuracy)) {
        ++num_targets;
      } else {
        b.damage_state.missed = true;
        b.damage_state.unaffected = true;
      }
    }
    if (targets.n > 0 && num_targets == 0 && !mv::works_with_no_targets(m)) {
      for (int i = 0; i < targets.n; ++i) {
        Battler& b = *targets.b[i];
        if (!b.damage_state.missed || b.damage_state.magic_coat) continue;
        miss_message(m, user, b);
      }
      mv::crash_damage(m, user);
      user.item_hp_heal_check();
      cancel_moves();
      return false;
    }
  }
  const bool dmg = mv::damaging_now(m, *battle);
  if (dmg) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.damage_state.unaffected) continue;
      mv::check_damage_absorption(m, user, b);
      mv::calc_damage(m, user, b, targets.n);
      mv::reduce_damage(m, user, b);
    }
  }
  mv::show_animation(m, user, targets, hit_num);
  if (user.effects[GemConsumed] != -1 && hit_num == 0) {
    battle->common_animation("UseItem", &user);
    battle->displayf("The {1} strengthened {2}'s power!",
                     battle->item_name(static_cast<uint32_t>(user.effects[GemConsumed])), m.info.name);
  }
  for (int i = 0; i < targets.n; ++i)
    if (targets.b[i]->damage_state.missed) miss_message(m, user, *targets.b[i]);
  if (dmg) {
    for (int i = 0; i < targets.n; ++i)
      if (!targets.b[i]->damage_state.unaffected) mv::inflict_hp_damage(m, *targets.b[i]);
    mv::animate_hit_and_hp_lost(m, user, targets);
  }
  if (hit_num == 0) mv::self_ko(m, user);
  if (user.fainted()) user.faint();
  if (dmg) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.damage_state.unaffected) continue;
      mv::hit_effectiveness_messages(m, user, b, targets.n);
      mv::record_damage_lost(m, user, b);
    }
    for (int i = 0; i < targets.n; ++i)
      if (!targets.b[i]->damage_state.unaffected) mv::effect_when_dealing_damage(m, user, *targets.b[i]);
    for (int i = 0; i < targets.n; ++i)
      if (!targets.b[i]->damage_state.unaffected) effects_on_making_hit(m, user, *targets.b[i]);
    for (int i = 0; i < targets.n; ++i)
      if (!targets.b[i]->damage_state.unaffected) mv::endure_ko_message(m, *targets.b[i]);
    Battler* prio[kMaxBattlers];
    const int n = battle->priority(prio, true);
    for (int i = 0; i < n; ++i) prio[i]->item_hp_heal_check();
    for (int i = 0; i < n; ++i)
      if (prio[i]->fainted()) prio[i]->faint();
  }
  for (int i = 0; i < targets.n; ++i)
    if (!targets.b[i]->damage_state.unaffected) mv::effect_against_target(m, user, *targets.b[i]);
  mv::effect_general(m, user);
  for (int i = 0; i < targets.n; ++i)
    if (targets.b[i]->fainted()) targets.b[i]->faint();
  if (user.fainted()) user.faint();
  if (!user.has_active_ability("SHEERFORCE"_h)) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.damage_state.calc_damage == 0) continue;
      const int chance = mv::additional_effect_chance(m, user, b);
      if (chance <= 0) continue;
      if (battle->random(100) < chance) mv::additional_effect(m, user, b);
    }
  }
  for (int i = 0; i < targets.n; ++i) {
    Battler& b = *targets.b[i];
    if (b.fainted()) continue;
    if (b.damage_state.calc_damage == 0 || b.damage_state.substitute) continue;
    const int chance = mv::flinch_chance(m, user, b);
    if (chance <= 0) continue;
    if (battle->random(100) < chance) b.flinch(&user);
  }
  for (int i = 0; i < targets.n; ++i) {
    Battler& b = *targets.b[i];
    if (b.damage_state.unaffected || !b.damage_state.berry_weakened) continue;
    battle->displayf("The {1} weakened the damage to {2}!", b.item_name(), b.this_name(true));
    b.consume_item();
  }
  for (int i = 0; i < targets.n; ++i)
    if (targets.b[i]->fainted()) targets.b[i]->faint();
  if (user.fainted()) user.faint();
  return true;
}

// --- 010 ------------------------------------------------------------------------

// pbEffectsOnMakingHit
void Battler::effects_on_making_hit(Move& m, Battler& user, Battler& target) {
  if (target.damage_state.calc_damage > 0 && !target.damage_state.substitute) {
    int old = user.hp;
    if (target.ability_active(true)) {
      ability_target_on_hit(user, target, m);
      if (user.hp < old) user.item_hp_heal_check();
    }
    if (user.ability_active(true)) {
      ability_user_on_hit(user, target, m);
      user.item_hp_heal_check();
    }
    old = user.hp;
    if (target.item_active(true)) {
      item_target_on_hit(user, target, m);
      if (user.hp < old) user.item_hp_heal_check();
    }
  }
  if (target.opposes(user.index)) {
    if (target.effects[Rage] && !target.fainted()) {
      if (target.can_raise_stat_stage(kAtk, &target)) {
        battle->displayf("{1}'s rage is building!", target.this_name());
        target.raise_stat_stage(kAtk, 1, &target);
      }
    }
    // Beak Blast: upstream burns the bird itself, not its attacker.
    if (target.effects[BeakBlast] && mv::contact(m, user) && user.affected_by_contact_effect() &&
        target.can_burn(&user, false))
      target.burn(&user);
    if (target.effects[ShellTrap] && battle->choices[target.index].kind == Choice::UseMove && !target.moved_this_round() &&
        target.damage_state.hp_lost > 0 && !target.damage_state.substitute && mv::physical(m)) {
      target.took_physical_hit = true;
      target.effects[MoveNext] = 1;
      target.effects[Quash] = 0;
    }
    if (target.effects[Grudge] && target.fainted()) {
      user.set_battle_pp(m, 0);  // the Pokémon keeps its own PP, as upstream
      battle->displayf("{1}'s {2} lost all of its PP due to the grudge!", user.this_name(), m.info.name);
    }
    if (target.effects[DestinyBond] && target.fainted())
      if (user.effects[DestinyBondTarget] < 0) user.effects[DestinyBondTarget] = target.index;
  }
}

// pbEffectsAfterMove
void Battler::effects_after_move(Battler& user, TargetList& targets, Move& m, int num_hits) {
  if (mv::damaging(m)) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.damage_state.unaffected || b.damage_state.substitute) continue;
      if (b.status != Status::Frozen) continue;
      if (is_type(m.calc_type, battle->T.FIRE)) b.cure_status();  // gen 5: thawing moves don't
    }
  }
  if (user.effects[DestinyBondTarget] >= 0 && !user.fainted()) {
    const char* db = battle->battlers[user.effects[DestinyBondTarget]].this_name();
    battle->displayf("{1} took its attacker down with it!", db);
    user.reduce_hp(user.hp, false);
    user.item_hp_heal_check();
    user.faint();
  }
  if (user.ability_active()) ability_user_end_of_move(user, targets, m);
  if (user.effects[GemConsumed] != -1) user.consume_item();
  bool switched[kMaxBattlers] = {};
  mv::switch_out_targets_effect(m, user, targets, num_hits, switched);
  if (m.info.effect_chance == 0 || !user.has_active_ability("SHEERFORCE"_h))
    effects_after_move2(user, targets, m, num_hits, switched);
  if (!switched[user.index]) mv::end_of_move_usage_effect(m, user, targets, num_hits, switched);
  if (num_hits > 0)
    for (Battler& b : battle->battlers)
      if (b.pokemon && !b.fainted()) b.item_end_of_move_check();
}

// pbEffectsAfterMove2 (Eject Button, Red Card and Wimp Out switch here)
void Battler::effects_after_move2(Battler& user, TargetList& targets, Move& m, int num_hits, bool switched[]) {
  int hp_now = user.hp;  // before Shell Bell
  Battler* prio[kMaxBattlers];
  int n = battle->priority(prio, true);
  bool by_item[kMaxBattlers] = {};
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (!targets.contains(b.index) || b.damage_state.unaffected || b.damage_state.calc_damage == 0) continue;
    if (switched[b.index] || !b.item_active()) continue;
    item_target_after_move(b, user, m, by_item);
  }
  if (by_item[user.index]) battle->mold_breaker = false;
  if (std::find(by_item, by_item + kMaxBattlers, true) != by_item + kMaxBattlers) {
    n = battle->priority(prio, true);
    for (int i = 0; i < n; ++i)
      if (by_item[prio[i]->index]) prio[i]->effects_on_switch_in(true);
  }
  for (int i = 0; i < kMaxBattlers; ++i) switched[i] |= by_item[i];
  if (!switched[user.index] && user.item_active()) item_user_after_move(user, targets, m, num_hits);
  bool wimped_out[kMaxBattlers] = {};
  n = battle->priority(prio, true);
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (!targets.contains(b.index)) continue;
    if (b.damage_state.unaffected || switched[b.index]) continue;
    if (!b.ability_active()) continue;
    ability_target_after_move(b, user, m, switched);
    if (!switched[b.index] && mv::damaging(m)) {
      if (b.abilities_on_damage_taken(b.damage_state.initial_hp)) wimped_out[b.index] = true;
    }
  }
  if (wimped_out[user.index]) battle->mold_breaker = false;
  n = battle->priority(prio, true);
  for (int i = 0; i < n; ++i)
    if (prio[i]->index != user.index && wimped_out[prio[i]->index]) prio[i]->effects_on_switch_in(true);
  for (int i = 0; i < kMaxBattlers; ++i) switched[i] |= wimped_out[i];
  if (!switched[user.index] && mv::damaging(m)) {
    if (user.hp < hp_now) hp_now = user.hp;  // Life Orb
    if (user.abilities_on_damage_taken(user.initial_hp, hp_now)) {
      battle->mold_breaker = false;
      user.effects_on_switch_in(true);
      switched[user.index] = true;
    }
  }
}

}  // namespace pif::battle
