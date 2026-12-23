#pragma once
#include "battle/abilities.h"
#include "battle/battle.h"

// Held item effects (004_BattleHandlers_Items), by the item's symbol hash.
// As in abilities.h each function is one BattleHandlers table; the callers
// check item_active() first. The effects that a Pokémon can also get from
// someone else's item (Bug Bite, Fling) take the item and `forced`, and
// return whether the item was used.
namespace pif::battle {

double item_speed_calc(const Battler& b, double mult);
int item_weight_calc(const Battler& b, int w);
bool item_hp_heal(uint32_t item, Battler& b, bool forced);
bool item_status_cure(uint32_t item, Battler& b, bool forced);
bool item_end_of_move(uint32_t item, Battler& b, bool forced);
bool item_stat_restore(uint32_t item, Battler& b, bool forced);
bool item_on_hit_berry(uint32_t item, Battler& b, bool forced);
bool item_terrain_stat_boost(Battler& b);
bool item_on_intimidated(Battler& b);
int item_priority_bracket(Battler& b, int sub_pri);
void item_priority_use(Battler& b);
void item_accuracy_user(AccuracyMods& mods, Battler& user, Battler& target, Move& m, int type);
void item_accuracy_target(AccuracyMods& mods, Battler& user, Battler& target, Move& m, int type);
void item_damage_user(Battler& user, Battler& target, Move& m, DamageMults& mults, int base, int type);
void item_damage_target(Battler& user, Battler& target, Move& m, DamageMults& mults, int base, int type);
int item_critical_user(Battler& user, Battler& target, int c);
void item_target_on_hit(Battler& user, Battler& target, Move& m);
void item_target_after_move(Battler& b, Battler& user, Move& m, bool switched[]);
void item_user_after_move(Battler& user, TargetList& targets, Move& m, int num_hits);
int item_exp_gain(uint32_t item, int exp);      // -1: the item changes nothing
bool item_ev_gain(uint32_t item, int evs[mon::kStatCount]);
int item_weather_duration(const Battler& b, Weather w, int duration);
int item_terrain_duration(const Battler& b, int duration);
void item_eor_healing(Battler& b);
void item_eor_effect(Battler& b);
void item_on_switch_in(Battler& b);
bool item_certain_switching(const Battler& b);  // Shed Shell
bool item_run_from_battle(const Battler& b);    // Smoke Ball

// Natural Gift and Fling (PokeBattle_Move_096 / _0F7).
int natural_gift_type(const TypeIds& t, uint32_t berry);
int natural_gift_power(uint32_t berry);
int fling_power(uint32_t item);  // 0: can't be flung (berries are the caller's)

}  // namespace pif::battle
