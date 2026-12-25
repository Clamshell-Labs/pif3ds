// Held item effects: 004_BattleHandlers_Items and the item helpers of
// 002_BattleHandlers. Every item upstream has a handler for is here, plus
// Natural Gift's and Fling's tables. Gen 5 rules (D-074).
#include "battle/items.h"

#include <algorithm>

#include "battle/move.h"

namespace pif::battle {
namespace {

bool is(int type, int t) { return type >= 0 && type == t; }

// isFusionOf: either half (or the whole) is that species (id_number).
bool fusion_of(const Battler& b, int species) {
  return b.pokemon && (b.pokemon->body == species || b.pokemon->head == species);
}
constexpr int kPikachu = 25, kFarfetchd = 83, kCubone = 104, kMarowak = 105, kChansey = 113, kDitto = 132,
              kDialga = 343, kPalkia = 344, kGiratina = 345, kLatias = 378, kLatios = 379, kClamperl = 562;

// pbBattleConfusionBerry: heals 1/8 (gen 6 and lower), confuses if the
// nature lowers the flavour's stat.
bool confusion_berry(Battler& b, uint32_t item, bool forced, int stat, const char* msg) {
  Battle& battle = *b.battle;
  if (!forced && !b.can_heal()) return false;
  if (!forced && !b.can_consume_pinch_berry(false)) return false;
  if (!forced) battle.item_animation(b, item);
  const char* name = battle.item_name(item);
  if (b.recover_hp(b.totalhp / 8) > 0) {
    if (forced)
      battle.displayf("{1}'s HP was restored.", b.this_name());
    else
      battle.displayf("{1} restored its health using its {2}!", b.this_name(), name);
  }
  uint8_t up = 0, down = 0;
  battle.data->nature_stats(b.pokemon->nature, &up, &down);
  if (up != down && down == stat) {
    battle.displayf(msg, b.this_name(true), name);
    if (b.can_confuse_self(false)) b.confuse();
  }
  return true;
}

// pbBattleStatIncreasingBerry
bool stat_berry(Battler& b, uint32_t item, bool forced, BStat s, int inc = 1) {
  if (!forced && !b.can_consume_pinch_berry()) return false;
  if (!b.can_raise_stat_stage(s, &b)) return false;
  if (forced) return b.raise_stat_stage(s, inc, &b);
  b.battle->item_animation(b, item);
  return b.raise_stat_stage_by_cause(s, inc, &b, b.battle->item_name(item));
}

// Oran, Sitrus, Berry Juice.
bool heal_item(Battler& b, uint32_t item, bool forced, int amount, const char* msg) {
  if (!forced) b.battle->item_animation(b, item);
  b.recover_hp(amount);
  if (forced)
    b.battle->displayf("{1}'s HP was restored.", b.this_name());
  else
    b.battle->displayf(msg, b.this_name(), b.battle->item_name(item));
  return true;
}

// The berries that cure one status condition.
bool cure_berry(Battler& b, uint32_t item, bool forced, Status s, const char* msg) {
  if (!forced && !b.can_consume_berry()) return false;
  if (b.status != s) return false;
  if (!forced) b.battle->item_animation(b, item);
  b.cure_status(forced);
  if (!forced) b.battle->displayf(msg, b.this_name(), b.battle->item_name(item));
  return true;
}

// The type a gem boosts (-1: not a gem).
int gem_type(const TypeIds& t, uint32_t item) {
  switch (item) {
    case "BUGGEM"_h: return t.BUG;
    case "DARKGEM"_h: return t.DARK;
    case "DRAGONGEM"_h: return t.DRAGON;
    case "ELECTRICGEM"_h: return t.ELECTRIC;
    case "FAIRYGEM"_h: return t.FAIRY;
    case "FIGHTINGGEM"_h: return t.FIGHTING;
    case "FIREGEM"_h: return t.FIRE;
    case "FLYINGGEM"_h: return t.FLYING;
    case "GHOSTGEM"_h: return t.GHOST;
    case "GRASSGEM"_h: return t.GRASS;
    case "GROUNDGEM"_h: return t.GROUND;
    case "ICEGEM"_h: return t.ICE;
    case "NORMALGEM"_h: return t.NORMAL;
    case "POISONGEM"_h: return t.POISON;
    case "PSYCHICGEM"_h: return t.PSYCHIC;
    case "ROCKGEM"_h: return t.ROCK;
    case "STEELGEM"_h: return t.STEEL;
    case "WATERGEM"_h: return t.WATER;
    default: return -1;
  }
}

// The type a plate, incense or other type item raises by 20% (-1: none).
int boosted_type(const TypeIds& t, uint32_t item) {
  switch (item) {
    case "BLACKBELT"_h: case "FISTPLATE"_h: return t.FIGHTING;
    case "BLACKGLASSES"_h: case "DREADPLATE"_h: return t.DARK;
    case "CHARCOAL"_h: case "FLAMEPLATE"_h: return t.FIRE;
    case "DRAGONFANG"_h: case "DRACOPLATE"_h: return t.DRAGON;
    case "HARDSTONE"_h: case "STONEPLATE"_h: case "ROCKINCENSE"_h: return t.ROCK;
    case "MAGNET"_h: case "ZAPPLATE"_h: return t.ELECTRIC;
    case "METALCOAT"_h: case "IRONPLATE"_h: return t.STEEL;
    case "MIRACLESEED"_h: case "MEADOWPLATE"_h: case "ROSEINCENSE"_h: return t.GRASS;
    case "MYSTICWATER"_h: case "SPLASHPLATE"_h: case "SEAINCENSE"_h: case "WAVEINCENSE"_h: return t.WATER;
    case "NEVERMELTICE"_h: case "ICICLEPLATE"_h: return t.ICE;
    case "PIXIEPLATE"_h: return t.FAIRY;
    case "POISONBARB"_h: case "TOXICPLATE"_h: return t.POISON;
    case "SHARPBEAK"_h: case "SKYPLATE"_h: return t.FLYING;
    case "SILKSCARF"_h: return t.NORMAL;
    case "SILVERPOWDER"_h: case "INSECTPLATE"_h: return t.BUG;
    case "SOFTSAND"_h: case "EARTHPLATE"_h: return t.GROUND;
    case "SPELLTAG"_h: case "SPOOKYPLATE"_h: return t.GHOST;
    case "TWISTEDSPOON"_h: case "MINDPLATE"_h: case "ODDINCENSE"_h: return t.PSYCHIC;
    default: return -1;
  }
}

// The type a berry halves the damage of (-1: none).
int weakened_type(const TypeIds& t, uint32_t item) {
  switch (item) {
    case "BABIRIBERRY"_h: return t.STEEL;
    case "CHARTIBERRY"_h: return t.ROCK;
    case "CHILANBERRY"_h: return t.NORMAL;
    case "CHOPLEBERRY"_h: return t.FIGHTING;
    case "COBABERRY"_h: return t.FLYING;
    case "COLBURBERRY"_h: return t.DARK;
    case "HABANBERRY"_h: return t.DRAGON;
    case "KASIBBERRY"_h: return t.GHOST;
    case "KEBIABERRY"_h: return t.POISON;
    case "OCCABERRY"_h: return t.FIRE;
    case "PASSHOBERRY"_h: return t.WATER;
    case "PAYAPABERRY"_h: return t.PSYCHIC;
    case "RINDOBERRY"_h: return t.GRASS;
    case "ROSELIBERRY"_h: return t.FAIRY;
    case "SHUCABERRY"_h: return t.GROUND;
    case "TANGABERRY"_h: return t.BUG;
    case "WACANBERRY"_h: return t.ELECTRIC;
    case "YACHEBERRY"_h: return t.ICE;
    default: return -1;
  }
}

// Absorb Bulb and friends: a hit of one type raises a stat once.
void boost_when_hit(Battler& target, const Move& m, int type, BStat s) {
  if (!is(m.calc_type, type) || !target.can_raise_stat_stage(s, &target)) return;
  target.battle->item_animation(target, target.item);
  target.raise_stat_stage_by_cause(s, 1, &target, target.item_name());
  target.held_item_triggered(target.item);
}

}  // namespace

double item_speed_calc(const Battler& b, double mult) {
  switch (b.item) {
    case "CHOICESCARF"_h: return mult * 1.5;
    case "MACHOBRACE"_h: case "POWERANKLET"_h: case "POWERBAND"_h: case "POWERBELT"_h: case "POWERBRACER"_h:
    case "POWERLENS"_h: case "POWERWEIGHT"_h: case "IRONBALL"_h:
      return mult / 2;
    case "QUICKPOWDER"_h: return fusion_of(b, kDitto) && !b.effects[Transform] ? mult * 2 : mult;
    default: return mult;
  }
}

int item_weight_calc(const Battler& b, int w) {
  return b.item == "FLOATSTONE"_h ? std::max(w / 2, 1) : w;
}

bool item_hp_heal(uint32_t item, Battler& b, bool forced) {
  Battle& battle = *b.battle;
  switch (item) {
    case "FIGYBERRY"_h: return confusion_berry(b, item, forced, mon::kAtk, "For {1}, the {2} was too spicy!");
    case "IAPAPABERRY"_h: return confusion_berry(b, item, forced, mon::kDef, "For {1}, the {2} was too sour!");
    case "MAGOBERRY"_h: return confusion_berry(b, item, forced, mon::kSpeed, "For {1}, the {2} was too sweet!");
    case "WIKIBERRY"_h: return confusion_berry(b, item, forced, mon::kSpAtk, "For {1}, the {2} was too dry!");
    case "AGUAVBERRY"_h: return confusion_berry(b, item, forced, mon::kSpDef, "For {1}, the {2} was too bitter!");
    case "LIECHIBERRY"_h: return stat_berry(b, item, forced, kAtk);
    case "GANLONBERRY"_h: return stat_berry(b, item, forced, kDef);
    case "SALACBERRY"_h: return stat_berry(b, item, forced, kSpeed);
    case "PETAYABERRY"_h: return stat_berry(b, item, forced, kSpAtk);
    case "APICOTBERRY"_h: return stat_berry(b, item, forced, kSpDef);
    case "BERRYJUICE"_h:
      if (!b.can_heal() || (!forced && b.hp > b.totalhp / 2)) return false;
      return heal_item(b, item, forced, 20, "{1} restored its health using its {2}!");
    case "ORANBERRY"_h:
      if (!b.can_heal() || (!forced && !b.can_consume_pinch_berry(false))) return false;
      return heal_item(b, item, forced, 10, "{1} restored a little HP using its {2}!");
    case "SITRUSBERRY"_h:
      if (!b.can_heal() || (!forced && !b.can_consume_pinch_berry(false))) return false;
      return heal_item(b, item, forced, b.totalhp / 4, "{1} restored its health using its {2}!");
    case "LANSATBERRY"_h:
      if (!forced && !b.can_consume_pinch_berry()) return false;
      if (b.effects[FocusEnergy] >= 2) return false;
      b.effects[FocusEnergy] = 2;
      if (!forced) battle.item_animation(b, item);
      battle.displayf(forced ? "{1} got pumped from the {2}!" : "{1} used its {2} to get pumped!", b.this_name(),
                      battle.item_name(item));
      return true;
    case "MICLEBERRY"_h:
      if (!forced && !b.can_consume_pinch_berry()) return false;
      if (!b.effects[MicleBerry]) return false;  // sic: upstream's test is the wrong way round, so it never works
      if (!forced) battle.item_animation(b, item);
      battle.displayf(forced ? "{1} boosted the accuracy of its next move!"
                             : "{1} boosted the accuracy of its next move using its {2}!",
                      b.this_name(), battle.item_name(item));
      return true;
    case "STARFBERRY"_h: {
      // The stat is drawn before the HP check, as upstream.
      BStat stats[5];
      int n = 0;
      for (BStat s : {kAtk, kDef, kSpAtk, kSpDef, kSpeed})
        if (b.can_raise_stat_stage(s, &b)) stats[n++] = s;
      if (n == 0) return false;
      return stat_berry(b, item, forced, stats[battle.random(n)], 2);
    }
    default: return false;
  }
}

bool item_status_cure(uint32_t item, Battler& b, bool forced) {
  Battle& battle = *b.battle;
  int32_t* e = b.effects;
  switch (item) {
    case "ASPEARBERRY"_h: return cure_berry(b, item, forced, Status::Frozen, "{1}'s {2} defrosted it!");
    case "CHERIBERRY"_h: return cure_berry(b, item, forced, Status::Paralysis, "{1}'s {2} cured its paralysis!");
    case "CHESTOBERRY"_h: return cure_berry(b, item, forced, Status::Sleep, "{1}'s {2} woke it up!");
    case "PECHABERRY"_h: return cure_berry(b, item, forced, Status::Poison, "{1}'s {2} cured its poisoning!");
    case "RAWSTBERRY"_h: return cure_berry(b, item, forced, Status::Burn, "{1}'s {2} healed its burn!");
    case "PERSIMBERRY"_h:
      if (!forced && !b.can_consume_berry()) return false;
      if (e[Confusion] == 0) return false;
      if (!forced) battle.item_animation(b, item);
      b.cure_confusion();
      battle.displayf(forced ? "{1} snapped out of its confusion." : "{1}'s {2} snapped it out of its confusion!",
                      b.this_name(), battle.item_name(item));
      return true;
    case "LUMBERRY"_h: {
      if (!forced && !b.can_consume_berry()) return false;
      if (b.status == Status::None && e[Confusion] == 0) return false;
      if (!forced) battle.item_animation(b, item);
      const Status old = b.status;
      const bool confused = e[Confusion] > 0;
      b.cure_status(forced);
      b.cure_confusion();
      if (forced) {
        if (confused) battle.displayf("{1} snapped out of its confusion.", b.this_name());
        return true;
      }
      const char* name = battle.item_name(item);
      switch (old) {
        case Status::Sleep: battle.displayf("{1}'s {2} woke it up!", b.this_name(), name); break;
        case Status::Poison: battle.displayf("{1}'s {2} cured its poisoning!", b.this_name(), name); break;
        case Status::Burn: battle.displayf("{1}'s {2} healed its burn!", b.this_name(), name); break;
        case Status::Paralysis: battle.displayf("{1}'s {2} cured its paralysis!", b.this_name(), name); break;
        case Status::Frozen: battle.displayf("{1}'s {2} defrosted it!", b.this_name(), name); break;
        default: break;
      }
      if (confused) battle.displayf("{1}'s {2} snapped it out of its confusion!", b.this_name(), name);
      return true;
    }
    case "MENTALHERB"_h:
      if (e[Attract] == -1 && e[Taunt] == 0 && e[Encore] == 0 && !e[Torment] && e[Disable] == 0 && e[HealBlock] == 0)
        return false;
      if (!forced) battle.item_animation(b, item);
      if (e[Attract] >= 0) {
        battle.displayf(forced ? "{1} got over its infatuation." : "{1} cured its infatuation status using its {2}!",
                        b.this_name(), battle.item_name(item));
        e[Attract] = -1;
      }
      if (e[Taunt] > 0) battle.displayf("{1}'s taunt wore off!", b.this_name());
      e[Taunt] = 0;
      if (e[Encore] > 0) battle.displayf("{1}'s encore ended!", b.this_name());
      e[Encore] = 0;
      e[EncoreMove] = -1;
      if (e[Torment]) battle.displayf("{1}'s torment wore off!", b.this_name());
      e[Torment] = 0;
      if (e[Disable] > 0) battle.displayf("{1} is no longer disabled!", b.this_name());
      e[Disable] = 0;
      if (e[HealBlock] > 0) battle.displayf("{1}'s Heal Block wore off!", b.this_name());
      e[HealBlock] = 0;
      return true;
    default: return false;
  }
}

bool item_end_of_move(uint32_t item, Battler& b, bool forced) {
  if (item != "LEPPABERRY"_h) return false;
  if (!forced && !b.can_consume_berry()) return false;
  Battle& battle = *b.battle;
  Pokemon& p = *b.pokemon;
  int found[mon::kMaxMoves];
  int n = 0;
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    if (p.moves[i] == kNone16) continue;
    const int total = mon::total_pp(*battle.data, p, i);
    if (total <= 0 || p.pp[i] == total) continue;
    if (!forced && p.pp[i] > 0) continue;
    found[n++] = i;
  }
  if (n == 0) return false;
  if (!forced) battle.item_animation(b, item);
  const int i = found[battle.random(n)];
  p.pp[i] = static_cast<uint8_t>(std::min(p.pp[i] + 10, mon::total_pp(*battle.data, p, i)));
  b.moves[i].pp = p.pp[i];
  // The move in use is a copy that is written back after it (use_move).
  if (b.exec_move.real_slot == i && b.exec_move.id == b.moves[i].id) b.exec_move.pp = p.pp[i];
  if (forced)
    battle.displayf("{1} restored its {2}'s PP.", b.this_name(), battle.move_name(p.moves[i]));
  else
    battle.displayf("{1}'s {2} restored its {3}'s PP!", b.this_name(), battle.item_name(item),
                    battle.move_name(p.moves[i]));
  return true;
}

bool item_stat_restore(uint32_t item, Battler& b, bool forced) {
  if (item != "WHITEHERB"_h) return false;
  if (!b.has_lowered_stat_stages()) return false;
  if (!forced) b.battle->item_animation(b, item);
  for (int& s : b.stages) s = std::max(s, 0);
  b.battle->displayf(forced ? "{1}'s status returned to normal!" : "{1} returned its status to normal using its {2}!",
                     b.this_name(), b.battle->item_name(item));
  return true;
}

bool item_on_hit_berry(uint32_t item, Battler& b, bool forced) {
  Battle& battle = *b.battle;
  switch (item) {
    case "ENIGMABERRY"_h:
      if (!b.can_heal() || (!forced && !b.can_consume_berry())) return false;
      return heal_item(b, item, forced, b.totalhp / 4, "{1} restored its health using its {2}!");
    case "KEEBERRY"_h:
    case "MARANGABERRY"_h: {
      const BStat s = item == "KEEBERRY"_h ? kDef : kSpDef;
      if (!forced && !b.can_consume_berry()) return false;
      if (!b.can_raise_stat_stage(s, &b)) return false;
      if (forced) return b.raise_stat_stage(s, 1, &b);
      battle.item_animation(b, item);
      return b.raise_stat_stage_by_cause(s, 1, &b, battle.item_name(item));
    }
    default: return false;
  }
}

bool item_terrain_stat_boost(Battler& b) {
  BStat s;
  Terrain t;
  switch (b.item) {
    case "ELECTRICSEED"_h: t = Terrain::Electric; s = kDef; break;
    case "GRASSYSEED"_h: t = Terrain::Grassy; s = kDef; break;
    case "MISTYSEED"_h: t = Terrain::Misty; s = kSpDef; break;
    case "PSYCHICSEED"_h: t = Terrain::Psychic; s = kSpDef; break;
    default: return false;
  }
  if (b.battle->terrain != t || !b.can_raise_stat_stage(s, &b)) return false;
  b.battle->item_animation(b, b.item);
  return b.raise_stat_stage_by_cause(s, 1, &b, b.item_name());
}

bool item_on_intimidated(Battler& b) {
  if (b.item != "ADRENALINEORB"_h || !b.can_raise_stat_stage(kSpeed, &b)) return false;
  b.battle->item_animation(b, b.item);
  return b.raise_stat_stage_by_cause(kSpeed, 1, &b, b.item_name());
}

int item_priority_bracket(Battler& b, int sub_pri) {
  switch (b.item) {
    case "CUSTAPBERRY"_h: return b.can_consume_pinch_berry() && sub_pri < 1 ? 1 : sub_pri;
    case "LAGGINGTAIL"_h: case "FULLINCENSE"_h: return sub_pri == 0 ? -1 : sub_pri;
    case "QUICKCLAW"_h: return sub_pri < 1 && b.battle->random(100) < 20 ? 1 : sub_pri;
    default: return sub_pri;
  }
}

void item_priority_use(Battler& b) {
  if (b.item != "CUSTAPBERRY"_h && b.item != "QUICKCLAW"_h) return;
  b.battle->displayf("{1}'s {2} let it move first!", b.this_name(), b.item_name());
  if (b.item == "CUSTAPBERRY"_h) b.consume_item();
}

void item_accuracy_user(AccuracyMods& mods, Battler& user, Battler& target, Move&, int) {
  if (user.item == "WIDELENS"_h) mods.accuracy_multiplier *= 1.1;
  if (user.item == "ZOOMLENS"_h) {
    const Choice::Kind k = user.battle->choices[target.index].kind;
    if ((k != Choice::UseMove && k != Choice::Shift) || target.moved_this_round()) mods.accuracy_multiplier *= 1.2;
  }
}

void item_accuracy_target(AccuracyMods& mods, Battler&, Battler& target, Move&, int) {
  if (target.item == "BRIGHTPOWDER"_h || target.item == "LAXINCENSE"_h) mods.accuracy_multiplier *= 0.9;
}

void item_damage_user(Battler& user, Battler& target, Move& m, DamageMults& mults, int, int type) {
  const TypeIds& t = user.battle->T;
  if (is(type, boosted_type(t, user.item))) {
    mults.base *= 1.2;
    return;
  }
  if (is(type, gem_type(t, user.item)) && (m.code < 0x106 || m.code > 0x108)) {  // pbBattleGem: not for pledge moves
    user.effects[GemConsumed] = static_cast<int32_t>(user.item);
    mults.base *= 1.5;
    return;
  }
  switch (user.item) {
    case "ADAMANTORB"_h:
      if (fusion_of(user, kDialga) && (is(type, t.DRAGON) || is(type, t.STEEL))) mults.base *= 1.2;
      break;
    case "GRISEOUSORB"_h:
      if (fusion_of(user, kGiratina) && (is(type, t.DRAGON) || is(type, t.GHOST))) mults.base *= 1.2;
      break;
    case "LUSTROUSORB"_h:
      if (fusion_of(user, kPalkia) && (is(type, t.DRAGON) || is(type, t.WATER))) mults.base *= 1.2;
      break;
    case "CHOICEBAND"_h: if (mv::physical(m)) mults.base *= 1.5; break;
    case "CHOICESPECS"_h: if (mv::special(m)) mults.base *= 1.5; break;
    case "MUSCLEBAND"_h: if (mv::physical(m)) mults.base *= 1.1; break;
    case "WISEGLASSES"_h: if (mv::special(m)) mults.base *= 1.1; break;
    case "DEEPSEATOOTH"_h:
      if (user.pokemon && user.pokemon->body == kClamperl && !user.pokemon->fused() && mv::special(m)) mults.attack *= 2;
      break;
    case "EXPERTBELT"_h: if (target.damage_state.type_mod > kNormalEffective) mults.final_ *= 1.2; break;
    case "LIFEORB"_h: if (!m.confusion) mults.final_ *= 1.3; break;
    case "LIGHTBALL"_h: if (fusion_of(user, kPikachu)) mults.attack *= 2; break;
    case "METRONOME"_h: mults.final_ *= 1 + 0.2 * std::min(user.effects[Metronome], int32_t{5}); break;
    case "SOULDEW"_h:  // SOUL_DEW_POWERS_UP_TYPES is gen 7+
      if ((fusion_of(user, kLatias) || fusion_of(user, kLatios)) && mv::special(m)) mults.attack *= 1.5;
      break;
    case "THICKCLUB"_h:
      if ((fusion_of(user, kCubone) || fusion_of(user, kMarowak)) && mv::physical(m)) mults.attack *= 2;
      break;
    default: break;
  }
}

void item_damage_target(Battler&, Battler& target, Move& m, DamageMults& mults, int, int type) {
  const TypeIds& t = target.battle->T;
  if (is(type, weakened_type(t, target.item))) {  // pbBattleTypeWeakingBerry
    const int tm = target.damage_state.type_mod;
    if (tm > 0 && tm < kNormalEffective && !is(type, t.NORMAL)) return;
    mults.final_ /= 2;
    target.damage_state.berry_weakened = true;
    target.battle->item_animation(target, target.item);
    return;
  }
  switch (target.item) {
    case "ASSAULTVEST"_h: if (mv::special(m)) mults.defense *= 1.5; break;
    case "DEEPSEASCALE"_h:
      if (target.pokemon && target.pokemon->body == kClamperl && !target.pokemon->fused() && mv::special(m))
        mults.defense *= 2;
      break;
    case "EVIOLITE"_h: {
      mon::Species s;
      if (target.pokemon && mon::compose(*target.battle->data, target.pokemon->body, target.pokemon->head, &s) &&
          mon::evolution_total(s) > 0)
        mults.defense *= 1.5;
      break;
    }
    case "METALPOWDER"_h:
      if (fusion_of(target, kDitto) && !target.effects[Transform]) mults.defense *= 1.5;
      break;
    case "SOULDEW"_h:
      if ((fusion_of(target, kLatias) || fusion_of(target, kLatios)) && mv::special(m)) mults.defense *= 1.5;
      break;
    default: break;
  }
}

int item_critical_user(Battler& user, Battler&, int c) {
  switch (user.item) {
    case "RAZORCLAW"_h: case "SCOPELENS"_h: return c + 1;
    case "LUCKYPUNCH"_h: return fusion_of(user, kChansey) ? c + 2 : c;
    case "STICK"_h: return fusion_of(user, kFarfetchd) ? c + 2 : c;
    default: return c;
  }
}

void item_target_on_hit(Battler& user, Battler& target, Move& m) {
  Battle& battle = *target.battle;
  const TypeIds& t = battle.T;
  switch (target.item) {
    case "ABSORBBULB"_h: boost_when_hit(target, m, t.WATER, kSpAtk); return;
    case "CELLBATTERY"_h: boost_when_hit(target, m, t.ELECTRIC, kAtk); return;
    case "LUMINOUSMOSS"_h: boost_when_hit(target, m, t.WATER, kSpDef); return;
    case "SNOWBALL"_h: boost_when_hit(target, m, t.ICE, kAtk); return;
    case "AIRBALLOON"_h:
      battle.displayf("{1}'s {2} popped!", target.this_name(), target.item_name());
      target.consume_item(false);
      return;
    case "ENIGMABERRY"_h:
      if (target.damage_state.substitute || target.damage_state.disguise || target.damage_state.type_mod <= kNormalEffective)
        return;
      if (item_on_hit_berry(target.item, target, false)) target.held_item_triggered(target.item);
      return;
    case "KEEBERRY"_h:
    case "MARANGABERRY"_h:
      if (target.item == "KEEBERRY"_h ? !mv::physical(m) : !mv::special(m)) return;
      if (item_on_hit_berry(target.item, target, false)) target.held_item_triggered(target.item);
      return;
    case "JABOCABERRY"_h:
    case "ROWAPBERRY"_h:
      if (!target.can_consume_berry()) return;
      if (target.item == "JABOCABERRY"_h ? !mv::physical(m) : !mv::special(m)) return;
      if (!user.takes_indirect_damage()) return;
      battle.item_animation(target, target.item);
      user.reduce_hp(user.totalhp / 8, false);
      battle.displayf("{1} consumed its {2} and hurt {3}!", target.this_name(), target.item_name(),
                      user.this_name(true));
      target.held_item_triggered(target.item);
      return;
    case "ROCKYHELMET"_h:
      if (!mv::contact(m, user) || !user.affected_by_contact_effect()) return;
      if (!user.takes_indirect_damage()) return;
      user.reduce_hp(user.totalhp / 6, false);
      battle.displayf("{1} was hurt by the {2}!", user.this_name(), target.item_name());
      return;
    case "STICKYBARB"_h:
      if (!mv::contact(m, user) || !user.affected_by_contact_effect()) return;
      if (user.fainted() || user.item) return;
      user.set_item(target.item);
      target.set_item(0);
      target.effects[Unburden] = 1;
      // Not kept after a wild battle: upstream means to, but its check never holds.
      battle.displayf("{1}'s {2} was transferred to {3}!", target.this_name(), user.item_name(), user.this_name(true));
      return;
    case "WEAKNESSPOLICY"_h: {
      if (target.damage_state.disguise || target.damage_state.type_mod <= kNormalEffective) return;
      if (!target.can_raise_stat_stage(kAtk, &target) && !target.can_raise_stat_stage(kSpAtk, &target)) return;
      battle.item_animation(target, target.item);
      for (BStat s : {kAtk, kSpAtk})
        if (target.can_raise_stat_stage(s, &target)) target.raise_stat_stage_by_cause(s, 2, &target, target.item_name());
      target.held_item_triggered(target.item);
      return;
    }
    default: return;
  }
}

void item_target_after_move(Battler& b, Battler& user, Move&, bool switched[]) {
  Battle& battle = *b.battle;
  if (b.item == "EJECTBUTTON"_h) {
    if (battle.all_fainted(b.index ^ 1) || !battle.can_choose_non_active(b.index)) return;
    battle.item_animation(b, b.item);
    battle.displayf("{1} is switched out with the {2}!", b.this_name(), b.item_name());
    b.consume_item(true);
    const int p = battle.replacement_index(b.index, false);
    if (p < 0) return;
    battle.recall_and_replace(b.index, p);
    battle.clear_choice(b.index);
    switched[b.index] = true;
  } else if (b.item == "REDCARD"_h) {
    if (user.fainted() || switched[user.index]) return;
    const int p = battle.replacement_index(user.index, true);
    if (p < 0) return;
    battle.item_animation(b, b.item);
    battle.displayf("{1} held up its {2} against {3}!", b.this_name(), b.item_name(), user.this_name(true));
    b.consume_item();
    battle.recall_and_replace(user.index, p, true);
    battle.displayf("{1} was dragged out!", user.this_name());
    battle.clear_choice(user.index);
    switched[user.index] = true;
  }
}

void item_user_after_move(Battler& user, TargetList& targets, Move& m, int num_hits) {
  Battle& battle = *user.battle;
  if (user.item == "LIFEORB"_h) {
    if (!user.takes_indirect_damage() || !mv::damaging_now(m, battle) || num_hits == 0) return;
    bool hit = false;
    for (int i = 0; i < targets.n; ++i)
      hit |= !targets.b[i]->damage_state.unaffected && !targets.b[i]->damage_state.substitute;
    if (!hit) return;
    user.reduce_hp(user.totalhp / 10);
    battle.displayf("{1} lost some of its HP!", user.this_name());
    user.item_hp_heal_check();
    if (user.fainted()) user.faint();
  } else if (user.item == "SHELLBELL"_h) {
    if (!user.can_heal()) return;
    int total = 0;
    for (int i = 0; i < targets.n; ++i) total += targets.b[i]->damage_state.total_hp_lost;
    if (total <= 0) return;
    user.recover_hp(total / 8);
    battle.displayf("{1} restored a little HP using its {2}!", user.this_name(), user.item_name());
  }
}

int item_exp_gain(uint32_t item, int exp) { return item == "LUCKYEGG"_h ? exp * 3 / 2 : -1; }

bool item_ev_gain(uint32_t item, int evs[mon::kStatCount]) {
  switch (item) {
    case "MACHOBRACE"_h:
      for (int k = 0; k < mon::kStatCount; ++k) evs[k] *= 2;
      return true;
    case "POWERANKLET"_h: evs[mon::kSpeed] += 4; return true;
    case "POWERBAND"_h: evs[mon::kSpDef] += 4; return true;
    case "POWERBELT"_h: evs[mon::kDef] += 4; return true;
    case "POWERBRACER"_h: evs[mon::kAtk] += 4; return true;
    case "POWERLENS"_h: evs[mon::kSpAtk] += 4; return true;
    case "POWERWEIGHT"_h: evs[mon::kHp] += 4; return true;
    default: return false;
  }
}

int item_weather_duration(const Battler& b, Weather w, int duration) {
  switch (b.item) {
    case "DAMPROCK"_h: return w == Weather::Rain ? 8 : duration;
    case "HEATROCK"_h: return w == Weather::Sun ? 8 : duration;
    case "ICYROCK"_h: return w == Weather::Hail ? 8 : duration;
    case "SMOOTHROCK"_h: return w == Weather::Sandstorm ? 8 : duration;
    default: return duration;
  }
}

int item_terrain_duration(const Battler& b, int duration) { return b.item == "TERRAINEXTENDER"_h ? 8 : duration; }

void item_eor_healing(Battler& b) {
  Battle& battle = *b.battle;
  const bool sludge = b.item == "BLACKSLUDGE"_h;
  if (b.item != "LEFTOVERS"_h && !sludge) return;
  if (!sludge || b.has_type(battle.T.POISON)) {
    if (!b.can_heal()) return;
    battle.item_animation(b, b.item);
    b.recover_hp(b.totalhp / 16);
    battle.displayf("{1} restored a little HP using its {2}!", b.this_name(), b.item_name());
  } else if (b.takes_indirect_damage()) {
    const int old = b.hp;
    battle.item_animation(b, b.item);
    b.reduce_hp(b.totalhp / 8);
    battle.displayf("{1} is hurt by its {2}!", b.this_name(), b.item_name());
    b.item_hp_heal_check();
    b.abilities_on_damage_taken(old);
    if (b.fainted()) b.faint();
  }
}

void item_eor_effect(Battler& b) {
  Battle& battle = *b.battle;
  char msg[kMsgBytes];
  switch (b.item) {
    case "FLAMEORB"_h:
      if (!b.can_burn(nullptr, false)) return;
      format(msg, sizeof msg, "{1} was burned by the {2}!", b.this_name(), b.item_name());
      b.burn(nullptr, msg);
      return;
    case "TOXICORB"_h:
      if (!b.can_poison(nullptr, false)) return;
      format(msg, sizeof msg, "{1} was badly poisoned by the {2}!", b.this_name(), b.item_name());
      b.poison(nullptr, msg, true);
      return;
    case "STICKYBARB"_h: {
      if (!b.takes_indirect_damage()) return;
      const int old = b.hp;
      b.reduce_hp(b.totalhp / 8, false);
      battle.displayf("{1} is hurt by its {2}!", b.this_name(), b.item_name());
      b.item_hp_heal_check();
      b.abilities_on_damage_taken(old);
      if (b.fainted()) b.faint();
      return;
    }
    default: return;
  }
}

void item_on_switch_in(Battler& b) {
  if (b.item == "AIRBALLOON"_h) b.battle->displayf("{1} floats in the air with its {2}!", b.this_name(), b.item_name());
}

bool item_certain_switching(const Battler& b) { return b.item == "SHEDSHELL"_h; }
bool item_run_from_battle(const Battler& b) { return b.item == "SMOKEBALL"_h; }

int natural_gift_type(const TypeIds& t, uint32_t berry) {
  switch (berry) {
    case "CHILANBERRY"_h: return t.NORMAL >= 0 ? t.NORMAL : t.NORMAL;
    case "CHERIBERRY"_h: case "BLUKBERRY"_h: case "WATMELBERRY"_h: case "OCCABERRY"_h: return t.FIRE >= 0 ? t.FIRE : t.NORMAL;
    case "CHESTOBERRY"_h: case "NANABBERRY"_h: case "DURINBERRY"_h: case "PASSHOBERRY"_h: return t.WATER >= 0 ? t.WATER : t.NORMAL;
    case "PECHABERRY"_h: case "WEPEARBERRY"_h: case "BELUEBERRY"_h: case "WACANBERRY"_h: return t.ELECTRIC >= 0 ? t.ELECTRIC : t.NORMAL;
    case "RAWSTBERRY"_h: case "PINAPBERRY"_h: case "RINDOBERRY"_h: case "LIECHIBERRY"_h: return t.GRASS >= 0 ? t.GRASS : t.NORMAL;
    case "ASPEARBERRY"_h: case "POMEGBERRY"_h: case "YACHEBERRY"_h: case "GANLONBERRY"_h: return t.ICE >= 0 ? t.ICE : t.NORMAL;
    case "LEPPABERRY"_h: case "KELPSYBERRY"_h: case "CHOPLEBERRY"_h: case "SALACBERRY"_h: return t.FIGHTING >= 0 ? t.FIGHTING : t.NORMAL;
    case "ORANBERRY"_h: case "QUALOTBERRY"_h: case "KEBIABERRY"_h: case "PETAYABERRY"_h: return t.POISON >= 0 ? t.POISON : t.NORMAL;
    case "PERSIMBERRY"_h: case "HONDEWBERRY"_h: case "SHUCABERRY"_h: case "APICOTBERRY"_h: return t.GROUND >= 0 ? t.GROUND : t.NORMAL;
    case "LUMBERRY"_h: case "GREPABERRY"_h: case "COBABERRY"_h: case "LANSATBERRY"_h: return t.FLYING >= 0 ? t.FLYING : t.NORMAL;
    case "SITRUSBERRY"_h: case "TAMATOBERRY"_h: case "PAYAPABERRY"_h: case "STARFBERRY"_h: return t.PSYCHIC >= 0 ? t.PSYCHIC : t.NORMAL;
    case "FIGYBERRY"_h: case "CORNNBERRY"_h: case "TANGABERRY"_h: case "ENIGMABERRY"_h: return t.BUG >= 0 ? t.BUG : t.NORMAL;
    case "WIKIBERRY"_h: case "MAGOSTBERRY"_h: case "CHARTIBERRY"_h: case "MICLEBERRY"_h: return t.ROCK >= 0 ? t.ROCK : t.NORMAL;
    case "MAGOBERRY"_h: case "RABUTABERRY"_h: case "KASIBBERRY"_h: case "CUSTAPBERRY"_h: return t.GHOST >= 0 ? t.GHOST : t.NORMAL;
    case "AGUAVBERRY"_h: case "NOMELBERRY"_h: case "HABANBERRY"_h: case "JABOCABERRY"_h: return t.DRAGON >= 0 ? t.DRAGON : t.NORMAL;
    case "IAPAPABERRY"_h: case "SPELONBERRY"_h: case "COLBURBERRY"_h: case "ROWAPBERRY"_h: case "MARANGABERRY"_h: return t.DARK >= 0 ? t.DARK : t.NORMAL;
    case "RAZZBERRY"_h: case "PAMTREBERRY"_h: case "BABIRIBERRY"_h: return t.STEEL >= 0 ? t.STEEL : t.NORMAL;
    case "ROSELIBERRY"_h: case "KEEBERRY"_h: return t.FAIRY >= 0 ? t.FAIRY : t.NORMAL;
    default: return t.NORMAL;
  }
}

int natural_gift_power(uint32_t berry) {
  switch (berry) {
    case "CHERIBERRY"_h: case "CHESTOBERRY"_h: case "PECHABERRY"_h: case "RAWSTBERRY"_h: case "ASPEARBERRY"_h:
    case "LEPPABERRY"_h: case "ORANBERRY"_h: case "PERSIMBERRY"_h: case "LUMBERRY"_h: case "SITRUSBERRY"_h:
    case "FIGYBERRY"_h: case "WIKIBERRY"_h: case "MAGOBERRY"_h: case "AGUAVBERRY"_h: case "IAPAPABERRY"_h:
    case "RAZZBERRY"_h: case "OCCABERRY"_h: case "PASSHOBERRY"_h: case "WACANBERRY"_h: case "RINDOBERRY"_h:
    case "YACHEBERRY"_h: case "CHOPLEBERRY"_h: case "KEBIABERRY"_h: case "SHUCABERRY"_h: case "COBABERRY"_h:
    case "PAYAPABERRY"_h: case "TANGABERRY"_h: case "CHARTIBERRY"_h: case "KASIBBERRY"_h: case "HABANBERRY"_h:
    case "COLBURBERRY"_h: case "BABIRIBERRY"_h: case "CHILANBERRY"_h: case "ROSELIBERRY"_h: return 60;
    case "BLUKBERRY"_h: case "NANABBERRY"_h: case "WEPEARBERRY"_h: case "PINAPBERRY"_h: case "POMEGBERRY"_h:
    case "KELPSYBERRY"_h: case "QUALOTBERRY"_h: case "HONDEWBERRY"_h: case "GREPABERRY"_h: case "TAMATOBERRY"_h:
    case "CORNNBERRY"_h: case "MAGOSTBERRY"_h: case "RABUTABERRY"_h: case "NOMELBERRY"_h: case "SPELONBERRY"_h:
    case "PAMTREBERRY"_h: return 70;
    case "WATMELBERRY"_h: case "DURINBERRY"_h: case "BELUEBERRY"_h: case "LIECHIBERRY"_h: case "GANLONBERRY"_h:
    case "SALACBERRY"_h: case "PETAYABERRY"_h: case "APICOTBERRY"_h: case "LANSATBERRY"_h: case "STARFBERRY"_h:
    case "ENIGMABERRY"_h: case "MICLEBERRY"_h: case "CUSTAPBERRY"_h: case "JABOCABERRY"_h: case "ROWAPBERRY"_h:
    case "KEEBERRY"_h: case "MARANGABERRY"_h: return 80;
    default: return 1;
  }
}

int fling_power(uint32_t item) {
  switch (item) {
    case "IRONBALL"_h: return 130;
    case "HARDSTONE"_h: case "RAREBONE"_h: case "ARMORFOSSIL"_h: case "CLAWFOSSIL"_h: case "COVERFOSSIL"_h:
    case "DOMEFOSSIL"_h: case "HELIXFOSSIL"_h: case "JAWFOSSIL"_h: case "OLDAMBER"_h: case "PLUMEFOSSIL"_h:
    case "ROOTFOSSIL"_h: case "SAILFOSSIL"_h: case "SKULLFOSSIL"_h: return 100;
    case "DEEPSEATOOTH"_h: case "GRIPCLAW"_h: case "THICKCLUB"_h: case "DRACOPLATE"_h: case "DREADPLATE"_h:
    case "EARTHPLATE"_h: case "FISTPLATE"_h: case "FLAMEPLATE"_h: case "ICICLEPLATE"_h: case "INSECTPLATE"_h:
    case "IRONPLATE"_h: case "MEADOWPLATE"_h: case "MINDPLATE"_h: case "PIXIEPLATE"_h: case "SKYPLATE"_h:
    case "SPLASHPLATE"_h: case "SPOOKYPLATE"_h: case "STONEPLATE"_h: case "TOXICPLATE"_h: case "ZAPPLATE"_h: return 90;
    case "ASSAULTVEST"_h: case "DAWNSTONE"_h: case "DUSKSTONE"_h: case "ELECTIRIZER"_h: case "MAGMARIZER"_h:
    case "ODDKEYSTONE"_h: case "OVALSTONE"_h: case "PROTECTOR"_h: case "QUICKCLAW"_h: case "RAZORCLAW"_h:
    case "SACHET"_h: case "SAFETYGOGGLES"_h: case "SHINYSTONE"_h: case "STICKYBARB"_h: case "WEAKNESSPOLICY"_h:
    case "WHIPPEDDREAM"_h: return 80;
    case "DRAGONFANG"_h: case "POISONBARB"_h: case "POWERANKLET"_h: case "POWERBAND"_h: case "POWERBELT"_h:
    case "POWERBRACER"_h: case "POWERLENS"_h: case "POWERWEIGHT"_h: case "BURNDRIVE"_h: case "CHILLDRIVE"_h:
    case "DOUSEDRIVE"_h: case "SHOCKDRIVE"_h: return 70;
    case "ADAMANTORB"_h: case "DAMPROCK"_h: case "GRISEOUSORB"_h: case "HEATROCK"_h: case "LUSTROUSORB"_h:
    case "MACHOBRACE"_h: case "ROCKYHELMET"_h: case "STICK"_h: case "TERRAINEXTENDER"_h: return 60;
    case "DUBIOUSDISC"_h: case "SHARPBEAK"_h: case "BUGMEMORY"_h: case "DARKMEMORY"_h: case "DRAGONMEMORY"_h:
    case "ELECTRICMEMORY"_h: case "FAIRYMEMORY"_h: case "FIGHTINGMEMORY"_h: case "FIREMEMORY"_h:
    case "FLYINGMEMORY"_h: case "GHOSTMEMORY"_h: case "GRASSMEMORY"_h: case "GROUNDMEMORY"_h: case "ICEMEMORY"_h:
    case "POISONMEMORY"_h: case "PSYCHICMEMORY"_h: case "ROCKMEMORY"_h: case "STEELMEMORY"_h: case "WATERMEMORY"_h: return 50;
    case "EVIOLITE"_h: case "ICYROCK"_h: case "LUCKYPUNCH"_h: return 40;
    case "ABSORBBULB"_h: case "ADRENALINEORB"_h: case "AMULETCOIN"_h: case "BINDINGBAND"_h: case "BLACKBELT"_h:
    case "BLACKGLASSES"_h: case "BLACKSLUDGE"_h: case "BOTTLECAP"_h: case "CELLBATTERY"_h: case "CHARCOAL"_h:
    case "CLEANSETAG"_h: case "DEEPSEASCALE"_h: case "DRAGONSCALE"_h: case "EJECTBUTTON"_h: case "ESCAPEROPE"_h:
    case "EXPSHARE"_h: case "FLAMEORB"_h: case "FLOATSTONE"_h: case "FLUFFYTAIL"_h: case "GOLDBOTTLECAP"_h:
    case "HEARTSCALE"_h: case "HONEY"_h: case "KINGSROCK"_h: case "LIFEORB"_h: case "LIGHTBALL"_h:
    case "LIGHTCLAY"_h: case "LUCKYEGG"_h: case "LUMINOUSMOSS"_h: case "MAGNET"_h: case "METALCOAT"_h:
    case "METRONOME"_h: case "MIRACLESEED"_h: case "MYSTICWATER"_h: case "NEVERMELTICE"_h: case "PASSORB"_h:
    case "POKEDOLL"_h: case "POKETOY"_h: case "PRISMSCALE"_h: case "PROTECTIVEPADS"_h: case "RAZORFANG"_h:
    case "SACREDASH"_h: case "SCOPELENS"_h: case "SHELLBELL"_h: case "SHOALSALT"_h: case "SHOALSHELL"_h:
    case "SMOKEBALL"_h: case "SNOWBALL"_h: case "SOULDEW"_h: case "SPELLTAG"_h: case "TOXICORB"_h:
    case "TWISTEDSPOON"_h: case "UPGRADE"_h: case "ANTIDOTE"_h: case "AWAKENING"_h: case "BERRYJUICE"_h:
    case "BIGMALASADA"_h: case "BLUEFLUTE"_h: case "BURNHEAL"_h: case "CASTELIACONE"_h: case "ELIXIR"_h:
    case "ENERGYPOWDER"_h: case "ENERGYROOT"_h: case "ETHER"_h: case "FRESHWATER"_h: case "FULLHEAL"_h:
    case "FULLRESTORE"_h: case "HEALPOWDER"_h: case "HYPERPOTION"_h: case "ICEHEAL"_h: case "LAVACOOKIE"_h:
    case "LEMONADE"_h: case "LUMIOSEGALETTE"_h: case "MAXELIXIR"_h: case "MAXETHER"_h: case "MAXPOTION"_h:
    case "MAXREVIVE"_h: case "MOOMOOMILK"_h: case "OLDGATEAU"_h: case "PARALYZEHEAL"_h: case "PARLYZHEAL"_h:
    case "PEWTERCRUNCHIES"_h: case "POTION"_h: case "RAGECANDYBAR"_h: case "REDFLUTE"_h: case "REVIVALHERB"_h:
    case "REVIVE"_h: case "SHALOURSABLE"_h: case "SODAPOP"_h: case "SUPERPOTION"_h: case "SWEETHEART"_h:
    case "YELLOWFLUTE"_h: case "XACCURACY"_h: case "XACCURACY2"_h: case "XACCURACY3"_h: case "XACCURACY6"_h:
    case "XATTACK"_h: case "XATTACK2"_h: case "XATTACK3"_h: case "XATTACK6"_h: case "XDEFEND"_h: case "XDEFEND2"_h:
    case "XDEFEND3"_h: case "XDEFEND6"_h: case "XDEFENSE"_h: case "XDEFENSE2"_h: case "XDEFENSE3"_h:
    case "XDEFENSE6"_h: case "XSPATK"_h: case "XSPATK2"_h: case "XSPATK3"_h: case "XSPATK6"_h: case "XSPECIAL"_h:
    case "XSPECIAL2"_h: case "XSPECIAL3"_h: case "XSPECIAL6"_h: case "XSPDEF"_h: case "XSPDEF2"_h: case "XSPDEF3"_h:
    case "XSPDEF6"_h: case "XSPEED"_h: case "XSPEED2"_h: case "XSPEED3"_h: case "XSPEED6"_h: case "DIREHIT"_h:
    case "DIREHIT2"_h: case "DIREHIT3"_h: case "ABILITYURGE"_h: case "GUARDSPEC"_h: case "ITEMDROP"_h:
    case "ITEMURGE"_h: case "RESETURGE"_h: case "CALCIUM"_h: case "CARBOS"_h: case "HPUP"_h: case "IRON"_h:
    case "PPUP"_h: case "PPMAX"_h: case "PROTEIN"_h: case "ZINC"_h: case "RARECANDY"_h: case "EVERSTONE"_h:
    case "FIRESTONE"_h: case "ICESTONE"_h: case "LEAFSTONE"_h: case "MOONSTONE"_h: case "SUNSTONE"_h:
    case "THUNDERSTONE"_h: case "WATERSTONE"_h: case "MAXREPEL"_h: case "REPEL"_h: case "SUPERREPEL"_h:
    case "AMAZEMULCH"_h: case "BOOSTMULCH"_h: case "DAMPMULCH"_h: case "GOOEYMULCH"_h: case "GROWTHMULCH"_h:
    case "RICHMULCH"_h: case "STABLEMULCH"_h: case "SURPRISEMULCH"_h: case "BLUESHARD"_h: case "GREENSHARD"_h:
    case "REDSHARD"_h: case "YELLOWSHARD"_h: case "BALMMUSHROOM"_h: case "BIGMUSHROOM"_h: case "BIGNUGGET"_h:
    case "BIGPEARL"_h: case "COMETSHARD"_h: case "NUGGET"_h: case "PEARL"_h: case "PEARLSTRING"_h:
    case "RELICBAND"_h: case "RELICCOPPER"_h: case "RELICCROWN"_h: case "RELICGOLD"_h: case "RELICSILVER"_h:
    case "RELICSTATUE"_h: case "RELICVASE"_h: case "STARDUST"_h: case "STARPIECE"_h: case "STRANGESOUVENIR"_h:
    case "TINYMUSHROOM"_h: return 30;
    case "CLEVERWING"_h: case "GENIUSWING"_h: case "HEALTHWING"_h: case "MUSCLEWING"_h: case "PRETTYWING"_h:
    case "RESISTWING"_h: case "SWIFTWING"_h: return 20;
    case "AIRBALLOON"_h: case "BIGROOT"_h: case "BRIGHTPOWDER"_h: case "CHOICEBAND"_h: case "CHOICESCARF"_h:
    case "CHOICESPECS"_h: case "DESTINYKNOT"_h: case "DISCOUNTCOUPON"_h: case "EXPERTBELT"_h: case "FOCUSBAND"_h:
    case "FOCUSSASH"_h: case "LAGGINGTAIL"_h: case "LEFTOVERS"_h: case "MENTALHERB"_h: case "METALPOWDER"_h:
    case "MUSCLEBAND"_h: case "POWERHERB"_h: case "QUICKPOWDER"_h: case "REAPERCLOTH"_h: case "REDCARD"_h:
    case "RINGTARGET"_h: case "SHEDSHELL"_h: case "SILKSCARF"_h: case "SILVERPOWDER"_h: case "SMOOTHROCK"_h:
    case "SOFTSAND"_h: case "SOOTHEBELL"_h: case "WHITEHERB"_h: case "WIDELENS"_h: case "WISEGLASSES"_h:
    case "ZOOMLENS"_h: case "ELECTRICSEED"_h: case "GRASSYSEED"_h: case "MISTYSEED"_h: case "PSYCHICSEED"_h:
    case "PINKNECTAR"_h: case "PURPLENECTAR"_h: case "REDNECTAR"_h: case "YELLOWNECTAR"_h: case "FULLINCENSE"_h:
    case "LAXINCENSE"_h: case "LUCKINCENSE"_h: case "ODDINCENSE"_h: case "PUREINCENSE"_h: case "ROCKINCENSE"_h:
    case "ROSEINCENSE"_h: case "SEAINCENSE"_h: case "WAVEINCENSE"_h: case "BLUESCARF"_h: case "GREENSCARF"_h:
    case "PINKSCARF"_h: case "REDSCARF"_h: case "YELLOWSCARF"_h: return 10;
    default: return 0;
  }
}

}  // namespace pif::battle
