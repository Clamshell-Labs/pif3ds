#pragma once
#include "battle/battle.h"

// PokeBattle_Move and its subclasses (002_Move): what a move does, by
// function code. Each function ports the method of the same name; the base
// behaviour is the default branch of a switch on the code, and the generic
// classes (004_Move_Effects_Generic) are shared helpers. Codes outside the
// scope behave like PokeBattle_UnimplementedMove (status moves fail).
namespace pif::battle {

// A move's targets, in the order it hits them.
struct TargetList {
  Battler* b[kMaxBattlers] = {};
  int n = 0;
  bool contains(int idx) const {
    for (int i = 0; i < n; ++i)
      if (b[i]->index == idx) return true;
    return false;
  }
  void push(Battler* x) {
    if (n < kMaxBattlers) b[n++] = x;
  }
  void clear() { n = 0; }
};

namespace mv {

// Whether the engine implements this function code (the golden test skips
// scenarios with other codes; on the 3DS they act as unimplemented moves).
bool implemented(uint16_t code);

// --- properties ---
Target target(const Move& m, const Battler& user);  // pbTarget
bool physical(const Move& m);
bool special(const Move& m);
bool damaging(const Move& m);      // damagingMove?
bool status_move(const Move& m);   // statusMove?
bool damaging_now(Move& m, const Battle& battle);      // pbDamagingMove? (false on a charging turn)
bool usable_when_asleep(const Move& m);
bool unusable_in_gravity(const Move& m);
bool healing(const Move& m);
bool recoil(const Move& m);
bool flinching(const Move& m);
bool calls_another(const Move& m);
bool multi_hit(const Move& m);
bool charging_turn_move(const Move& m);
bool success_check_per_hit(const Move& m);
bool hits_flying(const Move& m);
bool hits_digging(const Move& m);
bool hits_diving(const Move& m);
bool ignores_reflect(const Move& m);
bool cannot_redirect(const Move& m);
bool works_with_no_targets(const Move& m);
bool damage_reduced_by_burn(const Move& m);
bool tramples_minimize(const Move& m, int param);
bool non_lethal(const Move& m);
bool ignores_substitute(const Move& m, const Battler* user);
bool contact(const Move& m, const Battler& user);  // pbContactMove?

// --- usage (002_Move_Usage) ---
bool can_choose(Move& m, Battler& user, bool command_phase, bool show);
void display_charge_message(Move& m, Battler& user);
void on_start_use(Move& m, Battler& user, TargetList& targets);
void add_target(Move& m, TargetList& targets, Battler& user);
void change_usage_counters(Move& m, Battler& user, bool special_usage);
void display_use_message(Move& m, Battler& user);
bool miss_message(Move& m, Battler& user, Battler& target);
bool is_charging_turn(Move& m, Battler& user);
int num_hits(Move& m, Battler& user, TargetList& targets);
bool override_success_check_per_hit(Move& m, Battler& user, Battler& target);
void crash_damage(Move& m, Battler& user);
void initial_effect(Move& m, Battler& user, TargetList& targets, int hit_num);
void show_animation(Move& m, Battler& user, TargetList& targets, int hit_num);
void self_ko(Move& m, Battler& user);
void effect_when_dealing_damage(Move& m, Battler& user, Battler& target);
void effect_against_target(Move& m, Battler& user, Battler& target);
void effect_general(Move& m, Battler& user);
void additional_effect(Move& m, Battler& user, Battler& target);
void effect_after_all_hits(Move& m, Battler& user, Battler& target);
void switch_out_targets_effect(Move& m, Battler& user, TargetList& targets, int num_hits, bool switched[]);
void end_of_move_usage_effect(Move& m, Battler& user, TargetList& targets, int num_hits, bool switched[]);
bool immunity_by_ability(Move& m, Battler& user, Battler& target);
bool move_failed(Move& m, Battler& user, TargetList& targets);
bool fails_against_target(Move& m, Battler& user, Battler& target);
bool move_failed_last_in_round(Move& m, Battler& user);
bool move_failed_target_already_moved(Move& m, Battler& target);
bool move_failed_aroma_veil(Move& m, Battler& user, Battler& target, bool show = true);
void check_damage_absorption(Move& m, Battler& user, Battler& target);
void reduce_damage(Move& m, Battler& user, Battler& target);
void inflict_hp_damage(Move& m, Battler& target);
void animate_hit_and_hp_lost(Move& m, Battler& user, TargetList& targets);
void effectiveness_message(Move& m, Battler& user, Battler& target, int num_targets);
void hit_effectiveness_messages(Move& m, Battler& user, Battler& target, int num_targets);
void endure_ko_message(Move& m, Battler& target);
void record_damage_lost(Move& m, Battler& user, Battler& target);

// --- calculations (003_Move_Usage_Calculations) ---
int base_type(Move& m, Battler& user);
int calc_type(Move& m, Battler& user);
int calc_type_mod_single(Move& m, int move_type, int def_type, Battler& user, Battler& target);
int calc_type_mod(Move& m, int move_type, Battler& user, Battler& target);
int base_accuracy(const Move& m, Battle& battle);
bool accuracy_check(Move& m, Battler& user, Battler& target);
bool is_critical(Move& m, Battler& user, Battler& target);
void calc_damage(Move& m, Battler& user, Battler& target, int num_targets = 1);
double modify_damage_of(Move& m, double mult, Battler& user, Battler& target);  // pbModifyDamage
int base_damage_of(Move& m, int base, Battler& user, Battler& target);  // pbBaseDamage
bool fixed_damage_move(const Move& m);  // is_a?(PokeBattle_FixedDamageMove)
int additional_effect_chance(Move& m, Battler& user, Battler& target, int effect_chance = 0);
int flinch_chance(Move& m, Battler& user, Battler& target);

}  // namespace mv
}  // namespace pif::battle
