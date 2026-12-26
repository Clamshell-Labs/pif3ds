#include "mon/medicine.h"

#include <cstdio>

#include "core/symbol.h"

namespace pif::mon {

namespace {
enum class Kind : uint8_t { Hp, HpQuarter, HpFull, Cure, FullHeal, FullRestore, Revive, MaxRevive,
                             PoisonHp, Pp, PpAll, PpUp, Ev, EvBerry };

struct Entry {
  uint32_t hash;
  Kind kind;
  int16_t amount;  // HP for Hp; the cured status for Cure; PP; PP Ups; the stat for Ev and EvBerry
  const char* cured;
  Happy happy = Happy::None;
};

constexpr int S(Status s) { return static_cast<int>(s); }

constexpr Entry kTable[] = {
    {symbol_hash("POTION"), Kind::Hp, 20, nullptr},
    {symbol_hash("SUPERPOTION"), Kind::Hp, 50, nullptr},
    {symbol_hash("HYPERPOTION"), Kind::Hp, 200, nullptr},
    {symbol_hash("MAXPOTION"), Kind::HpFull, 0, nullptr},
    {symbol_hash("FRESHWATER"), Kind::Hp, 50, nullptr},
    {symbol_hash("SODAPOP"), Kind::Hp, 60, nullptr},
    {symbol_hash("LEMONADE"), Kind::Hp, 80, nullptr},
    {symbol_hash("MOOMOOMILK"), Kind::Hp, 100, nullptr},
    {symbol_hash("ORANBERRY"), Kind::Hp, 10, nullptr},
    {symbol_hash("SITRUSBERRY"), Kind::HpQuarter, 0, nullptr},
    {symbol_hash("AWAKENING"), Kind::Cure, S(Status::Sleep), "%s woke up."},
    {symbol_hash("CHESTOBERRY"), Kind::Cure, S(Status::Sleep), "%s woke up."},
    {symbol_hash("BLUEFLUTE"), Kind::Cure, S(Status::Sleep), "%s woke up."},
    {symbol_hash("POKEFLUTE"), Kind::Cure, S(Status::Sleep), "%s woke up."},
    {symbol_hash("ANTIDOTE"), Kind::Cure, S(Status::Poison), "%s was cured of its poisoning."},
    {symbol_hash("PECHABERRY"), Kind::Cure, S(Status::Poison), "%s was cured of its poisoning."},
    {symbol_hash("BURNHEAL"), Kind::Cure, S(Status::Burn), "%s's burn was healed."},
    {symbol_hash("RAWSTBERRY"), Kind::Cure, S(Status::Burn), "%s's burn was healed."},
    {symbol_hash("PARALYZEHEAL"), Kind::Cure, S(Status::Paralysis), "%s was cured of paralysis."},
    {symbol_hash("PARLYZHEAL"), Kind::Cure, S(Status::Paralysis), "%s was cured of paralysis."},
    {symbol_hash("CHERIBERRY"), Kind::Cure, S(Status::Paralysis), "%s was cured of paralysis."},
    {symbol_hash("ICEHEAL"), Kind::Cure, S(Status::Frozen), "%s was thawed out."},
    {symbol_hash("ASPEARBERRY"), Kind::Cure, S(Status::Frozen), "%s was thawed out."},
    {symbol_hash("FULLHEAL"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("LAVACOOKIE"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("OLDGATEAU"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("CASTELIACONE"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("LUMIOSEGALETTE"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("SHALOURSABLE"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("BIGMALASADA"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("LUMBERRY"), Kind::FullHeal, 0, nullptr},
    {symbol_hash("FULLRESTORE"), Kind::FullRestore, 0, nullptr},
    {symbol_hash("REVIVE"), Kind::Revive, 0, nullptr},
    {symbol_hash("MAXREVIVE"), Kind::MaxRevive, 0, nullptr},
    {symbol_hash("TINYMUSHROOM"), Kind::Hp, 10, nullptr},
    {symbol_hash("BIGMUSHROOM"), Kind::Hp, 10, nullptr},
    {symbol_hash("BALMMUSHROOM"), Kind::Hp, 999, nullptr},
    {symbol_hash("BANANA"), Kind::Hp, 30, nullptr},
    {symbol_hash("COFFEE"), Kind::Hp, 50, nullptr},
    {symbol_hash("ROCKETMEAL"), Kind::Hp, 100, nullptr},
    {symbol_hash("FANCYMEAL"), Kind::Hp, 100, nullptr},
    {symbol_hash("BERRYJUICE"), Kind::Hp, 20, nullptr},
    {symbol_hash("SWEETHEART"), Kind::Hp, 20, nullptr},
    {symbol_hash("POISONMUSHROOM"), Kind::PoisonHp, 10, nullptr},
    {symbol_hash("ENERGYPOWDER"), Kind::Hp, 50, nullptr, Happy::Powder},
    {symbol_hash("ENERGYROOT"), Kind::Hp, 200, nullptr, Happy::EnergyRoot},
    {symbol_hash("HEALPOWDER"), Kind::FullHeal, 0, nullptr, Happy::Powder},
    {symbol_hash("REVIVALHERB"), Kind::MaxRevive, 0, nullptr, Happy::RevivalHerb},
    {symbol_hash("ETHER"), Kind::Pp, 10, nullptr},
    {symbol_hash("LEPPABERRY"), Kind::Pp, 10, nullptr},
    {symbol_hash("MAXETHER"), Kind::Pp, 999, nullptr},
    {symbol_hash("ELIXIR"), Kind::PpAll, 10, nullptr},
    {symbol_hash("MAXELIXIR"), Kind::PpAll, 999, nullptr},
    {symbol_hash("PPUP"), Kind::PpUp, 1, nullptr},
    {symbol_hash("PPMAX"), Kind::PpUp, 3, nullptr},
    {symbol_hash("HPUP"), Kind::Ev, kHp, nullptr, Happy::Vitamin},
    {symbol_hash("HEALTHWING"), Kind::Ev, kHp, nullptr, Happy::Wing},
    {symbol_hash("POMEGBERRY"), Kind::EvBerry, kHp, nullptr, Happy::EvBerry},
    {symbol_hash("PROTEIN"), Kind::Ev, kAtk, nullptr, Happy::Vitamin},
    {symbol_hash("MUSCLEWING"), Kind::Ev, kAtk, nullptr, Happy::Wing},
    {symbol_hash("KELPSYBERRY"), Kind::EvBerry, kAtk, nullptr, Happy::EvBerry},
    {symbol_hash("IRON"), Kind::Ev, kDef, nullptr, Happy::Vitamin},
    {symbol_hash("RESISTWING"), Kind::Ev, kDef, nullptr, Happy::Wing},
    {symbol_hash("QUALOTBERRY"), Kind::EvBerry, kDef, nullptr, Happy::EvBerry},
    {symbol_hash("CALCIUM"), Kind::Ev, kSpAtk, nullptr, Happy::Vitamin},
    {symbol_hash("GENIUSWING"), Kind::Ev, kSpAtk, nullptr, Happy::Wing},
    {symbol_hash("HONDEWBERRY"), Kind::EvBerry, kSpAtk, nullptr, Happy::EvBerry},
    {symbol_hash("ZINC"), Kind::Ev, kSpDef, nullptr, Happy::Vitamin},
    {symbol_hash("CLEVERWING"), Kind::Ev, kSpDef, nullptr, Happy::Wing},
    {symbol_hash("GREPABERRY"), Kind::EvBerry, kSpDef, nullptr, Happy::EvBerry},
    {symbol_hash("CARBOS"), Kind::Ev, kSpeed, nullptr, Happy::Vitamin},
    {symbol_hash("SWIFTWING"), Kind::Ev, kSpeed, nullptr, Happy::Wing},
    {symbol_hash("TAMATOBERRY"), Kind::EvBerry, kSpeed, nullptr, Happy::EvBerry},
};

const Entry* find(uint32_t item) {
  for (const Entry& e : kTable)
    if (e.hash == item) return &e;
  return nullptr;
}

// pbItemRestoreHP: returns the HP gained.
int restore_hp(Pokemon* p, int amount) {
  const int total = p->stats[kHp];
  int gain = total - p->hp;
  if (gain > amount) gain = amount;
  if (gain < 0) gain = 0;
  p->hp = static_cast<uint16_t>(p->hp + gain);
  return gain;
}

void heal_status(Pokemon* p) {
  p->status = Status::None;
  p->status_count = 0;
}

UseResult no_effect(char* msg, size_t cap) {
  std::snprintf(msg, cap, "It won't have any effect.");
  return UseResult::NoEffect;
}

UseResult no_healing_here(char* msg, size_t cap) {
  std::snprintf(msg, cap, "Your challenge options prevent healing!");
  return UseResult::NoEffect;
}

// pbHPItem.
UseResult hp_item(Pokemon* p, int amount, const char* name, char* msg, size_t cap, bool no_healing) {
  if (no_healing) return no_healing_here(msg, cap);
  if (p->hp == 0 || p->hp >= p->stats[kHp]) return no_effect(msg, cap);
  const int gain = restore_hp(p, amount);
  std::snprintf(msg, cap, "%s's HP was restored by %d points.", name, gain);
  return UseResult::Used;
}

constexpr const char* kStatNames[kStatCount] = {"HP", "Attack", "Defense", "Special Attack", "Special Defense", "Speed"};
constexpr int kEvLimit = 510, kEvStatLimit = 252;

// pbRestorePP: returns the PP gained.
int restore_pp(const MonData& data, Pokemon* p, int slot, int amount) {
  const int total = total_pp(data, *p, slot);
  const int now = p->pp[slot];
  if (total <= now) return 0;
  const int gain = total - now < amount ? total - now : amount;
  p->pp[slot] = static_cast<uint8_t>(now + gain);
  return gain;
}

void recalc(const MonData& data, Pokemon* p) {
  Species sp;
  if (compose(data, p->body, p->head, &sp)) calc_stats(data, sp, p);
}

// pbRaiseEffortValues: vitamins give 10 up to 100, wings 1 up to the limit.
int raise_ev(const MonData& data, Pokemon* p, int stat, bool wing) {
  int total = 0;
  for (int v : p->ev) total += v;
  int gain = wing ? 1 : 10;
  const int cap = wing ? kEvStatLimit : 100;
  if (gain > cap - p->ev[stat]) gain = cap - p->ev[stat];
  if (gain > kEvLimit - total) gain = kEvLimit - total;
  if (gain <= 0) return 0;
  p->ev[stat] = static_cast<uint8_t>(p->ev[stat] + gain);
  recalc(data, p);
  return gain;
}
}  // namespace

bool is_medicine(uint32_t item) { return find(item) != nullptr; }

const char* medicine_move_prompt(uint32_t item) {
  const Entry* e = find(item);
  if (e && e->kind == Kind::Pp) return "Restore which move?";
  if (e && e->kind == Kind::PpUp) return "Boost PP of which move?";
  return nullptr;
}

namespace {
UseResult apply(const Entry* e, Pokemon* p, const char* name, char* msg, size_t cap, const UseContext& ctx) {
  const bool fainted = p->hp == 0;
  const int total = p->stats[kHp];
  switch (e->kind) {
    case Kind::Hp: return hp_item(p, e->amount, name, msg, cap, ctx.no_healing);
    case Kind::HpQuarter: return hp_item(p, total / 4, name, msg, cap, ctx.no_healing);
    case Kind::HpFull: return hp_item(p, total - p->hp, name, msg, cap, ctx.no_healing);
    case Kind::Cure:
      if (fainted || static_cast<int>(p->status) != e->amount) return no_effect(msg, cap);
      heal_status(p);
      std::snprintf(msg, cap, e->cured, name);
      return UseResult::Used;
    case Kind::FullHeal:
      if (fainted || p->status == Status::None) return no_effect(msg, cap);
      heal_status(p);
      std::snprintf(msg, cap, "%s became healthy.", name);
      return UseResult::Used;
    case Kind::FullRestore: {
      if (fainted || (p->hp == total && p->status == Status::None)) return no_effect(msg, cap);
      if (ctx.no_healing) return no_healing_here(msg, cap);  // the PC game forgets this one
      const int gain = restore_hp(p, total - p->hp);
      heal_status(p);
      if (gain > 0) std::snprintf(msg, cap, "%s's HP was restored by %d points.", name, gain);
      else std::snprintf(msg, cap, "%s became healthy.", name);
      return UseResult::Used;
    }
    case Kind::Revive:
    case Kind::MaxRevive:
      if (!fainted) return no_effect(msg, cap);
      if (ctx.no_reviving) {
        std::snprintf(msg, cap, "Your challenge options prevent you from reviving fainted Pokémon!");
        return UseResult::NoEffect;
      }
      p->hp = static_cast<uint16_t>(e->kind == Kind::MaxRevive ? total : (total / 2 > 0 ? total / 2 : 1));
      heal_status(p);
      std::snprintf(msg, cap, "%s's HP was restored.", name);
      return UseResult::Used;
    case Kind::PoisonHp:
      if (ctx.no_healing) return no_healing_here(msg, cap);
      // Poisons even when it then has no effect, as upstream.
      if (p->status != Status::Poison && !fainted) {
        p->status = Status::Poison;
        p->status_count = 0;
        const UseResult r = hp_item(p, e->amount, name, msg, cap, false);
        std::snprintf(msg, cap, "%s was poisoned from eating the mushroom.", name);
        return r;
      }
      return hp_item(p, e->amount, name, msg, cap, false);
    default: break;
  }
  if (!ctx.data) return UseResult::NotHandled;
  const MonData& data = *ctx.data;
  switch (e->kind) {
    case Kind::Pp:
      if (ctx.move < 0 || ctx.move >= kMaxMoves || !restore_pp(data, p, ctx.move, e->amount)) return no_effect(msg, cap);
      std::snprintf(msg, cap, "PP was restored.");
      return UseResult::Used;
    case Kind::PpAll: {
      int gain = 0;
      for (int i = 0; i < kMaxMoves; ++i) gain += restore_pp(data, p, i, e->amount);
      if (!gain) return no_effect(msg, cap);
      std::snprintf(msg, cap, "PP was restored.");
      return UseResult::Used;
    }
    case Kind::PpUp: {
      MoveInfo mi;
      if (ctx.move < 0 || ctx.move >= kMaxMoves || !data.move(p->moves[ctx.move], &mi) || p->pp_ups[ctx.move] >= 3 ||
          total_pp(data, *p, ctx.move) <= 1)
        return no_effect(msg, cap);
      p->pp_ups[ctx.move] = static_cast<uint8_t>(e->amount == 3 ? 3 : p->pp_ups[ctx.move] + 1);
      std::snprintf(msg, cap, "%s's PP increased.", mi.name);
      return UseResult::Used;
    }
    case Kind::Ev:
      if (!raise_ev(data, p, e->amount, e->happy == Happy::Wing)) return no_effect(msg, cap);
      std::snprintf(msg, cap, "%s's %s increased.", name, kStatNames[e->amount]);
      return UseResult::Used;
    case Kind::EvBerry: {
      const bool h = p->happiness < 255, ev = p->ev[e->amount] > 0;
      if (!h && !ev) return no_effect(msg, cap);
      if (ev) {
        p->ev[e->amount] = static_cast<uint8_t>(p->ev[e->amount] > 10 ? p->ev[e->amount] - 10 : 0);
        recalc(data, p);
      }
      std::snprintf(msg, cap,
                    h && ev ? "%s became more friendly. However, its base %s fell!"
                    : h     ? "%s became more friendly. Its base %s can't go lower."
                            : "%s adores you! Its base %s fell!",
                    name, kStatNames[e->amount]);
      return UseResult::Used;
    }
    default: return UseResult::NotHandled;
  }
}
}  // namespace

UseResult use_medicine(uint32_t item, Pokemon* p, const char* name, char* msg, size_t cap, const UseContext& ctx) {
  const Entry* e = find(item);
  if (!e || !p || !p->exists() || p->egg()) return UseResult::NotHandled;
  const bool fainted = p->hp == 0;
  const UseResult r = apply(e, p, name, msg, cap, ctx);
  if (fainted && ctx.no_reviving) p->hp = 0;  // more max. HP would bring it back
  if (r == UseResult::Used && e->happy != Happy::None) change_happiness(ctx.data, p, e->happy, ctx.map_id);
  return r;
}

}  // namespace pif::mon
