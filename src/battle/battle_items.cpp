// Items used from the Bag in battle, by the player or by a trainer:
// ItemHandlers CanUseInBattle, BattleUseOnPokemon, BattleUseOnBattler and
// UseInBattle (013_Items/003_Item_BattleEffects). Poké Balls are capture.cpp's.
#include "battle/battle.h"
#include "battle/battle_items.h"
#include "core/symbol.h"

namespace pif::battle {

namespace {
enum class Kind : uint8_t {
  Hp, HpQuarter, HpFull, Cure, FullHeal, FullRestore, Revive, MaxRevive, Pp, PpAll, Meal,  // on a party member
  Flute, Confusion, Stat, DireHit,                                                   // on the Pokémon in battle
  GuardSpec, Escape, PokeFlute,                                                      // used directly
};

struct Entry {
  uint32_t hash;
  Kind kind;
  int16_t amount = 0;  // HP, PP, the cured status, the stat or Dire Hit's level
  int8_t stages = 1;   // Stat
  mon::Happy happy = mon::Happy::None;
  bool keep = false;   // stays in the Bag
  bool sound = false;  // Soundproof stops it
};

constexpr int S(Status s) { return static_cast<int>(s); }
constexpr mon::Happy kBattle = mon::Happy::BattleItem;

// In the order the Bag lists them.
constexpr Entry kItems[] = {
    {"POTION"_h, Kind::Hp, 20},
    {"SUPERPOTION"_h, Kind::Hp, 50},
    {"HYPERPOTION"_h, Kind::Hp, 200},
    {"MAXPOTION"_h, Kind::HpFull},
    {"FULLRESTORE"_h, Kind::FullRestore},
    {"FRESHWATER"_h, Kind::Hp, 50},
    {"SODAPOP"_h, Kind::Hp, 60},
    {"LEMONADE"_h, Kind::Hp, 80},
    {"MOOMOOMILK"_h, Kind::Hp, 100},
    {"BERRYJUICE"_h, Kind::Hp, 20},
    {"SWEETHEART"_h, Kind::Hp, 20},
    {"RAGECANDYBAR"_h, Kind::Hp, 20},
    {"ORANBERRY"_h, Kind::Hp, 10},
    {"SITRUSBERRY"_h, Kind::HpQuarter},
    {"ENERGYPOWDER"_h, Kind::Hp, 50, 0, mon::Happy::Powder},
    {"ENERGYROOT"_h, Kind::Hp, 200, 0, mon::Happy::EnergyRoot},
    {"BANANA"_h, Kind::Meal, 30},
    {"GOLDENBANANA"_h, Kind::Meal, 50, 0, mon::Happy::None, true},
    {"COFFEE"_h, Kind::Meal, 50},
    {"ROCKETMEAL"_h, Kind::Meal, 100},
    {"FANCYMEAL"_h, Kind::Meal, 100},
    {"POISONMUSHROOM"_h, Kind::Hp, 10},
    {"REVIVE"_h, Kind::Revive},
    {"MAXREVIVE"_h, Kind::MaxRevive},
    {"REVIVALHERB"_h, Kind::MaxRevive, 0, 0, mon::Happy::RevivalHerb},
    {"ETHER"_h, Kind::Pp, 10},
    {"LEPPABERRY"_h, Kind::Pp, 10},
    {"MAXETHER"_h, Kind::Pp, 999},
    {"ELIXIR"_h, Kind::PpAll, 10},
    {"MAXELIXIR"_h, Kind::PpAll, 999},
    {"ANTIDOTE"_h, Kind::Cure, S(Status::Poison)},
    {"PECHABERRY"_h, Kind::Cure, S(Status::Poison)},
    {"PARALYZEHEAL"_h, Kind::Cure, S(Status::Paralysis)},
    {"PARLYZHEAL"_h, Kind::Cure, S(Status::Paralysis)},
    {"CHERIBERRY"_h, Kind::Cure, S(Status::Paralysis)},
    {"AWAKENING"_h, Kind::Cure, S(Status::Sleep)},
    {"CHESTOBERRY"_h, Kind::Cure, S(Status::Sleep)},
    {"BLUEFLUTE"_h, Kind::Cure, S(Status::Sleep), 0, mon::Happy::None, true, true},
    {"BURNHEAL"_h, Kind::Cure, S(Status::Burn)},
    {"RAWSTBERRY"_h, Kind::Cure, S(Status::Burn)},
    {"ICEHEAL"_h, Kind::Cure, S(Status::Frozen)},
    {"ASPEARBERRY"_h, Kind::Cure, S(Status::Frozen)},
    {"FULLHEAL"_h, Kind::FullHeal},
    {"LAVACOOKIE"_h, Kind::FullHeal},
    {"OLDGATEAU"_h, Kind::FullHeal},
    {"CASTELIACONE"_h, Kind::FullHeal},
    {"LUMIOSEGALETTE"_h, Kind::FullHeal},
    {"SHALOURSABLE"_h, Kind::FullHeal},
    {"BIGMALASADA"_h, Kind::FullHeal},
    {"LUMBERRY"_h, Kind::FullHeal},
    {"HEALPOWDER"_h, Kind::FullHeal, 0, 0, mon::Happy::Powder},
    {"PERSIMBERRY"_h, Kind::Confusion},
    {"YELLOWFLUTE"_h, Kind::Confusion, 0, 0, mon::Happy::None, true, true},
    {"REDFLUTE"_h, Kind::Flute, 0, 0, mon::Happy::None, true, true},
    {"POKEFLUTE"_h, Kind::PokeFlute, 0, 0, mon::Happy::None, true},
    {"XATTACK"_h, Kind::Stat, kAtk, 1, kBattle},
    {"XATTACK2"_h, Kind::Stat, kAtk, 2, kBattle},
    {"XATTACK3"_h, Kind::Stat, kAtk, 3, kBattle},
    {"XATTACK6"_h, Kind::Stat, kAtk, 6, kBattle},
    {"XDEFENSE"_h, Kind::Stat, kDef, 1, kBattle},
    {"XDEFENSE2"_h, Kind::Stat, kDef, 2, kBattle},
    {"XDEFENSE3"_h, Kind::Stat, kDef, 3, kBattle},
    {"XDEFENSE6"_h, Kind::Stat, kDef, 6, kBattle},
    {"XSPATK"_h, Kind::Stat, kSpAtk, 1, kBattle},
    {"XSPATK2"_h, Kind::Stat, kSpAtk, 2, kBattle},
    {"XSPATK3"_h, Kind::Stat, kSpAtk, 3, kBattle},
    {"XSPATK6"_h, Kind::Stat, kSpAtk, 6, kBattle},
    {"XSPDEF"_h, Kind::Stat, kSpDef, 1, kBattle},
    {"XSPDEF2"_h, Kind::Stat, kSpDef, 2, kBattle},
    {"XSPDEF3"_h, Kind::Stat, kSpDef, 3, kBattle},
    {"XSPDEF6"_h, Kind::Stat, kSpDef, 6, kBattle},
    {"XSPEED"_h, Kind::Stat, kSpeed, 1, kBattle},
    {"XSPEED2"_h, Kind::Stat, kSpeed, 2, kBattle},
    {"XSPEED3"_h, Kind::Stat, kSpeed, 3, kBattle},
    {"XSPEED6"_h, Kind::Stat, kSpeed, 6, kBattle},
    {"XACCURACY"_h, Kind::Stat, kAccuracy, 1, kBattle},
    {"XACCURACY2"_h, Kind::Stat, kAccuracy, 2, kBattle},
    {"XACCURACY3"_h, Kind::Stat, kAccuracy, 3, kBattle},
    {"XACCURACY6"_h, Kind::Stat, kAccuracy, 6, kBattle},
    {"DIREHIT"_h, Kind::DireHit, 1, 2, kBattle},  // amount: the level that makes it useless, stages: the new one
    {"DIREHIT2"_h, Kind::DireHit, 2, 2, kBattle},
    {"DIREHIT3"_h, Kind::DireHit, 3, 3, kBattle},
    {"GUARDSPEC"_h, Kind::GuardSpec, 0, 0, kBattle},
    {"POKEDOLL"_h, Kind::Escape},
    {"FLUFFYTAIL"_h, Kind::Escape},
    {"POKETOY"_h, Kind::Escape},
};
constexpr int kItemCount = static_cast<int>(sizeof kItems / sizeof kItems[0]);

const Entry* find(uint32_t item) {
  for (const Entry& e : kItems)
    if (e.hash == item) return &e;
  return nullptr;
}

const char* cured_text(int status) {
  switch (static_cast<Status>(status)) {
    case Status::Sleep: return "{1} woke up.";
    case Status::Poison: return "{1} was cured of its poisoning.";
    case Status::Burn: return "{1}'s burn was healed.";
    case Status::Paralysis: return "{1} was cured of paralysis.";
    default: return "{1} was thawed out.";
  }
}

// pbBattleRestorePP: true if any PP came back.
bool restore_pp(const MonData& data, Pokemon& p, Battler* b, int slot, int amount, bool dry_run) {
  if (slot < 0 || slot >= mon::kMaxMoves || p.moves[slot] == kNone16) return false;
  const int total = mon::total_pp(data, p, slot);
  if (total <= 0 || p.pp[slot] >= total) return false;
  if (dry_run) return true;
  const int pp = p.pp[slot] + amount;
  p.pp[slot] = static_cast<uint8_t>(pp > total ? total : pp);
  if (b && !b->effects[Transform] && slot < b->move_count && b->moves[slot].id == p.moves[slot])
    b->set_pp(b->moves[slot], p.pp[slot]);
  return true;
}
}  // namespace

int battle_item_count() { return kItemCount; }
uint32_t battle_item_at(int i) { return i >= 0 && i < kItemCount ? kItems[i].hash : 0; }

ItemTarget battle_item_target(uint32_t item) {
  const Entry* e = find(item);
  if (!e) return ItemTarget::None;
  if (e->kind == Kind::Pp) return ItemTarget::Move;
  if (e->kind <= Kind::Meal) return ItemTarget::Pokemon;
  return e->kind <= Kind::DireHit ? ItemTarget::Battler : ItemTarget::Direct;
}

ItemPocket battle_item_pocket(uint32_t item) {
  const Entry* e = find(item);
  if (!e) return ItemPocket::Balls;
  switch (e->kind) {
    case Kind::Cure: case Kind::FullHeal: case Kind::Flute: case Kind::Confusion: case Kind::PokeFlute:
      return ItemPocket::Status;
    case Kind::Stat: case Kind::DireHit: case Kind::GuardSpec: case Kind::Escape: return ItemPocket::Battle;
    default: return ItemPocket::Medicine;
  }
}

bool battle_item_kept(uint32_t item) {
  const Entry* e = find(item);
  return e && e->keep;
}

// pbCanUseItemOnPokemon? and ItemHandlers.triggerCanUseInBattle
bool Battle::can_use_item(uint32_t item, int idx, int party_index, int move, bool show) {
  auto no = [&](const char* why = "It won't have any effect.") {
    if (show) display(why);
    return false;
  };
  const Entry* e = find(item);
  if (!e) return false;
  if (battle_item_target(item) == ItemTarget::Direct) {
    switch (e->kind) {
      case Kind::GuardSpec: return side_effects[battlers[idx].own_side()][Mist] > 0 ? no() : true;
      case Kind::Escape:
        if (!wild_battle()) return no("Oak's words echoed... There's a time and place for everything! But not now.");
        return can_run_flag ? true : no("You can't escape!");
      default:
        for (Battler& b : battlers)
          if (!b.fainted() && b.status == Status::Sleep && !b.has_active_ability("SOUNDPROOF"_h)) return true;
        return no();
    }
  }
  if (party_index < 0 || party_index >= party_size(idx)) return false;
  Pokemon& p = party_of(idx)[party_index];
  if (p.egg()) return no();
  Battler* b = find_battler(party_index, idx);
  if (b && b->effects[Embargo] > 0) {
    if (show) displayf("Embargo's effect prevents the item's use on {1}!", b->this_name(true));
    return false;
  }
  if (e->sound && b && b->has_active_ability("SOUNDPROOF"_h)) return no();
  const bool ok = able(p);
  auto no_healing_here = [&] { return no("Your challenge options prevent healing!"); };
  const int total = p.stats[mon::kHp];
  switch (e->kind) {
    case Kind::Hp: case Kind::HpQuarter: case Kind::HpFull:
      if (!ok || p.hp == total) return no();
      return no_healing ? no_healing_here() : true;
    case Kind::Cure: return ok && S(p.status) == e->amount ? true : no();
    case Kind::FullHeal: return ok && (p.status != Status::None || (b && b->effects[Confusion])) ? true : no();
    case Kind::FullRestore:
      if (!ok || (p.hp == total && p.status == Status::None && !(b && b->effects[Confusion]))) return no();
      return no_healing ? no_healing_here() : true;
    case Kind::Revive: case Kind::MaxRevive:
      if (ok) return no();
      return no_reviving ? no("Your challenge options prevent you from reviving fainted Pokémon!") : true;
    case Kind::Pp: return ok && restore_pp(*data, p, b, move, 0, true) ? true : no();
    case Kind::PpAll:
      for (int i = 0; ok && i < mon::kMaxMoves; ++i)
        if (restore_pp(*data, p, b, i, 0, true)) return true;
      return no();
    case Kind::Meal: return no_healing ? no_healing_here() : true;  // the game has no other check for these
    case Kind::Flute: return b && b->effects[Attract] >= 0 ? true : no();
    case Kind::Confusion: return b && b->effects[Confusion] ? true : no();
    case Kind::Stat: return b && b->can_raise_stat_stage(static_cast<BStat>(e->amount), b) ? true : no();
    case Kind::DireHit: return b && b->effects[FocusEnergy] < e->amount ? true : no();
    default: return false;
  }
}

// pbUseItemOnPokemon, pbUseItemOnBattler and pbUseItemInBattle
void Battle::use_item(Battler& user, Choice& ch) {
  const uint32_t item = ch.item;
  const Entry* e = find(item);
  if (!e) return;
  const char* name = item_name(item);
  const char c = static_cast<char>(*name | 0x20);
  const bool vowel = c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
  displayf(vowel ? "{1} used an {2}." : "{1} used a {2}.", owner_name(user.index), name);
  const ItemTarget target = battle_item_target(item);
  Battler* b = target == ItemTarget::Direct ? &user : find_battler(ch.index, user.index);
  if (target == ItemTarget::Battler && !b) {
    display("But it's not where this item can be used!");
    return return_unused_item(user.index);
  }
  if (!can_use_item(item, user.index, ch.index, ch.target, false)) {
    display("But it had no effect!");
    return return_unused_item(user.index);
  }
  ch.item = 0;
  Pokemon& p = target == ItemTarget::Direct ? *user.pokemon : party_of(user.index)[ch.index];
  const char* who = b ? b->this_name() : mon_name(p);
  auto heal_status = [&] {
    if (b) {
      b->cure_status(false);
    } else {
      p.status = Status::None;
      p.status_count = 0;
    }
  };
  auto heal_hp = [&](int amount) {
    int gain = 0;
    if (b) {
      gain = b->recover_hp(amount);
    } else {
      const int room = p.stats[mon::kHp] - p.hp;
      gain = amount < room ? amount : room;
      p.hp = static_cast<uint16_t>(p.hp + gain);
    }
    if (gain > 0) displayf("{1}'s HP was restored.", who);
  };
  const int total = p.stats[mon::kHp];
  switch (e->kind) {
    case Kind::Meal:
      if (item == "COFFEE"_h && b) b->raise_stat_stage(kSpeed, 1, b);
      heal_hp(e->amount);
      break;
    case Kind::Hp:
      if (item == "POISONMUSHROOM"_h && p.status != Status::Poison) {
        p.status = Status::Poison;
        displayf("{1} was poisoned from eating the mushroom.", mon_name(p));
      }
      heal_hp(e->amount);
      break;
    case Kind::HpQuarter: heal_hp(total / 4); break;
    case Kind::HpFull: heal_hp(total - p.hp); break;
    case Kind::Cure:
      heal_status();
      displayf(cured_text(e->amount), who);
      break;
    case Kind::FullHeal: case Kind::FullRestore:
      heal_status();
      if (b) b->cure_confusion();
      if (e->kind == Kind::FullRestore && p.hp < total) heal_hp(total);
      else displayf("{1} became healthy.", who);
      break;
    case Kind::Revive: case Kind::MaxRevive:
      p.hp = static_cast<uint16_t>(e->kind == Kind::MaxRevive ? total : total / 2 > 0 ? total / 2 : 1);
      p.status = Status::None;
      p.status_count = 0;
      displayf("{1} recovered from fainting!", mon_name(p));
      break;
    case Kind::Pp:
      restore_pp(*data, p, b, ch.target, e->amount, false);
      display("PP was restored.");
      break;
    case Kind::PpAll:
      for (int i = 0; i < mon::kMaxMoves; ++i) restore_pp(*data, p, b, i, e->amount, false);
      display("PP was restored.");
      break;
    case Kind::Flute:
      b->effects[Attract] = -1;
      displayf("{1} got over its infatuation.", who);
      break;
    case Kind::Confusion:
      b->cure_confusion();
      displayf("{1} snapped out of its confusion.", who);
      break;
    case Kind::Stat: b->raise_stat_stage(static_cast<BStat>(e->amount), e->stages, b); break;
    case Kind::DireHit:
      b->effects[FocusEnergy] = e->stages;
      displayf("{1} is getting pumped!", who);
      break;
    case Kind::GuardSpec:
      side_effects[user.own_side()][Mist] = 5;
      displayf("{1} became shrouded in mist!", user.team_name());
      break;
    case Kind::Escape:
      decision = 3;
      display(item == "POKEDOLL"_h ? "Got away safely!" : "You got away safely!");
      break;
    case Kind::PokeFlute:
      for (Battler& o : battlers)
        if (!o.fainted() && o.status == Status::Sleep && !o.has_active_ability("SOUNDPROOF"_h)) o.cure_status(false);
      display("All Pokémon were roused by the tune!");
      break;
  }
  if (e->happy != mon::Happy::None) mon::change_happiness(data, &p, e->happy, map_id);
  scene->refresh();
}

// pbEnemyItemToUse. Upstream also rates status medicine and X items, but only
// ever picks from the ones that heal HP.
bool Battle::enemy_use_item(int idx) {
  if ((!internal_battle && !items_forced) || !opposes(idx)) return false;
  uint32_t* const foe_items = this->foe_items[owner_index(idx)];
  int& foe_item_count = this->foe_item_count[owner_index(idx)];
  if (foe_item_count == 0) return false;
  Battler& b = battlers[idx];
  const int lost = b.totalhp - b.hp;
  const bool ill = b.status != Status::None || b.effects[Confusion] > 0;
  struct Pick {
    uint32_t item;
    int priority, hp;
  } picks[kMaxFoeItems];
  int n = 0;
  for (int i = 0; i < foe_item_count; ++i) {
    const uint32_t item = foe_items[i];
    const Entry* e = find(item);
    if (!e || item == "POISONMUSHROOM"_h || !can_use_item(item, idx, b.pokemon_index, -1, false)) continue;
    int quantity = 0;
    for (int k = 0; k < foe_item_count; ++k) quantity += foe_items[k] == item;
    Pick p{item, 5, e->amount};
    if (e->kind == Kind::FullRestore) {
      if (lost < b.totalhp / 4 && !ill) continue;
      p.priority = b.hp <= b.totalhp / 2 && ill ? 3 : 7;
      if (quantity <= 2) p.priority += 5;
      p.hp = b.totalhp;
    } else if (e->kind == Kind::Hp || e->kind == Kind::HpQuarter || e->kind == Kind::HpFull) {
      if (quantity <= 2) p.priority += 3;
      if (e->kind == Kind::HpQuarter) p.hp = b.totalhp / 4;
      if (e->kind == Kind::HpFull) p.hp = 999;
    } else {
      continue;
    }
    picks[n++] = p;
  }
  if (n == 0 || !(b.hp <= b.totalhp / 4 || (b.hp <= b.totalhp / 2 && random(100) < 30))) return false;
  for (int i = 1; i < n; ++i)  // by priority, then by HP
    for (int k = i; k > 0; --k) {
      const Pick &x = picks[k - 1], &y = picks[k];
      if (x.priority < y.priority || (x.priority == y.priority && x.hp <= y.hp)) break;
      const Pick t = picks[k - 1];
      picks[k - 1] = picks[k];
      picks[k] = t;
    }
  int pick = n - 1;
  for (int i = n - 1; i >= 0; --i)
    if (picks[i].hp >= lost) pick = i;
  choices[idx] = Choice{Choice::UseItem, b.pokemon_index, nullptr, -1, 0, picks[pick].item};
  for (int i = 0; i < foe_item_count; ++i)
    if (foe_items[i] == picks[pick].item) {
      for (int k = i + 1; k < foe_item_count; ++k) foe_items[k - 1] = foe_items[k];
      --foe_item_count;
      break;
    }
  return true;
}

}  // namespace pif::battle
