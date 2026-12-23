#pragma once
#include "battle/battle.h"

// Ability handlers (003_BattleHandlers_Abilities) for the abilities in
// scope, one function per BattleHandlers hash. Each switches on the
// battler's ability; abilities with no handler for a hook fall through.
// The caller checks abilityActive? where upstream does.
namespace pif::battle {

struct Move;
struct TargetList;

// pbCalcAccuracyModifiers' hash.
struct AccuracyMods {
  int base_accuracy = 0;
  int accuracy_stage = 0;
  int evasion_stage = 0;
  double accuracy_multiplier = 1.0;
  double evasion_multiplier = 1.0;
};

// pbCalcDamageMultipliers' hash.
struct DamageMults {
  double base = 1.0, attack = 1.0, defense = 1.0, final_ = 1.0;
};

bool ability_implemented(uint32_t ability);

double ability_speed_calc(const Battler& b, double mult);
bool ability_status_immunity(const Battler& b, Status s);
bool shields_up(const Battler& b);  // Minior's Meteor Form: no status at all
void ability_on_status_inflicted(Battler& b, Battler* user, Status s);
void ability_status_cure(Battler& b);
bool ability_stat_loss_immunity(Battler& b, BStat s, bool show);
void ability_on_stat_loss(Battler& b, BStat s, Battler* user);
void ability_on_flinch(Battler& b);
bool ability_move_immunity_target(Battler& user, Battler& target, Move& m, int type);
int ability_base_type_modifier(Battler& user, Move& m, int type);
void ability_accuracy_user(AccuracyMods& mods, Battler& user, Battler& target, Move& m, int type);
void ability_accuracy_target(AccuracyMods& mods, Battler& user, Battler& target, Move& m, int type);
void ability_damage_user(Battler& user, Battler& target, Move& m, DamageMults& mults, int base, int type);
void ability_damage_target(Battler& user, Battler& target, Move& m, DamageMults& mults, int base, int type);
int ability_critical_user(const Battler& user, const Battler& target, int c);
int ability_critical_target(Battler& user, Battler& target, int c);
void ability_target_on_hit(Battler& user, Battler& target, Move& m);
void ability_user_on_hit(Battler& user, Battler& target, Move& m);
void ability_user_end_of_move(Battler& user, TargetList& targets, Move& m);
void ability_eor_weather(Battler& b, Weather w);
void ability_eor_healing(Battler& b);
void ability_eor_effect(Battler& b);
void ability_target_after_move(Battler& b, Battler& user, Move& m, const bool switched[]);
bool ability_blocks_move(Battler& bearer, Battler& user, const TargetList& targets);
void ability_eor_gain_item(Battler& b);
bool ability_trapping_target(Battler& bearer, Battler& switcher);
void ability_on_switch_in(Battler& b);
void ability_on_switch_out(Battler& b, bool end_of_battle);
bool ability_run_from_battle(Battler& b);

}  // namespace pif::battle
