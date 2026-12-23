// PokeBattle_Battler: 005_Battler_StatStages.
#include "battle/abilities.h"
#include "battle/battle.h"
#include "battle/move.h"

namespace pif::battle {

const char* stat_name(BStat s) {
  static const char* const kNames[kBStatCount] = {"Attack",          "Defense", "Special Attack", "Special Defense",
                                                  "Speed",           "accuracy", "evasiveness"};
  return s < kBStatCount ? kNames[s] : "";
}

bool Battler::can_raise_stat_stage(BStat s, Battler* user, const Move* m, bool show, bool ignore_contrary) {
  if (fainted()) return false;
  if (has_active_ability("CONTRARY"_h) && !ignore_contrary && !battle->mold_breaker)
    return can_lower_stat_stage(s, user, m, show, true);
  if (stages[s] >= 6) {
    if (show) battle->displayf("{1}'s {2} won't go any higher!", this_name(), stat_name(s));
    return false;
  }
  return true;
}

int Battler::raise_stat_stage_basic(BStat s, int inc, bool ignore_contrary) {
  if (!battle->mold_breaker) {
    if (has_active_ability("CONTRARY"_h) && !ignore_contrary) return lower_stat_stage_basic(s, inc, true);
    if (has_active_ability("SIMPLE"_h)) inc *= 2;
  }
  if (inc > 6 - stages[s]) inc = 6 - stages[s];
  if (inc > 0) stages[s] += inc;
  return inc;
}

namespace {
const char* pick3(int inc, const char* a, const char* b, const char* c) {
  const int i = inc - 1 < 2 ? inc - 1 : 2;
  return i == 0 ? a : (i == 1 ? b : c);
}
}  // namespace

bool Battler::raise_stat_stage(BStat s, int inc, Battler* user, bool anim, bool ignore_contrary) {
  if (has_active_ability("CONTRARY"_h) && !ignore_contrary && !battle->mold_breaker)
    return lower_stat_stage(s, inc, user, anim, true);
  inc = raise_stat_stage_basic(s, inc, ignore_contrary);
  if (inc <= 0) return false;
  if (anim) battle->common_animation("StatUp", this);
  battle->displayf(pick3(inc, "{1}'s {2} rose!", "{1}'s {2} rose sharply!", "{1}'s {2} rose drastically!"),
                   this_name(), stat_name(s));
  // No in-scope ability reacts to stat gains.
  return true;
}

bool Battler::raise_stat_stage_by_cause(BStat s, int inc, Battler* user, const char* cause, bool anim,
                                        bool ignore_contrary) {
  if (has_active_ability("CONTRARY"_h) && !ignore_contrary && !battle->mold_breaker)
    return lower_stat_stage_by_cause(s, inc, user, cause, anim, true);
  inc = raise_stat_stage_basic(s, inc, ignore_contrary);
  if (inc <= 0) return false;
  if (anim) battle->common_animation("StatUp", this);
  if (user->index == index)
    battle->displayf(pick3(inc, "{1}'s {2} raised its {3}!", "{1}'s {2} sharply raised its {3}!",
                           "{1}'s {2} drastically raised its {3}!"),
                     this_name(), cause, stat_name(s));
  else
    battle->displayf(pick3(inc, "{1}'s {2} raised {3}'s {4}!", "{1}'s {2} sharply raised {3}'s {4}!",
                           "{1}'s {2} drastically raised {3}'s {4}!"),
                     user->this_name(), cause, this_name(true), stat_name(s));
  return true;
}

bool Battler::raise_stat_stage_by_ability(BStat s, int inc, Battler* user, bool splash) {
  if (fainted()) return false;
  bool ret = false;
  battle->show_ability_splash(*user);
  if (can_raise_stat_stage(s, user, nullptr, true)) ret = raise_stat_stage(s, inc, user);
  if (splash) battle->hide_ability_splash(*user);
  return ret;
}

bool Battler::can_lower_stat_stage(BStat s, Battler* user, const Move* m, bool show, bool ignore_contrary) {
  if (fainted()) return false;
  if (has_active_ability("CONTRARY"_h) && !ignore_contrary && !battle->mold_breaker)
    return can_raise_stat_stage(s, user, m, show, true);
  if (!user || user->index != index) {
    if (effects[Substitute] > 0 && !(m && mv::ignores_substitute(*m, user))) {
      if (show) battle->displayf("{1} is protected by its substitute!", this_name());
      return false;
    }
    if (battle->side_effects[own_side()][Mist] > 0 && !(user && user->has_active_ability("INFILTRATOR"_h))) {
      if (show) battle->displayf("{1} is protected by Mist!", this_name());
      return false;
    }
    if (ability_active() && !battle->mold_breaker && ability_stat_loss_immunity(*this, s, show)) return false;
  }
  if (stages[s] <= -6) {
    if (show) battle->displayf("{1}'s {2} won't go any lower!", this_name(), stat_name(s));
    return false;
  }
  return true;
}

int Battler::lower_stat_stage_basic(BStat s, int inc, bool ignore_contrary) {
  if (!battle->mold_breaker) {
    if (has_active_ability("CONTRARY"_h) && !ignore_contrary) return raise_stat_stage_basic(s, inc, true);
    if (has_active_ability("SIMPLE"_h)) inc *= 2;
  }
  if (inc > 6 + stages[s]) inc = 6 + stages[s];
  if (inc > 0) stages[s] -= inc;
  return inc;
}

bool Battler::lower_stat_stage(BStat s, int inc, Battler* user, bool anim, bool ignore_contrary) {
  if (has_active_ability("CONTRARY"_h) && !ignore_contrary && !battle->mold_breaker)
    return raise_stat_stage(s, inc, user, anim, true);
  inc = lower_stat_stage_basic(s, inc, ignore_contrary);
  if (inc <= 0) return false;
  if (anim) battle->common_animation("StatDown", this);
  battle->displayf(pick3(inc, "{1}'s {2} fell!", "{1}'s {2} harshly fell!", "{1}'s {2} severely fell!"),
                   this_name(), stat_name(s));
  if (ability_active()) ability_on_stat_loss(*this, s, user);
  return true;
}

bool Battler::lower_stat_stage_by_cause(BStat s, int inc, Battler* user, const char* cause, bool anim,
                                        bool ignore_contrary) {
  if (has_active_ability("CONTRARY"_h) && !ignore_contrary && !battle->mold_breaker)
    return raise_stat_stage_by_cause(s, inc, user, cause, anim, true);
  inc = lower_stat_stage_basic(s, inc, ignore_contrary);
  if (inc <= 0) return false;
  if (anim) battle->common_animation("StatDown", this);
  if (user->index == index)
    battle->displayf(pick3(inc, "{1}'s {2} lowered its {3}!", "{1}'s {2} harshly lowered its {3}!",
                           "{1}'s {2} severely lowered its {3}!"),
                     this_name(), cause, stat_name(s));
  else
    battle->displayf(pick3(inc, "{1}'s {2} lowered {3}'s {4}!", "{1}'s {2} harshly lowered {3}'s {4}!",
                           "{1}'s {2} severely lowered {3}'s {4}!"),
                     user->this_name(), cause, this_name(true), stat_name(s));
  if (ability_active()) ability_on_stat_loss(*this, s, user);
  return true;
}

bool Battler::lower_stat_stage_by_ability(BStat s, int inc, Battler* user, bool splash, bool check_contact) {
  bool ret = false;
  if (splash) battle->show_ability_splash(*user);
  if (can_lower_stat_stage(s, user, nullptr, true) && (!check_contact || affected_by_contact_effect(true)))
    ret = lower_stat_stage(s, inc, user);
  if (splash) battle->hide_ability_splash(*user);
  return ret;
}

bool Battler::lower_attack_stat_stage_intimidate(Battler& user) {
  if (fainted()) return false;
  if (effects[Substitute] > 0) {
    battle->displayf("{1} is protected by its substitute!", this_name());
    return false;
  }
  return lower_stat_stage_by_ability(kAtk, 1, &user, false, false);
}

bool Battler::has_altered_stat_stages() const {
  for (int s : stages)
    if (s != 0) return true;
  return false;
}
bool Battler::has_raised_stat_stages() const {
  for (int s : stages)
    if (s > 0) return true;
  return false;
}
bool Battler::has_lowered_stat_stages() const {
  for (int s : stages)
    if (s < 0) return true;
  return false;
}
void Battler::reset_stat_stages() {
  for (int& s : stages) s = 0;
}

}  // namespace pif::battle
