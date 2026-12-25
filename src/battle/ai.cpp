#include "battle/items.h"
#include "battle/ai.h"

#include <cmath>

#include "battle/abilities.h"
#include "battle/move.h"

// Ports 004_AI/001_PokeBattle_AI, 003_AI_Switch, 004_AI_Move,
// 005_AI_Move_EffectScores (the function codes the engine implements) and
// 006_AI_Move_Utilities. Upstream quirks are kept on purpose; each is noted
// where it happens.
namespace pif::battle {
namespace {

// Ruby's Integer#/ rounds toward negative infinity.
int fdiv(int a, int b) {
  int q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
  return q;
}

bool is(int type, int t) { return type >= 0 && type == t; }
bool at_max(const Battler& b, BStat s) { return b.stages[s] >= 6; }  // statStageAtMax?
bool thaws_user(const Move& m) { return m.flag('g'); }

// Effectiveness.calculate with up to three defending types (nil = -1).
int eff_one(const Battle& b, int atk, int def) {
  if (atk < 0 || def < 0) return 2;
  return b.data->effectiveness(static_cast<uint8_t>(atk), static_cast<uint8_t>(def));
}
int eff_calc(const Battle& b, int atk, int t1, int t2 = -1, int t3 = -1) {
  const int m1 = eff_one(b, atk, t1);
  int m2 = 2, m3 = 2;
  if (t2 >= 0 && t1 != t2) m2 = eff_one(b, atk, t2);
  if (t3 >= 0 && t1 != t3 && t2 != t3) m3 = eff_one(b, atk, t3);
  return m1 * m2 * m3;
}

// eachAlly
template <typename F>
void each_ally(Battler& user, F&& f) {
  for (Battler& b : user.battle->battlers)
    if (!b.fainted() && b.index != user.index && !b.opposes(user.index)) f(b);
}

// pbAbleNonActiveCount
int able_non_active(Battle& battle, int idx) {
  int n = 0;
  for (int i = 0; i < battle.party_size(idx); ++i) {
    if (!battle.able(battle.party_of(idx)[i])) continue;
    if (battle.find_battler(i, idx)) continue;
    ++n;
  }
  return n;
}

int ai_random(Battle& battle, int n) {
  if (n > 0) return battle.random(n);
  battle.rng.next();  // rand(0) draws a Float in [0, 1), which reads as 0 below
  return 0;
}

// pbStdDev
double std_dev(const int* scores, int n) {
  if (n < 2) return 0;
  int sum = 0;
  for (int i = 0; i < n; ++i) sum += scores[i];
  const double mean = static_cast<double>(sum) / n;
  double var_n = 0;
  for (int i = 0; i < n; ++i) {
    if (scores[i] <= 0) continue;
    const double d = scores[i] - mean;
    var_n += d * d;
  }
  return std::sqrt(var_n / n);
}

// --- 006_AI_Move_Utilities ---------------------------------------------------

// pbTargetsMultiple?
bool targets_multiple(Move& m, Battler& user) {
  const Target t = mv::target(m, user);
  if (target_num_targets(t) <= 1) return false;
  Battle& battle = *user.battle;
  int n = 0;
  for (Battler& b : battle.battlers) {
    if (b.fainted()) continue;
    switch (t) {
      case Target::UserAndAllies: if (!b.opposes(user.index)) ++n; break;
      case Target::AllNearFoes: if (b.opposes(user.index) && b.near(user)) ++n; break;
      case Target::AllFoes: if (b.opposes(user.index)) ++n; break;
      case Target::AllNearOthers: if (b.near(user)) ++n; break;
      case Target::AllBattlers: ++n; break;
      default: break;
    }
  }
  return n > 1;
}

// pbCalcTypeModSingle (the AI's own, without the move's special cases)
int type_mod_single(Battle& battle, int move_type, int def_type, Battler& user, Battler& target) {
  const TypeIds& t = battle.T;
  int ret = eff_one(battle, move_type, def_type);
  if (ret == 0 && target.has_active_item("RINGTARGET"_h)) ret = 2;
  if (user.has_active_ability("SCRAPPY"_h) || target.effects[Foresight])
    if (def_type == t.GHOST && ret == 0) ret = 2;
  if (target.effects[MiracleEye])
    if (def_type == t.DARK && ret == 0) ret = 2;
  if (battle.pb_weather() == Weather::StrongWinds && def_type == t.FLYING && ret == 4) ret = 2;
  if (!target.airborne() && def_type == t.FLYING && move_type == t.GROUND) ret = 2;
  return ret;
}

// pbCalcTypeMod
int type_mod(Battle& battle, int move_type, Battler& user, Battler& target) {
  if (move_type < 0) return kNormalEffective;
  if (move_type == battle.T.GROUND && target.has_type(battle.T.FLYING) && target.has_active_item("IRONBALL"_h))
    return kNormalEffective;
  int ts[3];
  const int n = target.types(ts, true);
  int mods[3] = {2, 2, 2};
  for (int i = 0; i < n; ++i) mods[i] = type_mod_single(battle, move_type, ts[i], user, target);
  return mods[0] * mods[1] * mods[2];
}

// pbCalcTypeModPokemon: a party Pokémon's own types against a battler.
// Quirk: a single-typed Pokémon's second factor is NORMAL_EFFECTIVE (8), not
// 1, so anything it doesn't resist reads as super effective.
double type_mod_pokemon(Battle& battle, const Pokemon& p, Battler& target) {
  mon::Species sp;
  mon::compose(*battle.data, p.body, p.head, &sp);
  const int m1 = eff_calc(battle, sp.type1, target.type1, target.type2);
  double m2 = kNormalEffective;
  if (sp.type1 != sp.type2) m2 = eff_calc(battle, sp.type2, target.type1, target.type2) / double(kNormalEffective);
  return m1 * m2;
}

// pbRoughType
int rough_type(Move& m, Battler& user, int skill) {
  if (skill >= kSkillHigh) return mv::calc_type(m, user);  // sets the move's power boost, as upstream
  return m.type();
}

// pbRoughStat
int rough_stat(Battler& b, BStat s, int skill) {
  if (skill >= kSkillHigh && s == kSpeed) return b.pb_speed();
  static const int kMul[13] = {2, 2, 2, 2, 2, 2, 2, 3, 4, 5, 6, 7, 8};
  static const int kDiv[13] = {8, 7, 6, 5, 4, 3, 2, 2, 2, 2, 2, 2, 2};
  const int stage = b.stages[s] + 6;
  int v = 0;
  switch (s) {
    case kAtk: v = b.attack; break;
    case kDef: v = b.defense(); break;
    case kSpAtk: v = b.spatk; break;
    case kSpDef: v = b.spdef(); break;
    case kSpeed: v = b.speed; break;
    default: break;
  }
  return static_cast<int>(std::floor(static_cast<double>(v) * kMul[stage] / kDiv[stage]));
}

// pbCheckMoveImmunity
bool check_move_immunity(double score, Move& m, Battler& user, Battler& target, int skill) {
  Battle& battle = *user.battle;
  const TypeIds& t = battle.T;
  const int type = rough_type(m, user, skill);
  const int mod = type_mod(battle, type, user, target);
  if (mod == 0 || score <= 0) return true;
  if (skill >= kSkillMedium) {
    if (is(type, t.GROUND)) {
      if (target.airborne() && !mv::hits_flying(m)) return true;
    } else if (is(type, t.FIRE)) {
      if (target.has_active_ability("FLASHFIRE"_h)) return true;
    } else if (is(type, t.WATER)) {
      if (target.has_active_ability_any({"DRYSKIN"_h, "STORMDRAIN"_h, "WATERABSORB"_h})) return true;
    } else if (is(type, t.GRASS)) {
      if (target.has_active_ability("SAPSIPPER"_h)) return true;
    } else if (is(type, t.ELECTRIC)) {
      if (target.has_active_ability_any({"LIGHTNINGROD"_h, "MOTORDRIVE"_h, "VOLTABSORB"_h})) return true;
    }
    if (mod > 0 && mod < kNormalEffective && target.has_active_ability("WONDERGUARD"_h)) return true;
    if (mv::damaging(m) && user.index != target.index && !target.opposes(user.index) &&
        target.has_active_ability("TELEPATHY"_h))
      return true;
    if (m.flag('c') && target.has_active_ability("MAGICBOUNCE"_h) && target.opposes(user.index)) return true;
    if (m.flag('k') && target.has_active_ability("SOUNDPROOF"_h)) return true;
    if (m.flag('n') && target.has_active_ability("BULLETPROOF"_h)) return true;
    if (m.flag('l')) {
      if (target.has_type(t.GRASS)) return true;
      if (target.has_active_ability("OVERCOAT"_h)) return true;
      if (target.has_active_item("SAFETYGOGGLES"_h)) return true;
    }
    if (target.effects[Substitute] > 0 && mv::status_move(m) && !mv::ignores_substitute(m, &user) &&
        user.index != target.index)
      return true;
    // Prankster vs Dark is gen 7+.
    if (m.info.priority > 0 && battle.terrain == Terrain::Psychic && target.affected_by_terrain() &&
        target.opposes(user.index))
      return true;
  }
  return false;
}

// pbMoveBaseDamage
int move_base_damage(Move& m, Battler& user, Battler& target, int skill) {
  int base = m.info.power;
  if (base == 1) base = 60;
  if (skill < kSkillMedium) return base;
  switch (m.code) {
    case 0x010:
      if (target.effects[Minimize]) base *= 2;
      break;
    case 0x06A: base = 20; break;  // pbFixedDamage
    case 0x06B: base = 40; break;
    case 0x06C: base = ruby_round(target.hp / 2.0); break;
    case 0x06D: base = user.level; break;
    case 0x06E: base = target.hp - user.hp; break;  // Endeavor's pbFixedDamage
    case 0x06F: base = user.level; break;
    case 0x070: base = 200; break;
    case 0x0E1: base = user.hp; break;
    case 0x071: case 0x072: case 0x073: base = 60; break;
    case 0x077: case 0x078: case 0x07B: case 0x07C: case 0x07D: case 0x07E: case 0x07F: case 0x080: case 0x085:
    case 0x087: case 0x08B: case 0x097: case 0x166:
    case 0x089: case 0x08A: case 0x08C: case 0x08E: case 0x08F: case 0x09B: case 0x090:
    case 0x091: case 0x092: case 0x098: case 0x099: case 0x09A: case 0x0F7: case 0x113:
      base = mv::base_damage_of(m, base, user, target);
      break;
    case 0x08D: {  // Gyro Ball
      const int ts = rough_stat(target, kSpeed, skill), us = rough_stat(user, kSpeed, skill);
      int r = us > 0 ? 25 * ts / us : 150;
      if (r > 150) r = 150;
      base = r < 1 ? 1 : r;
      break;
    }
    case 0x094: base = 50; break;
    case 0x0C4: {  // Solar Beam
      const Weather w = user.battle->pb_weather();
      if (w != Weather::None && w != Weather::Sun && w != Weather::HarshSun) base /= 2;
      break;
    }
    case 0x075: case 0x0D0: case 0x076: base = static_cast<int>(mv::modify_damage_of(m, base, user, target)); break;
    case 0x086:  // Acrobatics
      if (!user.item || user.has_active_item("FLYINGGEM"_h)) base *= 2;
      break;
    case 0x095:
      base = 71;
      if (target.in_two_turn_attack({0x0CA})) base *= 2;
      break;
    case 0x096: base = natural_gift_power(user.item); break;  // Natural Gift
    case 0x0A0: case 0x0BD: case 0x0BE: base *= 2; break;
    case 0x175: base *= skill >= kSkillMedium && target.effects[Minimize] ? 4 : 2; break;
    case 0x0BF: base *= 6; break;
    case 0x0C1: {  // Beat Up: one hit for each healthy party member
      int n = 0;
      for (int i = 0; i < user.battle->party_size(user.index); ++i) {
        if (!user.battle->is_owner(user.index, i)) continue;
        const Pokemon& p = user.battle->party_of(user.index)[i];
        if (user.battle->able(p) && p.status == Status::None) ++n;
      }
      base *= n;
      break;
    }
    case 0x144: {  // Flying Press
      int ts[3] = {target.type1, target.type2, target.effects[Type3]};
      if (skill >= kSkillHigh) {
        ts[0] = ts[1] = ts[2] = -1;
        target.types(ts, true);
      }
      base = ruby_round(static_cast<double>(base) * eff_calc(*user.battle, user.battle->T.FLYING, ts[0], ts[1], ts[2]) /
                        kNormalEffective);
      if (target.effects[Minimize]) base *= 2;
      break;
    }
    case 0x0C0:
      if (user.has_active_ability("SKILLLINK"_h))
        base *= 5;
      else
        base = base * 19 / 6;
      break;
    case 0x0D3:
      if (user.effects[DefenseCurl]) base *= 2;
      break;
    case 0x0D4: base = 40; break;
    default: break;
  }
  return base;
}

// pbRoughDamage
int rough_damage(Move& m, Battler& user, Battler& target, int skill, int base_dmg) {
  if (mv::fixed_damage_move(m)) return base_dmg;
  Battle& battle = *user.battle;
  const TypeIds& t = battle.T;
  const int type = rough_type(m, user, skill);
  int atk = rough_stat(user, kAtk, skill);
  if (m.code == 0x121)
    atk = rough_stat(target, kAtk, skill);
  else if (mv::special(m))
    atk = rough_stat(user, kSpAtk, skill);
  int def = rough_stat(target, kDef, skill);
  if (mv::special(m) && m.code != 0x122) def = rough_stat(target, kSpDef, skill);
  DamageMults mults;
  const bool mold_breaker = skill >= kSkillHigh && target.has_mold_breaker();  // sic: the target's
  // Upstream's ability blacklists compare the move's id with ability ids and
  // never match, so the handlers always run.
  if (skill >= kSkillMedium && user.ability_active()) ability_damage_user(user, target, m, mults, base_dmg, type);
  if (skill >= kSkillBest && !mold_breaker && target.ability_active())
    if (target.ability != "PRISMARMOR"_h) ability_damage_target(user, target, m, mults, base_dmg, type);  // upstream's AI forgets it
  if (skill >= kSkillBest && !mold_breaker)
    each_ally(target, [&](Battler& b) {
      if (b.has_active_ability("FRIENDGUARD"_h)) mults.final_ *= 0.75;
    });
  if (skill >= kSkillMedium && user.item_active() && user.item != "EXPERTBELT"_h && user.item != "LIFEORB"_h)
    item_damage_user(user, target, m, mults, base_dmg, type);
  if (skill >= kSkillBest && target.item_active() && target.item && !battle.item_is_berry(target.item))
    item_damage_target(user, target, m, mults, base_dmg, type);
  if (skill >= kSkillMedium) {
    if ((battle.check_global_ability("DARKAURA"_h) && is(type, t.DARK)) ||
        (battle.check_global_ability("FAIRYAURA"_h) && is(type, t.FAIRY))) {
      if (battle.check_global_ability("AURABREAK"_h))
        mults.base *= 2 / 3.0;
      else
        mults.base *= 4 / 3.0;
    }
    if (user.has_active_ability("PARENTALBOND"_h)) mults.base *= 1.25;
    if (user.effects[Charge] > 0 && is(type, t.ELECTRIC)) mults.base *= 2;
    if (is(type, t.ELECTRIC)) {
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.effects[MudSport]) {
          mults.base /= 3;
          break;
        }
      if (battle.field_effects[MudSportField] > 0) mults.base /= 3;
    }
    if (is(type, t.FIRE)) {
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.effects[WaterSport]) {
          mults.base /= 3;
          break;
        }
      if (battle.field_effects[WaterSportField] > 0) mults.base /= 3;
    }
    switch (battle.terrain) {
      case Terrain::Electric: if (is(type, t.ELECTRIC) && user.affected_by_terrain()) mults.base *= 1.5; break;
      case Terrain::Grassy: if (is(type, t.GRASS) && user.affected_by_terrain()) mults.base *= 1.5; break;
      case Terrain::Psychic: if (is(type, t.PSYCHIC) && user.affected_by_terrain()) mults.base *= 1.5; break;
      case Terrain::Misty: if (is(type, t.DRAGON) && target.affected_by_terrain()) mults.base /= 2; break;
      default: break;
    }
  }
  // Badge boosts: NUM_BADGES_BOOST_* is 999 from gen 4.
  if (skill >= kSkillHigh && targets_multiple(m, user)) mults.final_ *= 0.75;
  if (skill >= kSkillMedium) {
    switch (battle.pb_weather()) {
      case Weather::Sun: case Weather::HarshSun:
        if (is(type, t.FIRE)) mults.final_ *= 1.5;
        else if (is(type, t.WATER)) mults.final_ /= 2;
        break;
      case Weather::Rain: case Weather::HeavyRain:
        if (is(type, t.FIRE)) mults.final_ /= 2;
        else if (is(type, t.WATER)) mults.final_ *= 1.5;
        break;
      case Weather::Sandstorm:
        if (target.has_type(t.ROCK) && mv::special(m) && m.code != 0x122) mults.defense *= 1.5;
        break;
      default: break;
    }
    if (type >= 0 && user.has_type(type)) mults.final_ *= user.has_active_ability("ADAPTABILITY"_h) ? 2 : 1.5;
    mults.final_ *= static_cast<double>(type_mod(battle, type, user, target)) / kNormalEffective;
  }
  if (skill >= kSkillHigh) {
    // Facade's burn exemption is gen 6+.
    if (user.status == Status::Burn && mv::physical(m) && !user.has_active_ability("GUTS"_h)) mults.final_ /= 2;
    if (!mv::ignores_reflect(m) && !user.has_active_ability("INFILTRATOR"_h)) {
      const int32_t* side = battle.side_effects[target.own_side()];
      if (side[AuroraVeil] > 0 || (side[Reflect] > 0 && mv::physical(m)) || (side[LightScreen] > 0 && mv::special(m))) {
        if (battle.side_battler_count(target.index) > 1)
          mults.final_ *= 2 / 3.0;
        else
          mults.final_ /= 2;
      }
    }
    if (target.effects[Minimize] && mv::tramples_minimize(m, 2)) mults.final_ *= 2;
  }
  auto at_least1 = [](int v) { return v < 1 ? 1 : v; };
  const int base = at_least1(ruby_round(base_dmg * mults.base));
  atk = at_least1(ruby_round(atk * mults.attack));
  def = at_least1(ruby_round(def * mults.defense));
  const long long a = static_cast<long long>(std::floor(2.0 * user.level / 5 + 2)) * base * atk;
  int damage = static_cast<int>(a / def / 50) + 2;
  damage = at_least1(ruby_round(damage * mults.final_));
  double out = damage;
  if (skill >= kSkillMedium) {
    int c = 0;
    if (user.ability_active()) c = ability_critical_user(user, target, c);
    if (skill >= kSkillBest && c >= 0 && !mold_breaker && target.ability_active())
      c = ability_critical_target(user, target, c);
    if (c >= 0 && user.item_active()) c = item_critical_user(user, target, c);
    if (battle.side_effects[target.own_side()][LuckyChant] > 0) c = -1;
    if (c >= 0) {
      if (m.flag('h')) c += 1;
      c += user.effects[FocusEnergy];
    }
    if (c >= 0) {
      if (c > 4) c = 4;
      out += damage * 0.1 * c;
    }
  }
  return static_cast<int>(std::floor(out));
}

// pbCalcAccuracyModifiers
void accuracy_modifiers(Battler& user, Battler& target, AccuracyMods& mods, Move& m, int type, int skill) {
  Battle& battle = *user.battle;
  const bool mold_breaker = skill >= kSkillHigh && target.has_mold_breaker();
  if (skill >= kSkillMedium && user.ability_active()) ability_accuracy_user(mods, user, target, m, type);
  if (skill >= kSkillBest && target.ability_active() && !mold_breaker)
    ability_accuracy_target(mods, user, target, m, type);
  if (skill >= kSkillMedium && user.item_active()) item_accuracy_user(mods, user, target, m, type);
  if (skill >= kSkillBest && target.item_active()) item_accuracy_target(mods, user, target, m, type);
  if (skill >= kSkillMedium) {
    if (battle.field_effects[Gravity] > 0) mods.accuracy_multiplier *= 5 / 3.0;
    if (user.effects[MicleBerry]) mods.accuracy_multiplier *= 1.2;
    if (target.effects[Foresight] && mods.evasion_stage > 0) mods.evasion_stage = 0;
    if (target.effects[MiracleEye] && mods.evasion_stage > 0) mods.evasion_stage = 0;
    if (m.code == 0x0A9) mods.evasion_stage = 0;
    switch (m.code) {
      case 0x0A5: case 0x139: case 0x13A: case 0x13B: case 0x13C: case 0x147: mods.base_accuracy = 0; break;
      default: break;
    }
    if (user.effects[LockOn] > 0 && user.effects[LockOnPos] == target.index) mods.base_accuracy = 0;
  }
  if (skill >= kSkillHigh) {
    if (m.code == 0x006 && mv::status_move(m) && user.has_type(battle.T.POISON))  // MORE_TYPE_EFFECTS
      mods.base_accuracy = 0;
    if (m.code == 0x070) {
      mods.base_accuracy = m.info.accuracy + user.level - target.level;
      if (target.level > user.level) mods.accuracy_multiplier = 0;
      if (skill >= kSkillBest && target.has_active_ability("STURDY"_h)) mods.accuracy_multiplier = 0;
    }
  }
}

// pbRoughAccuracy
int rough_accuracy(Move& m, Battler& user, Battler& target, int skill) {
  if (skill >= kSkillMedium) {
    if (target.effects[Minimize] && mv::tramples_minimize(m, 1)) return 125;
    if (target.effects[Telekinesis] > 0) return 125;
  }
  const int base_acc = skill >= kSkillHigh ? mv::base_accuracy(m, *user.battle) : m.info.accuracy;
  if (base_acc == 0 && skill >= kSkillMedium) return 125;
  const int type = rough_type(m, user, skill);
  AccuracyMods mods;
  mods.base_accuracy = base_acc;
  mods.accuracy_stage = user.stages[kAccuracy];
  mods.evasion_stage = target.stages[kEvasion];
  accuracy_modifiers(user, target, mods, m, type, skill);
  if (mods.base_accuracy == 0) return 125;
  auto clamp6 = [](int v) { return (v < -6 ? -6 : (v > 6 ? 6 : v)) + 6; };
  const int acc_stage = clamp6(mods.accuracy_stage), eva_stage = clamp6(mods.evasion_stage);
  static const int kMul[13] = {3, 3, 3, 3, 3, 3, 3, 4, 5, 6, 7, 8, 9};
  static const int kDiv[13] = {9, 8, 7, 6, 5, 4, 3, 3, 3, 3, 3, 3, 3};
  const double accuracy = 100.0 * kMul[acc_stage] / kDiv[acc_stage];
  const double evasion = 100.0 * kMul[eva_stage] / kDiv[eva_stage];
  const int acc = ruby_round(accuracy * mods.accuracy_multiplier);
  int eva = ruby_round(evasion * mods.evasion_multiplier);
  if (eva < 1) eva = 1;
  return mods.base_accuracy * acc / eva;
}

// --- 005_AI_Move_EffectScores --------------------------------------------------

bool has_physical(Battler& b) {
  for (int i = 0; i < b.move_count; ++i)
    if (mv::physical(b.moves[i])) return true;
  return false;
}
bool has_special(Battler& b) {
  for (int i = 0; i < b.move_count; ++i)
    if (mv::special(b.moves[i])) return true;
  return false;
}
bool has_damaging(Battler& b) {
  for (int i = 0; i < b.move_count; ++i)
    if (mv::damaging(b.moves[i])) return true;
  return false;
}
bool no_inner_focus_no_sub(Battler& target) {
  return !target.has_active_ability("INNERFOCUS"_h) && target.effects[Substitute] == 0;
}
bool any_opposing_can_choose_non_active(Battle& battle, Battler& user) {
  for (Battler& b : battle.battlers)
    if (!b.fainted() && b.opposes(user.index) && battle.can_choose_non_active(b.index)) return true;
  return false;
}

// The Camouflage type as the AI predicts it (the move itself differs, D-039).
int camouflage_ai_type(Battle& battle) {
  const TypeIds& t = battle.T;
  switch (battle.terrain) {
    case Terrain::Electric: return t.ELECTRIC;
    case Terrain::Grassy: return t.GRASS;
    case Terrain::Misty: return t.FAIRY >= 0 ? t.FAIRY : t.NORMAL;
    case Terrain::Psychic: return t.PSYCHIC;
    default: break;
  }
  switch (battle.environment) {
    case Environment::None: return t.NORMAL;
    case Environment::Grass: case Environment::TallGrass: return t.GRASS;
    case Environment::MovingWater: case Environment::StillWater: case Environment::Puddle:
    case Environment::Underwater: return t.WATER;
    case Environment::Cave: return t.ROCK;
    case Environment::Rock: case Environment::Sand: return t.GROUND;
    case Environment::Forest: case Environment::ForestGrass: return t.BUG;
    case Environment::Snow: case Environment::Ice: return t.ICE;
    case Environment::Volcano: return t.FIRE;
    case Environment::Graveyard: return t.GHOST;
    case Environment::Sky: return t.FLYING;
    case Environment::Space: return t.DRAGON;
    case Environment::UltraSpace: return t.PSYCHIC;
  }
  return t.NORMAL;
}

// Status-move scores shared by the "can't inflict" branches.
// An item worth handing over with Trick or Bestow.
bool has_burden(const Battler& b) {
  return b.has_active_item_any({"FLAMEORB"_h, "TOXICORB"_h, "STICKYBARB"_h, "IRONBALL"_h, "CHOICEBAND"_h,
                                "CHOICESCARF"_h, "CHOICESPECS"_h});
}

int cant_inflict(int score, Move& m, int skill) {
  if (skill >= kSkillMedium && mv::status_move(m)) score -= 90;
  return score;
}

// The user's own stat-raising moves (01C..034).
int stat_up_score(int score, Move& m, Battler& user, Battler& target, BStat s, int per_stage, int skill,
                  bool first_turn_bonus, int status_first_bonus, int need) {
  // need: 0 none, 1 physical, 2 special (the medium-skill "has such a move" check)
  auto has_kind = [&]() { return need == 1 ? has_physical(user) : has_special(user); };
  if (mv::status_move(m)) {
    if (at_max(user, s)) return score - 90;
    if (first_turn_bonus && user.turn_count == 0) score += status_first_bonus;
    score -= user.stages[s] * per_stage;
    if (s == kSpeed && skill >= kSkillHigh) {
      const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
      if (a < o && a * 2 > o) score += 30;
    }
    if (need && skill >= kSkillMedium) {
      if (has_kind())
        score += 20;
      else if (skill >= kSkillHigh)
        score -= 90;
    }
  } else {
    if (first_turn_bonus && user.turn_count == 0) score += 10;
    if (user.stages[s] < 0) score += 20;
    if (need && skill >= kSkillMedium && has_kind()) score += 20;
  }
  return score;
}

// Lowering the target's stats (042..04F).
int stat_down_score(int score, Move& m, Battler& user, Battler& target, BStat s, int per_stage, int skill,
                    bool first_turn_bonus, int status_first_bonus, bool need_physical, int damaging_bonus) {
  if (mv::status_move(m)) {
    if (!target.can_lower_stat_stage(s, &user)) return score - 90;
    if (first_turn_bonus && user.turn_count == 0) score += status_first_bonus;
    score += target.stages[s] * per_stage;
    if (s == kSpeed && skill >= kSkillHigh) {
      const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
      if (a < o && a * 2 > o) score += 30;
    }
    if (need_physical && skill >= kSkillMedium) {
      if (has_physical(target))
        score += 20;
      else if (skill >= kSkillHigh)
        score -= 90;
    }
  } else {
    if (first_turn_bonus && user.turn_count == 0) score += 10;
    if (target.stages[s] > 0) score += damaging_bonus;
    if (need_physical && skill >= kSkillMedium && has_physical(target)) score += 20;
  }
  return score;
}

bool in(uint32_t ability, std::initializer_list<uint32_t> list) {
  for (uint32_t a : list)
    if (a == ability) return true;
  return false;
}

bool slower_but_close(Battler& user, Battler& target, int skill) {
  const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
  return a < o && a * 2 > o;
}

// pbGetMoveScoreFunctionCode
int function_code_score(int score, Move& m, Battler& user, Battler& target, int skill) {
  Battle& battle = *user.battle;
  const TypeIds& t = battle.T;
  switch (m.code) {
    case 0x001:
      score -= 95;
      if (skill >= kSkillHigh) score = 0;
      break;
    case 0x003:
      if (target.can_sleep(&user, false)) {
        score += 30;
        if (skill >= kSkillMedium && target.effects[Yawn] > 0) score -= 30;
        if (skill >= kSkillHigh && target.has_active_ability("MARVELSCALE"_h)) score -= 30;
        if (skill >= kSkillMedium && (target.has_move_function(0x011) || target.has_move_function(0x0B4))) score -= 50;
      } else {
        score = cant_inflict(score, m, skill);
      }
      break;
    case 0x004:
      if (target.effects[Yawn] > 0 || !target.can_sleep(&user, false)) {
        if (skill >= kSkillMedium) score -= 90;
      } else {
        score += 30;
        if (skill >= kSkillHigh && target.has_active_ability("MARVELSCALE"_h)) score -= 30;
        if (skill >= kSkillBest && (target.has_move_function(0x011) || target.has_move_function(0x0B4))) score -= 50;
      }
      break;
    case 0x005: case 0x006: case 0x0BE:
      if (target.can_poison(&user, false)) {
        score += 30;
        if (skill >= kSkillMedium) {
          if (target.hp <= target.totalhp / 4) score += 30;
          if (target.hp <= target.totalhp / 8) score += 50;
          if (target.effects[Yawn] > 0) score -= 40;
        }
        if (skill >= kSkillHigh) {
          if (rough_stat(target, kDef, skill) > 100) score += 10;
          if (rough_stat(target, kSpDef, skill) > 100) score += 10;
          if (target.has_active_ability_any({"GUTS"_h, "MARVELSCALE"_h, "TOXICBOOST"_h})) score -= 40;
        }
      } else {
        score = cant_inflict(score, m, skill);
      }
      break;
    case 0x007: case 0x008: case 0x009: case 0x0C5:
      if (target.can_paralyze(&user, false) &&
          !(skill >= kSkillMedium && m.info.hash == "THUNDERWAVE"_h &&
            type_mod(battle, m.type(), user, target) == 0)) {
        score += 30;
        if (skill >= kSkillMedium) {
          const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
          if (a < o)
            score += 30;
          else if (a > o)
            score -= 40;
        }
        if (skill >= kSkillHigh && target.has_active_ability_any({"GUTS"_h, "MARVELSCALE"_h, "QUICKFEET"_h}))
          score -= 40;
      } else {
        score = cant_inflict(score, m, skill);
      }
      break;
    case 0x00A: case 0x00B: case 0x0C6:
      if (target.can_burn(&user, false)) {
        score += 30;
        if (skill >= kSkillHigh &&
            target.has_active_ability_any({"GUTS"_h, "MARVELSCALE"_h, "QUICKFEET"_h, "FLAREBOOST"_h}))
          score -= 40;
      } else {
        score = cant_inflict(score, m, skill);
      }
      break;
    case 0x00C: case 0x00D: case 0x00E: case 0x135:
      if (target.can_freeze(&user, false)) {
        score += 30;
        if (skill >= kSkillHigh && target.has_active_ability("MARVELSCALE"_h)) score -= 20;
      } else {
        score = cant_inflict(score, m, skill);
      }
      break;
    case 0x00F:
      score += 30;
      if (skill >= kSkillHigh && no_inner_focus_no_sub(target)) score += 30;
      break;
    case 0x010:
      if (skill >= kSkillHigh && no_inner_focus_no_sub(target)) score += 30;
      if (target.effects[Minimize]) score += 30;
      break;
    case 0x011:
      if (user.status == Status::Sleep) {
        score += 100;
        if (skill >= kSkillHigh && no_inner_focus_no_sub(target)) score += 30;
      } else {
        score = 0;
      }
      break;
    case 0x012:
      if (user.turn_count == 0) {
        if (skill >= kSkillHigh && no_inner_focus_no_sub(target)) score += 30;
      } else {
        score -= 90;
        if (skill >= kSkillBest) score = 0;
      }
      break;
    case 0x013: case 0x014: case 0x015:
      if (target.can_confuse(&user, false))
        score += 30;
      else
        score = cant_inflict(score, m, skill);
      break;
    case 0x016: {
      const int ag = user.gender, og = target.gender;
      if (ag == 2 || og == 2 || ag == og)
        score -= 90;
      else if (target.effects[Attract] >= 0)
        score -= 80;
      else if (skill >= kSkillBest && target.has_active_ability("OBLIVIOUS"_h))
        score -= 80;
      else if (skill >= kSkillHigh && target.has_active_item("DESTINYKNOT"_h) && user.can_attract(&target, false))
        score -= 30;
      break;
    }
    case 0x017:
      if (target.status == Status::None) score += 30;
      break;
    case 0x018:
      switch (user.status) {
        case Status::Poison:
          score += 40;
          if (skill >= kSkillMedium) {
            if (user.hp < user.totalhp / 8)
              score += 60;
            else if (skill >= kSkillHigh && user.hp < (user.effects[Toxic] + 1) * user.totalhp / 16)
              score += 60;
          }
          break;
        case Status::Burn: case Status::Paralysis: score += 40; break;
        default: score -= 90; break;
      }
      break;
    case 0x019: {
      int statuses = 0;
      for (int i = 0; i < battle.party_size(user.index); ++i) {
        const Pokemon& p = battle.party_of(user.index)[i];
        if (p.exists() && p.status != Status::None) ++statuses;
      }
      if (statuses == 0)
        score -= 80;
      else
        score += 20 * statuses;
      break;
    }
    case 0x01A:
      if (battle.side_effects[user.own_side()][Safeguard] > 0)
        score -= 80;
      else if (user.status != Status::None)
        score -= 40;
      else
        score += 30;
      break;
    case 0x01B:
      if (user.status == Status::None)
        score -= 90;
      else
        score += 40;
      break;
    case 0x01C:
      if (mv::status_move(m)) {
        if (at_max(user, kAtk)) {
          score -= 90;
        } else {
          score -= user.stages[kAtk] * 20;
          if (skill >= kSkillMedium) {
            if (has_physical(user))
              score += 20;
            else if (skill >= kSkillHigh)
              score -= 90;
          }
        }
      } else {
        if (user.stages[kAtk] < 0) score += 20;
        if (skill >= kSkillMedium && has_physical(user)) score += 20;
      }
      break;
    case 0x01D: case 0x01E: case 0x0C8:
      score = stat_up_score(score, m, user, target, kDef, 20, skill, false, 0, 0);
      break;
    case 0x01F:
      score = stat_up_score(score, m, user, target, kSpeed, 10, skill, false, 0, 0);
      break;
    case 0x020:
      score = stat_up_score(score, m, user, target, kSpAtk, 20, skill, false, 0, 2);
      break;
    case 0x021: {
      bool found = false;
      for (int i = 0; i < user.move_count; ++i) {
        Move& mm = user.moves[i];
        if (!is(mm.type(), t.ELECTRIC) || !mv::damaging(mm)) continue;
        found = true;
        break;
      }
      if (found) score += 20;
      score = stat_up_score(score, m, user, target, kSpDef, 20, skill, false, 0, 0);
      break;
    }
    case 0x022:
      score = stat_up_score(score, m, user, target, kEvasion, 10, skill, false, 0, 0);
      break;
    case 0x023:
      if (mv::status_move(m)) {
        if (user.effects[FocusEnergy] >= 2)
          score -= 80;
        else
          score += 30;
      } else if (user.effects[FocusEnergy] < 2) {
        score += 30;
      }
      break;
    case 0x024: case 0x025: case 0x026: case 0x02A: case 0x02B: case 0x02C: {
      BStat st[3] = {kAtk, kDef, kAccuracy};
      int n = 2;
      switch (m.code) {
        case 0x025: n = 3; break;
        case 0x026: st[1] = kSpeed; break;
        case 0x02A: st[0] = kDef; st[1] = kSpDef; break;
        case 0x02B: st[0] = kSpAtk; st[1] = kSpDef; st[2] = kSpeed; n = 3; break;
        case 0x02C: st[0] = kSpAtk; st[1] = kSpDef; break;
        default: break;
      }
      if (m.code == 0x026 && user.turn_count == 0) score += 40;
      bool maxed = true;
      for (int i = 0; i < n; ++i) maxed = maxed && at_max(user, st[i]);
      if (maxed) {
        score -= 90;
        break;
      }
      if (m.code == 0x02C && user.turn_count == 0) score += 40;
      for (int i = 0; i < n; ++i) score -= user.stages[st[i]] * 10;
      if (m.code == 0x02A) break;
      if (skill >= kSkillMedium) {
        if (st[0] == kAtk ? has_physical(user) : has_special(user))
          score += 20;
        else if (skill >= kSkillHigh)
          score -= 90;
      }
      if (skill >= kSkillHigh && (m.code == 0x026 || m.code == 0x02B)) {
        const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
        if (a < o && a * 2 > o) score += 20;
      }
      break;
    }
    case 0x035:  // Shell Smash
      score -= (user.stages[kAtk] + user.stages[kSpeed] + user.stages[kSpAtk]) * 20;
      score += (user.stages[kDef] + user.stages[kSpDef]) * 10;
      if (skill >= kSkillMedium && has_damaging(user)) score += 20;
      break;
    case 0x038:  // Cotton Guard
      if (at_max(user, kDef)) {
        score -= 90;
      } else {
        if (user.turn_count == 0) score += 40;
        score -= user.stages[kDef] * 30;
      }
      break;
    case 0x029:  // Hone Claws
      if (user.stages[kAtk] >= 6 && user.stages[kAccuracy] >= 6) {
        score -= 90;
      } else {
        score -= (user.stages[kAtk] + user.stages[kAccuracy]) * 10;
        if (skill >= kSkillMedium) {
          if (has_physical(user)) score += 20;
          else if (skill >= kSkillHigh) score -= 90;
        }
      }
      break;
    case 0x03B: score += (user.stages[kAtk] + user.stages[kDef]) * 5; break;
    case 0x03C: score += (user.stages[kDef] + user.stages[kSpDef]) * 5; break;
    case 0x03D: score += fdiv((user.stages[kDef] + user.stages[kSpeed] + user.stages[kSpDef]) * 10, 3); break;
    case 0x03E: score += user.stages[kSpeed] * 10; break;
    case 0x039:  // Tail Glow
      if (user.stages[kSpAtk] >= 6) {
        score -= 90;
      } else {
        if (user.turn_count == 0) score += 40;
        score -= user.stages[kSpAtk] * 30;
        if (skill >= kSkillMedium) {
          if (has_special(user)) score += 20;
          else if (skill >= kSkillHigh) score -= 90;
        }
      }
      break;
    case 0x049: {  // Defog
      const int32_t* side = battle.side_effects[target.own_side()];
      if (!target.can_lower_stat_stage(kEvasion, &user)) score -= 90;
      else score += target.stages[kEvasion] * 10;
      if (side[AuroraVeil] > 0 || side[Reflect] > 0 || side[LightScreen] > 0 || side[Mist] > 0 || side[Safeguard] > 0)
        score += 30;
      if (side[Spikes] > 0 || side[ToxicSpikes] > 0 || side[StealthRock]) score -= 30;
      break;
    }
    case 0x07C: if (target.status == Status::Paralysis) score -= 20; break;
    case 0x133: case 0x134:
      score -= 95;
      if (skill >= kSkillHigh) score = 0;
      break;
    case 0x138: score -= target.stages[kSpDef] >= 6 ? 90 : target.stages[kSpDef] * 10; break;
    case 0x13B: score -= 100; break;
    case 0x13C: if (target.stages[kSpAtk] > 0) score += 20; break;
    case 0x141: {  // Topsy-Turvy
      if (target.effects[Substitute] > 0) {
        score -= 90;
        break;
      }
      int total = 0;
      for (int st : target.stages) total += st < 0 ? -st : st;
      score += total ? total * 10 : -95;
      break;
    }
    case 0x145: if (rough_stat(user, kSpeed, skill) > rough_stat(target, kSpeed, skill)) score -= 90; break;
    case 0x148:  // Powder
      if (rough_stat(user, kSpeed, skill) > rough_stat(target, kSpeed, skill)) {
        score -= 90;
      } else {
        for (int i = 0; i < target.move_count; ++i)
          if (is(target.moves[i].type(), t.FIRE)) {
            score += 30;
            break;
          }
      }
      break;
    case 0x149:
      if (user.turn_count == 0) {
        score += 30;
      } else {
        score -= 90;
        if (skill >= kSkillBest) score = 0;
      }
      break;
    case 0x14E:  // Geomancy
      if (user.stages[kSpAtk] >= 6 && user.stages[kSpDef] >= 6 && user.stages[kSpeed] >= 6) {
        score -= 90;
      } else {
        score -= (user.stages[kSpAtk] + user.stages[kSpDef] + user.stages[kSpeed]) * 10;
        if (skill >= kSkillMedium) {
          if (has_special(user)) score += 20;
          else if (skill >= kSkillHigh) score -= 90;
        }
        if (skill >= kSkillHigh && slower_but_close(user, target, skill)) score += 30;
      }
      break;
    case 0x151: score += (target.stages[kAtk] + target.stages[kSpAtk]) * 5; break;
    case 0x15A:
      if (target.status == Status::Burn) score += target.opposes(user.index) ? -40 : 40;
      break;
    case 0x160:  // Strength Sap
      if (target.stages[kAtk] <= -6) {
        score -= 90;
      } else {
        if (target.can_lower_stat_stage(kAtk, &user)) {
          score += target.stages[kAtk] * 20;
          if (skill >= kSkillMedium) {
            if (has_physical(target)) score += 20;
            else if (skill >= kSkillHigh) score -= 90;
          }
        }
        score += (user.totalhp - user.hp) * 50 / user.totalhp;
      }
      break;
    case 0x161: if (skill >= kSkillMedium) score += user.speed > target.speed ? 50 : -70; break;
    case 0x165:
      if (skill < kSkillMedium || rough_stat(user, kSpeed, skill) < rough_stat(target, kSpeed, skill)) score += 30;
      break;
    case 0x16B:
      if (skill >= kSkillMedium)
        score -= target.last_regular_move_used < 0 || !target.has_move(target.last_regular_move_used) ||
                         target.using_multi_turn_attack()
                     ? 90
                     : 50;
      break;
    case 0x16C:  // Throat Chop (upstream looks at the user's own sound moves)
      if (target.effects[ThroatChop] == 0 && skill >= kSkillHigh)
        for (int i = 0; i < user.move_count; ++i)
          if (user.moves[i].flag('k')) {
            score += 40;
            break;
          }
      break;
    case 0x16E:  // Floral Healing (upstream looks at the user's HP)
      if (user.hp == user.totalhp || (skill >= kSkillMedium && !user.can_heal())) {
        score -= 90;
      } else {
        score += 50 - user.hp * 100 / user.totalhp;
        if (skill >= kSkillMedium && battle.terrain == Terrain::Grassy) score += 30;
      }
      break;
    case 0x171: if (skill >= kSkillMedium && !has_physical(target)) score -= 80; break;
    case 0x172: score += 20; break;
    case 0x174: if (user.turn_count > 0) score -= 90; break;
    case 0x175: if (target.effects[Minimize]) score += 30; break;
    case 0x0FD:  // Volt Tackle
      score -= 30;
      if (target.can_paralyze(&user, false)) {
        score += 30;
        if (skill >= kSkillMedium) {
          const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
          score += a < o ? 30 : a > o ? -40 : 0;
        }
        if (skill >= kSkillHigh && target.has_active_ability_any({"GUTS"_h, "MARVELSCALE"_h, "QUICKFEET"_h})) score -= 40;
      }
      break;
    case 0x03F: score += user.stages[kSpAtk] * 10; break;
    case 0x045:  // Moonblast, Struggle Bug
      if (user.stages[kSpAtk] > 0) score += 20;
      if (skill >= kSkillMedium && has_special(target)) score += 20;
      break;
    case 0x06C: score += target.hp * 100 / target.totalhp - 50; break;
    case 0x070:
      if (target.has_active_ability("STURDY"_h)) score -= 90;
      if (target.level > user.level) score -= 90;
      break;
    case 0x071: case 0x072: {  // Counter, Mirror Coat
      if (target.effects[HyperBeam] > 0) {
        score -= 90;
        break;
      }
      const int a = rough_stat(user, kAtk, skill), sp = rough_stat(user, kSpAtk, skill);
      if (m.code == 0x071 ? a * 1.5 < sp : a > sp * 1.5) {
        score -= 60;
      } else if (skill >= kSkillMedium && target.last_move_used >= 0) {
        MoveInfo mi;
        if (battle.data->move(static_cast<uint16_t>(target.last_move_used), &mi) &&
            mi.category == (m.code == 0x071 ? kPhysical : kSpecial))
          score += 60;
      }
      break;
    }
    case 0x027: case 0x028:
      if (at_max(user, kAtk) && at_max(user, kSpAtk)) {
        score -= 90;
      } else {
        score -= user.stages[kAtk] * 10;
        score -= user.stages[kSpAtk] * 10;
        if (skill >= kSkillMedium) {
          if (has_damaging(user))
            score += 20;
          else if (skill >= kSkillHigh)
            score -= 90;
        }
        if (m.code == 0x028) {
          const Weather w = battle.pb_weather();
          if (w == Weather::Sun || w == Weather::HarshSun) score += 20;
        }
      }
      break;
    case 0x02D:
      for (BStat s : {kAtk, kDef, kSpAtk, kSpDef, kSpeed})
        if (user.stages[s] < 0) score += 10;
      if (skill >= kSkillMedium && has_damaging(user)) score += 20;
      break;
    case 0x02E:
      score = stat_up_score(score, m, user, target, kAtk, 20, skill, true, 40, 1);
      break;
    case 0x02F:
      score = stat_up_score(score, m, user, target, kDef, 20, skill, true, 40, 0);
      break;
    case 0x03A:  // Belly Drum
      if (user.stages[kAtk] >= 6 || user.hp <= user.totalhp / 2) {
        score -= 100;
      } else {
        score += (6 - user.stages[kAtk]) * 10;
        if (skill >= kSkillMedium) {
          if (has_physical(user)) score += 40;
          else if (skill >= kSkillHigh) score -= 90;
        }
      }
      break;
    case 0x030: case 0x031:
      score = stat_up_score(score, m, user, target, kSpeed, 10, skill, true, 20, 0);
      break;
    case 0x032:
      score = stat_up_score(score, m, user, target, kSpAtk, 20, skill, true, 40, 2);
      break;
    case 0x033:
      score = stat_up_score(score, m, user, target, kSpDef, 20, skill, true, 40, 0);
      break;
    case 0x034:
      score = stat_up_score(score, m, user, target, kEvasion, 10, skill, true, 40, 0);
      break;
    case 0x041:
      if (!target.can_confuse(&user, false)) {
        score -= 90;
      } else {
        if (target.stages[kAtk] < 0) score += 30;
        if (user.ability == "PRANKSTER"_h) score += 40;
        if (user.has_move_function(0x121)) score += 30;
      }
      break;
    case 0x042:
      score = stat_down_score(score, m, user, target, kAtk, 20, skill, false, 0, true, 20);
      break;
    case 0x043:
      score = stat_down_score(score, m, user, target, kDef, 20, skill, false, 0, false, 20);
      break;
    case 0x044:
      if (mv::status_move(m)) {
        score = stat_down_score(score, m, user, target, kSpeed, 10, skill, false, 0, false, 20);
      } else if (user.stages[kSpeed] > 0) {  // sic: the user's Speed
        score += 20;
      }
      break;
    case 0x046:
      score = stat_down_score(score, m, user, target, kSpDef, 20, skill, false, 0, false, 20);
      break;
    case 0x047:
      score = stat_down_score(score, m, user, target, kAccuracy, 10, skill, false, 0, false, 20);
      break;
    case 0x048:
      score = stat_down_score(score, m, user, target, kEvasion, 10, skill, false, 0, false, 20);
      break;
    case 0x04A:
      score += fdiv(target.stages[kAtk] * 10 + target.stages[kDef] * 10, 2);
      break;
    case 0x04B:
      score = stat_down_score(score, m, user, target, kAtk, 20, skill, true, 40, true, 20);
      break;
    case 0x04C:
      score = stat_down_score(score, m, user, target, kDef, 20, skill, true, 40, false, 20);
      break;
    case 0x04D:
      score = stat_down_score(score, m, user, target, kSpeed, 20, skill, true, 20, false, 30);
      break;
    case 0x04F:
      score = stat_down_score(score, m, user, target, kSpDef, 20, skill, true, 40, false, 20);
      break;
    case 0x050:
      if (target.effects[Substitute] > 0) {
        score -= 90;
      } else {
        int avg = 0;
        bool any = false;
        for (int s = 0; s < kBStatCount; ++s) {
          if (target.stages[s] == 0) continue;
          avg += target.stages[s];
          any = true;
        }
        if (any)
          score += avg * 10;
        else
          score -= 90;
      }
      break;
    case 0x052: case 0x053:
      if (skill >= kSkillMedium) {
        const BStat phys = m.code == 0x052 ? kAtk : kDef, spec = m.code == 0x052 ? kSpAtk : kSpDef;
        const int ad = user.stages[phys], as = user.stages[spec];
        const int od = target.stages[phys], os = target.stages[spec];
        if (ad >= od && as >= os) {
          score -= 80;
        } else {
          score += (od - ad) * 10;
          score += (os - as) * 10;
        }
      } else {
        score -= 50;
      }
      break;
    case 0x054:
      if (skill >= kSkillMedium)
        for (int s = 0; s < kBStatCount; ++s) score += (target.stages[s] - user.stages[s]) * 10;
      else
        score -= 50;
      break;
    case 0x055:
      if (skill >= kSkillMedium) {
        bool equal = true;
        for (int s = 0; s < kBStatCount; ++s) {
          const int d = target.stages[s] - user.stages[s];
          score += d * 10;
          if (d != 0) equal = false;
        }
        if (equal) score -= 80;
      } else {
        score -= 50;
      }
      break;
    case 0x056:
      if (battle.side_effects[user.own_side()][Mist] > 0) score -= 80;
      break;
    case 0x05C:
      // Upstream also compares each move object with a move id, which never
      // matches, so knowing the move already costs nothing.
      if (user.effects[Transform] || target.last_regular_move_used < 0) {
        score -= 90;
      } else {
        MoveInfo mi;
        battle.data->move(static_cast<uint16_t>(target.last_regular_move_used), &mi);
        const uint16_t c = function_code(mi);
        if (c == 0x002 || c == 0x014 || c == 0x05C || c == 0x05D || c == 0x0B6) score -= 90;
      }
      break;
    case 0x05E:
      if (!user.can_change_type()) {
        score -= 90;
      } else {
        bool possible = false;
        for (int i = 0; i < user.move_count; ++i) {  // gen 5: every move counts
          const int mt = user.moves[i].type();
          if (battle.type_pseudo(mt)) continue;
          if (user.has_type(mt)) continue;
          possible = true;
          break;
        }
        if (!possible) score -= 90;
      }
      break;
    case 0x05F:
      if (!user.can_change_type()) {
        score -= 90;
      } else if (target.last_move_used < 0 || target.last_move_used_type < 0 ||
                 battle.type_pseudo(target.last_move_used_type)) {
        score -= 90;
      } else {
        int a_type = -2;
        for (int i = 0; i < target.move_count; ++i) {
          if (target.moves[i].id != target.last_move_used) continue;
          a_type = mv::calc_type(target.moves[i], user);
          break;
        }
        if (a_type == -2) {
          score -= 90;
        } else {
          bool possible = false;
          for (int ty = 0; ty < battle.data->type_total(); ++ty) {
            if (battle.type_pseudo(ty) || user.has_type(ty)) continue;
            if (eff_calc(battle, target.last_move_used_type, ty) >= kNormalEffective) continue;
            possible = true;
            break;
          }
          if (!possible) score -= 90;
        }
      }
      break;
    case 0x060:
      if (!user.can_change_type())
        score -= 90;
      else if (skill >= kSkillMedium && !user.has_other_type(camouflage_ai_type(battle)))
        score -= 90;
      break;
    case 0x062: {
      int ut[3], tt[3];
      const int un = user.types(ut), tn = target.types(tt);
      bool same = un == tn;
      for (int i = 0; same && i < un; ++i) same = ut[i] == tt[i];
      int tt3[3];
      if (!user.can_change_type() || target.types(tt3, true) == 0)
        score -= 90;
      else if (same && user.effects[Type3] == target.effects[Type3])
        score -= 90;
      break;
    }
    case 0x069: score -= 70; break;
    case 0x06A:
      if (target.hp <= 20)
        score += 80;
      else if (target.level >= 25)
        score -= 60;
      break;
    case 0x06B:
      if (target.hp <= 40) score += 80;
      break;
    case 0x06D:
      if (target.hp <= user.level) score += 80;
      break;
    case 0x06F:
      if (target.hp <= user.level) score += 30;
      break;
    case 0x074:
      each_ally(target, [&](Battler& b) { score += b.near(target) ? 10 : 0; });
      break;
    case 0x078:
      if (skill >= kSkillHigh && no_inner_focus_no_sub(target)) score += 30;
      break;
    case 0x07D:
      if (target.status == Status::Sleep && target.status_count > 1) score -= 20;
      break;
    case 0x081: case 0x084:
      if (rough_stat(target, kSpeed, skill) > rough_stat(user, kSpeed, skill)) score += 30;
      break;
    case 0x082:
      if (battle.side_battler_count(user.index ^ 1) > 1) score += 20;
      break;
    case 0x083:
      if (skill >= kSkillMedium) each_ally(user, [&](Battler& b) { score += b.has_move(m.id) ? 20 : 0; });
      break;
    case 0x093:
      if (user.effects[Rage]) score += 25;
      break;
    case 0x096:
      if (!battle.item_is_berry(user.item) || !user.item_active()) score -= 90;
      break;
    case 0x09C: score += user.ally_count() > 0 ? 30 : -90; break;
    case 0x09D:
      if (user.effects[MudSport]) score -= 90;
      break;
    case 0x09E:
      if (user.effects[WaterSport]) score -= 90;
      break;
    case 0x0A1:
      if (battle.side_effects[user.own_side()][LuckyChant] > 0) score -= 90;
      break;
    case 0x0A2:
      if (battle.side_effects[user.own_side()][Reflect] > 0) score -= 90;
      break;
    case 0x167:
      score += battle.side_effects[user.own_side()][AuroraVeil] > 0 || battle.pb_weather() != Weather::Hail ? -90 : 40;
      break;
    case 0x073:
      if (target.effects[HyperBeam] > 0) score -= 90;
      break;
    case 0x0B4:
      score = user.status == Status::Sleep ? score + 100 : 0;
      break;
    case 0x15D:
      for (int i = 0; i < kBStatCount; ++i)
        if (target.stages[i] > 0) score += target.stages[i] * 20;
      break;
    case 0x15F: score += user.stages[kDef] * 10; break;
    case 0x0E2:
      if ((!target.can_lower_stat_stage(kAtk, &user) && !target.can_lower_stat_stage(kSpAtk, &user)) ||
          able_non_active(battle, user.index) == 0)
        score -= 100;
      else
        score += (target.stages[kAtk] + target.stages[kSpAtk]) * 10 - user.hp * 100 / user.totalhp;
      break;
    case 0x170: {
      const int reserves = able_non_active(battle, user.index);
      const int foes = able_non_active(battle, user.index ^ 1);
      if (battle.check_global_ability("DAMP"_h))
        score -= 100;
      else if (skill >= kSkillMedium && reserves == 0 && foes > 0)
        score -= 100;
      else if (skill >= kSkillHigh && reserves == 0 && foes == 0)
        score += 80;
      else
        score -= (user.totalhp - user.hp) * 75 / user.totalhp;
      if (user.effects[MagnetRise] > 0 || user.effects[Ingrain] || user.effects[SmackDown]) score -= 90;
      break;
    }
    case 0x0A3:
      if (battle.side_effects[user.own_side()][LightScreen] > 0) score -= 90;
      break;
    case 0x0A6:
      if (target.effects[Substitute] > 0) score -= 90;
      if (user.effects[LockOn] > 0) score -= 90;
      break;
    case 0x0A7:
      if (target.effects[Foresight])
        score -= 90;
      else if (target.has_type(t.GHOST))
        score += 70;
      else if (target.stages[kEvasion] <= 0)
        score -= 60;
      break;
    case 0x0A8:
      if (target.effects[MiracleEye])
        score -= 90;
      else if (target.has_type(t.DARK))
        score += 70;
      else if (target.stages[kEvasion] <= 0)
        score -= 60;
      break;
    case 0x0AA: case 0x14B: case 0x14C: case 0x168:
      if (user.effects[ProtectRate] > 1 || target.effects[HyperBeam] > 0) {
        score -= 90;
      } else {
        if (skill >= kSkillMedium) score -= user.effects[ProtectRate] * 40;
        if (user.turn_count == 0) score += 50;
        if (target.effects[TwoTurnAttack] >= 0) score += 30;
        if (m.code == 0x168) score += 20;
      }
      break;
    case 0x036:  // Shift Gear
      if (at_max(user, kAtk) && at_max(user, kSpeed)) {
        score -= 90;
        break;
      }
      score -= (user.stages[kAtk] + user.stages[kSpeed]) * 10;
      if (skill >= kSkillMedium) {
        if (has_physical(user)) score += 20;
        else if (skill >= kSkillHigh) score -= 90;
      }
      if (skill >= kSkillHigh && slower_but_close(user, target, skill)) score += 30;
      break;
    case 0x037: {  // Acupressure
      int avg = 0;
      bool can_change = false;
      for (int s = 0; s < kBStatCount; ++s) {
        if (at_max(target, static_cast<BStat>(s))) continue;
        avg -= target.stages[s];
        can_change = true;
      }
      if (!can_change) {
        score -= 90;
      } else {
        if (avg < 0) avg = fdiv(avg, 2);
        score += avg * 10;
      }
      break;
    }
    case 0x040:  // Flatter
      if (!target.can_confuse(&user, false)) score -= 90;
      else if (target.stages[kSpAtk] < 0) score += 30;
      break;
    case 0x04E:  // Captivate
      if (user.gender == 2 || target.gender == 2 || user.gender == target.gender ||
          target.has_active_ability("OBLIVIOUS"_h)) {
        score -= 90;
      } else if (mv::status_move(m)) {
        if (!target.can_lower_stat_stage(kSpAtk, &user)) {
          score -= 90;
          break;
        }
        if (user.turn_count == 0) score += 40;
        score += target.stages[kSpAtk] * 20;
        if (skill >= kSkillMedium) {
          if (has_special(target)) score += 20;
          else if (skill >= kSkillHigh) score -= 90;
        }
      } else {
        if (user.turn_count == 0) score += 10;
        if (target.stages[kSpAtk] > 0) score += 20;
        if (skill >= kSkillMedium && has_special(target)) score += 30;
      }
      break;
    case 0x057: {  // Power Trick
      if (skill < kSkillMedium) {
        score -= 30;
        break;
      }
      const int a = rough_stat(user, kAtk, skill), d = rough_stat(user, kDef, skill);
      score += a == d || user.effects[PowerTrick] ? -90 : d > a ? 30 : -30;
      break;
    }
    case 0x058: case 0x059: {  // Power Split, Guard Split
      if (skill < kSkillMedium) {
        score -= 30;
        break;
      }
      const BStat s1 = m.code == 0x058 ? kAtk : kDef, s2 = m.code == 0x058 ? kSpAtk : kSpDef;
      const int a1 = rough_stat(user, s1, skill), a2 = rough_stat(user, s2, skill);
      const int o1 = rough_stat(target, s1, skill), o2 = rough_stat(target, s2, skill);
      score += a1 < o1 && a2 < o2 ? 50 : a1 + a2 < o1 + o2 ? 30 : -50;
      break;
    }
    case 0x05A:  // Pain Split
      score += target.effects[Substitute] > 0 || user.hp >= (user.hp + target.hp) / 2 ? -90 : 40;
      break;
    case 0x05D: {  // Sketch
      if (user.effects[Transform] || target.last_regular_move_used < 0) {
        score -= 90;
        break;
      }
      MoveInfo mi;
      if (!battle.data->move(static_cast<uint16_t>(target.last_regular_move_used), &mi)) break;
      const uint16_t c = function_code(mi);
      if (c == 0x002 || c == 0x014 || c == 0x05D) score -= 90;
      break;
    }
    case 0x061:  // Soak
      if (target.effects[Substitute] > 0 || !target.can_change_type() || !target.has_other_type(t.WATER)) score -= 90;
      break;
    case 0x063:  // Simple Beam
      if (target.effects[Substitute] > 0 || (skill >= kSkillMedium && target.unstoppable_ability()))
        score -= 90;
      break;
    case 0x065:  // Role Play
      score -= 40;
      if (skill >= kSkillMedium &&
          (!target.ability || user.ability == target.ability || in(user.ability, {"MULTITYPE"_h, "RKSSYSTEM"_h}) ||
           in(target.ability, {"FLOWERGIFT"_h, "FORECAST"_h, "ILLUSION"_h, "IMPOSTER"_h, "MULTITYPE"_h, "RKSSYSTEM"_h,
                               "TRACE"_h, "WONDERGUARD"_h, "ZENMODE"_h})))
        score -= 90;
      if (skill >= kSkillHigh && user.opposes(target.index) && in(target.ability, {"TRUANT"_h, "SLOWSTART"_h})) score -= 90;
      break;
    case 0x066:  // Entrainment
      score -= 40;
      if (target.effects[Substitute] > 0) {
        score -= 90;
      } else if (skill >= kSkillMedium) {
        if (!user.ability || user.ability == target.ability ||
            in(target.ability, {"MULTITYPE"_h, "RKSSYSTEM"_h, "TRUANT"_h}) ||
            in(user.ability, {"FLOWERGIFT"_h, "FORECAST"_h, "ILLUSION"_h, "IMPOSTER"_h, "MULTITYPE"_h, "RKSSYSTEM"_h,
                              "TRACE"_h, "ZENMODE"_h}))
          score -= 90;
        if (skill >= kSkillHigh && user.opposes(target.index) && in(user.ability, {"TRUANT"_h, "SLOWSTART"_h})) score += 90;
      }
      break;
    case 0x067: {  // Skill Swap
      score -= 40;
      if (skill >= kSkillMedium &&
          (user.ability == target.ability ||
           in(user.ability, {"ILLUSION"_h, "MULTITYPE"_h, "RKSSYSTEM"_h, "WONDERGUARD"_h}) ||
           in(target.ability, {"ILLUSION"_h, "MULTITYPE"_h, "RKSSYSTEM"_h, "WONDERGUARD"_h})))
        score -= 90;
      if (skill < kSkillHigh) break;
      if (user.opposes(target.index)) {
        if (in(target.ability, {"TRUANT"_h, "SLOWSTART"_h})) score -= 90;
        else if (in(user.ability, {"TRUANT"_h, "SLOWSTART"_h})) score += 90;
      }
      if (user.ability != user.original_ability) score -= 180;  // not twice
      else if (user.ability == "NORMALIZE"_h && user.has_type(t.GHOST)) score += 90;
      break;
    }
    case 0x068:  // Gastro Acid
      if (target.effects[Substitute] > 0 || target.effects[GastroAcid] ||
          (skill >= kSkillHigh && in(target.ability, {"MULTITYPE"_h, "RKSSYSTEM"_h, "SLOWSTART"_h, "TRUANT"_h})))
        score -= 90;
      break;
    case 0x0B8:
      if (user.effects[Imprison]) score -= 90;
      break;
    case 0x0BB:
      if (target.effects[HealBlock] > 0) score -= 90;
      break;
    case 0x0DF:  // Heal Pulse
      if (user.opposes(target.index)) score -= 100;
      else if (target.hp < target.totalhp / 2 && target.effects[Substitute] == 0) score += 60;
      break;
    case 0x0E3: case 0x0E4: score -= 70; break;
    case 0x16F:  // Pollen Puff
      if (target.opposes(user.index)) break;
      if (target.hp == target.totalhp || (skill >= kSkillMedium && !target.can_heal()))
        score -= 90;
      else
        score += 50 - target.hp * 100 / target.totalhp;
      break;
    case 0x115:  // Focus Punch
      if (target.effects[HyperBeam] > 0) score += 50;
      if (target.hp <= target.totalhp / 2) score -= 35;
      if (target.hp <= target.totalhp / 4) score -= 70;
      break;
    case 0x118: {  // Gravity
      if (battle.field_effects[Gravity] > 0) {
        score -= 90;
        break;
      }
      if (skill < kSkillMedium) break;
      auto air = [&](Battler& b) {
        return 20 * ((b.effects[SkyDrop] >= 0) + (b.effects[MagnetRise] > 0) + (b.effects[Telekinesis] > 0) +
                     b.has_type(t.FLYING) + b.has_active_ability("LEVITATE"_h) + b.has_active_item("AIRBALLOON"_h));
      };
      score += air(target) - air(user) - 30;
      if (target.in_two_turn_attack({0x0C9, 0x0CC, 0x0CE})) score += 20;
      break;
    }
    case 0x123:  // Synchronoise
      if (!target.has_type(user.type1) && !target.has_type(user.type2)) score -= 90;
      break;
    case 0x136:
      if (user.stages[kDef] < 0) score += 20;
      break;
    case 0x137: case 0x15C: {  // Magnetic Flux, Gear Up (sic: only once both stats are full)
      const BStat s1 = m.code == 0x137 ? kDef : kAtk, s2 = m.code == 0x137 ? kSpDef : kSpAtk;
      bool has_effect = at_max(user, s1) && at_max(user, s2);
      each_ally(user, [&](Battler& b) {
        if (at_max(b, s1) && at_max(b, s2)) return;
        has_effect = true;
        score -= (b.stages[s1] + b.stages[s2]) * 10;
      });
      score -= has_effect ? (user.stages[s1] + user.stages[s2]) * 10 : 90;
      break;
    }
    case 0x13A: score += fdiv((target.stages[kAtk] + target.stages[kSpAtk]) * 10, 2); break;
    case 0x13E: case 0x13F: {  // Rototiller, Flower Shield
      const bool attack = m.code == 0x13E;
      int count = 0;
      for (Battler& b : battle.battlers) {
        if (b.fainted() || !b.has_type(t.GRASS)) continue;
        if (attack ? b.airborne() || (at_max(b, kAtk) && at_max(b, kSpAtk)) : at_max(b, kDef)) continue;
        ++count;
        if (user.opposes(b.index)) score -= 20;
        else score -= (attack ? user.stages[kAtk] + user.stages[kSpAtk] : user.stages[kDef]) * 10;
      }
      if (count == 0) score -= 95;
      break;
    }
    case 0x140: {  // Venom Drench
      int count = 0;
      for (Battler& b : battle.battlers) {
        if (b.fainted() || b.status != Status::Poison) continue;
        if (b.stages[kAtk] <= -6 && b.stages[kSpAtk] <= -6 && b.stages[kSpeed] <= -6) continue;
        ++count;
        score += user.opposes(b.index) ? (user.stages[kAtk] + user.stages[kSpAtk] + user.stages[kSpeed]) * 10 : -20;
      }
      if (count == 0) score -= 95;
      break;
    }
    case 0x142:
      if (target.has_type(t.GHOST)) score -= 90;
      break;
    case 0x143:
      if (target.has_type(t.GRASS)) score -= 90;
      break;
    case 0x150:  // Fell Stinger
      if (!at_max(user, kAtk) && target.hp <= target.totalhp / 4) score += 20;
      break;
    case 0x153:
      if (battle.side_effects[user.opposing_side()][StickyWeb]) score -= 95;
      break;
    case 0x157: score -= 90; break;
    case 0x158:
      if (!user.belched()) score -= 90;
      break;
    case 0x159: {  // Toxic Thread
      const bool poison = target.can_poison(&user, false), slow = target.can_lower_stat_stage(kSpeed, &user);
      if (!poison && !slow) {
        score -= 90;
        break;
      }
      if (poison) {
        score += 30;
        if (skill >= kSkillMedium) {
          if (target.hp <= target.totalhp / 4) score += 30;
          if (target.hp <= target.totalhp / 8) score += 50;
          if (target.effects[Yawn] > 0) score -= 40;
        }
        if (skill >= kSkillHigh) {
          if (rough_stat(target, kDef, skill) > 100) score += 10;
          if (rough_stat(target, kSpDef, skill) > 100) score += 10;
          if (target.has_active_ability_any({"GUTS"_h, "MARVELSCALE"_h, "TOXICBOOST"_h})) score -= 40;
        }
      }
      if (slow) {
        score += target.stages[kSpeed] * 10;
        if (skill >= kSkillHigh && slower_but_close(user, target, skill)) score += 30;
      }
      break;
    }
    case 0x15B:  // Purify
      if (target.status == Status::None || (user.hp == user.totalhp && target.opposes(user.index))) {
        score -= 90;
      } else {
        score += (user.totalhp - user.hp) * 50 / user.totalhp;
        if (target.opposes(user.index)) score -= 30;
      }
      break;
    case 0x15E: score += user.effects[LaserFocus] > 0 ? -90 : 40; break;
    case 0x162:
      if (!user.has_type(t.FIRE)) score -= 90;
      break;
    case 0x16A:
      if (target.ally_count() == 0) score -= 90;
      break;
    case 0x16D:  // Shore Up
      if (user.hp == user.totalhp || (skill >= kSkillMedium && !user.can_heal())) {
        score -= 90;
      } else {
        score += 50 - user.hp * 100 / user.totalhp;
        if (battle.pb_weather() == Weather::Sandstorm) score += 30;
      }
      break;
    case 0x0AE:
      score -= 40;
      if (skill >= kSkillHigh) {
        bool copyable = false;
        if (target.last_regular_move_used >= 0) {
          MoveInfo mi;
          battle.data->move(static_cast<uint16_t>(target.last_regular_move_used), &mi);
          copyable = (mi.flags >> ('e' - 'a')) & 1;
        }
        if (!copyable) score -= 100;
      }
      break;
    case 0x0B9:
      if (target.effects[Disable] > 0) score -= 90;
      break;
    case 0x0B7:
      if (target.effects[Torment]) score -= 90;
      break;
    case 0x11A:
      if (target.effects[Telekinesis] > 0 || target.effects[Ingrain] || target.effects[SmackDown]) score -= 90;
      break;
    case 0x090: case 0x120: break;
    case 0x0BA:
      if (target.effects[Taunt] > 0) score -= 90;
      break;
    case 0x0BC: {
      const int a = rough_stat(user, kSpeed, skill), o = rough_stat(target, kSpeed, skill);
      if (target.effects[Encore] > 0) {
        score -= 90;
      } else if (a > o) {
        if (target.last_regular_move_used < 0) {
          score -= 90;
        } else {
          MoveInfo mi;
          battle.data->move(static_cast<uint16_t>(target.last_regular_move_used), &mi);
          const Target tg = static_cast<Target>(mi.target);
          if (mi.category == kStatus && (tg == Target::User || tg == Target::BothSides)) {
            score += 60;
          } else if (mi.category != kStatus && tg == Target::NearOther &&
                     type_mod(battle, mi.type == kNoType ? -1 : mi.type, target, user) == 0) {
            score += 60;
          }
        }
      }
      break;
    }
    case 0x0C7:
      if (user.effects[FocusEnergy] > 0) score += 20;
      if (skill >= kSkillHigh && !target.has_active_ability("INNERFOCUS"_h) && target.effects[Substitute] == 0) score += 20;
      break;
    case 0x0CF: case 0x0D0:
      if (target.effects[Trapping] == 0) score += 40;
      break;
    case 0x0D4:
      if (user.hp <= user.totalhp / 4)
        score -= 90;
      else if (user.hp <= user.totalhp / 2)
        score -= 50;
      break;
    case 0x0D5: case 0x0D6:
      if (user.hp == user.totalhp || (skill >= kSkillMedium && !user.can_heal())) {
        score -= 90;
      } else {
        score += 50;
        score -= user.hp * 100 / user.totalhp;
      }
      break;
    case 0x05B:
      if (battle.side_effects[user.own_side()][Tailwind] > 0) score -= 90;
      break;
    case 0x0D7:
      if (battle.pos_effects[user.index][Wish] > 0) score -= 90;
      break;
    case 0x0E5:
      if (able_non_active(battle, user.index) == 0 || target.effects[PerishSong] > 0) score -= 90;
      break;
    case 0x0E6: case 0x0E7:
      score += 50;
      score -= user.hp * 100 / user.totalhp;
      if (user.hp <= user.totalhp / 10) score += 30;
      break;
    case 0x10F:
      if (target.effects[Nightmare] || target.effects[Substitute] > 0 || target.status != Status::Sleep) {
        score -= 90;
      } else {
        if (target.status_count <= 1) score -= 90;
        if (target.status_count > 3) score += 50;
      }
      break;
    case 0x0D8:
      if (user.hp == user.totalhp || (skill >= kSkillMedium && !user.can_heal())) {
        score -= 90;
      } else {
        switch (battle.pb_weather()) {
          case Weather::Sun: case Weather::HarshSun: score += 30; break;
          case Weather::None: break;
          default: score -= 30; break;
        }
        score += 50;
        score -= user.hp * 100 / user.totalhp;
      }
      break;
    case 0x0D9:
      if (user.hp == user.totalhp || !user.can_sleep(&user, false, nullptr, true)) {
        score -= 90;
      } else {
        score += 70;
        score -= user.hp * 140 / user.totalhp;
        if (user.status != Status::None) score += 30;
      }
      break;
    case 0x0DA:
      if (user.effects[AquaRing]) score -= 90;
      break;
    case 0x0DB:
      if (user.effects[Ingrain]) score -= 90;
      break;
    case 0x0DC:
      if (target.effects[LeechSeed] >= 0)
        score -= 90;
      else if (skill >= kSkillMedium && target.has_type(t.GRASS))
        score -= 90;
      else if (user.turn_count == 0)
        score += 60;
      break;
    case 0x0DD:
      if (skill >= kSkillHigh && target.has_active_ability("LIQUIDOOZE"_h))
        score -= 70;
      else if (user.hp <= user.totalhp / 2)
        score += 20;
      break;
    case 0x0E0: {
      const int reserves = able_non_active(battle, user.index);
      const int foes = able_non_active(battle, user.index ^ 1);
      if (battle.check_global_ability("DAMP"_h))
        score -= 100;
      else if (skill >= kSkillMedium && reserves == 0 && foes > 0)
        score -= 100;
      else if (skill >= kSkillHigh && reserves == 0 && foes == 0)
        score += 80;
      else
        score -= user.hp * 100 / user.totalhp;
      break;
    }
    case 0x0E8:
      if (user.hp > user.totalhp / 2) score -= 25;
      if (skill >= kSkillMedium) {
        if (user.effects[ProtectRate] > 1) score -= 90;
        if (target.effects[HyperBeam] > 0) score -= 90;
      } else {
        score -= user.effects[ProtectRate] * 40;
      }
      break;
    case 0x0E9:
      if (target.hp == 1)
        score -= 90;
      else if (target.hp <= target.totalhp / 8)
        score -= 60;
      else if (target.hp <= target.totalhp / 4)
        score -= 30;
      break;
    case 0x0EA:
      if (battle.trainer_battle()) score -= 100;
      break;
    case 0x0EB: {
      if (target.effects[Ingrain] || (skill >= kSkillHigh && target.has_active_ability("SUCTIONCUPS"_h))) {
        score -= 90;
      } else {
        int ch = 0;
        for (int i = 0; i < battle.party_size(target.index); ++i)
          if (battle.can_switch_lax(target.index, i)) ++ch;
        if (ch == 0) score -= 90;
      }
      if (score > 20) {
        const int32_t* side = battle.side_effects[target.own_side()];
        if (side[Spikes] > 0) score += 50;
        if (side[ToxicSpikes] > 0) score += 50;
        if (side[StealthRock]) score += 50;
      }
      break;
    }
    case 0x0EC:
      if (!target.effects[Ingrain] && !(skill >= kSkillHigh && target.has_active_ability("SUCTIONCUPS"_h))) {
        const int32_t* side = battle.side_effects[target.own_side()];
        if (side[Spikes] > 0) score += 40;
        if (side[ToxicSpikes] > 0) score += 40;
        if (side[StealthRock]) score += 40;
      }
      break;
    case 0x0ED:
      if (!battle.can_choose_non_active(user.index)) {
        score -= 80;
      } else {
        if (user.effects[Confusion] > 0) score -= 40;
        int total = 0;
        for (int s = 0; s < kBStatCount; ++s) total += user.stages[s];
        if (total <= 0 || user.turn_count == 0) {
          score -= 60;
        } else {
          score += total * 10;
          if (!has_damaging(user)) score += 75;
        }
      }
      break;
    case 0x0EF:
      if (target.effects[MeanLook] >= 0) score -= 90;
      break;
    case 0x0F0:
      if (skill >= kSkillHigh && target.item) score += 20;
      break;
    case 0x0F1:
      if (skill >= kSkillHigh)
        score += !user.item && target.item ? 40 : -90;
      else
        score -= 80;
      break;
    case 0x0F2:
      if (!user.item && !target.item) {
        score -= 90;
      } else if (skill >= kSkillHigh && target.has_active_ability("STICKYHOLD"_h)) {
        score -= 90;
      } else if (has_burden(user)) {
        score += 50;
      } else if (!user.item && target.item) {
        MoveInfo mi;
        if (user.last_move_used >= 0 && battle.data->move(static_cast<uint16_t>(user.last_move_used), &mi) &&
            function_code(mi) == 0x0F2)
          score -= 30;
      }
      break;
    case 0x0F3:
      if (!user.item || target.item)
        score -= 90;
      else
        score += has_burden(user) ? 50 : -80;
      break;
    case 0x0F4: case 0x0F5:
      if (target.effects[Substitute] == 0 && skill >= kSkillHigh && battle.item_is_berry(target.item)) score += 30;
      break;
    case 0x0F6: score += !user.recycle_item() || user.item ? -80 : 30; break;
    case 0x0F8:
      if (target.effects[Embargo] > 0) score -= 90;
      break;
    case 0x0F9:
      if (battle.field_effects[MagicRoom] > 0)
        score -= 90;
      else if (!user.item && target.item)
        score += 30;
      break;
    case 0x0FA: score -= 25; break;
    case 0x0FB: score -= 30; break;
    case 0x051: {  // Haze
      if (skill < kSkillMedium) break;
      int stages = 0;
      for (Battler& b : battle.battlers) {
        if (b.fainted()) continue;
        int total = 0;
        for (int s = kAtk; s <= kEvasion; ++s) total += b.stages[s];
        stages += b.opposes(user.index) ? total : -total;
      }
      score += stages * 10;
      break;
    }
    case 0x064:  // Worry Seed
      if (target.effects[Substitute] > 0) {
        score -= 90;
      } else if (skill >= kSkillMedium) {
        if (target.unstoppable_ability() || target.ability == "TRUANT"_h || target.ability == "INSOMNIA"_h) score -= 90;
      }
      break;
    case 0x06E:  // Endeavor
      if (user.hp >= target.hp)
        score -= 90;
      else if (user.hp < target.hp / 2)
        score += 50;
      break;
    case 0x0DE:  // Dream Eater
      if (target.status != Status::Sleep)
        score -= 100;
      else if (skill >= kSkillHigh && target.has_active_ability("LIQUIDOOZE"_h))
        score -= 70;
      else if (user.hp <= user.totalhp / 2)
        score += 20;
      break;
    case 0x0F7:
      if (!user.item || !user.item_active() || user.unlosable_item(user.item) || ball_index(user.item) >= 0) score -= 90;
      break;
    case 0x0FC: score -= 40; break;
    case 0x0FE:  // Flare Blitz
      score -= 30;
      if (target.can_burn(&user, false)) {
        score += 30;
        if (skill >= kSkillHigh &&
            (target.has_active_ability("GUTS"_h) || target.has_active_ability("MARVELSCALE"_h) ||
             target.has_active_ability("QUICKFEET"_h) || target.has_active_ability("FLAREBOOST"_h)))
          score -= 40;
      }
      break;
    case 0x0FF: case 0x101: case 0x102: {  // Sunny Day, Sandstorm, Hail
      const Weather w = m.code == 0x0FF ? Weather::Sun : m.code == 0x101 ? Weather::Sandstorm : Weather::Hail;
      if (battle.check_global_ability("AIRLOCK"_h) || battle.check_global_ability("CLOUDNINE"_h) ||
          battle.pb_weather() == w) {
        score -= 90;
      } else if (w == Weather::Sun) {
        for (int i = 0; i < user.move_count; ++i)
          if (mv::damaging(user.moves[i]) && is(user.moves[i].type(), t.FIRE)) score += 20;
      }
      break;
    }
    case 0x103: {  // Spikes
      const int layers = battle.side_effects[user.opposing_side()][Spikes];
      if (layers >= 3 || !any_opposing_can_choose_non_active(battle, user)) {
        score -= 90;
      } else {
        score += 10 * able_non_active(battle, user.index ^ 1);
        score += layers == 0 ? 40 : layers == 1 ? 26 : 13;
      }
      break;
    }
    case 0x100:
      if (battle.check_global_ability("AIRLOCK"_h) || battle.check_global_ability("CLOUDNINE"_h)) {
        score -= 90;
      } else if (battle.pb_weather() == Weather::Rain) {
        score -= 90;
      } else {
        for (int i = 0; i < user.move_count; ++i)
          if (mv::damaging(user.moves[i]) && is(user.moves[i].type(), t.WATER)) score += 20;
      }
      break;
    case 0x104: {
      const int ts = battle.side_effects[user.opposing_side()][ToxicSpikes];
      if (ts >= 2) {
        score -= 90;
      } else if (!any_opposing_can_choose_non_active(battle, user)) {
        score -= 90;
      } else {
        score += 8 * able_non_active(battle, user.index ^ 1);
        score += ts == 0 ? 26 : 13;
      }
      break;
    }
    case 0x105:
      if (battle.side_effects[user.opposing_side()][StealthRock]) {
        score -= 90;
      } else if (!any_opposing_can_choose_non_active(battle, user)) {
        score -= 90;
      } else {
        score += 10 * able_non_active(battle, user.index ^ 1);
      }
      break;
    case 0x10A: {
      const int32_t* side = battle.side_effects[user.opposing_side()];
      if (side[AuroraVeil] > 0) score += 20;
      if (side[Reflect] > 0) score += 20;
      if (side[LightScreen] > 0) score += 20;
      break;
    }
    case 0x10B:
      score += 10 * (user.stages[kAccuracy] - target.stages[kEvasion]);
      break;
    case 0x10C:
      if (user.effects[Substitute] > 0 || user.hp <= user.totalhp / 4) score -= 90;
      break;
    case 0x10D:
      if (user.has_type(t.GHOST)) {
        if (target.effects[Curse]) {
          score -= 90;
        } else if (user.hp <= user.totalhp / 2) {
          if (able_non_active(battle, user.index) == 0) {
            score -= 90;
          } else {
            score -= 50;
            score -= 30;  // switchStyle: the battle is in Switch style
          }
        }
      } else {
        int avg = user.stages[kSpeed] * 10;
        avg -= user.stages[kAtk] * 10;
        avg -= user.stages[kDef] * 10;
        score += fdiv(avg, 3);
      }
      break;
    case 0x10E: score -= 40; break;
    case 0x110:
      if (user.effects[Trapping] > 0) score += 30;
      if (user.effects[LeechSeed] >= 0) score += 30;
      if (able_non_active(battle, user.index) > 0) {
        const int32_t* side = battle.side_effects[user.own_side()];
        if (side[Spikes] > 0) score += 80;
        if (side[ToxicSpikes] > 0) score += 80;
        if (side[StealthRock]) score += 80;
      }
      break;
    case 0x111:
      if (battle.pos_effects[target.index][FutureSightCounter] > 0)
        score -= 100;
      else if (able_non_active(battle, user.index) == 0)
        score -= 70;
      break;
    case 0x112: {
      int avg = 0;
      avg -= user.stages[kDef] * 10;
      avg -= user.stages[kSpDef] * 10;
      score += fdiv(avg, 2);
      if (user.effects[Stockpile] >= 3)
        score -= 80;
      else if (user.has_move_function(0x113) || user.has_move_function(0x114))
        score += 20;
      break;
    }
    case 0x113:
      if (user.effects[Stockpile] == 0) score -= 100;
      break;
    case 0x114:
      if (user.effects[Stockpile] == 0) {
        score -= 90;
      } else if (user.hp == user.totalhp) {
        score -= 90;
      } else {
        static const int kMult[4] = {0, 25, 50, 100};
        const int mult = kMult[user.effects[Stockpile] > 3 ? 3 : user.effects[Stockpile]];
        score += mult;
        score -= user.hp * mult * 2 / user.totalhp;
      }
      break;
    case 0x117:
      if (user.ally_count() == 0) score -= 90;
      break;
    case 0x119:
      if (user.effects[MagnetRise] > 0 || user.effects[Ingrain] || user.effects[SmackDown]) score -= 90;
      break;
    case 0x11C:
      if (skill >= kSkillMedium) {
        if (target.effects[MagnetRise] > 0) score += 20;
        if (target.effects[Telekinesis] > 0) score += 20;
        if (target.in_two_turn_attack({0x0C9, 0x0CC})) score += 20;
        if (target.has_type(t.FLYING)) score += 20;
        if (target.has_active_ability("LEVITATE"_h)) score += 20;
        if (target.has_active_item("AIRBALLOON"_h)) score += 20;
      }
      break;
    case 0x139:
      if (!target.can_lower_stat_stage(kAtk, &user)) {
        score -= 90;
      } else {
        score += target.stages[kAtk] * 20;
        if (skill >= kSkillMedium) {
          if (has_physical(target))
            score += 20;
          else if (skill >= kSkillHigh)
            score -= 90;
        }
      }
      break;
    case 0x13D:
      if (!target.can_lower_stat_stage(kSpAtk, &user)) {
        score -= 90;
      } else {
        if (user.turn_count == 0) score += 40;
        score += target.stages[kSpAtk] * 20;
      }
      break;
    case 0x14F:
      if (skill >= kSkillHigh && target.has_active_ability("LIQUIDOOZE"_h))
        score -= 80;
      else if (user.hp <= user.totalhp / 2)
        score += 40;
      break;
    default:
      break;
  }
  return score;
}

// --- 004_AI_Move -------------------------------------------------------------------

// pbGetMoveScoreDamage
double move_score_damage(double score, Move& m, Battler& user, Battler& target, int skill) {
  if (score <= 0 || check_move_immunity(score, m, user, target, skill)) return 0;
  const int base = move_base_damage(m, user, target, skill);
  double real = rough_damage(m, user, target, skill, base);
  const int acc = rough_accuracy(m, user, target, skill);
  real *= acc / 100.0;
  // Upstream multiplies by 2/3, which is integer 0 in Ruby.
  if (mv::charging_turn_move(m) || m.code == 0x0C2) real *= 0;
  if (skill >= kSkillMedium) {
    if (!target.has_active_ability("INNERFOCUS"_h) && !target.has_active_ability("SHIELDDUST"_h) &&
        target.effects[Substitute] == 0) {
      const bool kings_rock = m.flag('f') && user.has_active_item_any({"KINGSROCK"_h, "RAZORFANG"_h});
      if (kings_rock || (user.has_active_ability("STENCH"_h) && !mv::flinching(m))) real *= 1.3;
    }
  }
  double pct = real * 100.0 / target.hp;
  if (user.level - 10 > target.level) pct *= 1.2;
  if (pct > 120) pct = 120;
  if (pct > 100) pct += 40;
  return score + static_cast<int>(pct);
}

struct MoveChoice {
  int idx, score, target;
};

// pbRegisterMoveTrainer
void register_move_trainer(Battle& battle, Battler& user, int idx_move, MoveChoice* choices, int* n, int skill) {
  Move& m = user.moves[idx_move];
  const Target t = mv::target(m, user);
  const int nt = target_num_targets(t);
  if (nt > 1) {
    int total = 0;
    for (Battler& b : battle.battlers) {
      if (b.fainted() || !battle.move_can_target(user.index, b.index, t)) continue;
      const int s = TrainerAi::move_score(battle, m, user, b, skill);
      total += b.opposes(user.index) ? s : -s;
    }
    if (total > 0) choices[(*n)++] = {idx_move, total, -1};
  } else if (nt == 0) {
    const int s = TrainerAi::move_score(battle, m, user, user, skill);
    if (s > 0) choices[(*n)++] = {idx_move, s, -1};
  } else {
    const bool targets_foe = target_can_target_one_foe(t);
    int best = -1, best_target = -1;
    for (Battler& b : battle.battlers) {
      if (b.fainted() || !battle.move_can_target(user.index, b.index, t)) continue;
      if (targets_foe && !b.opposes(user.index)) continue;
      const int s = TrainerAi::move_score(battle, m, user, b, skill);
      if (s > 0 && s > best) best = s, best_target = b.index;  // sort! by score, first of the best
    }
    if (best_target >= 0) choices[(*n)++] = {idx_move, best, best_target};
  }
}

int owner_skill(Battle& battle, int idx) {
  if (battle.wild_battle() && battle.opposes(idx)) return 0;
  const Trainer* t = battle.owner(idx);
  return t ? t->skill : 0;
}

// pbEnemyShouldWithdrawEx?
bool should_withdraw(Battle& battle, int idx, bool force_switch) {
  if (battle.wild_battle()) return false;
  bool should = force_switch;
  int baton_pass = -1;
  int move_type = -1;
  const int skill = owner_skill(battle, idx);
  Battler& battler = battle.battlers[idx];
  const MonData& d = *battle.data;
  if (!should && battler.turn_count > 0 && skill >= kSkillHigh) {
    Battler& target = *battler.direct_opposing(true);
    if (!target.fainted() && target.last_move_used >= 0) {
      const int dl = target.level - battler.level;
      if ((dl < 0 ? -dl : dl) <= 6) {
        MoveInfo mi;
        d.move(static_cast<uint16_t>(target.last_move_used), &mi);
        move_type = mi.type == kNoType ? -1 : mi.type;
        const int mod = type_mod(battle, move_type, target, battler);
        if (mod > kNormalEffective && mi.power > 50) {
          const int chance = mi.power > 70 ? 30 : 20;
          should = ai_random(battle, 100) < chance;
        }
      }
    }
  }
  if (!battle.can_choose_any_move(idx) && battler.turn_count >= 5) should = true;
  if (skill >= kSkillHigh && battler.effects[PerishSong] == 1) {
    for (int i = 0; i < battler.move_count; ++i) {
      if (battler.moves[i].code != 0x0ED) continue;
      if (!battle.can_choose_move(idx, i, false)) continue;
      baton_pass = i;
      break;
    }
  }
  if (battler.status == Status::Poison && battler.status_count > 0 && skill >= kSkillHigh) {
    const int toxic_hp = battler.totalhp / 16;
    const int next_toxic = toxic_hp * (battler.effects[Toxic] + 1);
    if (battler.hp <= next_toxic && battler.hp > toxic_hp * 2)
      if (ai_random(battle, 100) < 80) should = true;
  }
  if (battler.effects[Encore] > 0 && skill >= kSkillMedium) {
    const int enc = battler.encored_move_index();
    if (enc >= 0) {
      int sum = 0, count = 0;
      for (Battler& b : battle.battlers) {
        if (b.fainted() || !b.opposes(idx)) continue;
        sum += TrainerAi::move_score(battle, battler.moves[enc], battler, b, skill);
        ++count;
      }
      if (count > 0 && sum / count <= 20)
        if (ai_random(battle, 100) < 80) should = true;
    }
  }
  {
    Battler& opp = *battler.direct_opposing();
    if (battle.side_size[idx & 1 ? 0 : 1] == 1 && !opp.fainted() && skill >= kSkillHigh) {
      if (opp.effects[HyperBeam] > 0 || (opp.has_active_ability("TRUANT"_h) && opp.effects[Truant]))
        if (ai_random(battle, 100) < 80) should = false;
    }
  }
  if (battler.effects[PerishSong] == 1) should = true;
  if (!should) return false;
  int list[kMaxSideParty];
  int n = 0;
  for (int i = 0; i < battle.party_size(idx); ++i) {
    if (!battle.can_switch(idx, i)) continue;
    const Pokemon& pkmn = battle.party_of(idx)[i];
    if (battler.effects[PerishSong] != 1) {
      const int spikes = battle.side_effects[battler.own_side()][Spikes];
      if (spikes > 0) {
        static const int kDmg[3] = {8, 6, 4};
        if (pkmn.hp <= pkmn.stats[mon::kHp] / kDmg[spikes > 3 ? 2 : spikes - 1]) {
          // Upstream then asks a Pokemon (not a battler) for its ability and
          // would raise; no move sets Spikes in scope.
          mon::Species sp;
          mon::compose(d, pkmn.body, pkmn.head, &sp);
          if (sp.type1 != battle.T.FLYING && sp.type2 != battle.T.FLYING) continue;
        }
      }
    }
    auto unshift = [&](int v) {
      for (int k = n; k > 0; --k) list[k] = list[k - 1];
      list[0] = v;
      ++n;
    };
    if (move_type >= 0 && type_mod(battle, move_type, battler, battler) == 0) {  // sic: battler vs itself
      int weight = 65;
      if (type_mod_pokemon(battle, pkmn, *battler.direct_opposing(true)) > kNormalEffective) weight = 85;
      if (ai_random(battle, 100) < weight) unshift(i);
    } else if (move_type >= 0 && type_mod(battle, move_type, battler, battler) < kNormalEffective) {
      int weight = 40;
      if (type_mod_pokemon(battle, pkmn, *battler.direct_opposing(true)) > kNormalEffective) weight = 60;
      if (ai_random(battle, 100) < weight) unshift(i);
    } else {
      list[n++] = i;
    }
  }
  if (n > 0) {
    if (baton_pass >= 0 && battle.register_move(idx, baton_pass, false)) return true;
    if (battle.register_switch(idx, list[0])) return true;
  }
  return false;
}

// pbChooseMoves
void choose_moves(Battle& battle, int idx) {
  Battler& user = battle.battlers[idx];
  const bool wild = battle.wild_battle() && battle.opposes(idx);
  const int skill = owner_skill(battle, idx);
  MoveChoice choices[4];
  int n = 0;
  for (int i = 0; i < user.move_count; ++i) {
    if (!battle.can_choose_move(idx, i, false)) continue;
    if (wild)
      choices[n++] = {i, 100, -1};
    else
      register_move_trainer(battle, user, i, choices, &n, skill);
  }
  int total = 0, max_score = 0;
  for (int i = 0; i < n; ++i) {
    total += choices[i].score;
    if (max_score < choices[i].score) max_score = choices[i].score;
  }
  if (!wild && skill >= kSkillHigh && max_score > 100) {
    int scores[4];
    for (int i = 0; i < n; ++i) scores[i] = choices[i].score;
    if (std_dev(scores, n) >= 40 && ai_random(battle, 100) < 90) {
      MoveChoice preferred[8];
      int pn = 0;
      for (int i = 0; i < n; ++i) {
        const MoveChoice& c = choices[i];
        if (c.score < 200 && c.score < max_score * 0.8) continue;
        preferred[pn++] = c;
        if (c.score == max_score) preferred[pn++] = c;  // doubly prefer the best move
      }
      if (pn > 0) {
        const MoveChoice& c = preferred[ai_random(battle, pn)];
        battle.register_move(idx, c.idx, false);
        if (c.target >= 0) battle.register_target(idx, c.target);
        return;
      }
    }
  }
  if (!wild && skill >= kSkillHigh) {
    bool bad = false;
    if ((max_score <= 20 && user.turn_count > 2) || (max_score <= 40 && user.turn_count > 5))
      if (ai_random(battle, 100) < 80) bad = true;
    if (!bad && total < 100 && user.turn_count > 1) {
      bad = true;
      for (int i = 0; i < n; ++i)
        if (mv::damaging(user.moves[choices[i].idx])) {
          bad = false;
          break;
        }
      if (bad && ai_random(battle, 100) < 10) bad = false;
    }
    if (bad && should_withdraw(battle, idx, true)) return;
  }
  if (n == 0) {
    for (int i = 0; i < user.move_count; ++i)
      if (battle.can_choose_move(idx, i, false)) choices[n++] = {i, 100, -1};
    if (n == 0) battle.auto_choose_move(idx);  // Struggle
  }
  int r = ai_random(battle, total);
  for (int i = 0; i < n; ++i) {
    r -= choices[i].score;
    if (r >= 0) continue;
    battle.register_move(idx, choices[i].idx, false);
    if (choices[i].target >= 0) battle.register_target(idx, choices[i].target);
    break;
  }
}

}  // namespace

int TrainerAi::move_score(Battle& battle, Move& m, Battler& user, Battler& target, int skill) {
  if (skill < kSkillMinimum) skill = kSkillMinimum;
  const int fc = function_code_score(100, m, user, target, skill);
  if (fc <= 0) return 0;
  double score = fc;
  if (skill >= kSkillMedium) {
    if (able_non_active(battle, user.index) == 0) {
      if (!(skill >= kSkillHigh && able_non_active(battle, target.index) > 0)) {
        if (mv::status_move(m))
          score /= 1.5;
        else if (target.hp <= target.totalhp / 2)
          score *= 1.5;
      }
    }
    if (skill >= kSkillHigh && m.info.accuracy > 0 && (target.semi_invulnerable() || target.effects[SkyDrop] >= 0)) {
      bool miss = true;
      if (user.has_active_ability("NOGUARD"_h) || target.has_active_ability("NOGUARD"_h)) miss = false;
      if (miss && rough_stat(user, kSpeed, skill) > rough_stat(target, kSpeed, skill)) {
        if (target.effects[SkyDrop] >= 0) {
          if (mv::hits_flying(m)) miss = false;
        } else if (target.in_two_turn_attack({0x0C9, 0x0CC, 0x0CE})) {
          if (mv::hits_flying(m)) miss = false;
        } else if (target.in_two_turn_attack({0x0CA})) {
          if (mv::hits_digging(m)) miss = false;
        } else if (target.in_two_turn_attack({0x0CB})) {
          if (mv::hits_diving(m)) miss = false;
        }
      }
      if (miss) score -= 80;
    }
    if (user.has_active_item_any({"CHOICEBAND"_h, "CHOICESPECS"_h, "CHOICESCARF"_h})) {
      if (m.info.power >= 60)
        score += 60;
      else if (mv::damaging(m))
        score += 30;
      else
        score += m.code == 0x0F2 ? 70 : -60;
    }
    if (user.status == Status::Sleep && !mv::usable_when_asleep(m)) {
      for (int i = 0; i < user.move_count; ++i)
        if (mv::usable_when_asleep(user.moves[i])) {
          score -= 60;
          break;
        }
    }
    if (user.status == Status::Frozen) {
      if (thaws_user(m)) {
        score += 40;
      } else {
        for (int i = 0; i < user.move_count; ++i)
          if (thaws_user(user.moves[i])) {
            score -= 60;
            break;
          }
      }
    }
    if (target.status == Status::Frozen) {
      // sic: any of the user's moves that does NOT thaw counts
      for (int i = 0; i < user.move_count; ++i)
        if (!thaws_user(user.moves[i])) {
          score -= 60;
          break;
        }
    }
  }
  if (mv::damaging(m)) {
    score = move_score_damage(score, m, user, target, skill);
  } else {
    score -= 10;
    const int acc = rough_accuracy(m, user, target, skill);
    score *= acc / 100.0;
    if (score <= 10 && skill >= kSkillHigh) score = 0;
  }
  int r = static_cast<int>(score);  // to_i truncates
  return r < 0 ? 0 : r;
}

void TrainerAi::choose_command(Battle& battle, int idx) {
  if (battle.enemy_use_item(idx)) return;
  if (should_withdraw(battle, idx, false)) return;
  choose_moves(battle, idx);
}

int TrainerAi::choose_new_enemy(Battle& battle, int idx) {
  int best = -1, best_sum = 0;
  for (int i = 0; i < battle.party_size(idx); ++i) {
    if (!battle.can_switch_lax(idx, i)) continue;
    const Pokemon& p = battle.party_of(idx)[i];
    int sum = 0;
    for (int k = 0; k < mon::kMaxMoves; ++k) {
      if (p.moves[k] == kNone16) continue;
      MoveInfo mi;
      battle.data->move(p.moves[k], &mi);
      if (mi.power == 0) continue;
      for (Battler& b : battle.battlers) {
        if (b.fainted() || !b.opposes(idx)) continue;
        int ts[3] = {-1, -1, -1};
        b.types(ts, true);
        sum += eff_calc(battle, mi.type == kNoType ? -1 : mi.type, ts[0], ts[1], ts[2]);
      }
    }
    if (best == -1 || sum > best_sum) {
      best = i;
      best_sum = sum;
    }
  }
  return best;
}

}  // namespace pif::battle
