// PokeBattle_Battler: 006_Battler_AbilityAndItem (ability part; items are in
// battler_item.cpp). Primal reversion and primordial weather are out of scope.
#include <cstdio>

#include "battle/abilities.h"
#include "battle/battle.h"
#include "battle/items.h"
#include "mon/evolution.h"

namespace pif::battle {

// pbEffectsOnSwitchIn
void Battler::effects_on_switch_in(bool switch_in) {
  if (switch_in) battle->on_active_one(*this);
  continual_ability_checks(true);
  if ((!fainted() && unstoppable_ability()) || ability_active()) ability_on_switch_in(*this);
  if (switch_in && item_active()) item_on_switch_in(*this);
  if (switch_in) held_item_trigger_check();
  ability_status_cure_check();
}

// Shows the Pokémon itself again.
void Battler::end_illusion() {
  effects[Illusion] = -1;
  if (pokemon) std::snprintf(name, sizeof(name), "%s", battle->mon_name(*pokemon));
  battle->scene->refresh();
}

const Pokemon* Battler::display_pokemon() const {
  return pokemon && effects[Illusion] >= 0 ? &battle->party_of(index)[effects[Illusion]] : pokemon;
}

// pbChangeForm. The form lasts until the Pokémon leaves the field: upstream's
// Pokemon#form= does nothing.
void Battler::change_form(int new_form, const char* msg) {
  if (fainted() || effects[Transform] || form == new_form) return;
  const int lost = totalhp - hp;
  form = new_form;
  update(true);
  hp = totalhp - lost;
  battle->scene->refresh();
  battle->display(msg);
}

// stanceChangeEffect: attacks swap with defences (as Power Trick, and in
// upstream's order, which matters in Wonder Room).
void Battler::stance_change(bool attacking) {
  if (static_cast<bool>(effects[PowerTrick]) == attacking) return;
  effects[PowerTrick] = attacking;
  int t = attack;
  attack = defense();
  defense_ = t;
  t = spatk;
  spatk = spdef();
  spdef_ = t;
  battle->displayf(attacking ? "{1} changed to Sword Mode!" : "{1} changed to Shield Mode!", this_name());
}

// checkHPRelatedFormChange: only the Pokémon changes at once. The battler keeps
// its stats until something updates it or it comes in again.
void Battler::shields_down(int new_hp) {
  if (!pokemon) return;
  const mon::MonData& data = *battle->data;
  const bool core = new_hp <= totalhp / 2;
  const uint16_t from = data.species_by_hash(core ? "MINIOR_M"_h : "MINIOR_C"_h);
  const uint16_t to = data.species_by_hash(core ? "MINIOR_C"_h : "MINIOR_M"_h);
  if (!from || !to || (pokemon->body != from && pokemon->head != from)) return;
  uint16_t body = pokemon->body, head = pokemon->head;
  // Fused with its own other form, the two change places.
  if (body == from) body = to;
  else if (body == to) body = from;
  if (head == from) head = to;
  else if (head == to) head = from;
  mon::evolve(data, pokemon, head ? static_cast<uint32_t>(body) * static_cast<uint32_t>(data.nb_pokemon()) + head : body);
  mon::Species s;
  if (mon::compose(data, pokemon->body, pokemon->head, &s)) weight_ = battle->species_weight(s);
  battle->set_seen(*this);
  battle->scene->refresh();
  battle->displayf(core ? "{1} changed to the Core Form!" : "{1} changed to the Meteor Form!", this_name());
}

// pbOnAbilityChanged. The end of primordial weather isn't in scope.
void Battler::on_ability_changed(uint32_t old_ability) {
  if (effects[Illusion] >= 0 && old_ability == "ILLUSION"_h) {
    end_illusion();
    if (!effects[Transform]) {
      battle->displayf("{1}'s {2} wore off!", this_name(), battle->ability_name(old_ability));
      battle->set_seen(*this);
    }
  }
  if (unstoppable_ability()) effects[GastroAcid] = 0;
  if (ability != "SLOWSTART"_h) effects[SlowStart] = 0;
}

// pbAbilitiesOnSwitchOut
void Battler::abilities_on_switch_out() {
  if (ability_active()) ability_on_switch_out(*this, false);
  hp = 0;  // @hp, not the Pokémon's HP
  fainted_ = true;
}

// pbAbilitiesOnFainting: AbilityChangeOnBattlerFainting (Power of Alchemy,
// Receiver) and AbilityOnBattlerFainting (Soul-Heart) are not in scope.
// (Receiver, Power of Alchemy and Soul-Heart belong to no Pokémon in the game.)
void Battler::abilities_on_fainting() {}

// pbAbilitiesOnDamageTaken: AbilityOnHPDroppedBelowHalf (Emergency Exit,
// Wimp Out). True if it left the field.
bool Battler::abilities_on_damage_taken(int old_hp, int new_hp) {
  if (!ability_active()) return false;
  if (new_hp < 0) new_hp = hp;
  if (old_hp < totalhp / 2 || new_hp >= totalhp / 2) return false;
  if (ability != "EMERGENCYEXIT"_h && ability != "WIMPOUT"_h) return false;
  if (effects[SkyDrop] >= 0) return false;
  if (battle->wild_battle()) {
    if (opposes() && battle->side_battler_count(index) > 1) return false;
    if (!battle->can_run(index)) return false;
    battle->show_ability_splash(*this);
    battle->hide_ability_splash(*this);
    battle->displayf("{1} fled from battle!", this_name());
    battle->decision = 3;
    return true;
  }
  if (battle->all_fainted(index ^ 1) || !battle->can_switch(index) || !battle->can_choose_non_active(index)) return false;
  battle->show_ability_splash(*this);
  battle->hide_ability_splash(*this);
  battle->displayf("{1} went back to {2}!", this_name(), battle->owner_name(index));
  if (battle->end_of_round) {  // the replacement comes at the end of it
    if (!fainted()) battle->scene->recall(index);
    abilities_on_switch_out();
    return true;
  }
  const int p = battle->replacement_index(index, false);
  if (p < 0) return false;
  battle->recall_and_replace(index, p);
  battle->clear_choice(index);
  return true;
}

// pbContinualAbilityChecks (Trace)
void Battler::continual_ability_checks(bool on_switch_in) {
  if (!has_active_ability("TRACE"_h)) return;
  Battler* choices[kMaxBattlers];
  int n = 0;
  for (Battler& b : battle->battlers) {
    if (!b.pokemon || b.fainted() || !b.opposes(index)) continue;
    if (b.ungainable_ability() || b.ability == "POWEROFALCHEMY"_h || b.ability == "RECEIVER"_h ||
        b.ability == "TRACE"_h)
      continue;
    choices[n++] = &b;
  }
  if (n == 0) return;
  Battler& choice = *choices[battle->random(n)];
  battle->show_ability_splash(*this);
  ability = choice.ability;
  battle->displayf("{1} traced {2}'s {3}!", this_name(), choice.this_name(true), choice.ability_name());
  battle->hide_ability_splash(*this);
  if (!on_switch_in && (unstoppable_ability() || ability_active())) ability_on_switch_in(*this);
}

// pbAbilityStatusCureCheck
void Battler::ability_status_cure_check() {
  if (ability_active()) ability_status_cure(*this);
}

}  // namespace pif::battle
