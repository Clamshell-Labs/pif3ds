// PokeBattle_Move: 001_PokeBattle_Move, 002_Move_Usage,
// 003_Move_Usage_Calculations, 004_Move_Effects_Generic and the function
// codes in scope from 005-007_Move_Effects.
#include "battle/items.h"
#include "battle/move.h"

#include <cmath>
#include <cstring>
#include <utility>

#include "battle/abilities.h"

namespace pif::battle {
namespace mv {
namespace {

// The generic class each function code derives from.
enum class Family : uint8_t {
  Plain, Unimplemented, Struggle, Sleep, Poison, Paralysis, Burn, Freeze, Flinch, Confuse, StatUp, MultiStatUp,
  TargetStatDown, TargetMultiStatDown, FixedDamage, TwoTurn, Healing, Recoil, Protect, Weather
};

Family family(uint16_t code) {
  switch (code) {
    case 0x002: return Family::Struggle;
    case 0x003: return Family::Sleep;
    case 0x005: case 0x006: case 0x0BE: return Family::Poison;
    case 0x007: case 0x008: return Family::Paralysis;
    case 0x00A: return Family::Burn;
    case 0x00C: case 0x00D: case 0x135: return Family::Freeze;
    case 0x00F: case 0x010: case 0x011: case 0x012: case 0x078: case 0x175: return Family::Flinch;
    case 0x013: case 0x014: case 0x015: return Family::Confuse;
    case 0x01C: case 0x01D: case 0x01E: case 0x01F: case 0x020: case 0x021: case 0x022: case 0x02E: case 0x02F:
    case 0x030: case 0x031: case 0x032: case 0x033: case 0x034: case 0x038: case 0x039: case 0x136:
      return Family::StatUp;
    case 0x024: case 0x025: case 0x026: case 0x027: case 0x028: case 0x02A: case 0x02B: case 0x02C: case 0x02D:
    case 0x029: case 0x036:
      return Family::MultiStatUp;
    case 0x042: case 0x043: case 0x044: case 0x046: case 0x047: case 0x048: case 0x04B: case 0x04C: case 0x04D:
    case 0x04F: case 0x045: case 0x139: case 0x13D: case 0x04E: case 0x049: case 0x13C:
      return Family::TargetStatDown;
    case 0x04A: case 0x0E2: case 0x13A: case 0x151: return Family::TargetMultiStatDown;
    case 0x06A: case 0x06B: case 0x06C: case 0x06D: case 0x06E: case 0x06F: case 0x070: case 0x071: case 0x072:
    case 0x073: case 0x0D4: case 0x0E1:
      return Family::FixedDamage;
    case 0x0C3: case 0x0C4: case 0x0C5: case 0x0C6: case 0x0C7: case 0x0C8: case 0x0C9: case 0x0CA: case 0x0CB:
    case 0x0CC: case 0x0CD: case 0x0CE: case 0x14D: case 0x14E:
      return Family::TwoTurn;
    case 0x0D5: case 0x0D6: case 0x0D8: case 0x0D9: case 0x15B: case 0x16D: return Family::Healing;
    case 0x0FA: case 0x0FB: case 0x0FC: case 0x0FD: case 0x0FE: return Family::Recoil;
    case 0x0AA: case 0x0AB: case 0x0AC: case 0x0E8: case 0x14B: case 0x14C: case 0x168: return Family::Protect;
    case 0x0FF: case 0x100: case 0x101: case 0x102: return Family::Weather;
    default: return implemented(code) ? Family::Plain : Family::Unimplemented;
  }
}

// @statUp / @statDown: pairs of (stat, stages). Growth's increments live in
// the move's scratch (pbOnStartUse).
int stat_list(const Move& m, int out[10]) {
  auto one = [&](BStat s, int n) {
    out[0] = s;
    out[1] = n;
    return 2;
  };
  auto two = [&](BStat a, BStat b) {
    out[0] = a; out[1] = 1; out[2] = b; out[3] = 1;
    return 4;
  };
  switch (m.code) {
    case 0x01C: return one(kAtk, 1);
    case 0x01D: case 0x01E: return one(kDef, 1);
    case 0x01F: return one(kSpeed, 1);
    case 0x020: return one(kSpAtk, 1);
    case 0x021: return one(kSpDef, 1);
    case 0x022: return one(kEvasion, 1);
    case 0x02E: return one(kAtk, 2);
    case 0x02F: case 0x136: return one(kDef, 2);
    case 0x030: case 0x031: return one(kSpeed, 2);
    case 0x032: return one(kSpAtk, 2);
    case 0x033: return one(kSpDef, 2);
    case 0x034: return one(kEvasion, 2);
    case 0x038: return one(kDef, 3);
    case 0x039: return one(kSpAtk, 3);
    case 0x024: return two(kAtk, kDef);
    case 0x036:
      out[0] = kSpeed; out[1] = 2; out[2] = kAtk; out[3] = 1;
      return 4;
    case 0x025:
      out[4] = kAccuracy; out[5] = 1;
      return two(kAtk, kDef) + 2;
    case 0x026: return two(kAtk, kSpeed);
    case 0x027: return two(kAtk, kSpAtk);
    case 0x02A: return two(kDef, kSpDef);
    case 0x02B:
      out[4] = kSpeed; out[5] = 1;
      return two(kSpAtk, kSpDef) + 2;
    case 0x02C: return two(kSpAtk, kSpDef);
    case 0x029: return two(kAtk, kAccuracy);
    // The user's own stats go down after the hit (StatDownMove).
    case 0x03B: return two(kAtk, kDef);
    case 0x03C: return two(kDef, kSpDef);
    case 0x03E: return one(kSpeed, 1);
    case 0x03F: return one(kSpAtk, 2);
    case 0x045: return one(kSpAtk, 1);
    case 0x15F: return one(kDef, 1);
    case 0x03D:
      out[4] = kSpDef; out[5] = 1;
      return two(kSpeed, kDef) + 2;
    case 0x028: {
      const int inc = m.ext[0] ? m.ext[0] : 1;
      out[0] = kAtk; out[1] = inc; out[2] = kSpAtk; out[3] = inc;
      return 4;
    }
    case 0x02D: {
      const BStat s[5] = {kAtk, kDef, kSpAtk, kSpDef, kSpeed};
      for (int i = 0; i < 5; ++i) {
        out[i * 2] = s[i];
        out[i * 2 + 1] = 1;
      }
      return 10;
    }
    case 0x042: case 0x139: return one(kAtk, 1);
    case 0x043: return one(kDef, 1);
    case 0x044: return one(kSpeed, 1);
    case 0x046: return one(kSpDef, 1);
    case 0x047: return one(kAccuracy, 1);
    case 0x048: case 0x049: return one(kEvasion, 1);  // gen 5: 1 stage
    case 0x13C: return one(kSpAtk, 1);
    case 0x04B: return one(kAtk, 2);
    case 0x04C: return one(kDef, 2);
    case 0x04D: return one(kSpeed, m.info.hash == "STRINGSHOT"_h ? 1 : 2);
    case 0x04F: return one(kSpDef, 2);
    case 0x13D: case 0x04E: return one(kSpAtk, 2);
    case 0x04A:
      out[0] = kAtk; out[1] = 1; out[2] = kDef; out[3] = 1;
      return 4;
    case 0x13A: case 0x151:
      out[0] = kAtk; out[1] = 1; out[2] = kSpAtk; out[3] = 1;
      return 4;
    case 0x0E2:
      out[0] = kAtk; out[1] = 2; out[2] = kSpAtk; out[3] = 2;
      return 4;
    default:
      return 0;
  }
}

Battle& B(Battler& b) { return *b.battle; }
const TypeIds& T(const Battler& b) { return b.battle->T; }

bool in_list(uint16_t code, std::initializer_list<uint16_t> l) {
  for (uint16_t c : l)
    if (c == code) return true;
  return false;
}

uint16_t code_of_move(const Battle& battle, int id) {
  MoveInfo mi;
  if (id < 0 || !battle.data->move(static_cast<uint16_t>(id), &mi)) return 0;
  return function_code(mi);
}

// PokeBattle_Move_019#pbAromatherapyHeal
void aromatherapy_heal(Battle& battle, Pokemon& pkmn, Battler* b) {
  const Status old = b ? b->status : pkmn.status;
  const char* name = b ? b->this_name() : battle.mon_name(pkmn);
  if (b) {
    b->cure_status(false);
  } else {
    pkmn.status = Status::None;
    pkmn.status_count = 0;
  }
  switch (old) {
    case Status::Sleep: battle.displayf("{1} was woken from sleep.", name); break;
    case Status::Poison: battle.displayf("{1} was cured of its poisoning.", name); break;
    case Status::Burn: battle.displayf("{1}'s burn was healed.", name); break;
    case Status::Paralysis: battle.displayf("{1} was cured of paralysis.", name); break;
    case Status::Frozen: battle.displayf("{1} was thawed out.", name); break;
    default: break;
  }
}

// Metronome's and Mimic's blacklists (PokeBattle_Move_0B6 / _05C).
bool metronome_blacklisted(const MoveInfo& mi) {
  static const uint16_t kCodes[] = {0x011, 0x11D, 0x11E, 0x16C, 0x002, 0x014, 0x158, 0x05C, 0x05D, 0x069, 0x071,
                                    0x072, 0x073, 0x09C, 0x0AD, 0x0AA, 0x0AB, 0x0AC, 0x0E8, 0x149, 0x14A, 0x14B,
                                    0x14C, 0x168, 0x0AE, 0x0AF, 0x0B0, 0x0B3, 0x0B4, 0x0B5, 0x0B6, 0x0B1, 0x0B2,
                                    0x117, 0x16A, 0x0E6, 0x0E7, 0x0F1, 0x0F2, 0x0F3, 0x115, 0x171, 0x172, 0x133,
                                    0x134};
  const uint16_t code = function_code(mi);
  for (uint16_t c : kCodes)
    if (c == code) return true;
  static const uint32_t kSignatures[] = {
      "SNARL"_h,         "DIAMONDSTORM"_h,   "FLEURCANNON"_h,    "FREEZESHOCK"_h, "HYPERSPACEFURY"_h,
      "HYPERSPACEHOLE"_h, "ICEBURN"_h,       "LIGHTOFRUIN"_h,    "MINDBLOWN"_h,   "PHOTONGEYSER"_h,
      "PLASMAFISTS"_h,   "RELICSONG"_h,      "SECRETSWORD"_h,    "SPECTRALTHIEF"_h, "STEAMERUPTION"_h,
      "TECHNOBLAST"_h,   "THOUSANDARROWS"_h, "THOUSANDWAVES"_h,  "VCREATE"_h,     "FAKEMOVE"_h};
  for (uint32_t h : kSignatures)
    if (h == mi.hash) return true;
  return false;
}

// Statuses (PokeBattle_SleepMove and friends).
bool can_inflict_family(Family f, Move& m, Battler& user, Battler& target, bool show) {
  switch (f) {
    case Family::Sleep: return target.can_sleep(&user, show, &m);
    case Family::Poison: return target.can_poison(&user, show, &m);
    case Family::Paralysis: return target.can_paralyze(&user, show, &m);
    case Family::Burn: return target.can_burn(&user, show, &m);
    case Family::Freeze: return target.can_freeze(&user, show, &m);
    case Family::Confuse: return target.can_confuse(&user, show, &m);
    default: return false;
  }
}

void inflict_family(Family f, Move& m, Battler& user, Battler& target) {
  switch (f) {
    case Family::Sleep: target.sleep(); break;
    case Family::Poison: target.poison(&user, nullptr, m.code == 0x006); break;
    case Family::Paralysis: target.paralyze(&user); break;
    case Family::Burn: target.burn(&user); break;
    case Family::Freeze: target.freeze(); break;
    case Family::Confuse: target.confuse(); break;
    case Family::Flinch: target.flinch(&user); break;
    default: break;
  }
}

// PokeBattle_ProtectMove's @effect, a battler's or (Quick and Wide Guard) a side's.
int32_t& protect_effect(uint16_t code, Battler& user) {
  int32_t* own = B(user).side_effects[user.own_side()];
  switch (code) {
    case 0x0AB: return own[QuickGuard];
    case 0x0AC: return own[WideGuard];
    case 0x0E8: return user.effects[Endure];
    case 0x14B: return user.effects[KingsShield];
    case 0x14C: return user.effects[SpikyShield];
    case 0x168: return user.effects[BanefulBunker];
    default: return user.effects[Protect];
  }
}

// The stats Magnetic Flux, Gear Up, Rototiller, Flower Shield and Venom
// Drench change: whether any of them still can.
int group_stats(uint16_t code, BStat out[3]) {
  switch (code) {
    case 0x137: out[0] = kDef; out[1] = kSpDef; return 2;
    case 0x15C: case 0x13E: out[0] = kAtk; out[1] = kSpAtk; return 2;
    case 0x13F: out[0] = kDef; return 1;
    default: out[0] = kAtk; out[1] = kSpAtk; out[2] = kSpeed; return 3;
  }
}
bool group_can_change(Move& m, Battler& user, Battler& b) {
  BStat st[3];
  const int n = group_stats(m.code, st);
  for (int i = 0; i < n; ++i)
    if (m.code == 0x140 ? b.can_lower_stat_stage(st[i], &user, &m) : b.can_raise_stat_stage(st[i], &user, &m)) return true;
  return false;
}
// Whether the move concerns this battler at all (its type, ability or status).
bool group_member(const Move& m, Battler& b) {
  switch (m.code) {
    case 0x137: case 0x15C: return b.has_active_ability_any({"MINUS"_h, "PLUS"_h});
    case 0x13E: return b.has_type(T(b).GRASS) && !b.airborne() && !b.semi_invulnerable();
    case 0x13F: return b.has_type(T(b).GRASS) && !b.semi_invulnerable();
    default: return b.status == Status::Poison;
  }
}
void group_change(Move& m, Battler& user, Battler& b) {
  BStat st[3];
  const int n = group_stats(m.code, st);
  bool anim = true;
  for (int i = 0; i < n; ++i) {
    if (m.code == 0x140) {
      if (b.can_lower_stat_stage(st[i], &user, &m) && b.lower_stat_stage(st[i], 1, &user, anim)) anim = false;
    } else {
      if (b.can_raise_stat_stage(st[i], &user, &m) && b.raise_stat_stage(st[i], 1, &user, anim)) anim = false;
    }
  }
}

// Judgment's plates, Techno Blast's drives and Multi-Attack's memories.
int item_move_type(const Move& m, const Battler& user) {
  const TypeIds& t = T(user);
  if (!user.item_active()) return t.NORMAL;
  if (m.info.hash == "JUDGMENT"_h) {
    switch (user.item) {
      case "FISTPLATE"_h: return t.FIGHTING;
      case "SKYPLATE"_h: return t.FLYING;
      case "TOXICPLATE"_h: return t.POISON;
      case "EARTHPLATE"_h: return t.GROUND;
      case "STONEPLATE"_h: return t.ROCK;
      case "INSECTPLATE"_h: return t.BUG;
      case "SPOOKYPLATE"_h: return t.GHOST;
      case "IRONPLATE"_h: return t.STEEL;
      case "FLAMEPLATE"_h: return t.FIRE;
      case "SPLASHPLATE"_h: return t.WATER;
      case "MEADOWPLATE"_h: return t.GRASS;
      case "ZAPPLATE"_h: return t.ELECTRIC;
      case "MINDPLATE"_h: return t.PSYCHIC;
      case "ICICLEPLATE"_h: return t.ICE;
      case "DRACOPLATE"_h: return t.DRAGON;
      case "DREADPLATE"_h: return t.DARK;
      case "PIXIEPLATE"_h: return t.FAIRY;
      default: return t.NORMAL;
    }
  }
  if (m.info.hash == "TECHNOBLAST"_h) {
    switch (user.item) {
      case "SHOCKDRIVE"_h: return t.ELECTRIC;
      case "BURNDRIVE"_h: return t.FIRE;
      case "CHILLDRIVE"_h: return t.ICE;
      case "DOUSEDRIVE"_h: return t.WATER;
      default: return t.NORMAL;
    }
  }
  if (m.info.hash == "MULTIATTACK"_h) {
    switch (user.item) {
      case "FIGHTINGMEMORY"_h: return t.FIGHTING;
      case "FLYINGMEMORY"_h: return t.FLYING;
      case "POISONMEMORY"_h: return t.POISON;
      case "GROUNDMEMORY"_h: return t.GROUND;
      case "ROCKMEMORY"_h: return t.ROCK;
      case "BUGMEMORY"_h: return t.BUG;
      case "GHOSTMEMORY"_h: return t.GHOST;
      case "STEELMEMORY"_h: return t.STEEL;
      case "FIREMEMORY"_h: return t.FIRE;
      case "WATERMEMORY"_h: return t.WATER;
      case "GRASSMEMORY"_h: return t.GRASS;
      case "ELECTRICMEMORY"_h: return t.ELECTRIC;
      case "PSYCHICMEMORY"_h: return t.PSYCHIC;
      case "ICEMEMORY"_h: return t.ICE;
      case "DRAGONMEMORY"_h: return t.DRAGON;
      case "DARKMEMORY"_h: return t.DARK;
      case "FAIRYMEMORY"_h: return t.FAIRY;
      default: return t.NORMAL;
    }
  }
  return t.NORMAL;
}

int weather_ball_type(Battler& user) {
  const TypeIds& t = T(user);
  switch (B(user).pb_weather()) {
    case Weather::Sun: case Weather::HarshSun: return t.FIRE;
    case Weather::Rain: case Weather::HeavyRain: return t.WATER;
    case Weather::Sandstorm: return t.ROCK;
    case Weather::Hail: return t.ICE;
    default: return t.NORMAL;
  }
}

// Trapping message by move (0CF).
void trapping_message(Move& m, Battler& user, Battler& target) {
  Battle& b = B(user);
  switch (m.info.hash) {
    case "BIND"_h: b.displayf("{1} was squeezed by {2}!", target.this_name(), user.this_name(true)); break;
    case "CLAMP"_h: b.displayf("{1} clamped {2}!", user.this_name(), target.this_name(true)); break;
    case "FIRESPIN"_h: b.displayf("{1} was trapped in the fiery vortex!", target.this_name()); break;
    case "INFESTATION"_h:
      b.displayf("{1} has been afflicted with an infestation by {2}!", target.this_name(), user.this_name(true));
      break;
    case "MAGMASTORM"_h: b.displayf("{1} became trapped by Magma Storm!", target.this_name()); break;
    case "SANDTOMB"_h: b.displayf("{1} became trapped by Sand Tomb!", target.this_name()); break;
    case "WHIRLPOOL"_h: b.displayf("{1} became trapped in the vortex!", target.this_name()); break;
    case "WRAP"_h: b.displayf("{1} was wrapped by {2}!", target.this_name(), user.this_name(true)); break;
    default: b.displayf("{1} was trapped in the vortex!", target.this_name()); break;
  }
}

// Roar, Whirlwind, Circle Throw, Dragon Tail in trainer battles.
void drag_out(Move& m, Battler& user, TargetList& targets, int num_hits, bool switched[], bool check_sub) {
  Battle& battle = B(user);
  if (battle.wild_battle()) return;
  if (user.fainted() || num_hits == 0) return;
  bool roar[kMaxBattlers] = {};
  bool any = false;
  for (int i = 0; i < targets.n; ++i) {
    Battler& b = *targets.b[i];
    if (b.fainted() || b.damage_state.unaffected || switched[b.index]) continue;
    if (check_sub) {
      if (b.damage_state.substitute) continue;
      if (b.effects[Ingrain]) continue;
      if (b.has_active_ability("SUCTIONCUPS"_h) && !battle.mold_breaker) continue;
    }
    const int p = battle.replacement_index(b.index, true);
    if (p < 0) continue;
    battle.recall_and_replace(b.index, p, true);
    battle.displayf("{1} was dragged out!", b.this_name());
    battle.clear_choice(b.index);
    switched[b.index] = roar[b.index] = any = true;
  }
  if (any) {
    if (roar[user.index]) battle.mold_breaker = false;
    Battler* prio[kMaxBattlers];
    const int n = battle.priority(prio, true);
    for (int i = 0; i < n; ++i)
      if (roar[prio[i]->index]) prio[i]->effects_on_switch_in(true);
  }
  (void)m;
}

// PokeBattle_Move_0B3#pbOnStartUse (gen 5 table).
uint32_t nature_power(const Battle& battle) {
  switch (battle.terrain) {
    case Terrain::Electric: return "THUNDERBOLT"_h;
    case Terrain::Grassy: return "ENERGYBALL"_h;
    case Terrain::Misty: return "MOONBLAST"_h;
    case Terrain::Psychic: return "PSYCHIC"_h;
    default: break;
  }
  switch (battle.environment) {
    case Environment::Grass: case Environment::TallGrass: case Environment::Forest: case Environment::ForestGrass:
      return "SEEDBOMB"_h;
    case Environment::MovingWater: case Environment::StillWater: case Environment::Underwater: return "HYDROPUMP"_h;
    case Environment::Puddle: return "MUDBOMB"_h;
    case Environment::Cave: case Environment::Rock: return "ROCKSLIDE"_h;
    case Environment::Sand: return "EARTHQUAKE"_h;
    case Environment::Snow: return "BLIZZARD"_h;
    case Environment::Ice: return "ICEBEAM"_h;
    case Environment::Volcano: return "LAVAPLUME"_h;
    case Environment::Graveyard: return "SHADOWBALL"_h;
    case Environment::Sky: return "AIRSLASH"_h;
    case Environment::Space: return "DRACOMETEOR"_h;
    case Environment::UltraSpace: return "PSYSHOCK"_h;
    default: return "TRIATTACK"_h;
  }
}

// PokeBattle_Move_0A4#pbOnStartUse: which side effect Secret Power has here.
int secret_power(const Battle& battle) {
  switch (battle.terrain) {
    case Terrain::Electric: return 1;
    case Terrain::Grassy: return 2;
    case Terrain::Misty: return 3;
    case Terrain::Psychic: return 4;
    default: break;
  }
  switch (battle.environment) {
    case Environment::Grass: case Environment::TallGrass: case Environment::Forest: case Environment::ForestGrass:
      return 2;
    case Environment::MovingWater: case Environment::StillWater: case Environment::Underwater: return 5;
    case Environment::Puddle: return 6;
    case Environment::Cave: return 7;
    case Environment::Rock: case Environment::Sand: return 8;
    case Environment::Snow: case Environment::Ice: return 9;
    case Environment::Volcano: return 10;
    case Environment::Graveyard: return 11;
    case Environment::Sky: return 12;
    case Environment::Space: return 13;
    case Environment::UltraSpace: return 14;
    default: return 0;
  }
}

// The side effect itself, after all hits.
void secret_power_effect(Move& m, Battler& user, Battler& target) {
  auto lower = [&](BStat s) {
    if (target.can_lower_stat_stage(s, &user, &m)) target.lower_stat_stage(s, 1, &user);
  };
  switch (m.ext[0]) {
    case 2: if (target.can_sleep(&user, false, &m)) target.sleep(); break;
    case 10: if (target.can_burn(&user, false, &m)) target.burn(&user); break;
    case 0: case 1: if (target.can_paralyze(&user, false, &m)) target.paralyze(&user); break;
    case 9: if (target.can_freeze(&user, false, &m)) target.freeze(); break;
    case 5: lower(kAtk); break;
    case 14: lower(kDef); break;
    case 3: lower(kSpAtk); break;
    case 4: case 6: case 12: lower(kSpeed); break;
    case 8: lower(kAccuracy); break;
    default: target.flinch(&user); break;
  }
}

// Defog clears the target's side (gen 5: not the user's).
void defog(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  if (target.can_lower_stat_stage(kEvasion, &user, &m)) target.lower_stat_stage(kEvasion, 1, &user);
  int32_t* side = battle.side_effects[target.own_side()];
  static const struct { SideEffect effect; bool by_user; const char* text; } kCleared[] = {
      {AuroraVeil, false, "{1}'s Aurora Veil wore off!"},
      {LightScreen, false, "{1}'s Light Screen wore off!"},
      {Reflect, false, "{1}'s Reflect wore off!"},
      {Mist, false, "{1}'s Mist faded!"},
      {Safeguard, false, "{1} is no longer protected by Safeguard!!"},
      {StealthRock, true, "{1} blew away stealth rocks!"},
      {Spikes, true, "{1} blew away spikes!"},
      {ToxicSpikes, true, "{1} blew away poison spikes!"},
      {StickyWeb, true, "{1} blew away sticky webs!"}};
  for (const auto& c : kCleared) {
    if (side[c.effect] <= 0) continue;
    side[c.effect] = 0;
    battle.displayf(c.text, c.by_user ? user.this_name() : target.team_name());
  }
}

Weather weather_of(uint16_t code) {
  switch (code) {
    case 0x0FF: return Weather::Sun;
    case 0x101: return Weather::Sandstorm;
    case 0x102: return Weather::Hail;
    default: return Weather::Rain;
  }
}

void stockpile_wear_off(Move& m, Battler& user) {
  bool anim = true;
  if (user.effects[StockpileDef] > 0 && user.can_lower_stat_stage(kDef, &user, &m))
    if (user.lower_stat_stage(kDef, user.effects[StockpileDef], &user, anim)) anim = false;
  if (user.effects[StockpileSpDef] > 0 && user.can_lower_stat_stage(kSpDef, &user, &m))
    user.lower_stat_stage(kSpDef, user.effects[StockpileSpDef], &user, anim);
  user.effects[Stockpile] = 0;
  user.effects[StockpileDef] = 0;
  user.effects[StockpileSpDef] = 0;
}

}  // namespace

bool implemented(uint16_t code) {
  switch (code) {
    case 0x000: case 0x001: case 0x002: case 0x003: case 0x004: case 0x005: case 0x006: case 0x007: case 0x009:
    case 0x00A: case 0x00B: case 0x00C: case 0x00E: case 0x00F: case 0x010: case 0x011: case 0x012: case 0x013: case 0x016:
    case 0x017: case 0x018: case 0x01A: case 0x01C: case 0x01D: case 0x01E: case 0x01F: case 0x020:
    case 0x03A:
    case 0x021: case 0x022: case 0x023: case 0x028: case 0x02D: case 0x02E: case 0x02F: case 0x030: case 0x032:
    case 0x033: case 0x034: case 0x041: case 0x042: case 0x043: case 0x044: case 0x046: case 0x047: case 0x048:
    case 0x04A: case 0x04B: case 0x04C: case 0x04D: case 0x04F: case 0x050: case 0x053: case 0x056:
    case 0x06A: case 0x06B: case 0x06D: case 0x06F: case 0x077: case 0x078: case 0x081: case 0x082:
    case 0x084: case 0x088: case 0x08D: case 0x091: case 0x092: case 0x093: case 0x095: case 0x098: case 0x099:
    case 0x09A: case 0x09D: case 0x09E: case 0x0A1: case 0x0A2: case 0x0A3: case 0x0A5: case 0x0A6:
    case 0x0A7: case 0x0A8: case 0x0A9: case 0x0AA: case 0x0AD: case 0x0BD: case 0x0BE: case 0x0C0:
    case 0x0B9: case 0x0BA: case 0x0BC: case 0x0CA: case 0x0CF: case 0x0D2: case 0x0D3: case 0x0D4: case 0x0D5:
    case 0x0D8: case 0x0D9: case 0x0DA: case 0x0DB: case 0x0DC: case 0x0DD: case 0x0E0: case 0x0E8: case 0x0E9:
    case 0x0EA: case 0x0EB: case 0x0EC: case 0x0ED: case 0x0EF: case 0x0F0: case 0x0F3: case 0x0F4: case 0x0FA:
    case 0x0FB: case 0x100: case 0x104: case 0x105: case 0x10A: case 0x10B: case 0x10D: case 0x10E: case 0x110:
    case 0x111: case 0x112: case 0x113: case 0x114: case 0x116: case 0x117: case 0x11C: case 0x122: case 0x139:
    case 0x13D: case 0x062: case 0x05E: case 0x060: case 0x0AE: case 0x0AF:
    case 0x083: case 0x09C: case 0x019: case 0x05C: case 0x05F: case 0x069: case 0x0B6:
    case 0x07D: case 0x01B: case 0x080: case 0x14F: case 0x07B: case 0x0D1: case 0x055: case 0x074: case 0x119:
    case 0x096: case 0x031: case 0x051: case 0x064: case 0x06E: case 0x07F: case 0x08E: case 0x08F: case 0x0B3:
    case 0x0DE: case 0x0EE: case 0x0F7: case 0x0FC: case 0x0FE: case 0x0FF: case 0x101: case 0x102: case 0x103: case 0x109:
    case 0x024: case 0x025: case 0x026: case 0x027: case 0x02A: case 0x02B: case 0x02C: case 0x035: case 0x038:
    case 0x03B: case 0x03C: case 0x03E: case 0x03F: case 0x045: case 0x06C: case 0x070: case 0x071: case 0x072:
    case 0x076: case 0x07E: case 0x085: case 0x086: case 0x08A: case 0x08C: case 0x09B: case 0x0A0: case 0x0C2:
    case 0x008: case 0x00D: case 0x029: case 0x090: case 0x0B7: case 0x0F1: case 0x0F2: case 0x0F5: case 0x0F6:
    case 0x0F8: case 0x0F9: case 0x11A: case 0x120: case 0x075: case 0x0C3: case 0x0C4: case 0x0C5: case 0x0C6: case 0x0C7:
    case 0x0C8: case 0x0C9: case 0x0CB: case 0x0CC: case 0x0CE: case 0x0D0: case 0x0D6: case 0x10C:
    case 0x015: case 0x05B: case 0x089: case 0x0D7: case 0x0E5: case 0x0E6: case 0x0E7: case 0x10F: case 0x11B:
    case 0x11E: case 0x121:
    case 0x052: case 0x054: case 0x11F:
    case 0x073: case 0x0B4: case 0x0CD: case 0x0E1: case 0x0E2: case 0x135: case 0x14B: case 0x14D: case 0x15D:
    case 0x15F: case 0x167: case 0x170:
    case 0x036: case 0x037: case 0x040: case 0x04E: case 0x057: case 0x058: case 0x059: case 0x05A: case 0x05D:
    case 0x061: case 0x063: case 0x065: case 0x066: case 0x067: case 0x068: case 0x079: case 0x07A: case 0x087:
    case 0x08B: case 0x094: case 0x097: case 0x09F: case 0x0AB: case 0x0AC: case 0x0B0: case 0x0B1: case 0x0B2:
    case 0x0B8: case 0x0BB: case 0x0BF: case 0x0C1: case 0x0DF: case 0x0E3: case 0x0E4: case 0x115: case 0x118:
    case 0x11D: case 0x123: case 0x124: case 0x125: case 0x136: case 0x137: case 0x13A: case 0x13E: case 0x13F:
    case 0x140: case 0x142: case 0x143: case 0x144: case 0x146: case 0x14A: case 0x14C: case 0x150: case 0x152:
    case 0x153: case 0x154: case 0x155: case 0x156: case 0x157: case 0x158: case 0x159: case 0x15B: case 0x15C:
    case 0x15E: case 0x162: case 0x163: case 0x164: case 0x166: case 0x168: case 0x169: case 0x16A: case 0x16D:
    case 0x014: case 0x039: case 0x03D: case 0x049: case 0x07C: case 0x0A4: case 0x0B5: case 0x0FD: case 0x106:
    case 0x107: case 0x108: case 0x133: case 0x134: case 0x138: case 0x13B: case 0x13C: case 0x141: case 0x145:
    case 0x147: case 0x148: case 0x149: case 0x14E: case 0x151: case 0x15A: case 0x160: case 0x161: case 0x165:
    case 0x16B: case 0x16C: case 0x16E: case 0x16F: case 0x171: case 0x172: case 0x173: case 0x174: case 0x175:
      return true;
    default:
      return false;
  }
}

// --- properties ------------------------------------------------------------------

Target target(const Move& m, const Battler& user) {
  if (m.code == 0x16F && user.effects[HealBlock] > 0) return Target::NearFoe;  // Pollen Puff
  if (m.code == 0x10D && user.has_type(T(user).GHOST)) return Target::NearFoe;  // Curse
  if (m.confusion) return Target::None;
  return static_cast<Target>(m.info.target);
}

// MOVE_CATEGORY_PER_MOVE: the category decides.
// Photon Geyser's category is worked out each time it is used (ext[0]: physical).
bool physical(const Move& m) { return m.code == 0x164 ? m.ext[0] != 0 : m.confusion || m.code == 0x002 ? true : m.info.category == kPhysical; }
bool special(const Move& m) { return m.code == 0x164 ? m.ext[0] == 0 : m.confusion || m.code == 0x002 ? false : m.info.category == kSpecial; }
bool damaging(const Move& m) { return m.confusion || m.info.category != kStatus; }
bool status_move(const Move& m) { return !damaging(m); }

bool damaging_now(Move& m, const Battle& battle) {
  if (family(m.code) == Family::TwoTurn && !m.damaging_turn) return false;
  switch (m.code) {
    case 0x0D4: if (!m.damaging_turn) return false; break;  // Bide
    case 0x094:  // Present: ext[0] the damage, ext[1] set once it has been drawn
      if (m.ext[1] && m.ext[0] == 0) return false;
      break;
    case 0x111:  // Future Sight
      if (!battle.future_sight) return false;
      break;
    case 0x106: case 0x107: case 0x108:  // a pledge waiting for the ally's
    case 0x16F:                          // Pollen Puff on an ally
      if (m.ext[0]) return false;
      break;
    default: break;
  }
  return damaging(m);
}

bool usable_when_asleep(const Move& m) { return m.code == 0x011 || m.code == 0x0B4; }
bool unusable_in_gravity(const Move& m) { return m.code == 0x001 || m.code == 0x0C9 || m.code == 0x0CC || m.code == 0x0CE || m.code == 0x10B || m.code == 0x119 || m.code == 0x11A; }
bool healing(const Move& m) {
  return family(m.code) == Family::Healing || m.code == 0x114 || m.code == 0x0D7 || m.code == 0x0DF ||
         m.code == 0x0E3 || m.code == 0x0E4 || m.code == 0x160 || m.code == 0x16E;  // 0DD: gen 6+
}
bool recoil(const Move& m) { return family(m.code) == Family::Recoil || m.code == 0x10B; }
bool flinching(const Move& m) {
  return family(m.code) == Family::Flinch || m.code == 0x0C7 || m.code == 0x009 || m.code == 0x00B || m.code == 0x00E ||
         (m.code == 0x0A4 && (m.ext[0] == 6 || m.ext[0] == 10 || m.ext[0] == 12));  // upstream's list for Secret Power
}
bool calls_another(const Move& m) { return m.code == 0x0B5 || m.code == 0x0AE || m.code == 0x0AF || m.code == 0x0B0 || m.code == 0x0B3 || m.code == 0x0B4 || m.code == 0x0B6; }
bool multi_hit(const Move& m) { return m.code == 0x175 || m.code == 0x0BD || m.code == 0x0BE || m.code == 0x0BF || m.code == 0x0C1 || m.code == 0x0C0; }
bool charging_turn_move(const Move& m) { return family(m.code) == Family::TwoTurn; }
bool success_check_per_hit(const Move& m) { return m.code == 0x0BF && m.ext[1] != 0; }  // Triple Kick
bool hits_flying(const Move& m) { return m.code == 0x077 || m.code == 0x078 || m.code == 0x11C || m.code == 0x008 ||
                                             m.code == 0x015 || m.code == 0x11B; }
bool hits_digging(const Move& m) {
  return m.code == 0x095 || m.code == 0x076 || (m.code == 0x070 && m.info.hash == "FISSURE"_h);
}
bool hits_diving(const Move& m) { return m.code == 0x075 || m.code == 0x0D0; }
bool ignores_reflect(const Move& m) { return m.code == 0x10A; }
bool cannot_redirect(const Move& m) { return m.code == 0x111; }
bool works_with_no_targets(const Move& m) { return m.code == 0x0E0 || m.code == 0x019 || m.code == 0x170; }
bool damage_reduced_by_burn(const Move&) { return true; }
bool tramples_minimize(const Move& m, int param) {
  if (m.code == 0x175) return true;
  if (m.code == 0x144) return param == 2;  // Flying Press
  if (m.code == 0x010) {
    if (m.info.hash == "DRAGONRUSH"_h) return false;  // gen <= 5
    return param == 2;  // gen 5: double damage only
  }
  return false;  // Body Slam's perfect accuracy needs gen 6
}
bool non_lethal(const Move& m) { return m.code == 0x0E9; }

bool ignores_substitute(const Move& m, const Battler*) {
  switch (m.code) {
    case 0x016: case 0x052: case 0x053: case 0x054: case 0x055: case 0x05C: case 0x05F: case 0x062: case 0x09C: case 0x0A7: case 0x0A8: case 0x0AE:
    case 0x0B7: case 0x0B9: case 0x0BA: case 0x0BC: case 0x0EB: case 0x10D: case 0x10E: case 0x139:
    case 0x15D: case 0x05D: case 0x065: case 0x067: case 0x0B0: case 0x11D: case 0x137: case 0x13A: case 0x15C:
    case 0x049: case 0x133: case 0x138: case 0x13B: case 0x13C: case 0x147: case 0x148: case 0x161: case 0x16B:
      return true;
    default:
      return false;  // sound moves and Infiltrator only from gen 6
  }
}

bool contact(const Move& m, const Battler& user) {
  if (user.has_active_ability("LONGREACH"_h)) return false;
  return !m.confusion && m.code != 0x002 && m.flag('a');
}

// --- usage -------------------------------------------------------------------------

bool can_choose(Move& m, Battler& user, bool, bool show) {
  if (m.code != 0x158 || user.belched()) return true;
  if (show) B(user).displayf("{1} hasn't eaten any held berry, so it can't possibly belch!", user.this_name());
  return false;
}

void display_charge_message(Move& m, Battler& user) {
  if (m.code == 0x171) {
    user.effects[ShellTrap] = 1;
    B(user).common_animation("ShellTrap", &user);
    B(user).displayf("{1} set a shell trap!", user.this_name());
  }
  if (m.code == 0x172) {
    user.effects[BeakBlast] = 1;
    B(user).common_animation("BeakBlast", &user);
    B(user).displayf("{1} started heating up its beak!", user.this_name());
  }
  if (m.code != 0x115) return;
  user.effects[FocusPunch] = 1;
  B(user).common_animation("FocusPunch", &user);
  B(user).displayf("{1} is tightening its focus!", user.this_name());
}

// PokeBattle_PledgeMove. ext: 0 = waits for an ally, 1 = combo (a PledgeEffect),
// 2 = that ally, 3 = the combo's own type + 1. The type is worked out before the
// move starts, so as upstream it only shows the next time this move is used.
enum PledgeEffect { kNoPledge, kSeaOfFire, kSwampPledge, kRainbowPledge };
struct PledgeCombo {
  uint16_t code, with;
  PledgeEffect effect;
};
constexpr PledgeCombo kPledgeCombos[] = {
    {0x106, 0x107, kSeaOfFire}, {0x106, 0x108, kSwampPledge}, {0x107, 0x108, kRainbowPledge},
    {0x107, 0x106, kSeaOfFire}, {0x108, 0x106, kSwampPledge}, {0x108, 0x107, kRainbowPledge}};

void start_pledge(Move& m, Battler& user) {
  Battle& battle = B(user);
  for (int i = 0; i < 4; ++i) m.ext[i] = 0;
  for (const PledgeCombo& c : kPledgeCombos) {
    if (c.code != m.code || c.with != user.effects[FirstPledge]) continue;
    battle.display("The two moves have become one! It's a combined move!");
    m.ext[1] = c.effect;
    const TypeIds& t = battle.T;
    if (c.code == 0x106 && c.with == 0x107) m.ext[3] = t.FIRE + 1;
    if (c.code == 0x107 && c.with == 0x108) m.ext[3] = t.WATER + 1;
    if (c.code == 0x108 && c.with == 0x106) m.ext[3] = t.GRASS + 1;
    return;
  }
  for (Battler& b : battle.battlers) {
    if (b.fainted() || b.index == user.index || b.opposes(user.index)) continue;
    const Choice& ch = battle.choices[b.index];
    if (ch.kind != Choice::UseMove || b.moved_this_round() || !ch.move) continue;
    for (const PledgeCombo& c : kPledgeCombos) {
      if (c.code != m.code || c.with != ch.move->code) continue;
      m.ext[0] = 1;
      m.ext[2] = b.index;
      return;
    }
  }
}

void on_start_use(Move& m, Battler& user, TargetList& targets) {
  Battle& battle = B(user);
  switch (m.code) {
    case 0x106: case 0x107: case 0x108: start_pledge(m, user); break;
    case 0x16F: m.ext[0] = targets.n > 0 && !user.opposes(targets.b[0]->index); break;  // Pollen Puff
    case 0x028: {
      const Weather w = battle.pb_weather();
      m.ext[0] = (w == Weather::Sun || w == Weather::HarshSun) ? 2 : 1;
      break;
    }
    case 0x095: {
      static const int kBase[7] = {10, 30, 50, 70, 90, 110, 150};
      static const int kMag[20] = {4, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 9, 9, 10};
      const int magni = kMag[battle.random(20)];
      m.ext[0] = kBase[magni - 4];
      battle.displayf("Magnitude {1}!", battle.itoa(magni));
      break;
    }
    case 0x094: {  // Present
      const int r = battle.random(100);
      m.ext[0] = r < 40 ? 40 : r < 70 ? 80 : r < 80 ? 120 : 0;
      m.ext[1] = 1;
      break;
    }
    case 0x0BF:  // Triple Kick
      m.ext[0] = 0;
      m.ext[1] = !user.has_active_ability("SKILLLINK"_h);
      break;
    case 0x164: {  // Photon Geyser
      static const int kMul[13] = {2, 2, 2, 2, 2, 2, 2, 3, 4, 5, 6, 7, 8};
      static const int kDiv[13] = {8, 7, 6, 5, 4, 3, 2, 2, 2, 2, 2, 2, 2};
      const int a = user.stages[kAtk] + 6, s = user.stages[kSpAtk] + 6;
      m.ext[0] = user.attack * kMul[a] / kDiv[a] > user.spatk * kMul[s] / kDiv[s];
      break;
    }
    case 0x0A4: m.ext[0] = secret_power(battle); break;
    case 0x0B3:
      m.ext[0] = battle.data->move_by_hash(nature_power(battle));
      break;
    case 0x10C:
      user.reduce_hp(m.ext[0], false, false);
      user.item_hp_heal_check();
      break;
    case 0x0E1:  // Final Gambit
      m.ext[0] = user.hp;
      break;
    case 0x0D4:
      m.damaging_turn = user.effects[Bide] == 1;
      break;
    case 0x0D8: {
      const Weather w = battle.pb_weather();
      if (w == Weather::Sun || w == Weather::HarshSun)
        m.ext[0] = ruby_round(user.totalhp * 2 / 3.0);
      else if (w == Weather::None || w == Weather::StrongWinds)
        m.ext[0] = ruby_round(user.totalhp / 2.0);
      else
        m.ext[0] = ruby_round(user.totalhp / 4.0);
      break;
    }
    default:
      break;
  }
}

void add_target(Move& m, TargetList& targets, Battler& user) {
  if (m.code == 0x071 || m.code == 0x072) {  // Counter, Mirror Coat
    const int t = user.effects[m.code == 0x071 ? CounterTarget : MirrorCoatTarget];
    if (t >= 0 && user.opposes(t)) user.add_target(targets, user, &B(user).battlers[t], m, false);
    return;
  }
  if (m.code == 0x073) {  // Metal Burst
    if (user.last_foe_attacker_count == 0) return;
    const int t = user.last_foe_attacker[user.last_foe_attacker_count - 1];
    if (t >= 0 && user.opposes(t)) user.add_target(targets, user, &B(user).battlers[t], m, false);
    return;
  }
  if (m.code != 0x0D4) return;  // Bide
  if (user.effects[Bide] != 1) return;
  const int idx = user.effects[BideTarget];
  Battler* t = idx >= 0 ? &B(user).battlers[idx] : nullptr;
  if (!user.add_target(targets, user, t, m, false)) user.add_target_random(targets, user, false, m, false);
}

void change_usage_counters(Move& m, Battler& user, bool special_usage) {
  Battle& battle = B(user);
  const int old_protect = user.effects[ProtectRate];
  const int old_fury = user.effects[FuryCutter];
  const int old_echo = battle.side_effects[user.own_side()][EchoedVoiceCounter];
  if (m.code == 0x079) m.ext[0] = battle.field_effects[FusionFlare];
  if (m.code == 0x07A) m.ext[0] = battle.field_effects[FusionBolt];
  user.effects[FuryCutter] = 0;
  user.effects[ParentalBond] = 0;
  user.effects[ProtectRate] = 1;
  battle.field_effects[FusionBolt] = 0;
  battle.field_effects[FusionFlare] = 0;
  switch (m.code) {
    case 0x163: case 0x164:  // Sunsteel Strike, Moongeist Beam, Photon Geyser
      if (!special_usage) battle.mold_breaker = true;
      break;
    case 0x0AA: case 0x0AB: case 0x0AC: case 0x0E8: case 0x14B: case 0x14C: case 0x168:  // ProtectMove keeps the rate
      user.effects[ProtectRate] = old_protect;
      break;
    case 0x091: {  // Fury Cutter
      int max_mult = 1;
      while ((m.info.power << (max_mult - 1)) < 160) ++max_mult;
      user.effects[FuryCutter] = old_fury >= max_mult ? max_mult : old_fury + 1;
      break;
    }
    case 0x092: {  // Echoed Voice
      int32_t* side = battle.side_effects[user.own_side()];
      if (!side[EchoedVoiceUsed]) side[EchoedVoiceCounter] = old_echo >= 5 ? 5 : old_echo + 1;
      side[EchoedVoiceUsed] = 1;
      break;
    }
    case 0x0AF:  // Copycat
      m.ext[0] = battle.last_move_used;
      break;
    default:
      break;
  }
}

void display_use_message(Move& m, Battler& user) {
  Battle& battle = B(user);
  if (m.code == 0x0D4) {
    if (m.damaging_turn) {
      battle.displayf("{1} unleashed energy!", user.this_name());
      return;
    }
    if (user.effects[Bide] > 1) {
      battle.displayf("{1} is storing energy!", user.this_name());
      return;
    }
  }
  if (m.code == 0x111 && battle.future_sight) return;
  if (m.code == 0x115 && user.effects[FocusPunch] && user.last_hp_lost != 0) return;
  if (m.code == 0x171 && !user.took_physical_hit) return;
  battle.displayf("{1} used {2}!", user.this_name(), m.info.name);
  if (m.code == 0x0F7) {  // Fling: pbCheckFlingSuccess
    const bool berry = battle.item_is_berry(user.item);
    m.ext[0] = !user.item || !user.item_active() || user.unlosable_item(user.item) ||
               (berry ? !user.can_consume_berry() : fling_power(user.item) == 0);
    if (!m.ext[0]) battle.displayf("{1} flung its {2}!", user.this_name(), user.item_name());
  }
}

bool miss_message(Move& m, Battler& user, Battler& target) {
  if (m.code == 0x0DC) {
    B(user).displayf("{1} evaded the attack!", target.this_name());
    return true;
  }
  return false;
}

bool is_charging_turn(Move& m, Battler& user) {
  if (family(m.code) != Family::TwoTurn) return false;
  m.power_herb = false;
  if (m.code == 0x0CE) {  // Sky Drop never uses a Power Herb
    m.charging_turn = user.effects[TwoTurnAttack] < 0;
    m.damaging_turn = !m.charging_turn;
    return m.charging_turn;
  }
  m.charging_turn = false;
  m.damaging_turn = true;
  if (user.effects[TwoTurnAttack] < 0) {
    const Weather w = m.code == 0x0C4 ? B(user).pb_weather() : Weather::None;
    if (w == Weather::Sun || w == Weather::HarshSun) {  // Solar Beam takes one turn
      m.charging_turn = true;
      return false;
    }
    m.power_herb = user.has_active_item("POWERHERB"_h);
    m.charging_turn = true;
    m.damaging_turn = m.power_herb;
  }
  return !m.damaging_turn;
}

int num_hits(Move& m, Battler& user, TargetList& targets) {
  switch (m.code) {
    case 0x0BD: case 0x0BE: case 0x175: return 2;
    case 0x0C0: {
      static const int kHits[6] = {2, 2, 3, 3, 4, 5};
      int r = B(user).random(6);
      if (user.has_active_ability("SKILLLINK"_h)) r = 5;
      return kHits[r];
    }
    case 0x0BF: return 3;
    case 0x0C1: return m.ext_n;  // Beat Up
    case 0x0E0: case 0x0E1: return 1;
    default: break;
  }
  if (user.has_active_ability("PARENTALBOND"_h) && damaging_now(m, *user.battle) && !charging_turn_move(m) && targets.n == 1) {
    user.effects[ParentalBond] = 3;
    return 2;
  }
  return 1;
}

bool override_success_check_per_hit(Move& m, Battler& user, Battler&) {
  if (m.code == 0x006) return status_move(m) && user.has_type(T(user).POISON);
  return false;
}

void crash_damage(Move& m, Battler& user) {
  if (m.code != 0x10B) return;
  if (!user.takes_indirect_damage()) return;
  B(user).displayf("{1} kept going and crashed!", user.this_name());
  user.reduce_hp(user.totalhp / 2, false);
  user.item_hp_heal_check();
  if (user.fainted()) user.faint();
}

// PokeBattle_Move_0B4: the moves Sleep Talk can pick from.
int sleep_talk_moves(Battler& user, int out[mon::kMaxMoves]) {
  int n = 0;
  for (int i = 0; i < user.move_count; ++i) {
    if (in_list(user.moves[i].code, {0x0D1, 0x0D4, 0x002, 0x014, 0x158, 0x05C, 0x05D, 0x0AE, 0x0AF, 0x0B0, 0x0B3,
                                     0x0B4, 0x0B5, 0x0B6, 0x0C3, 0x0C4, 0x0C5, 0x0C6, 0x0C7, 0x0C8, 0x0C9, 0x0CA,
                                     0x0CB, 0x0CC, 0x0CD, 0x0CE, 0x12E, 0x14D, 0x14E, 0x115, 0x171, 0x172}))
      continue;
    if (B(user).can_choose_move(user.index, i, false, true)) out[n++] = i;
  }
  return n;
}

// pbChargingTurnEffect
void charging_turn_effect(Move& m, Battler& user, Battler& target) {
  if (m.code == 0x0CE) target.effects[SkyDrop] = user.index;
  if (m.code == 0x0C8 && user.can_raise_stat_stage(kDef, &user, &m)) user.raise_stat_stage(kDef, 1, &user);
}

void initial_effect(Move& m, Battler& user, TargetList& targets, int) {
  if (family(m.code) != Family::TwoTurn) return;
  Battle& battle = B(user);
  if (m.code == 0x0CE) {
    if (targets.n == 0) return;
    if (m.charging_turn)
      battle.displayf("{1} took {2} into the sky!", user.this_name(), targets.b[0]->this_name(true));
    else
      battle.displayf("{1} was freed from the Sky Drop!", targets.b[0]->this_name());
    return;
  }
  if (m.charging_turn) {
    const char* text = "{1} began charging up!";
    switch (m.code) {
      case 0x0C3: text = "{1} whipped up a whirlwind!"; break;
      case 0x0C4: text = "{1} took in sunlight!"; break;
      case 0x0C5: text = "{1} became cloaked in a freezing light!"; break;
      case 0x0C6: text = "{1} became cloaked in freezing air!"; break;
      case 0x0C7: text = "{1} became cloaked in a harsh light!"; break;
      case 0x0C8: text = "{1} tucked in its head!"; break;
      case 0x0C9: text = "{1} flew up high!"; break;
      case 0x0CA: text = "{1} burrowed its way under the ground!"; break;
      case 0x0CB: text = "{1} hid underwater!"; break;
      case 0x0CC: text = "{1} sprang up!"; break;
      case 0x0CD: case 0x14D: text = "{1} vanished instantly!"; break;
      case 0x14E: text = "{1} is absorbing power!"; break;
      default: break;
    }
    battle.displayf(text, user.this_name());
  }
  if (m.charging_turn && m.damaging_turn) {
    B(user).scene->move_animation(m.info.hash, 1, user, targets.n ? targets.b[0] : nullptr);
    for (int i = 0; i < targets.n; ++i) charging_turn_effect(m, user, *targets.b[i]);
  }
  if (m.charging_turn && m.damaging_turn && m.power_herb) {
    battle.item_animation(user, user.item);
    battle.displayf("{1} became fully charged due to its Power Herb!", user.this_name());
    user.consume_item();
  }
}

// pbShowAnimation of every class: which of the move's looks, or another move's.
void show_animation(Move& m, Battler& user, TargetList& targets, int hit) {
  Battle& battle = B(user);
  const TypeIds& t = battle.T;
  const Battler* target = targets.n ? targets.b[0] : nullptr;
  uint32_t move = m.info.hash;
  bool show = true;
  auto one_of = [&](std::initializer_list<int> types) {  // 1, 2... for the type it has now
    int k = 0;
    const int type = base_type(m, user);
    for (int x : types)
      if (++k, x == type && x >= 0) hit = k;
  };
  if (family(m.code) == Family::TwoTurn && m.charging_turn && !m.damaging_turn) hit = 1;
  switch (m.code) {
    case 0x079: case 0x07A: if ((target && target->damage_state.critical) || m.ext[0]) hit = 1; break;
    case 0x087: one_of({t.FIRE, t.WATER, t.ROCK, t.ICE}); break;
    case 0x094: if (m.ext[0] == 0) hit = 1; break;
    case 0x09F:
      if (move == "TECHNOBLAST"_h) hit = 0, one_of({t.ELECTRIC, t.FIRE, t.ICE, t.WATER});
      break;
    case 0x0A4: {
      static constexpr uint32_t kLooks[] = {"BODYSLAM"_h, "THUNDERSHOCK"_h, "VINEWHIP"_h, "FAIRYWIND"_h, "CONFUSION"_h,
                                            "WATERPULSE"_h, "MUDSHOT"_h, "ROCKTHROW"_h, "MUDSLAP"_h, "ICESHARD"_h,
                                            "INCINERATE"_h, "SHADOWSNEAK"_h, "GUST"_h, "SWIFT"_h, "PSYWAVE"_h};
      move = kLooks[m.ext[0] > 0 && m.ext[0] < 15 ? m.ext[0] : 0];
      break;
    }
    case 0x0AE: show = false; break;  // Mirror Move
    case 0x0D4: if (!m.damaging_turn) hit = 1; break;
    case 0x0F9: show = battle.field_effects[MagicRoom] == 0; break;
    case 0x10A: {
      const int32_t* side = battle.side_effects[user.opposing_side()];
      if (side[LightScreen] > 0 || side[Reflect] > 0 || side[AuroraVeil] > 0) hit = 1;
      break;
    }
    case 0x10D: if (!user.has_type(t.GHOST)) hit = 1; break;
    case 0x106: case 0x107: case 0x108:
      show = m.ext[0] == 0;
      if (m.ext[3]) move = m.code == 0x106 ? "FIREPLEDGE"_h : m.code == 0x107 ? "WATERPLEDGE"_h : "GRASSPLEDGE"_h;
      break;
    case 0x16F: if (m.ext[0]) hit = 1; break;
    case 0x111: if (!battle.future_sight) hit = 1; break;
    case 0x11F: show = battle.field_effects[TrickRoom] == 0; break;
    case 0x124: show = battle.field_effects[WonderRoom] == 0; break;
    default: break;
  }
  if (show) {
    if (user.effects[ParentalBond] == 1) battle.common_animation("ParentalBond", &user, target);
    else battle.scene->move_animation(move, hit, user, target);
  }
  if (m.code == 0x019) {
    if (m.info.hash == "AROMATHERAPY"_h)
      B(user).display("A soothing aroma wafted through the area!");
    else if (m.info.hash == "HEALBELL"_h)
      B(user).display("A bell chimed!");
  }
  if (m.code == 0x0E5) B(user).display("All Pokémon that hear the song will faint in three turns!");
}

void self_ko(Move& m, Battler& user) {
  if (m.code == 0x170) {  // Mind Blown
    if (!user.takes_indirect_damage()) return;
    user.reduce_hp(ruby_round(user.totalhp / 2.0), false);
    user.item_hp_heal_check();
    return;
  }
  if (!in_list(m.code, {0x0E0, 0x0E1, 0x0E2, 0x0E3, 0x0E4})) return;
  if (user.fainted()) return;
  user.reduce_hp(user.hp, false);
  user.item_hp_heal_check();
  if (m.code == 0x0E3) B(user).pos_effects[user.index][HealingWish] = 1;
  if (m.code == 0x0E4) B(user).pos_effects[user.index][LunarDance] = 1;
}

// Flame Burst singes the target's neighbours too.
static void bursting_flame(Battler& target) {
  Battle& battle = B(target);
  Battler* hit[kMaxBattlers];
  int hp[kMaxBattlers], n = 0;
  for (Battler& b : battle.battlers) {
    if (b.fainted() || b.index == target.index || b.opposes(target.index)) continue;
    if (!b.near(target) || !b.takes_indirect_damage()) continue;
    hit[n] = &b;
    hp[n++] = b.hp;
    b.reduce_hp(b.totalhp / 16, false);
  }
  if (n == 2)
    battle.displayf("The bursting flame hit {1} and {2}!", hit[0]->this_name(true), hit[1]->this_name(true));
  else if (n == 1)
    battle.displayf("The bursting flame hit {1}!", hit[0]->this_name(true));
  bool switched[kMaxBattlers] = {};
  for (int i = 0; i < n; ++i) {
    hit[i]->item_hp_heal_check();
    switched[i] = hit[i]->abilities_on_damage_taken(hp[i]);
  }
  for (int i = 0; i < n; ++i)
    if (switched[i]) hit[i]->effects_on_switch_in(true);
}

void effect_when_dealing_damage(Move& m, Battler& user, Battler& target) {
  if (m.code == 0x074) return bursting_flame(target);
  if (m.code == 0x0F5) {  // Incinerate (gems only from gen 6)
    if (target.damage_state.substitute || target.damage_state.berry_weakened) return;
    if (!B(user).item_is_berry(target.item)) return;
    const char* name = target.item_name();  // upstream reads it after the item is gone: "'s  was incinerated!"
    target.remove_item();
    B(user).displayf("{1}'s {2} was incinerated!", target.this_name(), name);
    return;
  }
  if (m.code != 0x03B && m.code != 0x03C && m.code != 0x03D && m.code != 0x03E && m.code != 0x03F &&
      m.code != 0x15F)
    return;
  if (B(user).all_fainted(target.index)) return;
  int s[10];
  const int n = stat_list(m, s);
  bool anim = true;
  for (int i = 0; i < n; i += 2) {
    if (!user.can_lower_stat_stage(static_cast<BStat>(s[i]), &user, &m)) continue;
    if (user.lower_stat_stage(static_cast<BStat>(s[i]), s[i + 1], &user, anim)) anim = false;
  }
}

void effect_against_target(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  switch (m.code) {
    case 0x019: aromatherapy_heal(battle, *target.pokemon, &target); return;
    case 0x049: defog(m, user, target); return;
    case 0x138:  // Aromatic Mist
      target.raise_stat_stage(kSpDef, 1, &user);
      return;
    case 0x13B: case 0x147:  // Hyperspace Fury and Hole
      for (Effect e : {BanefulBunker, KingsShield, Protect, SpikyShield}) target.effects[e] = 0;
      for (SideEffect e : {CraftyShield, MatBlock, QuickGuard, WideGuard}) battle.side_effects[target.own_side()][e] = 0;
      return;
    case 0x141:  // Topsy-Turvy
      for (int& st : target.stages) st = -st;
      battle.displayf("{1}'s stats were reversed!", target.this_name());
      return;
    case 0x145:
      target.effects[Electrify] = 1;
      battle.displayf("{1}'s moves have been electrified!", target.this_name());
      return;
    case 0x148:  // Powder (upstream names the user)
      target.effects[Powder] = 1;
      battle.displayf("{1} is covered in powder!", user.this_name());
      return;
    case 0x160: {  // Strength Sap
      static const int kMul[13] = {2, 2, 2, 2, 2, 2, 2, 3, 4, 5, 6, 7, 8};
      static const int kDiv[13] = {8, 7, 6, 5, 4, 3, 2, 2, 2, 2, 2, 2, 2};
      const int st = target.stages[kAtk] + 6;
      int heal = target.attack * kMul[st] / kDiv[st];
      if (target.can_lower_stat_stage(kAtk, &user, &m)) target.lower_stat_stage(kAtk, 1, &user);
      if (target.has_active_ability("LIQUIDOOZE"_h)) {
        battle.show_ability_splash(target);
        user.reduce_hp(heal);
        battle.displayf("{1} sucked up the liquid ooze!", user.this_name());
        battle.hide_ability_splash(target);
        user.item_hp_heal_check();
      } else if (user.can_heal()) {
        if (user.has_active_item("BIGROOT"_h)) heal = static_cast<int>(heal * 1.3);
        user.recover_hp(heal);
        battle.displayf("{1}'s HP was restored.", user.this_name());
      }
      return;
    }
    case 0x161:  // Speed Swap
      std::swap(user.speed, target.speed);
      battle.displayf("{1} switched Speed with its target!", user.this_name());
      return;
    case 0x165: {  // Core Enforcer
      if (target.damage_state.substitute || target.effects[GastroAcid] || target.unstoppable_ability()) return;
      const Choice::Kind k = battle.choices[target.index].kind;
      if (k != Choice::UseItem && !((k == Choice::UseMove || k == Choice::Shift) && target.moved_this_round())) return;
      target.effects[GastroAcid] = 1;
      target.effects[Truant] = 0;
      battle.displayf("{1}'s Ability was suppressed!", target.this_name());
      target.on_ability_changed(target.ability);
      return;
    }
    case 0x16B: target.effects[Instruct] = 1; return;
    case 0x16E:  // Floral Healing
      target.recover_hp(battle.terrain == Terrain::Grassy ? ruby_round(target.totalhp * 2 / 3.0)
                                                          : ruby_round(target.totalhp / 2.0));
      battle.displayf("{1}'s HP was restored.", target.this_name());
      return;
    case 0x037:  // Acupressure
      target.raise_stat_stage(static_cast<BStat>(m.ext[battle.random(m.ext_n)]), 2, &user);
      return;
    case 0x040:  // Flatter
      if (target.can_raise_stat_stage(kSpAtk, &user, &m)) target.raise_stat_stage(kSpAtk, 1, &user);
      if (target.can_confuse(&user, false, &m)) target.confuse();
      return;
    case 0x058:  // Power Split
      user.attack = target.attack = (user.attack + target.attack) / 2;
      user.spatk = target.spatk = (user.spatk + target.spatk) / 2;
      battle.displayf("{1} shared its power with the target!", user.this_name());
      return;
    case 0x059: {  // Guard Split (Wonder Room swaps what is read, not what is set)
      const int def = (user.defense() + target.defense()) / 2, spdef = (user.spdef() + target.spdef()) / 2;
      user.defense_ = target.defense_ = def;
      user.spdef_ = target.spdef_ = spdef;
      battle.displayf("{1} shared its guard with the target!", user.this_name());
      return;
    }
    case 0x05A: {  // Pain Split
      const int hp = (user.hp + target.hp) / 2;
      for (Battler* b : {&user, &target}) {
        if (b->hp > hp) b->reduce_hp(b->hp - hp, false, false);
        else if (b->hp < hp) b->recover_hp(hp - b->hp, false);
      }
      battle.display("The battlers shared their pain!");
      user.item_hp_heal_check();
      target.item_hp_heal_check();
      return;
    }
    case 0x05D:  // Sketch: learned for good
      for (int i = 0; i < user.move_count; ++i) {
        if (user.moves[i].id != m.id) continue;
        const uint16_t learned = static_cast<uint16_t>(target.last_regular_move_used);
        MoveInfo mi;
        battle.data->move(learned, &mi);
        user.pokemon->moves[i] = learned;
        user.pokemon->pp[i] = mi.pp;
        user.pokemon->pp_ups[i] = 0;
        battle.make_move(user.moves[i], learned, mi.pp, i);
        ++user.moves_gen;
        battle.displayf("{1} learned {2}!", user.this_name(), battle.move_name(learned));
        break;
      }
      return;
    case 0x061:  // Soak
      target.change_types_to(battle.T.WATER);
      battle.displayf("{1} transformed into the {2} type!", target.this_name(), battle.data->type_name(battle.T.WATER));
      return;
    case 0x142: case 0x143: {  // Trick-or-Treat, Forest's Curse
      const int t = m.code == 0x142 ? battle.T.GHOST : battle.T.GRASS;
      target.effects[Type3] = t;
      battle.displayf("{1} transformed into the {2} type!", target.this_name(), battle.data->type_name(t));
      return;
    }
    case 0x063: case 0x066: {  // Simple Beam, Entrainment
      const uint32_t old = target.ability;
      battle.show_ability_splash(target);
      target.ability = m.code == 0x063 ? "SIMPLE"_h : user.ability;
      battle.displayf("{1} acquired {2}!", target.this_name(), target.ability_name());
      battle.hide_ability_splash(target);
      target.on_ability_changed(old);
      if (m.code == 0x066) target.effects_on_switch_in();
      return;
    }
    case 0x065: {  // Role Play
      const uint32_t old = user.ability;
      battle.show_ability_splash(user);
      user.ability = target.ability;
      battle.displayf("{1} copied {2}'s {3}!", user.this_name(), target.this_name(true), target.ability_name());
      battle.hide_ability_splash(user);
      user.on_ability_changed(old);
      user.effects_on_switch_in();
      return;
    }
    case 0x067: {  // Skill Swap
      const uint32_t mine = user.ability, theirs = target.ability;
      const bool show = user.opposes(target.index);
      if (show) {
        battle.show_ability_splash(user);
        battle.show_ability_splash(target);
      }
      user.ability = theirs;
      target.ability = mine;
      battle.displayf("{1} swapped Abilities with its target!", user.this_name());
      if (show) {
        battle.hide_ability_splash(user);
        battle.hide_ability_splash(target);
      }
      user.on_ability_changed(mine);
      target.on_ability_changed(theirs);
      user.effects_on_switch_in();
      target.effects_on_switch_in();
      return;
    }
    case 0x068:  // Gastro Acid
      target.effects[GastroAcid] = 1;
      target.effects[Truant] = 0;
      battle.displayf("{1}'s Ability was suppressed!", target.this_name());
      target.on_ability_changed(target.ability);
      return;
    case 0x094:  // Present
      if (m.ext[0] > 0) return;
      target.recover_hp(target.totalhp / 4);
      battle.displayf("{1}'s HP was restored.", target.this_name());
      return;
    case 0x0B0:  // Me First
      user.effects[MeFirst] = 1;
      user.use_move_simple(battle.choices[target.index].move->id);
      user.effects[MeFirst] = 0;
      return;
    case 0x0BB:  // Heal Block
      target.effects[HealBlock] = 5;
      battle.displayf("{1} was prevented from healing!", target.this_name());
      target.item_status_cure_check();
      return;
    case 0x0DF:  // Heal Pulse
      target.recover_hp(m.flag('m') && user.has_active_ability("MEGALAUNCHER"_h) ? ruby_round(target.totalhp * 3 / 4.0)
                                                                               : ruby_round(target.totalhp / 2.0));
      battle.displayf("{1}'s HP was restored.", target.this_name());
      return;
    case 0x11D:  // After You
      target.effects[MoveNext] = 1;
      target.effects[Quash] = 0;
      battle.displayf("{1} took the kind offer!", target.this_name());
      return;
    case 0x137: case 0x13E: case 0x13F: case 0x15C: group_change(m, user, target); return;
    case 0x140:
      if (group_member(m, target)) group_change(m, user, target);
      return;
    case 0x159:  // Toxic Thread
      if (target.can_poison(&user, false, &m)) target.poison(&user);
      if (target.can_lower_stat_stage(kSpeed, &user, &m)) target.lower_stat_stage(kSpeed, 1, &user);
      return;
    case 0x15B: target.cure_status(); return;  // Purify
    case 0x16A:  // Spotlight
      target.effects[Spotlight] = 1;
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.index != target.index && !b.opposes(target.index) &&
            b.effects[Spotlight] >= target.effects[Spotlight])
          target.effects[Spotlight] = b.effects[Spotlight] + 1;
      battle.displayf("{1} became the center of attention!", target.this_name());
      return;
    case 0x11E: {  // Quash
      int highest = 0;
      for (const Battler& b : battle.battlers) highest = std::max<int>(highest, b.effects[Quash]);
      target.effects[Quash] = highest + 1;
      target.effects[MoveNext] = 0;
      battle.displayf("{1}'s move was postponed!", target.this_name());
      return;
    }
    case 0x16F:  // Pollen Puff
      if (!m.ext[0]) return;
      target.recover_hp(target.totalhp / 2);
      battle.displayf("{1}'s HP was restored.", target.this_name());
      return;
    case 0x0E5:
      target.effects[PerishSong] = 4;
      target.effects[PerishSongUser] = user.index;
      return;
    case 0x10F:
      target.effects[Nightmare] = 1;
      battle.displayf("{1} began having a nightmare!", target.this_name());
      return;
    case 0x09C:
      target.effects[HelpingHand] = 1;
      battle.displayf("{1} is ready to help {2}!", user.this_name(), target.this_name(true));
      return;
    case 0x05C:  // Mimic
      for (int i = 0; i < user.move_count; ++i) {
        if (user.moves[i].id != m.id) continue;
        const int learned = target.last_regular_move_used;
        battle.make_move(user.moves[i], static_cast<uint16_t>(learned), 0, -1);
        ++user.moves_gen;
        user.moves[i].pp = user.moves[i].info.pp;
        battle.displayf("{1} learned {2}!", user.this_name(), battle.move_name(learned));
        break;
      }
      return;
    case 0x069: user.transform(target); return;
    case 0x0F2: {  // Trick, Switcheroo
      const uint32_t mine = user.item, theirs = target.item;
      user.set_item(theirs);
      user.effects[ChoiceBand] = -1;
      user.effects[Unburden] = !user.item && mine;
      target.set_item(mine);
      target.effects[ChoiceBand] = -1;
      target.effects[Unburden] = !target.item && theirs;
      // Kept after a wild battle
      if (battle.wild_battle() && target.opposes() && target.initial_item() == theirs && !user.initial_item())
        user.initial_item() = theirs;
      battle.displayf("{1} switched items with its opponent!", user.this_name());
      if (theirs) battle.displayf("{1} obtained {2}.", user.this_name(), battle.item_name(theirs));
      if (mine) battle.displayf("{1} obtained {2}.", target.this_name(), battle.item_name(mine));
      user.held_item_trigger_check();
      target.held_item_trigger_check();
      return;
    }
    case 0x0F3: {  // Bestow
      const char* name = user.item_name();
      target.set_item(user.item);
      const bool keep = battle.wild_battle() && user.opposes() && user.initial_item() == user.item && !target.initial_item();
      if (keep) target.initial_item() = user.item;
      user.remove_item(keep);
      battle.displayf("{1} received {2} from {3}!", target.this_name(), name, user.this_name(true));
      target.held_item_trigger_check();
      return;
    }
    case 0x0F7:  // Fling
      if (target.damage_state.substitute) return;
      if (target.has_active_ability("SHIELDDUST"_h) && !battle.mold_breaker) return;
      switch (user.item) {
        case "POISONBARB"_h: if (target.can_poison(&user, false, &m)) target.poison(&user); break;
        case "TOXICORB"_h: if (target.can_poison(&user, false, &m)) target.poison(&user, nullptr, true); break;
        case "FLAMEORB"_h: if (target.can_burn(&user, false, &m)) target.burn(&user); break;
        case "LIGHTBALL"_h: if (target.can_paralyze(&user, false, &m)) target.paralyze(&user); break;
        case "KINGSROCK"_h: case "RAZORFANG"_h: target.flinch(&user); break;
        default: target.held_item_trigger_check(user.item); break;
      }
      return;
    case 0x0F8:  // Embargo
      target.effects[Embargo] = 5;
      battle.displayf("{1} can't use items anymore!", target.this_name());
      return;
    case 0x01B: {  // Psycho Shift
      const char* msg = nullptr;
      switch (user.status) {
        case Status::Sleep: target.sleep(); msg = "{1} woke up."; break;
        case Status::Poison: target.poison(&user, nullptr, user.status_count != 0); msg = "{1} was cured of its poisoning."; break;
        case Status::Burn: target.burn(&user); msg = "{1}'s burn was healed."; break;
        case Status::Paralysis: target.paralyze(&user); msg = "{1} was cured of paralysis."; break;
        case Status::Frozen: target.freeze(); msg = "{1} was thawed out."; break;
        default: break;
      }
      if (msg) {
        user.cure_status(false);
        battle.displayf(msg, user.this_name());
      }
      return;
    }
    case 0x14F:  // Draining Kiss, Oblivion Wing
      if (target.damage_state.hp_lost <= 0) return;
      user.recover_hp_from_drain(ruby_round(target.damage_state.hp_lost * 0.75), target);
      return;
    case 0x055:  // Psych Up
      for (int i = 0; i < kBStatCount; ++i) user.stages[i] = target.stages[i];
      user.effects[FocusEnergy] = target.effects[FocusEnergy];
      user.effects[LaserFocus] = target.effects[LaserFocus];
      battle.displayf("{1} copied {2}'s stat changes!", user.this_name(), target.this_name(true));
      return;
    default: break;
  }
  const Family f = family(m.code);
  switch (f) {
    case Family::Sleep: case Family::Poison: case Family::Paralysis: case Family::Burn: case Family::Freeze:
    case Family::Flinch: case Family::Confuse:
      if (!damaging(m)) inflict_family(f, m, user, target);
      return;
    case Family::TargetStatDown: {
      if (damaging(m)) return;
      int s[10];
      stat_list(m, s);
      target.lower_stat_stage(static_cast<BStat>(s[0]), s[1], &user);
      return;
    }
    case Family::TargetMultiStatDown: {
      if (damaging(m)) return;
      int s[10];
      const int n = stat_list(m, s);
      bool anim = true;
      for (int i = 0; i < n; i += 2) {
        if (!target.can_lower_stat_stage(static_cast<BStat>(s[i]), &user, &m)) continue;
        if (target.lower_stat_stage(static_cast<BStat>(s[i]), s[i + 1], &user, anim)) anim = false;
      }
      return;
    }
    default:
      break;
  }
  switch (m.code) {
    case 0x004:
      target.effects[Yawn] = 2;
      battle.displayf("{1} made {2} drowsy!", user.this_name(), target.this_name(true));
      break;
    case 0x016:
      if (!damaging(m)) target.attract(user);
      break;
    case 0x041:
      if (target.can_raise_stat_stage(kAtk, &user, &m)) target.raise_stat_stage(kAtk, 2, &user);
      if (target.can_confuse(&user, false, &m)) target.confuse();
      break;
    case 0x050:
      if (target.damage_state.calc_damage > 0 && !target.damage_state.substitute &&
          target.has_altered_stat_stages()) {
        target.reset_stat_stages();
        battle.displayf("{1}'s stat changes were removed!", target.this_name());
      }
      break;
    case 0x052: case 0x053: case 0x054:  // Power, Guard and Heart Swap
      for (int s = kAtk; s <= kEvasion; ++s) {
        if (m.code == 0x052 && s != kAtk && s != kSpAtk) continue;
        if (m.code == 0x053 && s != kDef && s != kSpDef) continue;
        std::swap(user.stages[s], target.stages[s]);
      }
      battle.displayf(m.code == 0x052   ? "{1} switched all changes to its Attack and Sp. Atk with the target!"
                      : m.code == 0x053 ? "{1} switched all changes to its Defense and Sp. Def with the target!"
                                        : "{1} switched stat changes with the target!",
                      user.this_name());
      break;
    case 0x062:
      user.change_types_from(target);
      battle.displayf("{1}'s type changed to match {2}'s!", user.this_name(), target.this_name(true));
      break;
    case 0x0A6:
      user.effects[LockOn] = 2;
      user.effects[LockOnPos] = target.index;
      battle.displayf("{1} took aim at {2}!", user.this_name(), target.this_name(true));
      break;
    case 0x0A7:
      target.effects[Foresight] = 1;
      battle.displayf("{1} was identified!", target.this_name());
      break;
    case 0x0A8:
      target.effects[MiracleEye] = 1;
      battle.displayf("{1} was identified!", target.this_name());
      break;
    case 0x0CD: case 0x14D:
      if (!m.damaging_turn) break;
      [[fallthrough]];
    case 0x0AD:
      target.effects[BanefulBunker] = target.effects[KingsShield] = target.effects[Protect] =
          target.effects[SpikyShield] = 0;
      battle.side_effects[target.own_side()][CraftyShield] = 0;
      battle.side_effects[target.own_side()][MatBlock] = 0;
      battle.side_effects[target.own_side()][QuickGuard] = 0;
      battle.side_effects[target.own_side()][WideGuard] = 0;
      break;
    case 0x0AE:
      user.use_move_simple(target.last_regular_move_used, target.index);
      break;
    case 0x0B9:
      target.effects[Disable] = 5;
      target.effects[DisableMove] = target.last_regular_move_used;
      battle.displayf("{1}'s {2} was disabled!", target.this_name(), battle.move_name(target.last_regular_move_used));
      target.item_status_cure_check();
      break;
    case 0x0B7:
      target.effects[Torment] = 1;
      battle.displayf("{1} was subjected to torment!", target.this_name());
      target.item_status_cure_check();
      break;
    case 0x11A:
      target.effects[Telekinesis] = 3;
      battle.displayf("{1} was hurled into the air!", target.this_name());
      break;
    case 0x0BA:
      target.effects[Taunt] = 4;
      battle.displayf("{1} fell for the taunt!", target.this_name());
      target.item_status_cure_check();
      break;
    case 0x0BC:
      target.effects[Encore] = 4;
      target.effects[EncoreMove] = target.last_regular_move_used;
      battle.displayf("{1} received an encore!", target.this_name());
      target.item_status_cure_check();
      break;
    case 0x0C8: case 0x0CE:  // the only TwoTurnMoves with an effect of their own
      if (!m.damaging_turn)
        charging_turn_effect(m, user, target);
      else if (m.code == 0x0CE)
        target.effects[SkyDrop] = -1;
      break;
    case 0x0CF: case 0x0D0:
      if (target.fainted() || target.damage_state.substitute) break;
      if (target.effects[Trapping] > 0) break;
      target.effects[Trapping] = user.has_active_item("GRIPCLAW"_h) ? 8 : 5 + battle.random(2);
      target.effects[TrappingMove] = m.id;
      target.effects[TrappingUser] = user.index;
      trapping_message(m, user, target);
      break;
    case 0x0DC:
      target.effects[LeechSeed] = user.index;
      battle.displayf("{1} was seeded!", target.this_name());
      break;
    case 0x064: {  // Worry Seed
      const uint32_t old = target.ability;
      battle.show_ability_splash(target);
      target.ability = "INSOMNIA"_h;
      battle.displayf("{1} acquired {2}!", target.this_name(), target.ability_name());
      battle.hide_ability_splash(target);
      target.on_ability_changed(old);
      break;
    }
    case 0x0B3:
      battle.displayf("{1} turned into {2}!", m.info.name, battle.move_name(m.ext[0]));
      user.use_move_simple(m.ext[0], target.index);
      break;
    case 0x0DD: case 0x0DE: {
      if (target.damage_state.hp_lost <= 0) break;
      const int gain = ruby_round(target.damage_state.hp_lost / 2.0);
      user.recover_hp_from_drain(gain, target);
      break;
    }
    case 0x0EC:
      if (battle.wild_battle() && target.level <= user.level && battle.can_run_flag &&
          (target.effects[Substitute] == 0 || ignores_substitute(m, &user)))
        battle.decision = 3;
      break;
    case 0x0EF:
      if (damaging(m)) break;
      target.effects[MeanLook] = user.index;
      battle.displayf("{1} can no longer escape!", target.this_name());
      break;
    case 0x10D:
      if (!user.has_type(T(user).GHOST)) break;
      battle.displayf("{1} cut its own HP and laid a curse on {2}!", user.this_name(), target.this_name(true));
      target.effects[Curse] = 1;
      user.reduce_hp(user.totalhp / 2, false);
      user.item_hp_heal_check();
      break;
    case 0x10E:
      for (int i = 0; i < target.move_count; ++i) {
        Move& tm = target.moves[i];
        if (tm.id != target.last_regular_move_used) continue;
        const int red = tm.pp < 4 ? tm.pp : 4;
        target.set_pp(tm, tm.pp - red);
        battle.displayf("It reduced the PP of {1}'s {2} by {3}!", target.this_name(true), tm.info.name,
                        battle.itoa(red));
        break;
      }
      break;
    case 0x111: {
      if (battle.future_sight) break;
      int32_t* e = battle.pos_effects[target.index];
      e[FutureSightCounter] = 3;
      e[FutureSightMove] = m.id;
      e[FutureSightUserIndex] = user.index;
      e[FutureSightUserPartyIndex] = user.pokemon_index;
      if (m.info.hash == "DOOMDESIRE"_h)
        battle.displayf("{1} chose Doom Desire as its destiny!", user.this_name());
      else
        battle.displayf("{1} foresaw an attack!", user.this_name());
      break;
    }
    default:
      break;
  }
}

void effect_general(Move& m, Battler& user) {
  Battle& battle = B(user);
  switch (m.code) {
    case 0x057: {  // Power Trick
      const int atk = user.attack;
      user.attack = user.defense();
      user.defense_ = atk;
      user.effects[PowerTrick] = !user.effects[PowerTrick];
      battle.displayf("{1} switched its Attack and Defense!", user.this_name());
      return;
    }
    case 0x079: battle.field_effects[FusionBolt] = 1; return;
    case 0x07A: battle.field_effects[FusionFlare] = 1; return;
    case 0x0B1:
      user.effects[MagicCoat] = 1;
      battle.displayf("{1} shrouded itself with Magic Coat!", user.this_name());
      return;
    case 0x0B2:  // Snatch
      user.effects[Snatch] = 1;
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.effects[Snatch] >= user.effects[Snatch]) user.effects[Snatch] = b.effects[Snatch] + 1;
      battle.displayf("{1} waits for a target to make a move!", user.this_name());
      return;
    case 0x0B8:
      user.effects[Imprison] = 1;
      battle.displayf("{1} sealed any moves its target shares with it!", user.this_name());
      return;
    case 0x118:  // Gravity
      battle.field_effects[Gravity] = 5;
      battle.display("Gravity intensified!");
      for (Battler& b : battle.battlers) {
        if (b.fainted()) continue;
        bool show = false;
        if (b.in_two_turn_attack({0x0C9, 0x0CC, 0x0CE})) {
          b.effects[TwoTurnAttack] = -1;
          if (!b.moved_this_round()) battle.clear_choice(b.index);
          show = true;
        }
        if (b.effects[MagnetRise] > 0 || b.effects[Telekinesis] > 0 || b.effects[SkyDrop] >= 0) {
          b.effects[MagnetRise] = 0;
          b.effects[Telekinesis] = 0;
          b.effects[SkyDrop] = -1;
          show = true;
        }
        if (show) battle.displayf("{1} couldn't stay airborne because of gravity!", b.this_name());
      }
      return;
    case 0x124:  // Wonder Room
      if (battle.field_effects[WonderRoom] > 0) {
        battle.field_effects[WonderRoom] = 0;
        battle.display("Wonder Room wore off, and the Defense and Sp. Def stats returned to normal!");
      } else {
        battle.field_effects[WonderRoom] = 5;
        battle.display("It created a bizarre area in which the Defense and Sp. Def stats are swapped!");
      }
      return;
    case 0x146:
      if (battle.field_effects[IonDeluge]) return;
      battle.field_effects[IonDeluge] = 1;
      battle.display("A deluge of ions showers the battlefield!");
      return;
    case 0x14A:
      battle.side_effects[user.own_side()][CraftyShield] = 1;
      battle.displayf("Crafty Shield protected {1}!", user.team_name(true));
      return;
    case 0x152:
      battle.field_effects[FairyLock] = 2;
      battle.display("No one will be able to run away during the next turn!");
      return;
    case 0x153:
      battle.side_effects[user.opposing_side()][StickyWeb] = 1;
      battle.displayf("A sticky web has been laid out beneath {1}'s feet!", user.opposing_team_name(true));
      return;
    case 0x0B5: user.use_move_simple(m.ext[battle.random(m.ext_n)]); return;  // Assist
    case 0x134:
      if (battle.wild_battle() && user.opposes())
        battle.displayf("Congratulations from {1}!", user.this_name(true));
      else
        battle.displayf("Congratulations, {1}!", battle.owner_name(user.index));
      return;
    case 0x149:
      battle.side_effects[user.own_side()][MatBlock] = 1;
      battle.displayf("{1} intends to flip up a mat and block incoming attacks!", user.this_name());
      return;
    case 0x14E: {  // Geomancy
      if (!m.damaging_turn) return;
      bool anim = true;
      for (BStat s : {kSpAtk, kSpDef, kSpeed})
        if (user.can_raise_stat_stage(s, &user, &m) && user.raise_stat_stage(s, 2, &user, anim)) anim = false;
      return;
    }
    case 0x173: battle.start_terrain(&user, Terrain::Psychic); return;
    case 0x154: battle.start_terrain(&user, Terrain::Electric); return;
    case 0x155: battle.start_terrain(&user, Terrain::Grassy); return;
    case 0x156: battle.start_terrain(&user, Terrain::Misty); return;
    case 0x157:
      if (!user.opposes()) battle.field_effects[HappyHour] = 1;
      battle.display("Everyone is caught up in the happy atmosphere!");
      return;
    case 0x15E:
      user.effects[LaserFocus] = 2;
      battle.displayf("{1} concentrated intensely!", user.this_name());
      return;
    case 0x05B:
      battle.side_effects[user.own_side()][Tailwind] = 4;
      battle.displayf("The Tailwind blew from behind {1}!", user.team_name(true));
      return;
    case 0x0D7: {
      int32_t* pos = battle.pos_effects[user.index];
      pos[Wish] = 2;
      pos[WishAmount] = ruby_round(user.totalhp / 2.0);
      pos[WishMaker] = user.pokemon_index;
      return;
    }
    case 0x0E6:
      user.effects[Grudge] = 1;
      battle.displayf("{1} wants its target to bear a grudge!", user.this_name());
      return;
    case 0x0E7:
      user.effects[DestinyBond] = 1;
      battle.displayf("{1} is hoping to take its attacker down with it!", user.this_name());
      return;
    case 0x035: {  // Shell Smash
      bool anim = true;
      for (BStat s : {kDef, kSpDef})
        if (user.can_lower_stat_stage(s, &user, &m) && user.lower_stat_stage(s, 1, &user, anim)) anim = false;
      anim = true;
      for (BStat s : {kAtk, kSpAtk, kSpeed})
        if (user.can_raise_stat_stage(s, &user, &m) && user.raise_stat_stage(s, 2, &user, anim)) anim = false;
      return;
    }
    case 0x0C2:  // Hyper Beam
      user.effects[HyperBeam] = 2;
      user.current_move = m.id;
      return;
    case 0x019:  // pbTarget(user) == :UserSide is never true upstream: only the party is healed here
      for (int i = 0; i < battle.party_size(user.index); ++i) {
        Pokemon& p = battle.party_of(user.index)[i];
        if (!battle.able(p) || p.status == Status::None) continue;
        if (battle.find_battler(i, user.index)) continue;
        aromatherapy_heal(battle, p, nullptr);
      }
      return;
    case 0x05F: {
      const int t = m.ext[battle.random(m.ext_n)];
      user.change_types_to(t);
      battle.displayf("{1} transformed into the {2} type!", user.this_name(),
                      battle.data->type_name(static_cast<uint8_t>(t)));
      return;
    }
    case 0x0B6: user.use_move_simple(m.ext[0]); return;
    case 0x031:  // Autotomize, then the stat raise below
      if (user.pb_weight() + user.effects[WeightChange] > 1) {
        user.effects[WeightChange] -= 1000;
        battle.displayf("{1} became nimble!", user.this_name());
      }
      break;
    case 0x051:  // Haze
      for (Battler& b : battle.battlers)
        if (!b.fainted()) b.reset_stat_stages();
      battle.display("All stat changes were eliminated!");
      return;
    case 0x109:  // Pay Day
      if (user.owned_by_player()) battle.field_effects[PayDay] += 5 * user.level;
      battle.display("Coins were scattered everywhere!");
      return;
    case 0x0D1: {  // Uproar
      if (user.effects[Uproar] > 0) return;
      user.effects[Uproar] = 3;
      user.current_move = m.id;
      battle.displayf("{1} caused an uproar!", user.this_name());
      Battler* prio[kMaxBattlers];
      const int n = battle.priority(prio, true);
      for (int i = 0; i < n; ++i) {
        Battler& b = *prio[i];
        if (b.fainted() || b.status != Status::Sleep) continue;
        if (b.has_active_ability("SOUNDPROOF"_h)) continue;
        b.cure_status();
      }
      return;
    }
    case 0x0F6: {  // Recycle
      const uint32_t item = user.recycle_item();
      user.set_item(item);
      if (battle.wild_battle() && !user.initial_item()) user.initial_item() = item;
      user.recycle_item() = 0;
      user.effects[PickupItem] = -1;
      user.effects[PickupUse] = 0;
      const char* name = user.item_name();
      battle.displayf(name[0] && std::strchr("AEIOUaeiou", name[0]) ? "{1} found an {2}!" : "{1} found a {2}!",
                      user.this_name(), name);
      user.held_item_trigger_check();
      return;
    }
    case 0x11F:  // Trick Room
      battle.displayf(battle.field_effects[TrickRoom] > 0 ? "{1} reverted the dimensions!" : "{1} twisted the dimensions!",
                      user.this_name());
      battle.field_effects[TrickRoom] = battle.field_effects[TrickRoom] > 0 ? 0 : 5;
      return;
    case 0x0F9:  // Magic Room
      if (battle.field_effects[MagicRoom] > 0) {
        battle.field_effects[MagicRoom] = 0;
        battle.display("The area returned to normal!");
      } else {
        battle.field_effects[MagicRoom] = 5;
        battle.display("It created a bizarre area in which Pokémon's held items lose their effects!");
      }
      return;
    case 0x119:
      user.effects[MagnetRise] = 5;
      battle.displayf("{1} levitated with electromagnetism!", user.this_name());
      return;
    default: break;
  }
  const Family f = family(m.code);
  switch (f) {
    case Family::StatUp: {
      if (damaging(m)) return;
      if (m.code == 0x01E) user.effects[DefenseCurl] = 1;
      if (m.code == 0x021) {
        user.effects[Charge] = 2;
        battle.displayf("{1} began charging power!", user.this_name());
      }
      if (m.code == 0x034) user.effects[Minimize] = 1;
      int s[10];
      stat_list(m, s);
      user.raise_stat_stage(static_cast<BStat>(s[0]), s[1], &user);
      return;
    }
    case Family::MultiStatUp: {
      if (damaging(m)) return;
      int s[10];
      const int n = stat_list(m, s);
      bool anim = true;
      for (int i = 0; i < n; i += 2) {
        if (!user.can_raise_stat_stage(static_cast<BStat>(s[i]), &user, &m)) continue;
        if (user.raise_stat_stage(static_cast<BStat>(s[i]), s[i + 1], &user, anim)) anim = false;
      }
      return;
    }
    case Family::Healing: {
      int amt = 0;
      if (m.code == 0x0D6) user.effects[Roost] = 1;
      if (m.code == 0x16D && battle.pb_weather() == Weather::Sandstorm) amt = ruby_round(user.totalhp * 2 / 3.0);
      else if (m.code == 0x0D5 || m.code == 0x0D6 || m.code == 0x15B || m.code == 0x16D) amt = ruby_round(user.totalhp / 2.0);
      if (m.code == 0x0D8) amt = m.ext[0];
      if (m.code == 0x0D9) {
        char buf[kMsgBytes];
        format(buf, sizeof(buf), "{1} slept and became healthy!", user.this_name());
        user.inflict_status(Status::Sleep, user.sleep_duration(3), buf);
        amt = user.totalhp - user.hp;
      }
      user.recover_hp(amt);
      battle.displayf("{1}'s HP was restored.", user.this_name());
      return;
    }
    case Family::Protect: {
      protect_effect(m.code, user) = 1;
      user.effects[ProtectRate] *= 2;  // gen 5
      if (m.code == 0x0E8)
        battle.displayf("{1} braced itself!", user.this_name());
      else if (m.code == 0x0AB || m.code == 0x0AC)
        battle.displayf("{1} protected {2}!", m.info.name, user.team_name(true));
      else
        battle.displayf("{1} protected itself!", user.this_name());
      return;
    }
    case Family::Weather:
      battle.start_weather(&user, weather_of(m.code), true);
      return;
    default:
      break;
  }
  int32_t* own = battle.side_effects[user.own_side()];
  int32_t* opp = battle.side_effects[user.opposing_side()];
  switch (m.code) {
    case 0x001:
      battle.display("But nothing happened!");
      break;
    case 0x018: {
      const Status old = user.status;
      user.cure_status(false);
      if (old == Status::Burn) battle.displayf("{1} healed its burn!", user.this_name());
      if (old == Status::Poison) battle.displayf("{1} cured its poisoning!", user.this_name());
      if (old == Status::Paralysis) battle.displayf("{1} cured its paralysis!", user.this_name());
      break;
    }
    case 0x01A:
      own[Safeguard] = 5;
      battle.displayf("{1} became cloaked in a mystical veil!", user.team_name());
      break;
    case 0x023:
      user.effects[FocusEnergy] = 2;
      battle.displayf("{1} is getting pumped!", user.this_name());
      break;
    case 0x056:
      own[Mist] = 5;
      battle.displayf("{1} became shrouded in mist!", user.team_name());
      break;
    case 0x05E: {
      const int t = m.ext[battle.random(m.ext_n)];
      user.change_types_to(t);
      battle.displayf("{1} transformed into the {2} type!", user.this_name(), battle.data->type_name(t));
      break;
    }
    case 0x060:
      user.change_types_to(m.ext[0]);
      battle.displayf("{1} transformed into the {2} type!", user.this_name(), battle.data->type_name(m.ext[0]));
      break;
    case 0x083:
      own[Round] = 1;
      for (Battler& b : battle.battlers) {  // an ally about to use it too goes next
        const Choice& c = battle.choices[b.index];
        if (b.fainted() || b.index == user.index || b.opposes(user.index)) continue;
        if (c.kind != Choice::UseMove || b.moved_this_round() || !c.move || c.move->code != 0x083) continue;
        b.effects[MoveNext] = 1;
        b.effects[Quash] = 0;
        break;
      }
      break;
    case 0x106: case 0x107: case 0x108: {
      user.effects[FirstPledge] = 0;
      if (!m.ext[0]) break;
      Battler& other = battle.battlers[m.ext[2]];
      battle.displayf("{1} is waiting for {2}'s move...", user.this_name(), other.this_name(true));
      other.effects[FirstPledge] = m.code;
      other.effects[MoveNext] = 1;
      user.last_move_failed = true;
      break;
    }
    case 0x120: {  // Ally Switch
      const int a = user.index, b = m.ext[0];
      battle.swap_battlers(a, b);
      battle.displayf("{1} and {2} switched places!", battle.battlers[b].this_name(), battle.battlers[a].this_name(true));
      break;
    }
    case 0x093:
      user.effects[Rage] = 1;
      break;
    case 0x09D:
      user.effects[MudSport] = 1;  // gen 5
      battle.display("Electricity's power was weakened!");
      break;
    case 0x09E:
      user.effects[WaterSport] = 1;
      battle.display("Fire's power was weakened!");
      break;
    case 0x0A1:
      own[LuckyChant] = 5;
      battle.displayf("The Lucky Chant shielded {1} from critical hits!", user.team_name(true));
      break;
    case 0x0A2:
      own[Reflect] = user.has_active_item("LIGHTCLAY"_h) ? 8 : 5;
      battle.displayf("{1} raised {2}'s Defense!", m.info.name, user.team_name(true));
      break;
    case 0x0A3:
      own[LightScreen] = user.has_active_item("LIGHTCLAY"_h) ? 8 : 5;
      battle.displayf("{1} raised {2}'s Special Defense!", m.info.name, user.team_name(true));
      break;
    case 0x167:
      own[AuroraVeil] = user.has_active_item("LIGHTCLAY"_h) ? 8 : 5;
      battle.displayf("{1} made {2} stronger against physical and special moves!", m.info.name, user.team_name(true));
      break;
    case 0x0AF:
      user.use_move_simple(m.ext[0]);
      break;
    case 0x0B4: {  // Sleep Talk
      int slots[mon::kMaxMoves];
      const int n = sleep_talk_moves(user, slots);
      if (n > 0) user.use_move_simple(user.moves[slots[battle.random(n)]].id, user.direct_opposing()->index);
      break;
    }
    case 0x0D4:
      if (user.effects[Bide] == 0) {
        user.effects[Bide] = 3;
        user.effects[BideDamage] = 0;
        user.effects[BideTarget] = -1;
        user.current_move = m.id;
      }
      --user.effects[Bide];
      break;
    case 0x0DA:
      user.effects[AquaRing] = 1;
      battle.displayf("{1} surrounded itself with a veil of water!", user.this_name());
      break;
    case 0x0DB:
      user.effects[Ingrain] = 1;
      battle.displayf("{1} planted its roots!", user.this_name());
      break;
    case 0x0EA:
      battle.displayf("{1} fled from battle!", user.this_name());
      battle.decision = 3;
      break;
    case 0x0EB:
      if (battle.wild_battle()) battle.decision = 3;
      break;
    case 0x103:
      ++opp[Spikes];
      battle.displayf("Spikes were scattered all around {1}'s feet!", user.opposing_team_name(true));
      break;
    case 0x104:
      ++opp[ToxicSpikes];
      battle.displayf("Poison spikes were scattered all around {1}'s feet!", user.opposing_team_name(true));
      break;
    case 0x105:
      opp[StealthRock] = 1;
      battle.displayf("Pointed stones float in the air around {1}!", user.opposing_team_name(true));
      break;
    case 0x10A:
      if (opp[LightScreen] > 0) {
        opp[LightScreen] = 0;
        battle.displayf("{1}'s Light Screen wore off!", user.opposing_team_name());
      }
      if (opp[Reflect] > 0) {
        opp[Reflect] = 0;
        battle.displayf("{1}'s Reflect wore off!", user.opposing_team_name());
      }
      if (opp[AuroraVeil] > 0) {
        opp[AuroraVeil] = 0;
        battle.displayf("{1}'s Aurora Veil wore off!", user.opposing_team_name());
      }
      break;
    case 0x03A: {  // Belly Drum
      user.reduce_hp(user.totalhp / 2 < 1 ? 1 : user.totalhp / 2, false);
      const bool contrary = user.has_active_ability("CONTRARY"_h);
      user.stages[kAtk] = contrary ? -6 : 6;
      battle.displayf("{1} cut its own HP and {2} its Attack!", user.this_name(), contrary ? "minimized" : "maximized");
      user.item_hp_heal_check();
      break;
    }
    case 0x10C:
      user.effects[Trapping] = 0;
      user.effects[TrappingMove] = -1;
      user.effects[Substitute] = m.ext[0];
      battle.displayf("{1} put in a substitute!", user.this_name());
      break;
    case 0x10D: {
      if (user.has_type(T(user).GHOST)) break;
      if (user.can_lower_stat_stage(kSpeed, &user, &m)) user.lower_stat_stage(kSpeed, 1, &user);
      bool anim = true;
      if (user.can_raise_stat_stage(kAtk, &user, &m))
        if (user.raise_stat_stage(kAtk, 1, &user, anim)) anim = false;
      if (user.can_raise_stat_stage(kDef, &user, &m)) user.raise_stat_stage(kDef, 1, &user, anim);
      break;
    }
    case 0x112: {
      ++user.effects[Stockpile];
      battle.displayf("{1} stockpiled {2}!", user.this_name(), battle.itoa(user.effects[Stockpile]));
      bool anim = true;
      if (user.can_raise_stat_stage(kDef, &user, &m))
        if (user.raise_stat_stage(kDef, 1, &user, anim)) {
          ++user.effects[StockpileDef];
          anim = false;
        }
      if (user.can_raise_stat_stage(kSpDef, &user, &m))
        if (user.raise_stat_stage(kSpDef, 1, &user, anim)) ++user.effects[StockpileSpDef];
      break;
    }
    case 0x114: {
      int gain = 0;
      const int n = user.effects[Stockpile] > 1 ? user.effects[Stockpile] : 1;
      if (n == 1) gain = user.totalhp / 4;
      if (n == 2) gain = user.totalhp / 2;
      if (n == 3) gain = user.totalhp;
      if (user.recover_hp(gain) > 0) battle.displayf("{1}'s HP was restored.", user.this_name());
      battle.displayf("{1}'s stockpiled effect wore off!", user.this_name());
      stockpile_wear_off(m, user);
      break;
    }
    case 0x117:
      user.effects[FollowMe] = 1;
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.index != user.index && !b.opposes(user.index) &&
            b.effects[FollowMe] >= user.effects[FollowMe])
          user.effects[FollowMe] = b.effects[FollowMe] + 1;
      if (m.info.hash == "RAGEPOWDER"_h) user.effects[RagePowder] = 1;
      battle.displayf("{1} became the center of attention!", user.this_name());
      break;
    default:
      break;
  }
}

void additional_effect(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  const Family f = family(m.code);
  switch (f) {
    case Family::Sleep: case Family::Poison: case Family::Paralysis: case Family::Burn: case Family::Freeze:
    case Family::Confuse:
      if (target.damage_state.substitute) return;
      if (can_inflict_family(f, m, user, target, false)) inflict_family(f, m, user, target);
      return;
    case Family::Recoil:
      if (m.code == 0x0FE && !target.damage_state.substitute && target.can_burn(&user, false, &m)) target.burn(&user);
      if (m.code == 0x0FD && !target.damage_state.substitute && target.can_paralyze(&user, false, &m)) target.paralyze(&user);
      return;
    case Family::TwoTurn:
      if (target.damage_state.substitute) return;
      if ((m.code == 0x0C5 || m.code == 0x0CC) && target.can_paralyze(&user, false, &m)) target.paralyze(&user);
      if (m.code == 0x0C6 && target.can_burn(&user, false, &m)) target.burn(&user);
      if (m.code == 0x0C7) target.flinch(&user);
      return;
    case Family::Flinch:
      if (target.damage_state.substitute) return;
      target.flinch(&user);
      return;
    case Family::StatUp: {
      int s[10];
      stat_list(m, s);
      if (user.can_raise_stat_stage(static_cast<BStat>(s[0]), &user, &m))
        user.raise_stat_stage(static_cast<BStat>(s[0]), s[1], &user);
      return;
    }
    case Family::MultiStatUp: {
      int s[10];
      const int n = stat_list(m, s);
      bool anim = true;
      for (int i = 0; i < n; i += 2) {
        if (!user.can_raise_stat_stage(static_cast<BStat>(s[i]), &user, &m)) continue;
        if (user.raise_stat_stage(static_cast<BStat>(s[i]), s[i + 1], &user, anim)) anim = false;
      }
      return;
    }
    case Family::TargetStatDown: {
      if (m.code == 0x04E) {  // Captivate
        if (user.gender == 2 || target.gender == 2 || user.gender == target.gender) return;
        if (target.has_active_ability("OBLIVIOUS"_h) && !battle.mold_breaker) return;
      }
      if (target.damage_state.substitute) return;
      int s[10];
      stat_list(m, s);
      if (!target.can_lower_stat_stage(static_cast<BStat>(s[0]), &user, &m)) return;
      target.lower_stat_stage(static_cast<BStat>(s[0]), s[1], &user);
      return;
    }
    case Family::TargetMultiStatDown: {
      if (target.damage_state.substitute) return;
      int s[10];
      const int n = stat_list(m, s);
      bool anim = true;
      for (int i = 0; i < n; i += 2) {
        if (!target.can_lower_stat_stage(static_cast<BStat>(s[i]), &user, &m)) continue;
        if (target.lower_stat_stage(static_cast<BStat>(s[i]), s[i + 1], &user, anim)) anim = false;
      }
      return;
    }
    default:
      break;
  }
  switch (m.code) {
    case 0x009: case 0x00B: case 0x00E: {
      if (target.damage_state.substitute) return;
      const int chance = additional_effect_chance(m, user, target, 10);
      if (chance == 0) return;
      if (battle.random(100) < chance) {
        if (m.code == 0x009 && target.can_paralyze(&user, false, &m)) target.paralyze(&user);
        if (m.code == 0x00B && target.can_burn(&user, false, &m)) target.burn(&user);
        if (m.code == 0x00E && target.can_freeze(&user, false, &m)) target.freeze();
      }
      if (battle.random(100) < chance) target.flinch(&user);
      break;
    }
    case 0x016:
      if (target.damage_state.substitute) return;
      if (target.can_attract(&user, false)) target.attract(user);
      break;
    case 0x15A:  // Sparkling Aria
      if (!target.fainted() && !target.damage_state.substitute && target.status == Status::Burn) target.cure_status();
      break;
    case 0x16C:  // Throat Chop
      if (target.fainted() || target.damage_state.substitute) return;
      if (target.effects[ThroatChop] == 0)
        battle.displayf("The effects of {1} prevent {2} from using certain moves!", m.info.name, target.this_name(true));
      target.effects[ThroatChop] = 3;
      break;
    case 0x017:
      if (target.damage_state.substitute) return;
      switch (battle.random(3)) {
        case 0: if (target.can_burn(&user, false, &m)) target.burn(&user); break;
        case 1: if (target.can_freeze(&user, false, &m)) target.freeze(); break;
        default: if (target.can_paralyze(&user, false, &m)) target.paralyze(&user); break;
      }
      break;
    case 0x0EF:
      if (target.fainted() || target.damage_state.substitute) return;
      if (target.effects[MeanLook] >= 0) return;
      if (target.has_type(T(user).GHOST)) return;
      target.effects[MeanLook] = user.index;
      battle.displayf("{1} can no longer escape!", target.this_name());
      break;
    default:
      break;
  }
}

void effect_after_all_hits(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  if (m.code >= 0x106 && m.code <= 0x108) {
    const int e = m.ext[1];
    if (e == kNoPledge) return;
    int32_t& left = e == kRainbowPledge ? battle.side_effects[user.own_side()][Rainbow]
                                        : battle.side_effects[user.opposing_side()][e == kSwampPledge ? Swamp : SeaOfFire];
    if (left != 0) return;
    left = 4;
    if (e == kSeaOfFire) battle.displayf("A sea of fire enveloped {1}!", user.opposing_team_name(true));
    if (e == kRainbowPledge) battle.displayf("A rainbow appeared in the sky on {1}'s side!", user.team_name(true));
    if (e == kSwampPledge) battle.displayf("A swamp enveloped {1}!", user.opposing_team_name(true));
    battle.common_animation(e == kRainbowPledge ? (user.opposes() ? "RainbowOpp" : "Rainbow")
                            : e == kSwampPledge ? (user.opposes() ? "Swamp" : "SwampOpp")
                                                : (user.opposes() ? "SeaOfFire" : "SeaOfFireOpp"));
    return;
  }
  if (m.code == 0x07D || m.code == 0x07C || m.code == 0x0A4) {  // Wake-Up Slap, Smelling Salts, Secret Power
    if (target.fainted()) return;
    if (target.damage_state.unaffected || target.damage_state.substitute) return;
    if (m.code == 0x0A4) {
      const int chance = additional_effect_chance(m, user, target);
      if (battle.random(100) < chance) secret_power_effect(m, user, target);
      return;
    }
    if (target.status != (m.code == 0x07D ? Status::Sleep : Status::Paralysis)) return;
    target.cure_status();
    return;
  }
  const Family f = family(m.code);
  if (f == Family::Struggle) {
    if (target.damage_state.unaffected) return;
    user.reduce_hp(ruby_round(user.totalhp / 4.0), false);
    battle.displayf("{1} is damaged by recoil!", user.this_name());
    user.item_hp_heal_check();
    return;
  }
  if (f == Family::Recoil) {
    if (target.damage_state.unaffected) return;
    if (!user.takes_indirect_damage()) return;
    if (user.has_active_ability("ROCKHEAD"_h)) return;
    int amt = ruby_round(target.damage_state.total_hp_lost / (m.code == 0x0FA ? 4.0 : m.code == 0x0FC ? 2.0 : 3.0));
    if (amt < 1) amt = 1;
    user.reduce_hp(amt, false);
    battle.displayf("{1} is damaged by recoil!", user.this_name());
    user.item_hp_heal_check();
    return;
  }
  switch (m.code) {
    case 0x150:  // Fell Stinger
      if (target.damage_state.fainted && user.can_raise_stat_stage(kAtk, &user, &m)) user.raise_stat_stage(kAtk, 3, &user);
      break;
    case 0x162:  // Burn Up
      if (user.effects[BurnUp]) break;
      user.effects[BurnUp] = 1;
      battle.displayf("{1} burned itself out!", user.this_name());
      break;
    case 0x0F0:    // Knock Off
    case 0x0F1: {  // Covet, Thief
      if (battle.wild_battle() && user.opposes()) break;
      if (user.fainted() || target.damage_state.unaffected || target.damage_state.substitute) break;
      if (!target.item || target.unlosable_item(target.item)) break;
      if (m.code == 0x0F1 && (user.item || user.unlosable_item(target.item))) break;
      if (target.has_active_ability("STICKYHOLD"_h) && !battle.mold_breaker) break;
      const char* name = target.item_name();
      if (m.code == 0x0F0) {
        target.remove_item(false);
        battle.displayf("{1} dropped its {2}!", target.this_name(), name);
        break;
      }
      user.set_item(target.item);
      // Kept after a wild battle
      if (battle.wild_battle() && target.opposes() && !user.initial_item() && target.item == target.initial_item())
        user.initial_item() = target.item;
      target.remove_item(false);
      battle.displayf("{1} stole {2}'s {3}!", user.this_name(), target.this_name(true), name);
      user.held_item_trigger_check();
      break;
    }
    case 0x0F4: {  // Bug Bite, Pluck
      if (user.fainted() || target.fainted()) break;
      if (target.damage_state.unaffected || target.damage_state.substitute) break;
      if (!battle.item_is_berry(target.item)) break;
      if (target.has_active_ability("STICKYHOLD"_h) && !battle.mold_breaker) break;
      const uint32_t item = target.item;
      target.remove_item();
      battle.displayf("{1} stole and ate its target's {2}!", user.this_name(), battle.item_name(item));
      user.held_item_trigger_check(item);
      break;
    }
    case 0x0D2:
      if (!target.damage_state.unaffected && user.effects[Outrage] == 0) {
        user.effects[Outrage] = 2 + battle.random(2);
        user.current_move = m.id;
      }
      if (user.effects[Outrage] > 0) {
        --user.effects[Outrage];
        if (user.effects[Outrage] == 0 && user.can_confuse_self(false)) {
          char buf[kMsgBytes];
          format(buf, sizeof(buf), "{1} became confused due to fatigue!", user.this_name());
          user.confuse(buf);
        }
      }
      break;
    case 0x0D3:
      if (!target.damage_state.unaffected && user.effects[Rollout] == 0) {
        user.effects[Rollout] = 5;
        user.current_move = m.id;
      }
      if (user.effects[Rollout] > 0) --user.effects[Rollout];
      break;
    case 0x110: {
      if (user.fainted() || target.damage_state.unaffected) break;
      int32_t* own = battle.side_effects[user.own_side()];
      if (user.effects[Trapping] > 0) {
        const char* trap_move = battle.move_name(user.effects[TrappingMove]);
        Battler& tu = battle.battlers[user.effects[TrappingUser]];
        battle.displayf("{1} got free of {2}'s {3}!", user.this_name(), tu.this_name(true), trap_move);
        user.effects[Trapping] = 0;
        user.effects[TrappingMove] = -1;
        user.effects[TrappingUser] = -1;
      }
      if (user.effects[LeechSeed] >= 0) {
        user.effects[LeechSeed] = -1;
        battle.displayf("{1} shed Leech Seed!", user.this_name());
      }
      if (own[StealthRock]) {
        own[StealthRock] = 0;
        battle.displayf("{1} blew away stealth rocks!", user.this_name());
      }
      if (own[Spikes] > 0) {
        own[Spikes] = 0;
        battle.displayf("{1} blew away spikes!", user.this_name());
      }
      if (own[ToxicSpikes] > 0) {
        own[ToxicSpikes] = 0;
        battle.displayf("{1} blew away poison spikes!", user.this_name());
      }
      if (own[StickyWeb]) {
        own[StickyWeb] = 0;
        battle.displayf("{1} blew away sticky webs!", user.this_name());
      }
      break;
    }
    case 0x113:
      if (user.fainted() || user.effects[Stockpile] == 0) break;
      if (target.damage_state.unaffected) break;
      battle.displayf("{1}'s stockpiled effect wore off!", user.this_name());
      if (battle.all_fainted(target.own_side())) break;
      stockpile_wear_off(m, user);
      break;
    case 0x11C:
      if (target.fainted()) break;
      if (target.damage_state.unaffected || target.damage_state.substitute) break;
      if (target.in_two_turn_attack({0x0CE}) || target.effects[SkyDrop] >= 0) break;
      if (!target.airborne() && !target.in_two_turn_attack({0x0C9, 0x0CC})) break;
      target.effects[SmackDown] = 1;
      if (target.in_two_turn_attack({0x0C9, 0x0CC})) {
        target.effects[TwoTurnAttack] = -1;
        if (!target.moved_this_round()) battle.clear_choice(target.index);
      }
      target.effects[MagnetRise] = 0;
      target.effects[Telekinesis] = 0;
      battle.displayf("{1} fell straight down!", target.this_name());
      break;
    default:
      break;
  }
}

void switch_out_targets_effect(Move& m, Battler& user, TargetList& targets, int num_hits, bool switched[]) {
  if (m.code == 0x0EB) drag_out(m, user, targets, num_hits, switched, false);
  if (m.code == 0x0EC) drag_out(m, user, targets, num_hits, switched, true);
}

void end_of_move_usage_effect(Move& m, Battler& user, TargetList& targets, int num_hits, bool switched[]) {
  if (m.code == 0x096 || m.code == 0x0F7) {  // the item is gone even if the move missed
    if (user.item) user.consume_item(true, false);
    return;
  }
  if (m.code != 0x0ED && m.code != 0x0EE && m.code != 0x151) return;  // Baton Pass, U-turn, Parting Shot
  Battle& battle = B(user);
  if (m.code == 0x151) {  // whoever sent it back switches instead
    Battler* b = &user;
    for (int i = 0; i < targets.n; ++i)
      if (!switched[targets.b[i]->index] && (targets.b[i]->effects[MagicCoat] || targets.b[i]->effects[MagicBounce]))
        b = targets.b[i];
    if (b->fainted() || num_hits == 0 || !battle.can_choose_non_active(b->index)) return;
    battle.displayf("{1} went back to {2}!", b->this_name(), battle.owner_name(b->index));
    battle.pursuit(b->index);
    if (b->fainted()) return;
    const int p = battle.replacement_index(b->index, false);
    if (p < 0) return;
    battle.recall_and_replace(b->index, p);
    battle.clear_choice(b->index);
    if (b->index == user.index) battle.mold_breaker = false;
    switched[b->index] = true;
    b->effects_on_switch_in(true);
    return;
  }
  if (user.fainted() || num_hits == 0) return;
  if (m.code == 0x0EE) {
    bool all_switched = true;
    for (int i = 0; i < targets.n; ++i) all_switched &= switched[targets.b[i]->index];
    if (all_switched) return;
  }
  if (!battle.can_choose_non_active(user.index)) return;
  if (m.code == 0x0EE) battle.displayf("{1} went back to {2}!", user.this_name(), battle.owner_name(user.index));
  battle.pursuit(user.index);
  if (user.fainted()) return;
  const int p = battle.replacement_index(user.index, false);
  if (p < 0) return;
  battle.recall_and_replace(user.index, p, false, m.code == 0x0ED);
  battle.clear_choice(user.index);
  battle.mold_breaker = false;
  switched[user.index] = true;
  user.effects_on_switch_in(true);
}

bool immunity_by_ability(Move& m, Battler& user, Battler& target) {
  if (B(user).mold_breaker) return false;
  if (!target.ability_active()) return false;
  return ability_move_immunity_target(user, target, m, m.calc_type);
}

bool move_failed_last_in_round(Move&, Battler& user) {
  Battle& battle = B(user);
  bool unmoved = false;
  for (Battler& b : battle.battlers) {
    if (b.fainted() || b.index == user.index) continue;
    const Choice::Kind k = battle.choices[b.index].kind;
    if (k != Choice::UseMove && k != Choice::Shift) continue;
    if (b.moved_this_round()) continue;
    unmoved = true;
    break;
  }
  if (!unmoved) {
    battle.display("But it failed!");
    return true;
  }
  return false;
}

bool move_failed_target_already_moved(Move&, Battler& target) {
  Battle& battle = B(target);
  const Choice::Kind k = battle.choices[target.index].kind;
  if ((k != Choice::UseMove && k != Choice::Shift) || target.moved_this_round()) {
    battle.display("But it failed!");
    return true;
  }
  return false;
}

bool move_failed_aroma_veil(Move&, Battler& user, Battler& target, bool show) {
  Battle& battle = B(user);
  if (battle.mold_breaker) return false;
  if (target.has_active_ability("AROMAVEIL"_h)) {
    if (show) {
      battle.show_ability_splash(target);
      battle.displayf("{1} is unaffected!", target.this_name());
      battle.hide_ability_splash(target);
    }
    return true;
  }
  return false;
}

bool move_failed(Move& m, Battler& user, TargetList& targets) {
  Battle& battle = B(user);
  const Family f = family(m.code);
  int32_t* own = battle.side_effects[user.own_side()];
  int32_t* opp = battle.side_effects[user.opposing_side()];
  auto fail = [&]() {
    battle.display("But it failed!");
    return true;
  };
  switch (m.code) {
    case 0x040:  // Flatter
      for (int i = 0; i < targets.n; ++i)
        if (targets.b[i]->can_raise_stat_stage(kSpAtk, &user, &m) || targets.b[i]->can_confuse(&user, false, &m)) return false;
      return fail();
    case 0x05D: return user.effects[Transform] || !user.has_move(m.id) ? fail() : false;  // Sketch
    case 0x065: return user.unstoppable_ability() ? fail() : false;  // Role Play
    case 0x066:  // Entrainment
      return !user.ability || user.ungainable_ability() || user.ability == "POWEROFALCHEMY"_h ||
                     user.ability == "RECEIVER"_h || user.ability == "TRACE"_h
                 ? fail()
                 : false;
    case 0x067:  // Skill Swap
      return !user.ability || user.unstoppable_ability() || user.ungainable_ability() || user.ability == "WONDERGUARD"_h
                 ? fail()
                 : false;
    case 0x0B8: return user.effects[Imprison] ? fail() : false;
    case 0x0C1:  // Beat Up
      m.ext_n = 0;
      m.ext[31] = 0;
      for (int i = 0; i < battle.party_size(user.index); ++i) {
        if (!battle.is_owner(user.index, i)) continue;
        const Pokemon& p = battle.party_of(user.index)[i];
        if (battle.able(p) && p.status == Status::None) m.ext[m.ext_n++] = i;
      }
      return m.ext_n == 0 ? fail() : false;
    case 0x0E3: case 0x0E4: return !battle.can_choose_non_active(user.index) ? fail() : false;
    case 0x115:  // Focus Punch
      if (!user.effects[FocusPunch] || user.last_hp_lost <= 0) return false;
      battle.displayf("{1} lost its focus and couldn't move!", user.this_name());
      return true;
    case 0x118: return battle.field_effects[Gravity] > 0 ? fail() : false;
    case 0x0B5: {  // Assist: the moves of the rest of the party, eggs included
      m.ext_n = 0;
      for (int i = 0; i < battle.party_size(user.index); ++i) {
        if (i == user.pokemon_index) continue;
        const Pokemon& p = battle.party_of(user.index)[i];
        for (uint16_t id : p.moves) {
          if (id == kNone16) continue;
          if (in_list(code_of_move(battle, id),
                      {0x002, 0x014, 0x158, 0x05C, 0x05D, 0x069, 0x071, 0x072, 0x073, 0x09C, 0x0AD, 0x0AA, 0x0AB, 0x0AC,
                       0x0E8, 0x149, 0x14A, 0x14B, 0x14C, 0x168, 0x0AE, 0x0AF, 0x0B0, 0x0B4, 0x0B5, 0x0B6, 0x0B1, 0x0B2,
                       0x117, 0x16A, 0x0E6, 0x0E7, 0x0EC, 0x0F1, 0x0F2, 0x0F3, 0x115, 0x171, 0x172, 0x133, 0x134}))
            continue;
          m.ext[m.ext_n++] = id;
        }
      }
      return m.ext_n == 0 ? fail() : false;
    }
    case 0x133: return user.ally_count() == 0 ? fail() : false;  // Hold Hands
    case 0x13B:  // Hyperspace Fury: only for Hoopa, which this game doesn't have
      battle.displayf("But {1} can't use the move!", user.this_name(true));
      return true;
    case 0x149: return user.turn_count > 1 ? fail() : move_failed_last_in_round(m, user);
    case 0x14E:  // Geomancy
      if (user.effects[TwoTurnAttack] >= 0) return false;
      for (BStat s : {kSpAtk, kSpDef, kSpeed})
        if (user.can_raise_stat_stage(s, &user, &m)) return false;
      battle.displayf("{1}'s stats won't go any higher!", user.this_name());
      return true;
    case 0x171:  // Shell Trap
      if (!user.effects[ShellTrap]) return fail();
      if (user.took_physical_hit) return false;
      battle.displayf("{1}'s shell trap didn't work!", user.this_name());
      return true;
    case 0x173: return battle.terrain == Terrain::Psychic ? fail() : false;
    case 0x174: return user.turn_count > 1 ? fail() : false;
    case 0x137: case 0x15C:  // Magnetic Flux, Gear Up
      for (Battler& b : battle.battlers)
        if (!b.fainted() && !b.opposes(user.index) && group_member(m, b) && group_can_change(m, user, b)) return false;
      return fail();
    case 0x13E: case 0x13F:  // Rototiller, Flower Shield
      for (Battler& b : battle.battlers)
        if (!b.fainted() && group_member(m, b) && group_can_change(m, user, b)) return false;
      return fail();
    case 0x140:  // Venom Drench
      for (int i = 0; i < targets.n; ++i) {
        Battler& b = *targets.b[i];
        if (!b.fainted() && group_member(m, b) && group_can_change(m, user, b)) return false;
      }
      return fail();
    case 0x146:
      if (damaging(m)) return false;
      return battle.field_effects[IonDeluge] ? fail() : move_failed_last_in_round(m, user);
    case 0x14A: return own[CraftyShield] ? fail() : move_failed_last_in_round(m, user);
    case 0x152: return battle.field_effects[FairyLock] > 0 ? fail() : false;
    case 0x153: return opp[StickyWeb] ? fail() : false;
    case 0x154: return battle.terrain == Terrain::Electric ? fail() : false;
    case 0x155: return battle.terrain == Terrain::Grassy ? fail() : false;
    case 0x156: return battle.terrain == Terrain::Misty ? fail() : false;
    case 0x158: return !user.belched() ? fail() : false;
    case 0x162: return !user.has_type(battle.T.FIRE) ? fail() : false;
    case 0x035: {  // Shell Smash
      for (BStat s : {kAtk, kSpAtk, kSpeed})
        if (user.can_raise_stat_stage(s, &user, &m)) return false;
      for (BStat s : {kDef, kSpDef})
        if (user.can_lower_stat_stage(s, &user, &m)) return false;
      battle.displayf("{1}'s stats can't be changed further!", user.this_name());
      return true;
    }
    case 0x071: case 0x072: case 0x073:
      if (targets.n > 0) return false;
      battle.display("But there was no target...");
      return true;
    case 0x019: {  // Aromatherapy, Heal Bell
      bool failed = true;
      for (const Battler& b : battle.battlers)
        if (!b.fainted() && !b.opposes(user.index) && b.status != Status::None) failed = false;
      if (failed) {
        for (int i = 0; i < battle.party_size(user.index); ++i) {
          const Pokemon& p = battle.party_of(user.index)[i];
          if (battle.able(p) && p.status != Status::None) failed = false;
        }
      }
      return failed ? fail() : false;
    }
    case 0x05C:  // Mimic
      if (user.effects[Transform] || !user.has_move(m.id)) return fail();
      return false;
    case 0x05F:  // Conversion 2
      if (!user.can_change_type()) return fail();
      return false;
    case 0x069:  // Transform
      if (user.effects[Transform]) return fail();
      return false;
    case 0x01B:  // Psycho Shift
      if (user.status == Status::None) return fail();
      return false;
    case 0x120: {  // Ally Switch: with the one ally near that has the same trainer
      int n = 0;
      for (const Battler& b : battle.battlers) {
        if (b.fainted() || b.opposes(user.index) || !b.near(user)) continue;
        if (battle.owner_index(b.index) != battle.owner_index(user.index)) continue;
        ++n;
        m.ext[0] = b.index;
      }
      return n != 1 ? fail() : false;
    }
    case 0x119:  // Magnet Rise
      if (user.effects[Ingrain] || user.effects[SmackDown] || user.effects[MagnetRise] > 0) return fail();
      return false;
    case 0x096:  // Natural Gift (Unnerve doesn't stop it)
      return !battle.item_is_berry(user.item) || !user.item_active() ? fail() : false;
    case 0x0F7: return m.ext[0] ? fail() : false;  // Fling
    case 0x0F2:  // Trick
      return battle.wild_battle() && user.opposes() ? fail() : false;
    case 0x0F3:  // Bestow
      return !user.item || user.unlosable_item(user.item) ? fail() : false;
    case 0x0F6:  // Recycle
      return !user.recycle_item() ? fail() : false;
    case 0x051: {  // Haze
      for (const Battler& b : battle.battlers)
        if (!b.fainted() && b.has_altered_stat_stages()) return false;
      return fail();
    }
    case 0x0B6: {  // Metronome: upstream draws from GameData::Move::DATA.keys; here, the moves in data.pak
      m.ext[0] = -1;
      const int n = battle.data->move_total();
      for (int i = 0; i < 1000 && n > 0; ++i) {
        const int id = battle.random(n);
        MoveInfo mi;
        if (!battle.data->move(static_cast<uint16_t>(id), &mi)) continue;
        if (metronome_blacklisted(mi)) continue;
        m.ext[0] = id;
        break;
      }
      if (m.ext[0] < 0) return fail();
      return false;
    }
    default: break;
  }
  switch (f) {
    case Family::Unimplemented:
      if (status_move(m)) return fail();
      return false;
    case Family::StatUp: {
      if (damaging(m)) return false;
      int s[10];
      stat_list(m, s);
      return !user.can_raise_stat_stage(static_cast<BStat>(s[0]), &user, &m, true);
    }
    case Family::MultiStatUp: {
      if (damaging(m)) return false;
      int s[10];
      const int n = stat_list(m, s);
      for (int i = 0; i < n; i += 2)
        if (user.can_raise_stat_stage(static_cast<BStat>(s[i]), &user, &m)) return false;
      battle.displayf("{1}'s stats won't go any higher!", user.this_name());
      return true;
    }
    case Family::Healing:
      if (m.code == 0x0D9) {
        if (user.status == Status::Sleep) return fail();
        if (!user.can_sleep(&user, true, &m, true)) return true;
      }
      if (user.hp == user.totalhp) {
        battle.displayf("{1}'s HP is full!", user.this_name());
        return true;
      }
      return false;
    case Family::Protect: {
      if (protect_effect(m.code, user)) {
        user.effects[ProtectRate] = 1;
        return fail();
      }
      if (user.effects[ProtectRate] > 1 && battle.random(user.effects[ProtectRate]) != 0) {
        user.effects[ProtectRate] = 1;
        return fail();
      }
      if (move_failed_last_in_round(m, user)) {
        user.effects[ProtectRate] = 1;
        return true;
      }
      return false;
    }
    case Family::Weather:
      switch (battle.weather) {
        case Weather::HarshSun: battle.display("The extremely harsh sunlight was not lessened at all!"); return true;
        case Weather::HeavyRain: battle.display("There is no relief from this heavy rain!"); return true;
        case Weather::StrongWinds: battle.display("The mysterious air current blows on regardless!"); return true;
        default: return battle.weather == weather_of(m.code) ? fail() : false;
      }
    default:
      break;
  }
  switch (m.code) {
    case 0x011:
      if (user.status != Status::Sleep) return fail();
      return false;
    case 0x012:
      if (user.turn_count > 1) return fail();
      return false;
    case 0x018:
      if (user.status != Status::Burn && user.status != Status::Poison && user.status != Status::Paralysis)
        return fail();
      return false;
    case 0x01A:
      if (own[Safeguard] > 0) return fail();
      return false;
    case 0x023:
      if (user.effects[FocusEnergy] >= 2) return fail();
      return false;
    case 0x041: {
      for (int i = 0; i < targets.n; ++i) {
        Battler& b = *targets.b[i];
        if (!b.can_raise_stat_stage(kAtk, &user, &m) && !b.can_confuse(&user, false, &m)) continue;
        return false;
      }
      return fail();
    }
    case 0x056:
      if (own[Mist] > 0) return fail();
      return false;
    case 0x05E: {
      if (!user.can_change_type()) return fail();
      int ut[3];
      const int un = user.types(ut, true);
      m.ext_n = 0;
      for (int i = 0; i < user.move_count; ++i) {
        const int t = user.moves[i].type();
        if (t < 0 || battle.type_pseudo(t)) continue;
        bool has = false;
        for (int k = 0; k < un; ++k) has |= ut[k] == t;
        for (int k = 0; k < m.ext_n; ++k) has |= m.ext[k] == t;
        if (!has) m.ext[m.ext_n++] = t;
      }
      if (m.ext_n == 0) return fail();
      return false;
    }
    case 0x060: {
      if (!user.can_change_type()) return fail();
      int t = battle.T.NORMAL;
      switch (battle.terrain) {
        case Terrain::Electric: t = battle.T.ELECTRIC; break;
        case Terrain::Grassy: t = battle.T.GRASS; break;
        case Terrain::Misty: t = battle.T.FAIRY; break;
        case Terrain::Psychic: t = battle.T.PSYCHIC; break;
        default: t = battle.camouflage_type(); break;
      }
      if (t < 0) t = battle.T.NORMAL;
      m.ext[0] = t;
      if (!user.has_other_type(t)) return fail();
      return false;
    }
    case 0x062:
      if (!user.can_change_type()) return fail();
      return false;
    case 0x09D:
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.effects[MudSport]) return fail();
      return false;
    case 0x09E:
      for (Battler& b : battle.battlers)
        if (!b.fainted() && b.effects[WaterSport]) return fail();
      return false;
    case 0x0A1:
      if (own[LuckyChant] > 0) return fail();
      return false;
    case 0x0A2:
      if (own[Reflect] > 0) return fail();
      return false;
    case 0x0A3:
      if (own[LightScreen] > 0) return fail();
      return false;
    case 0x167:
      if (battle.pb_weather() != Weather::Hail || own[AuroraVeil] > 0) return fail();
      return false;
    case 0x0B4: {
      int slots[mon::kMaxMoves];
      if (sleep_talk_moves(user, slots) == 0 || user.status != Status::Sleep) return fail();
      return false;
    }
    case 0x0AF: {
      if (m.ext[0] < 0) return fail();
      const uint16_t c = code_of_move(battle, m.ext[0]);
      if (in_list(c, {0x002, 0x014, 0x158, 0x05C, 0x05D, 0x069, 0x071, 0x072, 0x073, 0x09C, 0x0AD, 0x0AA, 0x0AB,
                      0x0AC, 0x0E8, 0x149, 0x14A, 0x14B, 0x14C, 0x168, 0x0AE, 0x0AF, 0x0B0, 0x0B3, 0x0B4, 0x0B5,
                      0x0B6, 0x0B1, 0x0B2, 0x117, 0x16A, 0x0E6, 0x0E7, 0x0F1, 0x0F2, 0x0F3, 0x115, 0x171, 0x172,
                      0x133, 0x134}))
        return fail();
      return false;
    }
    case 0x0D4:
      if (user.effects[Bide] != 1) return false;
      if (user.effects[BideDamage] == 0) {
        battle.display("But it failed!");
        user.effects[Bide] = 0;
        return true;
      }
      if (targets.n == 0) {
        battle.display("But there was no target...");
        user.effects[Bide] = 0;
        return true;
      }
      return false;
    case 0x05B:
      if (battle.side_effects[user.own_side()][Tailwind] > 0) return fail();
      return false;
    case 0x0D7:
      if (battle.pos_effects[user.index][Wish] > 0) return fail();
      return false;
    case 0x0E5:
      for (int i = 0; i < targets.n; ++i)
        if (targets.b[i]->effects[PerishSong] == 0) return false;
      return fail();
    case 0x0DA:
      if (user.effects[AquaRing]) return fail();
      return false;
    case 0x0DB:
      if (user.effects[Ingrain]) return fail();
      return false;
    case 0x0E0: case 0x170:
      if (!battle.mold_breaker) {
        if (Battler* bearer = battle.check_global_ability("DAMP"_h)) {
          battle.show_ability_splash(*bearer);
          battle.displayf("{1} cannot use {2}!", user.this_name(), m.info.name);
          battle.hide_ability_splash(*bearer);
          return true;
        }
      }
      return false;
    case 0x0EA:
      if (!battle.can_run(user.index)) return fail();
      return false;
    case 0x0ED:
      if (!battle.can_choose_non_active(user.index)) return fail();
      return false;
    case 0x103:
      if (opp[Spikes] >= 3) return fail();
      return false;
    case 0x104:
      if (opp[ToxicSpikes] >= 2) return fail();
      return false;
    case 0x105:
      if (opp[StealthRock]) return fail();
      return false;
    case 0x03A:
      if (user.hp <= (user.totalhp / 2 < 1 ? 1 : user.totalhp / 2)) return fail();
      return !user.can_raise_stat_stage(kAtk, &user, &m, true);
    case 0x10C:
      if (user.effects[Substitute] > 0) {
        battle.displayf("{1} already has a substitute!", user.this_name());
        return true;
      }
      m.ext[0] = user.totalhp / 4 < 1 ? 1 : user.totalhp / 4;
      if (user.hp <= m.ext[0]) {
        battle.display("But it does not have enough HP left to make a substitute!");
        return true;
      }
      return false;
    case 0x10D:
      if (user.has_type(battle.T.GHOST)) return false;
      if (!user.can_lower_stat_stage(kSpeed, &user, &m) && !user.can_raise_stat_stage(kAtk, &user, &m) &&
          !user.can_raise_stat_stage(kDef, &user, &m))
        return fail();
      return false;
    case 0x112:
      if (user.effects[Stockpile] >= 3) {
        battle.displayf("{1} can't stockpile any more!", user.this_name());
        return true;
      }
      return false;
    case 0x113:
      if (user.effects[Stockpile] == 0) {
        battle.display("But it failed to spit up a thing!");
        return true;
      }
      return false;
    case 0x114:
      if (user.effects[Stockpile] == 0) {
        battle.display("But it failed to swallow a thing!");
        return true;
      }
      if (!user.can_heal() && user.effects[StockpileDef] == 0 && user.effects[StockpileSpDef] == 0) return fail();
      return false;
    default:
      return false;
  }
}

bool fails_against_target(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  const Family f = family(m.code);
  auto fail = [&]() {
    battle.display("But it failed!");
    return true;
  };
  switch (m.code) {
    case 0x019: return target.status == Status::None;
    case 0x049: {  // Defog works if there is anything to clear
      const int32_t* side = battle.side_effects[target.own_side()];
      for (SideEffect e : {AuroraVeil, LightScreen, Reflect, Mist, Safeguard, StealthRock, Spikes, ToxicSpikes, StickyWeb})
        if (side[e] > 0) return false;
      break;
    }
    case 0x138: return !target.can_raise_stat_stage(kSpDef, &user, &m, true);
    case 0x141:
      for (int st : target.stages)
        if (st != 0) return false;
      return fail();
    case 0x145: return target.effects[Electrify] ? fail() : move_failed_target_already_moved(m, target);
    case 0x148: return target.effects[Powder] ? fail() : false;
    case 0x160:
      if (!battle.mold_breaker && target.has_active_ability("CONTRARY"_h) && target.stages[kAtk] >= 6) return fail();
      return target.stages[kAtk] <= -6 ? fail() : false;
    case 0x16B: {  // Instruct
      const int last = target.last_regular_move_used;
      if (last < 0 || !target.has_move(last) || target.using_multi_turn_attack()) return fail();
      const Move* next = battle.choices[target.index].move;
      if (next && in_list(next->code, {0x115, 0x171, 0x172})) return fail();
      if (in_list(code_of_move(battle, last),
                  {0x0D4, 0x14B, 0x16B, 0x002, 0x05C, 0x05D, 0x069, 0x0AE, 0x0AF, 0x0B0, 0x0B3, 0x0B4, 0x0B5, 0x0B6,
                   0x0C2, 0x0C3, 0x0C4, 0x0C5, 0x0C6, 0x0C7, 0x0C8, 0x0C9, 0x0CA, 0x0CB, 0x0CC, 0x0CD, 0x0CE, 0x12E,
                   0x14D, 0x14E, 0x115, 0x171, 0x172}))
        return fail();
      for (int i = target.move_count - 1; i >= 0; --i)
        if (target.moves[i].id == last) return target.moves[i].pp == 0 && target.moves[i].total_pp > 0 ? fail() : false;
      return fail();
    }
    case 0x037:  // Acupressure
      m.ext_n = 0;
      for (int s = 0; s < kBStatCount; ++s)
        if (target.can_raise_stat_stage(static_cast<BStat>(s), &user, &m)) m.ext[m.ext_n++] = s;
      if (m.ext_n > 0) return false;
      battle.displayf("{1}'s stats won't go any higher!", target.this_name());
      return true;
    case 0x05D: {  // Sketch
      const int last = target.last_regular_move_used;
      return last < 0 || user.has_move(last) || in_list(code_of_move(battle, last), {0x014, 0x05D, 0x002}) ? fail() : false;
    }
    case 0x061: return !target.can_change_type() || !target.has_other_type(battle.T.WATER) ? fail() : false;
    case 0x142: return target.has_type(battle.T.GHOST) || !target.can_change_type() ? fail() : false;
    case 0x143: return target.has_type(battle.T.GRASS) || !target.can_change_type() ? fail() : false;
    case 0x063: return target.unstoppable_ability() ? fail() : false;  // upstream's Truant and Simple check never matches
    case 0x065:
      return !target.ability || user.ability == target.ability || target.ungainable_ability() ||
                     target.ability == "POWEROFALCHEMY"_h || target.ability == "RECEIVER"_h ||
                     target.ability == "TRACE"_h || target.ability == "WONDERGUARD"_h
                 ? fail()
                 : false;
    case 0x066: return target.unstoppable_ability() || target.ability == "TRUANT"_h ? fail() : false;
    case 0x067:
      return !target.ability || user.ability == target.ability || target.unstoppable_ability() ||
                     target.ungainable_ability() || target.ability == "WONDERGUARD"_h
                 ? fail()
                 : false;
    case 0x068: return target.unstoppable_ability() ? fail() : false;
    case 0x094: return m.ext[0] == 0 && !target.can_heal() ? fail() : false;
    case 0x0B0: {  // Me First
      if (move_failed_target_already_moved(m, target)) return true;
      const Move* o = battle.choices[target.index].move;
      return !o || status_move(*o) ||
                     in_list(o->code, {0x0F1, 0x002, 0x014, 0x158, 0x071, 0x072, 0x073, 0x115, 0x171, 0x172})
                 ? fail()
                 : false;
    }
    case 0x0BB: return target.effects[HealBlock] > 0 ? fail() : move_failed_aroma_veil(m, user, target);
    case 0x0DF: case 0x16E:
      if (target.hp == target.totalhp) {
        battle.displayf("{1}'s HP is full!", target.this_name());
        return true;
      }
      if (target.can_heal()) return false;
      battle.displayf("{1} is unaffected!", target.this_name());
      return true;
    case 0x11D:
      if (move_failed_target_already_moved(m, target)) return true;
      return target.effects[MoveNext] || !battle.choices[target.index].move ? fail() : false;
    case 0x123: {  // Synchronoise
      int ts[3];
      const int n = user.types(ts, true);
      for (int i = 0; i < n; ++i)
        if (target.has_type(ts[i])) return false;
      battle.displayf("{1} is unaffected!", target.this_name());
      return true;
    }
    case 0x125: {  // Last Resort
      bool known = false, others = false, unused = false;
      for (int i = 0; i < user.move_count; ++i) {
        const int id = user.moves[i].id;
        if (id == m.id) {
          known = true;
          continue;
        }
        others = true;
        bool used = false;
        for (int k = 0; k < user.moves_used_count; ++k) used |= user.moves_used[k] == id;
        unused |= !used;
      }
      return !known || !others || unused ? fail() : false;
    }
    case 0x137: case 0x13E: case 0x13F: case 0x15C:
      if (!group_member(m, target)) return true;
      if (group_can_change(m, user, target)) return false;
      if (m.code == 0x13F) return !target.can_raise_stat_stage(kDef, &user, &m, true);
      battle.displayf("{1}'s stats can't be raised further!", target.this_name());
      return true;
    case 0x159: return !target.can_poison(&user, false, &m) && !target.can_lower_stat_stage(kSpeed, &user, &m) ? fail() : false;
    case 0x15B: return target.status == Status::None ? fail() : false;
    case 0x0CE:  // Sky Drop
      if (!target.opposes(user.index)) return fail();
      if (target.effects[Substitute] > 0 && !ignores_substitute(m, &user)) return fail();
      if (target.semi_invulnerable() || (target.effects[SkyDrop] >= 0 && m.charging_turn)) return fail();
      if (target.effects[SkyDrop] != user.index && m.damaging_turn) return fail();
      return false;
    case 0x09C:  // Helping Hand
      if (target.fainted() || target.effects[HelpingHand]) return fail();
      return move_failed_target_already_moved(m, target);
    case 0x05C: {  // Mimic
      const int last = target.last_regular_move_used;
      if (last < 0 || user.has_move(last)) return fail();
      switch (code_of_move(battle, last)) {
        case 0x014: case 0x0B6: case 0x002: case 0x05C: case 0x05D: case 0x069: return fail();
        default: return false;
      }
    }
    case 0x05F: {  // Conversion 2
      const int lt = target.last_move_used_type;
      if (target.last_move_used < 0 || lt < 0 || battle.type_pseudo(lt)) return fail();
      m.ext_n = 0;
      for (int t = 0; t < battle.data->type_total() && m.ext_n < 32; ++t) {
        if (battle.type_pseudo(t) || user.has_type(t)) continue;
        if (battle.data->effectiveness(static_cast<uint8_t>(lt), static_cast<uint8_t>(t)) >= 2) continue;
        m.ext[m.ext_n++] = t;
      }
      if (m.ext_n == 0) return fail();
      return false;
    }
    case 0x069:  // Transform
      if (target.effects[Transform] || target.effects[Illusion] >= 0) return fail();
      return false;
    case 0x064:  // Worry Seed
      if (target.unstoppable_ability() || target.ability == "TRUANT"_h || target.ability == "INSOMNIA"_h) return fail();
      return false;
    case 0x070:  // OHKO moves
      if (target.level > user.level) {
        battle.displayf("{1} is unaffected!", target.this_name());
        return true;
      }
      if (target.has_active_ability("STURDY"_h) && !battle.mold_breaker) {
        battle.show_ability_splash(target);
        battle.displayf("But it failed to affect {1}!", target.this_name(true));
        battle.hide_ability_splash(target);
        return true;
      }
      return false;
    case 0x06E:  // Endeavor
      if (user.hp >= target.hp) return fail();
      return false;
    case 0x0DE:  // Dream Eater
      if (target.status != Status::Sleep) {
        battle.displayf("{1} wasn't affected!", target.this_name());
        return true;
      }
      return false;
    case 0x01B:  // Psycho Shift
      if (!target.can_inflict_status(user.status, &user, false, &m)) return fail();
      return false;
    default: break;
  }
  switch (f) {
    case Family::Sleep: case Family::Poison: case Family::Paralysis: case Family::Burn: case Family::Freeze:
    case Family::Confuse:
      if (damaging(m)) return false;
      if (m.code == 0x007 && m.info.hash == "THUNDERWAVE"_h && target.damage_state.type_mod == 0) {
        battle.displayf("It doesn't affect {1}...", target.this_name(true));
        return true;
      }
      return !can_inflict_family(f, m, user, target, true);
    case Family::TargetStatDown: {
      if (damaging(m)) return false;
      int s[10];
      stat_list(m, s);
      if (!target.can_lower_stat_stage(static_cast<BStat>(s[0]), &user, &m, true)) return true;
      if (m.code != 0x04E) return false;
      if (user.gender == 2 || target.gender == 2 || user.gender == target.gender) {  // Captivate
        battle.displayf("{1} is unaffected!", target.this_name());
        return true;
      }
      if (target.has_active_ability("OBLIVIOUS"_h) && !battle.mold_breaker) {
        battle.show_ability_splash(target);
        battle.displayf("{1} is unaffected!", target.this_name());
        battle.hide_ability_splash(target);
        return true;
      }
      return false;
    }
    case Family::TargetMultiStatDown: {
      if (damaging(m) || m.code == 0x0E2) return false;  // Memento's user faints either way
      int s[10];
      const int n = stat_list(m, s);
      for (int i = 0; i < n; i += 2)
        if (target.can_lower_stat_stage(static_cast<BStat>(s[i]), &user, &m)) return false;
      bool can_lower = false;
      if (target.has_active_ability("CONTRARY"_h) && !battle.mold_breaker) {
        for (int i = 0; i < n; i += 2) can_lower |= target.stages[s[i]] < 6;
        if (!can_lower) battle.displayf("{1}'s stats won't go any higher!", user.this_name());
      } else {
        for (int i = 0; i < n; i += 2) can_lower |= target.stages[s[i]] > -6;
        if (!can_lower) battle.displayf("{1}'s stats won't go any lower!", user.this_name());
      }
      if (can_lower) target.can_lower_stat_stage(static_cast<BStat>(s[0]), &user, &m, true);
      return true;
    }
    default:
      break;
  }
  switch (m.code) {
    case 0x004:
      if (target.effects[Yawn] > 0) return fail();
      return !target.can_sleep(&user, true, &m);
    case 0x016:
      if (damaging(m)) return false;
      if (!target.can_attract(&user)) return true;
      return move_failed_aroma_veil(m, user, target);
    case 0x062: {
      int a[3], b[3];
      if (target.types(b, true) == 0) return fail();
      const int na = user.types(a), nb = target.types(b);
      bool same = na == nb;
      for (int i = 0; same && i < na; ++i) same = a[i] == b[i];
      if (same && user.effects[Type3] == target.effects[Type3]) return fail();
      return false;
    }
    case 0x0F2:
      if (!user.item && !target.item) return fail();
      for (const Battler* b : {&user, &target})
        if (b->unlosable_item(user.item) || b->unlosable_item(target.item)) return fail();
      if (target.has_active_ability("STICKYHOLD"_h) && !battle.mold_breaker) {
        battle.show_ability_splash(target);
        battle.displayf("But it failed to affect {1}!", target.this_name(true));
        battle.hide_ability_splash(target);
        return true;
      }
      return false;
    case 0x0F3: return target.item || target.unlosable_item(user.item) ? fail() : false;
    case 0x0F8: return target.effects[Embargo] > 0 ? fail() : false;
    case 0x0AE: {
      if (target.last_regular_move_used < 0) {
        battle.display("The mirror move failed!");
        return true;
      }
      MoveInfo mi;
      battle.data->move(static_cast<uint16_t>(target.last_regular_move_used), &mi);
      if (!((mi.flags >> ('e' - 'a')) & 1)) {
        battle.display("The mirror move failed!");
        return true;
      }
      return false;
    }
    case 0x0B9: {
      if (target.effects[Disable] > 0 || target.last_regular_move_used < 0) return fail();
      if (move_failed_aroma_veil(m, user, target)) return true;
      for (int i = 0; i < target.move_count; ++i) {
        const Move& tm = target.moves[i];
        if (tm.id != target.last_regular_move_used) continue;
        if (tm.pp == 0 && tm.total_pp > 0) continue;
        return false;
      }
      return fail();
    }
    case 0x0B7:
      if (target.effects[Torment]) return fail();
      return move_failed_aroma_veil(m, user, target);
    case 0x11A: {  // Telekinesis: not on Diglett and friends (unfused)
      if (target.effects[Ingrain] || target.effects[SmackDown] || target.effects[Telekinesis] > 0) return fail();
      if (!target.pokemon || target.pokemon->head) return false;
      mon::BaseSpecies s;
      if (!battle.data->species(target.pokemon->body, &s)) return false;
      if (s.hash == "DIGLETT"_h || s.hash == "DUGTRIO"_h || s.hash == "SANDYGAST"_h || s.hash == "PALOSSAND"_h) return fail();
      return false;
    }
    case 0x0BA:
      if (target.effects[Taunt] > 0) return fail();
      return move_failed_aroma_veil(m, user, target);  // Oblivious blocks Taunt from gen 6
    case 0x0BC: {
      if (target.effects[Encore] > 0) return fail();
      if (target.last_regular_move_used < 0) return fail();
      const uint16_t c = code_of_move(battle, target.last_regular_move_used);
      if (in_list(c, {0x0BC, 0x002, 0x05C, 0x05D, 0x069, 0x0AE})) return fail();
      if (target.effects[ShellTrap]) return fail();
      if (move_failed_aroma_veil(m, user, target)) return true;
      for (int i = 0; i < target.move_count; ++i) {
        const Move& tm = target.moves[i];
        if (tm.id != target.last_regular_move_used) continue;
        if (tm.pp == 0 && tm.total_pp > 0) continue;
        return false;
      }
      return fail();
    }
    case 0x0DC:
      if (target.effects[LeechSeed] >= 0) {
        battle.displayf("{1} evaded the attack!", target.this_name());
        return true;
      }
      if (target.has_type(battle.T.GRASS)) {
        battle.displayf("It doesn't affect {1}...", target.this_name(true));
        return true;
      }
      return false;
    case 0x0EB:
      if (target.has_active_ability("SUCTIONCUPS"_h) && !battle.mold_breaker) {
        battle.show_ability_splash(target);
        battle.displayf("{1} anchors itself!", target.this_name());
        battle.hide_ability_splash(target);
        return true;
      }
      if (target.effects[Ingrain]) {
        battle.displayf("{1} anchored itself with its roots!", target.this_name());
        return true;
      }
      if (!battle.can_run_flag) return fail();
      if (battle.trainer_battle()) {
        for (int i = 0; i < battle.party_size(target.index); ++i)
          if (battle.is_owner(target.index, i))
          if (battle.can_switch_lax(target.index, i)) return false;
        return fail();
      }
      return false;
    case 0x0EF:
      if (damaging(m)) return false;
      if (target.effects[MeanLook] >= 0) return fail();
      if (target.has_type(battle.T.GHOST)) {
        battle.displayf("It doesn't affect {1}...", target.this_name(true));
        return true;
      }
      return false;
    case 0x10D:
      if (user.has_type(battle.T.GHOST) && target.effects[Curse]) return fail();
      return false;
    case 0x10E: {
      if (target.last_regular_move_used >= 0) {
        for (int i = 0; i < target.move_count; ++i) {
          const Move& tm = target.moves[i];
          if (tm.id != target.last_regular_move_used || tm.pp == 0 || tm.total_pp <= 0) continue;
          return false;
        }
      }
      return fail();
    }
    case 0x111:
      if (!battle.future_sight && battle.pos_effects[target.index][FutureSightCounter] > 0) return fail();
      return false;
    case 0x0E5: return target.effects[PerishSong] > 0;  // heard it before
    case 0x10F:
      if (target.status != Status::Sleep || target.effects[Nightmare]) return fail();
      return false;
    case 0x11E: {  // Quash
      if (move_failed_target_already_moved(m, target)) return true;
      if (!battle.choices[target.index].move) return fail();
      int highest = 0;
      for (const Battler& b : battle.battlers) highest = std::max<int>(highest, b.effects[Quash]);
      if (highest > 0 && target.effects[Quash] == highest) return fail();
      Battler* prio[kMaxBattlers];
      const int n = battle.priority(prio);
      return highest == 0 && n > 0 && prio[n - 1]->index == target.index ? fail() : false;  // it moves last anyway
    }
    case 0x16F:  // Pollen Puff
      if (!m.ext[0]) return false;
      if (target.effects[Substitute] > 0 && !ignores_substitute(m, &user)) return fail();
      return !target.can_heal() ? fail() : false;
    case 0x116: {
      if (battle.choices[target.index].kind != Choice::UseMove) return fail();
      Move* opp = battle.choices[target.index].move;
      if (!opp || (opp->code != 0x0B0 && (target.moved_this_round() || status_move(*opp)))) return fail();
      return false;
    }
    default:
      return false;
  }
}

// --- damage application ------------------------------------------------------------

void check_damage_absorption(Move& m, Battler& user, Battler& target) {
  if (target.effects[Substitute] > 0 && !ignores_substitute(m, &user) && user.index != target.index) {
    target.damage_state.substitute = true;
    return;
  }
  constexpr int kMimikyu = 373;
  const Pokemon* p = target.pokemon;
  if (!B(user).mold_breaker && p && (p->body == kMimikyu || p->head == kMimikyu) && target.form == 0 &&
      target.ability == "DISGUISE"_h)
    target.damage_state.disguise = true;
}

void reduce_damage(Move& m, Battler& user, Battler& target) {
  int damage = target.damage_state.calc_damage;
  if (target.damage_state.substitute) {
    if (damage > target.effects[Substitute]) damage = target.effects[Substitute];
    target.damage_state.hp_lost = damage;
    target.damage_state.total_hp_lost += damage;
    return;
  }
  if (target.damage_state.disguise) return;
  if (damage >= target.hp) {
    damage = target.hp;
    if (non_lethal(m)) {
      --damage;
    } else if (target.effects[Endure]) {
      target.damage_state.endured = true;
      --damage;
    } else if (damage == target.totalhp) {
      if (target.has_active_ability("STURDY"_h) && !B(user).mold_breaker) {
        target.damage_state.sturdy = true;
        --damage;
      } else if (target.has_active_item("FOCUSSASH"_h) && target.hp == target.totalhp) {
        target.damage_state.focus_sash = true;
        --damage;
      } else if (target.has_active_item("FOCUSBAND"_h) && B(user).random(100) < 10) {
        target.damage_state.focus_band = true;
        --damage;
      }
    }
  }
  if (damage < 0) damage = 0;
  target.damage_state.hp_lost = damage;
  target.damage_state.total_hp_lost += damage;
}

void inflict_hp_damage(Move&, Battler& target) {
  if (target.damage_state.substitute)
    target.effects[Substitute] -= target.damage_state.hp_lost;
  else
    target.set_hp(target.hp - target.damage_state.hp_lost);
}

void animate_hit_and_hp_lost(Move&, Battler& user, TargetList& targets) {
  for (int side = 0; side < 2; ++side) {
    for (int i = 0; i < targets.n; ++i) {
      Battler& b = *targets.b[i];
      if (b.damage_state.unaffected || b.damage_state.hp_lost == 0) continue;
      if ((side == 0 && b.opposes(user.index)) || (side == 1 && !b.opposes(user.index))) continue;
      const int mod = b.damage_state.type_mod;
      B(user).scene->hit(b, b.hp + b.damage_state.hp_lost, mod > kNormalEffective ? 2 : mod < kNormalEffective ? 1 : 0);
    }
  }
}

void effectiveness_message(Move&, Battler& user, Battler& target, int num_targets) {
  Battle& battle = B(user);
  if (target.damage_state.disguise) return;
  const int tm = target.damage_state.type_mod;
  // IF 6.9 adds 4x / 0.25x lines (Effectiveness.extremely_effective? / mostly_ineffective?).
  if (tm >= kNormalEffective * 4) {
    if (num_targets > 1)
      battle.displayf("It's extremely effective on {1}!", target.this_name(true));
    else
      battle.display("It's extremely effective!");
  } else if (tm > kNormalEffective) {
    if (num_targets > 1)
      battle.displayf("It's super effective on {1}!", target.this_name(true));
    else
      battle.display("It's super effective!");
  } else if (tm > 0 && tm < kNormalEffective / 2) {
    if (num_targets > 1)
      battle.displayf("It's mostly ineffective on {1}...", target.this_name(true));
    else
      battle.display("It's mostly ineffective...");
  } else if (tm > 0 && tm < kNormalEffective) {
    if (num_targets > 1)
      battle.displayf("It's not very effective on {1}...", target.this_name(true));
    else
      battle.display("It's not very effective...");
  }
}

void hit_effectiveness_messages(Move& m, Battler& user, Battler& target, int num_targets) {
  Battle& battle = B(user);
  if (target.damage_state.disguise) return;
  if (target.damage_state.substitute) battle.displayf("The substitute took damage for {1}!", target.this_name(true));
  if (target.damage_state.critical) {
    if (num_targets > 1)
      battle.displayf("A critical hit on {1}!", target.this_name(true));
    else
      battle.display("A critical hit!");
  }
  if (!multi_hit(m) && user.effects[ParentalBond] == 0) effectiveness_message(m, user, target, num_targets);
  if (target.damage_state.substitute && target.effects[Substitute] == 0) {
    target.effects[Substitute] = 0;
    battle.displayf("{1}'s substitute faded!", target.this_name());
  }
  if (m.code == 0x070 && target.fainted()) battle.display("It's a one-hit KO!");
}

void endure_ko_message(Move&, Battler& target) {
  Battle& battle = B(target);
  if (target.damage_state.disguise) {
    battle.show_ability_splash(target);
    battle.display("Its disguise served it as a decoy!");
    battle.hide_ability_splash(target);
    char msg[kMsgBytes];
    format(msg, sizeof msg, "{1}'s disguise was busted!", target.this_name());
    target.change_form(1, msg);
  } else if (target.damage_state.endured) {
    battle.displayf("{1} endured the hit!", target.this_name());
  } else if (target.damage_state.sturdy) {
    battle.show_ability_splash(target);
    battle.displayf("{1} endured the hit!", target.this_name());
    battle.hide_ability_splash(target);
  } else if (target.damage_state.focus_sash) {
    battle.displayf("{1} hung on using its Focus Sash!", target.this_name());
    target.consume_item();
  } else if (target.damage_state.focus_band) {
    battle.displayf("{1} hung on using its Focus Band!", target.this_name());
  }
}

void record_damage_lost(Move& m, Battler& user, Battler& target) {
  const int damage = target.damage_state.hp_lost;
  if (physical(m)) {
    target.effects[Counter] = damage;
    target.effects[CounterTarget] = user.index;
  } else if (special(m)) {
    target.effects[MirrorCoat] = damage;
    target.effects[MirrorCoatTarget] = user.index;
  }
  if (target.effects[Bide] > 0) {
    target.effects[BideDamage] += damage;
    target.effects[BideTarget] = user.index;
  }
  if (target.fainted()) target.damage_state.fainted = true;
  target.last_hp_lost = damage;
  if (damage > 0) target.took_damage = true;
  target.push_last_attacker(user.index);
  if (target.opposes(user.index)) {
    target.last_hp_lost_from_foe = damage;
    target.push_last_foe_attacker(user.index);
  }
}

// --- calculations --------------------------------------------------------------------

int hidden_power(Battler& user, bool power) {
  const mon::Pokemon none;
  const mon::Pokemon& p = user.pokemon ? *user.pokemon : none;
  return power ? mon::hidden_power_strength(p) : mon::hidden_power_type(*B(user).data, p);
}

int base_type(Move& m, Battler& user) {
  int own[3] = {-1, -1, -1};
  if (m.code == 0x169) user.types(own, true);  // Revelation Dance
  const bool pledge = m.code >= 0x106 && m.code <= 0x108 && m.ext[3];
  int ret = pledge              ? m.ext[3] - 1
            : m.code == 0x090 ? hidden_power(user, false)
            : m.code == 0x087 ? weather_ball_type(user)
            : m.code == 0x09F ? item_move_type(m, user)
            : m.code == 0x169 ? own[0]
            : m.code == 0x096 ? natural_gift_type(T(user), user.item)
                              : m.type();
  if (ret >= 0 && user.ability_active()) ret = ability_base_type_modifier(user, m, ret);
  return ret;
}

int calc_type(Move& m, Battler& user) {
  m.power_boost = false;
  int ret = base_type(m, user);
  if (ret >= 0 && T(user).ELECTRIC >= 0) {
    if (B(user).field_effects[IonDeluge] && ret == T(user).NORMAL) ret = T(user).ELECTRIC;
    if (user.effects[Electrify]) ret = T(user).ELECTRIC;
  }
  return ret;
}

int calc_type_mod_single(Move& m, int move_type, int def_type, Battler& user, Battler& target) {
  const Battle& battle = B(user);
  const TypeIds& t = battle.T;
  if (m.code == 0x11C && move_type == t.GROUND && def_type == t.FLYING) return 2;
  if (m.code == 0x135 && def_type == t.WATER) return 4;  // Freeze-Dry
  int ret = battle.data->effectiveness(static_cast<uint8_t>(move_type), static_cast<uint8_t>(def_type));
  if (ret == 0 && target.has_active_item("RINGTARGET"_h)) ret = 2;
  if (user.has_active_ability("SCRAPPY"_h) || target.effects[Foresight])
    if (def_type == t.GHOST && ret == 0) ret = 2;
  if (target.effects[MiracleEye])
    if (def_type == t.DARK && ret == 0) ret = 2;
  if (battle.pb_weather() == Weather::StrongWinds && def_type == t.FLYING && ret > 2) ret = 2;
  if (!target.airborne() && def_type == t.FLYING && move_type == t.GROUND) ret = 2;
  if (m.code == 0x144)  // Flying Press; never a fraction, as no type resists both of its types
    ret = ret * battle.data->effectiveness(static_cast<uint8_t>(t.FLYING), static_cast<uint8_t>(def_type)) / 2;
  return ret;
}

int calc_type_mod(Move& m, int move_type, Battler& user, Battler& target) {
  if (m.code == 0x0CE && target.has_type(T(user).FLYING)) return 0;
  if (move_type < 0) return kNormalEffective;
  if (move_type == T(user).GROUND && target.has_type(T(user).FLYING) && target.has_active_item("IRONBALL"_h))
    return kNormalEffective;
  int ts[3];
  const int n = target.types(ts, true);
  int mods[3] = {2, 2, 2};
  for (int i = 0; i < n; ++i) mods[i] = calc_type_mod_single(m, move_type, ts[i], user, target);
  return mods[0] * mods[1] * mods[2];
}

// pbBaseAccuracy (0 = can't miss)
int base_accuracy(const Move& m, Battle& battle) {
  int base = m.confusion ? 100 : (m.code == 0x002 ? 0 : m.info.accuracy);
  if (m.code == 0x008 || m.code == 0x015) {  // Thunder, Hurricane
    const Weather w = battle.pb_weather();
    if (w == Weather::Sun || w == Weather::HarshSun) base = 50;
    if (w == Weather::Rain || w == Weather::HeavyRain) base = 0;
  }
  if (m.code == 0x00D && battle.pb_weather() == Weather::Hail) base = 0;  // Blizzard
  return base;
}

bool accuracy_check(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  if (family(m.code) == Family::TwoTurn && !m.damaging_turn) return true;
  switch (m.code) {
    case 0x0A5: case 0x139: case 0x13A: case 0x13B: case 0x13C: case 0x147: return true;
    case 0x070: return battle.random(100) < m.info.accuracy + user.level - target.level;
    case 0x088: if (battle.switching) return true; break;
    case 0x111: if (!battle.future_sight) return true; break;
    default: break;
  }
  if (target.effects[Telekinesis] > 0) return true;
  if (target.effects[Minimize] && tramples_minimize(m, 1)) return true;
  const int base = base_accuracy(m, battle);
  if (base == 0) return true;
  AccuracyMods mods;
  mods.base_accuracy = base;
  mods.accuracy_stage = user.stages[kAccuracy];
  mods.evasion_stage = target.stages[kEvasion];
  if (user.ability_active()) ability_accuracy_user(mods, user, target, m, m.calc_type);
  if (target.ability_active() && !battle.mold_breaker) ability_accuracy_target(mods, user, target, m, m.calc_type);
  if (user.item_active()) item_accuracy_user(mods, user, target, m, m.calc_type);
  if (target.item_active()) item_accuracy_target(mods, user, target, m, m.calc_type);
  if (battle.field_effects[Gravity] > 0) mods.accuracy_multiplier *= 5 / 3.0;
  if (user.effects[MicleBerry]) {
    user.effects[MicleBerry] = 0;
    mods.accuracy_multiplier *= 1.2;
  }
  if (target.effects[Foresight] && mods.evasion_stage > 0) mods.evasion_stage = 0;
  if (target.effects[MiracleEye] && mods.evasion_stage > 0) mods.evasion_stage = 0;
  if (mods.base_accuracy == 0) return true;
  auto clamp6 = [](int v) { return (v < -6 ? -6 : (v > 6 ? 6 : v)) + 6; };
  const int acc_stage = clamp6(mods.accuracy_stage), eva_stage = clamp6(mods.evasion_stage);
  static const int kMul[13] = {3, 3, 3, 3, 3, 3, 3, 4, 5, 6, 7, 8, 9};
  static const int kDiv[13] = {9, 8, 7, 6, 5, 4, 3, 3, 3, 3, 3, 3, 3};
  double accuracy = 100.0 * kMul[acc_stage] / kDiv[acc_stage];
  double evasion = 100.0 * kMul[eva_stage] / kDiv[eva_stage];
  const int acc = ruby_round(accuracy * mods.accuracy_multiplier);
  int eva = ruby_round(evasion * mods.evasion_multiplier);
  if (eva < 1) eva = 1;
  return battle.random(100) < mods.base_accuracy * acc / eva;
}

bool is_critical(Move& m, Battler& user, Battler& target) {
  Battle& battle = B(user);
  if (battle.side_effects[target.own_side()][LuckyChant] > 0) return false;
  static const int kRatios[4] = {24, 8, 2, 1};
  int c = 0;
  if (user.ability_active()) c = ability_critical_user(user, target, c);
  if (c >= 0 && target.ability_active() && !battle.mold_breaker) c = ability_critical_target(user, target, c);
  if (c >= 0 && user.item_active()) c = item_critical_user(user, target, c);
  if (c < 0) return false;
  if (m.confusion) return false;  // pbCritialOverride -1
  if (m.code == 0x0A0 || user.has_active_item("MANKEYPAW"_h)) return true;
  if (c > 50) return true;
  if (user.effects[LaserFocus] > 0) return true;
  if (m.flag('h') && !m.confusion && m.code != 0x002) c += 1;
  c += user.effects[FocusEnergy];
  if (c >= 4) c = 3;
  return battle.random(kRatios[c]) == 0;
}

namespace {

int base_damage(Move& m, int base, Battler& user, Battler& target) {
  Battle& battle = B(user);
  switch (m.code) {
    case 0x106: case 0x107: case 0x108: return m.ext[1] ? base * 2 : base;
    case 0x090: return hidden_power(user, true);
    case 0x087: return battle.pb_weather() != Weather::None ? base * 2 : base;  // Weather Ball
    case 0x08B: return std::max(150 * user.hp / user.totalhp, 1);  // Eruption, Water Spout
    case 0x094: return m.ext[0];
    case 0x097: {  // Trump Card: PP left, called moves have -1
      static const int kDmg[5] = {200, 80, 60, 50, 40};
      return kDmg[m.pp < 0 || m.pp > 4 ? 4 : m.pp];
    }
    case 0x0BF: return m.ext[0] += base;
    case 0x0C1: {  // Beat Up: the next member's base Attack
      const Pokemon& p = battle.party_of(user.index)[m.ext[m.ext[31]++]];
      mon::Species s;
      return mon::compose(*battle.data, p.body, p.head, &s) ? 5 + s.base[mon::kAtk] / 10 : base;
    }
    case 0x166: return user.last_round_move_failed ? base * 2 : base;
    case 0x089: return std::max(user.pokemon->happiness * 2 / 5, 1);  // Return
    case 0x07D:  // Wake-Up Slap
      if (target.status == Status::Sleep && (target.effects[Substitute] == 0 || ignores_substitute(m, &user)))
        return base * 2;
      return base;
    case 0x07C:  // Smelling Salts
      if (target.status == Status::Paralysis && (target.effects[Substitute] == 0 || ignores_substitute(m, &user)))
        return base * 2;
      return base;
    case 0x07B:  // Venoshock
      if (target.status == Status::Poison && (target.effects[Substitute] == 0 || ignores_substitute(m, &user)))
        return base * 2;
      return base;
    case 0x07F:  // Hex
      if (target.status != Status::None && (target.effects[Substitute] == 0 || ignores_substitute(m, &user)))
        return base * 2;
      return base;
    case 0x08E: case 0x08F: {  // Stored Power, Punishment
      const Battler& b = m.code == 0x08E ? user : target;
      int mult = m.code == 0x08E ? 1 : 3;
      for (int st : b.stages) mult += st > 0 ? st : 0;
      return m.code == 0x08F && mult > 10 ? 200 : 20 * mult;
    }
    case 0x096: return natural_gift_power(user.item);
    case 0x0F7: {  // 10 for berries (and with no item, which only the AI asks)
      const int p = fling_power(user.item);
      return p > 0 ? p : 10;
    }
    case 0x07E:  // Facade
      return user.status == Status::Poison || user.status == Status::Burn || user.status == Status::Paralysis ? base * 2 : base;
    case 0x085: {  // Retaliate
      const int lrf = battle.side_effects[user.own_side()][LastRoundFainted];
      return lrf >= 0 && lrf == battle.turn_count - 1 ? base * 2 : base;
    }
    case 0x08A: {  // Frustration
      const int p = (255 - user.pokemon->happiness) * 2 / 5;
      return p < 1 ? 1 : p;
    }
    case 0x08C: {  // Crush Grip, Wring Out
      const int p = 120 * target.hp / target.totalhp;
      return p < 1 ? 1 : p;
    }
    case 0x09B: {  // Heavy Slam
      const int n = user.pb_weight() / target.pb_weight();
      return n >= 5 ? 120 : n >= 4 ? 100 : n >= 3 ? 80 : n >= 2 ? 60 : 40;
    }
    case 0x080:  // Brine
      return target.hp <= target.totalhp / 2 ? base * 2 : base;
    case 0x044:
      if (m.info.hash == "BULLDOZE"_h && battle.terrain == Terrain::Grassy) return ruby_round(base / 2.0);
      return base;
    case 0x077: case 0x078:
      if (target.in_two_turn_attack({0x0C9, 0x0CC, 0x0CE}) || target.effects[SkyDrop] >= 0) return base * 2;
      return base;
    case 0x081:
      return user.was_attacked_by(target.index) ? base * 2 : base;
    case 0x082:
      return target.took_damage ? base * 2 : base;
    case 0x083:
      return battle.side_effects[user.own_side()][Round] ? base * 2 : base;
    case 0x084: {
      const Choice::Kind k = battle.choices[target.index].kind;
      if (k != Choice::None && ((k != Choice::UseMove && k != Choice::Shift) || target.moved_this_round()))
        return base * 2;
      return base;
    }
    case 0x088:
      return battle.switching ? base * 2 : base;
    case 0x08D: {
      int r = 25 * target.pb_speed() / user.pb_speed();
      if (r > 150) r = 150;
      return r < 1 ? 1 : r;
    }
    case 0x091: {  // Ruby's << with a negative count shifts right (the AI asks before any use)
      const int sh = user.effects[FuryCutter] - 1;
      return sh >= 0 ? base << sh : base >> -sh;
    }
    case 0x092:
      return base * battle.side_effects[user.own_side()][EchoedVoiceCounter];
    case 0x095:
      return m.ext[0];
    case 0x098: {
      const int n = 48 * user.hp / user.totalhp;
      if (n < 2) return 200;
      if (n < 5) return 150;
      if (n < 10) return 100;
      if (n < 17) return 80;
      if (n < 33) return 40;
      return 20;
    }
    case 0x099: {
      const int n = user.pb_speed() / target.pb_speed();
      if (n >= 4) return 150;
      if (n >= 3) return 120;
      if (n >= 2) return 80;
      if (n >= 1) return 60;
      return 40;
    }
    case 0x09A: {
      const int w = target.pb_weight();
      if (w >= 2000) return 120;
      if (w >= 1000) return 100;
      if (w >= 500) return 80;
      if (w >= 250) return 60;
      if (w >= 100) return 40;
      return 20;
    }
    case 0x0D3: {
      int shift = 5 - user.effects[Rollout];
      if (user.effects[Rollout] == 0) shift = 0;
      if (user.effects[DefenseCurl]) shift += 1;
      return base << shift;
    }
    case 0x113:
      return 100 * user.effects[Stockpile];
    default:
      return base;
  }
}

double modify_damage(Move& m, double mult, Battler& user, Battler& target) {
  if ((m.code == 0x075 || m.code == 0x0D0) && target.in_two_turn_attack({0x0CB})) mult *= 2;
  if (m.code == 0x095 || m.code == 0x076) {
    if (target.in_two_turn_attack({0x0CA})) mult *= 2;
    if (B(user).terrain == Terrain::Grassy) mult /= 2;
  }
  return mult;
}

int fixed_damage(Move& m, Battler& user, Battler& target) {
  switch (m.code) {
    case 0x06E: return target.hp - user.hp;
    case 0x06A: return 20;
    case 0x06B: return 40;
    case 0x06C: return ruby_round(target.hp / 2.0);
    case 0x070: return target.totalhp;
    case 0x071: case 0x072: {
      const int dmg = user.effects[m.code == 0x071 ? Counter : MirrorCoat] * 2;
      return dmg == 0 ? 1 : dmg;
    }
    case 0x073: {
      const int dmg = user.last_hp_lost_from_foe * 3 / 2;
      return dmg == 0 ? 1 : dmg;
    }
    case 0x0E1: return m.ext[0];
    case 0x06D: return user.level;
    case 0x06F: {
      const int lo = user.level / 2, hi = user.level * 3 / 2;
      return lo + B(user).random(hi - lo + 1);
    }
    case 0x0D4: return user.effects[BideDamage] * 2;
    default: return 1;
  }
}

void calc_damage_multipliers(Move& m, Battler& user, Battler& target, int num_targets, int type, int base,
                             DamageMults& mults) {
  Battle& battle = B(user);
  const TypeIds& t = battle.T;
  if (user.ability_active()) ability_damage_user(user, target, m, mults, base, type);
  if (!battle.mold_breaker) {
    if (target.ability_active()) ability_damage_target(user, target, m, mults, base, type);
    for (Battler& b : battle.battlers)
      if (!b.fainted() && b.index != target.index && !b.opposes(target.index) && b.has_active_ability("FRIENDGUARD"_h))
        mults.final_ *= 0.75;
  } else if (target.ability == "PRISMARMOR"_h && target.ability_active()) {
    ability_damage_target(user, target, m, mults, base, type);  // Mold Breaker can't ignore this one
  }
  if (user.item_active()) item_damage_user(user, target, m, mults, base, type);
  if (target.item_active()) item_damage_target(user, target, m, mults, base, type);
  if (m.code == 0x086 && !user.item) mults.base *= 2;  // Acrobatics
  if (user.effects[ParentalBond] == 1) mults.base /= 4;
  if (user.effects[MeFirst]) mults.base *= 1.5;
  if (user.effects[HelpingHand] && !m.confusion) mults.base *= 1.5;
  if (user.effects[Charge] > 0 && type == t.ELECTRIC && type >= 0) mults.base *= 2;
  if (type == t.ELECTRIC && type >= 0) {
    for (Battler& b : battle.battlers)
      if (!b.fainted() && b.effects[MudSport]) {
        mults.base /= 3;
        break;
      }
    if (battle.field_effects[MudSportField] > 0) mults.base /= 3;
  }
  if (type == t.FIRE && type >= 0) {
    for (Battler& b : battle.battlers)
      if (!b.fainted() && b.effects[WaterSport]) {
        mults.base /= 3;
        break;
      }
    if (battle.field_effects[WaterSportField] > 0) mults.base /= 3;
  }
  switch (battle.terrain) {
    case Terrain::Electric: if (type == t.ELECTRIC && type >= 0 && user.affected_by_terrain()) mults.base *= 1.5; break;
    case Terrain::Grassy: if (type == t.GRASS && type >= 0 && user.affected_by_terrain()) mults.base *= 1.5; break;
    case Terrain::Psychic: if (type == t.PSYCHIC && type >= 0 && user.affected_by_terrain()) mults.base *= 1.5; break;
    case Terrain::Misty: if (type == t.DRAGON && type >= 0 && target.affected_by_terrain()) mults.base /= 2; break;
    default: break;
  }
  // Badge boosts: NUM_BADGES_BOOST_* is 999 from gen 4.
  if (num_targets > 1) mults.final_ *= 0.75;
  switch (battle.pb_weather()) {
    case Weather::Sun: case Weather::HarshSun:
      if (type == t.FIRE && type >= 0)
        mults.final_ *= 1.5;
      else if (type == t.WATER && type >= 0)
        mults.final_ /= 2;
      break;
    case Weather::Rain: case Weather::HeavyRain:
      if (type == t.FIRE && type >= 0)
        mults.final_ /= 2;
      else if (type == t.WATER && type >= 0)
        mults.final_ *= 1.5;
      break;
    case Weather::Sandstorm:
      if (target.has_type(t.ROCK) && special(m) && m.code != 0x122) mults.defense *= 1.5;
      break;
    default:
      break;
  }
  if (target.damage_state.critical) mults.final_ *= 1.5;
  if (!m.confusion) {
    const int r = 85 + battle.random(16);
    mults.final_ *= r / 100.0;
  }
  if (type >= 0 && user.has_type(type)) {
    if (user.has_active_ability("ADAPTABILITY"_h))
      mults.final_ *= 2;
    else
      mults.final_ *= 1.5;
  }
  mults.final_ *= static_cast<double>(target.damage_state.type_mod) / kNormalEffective;
  if (user.status == Status::Burn && physical(m) && damage_reduced_by_burn(m) && !user.has_active_ability("GUTS"_h))
    mults.final_ /= 2;
  if (!ignores_reflect(m) && !target.damage_state.critical && !user.has_active_ability("INFILTRATOR"_h)) {
    const int32_t* side = battle.side_effects[target.own_side()];
    if (side[AuroraVeil] > 0 || (side[Reflect] > 0 && physical(m)) || (side[LightScreen] > 0 && special(m))) {
      if (battle.side_battler_count(target.index) > 1)
        mults.final_ *= 2 / 3.0;
      else
        mults.final_ /= 2;
    }
  }
  if (target.effects[Minimize] && tramples_minimize(m, 2)) mults.final_ *= 2;
  if (m.code == 0x0C4) {  // Solar Beam#pbBaseDamageMultiplier
    const Weather w = battle.pb_weather();
    if (w != Weather::None && w != Weather::Sun && w != Weather::HarshSun) mults.base /= 2;
  }
  if ((m.code == 0x079 || m.code == 0x07A) && m.ext[0]) mults.base *= 2;  // Fusion Bolt, Fusion Flare
  mults.final_ = modify_damage(m, mults.final_, user, target);
}

}  // namespace

double modify_damage_of(Move& m, double mult, Battler& user, Battler& target) { return modify_damage(m, mult, user, target); }
int base_damage_of(Move& m, int base, Battler& user, Battler& target) { return base_damage(m, base, user, target); }
bool fixed_damage_move(const Move& m) { return family(m.code) == Family::FixedDamage; }

void calc_damage(Move& m, Battler& user, Battler& target, int num_targets) {
  if (family(m.code) == Family::FixedDamage) {
    target.damage_state.critical = false;
    int d = fixed_damage(m, user, target);
    target.damage_state.calc_damage = d < 1 ? 1 : d;
    return;
  }
  if (status_move(m)) return;
  if (target.damage_state.disguise) {
    target.damage_state.calc_damage = 1;
    return;
  }
  static const int kMul[13] = {2, 2, 2, 2, 2, 2, 2, 3, 4, 5, 6, 7, 8};
  static const int kDiv[13] = {8, 7, 6, 5, 4, 3, 2, 2, 2, 2, 2, 2, 2};
  Battle& battle = B(user);
  const int type = m.calc_type;
  if (m.code == 0x15D && target.has_raised_stat_stages()) {  // Spectral Thief
    battle.displayf("{1} stole the target's boosted stats!", user.this_name());
    bool anim = true;
    for (int i = 0; i < kBStatCount; ++i) {
      const BStat s = static_cast<BStat>(i);
      if (target.stages[s] <= 0) continue;
      if (user.can_raise_stat_stage(s, &user, &m) && user.raise_stat_stage(s, target.stages[s], &user, anim)) anim = false;
      target.stages[s] = 0;
    }
  }
  target.damage_state.critical = is_critical(m, user, target);
  const int base_power = m.confusion ? 40 : (m.code == 0x002 ? 50 : m.info.power);
  int base = base_damage(m, base_power, user, target);
  int atk, atk_stage;
  if (m.code == 0x121) {  // Foul Play
    atk = special(m) ? target.spatk : target.attack;
    atk_stage = target.stages[special(m) ? kSpAtk : kAtk] + 6;
  } else if (special(m)) {
    atk = user.spatk;
    atk_stage = user.stages[kSpAtk] + 6;
  } else {
    atk = user.attack;
    atk_stage = user.stages[kAtk] + 6;
  }
  if (!target.has_active_ability("UNAWARE"_h) || battle.mold_breaker) {
    if (target.damage_state.critical && atk_stage < 6) atk_stage = 6;
    atk = static_cast<int>(std::floor(static_cast<double>(atk) * kMul[atk_stage] / kDiv[atk_stage]));
  }
  int def, def_stage;
  if (special(m) && m.code != 0x122) {
    def = target.spdef();
    def_stage = target.stages[kSpDef] + 6;
  } else {
    def = target.defense();
    def_stage = target.stages[kDef] + 6;
  }
  if (m.code == 0x0A9) def_stage = 6;  // Chip Away
  if (!user.has_active_ability("UNAWARE"_h)) {
    if (target.damage_state.critical && def_stage > 6) def_stage = 6;
    def = static_cast<int>(std::floor(static_cast<double>(def) * kMul[def_stage] / kDiv[def_stage]));
  }
  DamageMults mults;
  calc_damage_multipliers(m, user, target, num_targets, type, base, mults);
  auto at_least1 = [](int v) { return v < 1 ? 1 : v; };
  base = at_least1(ruby_round(base * mults.base));
  atk = at_least1(ruby_round(atk * mults.attack));
  def = at_least1(ruby_round(def * mults.defense));
  const long long a = static_cast<long long>(std::floor(2.0 * user.level / 5 + 2)) * base * atk;
  int damage = static_cast<int>(a / def / 50) + 2;
  damage = at_least1(ruby_round(damage * mults.final_));
  target.damage_state.calc_damage = damage;
}

int additional_effect_chance(Move& m, Battler& user, Battler& target, int effect_chance) {
  if (target.has_active_ability("SHIELDDUST"_h) && !B(user).mold_breaker) return 0;
  int ret = effect_chance > 0 ? effect_chance : m.info.effect_chance;
  if (m.code != 0x0A4)
    if (user.has_active_ability("SERENEGRACE"_h) || B(user).side_effects[user.own_side()][Rainbow] > 0) ret *= 2;
  return ret;
}

int flinch_chance(Move& m, Battler& user, Battler& target) {
  if (flinching(m)) return 0;
  if (target.has_active_ability("SHIELDDUST"_h) && !B(user).mold_breaker) return 0;
  int ret = 0;
  if (user.has_active_ability("STENCH"_h, true) || user.has_active_item_any({"KINGSROCK"_h, "RAZORFANG"_h}, true)) ret = 10;
  if (user.has_active_ability("SERENEGRACE"_h) || B(user).side_effects[user.own_side()][Rainbow] > 0) ret *= 2;
  return ret;
}

}  // namespace mv
}  // namespace pif::battle
