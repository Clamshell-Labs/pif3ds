// The Battle Tower and the Battle Factory (BattleChallenge, BattleFactoryData
// and pbOrganizedBattleEx): seven battles in a row, with the player's own three
// Pokémon or with rentals. The run is kept in GameState::frontier.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "world/world.h"

namespace pif::world {

namespace {
// pbBattleChallenge.set's names; a Record each. Bit 0 = Open Level, from 4 on
// the Factory.
const char* const kKinds[] = {"towersingle",   "towersingleopen",   "towerdouble",   "towerdoubleopen",
                              "factorysingle", "factorysingleopen", "factorydouble", "factorydoubleopen"};
const char* const kClasses[] = {
#define PIF_BT_CLASS(name, sheet) name,
#include "convert/frontier.inc"
#undef PIF_BT_CLASS
};
enum Step { kEntry = 1, kRent, kGive, kTake };

int kind_of(const Value& v) {
  for (int i = 0; v.kind == Value::Str && i < 8; ++i)
    if (std::strcmp(v.s, kKinds[i]) == 0) return i;
  return -1;
}

// pbBattleChallengeTrainer: the more wins, the later in the list.
int pick_trainer(int wins, int total, mon::Rng& rng) {
  static const int kTable[][3] = {{0, 0, 100},    {6, 80, 40},    {7, 80, 40},    {13, 120, 20},  {14, 100, 40},
                                  {20, 140, 20},  {21, 120, 40},  {27, 160, 20},  {28, 140, 40},  {34, 180, 20},
                                  {35, 160, 40},  {41, 200, 20},  {42, 180, 40},  {48, 220, 40},  {49, 200, 100}};
  const int* slot = kTable[0];
  for (const auto& row : kTable)
    if (row[0] <= wins) slot = row;
  const int len = slot[2] * total / 300;
  return slot[1] * total / 300 + static_cast<int>(rng.below(static_cast<uint32_t>(len > 0 ? len : 1)));
}

int base_total(const mon::Species& s) {
  int t = 0;
  for (int i = 0; i < mon::kStatCount; ++i) t += s.base[i];
  return t;
}

bool same_species(const mon::Pokemon& a, const mon::Pokemon& b) { return a.body == b.body && a.head == b.head; }
}  // namespace

// StandardRestriction: base stats under 600, and no Wobbuffet; a few are always welcome.
bool World::frontier_valid(const mon::Pokemon& p) const {
  mon::Species s;
  if (!mons_ || !p.exists() || !mon::compose(*mons_, p.body, p.head, &s)) return false;
  for (uint16_t ab : s.abilities) {
    if (ab == mon::kNone16) continue;
    const uint32_t h = mons_->ability_hash(ab);
    if (h == symbol_hash("TRUANT") || h == symbol_hash("SLOWSTART")) return true;
  }
  auto part = [&](const char* name) {
    const uint16_t n = mons_->species_by_hash(symbol_hash(name));
    return n && (p.body == n || p.head == n);
  };
  if (part("DRAGONITE") || part("SALAMENCE") || part("TYRANITAR")) return true;
  if (part("WYNAUT") || part("WOBBUFFET")) return false;
  return base_total(s) < 600;
}

void World::frontier_level(mon::Pokemon* p, int level) const {
  mon::Species s;
  if (!mons_ || p->level == level || !mon::compose(*mons_, p->body, p->head, &s)) return;
  p->level = static_cast<uint8_t>(level);
  p->exp = mons_->min_exp(s.growth, level);
  mon::calc_stats(*mons_, s, p);
}

// Random fusions someone drew ("Only Pokémon with custom sprites"; any with
// switch 775 on), none twice. Rentals become the party, others the opponent's team.
void World::frontier_team(int count, int iv_low, int iv_high, int low_count, bool rentals) {
  GameState& gs = *gs_;
  GameState::Frontier& f = gs.frontier;
  if (!mons_) return;
  const bool any = gs.switch_on(775);
  const int min_total = f.factory() ? 0 : gs.variable(257), max_total = f.factory() ? 1000 : gs.variable(258);
  const int level = f.factory() && !f.open_level() ? 50 : 100;
  const uint32_t owner = rentals ? gs.trainer_id : gs.mon_rng.next();
  mon::Party team;
  for (int tries = 0; team.count < count && tries < 20000; ++tries) {
    const bool strict = tries < 10000;  // then anything at all
    mon::BaseSpecies a, b;
    const uint32_t n = static_cast<uint32_t>(mons_->species_count());
    if (!mons_->species_at(static_cast<int>(gs.mon_rng.below(n)), &a) || !mons_->species_at(static_cast<int>(gs.mon_rng.below(n)), &b)) return;
    if (a.id >= mon::kTripleBase || b.id >= mon::kTripleBase) continue;
    mon::Species s;
    if (!mon::compose(*mons_, a.id, b.id, &s)) continue;
    if (strict && !any && sprite_facts_ && !sprite_facts_->drawn(a.id, b.id)) continue;
    const int total = base_total(s);
    if (strict && (total < min_total || total > max_total)) continue;
    mon::Pokemon p;
    p.body = a.id;
    p.head = b.id;
    bool twice = false;
    for (const mon::Party* other : {&team, f.factory() && !rentals ? &gs.party : &team, &f.last_foe})
      for (int i = 0; i < other->count; ++i) twice |= same_species(other->mons[i], p);
    if (twice) continue;
    const uint16_t unown = mons_->species_by_hash(symbol_hash("UNOWN"));
    if (f.factory() && unown && (a.id == unown || b.id == unown)) continue;
    const uint32_t id = static_cast<uint32_t>(a.id) * static_cast<uint32_t>(mons_->nb_pokemon()) + b.id;
    if (!mon::create_pokemon(*mons_, id, level, owner, gs.mon_rng, &p)) continue;
    if (!f.factory() && strict && !frontier_valid(p)) continue;
    for (uint8_t& iv : p.iv) iv = static_cast<uint8_t>(team.count < low_count ? iv_low : iv_high);
    mon::calc_stats(*mons_, s, &p);
    p.hp = p.stats[mon::kHp];
    team.add(p);
  }
  (rentals ? gs.party : f.foe) = team;
  gs.touch();
}

bool World::frontier_pick(Interpreter& in, int step, uint8_t allowed, int count, bool can_cancel) {
  frontier_step_ = step;
  sel_req_ = SelectionRequest{};
  sel_req_.min = sel_req_.max = count;
  sel_req_.can_cancel = can_cancel;
  sel_req_.fainted_ok = true;
  sel_req_.allowed = allowed;
  sel_pending_ = true;
  sel_taken_ = false;
  sel_owner_ = &in;
  in.await_message(Interpreter::Await::YesNo);
  return false;
}

void World::finish_frontier_pick(const int* slots, int n, Interpreter* owner) {
  GameState& gs = *gs_;
  GameState::Frontier& f = gs.frontier;
  const int step = frontier_step_;
  frontier_step_ = 0;
  bool ok = n > 0;
  for (int i = 0; i < n; ++i) ok = ok && slots[i] >= 0 && slots[i] < gs.party.count;
  auto say = [&](const char* text) {
    show_message(text, false);
    msg_owner_ = nullptr;
  };
  auto again = [&](int next) {  // once the message is read
    frontier_step_ = next;
    sel_pending_ = true;
    sel_taken_ = false;
    sel_owner_ = owner;
    gs.touch();
  };
  if (step == kEntry && ok) {
    for (int i = 0; i < n && ok; ++i)
      for (int j = 0; j < i && ok; ++j) {
        const mon::Pokemon &a = gs.party.mons[slots[i]], &b = gs.party.mons[slots[j]];
        if (same_species(a, b)) {
          say("Pok\xC3\xA9mon can't be the same species.");
          ok = false;
        } else if (a.item && a.item == b.item) {
          say("No two Pok\xC3\xA9mon can hold the same item.");
          ok = false;
        }
      }
    if (!ok) return again(kEntry);
    for (int i = 0; i < GameState::Frontier::kTeam; ++i) f.entry[i] = static_cast<int8_t>(i < n ? slots[i] : -1);
  } else if (step == kRent && ok) {
    mon::Party mine;
    for (int i = 0; i < n; ++i) mine.add(gs.party.mons[slots[i]]);
    gs.party = mine;
    ++f.swaps;
  } else if (step == kGive && ok) {  // now one of the last opponent's
    frontier_slot_ = slots[0];
    frontier_party_ = gs.party;
    gs.party = f.last_foe;
    say("Choose the Pok\xC3\xA9mon to receive.");
    sel_req_.allowed = 0xFF;
    return again(kTake);
  } else if (step == kTake) {
    const mon::Pokemon got = ok ? gs.party.mons[slots[0]] : mon::Pokemon{};
    gs.party = frontier_party_;
    if (ok) {
      gs.party.mons[frontier_slot_] = got;
      ++f.swaps;
    }
  }
  gs.touch();
  if (owner) owner->message_closed(ok ? 0 : 1);
}

bool World::frontier_call(Interpreter& in, Native id, int map_id, const Value* a, int argc, Value* ret) {
  GameState& gs = *gs_;
  GameState::Frontier& f = gs.frontier;
  auto num = [&](int i, int fallback) { return i < argc && a[i].kind == Value::Int ? a[i].i : fallback; };
  const int round = f.battle > 0 && f.battle <= GameState::Frontier::kRounds ? f.battle - 1 : 0;
  // Teams: the Tower's follow the trainer's place in the list, the Factory's the streak.
  auto prepare_foe = [&] {
    if (!f.factory()) {
      static const int kFrom[] = {100, 120, 140, 160, 180, 200, 220};
      static const int kIvs[] = {3, 6, 9, 12, 15, 18, 21, 31};
      int k = 0;
      while (k < 7 && f.trainers[round] >= kFrom[k]) ++k;
      frontier_team(GameState::Frontier::kTeam, kIvs[k], kIvs[k], 6, false);
      return;
    }
    static const int kIvs[] = {3, 6, 9, 12, 15, 21, 31, 31};
    const int set = f.wins / 7 < 7 ? f.wins / 7 : 7, next = set < 7 ? set + 1 : 7;
    frontier_team(GameState::Frontier::kTeam, kIvs[set], kIvs[next], f.swaps < 36 ? 3 : f.swaps < 43 ? 2 : 1, false);
  };
  switch (id) {
    case Native::PbInChallengeP: *ret = Value::of_bool(f.in_progress); return true;
    case Native::BcSet:
      f.reset();
      f.kind = static_cast<int8_t>(argc > 0 ? kind_of(a[0]) : -1);
      return true;
    case Native::BcEligibleP: {
      int ok = 0;
      for (int i = 0; i < gs.party.count; ++i) {
        const mon::Pokemon& p = gs.party.mons[i];
        bool counts = frontier_valid(p);
        for (int j = 0; j < i && counts; ++j) {
          const mon::Pokemon& q = gs.party.mons[j];
          if (frontier_valid(q) && (same_species(p, q) || (p.item && p.item == q.item))) counts = false;
        }
        ok += counts;
      }
      *ret = Value::of_bool(ok >= GameState::Frontier::kTeam);
      return true;
    }
    case Native::BcEntry: {
      uint8_t allowed = 0;
      for (int i = 0; i < gs.party.count; ++i)
        if (frontier_valid(gs.party.mons[i])) allowed |= static_cast<uint8_t>(1u << i);
      return frontier_pick(in, kEntry, allowed, GameState::Frontier::kTeam, true);
    }
    case Native::BcStart: {
      const int total = scripts_ ? scripts_->frontier_trainers() : 0;
      if (f.kind < 0 || total < 100) return true;
      f.in_progress = true;
      f.resting = false;
      f.decision = 0;
      f.battle = 1;
      f.wins = f.records[f.kind].current;
      f.swaps = 0;
      for (int i = 0; i < GameState::Frontier::kRounds;) {
        const int t = pick_trainer(f.wins + i, total, gs.mon_rng);
        bool found = false;
        for (int j = 0; j < i; ++j) found |= f.trainers[j] == t;
        if (!found) f.trainers[i++] = static_cast<uint16_t>(t);
      }
      f.map = static_cast<int16_t>(map_id);
      f.x = static_cast<int16_t>(player_.x);
      f.y = static_cast<int16_t>(player_.y);
      f.own = gs.party;
      if (!f.factory()) {
        mon::Party team;
        for (int8_t e : f.entry)
          if (e >= 0 && e < f.own.count) team.add(f.own.mons[e]);
        if (team.count > 0) gs.party = team;
      }
      heal_party();
      // The Tower's guide only acts with "Starting over" on: in the game, only
      // after the player has blacked out once. Without it they'd be stuck there.
      if (!f.factory()) gs.set_switch(1, true);
      gs.touch();
      return true;
    }
    case Native::BcEnd: case Native::BcCancel: {
      if (id == Native::BcEnd && f.in_progress && f.kind >= 0) {  // BattleChallengeType#saveWins
        GameState::Frontier::Record& r = f.records[f.kind];
        r.current = f.decision == 1 ? f.wins : 0;
        if (f.decision) {
          r.previous = f.wins;
          if (r.best < f.wins) r.best = f.wins;
        }
      }
      if (f.in_progress && f.own.count > 0) gs.party = f.own;
      if (f.in_progress && !f.factory()) gs.set_switch(1, false);
      f.reset();
      gs.touch();
      return true;
    }
    case Native::BcGoOn: f.resting = false; return true;
    case Native::BcRest:
      if (!f.in_progress || game_pending_) return true;
      f.resting = true;
      game_req_.kind = GameRequest::Kind::Rest;
      game_pending_ = true;
      game_taken_ = false;
      game_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    case Native::BcDecide: f.decision = static_cast<uint8_t>(num(0, 0)); return true;
    case Native::BcGet: {
      const char* what = argc > 0 && a[0].kind == Value::Str ? a[0].s : "";
      const bool over = !f.in_progress || f.decision || f.battle > GameState::Frontier::kRounds;
      *ret = Value::of_int(*what == 'd' ? f.decision : *what == 'b' ? f.battle : *what == 'r' ? f.resting : over);
      return true;
    }
    case Native::BcAddWin:
      if (f.in_progress) {
        ++f.battle;
        ++f.wins;
      }
      return true;
    case Native::BcGoToStart: request_transfer(f.map, f.x, f.y, kUp, false); return true;
    case Native::BcWins: {
      const int k = argc > 0 ? kind_of(a[0]) : -1;
      *ret = Value::of_int(k < 0 ? 0 : num(1, 0) ? f.records[k].best : f.records[k].previous);
      return true;
    }
    case Native::BcSpeech: {
      ScriptData::FrontierTrainer t;
      *ret = Value::of_str(f.in_progress && scripts_ && scripts_->frontier_trainer(f.trainers[round], &t) ? t.greeting : "...");
      return true;
    }
    case Native::BcGraphic: {  // the sheets by class, "12,13,..."
      ScriptData::FrontierTrainer t;
      if (!scripts_ || !scripts_->frontier_trainer(f.trainers[round], &t)) return true;
      const char* p = argc > 0 && a[0].kind == Value::Str ? a[0].s : "";
      for (const char* name : kClasses) {
        if (symbol_hash(name) == t.type) break;
        p = std::strchr(p, ',');
        if (!p) return true;
        ++p;
      }
      int slot, k;
      const int sheet = std::atoi(p);
      if (*p && sheet >= 0 && find_event(map_id, 2, &slot, &k)) slots_[slot].ev[k].sheet = static_cast<uint16_t>(sheet);
      return true;
    }
    case Native::BcBattle: {
      ScriptData::FrontierTrainer t;
      if (!f.in_progress || !scripts_ || !scripts_->frontier_trainer(f.trainers[round], &t)) return true;
      if (!f.factory()) {
        prepare_foe();
        // The Tower: both sides at most Lv. 50, or the foe at the player's highest (at least 60).
        int highest = 60;
        for (int i = 0; i < gs.party.count; ++i)
          if (gs.party.mons[i].level > highest) highest = gs.party.mons[i].level;
        for (int i = 0; i < f.foe.count; ++i) frontier_level(&f.foe.mons[i], f.open_level() ? highest : 50);
      }
      heal_party();
      frontier_party_ = gs.party;
      if (!f.factory() && !f.open_level())
        for (int i = 0; i < gs.party.count; ++i)
          if (gs.party.mons[i].level > 50) frontier_level(&gs.party.mons[i], 50);
      heal_party();
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = t.type;
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", t.name);
      std::snprintf(r.end_speech, sizeof r.end_speech, "%s", t.lose);
      r.can_lose = true;
      r.can_run = false;
      r.frontier = true;
      r.outcome_var = 0;
      return request_battle(in, r, ret);
    }
    case Native::BcRentals:  // 0: put the party away and set out six; 1: choose three
      if (num(0, 0) == 0) {
        f.last_foe = mon::Party{};
        const int set = f.wins / 7 < 7 ? f.wins / 7 : 7, next = set < 7 ? set + 1 : 7;
        static const int kIvs[] = {3, 6, 9, 12, 15, 21, 31, 31};
        frontier_team(mon::kPartySize, kIvs[set], kIvs[next], 6, true);
        prepare_foe();
        return true;
      }
      return frontier_pick(in, kRent, 0xFF, GameState::Frontier::kTeam, false);
    case Native::BcSwaps:  // 0: the next opponent; 1: swap one with the last
      if (num(0, 0) == 0) {
        f.last_foe = f.foe;
        prepare_foe();
        return true;
      }
      show_message("Choose the Pok\xC3\xA9mon to give away.", false);
      msg_owner_ = nullptr;
      return frontier_pick(in, kGive, 0xFF, 1, true);
    default: return true;
  }
}

}  // namespace pif::world
