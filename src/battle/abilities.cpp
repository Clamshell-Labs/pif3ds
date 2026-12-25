// Ability handlers (003_BattleHandlers_Abilities) for the abilities the
// in-scope species can have. USE_ABILITY_SPLASH is true upstream, so the
// splash variants of every message are the ones ported.
// Imposter is not ported yet.
#include "battle/abilities.h"

#include <algorithm>

#include "battle/battle.h"
#include "battle/move.h"

namespace pif::battle {

namespace {

const TypeIds& T(const Battler& b) { return b.battle->T; }
bool sunny(Weather w) { return w == Weather::Sun || w == Weather::HarshSun; }
bool rainy(Weather w) { return w == Weather::Rain || w == Weather::HeavyRain; }
bool is(int type, int want) { return want >= 0 && type == want; }

// Effectiveness.calculate
int effectiveness(const Battle& battle, int atk, int t1, int t2, int t3) {
  auto one = [&](int d) { return static_cast<int>(battle.data->effectiveness(static_cast<uint8_t>(atk), static_cast<uint8_t>(d))); };
  const int m1 = one(t1);
  const int m2 = (t2 >= 0 && t1 != t2) ? one(t2) : 2;
  const int m3 = (t3 >= 0 && t1 != t3 && t2 != t3) ? one(t3) : 2;
  return m1 * m2 * m3;
}

// pbBattleMoveImmunityStatAbility
bool immunity_stat(Battler& user, Battler& target, int move_type, int immune_type, BStat stat, int inc) {
  if (user.index == target.index) return false;
  if (!is(move_type, immune_type)) return false;
  Battle& battle = *target.battle;
  battle.show_ability_splash(target);
  if (target.can_raise_stat_stage(stat, &target))
    target.raise_stat_stage(stat, inc, &target);
  else
    battle.displayf("It doesn't affect {1}...", target.this_name(true));
  battle.hide_ability_splash(target);
  return true;
}

// pbBattleMoveImmunityHealAbility
bool immunity_heal(Battler& user, Battler& target, int move_type, int immune_type) {
  if (user.index == target.index) return false;
  if (!is(move_type, immune_type)) return false;
  Battle& battle = *target.battle;
  battle.show_ability_splash(target);
  if (target.can_heal() && target.recover_hp(target.totalhp / 4) > 0)
    battle.displayf("{1}'s HP was restored.", target.this_name());
  else
    battle.displayf("It doesn't affect {1}...", target.this_name(true));
  battle.hide_ability_splash(target);
  return true;
}

// pbBattleWeatherAbility
void weather_ability(Weather w, Battler& b) {
  Battle& battle = *b.battle;
  if (battle.weather == Weather::HarshSun || battle.weather == Weather::HeavyRain ||
      battle.weather == Weather::StrongWinds)
    return;
  if (battle.weather == w) return;
  battle.show_ability_splash(b);
  battle.start_weather(&b, w, false);  // FIXED_DURATION_WEATHER_FROM_ABILITY is gen 6+
}

// eachOtherSideBattler
template <typename F>
void each_opposing(Battler& b, F&& f) {
  for (Battler& o : b.battle->battlers)
    if (!o.fainted() && o.opposes(b.index)) f(o);
}

// Whether an ally's ability is one of these.
bool ally_has(const Battler& b, std::initializer_list<uint32_t> abilities) {
  for (Battler& o : b.battle->battlers)
    if (!o.fainted() && o.index != b.index && !o.opposes(b.index) && o.has_active_ability_any(abilities)) return true;
  return false;
}

}  // namespace

bool ability_implemented(uint32_t a) {
  switch (a) {
    case 0: case "ADAPTABILITY"_h: case "DANCER"_h: case "AFTERMATH"_h: case "AIRLOCK"_h: case "ANALYTIC"_h: case "ANGERPOINT"_h:
    case "ANTICIPATION"_h: case "ARENATRAP"_h: case "BATTLEARMOR"_h: case "BIGPECKS"_h: case "BLAZE"_h:
    case "CHLOROPHYLL"_h: case "CLEARBODY"_h: case "CLOUDNINE"_h: case "COMPOUNDEYES"_h: case "CUTECHARM"_h:
    case "DAMP"_h: case "DEFIANT"_h: case "DOWNLOAD"_h: case "DROUGHT"_h: case "DRYSKIN"_h: case "EARLYBIRD"_h:
    case "EFFECTSPORE"_h: case "FILTER"_h: case "FLAMEBODY"_h: case "FLASHFIRE"_h: case "FOREWARN"_h:
    case "FRIENDGUARD"_h: case "FRISK"_h: case "GLUTTONY"_h: case "GUTS"_h: case "HARVEST"_h: case "HEALER"_h:
    case "HUSTLE"_h: case "HYDRATION"_h: case "HYPERCUTTER"_h: case "ICEBODY"_h: case "ILLUMINATE"_h:
    case "IMMUNITY"_h: case "INFILTRATOR"_h: case "INNERFOCUS"_h: case "INSOMNIA"_h: case "INTIMIDATE"_h:
    case "IRONFIST"_h: case "JUSTIFIED"_h: case "KEENEYE"_h: case "LEAFGUARD"_h: case "LEVITATE"_h:
    case "LIGHTNINGROD"_h: case "LIMBER"_h: case "LIQUIDOOZE"_h: case "MAGICGUARD"_h: case "MAGNETPULL"_h:
    case "MARVELSCALE"_h: case "MOLDBREAKER"_h: case "MOXIE"_h: case "MULTISCALE"_h: case "NATURALCURE"_h:
    case "NOGUARD"_h: case "OBLIVIOUS"_h: case "OVERCOAT"_h: case "OVERGROW"_h: case "OWNTEMPO"_h:
    case "PICKUP"_h: case "POISONPOINT"_h: case "POISONTOUCH"_h: case "PRESSURE"_h: case "QUICKFEET"_h:
    case "RAINDISH"_h: case "RATTLED"_h: case "RECKLESS"_h: case "REFRIGERATE"_h: case "REGENERATOR"_h:
    case "RIVALRY"_h: case "ROCKHEAD"_h: case "RUNAWAY"_h: case "SANDFORCE"_h: case "SANDRUSH"_h:
    case "SANDVEIL"_h: case "SCRAPPY"_h: case "SERENEGRACE"_h: case "SHEDSKIN"_h: case "SHEERFORCE"_h:
    case "SHELLARMOR"_h: case "SHIELDDUST"_h: case "SKILLLINK"_h: case "SNIPER"_h: case "SNOWCLOAK"_h:
    case "SNOWWARNING"_h: case "SOLARPOWER"_h: case "SOUNDPROOF"_h: case "SPEEDBOOST"_h: case "STATIC"_h:
    case "STEADFAST"_h: case "STENCH"_h: case "STICKYHOLD"_h: case "STORMDRAIN"_h: case "STRONGJAW"_h:
    case "STURDY"_h: case "SUCTIONCUPS"_h: case "SWARM"_h: case "SWEETVEIL"_h: case "SWIFTSWIM"_h:
    case "SYNCHRONIZE"_h: case "TANGLEDFEET"_h: case "TECHNICIAN"_h: case "THICKFAT"_h: case "TINTEDLENS"_h:
    case "TORRENT"_h: case "TRACE"_h: case "UNAWARE"_h: case "UNBURDEN"_h: case "UNNERVE"_h:
    case "VITALSPIRIT"_h: case "VOLTABSORB"_h: case "WATERABSORB"_h: case "WATERVEIL"_h: case "WEAKARMOR"_h:
    case "DAZZLING"_h: case "DRIZZLE"_h: case "MOODY"_h: case "PICKPOCKET"_h: case "PIXILATE"_h:
    case "POISONHEAL"_h: case "QUEENLYMAJESTY"_h: case "SOLIDROCK"_h: case "TERAVOLT"_h: case "TURBOBLAZE"_h:
    case "WHITESMOKE"_h: case "WONDERGUARD"_h: case "WONDERSKIN"_h:
    case "COMPETITIVE"_h: case "CURSEDBODY"_h: case "FLUFFY"_h: case "HUGEPOWER"_h: case "IRONBARBS"_h:
    case "MAGMAARMOR"_h: case "PRANKSTER"_h: case "PUREPOWER"_h: case "ROUGHSKIN"_h: case "SANDSTREAM"_h:
    case "SHADOWTAG"_h: case "SUPERLUCK"_h: case "MERCILESS"_h: case "MAGICBOUNCE"_h: case "SIMPLE"_h: case "TRUANT"_h:
    case "PLUS"_h: case "MINUS"_h: case "TELEPATHY"_h:
    case "HONEYGATHER"_h:  // overworld only
    case "BADDREAMS"_h: case "BULLETPROOF"_h: case "COLORCHANGE"_h: case "CONTRARY"_h: case "DISGUISE"_h:
    case "EMERGENCYEXIT"_h: case "FLAREBOOST"_h: case "GALEWINGS"_h: case "GOOEY"_h: case "HEAVYMETAL"_h:
    case "ILLUSION"_h: case "IMPOSTER"_h: case "INNARDSOUT"_h: case "KLUTZ"_h: case "LIGHTMETAL"_h:
    case "MAGICIAN"_h: case "MOTORDRIVE"_h: case "MULTITYPE"_h: case "MUMMY"_h: case "PRISMARMOR"_h:
    case "PROTEAN"_h: case "SAPSIPPER"_h: case "SLOWSTART"_h: case "STALL"_h: case "STANCECHANGE"_h:
    case "STEELWORKER"_h: case "SHIELDSDOWN"_h: case "TANGLINGHAIR"_h: case "WATERCOMPACTION"_h: case "WIMPOUT"_h:
      return true;
    default:
      return false;
  }
}

double ability_speed_calc(const Battler& b, double mult) {
  const Weather w = b.battle->pb_weather();
  switch (b.ability) {
    case "CHLOROPHYLL"_h: return sunny(w) ? mult * 2 : mult;
    case "QUICKFEET"_h: return b.status != Status::None ? mult * 1.5 : mult;
    case "SANDRUSH"_h: return w == Weather::Sandstorm ? mult * 2 : mult;
    case "SLOWSTART"_h: return b.effects[SlowStart] > 0 ? mult / 2 : mult;
    case "SWIFTSWIM"_h: return rainy(w) ? mult * 2 : mult;
    case "UNBURDEN"_h: return b.effects[Unburden] && !b.item ? mult * 2 : mult;
    default: return mult;
  }
}

// StatusImmunityAbilityNonIgnorable: Minior's Meteor Form, even against Mold Breaker.
bool shields_up(const Battler& b) {
  const uint16_t meteor = b.battle->data->species_by_hash("MINIOR_M"_h);
  return b.ability == "SHIELDSDOWN"_h && b.pokemon && meteor && (b.pokemon->body == meteor || b.pokemon->head == meteor);
}

bool ability_status_immunity(const Battler& b, Status s) {
  switch (b.ability) {
    case "IMMUNITY"_h: return s == Status::Poison;
    case "INSOMNIA"_h: case "SWEETVEIL"_h: case "VITALSPIRIT"_h: return s == Status::Sleep;
    case "LEAFGUARD"_h: return sunny(b.battle->pb_weather());
    case "LIMBER"_h: return s == Status::Paralysis;
    case "MAGMAARMOR"_h: return s == Status::Frozen;
    case "WATERVEIL"_h: return s == Status::Burn;
    default: return shields_up(b);
  }
}

void ability_on_status_inflicted(Battler& b, Battler* user, Status s) {
  if (b.ability != "SYNCHRONIZE"_h) return;
  if (!user || user->index == b.index) return;
  Battle& battle = *b.battle;
  switch (s) {
    case Status::Poison:
      if (user->can_synchronize_status(Status::Poison, &b)) {
        battle.show_ability_splash(b);
        user->poison(nullptr, nullptr, b.status_count > 0);
        battle.hide_ability_splash(b);
      }
      break;
    case Status::Burn:
      if (user->can_synchronize_status(Status::Burn, &b)) {
        battle.show_ability_splash(b);
        user->burn(nullptr, nullptr);
        battle.hide_ability_splash(b);
      }
      break;
    case Status::Paralysis:
      if (user->can_synchronize_status(Status::Paralysis, &b)) {
        battle.show_ability_splash(b);
        user->paralyze(nullptr, nullptr);
        battle.hide_ability_splash(b);
      }
      break;
    default: break;
  }
}

void ability_status_cure(Battler& b) {
  Battle& battle = *b.battle;
  Status cures = Status::None;
  switch (b.ability) {
    case "IMMUNITY"_h: cures = Status::Poison; break;
    case "INSOMNIA"_h: case "VITALSPIRIT"_h: cures = Status::Sleep; break;
    case "LIMBER"_h: cures = Status::Paralysis; break;
    case "MAGMAARMOR"_h: cures = Status::Frozen; break;
    case "WATERVEIL"_h: cures = Status::Burn; break;
    case "OBLIVIOUS"_h:
      if (b.effects[Attract] < 0) return;  // gen 5: Taunt is not cured
      battle.show_ability_splash(b);
      b.effects[Attract] = -1;  // pbCureAttract
      battle.displayf("{1} got over its infatuation.", b.this_name());
      battle.hide_ability_splash(b);
      return;
    case "OWNTEMPO"_h:
      if (b.effects[Confusion] == 0) return;
      battle.show_ability_splash(b);
      b.cure_confusion();
      battle.displayf("{1} snapped out of its confusion.", b.this_name());
      battle.hide_ability_splash(b);
      return;
    default: return;
  }
  if (b.status != cures) return;
  battle.show_ability_splash(b);
  b.cure_status(true);
  battle.hide_ability_splash(b);
}

bool ability_stat_loss_immunity(Battler& b, BStat s, bool show) {
  Battle& battle = *b.battle;
  BStat only;
  switch (b.ability) {
    case "CLEARBODY"_h: case "WHITESMOKE"_h:
      if (show) {
        battle.show_ability_splash(b);
        battle.displayf("{1}'s stats cannot be lowered!", b.this_name());
        battle.hide_ability_splash(b);
      }
      return true;
    case "BIGPECKS"_h: only = kDef; break;
    case "HYPERCUTTER"_h: only = kAtk; break;
    case "KEENEYE"_h: only = kAccuracy; break;
    default: return false;
  }
  if (s != only) return false;
  if (show) {
    battle.show_ability_splash(b);
    battle.displayf("{1}'s {2} cannot be lowered!", b.this_name(), stat_name(s));
    battle.hide_ability_splash(b);
  }
  return true;
}

void ability_on_stat_loss(Battler& b, BStat, Battler* user) {
  if (b.ability != "DEFIANT"_h && b.ability != "COMPETITIVE"_h) return;
  if (user && !user->opposes(b.index)) return;
  b.raise_stat_stage_by_ability(b.ability == "DEFIANT"_h ? kAtk : kSpAtk, 2, &b, true);
}

void ability_on_flinch(Battler& b) {
  if (b.ability == "STEADFAST"_h) b.raise_stat_stage_by_ability(kSpeed, 1, &b, true);
}

bool ability_move_immunity_target(Battler& user, Battler& target, Move& m, int type) {
  Battle& battle = *target.battle;
  switch (target.ability) {
    case "FLASHFIRE"_h:
      if (user.index == target.index) return false;
      if (!is(type, T(target).FIRE)) return false;
      battle.show_ability_splash(target);
      if (!target.effects[FlashFire]) {
        target.effects[FlashFire] = 1;
        battle.displayf("The power of {1}'s Fire-type moves rose!", target.this_name(true));
      } else {
        battle.displayf("It doesn't affect {1}...", target.this_name(true));
      }
      battle.hide_ability_splash(target);
      return true;
    case "LIGHTNINGROD"_h: return immunity_stat(user, target, type, T(target).ELECTRIC, kSpAtk, 1);
    case "STORMDRAIN"_h: return immunity_stat(user, target, type, T(target).WATER, kSpAtk, 1);
    case "MOTORDRIVE"_h: return immunity_stat(user, target, type, T(target).ELECTRIC, kSpeed, 1);
    case "SAPSIPPER"_h: return immunity_stat(user, target, type, T(target).GRASS, kAtk, 1);
    case "TELEPATHY"_h:
      if (mv::status_move(m) || user.index == target.index || target.opposes(user.index)) return false;
      battle.show_ability_splash(target);
      battle.displayf("{1} avoids attacks by its ally Pokémon!", target.this_name(true));
      battle.hide_ability_splash(target);
      return true;
    case "SOUNDPROOF"_h: case "BULLETPROOF"_h:
      if (!m.flag(target.ability == "SOUNDPROOF"_h ? 'k' : 'n')) return false;
      battle.show_ability_splash(target);
      battle.displayf("It doesn't affect {1}...", target.this_name(true));
      battle.hide_ability_splash(target);
      return true;
    case "WONDERGUARD"_h:
      if (mv::status_move(m) || type < 0 || target.damage_state.type_mod > kNormalEffective) return false;
      battle.show_ability_splash(target);
      battle.displayf("It doesn't affect {1}...", target.this_name(true));
      battle.hide_ability_splash(target);
      return true;
    case "VOLTABSORB"_h: return immunity_heal(user, target, type, T(target).ELECTRIC);
    case "WATERABSORB"_h: case "DRYSKIN"_h: return immunity_heal(user, target, type, T(target).WATER);
    default: return false;
  }
}

int ability_base_type_modifier(Battler& user, Move& m, int type) {
  if (user.ability == "REFRIGERATE"_h && is(type, T(user).NORMAL) && T(user).ICE >= 0) {
    m.power_boost = true;
    return T(user).ICE;
  }
  if (user.ability == "PIXILATE"_h && is(type, T(user).NORMAL) && T(user).FAIRY >= 0) {
    m.power_boost = true;
    return T(user).FAIRY;
  }
  return type;
}

void ability_accuracy_user(AccuracyMods& mods, Battler& user, Battler&, Move& m, int) {
  switch (user.ability) {
    case "COMPOUNDEYES"_h: mods.accuracy_multiplier *= 1.3; break;
    case "HUSTLE"_h: if (mv::physical(m)) mods.accuracy_multiplier *= 0.8; break;
    case "NOGUARD"_h: mods.base_accuracy = 0; break;
    case "UNAWARE"_h: if (mv::damaging(m)) mods.evasion_stage = 0; break;
    default: break;  // Keen Eye ignores evasion only in gen 6+
  }
}

void ability_accuracy_target(AccuracyMods& mods, Battler& user, Battler& target, Move& m, int type) {
  const Weather w = target.battle->pb_weather();
  switch (target.ability) {
    case "LIGHTNINGROD"_h: if (is(type, T(target).ELECTRIC)) mods.base_accuracy = 0; break;
    case "STORMDRAIN"_h: if (is(type, T(target).WATER)) mods.base_accuracy = 0; break;
    case "NOGUARD"_h: mods.base_accuracy = 0; break;
    case "SANDVEIL"_h: if (w == Weather::Sandstorm) mods.evasion_multiplier *= 1.25; break;
    case "SNOWCLOAK"_h: if (w == Weather::Hail) mods.evasion_multiplier *= 1.25; break;
    case "TANGLEDFEET"_h: if (target.effects[Confusion] > 0) mods.accuracy_multiplier /= 2; break;
    case "UNAWARE"_h: if (mv::damaging(m)) mods.accuracy_stage = 0; break;
    case "WONDERSKIN"_h:
      if (mv::status_move(m) && user.opposes(target.index) && mods.base_accuracy > 50) mods.base_accuracy = 50;
      break;
    default: break;
  }
}

void ability_damage_user(Battler& user, Battler& target, Move& m, DamageMults& mults, int base, int type) {
  const TypeIds& t = T(user);
  const Weather w = user.battle->pb_weather();
  const bool pinch = user.hp <= user.totalhp / 3;
  switch (user.ability) {
    case "PIXILATE"_h: case "REFRIGERATE"_h: if (m.power_boost) mults.base *= 1.2; break;  // Aerilate family
    case "ANALYTIC"_h: {
      const Choice& c = user.battle->choices[target.index];
      if ((c.kind != Choice::UseMove && c.kind != Choice::Shift) || target.moved_this_round()) mults.base *= 1.3;
      break;
    }
    case "BLAZE"_h: if (pinch && is(type, t.FIRE)) mults.attack *= 1.5; break;
    case "FLASHFIRE"_h: if (user.effects[FlashFire] && is(type, t.FIRE)) mults.attack *= 1.5; break;
    case "GUTS"_h: if (user.status != Status::None && mv::physical(m)) mults.attack *= 1.5; break;
    case "HUGEPOWER"_h: case "PUREPOWER"_h: if (mv::physical(m)) mults.attack *= 2; break;
    case "HUSTLE"_h: if (mv::physical(m)) mults.attack *= 1.5; break;
    case "IRONFIST"_h: if (m.flag('j')) mults.base *= 1.2; break;
    case "PLUS"_h: case "MINUS"_h:
      if (mv::special(m) && ally_has(user, {"PLUS"_h, "MINUS"_h})) mults.attack *= 1.5;
      break;
    case "OVERGROW"_h: if (pinch && is(type, t.GRASS)) mults.attack *= 1.5; break;
    case "RECKLESS"_h: if (mv::recoil(m)) mults.base *= 1.2; break;
    case "RIVALRY"_h:
      if (user.gender != 2 && target.gender != 2) mults.base *= user.gender == target.gender ? 1.25 : 0.75;
      break;
    case "SANDFORCE"_h:
      if (w == Weather::Sandstorm && (is(type, t.ROCK) || is(type, t.GROUND) || is(type, t.STEEL))) mults.base *= 1.3;
      break;
    case "SHEERFORCE"_h: if (m.info.effect_chance > 0) mults.base *= 1.3; break;
    case "SOLARPOWER"_h: if (mv::special(m) && sunny(w)) mults.attack *= 1.5; break;
    case "SNIPER"_h: if (target.damage_state.critical) mults.final_ *= 1.5; break;
    case "STRONGJAW"_h: if (m.flag('i')) mults.base *= 1.5; break;
    case "FLAREBOOST"_h: if (user.status == Status::Burn && mv::special(m)) mults.base *= 1.5; break;
    case "SLOWSTART"_h: if (user.effects[SlowStart] > 0 && mv::physical(m)) mults.attack /= 2; break;
    case "STEELWORKER"_h: if (is(type, t.STEEL)) mults.attack *= 1.5; break;
    case "SWARM"_h: if (pinch && is(type, t.BUG)) mults.attack *= 1.5; break;
    case "TECHNICIAN"_h:
      if (user.index != target.index && m.id != user.battle->struggle.id && base * mults.base <= 60) mults.base *= 1.5;
      break;
    case "TINTEDLENS"_h: if (target.damage_state.type_mod < kNormalEffective) mults.final_ *= 2; break;
    case "TORRENT"_h: if (pinch && is(type, t.WATER)) mults.attack *= 1.5; break;
    default: break;
  }
}

void ability_damage_target(Battler&, Battler& target, Move& m, DamageMults& mults, int, int type) {
  const TypeIds& t = T(target);
  switch (target.ability) {
    case "DRYSKIN"_h: if (is(type, t.FIRE)) mults.base *= 1.25; break;
    case "FILTER"_h: case "SOLIDROCK"_h: case "PRISMARMOR"_h: if (target.damage_state.type_mod > kNormalEffective) mults.final_ *= 0.75; break;
    case "FLUFFY"_h:
      if (is(type, t.FIRE)) mults.final_ *= 2;
      if (m.flag('a')) mults.final_ /= 2;
      break;
    case "MARVELSCALE"_h: if (target.status != Status::None && mv::physical(m)) mults.defense *= 1.5; break;
    case "MULTISCALE"_h: if (target.hp == target.totalhp) mults.final_ /= 2; break;
    case "THICKFAT"_h: if (is(type, t.FIRE) || is(type, t.ICE)) mults.base /= 2; break;
    default: break;
  }
}

int ability_critical_user(const Battler& user, const Battler& target, int c) {
  if (user.ability == "MERCILESS"_h) return target.status == Status::Poison ? 99 : c;
  return user.ability == "SUPERLUCK"_h ? c + 1 : c;
}

int ability_critical_target(Battler&, Battler& target, int c) {
  if (target.ability == "BATTLEARMOR"_h || target.ability == "SHELLARMOR"_h) return -1;
  return c;
}

void ability_target_on_hit(Battler& user, Battler& target, Move& m) {
  Battle& battle = *target.battle;
  const TypeIds& t = T(target);
  switch (target.ability) {
    case "AFTERMATH"_h: {
      if (!target.fainted()) return;
      if (!mv::contact(m, user)) return;
      battle.show_ability_splash(target);
      if (!battle.mold_breaker) {
        Battler* damp = battle.check_global_ability("DAMP"_h);
        if (damp) {
          battle.show_ability_splash(*damp);
          battle.displayf("{1} cannot use {2}!", target.this_name(), target.ability_name());
          battle.hide_ability_splash(*damp);
          battle.hide_ability_splash(target);
          return;
        }
      }
      if (user.takes_indirect_damage(true) && user.affected_by_contact_effect(true)) {
        user.reduce_hp(user.totalhp / 4, false);
        battle.displayf("{1} was caught in the aftermath!", user.this_name());
      }
      battle.hide_ability_splash(target);
      return;
    }
    case "GOOEY"_h: case "TANGLINGHAIR"_h:
      if (mv::contact(m, user)) user.lower_stat_stage_by_ability(kSpeed, 1, &target, true, true);
      return;
    case "ILLUSION"_h:
      if (target.effects[Illusion] < 0) return;
      target.end_illusion();
      battle.displayf("{1}'s illusion wore off!", target.this_name());
      battle.set_seen(target);
      return;
    case "INNARDSOUT"_h:
      if (!target.fainted()) return;
      battle.show_ability_splash(target);
      if (user.takes_indirect_damage(true)) {
        user.reduce_hp(target.damage_state.hp_lost, false);
        battle.displayf("{1} is hurt!", user.this_name());
      }
      battle.hide_ability_splash(target);
      return;
    case "MUMMY"_h: {
      if (!mv::contact(m, user) || user.fainted() || user.unstoppable_ability() || user.ability == target.ability) return;
      const bool foe = user.opposes(target.index);
      uint32_t old = 0;
      if (foe) battle.show_ability_splash(target);
      if (user.affected_by_contact_effect(true)) {
        old = user.ability;
        if (foe) battle.show_ability_splash(user);
        user.ability = "MUMMY"_h;
        battle.displayf("{1}'s Ability became {2}!", user.this_name(), user.ability_name());
        if (foe) battle.hide_ability_splash(user);
      }
      if (foe) battle.hide_ability_splash(target);
      if (old) user.on_ability_changed(old);
      return;
    }
    case "WATERCOMPACTION"_h:
      if (is(m.calc_type, t.WATER)) target.raise_stat_stage_by_ability(kDef, 2, &target, true);
      return;
    case "ANGERPOINT"_h:
      if (!target.damage_state.critical) return;
      if (!target.can_raise_stat_stage(kAtk, &target)) return;
      battle.show_ability_splash(target);
      target.stages[kAtk] = 6;
      battle.displayf("{1} maxed its {2}!", target.this_name(), stat_name(kAtk));
      battle.hide_ability_splash(target);
      return;
    case "CUTECHARM"_h:
      if (target.fainted()) return;
      if (!mv::contact(m, user)) return;
      if (battle.random(100) >= 30) return;
      battle.show_ability_splash(target);
      if (user.can_attract(&target, true) && user.affected_by_contact_effect(true)) user.attract(target);
      battle.hide_ability_splash(target);
      return;
    case "CURSEDBODY"_h: {
      if (user.fainted() || user.effects[Disable] > 0) return;
      const Move* used = nullptr;
      for (int i = 0; i < user.move_count && !used; ++i)
        if (user.moves[i].id == user.last_regular_move_used) used = &user.moves[i];
      if (!used || (used->pp == 0 && used->total_pp > 0)) return;
      if (battle.random(100) >= 30) return;
      battle.show_ability_splash(target);
      if (!mv::move_failed_aroma_veil(m, target, user, true)) {
        user.effects[Disable] = 3;
        user.effects[DisableMove] = used->id;
        battle.displayf("{1}'s {2} was disabled!", user.this_name(), battle.move_name(used->id));
        battle.hide_ability_splash(target);
        user.item_status_cure_check();
      } else {
        battle.hide_ability_splash(target);
      }
      return;
    }
    case "IRONBARBS"_h: case "ROUGHSKIN"_h:
      if (!mv::contact(m, user)) return;
      battle.show_ability_splash(target);
      if (user.takes_indirect_damage(true) && user.affected_by_contact_effect(true)) {
        user.reduce_hp(user.totalhp / 8, false);
        battle.displayf("{1} is hurt!", user.this_name());
      }
      battle.hide_ability_splash(target);
      return;
    case "EFFECTSPORE"_h: {
      if (!mv::contact(m, user)) return;
      if (battle.random(100) >= 30) return;
      const int r = battle.random(3);
      if (r == 0 && user.status == Status::Sleep) return;
      if (r == 1 && user.status == Status::Poison) return;
      if (r == 2 && user.status == Status::Paralysis) return;
      battle.show_ability_splash(target);
      if (user.affected_by_powder(true) && user.affected_by_contact_effect(true)) {
        if (r == 0) {
          if (user.can_sleep(&target, true)) user.sleep();
        } else if (r == 1) {
          if (user.can_poison(&target, true)) user.poison(&target);
        } else {
          if (user.can_paralyze(&target, true)) user.paralyze(&target);
        }
      }
      battle.hide_ability_splash(target);
      return;
    }
    case "FLAMEBODY"_h:
      if (!mv::contact(m, user)) return;
      if (user.status == Status::Burn || battle.random(100) >= 30) return;
      battle.show_ability_splash(target);
      if (user.can_burn(&target, true) && user.affected_by_contact_effect(true)) user.burn(&target);
      battle.hide_ability_splash(target);
      return;
    case "JUSTIFIED"_h:
      if (!is(m.calc_type, t.DARK)) return;
      target.raise_stat_stage_by_ability(kAtk, 1, &target, true);
      return;
    case "POISONPOINT"_h:
      if (!mv::contact(m, user)) return;
      if (user.status == Status::Poison || battle.random(100) >= 30) return;
      battle.show_ability_splash(target);
      if (user.can_poison(&target, true) && user.affected_by_contact_effect(true)) user.poison(&target);
      battle.hide_ability_splash(target);
      return;
    case "RATTLED"_h:
      if (!is(m.calc_type, t.BUG) && !is(m.calc_type, t.DARK) && !is(m.calc_type, t.GHOST)) return;
      target.raise_stat_stage_by_ability(kSpeed, 1, &target, true);
      return;
    case "STATIC"_h:
      if (!mv::contact(m, user)) return;
      if (user.status == Status::Paralysis || battle.random(100) >= 30) return;
      battle.show_ability_splash(target);
      if (user.can_paralyze(&target, true) && user.affected_by_contact_effect(true)) user.paralyze(&target);
      battle.hide_ability_splash(target);
      return;
    case "WEAKARMOR"_h:
      if (!mv::physical(m)) return;
      if (!target.can_lower_stat_stage(kDef, &target) && !target.can_raise_stat_stage(kSpeed, &target)) return;
      battle.show_ability_splash(target);
      target.lower_stat_stage_by_ability(kDef, 1, &target, false, true);
      target.raise_stat_stage_by_ability(kSpeed, 1, &target, false);  // gen 5: +1
      battle.hide_ability_splash(target);
      return;
    default: return;
  }
}

void ability_user_on_hit(Battler& user, Battler& target, Move& m) {
  if (user.ability != "POISONTOUCH"_h) return;
  Battle& battle = *user.battle;
  if (!m.flag('a')) return;  // contactMove? (not pbContactMove?)
  if (battle.random(100) >= 30) return;
  battle.show_ability_splash(user);
  if (target.has_active_ability("SHIELDDUST"_h) && !battle.mold_breaker) {
    battle.show_ability_splash(target);
    battle.hide_ability_splash(target);
  } else if (target.can_poison(&user, true)) {
    target.poison(&user);
  }
  battle.hide_ability_splash(user);
}

static void magician(Battler& user, TargetList& targets, Move& m) {
  Battle& battle = *user.battle;
  if (battle.future_sight || !mv::damaging(m) || user.item) return;
  if (battle.wild_battle() && user.opposes()) return;
  for (int i = 0; i < targets.n; ++i) {
    Battler& b = *targets.b[i];
    if (b.damage_state.unaffected || b.damage_state.substitute || !b.item) continue;
    if (b.unlosable_item(b.item) || user.unlosable_item(b.item)) continue;
    battle.show_ability_splash(user);
    if (b.has_active_ability("STICKYHOLD"_h)) {
      if (user.opposes(b.index)) battle.show_ability_splash(b);
      battle.displayf("{1}'s item cannot be stolen!", b.this_name());
      if (user.opposes(b.index)) battle.hide_ability_splash(b);
      continue;
    }
    user.set_item(b.item);
    b.set_item(0);
    b.effects[Unburden] = 1;
    if (battle.wild_battle() && !user.initial_item() && user.item == b.initial_item()) {  // kept after the battle
      user.initial_item() = user.item;
      b.initial_item() = 0;
    }
    battle.displayf("{1} stole {2}'s {3}!", user.this_name(), b.this_name(true), user.item_name());
    battle.hide_ability_splash(user);
    user.held_item_trigger_check();
    return;
  }
}

void ability_user_end_of_move(Battler& user, TargetList& targets, Move& m) {
  if (user.ability == "MAGICIAN"_h) return magician(user, targets, m);
  if (user.ability != "MOXIE"_h) return;
  if (user.battle->all_fainted(user.index ^ 1)) return;
  int n = 0;
  for (int i = 0; i < targets.n; ++i)
    if (targets.b[i]->damage_state.fainted) ++n;
  if (n == 0 || !user.can_raise_stat_stage(kAtk, &user)) return;
  user.raise_stat_stage_by_ability(kAtk, n, &user, true);
}

void ability_eor_weather(Battler& b, Weather w) {
  Battle& battle = *b.battle;
  switch (b.ability) {
    case "DRYSKIN"_h:
      if (sunny(w)) {
        battle.show_ability_splash(b);
        b.reduce_hp(b.totalhp / 8, false);
        battle.displayf("{1} was hurt by the sunlight!", b.this_name());
        battle.hide_ability_splash(b);
        b.item_hp_heal_check();
      } else if (rainy(w)) {
        if (!b.can_heal()) return;
        battle.show_ability_splash(b);
        b.recover_hp(b.totalhp / 8);
        battle.displayf("{1}'s HP was restored.", b.this_name());
        battle.hide_ability_splash(b);
      }
      return;
    case "ICEBODY"_h:
    case "RAINDISH"_h:
      if (b.ability == "ICEBODY"_h ? w != Weather::Hail : !rainy(w)) return;
      if (!b.can_heal()) return;
      battle.show_ability_splash(b);
      b.recover_hp(b.totalhp / 16);
      battle.displayf("{1}'s HP was restored.", b.this_name());
      battle.hide_ability_splash(b);
      return;
    case "SOLARPOWER"_h:
      if (!sunny(w)) return;
      battle.show_ability_splash(b);
      b.reduce_hp(b.totalhp / 8, false);
      battle.displayf("{1} was hurt by the sunlight!", b.this_name());
      battle.hide_ability_splash(b);
      b.item_hp_heal_check();
      return;
    default: return;
  }
}

void ability_eor_healing(Battler& b) {
  Battle& battle = *b.battle;
  switch (b.ability) {
    case "HEALER"_h:
      if (battle.random(100) >= 30) return;
      for (Battler& o : battle.battlers) {
        if (o.fainted() || o.index == b.index || o.opposes(b.index) || o.status == Status::None) continue;
        battle.show_ability_splash(b);
        o.cure_status(true);
        battle.hide_ability_splash(b);
      }
      return;
    case "HYDRATION"_h:
      if (b.status == Status::None) return;
      if (!rainy(battle.pb_weather())) return;
      break;
    case "SHEDSKIN"_h:
      if (b.status == Status::None) return;
      if (battle.random(100) >= 30) return;
      break;
    default: return;
  }
  battle.show_ability_splash(b);
  b.cure_status(true);
  battle.hide_ability_splash(b);
}

// TargetAbilityAfterMoveUse: Pickpocket
static void color_change(Battler& b, Move& m) {
  Battle& battle = *b.battle;
  if (b.damage_state.calc_damage == 0 || b.damage_state.substitute) return;
  if (m.calc_type < 0 || battle.type_pseudo(m.calc_type)) return;
  if (b.has_type(m.calc_type) && !b.has_other_type(m.calc_type)) return;
  battle.show_ability_splash(b);
  b.change_types_to(m.calc_type);
  battle.displayf("{1}'s {2} made it the {3} type!", b.this_name(), b.ability_name(),
                  battle.data->type_name(static_cast<uint8_t>(m.calc_type)));
  battle.hide_ability_splash(b);
}

void ability_target_after_move(Battler& b, Battler& user, Move& m, const bool switched[]) {
  if (b.ability == "COLORCHANGE"_h) return color_change(b, m);
  if (b.ability != "PICKPOCKET"_h) return;
  Battle& battle = *b.battle;
  if (battle.wild_battle() && b.opposes()) return;
  if (!mv::contact(m, user) || switched[user.index]) return;
  if (user.effects[Substitute] > 0 || b.damage_state.substitute) return;
  if (b.item || !user.item || user.unlosable_item(user.item) || b.unlosable_item(user.item)) return;
  battle.show_ability_splash(b);
  if (user.has_active_ability("STICKYHOLD"_h)) {
    if (b.opposes(user.index)) battle.show_ability_splash(user);
    battle.displayf("{1}'s item cannot be stolen!", user.this_name());
    if (b.opposes(user.index)) battle.hide_ability_splash(user);
    battle.hide_ability_splash(b);
    return;
  }
  b.set_item(user.item);
  user.set_item(0);
  user.effects[Unburden] = 1;
  // Upstream means to let the player keep it after a wild battle, but compares
  // an id with an item, so the thief gives it back when the battle ends.
  battle.displayf("{1} pickpocketed {2}'s {3}!", b.this_name(), user.this_name(true), b.item_name());
  battle.hide_ability_splash(b);
  b.held_item_trigger_check();
}

// MoveBlockingAbility: Dazzling, Queenly Majesty
bool ability_blocks_move(Battler& bearer, Battler& user, const TargetList& targets) {
  if (bearer.ability != "DAZZLING"_h && bearer.ability != "QUEENLYMAJESTY"_h) return false;
  if (bearer.battle->choices[user.index].priority <= 0 || !bearer.opposes(user.index)) return false;
  for (int i = 0; i < targets.n; ++i)
    if (targets.b[i]->opposes(user.index)) return true;
  return false;
}

static void moody(Battler& b) {
  Battle& battle = *b.battle;
  int up[kBStatCount], down[kBStatCount], ups = 0, downs = 0;
  for (int i = 0; i < kBStatCount; ++i) {
    if (b.can_raise_stat_stage(static_cast<BStat>(i), &b)) up[ups++] = i;
    if (b.can_lower_stat_stage(static_cast<BStat>(i), &b)) down[downs++] = i;
  }
  if (ups == 0 && downs == 0) return;
  battle.show_ability_splash(b);
  if (ups > 0) {
    const int raised = up[battle.random(ups)];
    b.raise_stat_stage_by_ability(static_cast<BStat>(raised), 2, &b, false);
    downs = static_cast<int>(std::remove(down, down + downs, raised) - down);
  }
  if (downs > 0) b.lower_stat_stage_by_ability(static_cast<BStat>(down[battle.random(downs)]), 1, &b, false);
  battle.hide_ability_splash(b);
  if (downs > 0) b.item_stat_restore_check();
}

static void bad_dreams(Battler& b) {
  Battle& battle = *b.battle;
  for (Battler& foe : battle.battlers) {
    if (foe.fainted() || !foe.opposes(b.index) || !foe.near(b) || foe.status != Status::Sleep) continue;
    battle.show_ability_splash(b);
    if (!foe.takes_indirect_damage(true)) continue;
    const int old = foe.hp;
    foe.reduce_hp(foe.totalhp / 8);
    battle.displayf("{1} is tormented!", foe.this_name());
    battle.hide_ability_splash(b);
    foe.item_hp_heal_check();
    foe.abilities_on_damage_taken(old);
    if (foe.fainted()) foe.faint();
  }
}

void ability_eor_effect(Battler& b) {
  if (b.ability == "BADDREAMS"_h) return bad_dreams(b);
  if (b.ability == "MOODY"_h) return moody(b);
  if (b.ability != "SPEEDBOOST"_h) return;
  if (b.turn_count > 0 && b.can_raise_stat_stage(kSpeed, &b)) b.raise_stat_stage_by_ability(kSpeed, 1, &b, true);
}

void ability_eor_gain_item(Battler& b) {
  if (b.item) return;
  Battle& battle = *b.battle;
  if (b.ability == "HARVEST"_h) {
    if (!battle.item_is_berry(b.recycle_item())) return;
    if (!sunny(battle.pb_weather()) && battle.random(100) >= 50) return;
    battle.show_ability_splash(b);
    b.set_item(b.recycle_item());
    b.recycle_item() = 0;
    if (!b.initial_item()) b.initial_item() = b.item;
    battle.displayf("{1} harvested one {2}!", b.this_name(), b.item_name());
  } else if (b.ability == "PICKUP"_h) {
    Battler* from = nullptr;  // whoever used its item last
    for (Battler& o : battle.battlers) {
      if (o.fainted() || o.index == b.index || o.effects[PickupUse] <= (from ? from->effects[PickupUse] : 0)) continue;
      from = &o;
    }
    if (!from || from->effects[PickupItem] == -1) return;
    const uint32_t found = static_cast<uint32_t>(from->effects[PickupItem]);
    battle.show_ability_splash(b);
    b.set_item(found);
    from->effects[PickupItem] = -1;
    from->effects[PickupUse] = 0;
    if (from->recycle_item() == found) from->recycle_item() = 0;
    if (battle.wild_battle() && !b.initial_item() && from->initial_item() == found) {
      b.initial_item() = found;
      from->initial_item() = 0;
    }
    battle.displayf("{1} found one {2}!", b.this_name(), b.item_name());
  } else {
    return;
  }
  battle.hide_ability_splash(b);
  b.held_item_trigger_check();
}

bool ability_trapping_target(Battler& bearer, Battler& switcher) {
  switch (bearer.ability) {
    case "ARENATRAP"_h: return !switcher.airborne();
    case "MAGNETPULL"_h: return switcher.has_type(T(bearer).STEEL);
    case "SHADOWTAG"_h: return !switcher.has_active_ability("SHADOWTAG"_h);
    default: return false;
  }
}

void ability_on_switch_in(Battler& b) {
  Battle& battle = *b.battle;
  switch (b.ability) {
    case "AIRLOCK"_h:
    case "CLOUDNINE"_h:
      battle.show_ability_splash(b);
      battle.display("The effects of the weather disappeared.");
      battle.hide_ability_splash(b);
      return;
    case "IMPOSTER"_h: {
      Battler& o = *b.direct_opposing();
      if (b.effects[Transform] || !o.exists() || o.fainted() || o.effects[Transform] || o.effects[Illusion] >= 0 ||
          o.effects[Substitute] > 0 || o.effects[SkyDrop] >= 0 || o.semi_invulnerable())
        return;
      battle.show_ability_splash(b);
      battle.hide_ability_splash(b);
      b.transform(o);
      return;
    }
    case "SLOWSTART"_h:
      battle.show_ability_splash(b);
      b.effects[SlowStart] = 5;
      battle.displayf("{1} can't get it going!", b.this_name());
      battle.hide_ability_splash(b);
      return;
    case "ANTICIPATION"_h: {
      if (!b.owned_by_player()) return;
      int ts[3];
      const int nt = b.types(ts, true);
      const int t1 = nt > 0 ? ts[0] : -1;
      const int t2 = nt > 1 ? ts[1] : t1;
      const int t3 = nt > 2 ? ts[2] : t2;
      bool found = false;
      each_opposing(b, [&](Battler& o) {
        for (int i = 0; i < o.move_count && !found; ++i) {
          const Move& m = o.moves[i];
          if (mv::status_move(m)) continue;
          if (t1 >= 0) {
            const int eff = effectiveness(battle, m.type(), t1, t2, t3);
            if (eff == 0) continue;
            if (!(eff > kNormalEffective) && m.code != 0x070) continue;
          } else if (m.code != 0x070) {
            continue;
          }
          found = true;
        }
      });
      if (found) {
        battle.show_ability_splash(b);
        battle.displayf("{1} shuddered with anticipation!", b.this_name());
        battle.hide_ability_splash(b);
      }
      return;
    }
    case "DOWNLOAD"_h: {
      int odef = 0, ospdef = 0;
      each_opposing(b, [&](Battler& o) {
        odef += o.defense();
        ospdef += o.spdef();
      });
      b.raise_stat_stage_by_ability(odef < ospdef ? kAtk : kSpAtk, 1, &b, true);
      return;
    }
    case "DRIZZLE"_h: weather_ability(Weather::Rain, b); return;
    case "DROUGHT"_h: weather_ability(Weather::Sun, b); return;
    case "SNOWWARNING"_h: weather_ability(Weather::Hail, b); return;
    case "SANDSTREAM"_h: weather_ability(Weather::Sandstorm, b); return;
    case "FOREWARN"_h: {
      if (!b.owned_by_player()) return;
      int highest = 0;
      const char* names[3 * mon::kMaxMoves];
      int n = 0;
      each_opposing(b, [&](Battler& o) {
        for (int i = 0; i < o.move_count; ++i) {
          const Move& m = o.moves[i];
          int power = m.info.power;
          switch (m.code) {
            case 0x070: power = 160; break;
            case 0x08B: power = 150; break;
            case 0x071: case 0x072: case 0x073: power = 120; break;
            case 0x06A: case 0x06B: case 0x06D: case 0x06E: case 0x06F: case 0x089: case 0x08A: case 0x08C:
            case 0x08D: case 0x090: case 0x096: case 0x097: case 0x098: case 0x09A: power = 80; break;
            default: break;
          }
          if (power < highest) continue;
          if (power > highest) n = 0;
          names[n++] = m.info.name;
          highest = power;
        }
      });
      if (n > 0) {
        battle.show_ability_splash(b);
        const char* nm = names[battle.random(n)];
        battle.displayf("{1} was alerted to {2}!", b.this_name(), nm);
        battle.hide_ability_splash(b);
      }
      return;
    }
    case "INTIMIDATE"_h:
      battle.show_ability_splash(b);
      each_opposing(b, [&](Battler& o) {
        if (!o.near(b)) return;
        o.lower_attack_stat_stage_intimidate(b);
        o.item_intimidated_check();
      });
      battle.hide_ability_splash(b);
      return;
    case "MOLDBREAKER"_h:
      battle.show_ability_splash(b);
      battle.displayf("{1} breaks the mold!", b.this_name());
      battle.hide_ability_splash(b);
      return;
    case "TERAVOLT"_h: case "TURBOBLAZE"_h:
      battle.show_ability_splash(b);
      battle.displayf(b.ability == "TERAVOLT"_h ? "{1} is radiating a bursting aura!" : "{1} is radiating a blazing aura!",
                      b.this_name());
      battle.hide_ability_splash(b);
      return;
    case "PRESSURE"_h:
      battle.show_ability_splash(b);
      battle.displayf("{1} is exerting its pressure!", b.this_name());
      battle.hide_ability_splash(b);
      return;
    case "UNNERVE"_h:
      battle.show_ability_splash(b);
      battle.displayf("{1} is too nervous to eat Berries!", b.opposing_team_name());
      battle.hide_ability_splash(b);
      return;
    case "FRISK"_h: {
      Battler* holders[3];
      int n = 0;
      if (!b.owned_by_player()) return;
      each_opposing(b, [&](Battler& o) {
        if (o.item) holders[n++] = &o;
      });
      if (n == 0) return;
      battle.show_ability_splash(b);
      battle.displayf("{1} frisked the foe and found one {2}!", b.this_name(), holders[battle.random(n)]->item_name());
      battle.hide_ability_splash(b);
      return;
    }
    default: return;  // Imposter is not ported
  }
}

void ability_on_switch_out(Battler& b, bool end_of_battle) {
  switch (b.ability) {
    case "NATURALCURE"_h: b.set_status(Status::None); return;
    case "REGENERATOR"_h:
      if (end_of_battle) return;
      b.recover_hp(b.totalhp / 3, false, false);
      return;
    default: return;
  }
}

bool ability_run_from_battle(Battler& b) { return b.ability == "RUNAWAY"_h; }

}  // namespace pif::battle
