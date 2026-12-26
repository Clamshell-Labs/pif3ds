// Battle golden test, C++ side: replays the scenarios that
// tools/golden/battle_golden.rb recorded from the game's own battle engine
// and compares every message, HP change and ability splash (D-037).
//
// usage: pif_battle_golden data.pak battle_ruby.txt [scenario] [-v]
//        pif_battle_golden data.pak --coverage   (moves and abilities the engine lacks)
// Scenarios that use a move function code or ability the engine does not
// implement yet are skipped and counted. Exit status 1 if any compared
// scenario differs.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "battle/abilities.h"
#include "battle/ai.h"
#include "battle/battle.h"
#include "battle/move.h"
#include "core/bytes.h"
#include "core/pack.h"
#include "mon/evolution.h"
#include "mon/fusion.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "mon/trainers.h"

using namespace pif;
using namespace pif::battle;

namespace {

// The fixed choice policy (battle_golden.rb GoldenPolicy).
int policy_move(Battle& battle, int idx) {
  Battler& b = battle.battlers[idx];
  const int n = b.move_count;
  for (int k = 0; k < n; ++k) {
    const int i = (battle.turn_count + idx + k) % n;
    if (battle.can_choose_move(idx, i, false)) return i;
  }
  return -1;
}

int policy_replacement(Battle& battle, int idx) {
  for (int i = 0; i < battle.party_size(idx); ++i)
    if (battle.is_owner(idx, i) && battle.able(battle.party_of(idx)[i]) && !battle.find_battler(i, idx)) return i;
  return -1;
}

// The Bag of a --catch scenario, and item names from data.pak's ITMN record.
class GoldenPeer : public Peer {
 public:
  PackRecord itmn;
  std::vector<std::pair<uint32_t, int>> bag;
  bool has_item(uint32_t item) override {
    for (auto& b : bag)
      if (b.first == item) return b.second > 0;
    return false;
  }
  void consume_item(uint32_t item) override {
    for (auto& b : bag)
      if (b.first == item && b.second > 0) return void(--b.second);
    for (auto& b : items)
      if (b.first == item && b.second > 0) return void(--b.second);
  }
  void return_item(uint32_t item) override {
    for (auto& b : bag)
      if (b.first == item) return void(++b.second);
    for (auto& b : items)
      if (b.first == item) return void(++b.second);
  }
  const char* item_name(uint32_t item) override {
    if (!itmn || itmn.size < 4) return "?";
    int lo = 0, hi = rd16(itmn.data) - 1;
    while (lo <= hi) {
      const int mid = (lo + hi) / 2;
      const uint8_t* e = itmn.data + 4 + 16 * mid;
      const uint32_t h = rd32(e);
      if (h == item) return reinterpret_cast<const char*>(itmn.data + rd32(e + 4));
      if (h < item) lo = mid + 1;
      else hi = mid - 1;
    }
    return "?";
  }
  bool owned(uint32_t) override { return false; }
  int owned_count() override { return 0; }
  bool storage_full() override { return false; }
  // GoldenPolicy.item (--bag)
  std::vector<std::pair<uint32_t, int>> items;
  uint32_t item(int turn) const {
    if (items.empty()) return 0;
    auto& i = items[static_cast<size_t>(turn / 2) % items.size()];
    return i.second > 0 ? i.first : 0;
  }
  // GoldenPolicy.ball: the first ball in the Bag's list that is left.
  uint32_t ball() const {
    for (auto& b : bag)
      if (b.second > 0) return b.first;
    return 0;
  }
};

// GoldenPolicy.target
int policy_target(const Battle& battle, int idx, Target t) {
  if (target_num_targets(t) != 1 || t == Target::RandomNearFoe) return idx;
  int can[kMaxBattlers], n = 0;
  for (const Battler& b : battle.battlers)
    if (!b.fainted() && battle.move_can_target(idx, b.index, t)) can[n++] = b.index;
  return n ? can[(battle.turn_count + idx) % n] : idx;
}

// GoldenPolicy.ball_target
int ball_target(const Battle& battle) {
  int foes[kMaxBattlers], n = 0;
  for (int i = 1; i < kMaxBattlers; i += 2)
    if (!battle.battlers[i].fainted()) foes[n++] = i;
  return n ? foes[battle.turn_count % n] : 1;
}

class RecordingScene : public Scene {
 public:
  std::vector<std::string> log;
  void display(const char* msg) override {
    // Shown by the scene itself upstream, which the oracle doesn't log.
    if (std::strncmp(msg, "It's no good! It's impossible to aim", 36) == 0) return;
    if (std::strncmp(msg, "It's impossible to aim", 22) == 0) return;
    // The two sides' send-out lines come in one message.
    for (const char* end; (end = std::strchr(msg, '\n')); msg = end + 1) log.emplace_back(msg, end);
    log.emplace_back(msg);
  }
  bool display_confirm(const char* msg) override {
    log.push_back(std::string(msg) + " [yes]");
    return true;
  }
  void hp_changed(const Battler& b, int old_hp, bool) override {
    char buf[64];
    std::snprintf(buf, sizeof buf, "[hp %d %d->%d]", b.index, old_hp, b.hp);
    log.emplace_back(buf);
  }
  void ability_splash(const Battler& b) override {
    log.push_back("[ability " + std::to_string(b.index) + " " + b.ability_name() + "]");
  }
  // GoldenPolicy.command
  GoldenPeer* peer = nullptr;
  int asked_turn = -1;
  int ball_command = -1;
  std::set<std::pair<int, int>> asked;  // --sides: (round, battler)
  int command_menu(Battle& battle, int idx, bool first) override {
    const int t = battle.turn_count;
    if (!battle.single_battle() && asked.insert({t, idx}).second) {
      if (!first && t % 5 == 3) return -1;
      const int p = policy_replacement(battle, idx);
      if ((t + idx) % 6 == 4 && p >= 0 && battle.can_switch(idx, p)) return 2;
    }
    if (!peer || idx != 0) return 0;
    if (asked_turn == t) return 0;
    if (t % 2 == 1 && !peer->items.empty()) {
      if (!peer->item(t)) return 0;
      asked_turn = t;
      return 1;
    }
    if (peer->bag.empty()) return 0;
    const Battler& foe = battle.battlers[ball_target(battle)];
    if (t % 7 == 6) {
      asked_turn = t;
      return 3;
    }
    if (peer->ball() && (t % 3 == 2 || foe.hp * 2 <= foe.totalhp)) {
      asked_turn = t;
      return 1;
    }
    return 0;
  }
  int choose_party_member(Battle& battle, const char*) override { return battle.turn_count % battle.team_start[0][1]; }
  int choose(const char*, const char* const*, int n, int cancel) override { return peer ? asked_turn % n : cancel; }
  bool item_menu(Battle& battle, int, uint32_t* item, int* target) override {
    if (peer && peer->item(battle.turn_count)) {
      if (ball_command == asked_turn) return false;
      ball_command = asked_turn;
      *item = peer->item(asked_turn);
      return *item != 0;
    }
    if (!peer || !peer->ball()) return false;
    // One ball per command, as in the oracle: asked again when it was refused.
    if (ball_command == asked_turn) return false;
    ball_command = asked_turn;
    *item = peer->ball();
    *target = ball_target(battle);
    return true;
  }
  int fight_menu(Battle& battle, int idx) override {
    if (battle.can_shift(idx) && (battle.turn_count + idx) % 4 == 1) return -3;
    return policy_move(battle, idx);
  }
  int choose_target(Battle& battle, int idx, Target t) override { return policy_target(battle, idx, t); }
  int party_screen(Battle& battle, int idx, bool) override { return policy_replacement(battle, idx); }
  int forget_move(const Pokemon&, int) override { return 0; }
};

class PolicyAi : public Ai {
 public:
  void choose_command(Battle& battle, int idx) override {
    const int i = policy_move(battle, idx);
    if (i < 0) {
      battle.auto_choose_move(idx);
    } else {
      battle.register_move(idx, i, false);
      Battler& b = battle.battlers[idx];
      battle.register_target(idx, battle.single_battle() ? b.direct_opposing(true)->index
                                                         : policy_target(battle, idx, mv::target(b.moves[i], b)));
    }
  }
  int choose_new_enemy(Battle& battle, int idx) override { return policy_replacement(battle, idx); }
};

struct Scenario {
  int number = 0;
  bool wild = true;
  uint32_t seed = 0;
  std::vector<std::string> mon_lines;
  std::vector<std::pair<uint32_t, int>> bag;  // --catch scenarios
  bool catching = false;
  std::vector<std::pair<uint32_t, int>> items;  // --bag scenarios
  std::vector<uint32_t> foe_items;
  int weather = -1, wind_side = -1, flees = 0;  // --weather scenarios
  std::vector<std::string> log;  // the expected log, then "result D turns T"
  std::vector<std::string> rand_callers;  // RNGLOG=1 runs: draws with their Ruby caller
  bool error = false;
  bool ai = false;  // --ai: the foe uses the game's AI
  int skill = 0;
  std::string type_name = "Lass", full_name = "Lass Mimi";
  // --sides scenarios: places on each side, and where the partner's and the second trainer's teams start
  int sides[2] = {1, 1}, ally_start = 0, second_start = 0;
  Trainer partner, second;
};

// "SKILL|TYPE NAME|FULL NAME"
void read_trainer(const std::string& l, size_t from, Trainer* t) {
  const size_t a = l.find('|'), b = l.find('|', a + 1);
  t->skill = std::atoi(l.c_str() + from);
  std::snprintf(t->type_name, sizeof t->type_name, "%s", l.substr(a + 1, b - a - 1).c_str());
  std::snprintf(t->full_name, sizeof t->full_name, "%s", l.substr(b + 1).c_str());
}

std::vector<std::string> read_lines(const char* path) {
  std::vector<std::string> out;
  FILE* f = std::fopen(path, "rb");
  if (!f) return out;
  char buf[4096];
  while (std::fgets(buf, sizeof buf, f)) {
    size_t n = std::strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    out.emplace_back(buf);
  }
  std::fclose(f);
  return out;
}

std::vector<Scenario> parse(const std::vector<std::string>& lines) {
  std::vector<Scenario> out;
  Scenario* cur = nullptr;
  bool in_log = false;
  for (const std::string& l : lines) {
    if (l.rfind("scenario ", 0) == 0) {
      out.emplace_back();
      cur = &out.back();
      char kind[16] = {};
      unsigned long seed = 0;
      char ai[8] = {};
      std::sscanf(l.c_str(), "scenario %d %15s %lu %7s", &cur->number, kind, &seed, ai);
      cur->ai = std::strcmp(ai, "ai") == 0;
      cur->wild = std::strcmp(kind, "wild") == 0;
      cur->seed = static_cast<uint32_t>(seed);
      in_log = false;
    } else if (!cur) {
      continue;
    } else if (l == "begin") {
      in_log = true;
    } else if (l == "end") {
      in_log = false;
    } else if (in_log) {
      if (l.rfind("error ", 0) == 0) cur->error = true;
      if (l.rfind("[rand ", 0) == 0) {
        cur->log.push_back(l.substr(0, l.find(']') + 1));
        cur->rand_callers.push_back(l);
        continue;
      }
      cur->log.push_back(l);
    } else if (l.rfind("weather ", 0) == 0) {
      std::sscanf(l.c_str() + 8, "%d %d %d", &cur->weather, &cur->wind_side, &cur->flees);
    } else if (l.rfind("items ", 0) == 0) {
      const char* p = l.c_str() + 6;
      unsigned long hsh = 0;
      for (int q = 0, off = 0; std::sscanf(p, "%lu %d%n", &hsh, &q, &off) == 2; p += off)
        cur->items.emplace_back(static_cast<uint32_t>(hsh), q);
    } else if (l.rfind("foeitems ", 0) == 0) {
      const char* p = l.c_str() + 9;
      unsigned long hsh = 0;
      for (int off = 0; std::sscanf(p, "%lu%n", &hsh, &off) == 1; p += off) cur->foe_items.push_back(static_cast<uint32_t>(hsh));
    } else if (l.rfind("bag ", 0) == 0) {
      cur->catching = true;
      const char* p = l.c_str() + 4;
      unsigned long hsh = 0;
      int q = 0, off = 0;
      while (std::sscanf(p, "%lu %d%n", &hsh, &q, &off) == 2) {
        bool dup = false;
        for (auto& b : cur->bag)
          if (b.first == hsh) b.second += q, dup = true;
        if (!dup) cur->bag.emplace_back(static_cast<uint32_t>(hsh), q);
        p += off;
      }
    } else if (l.rfind("trainer ", 0) == 0) {  // "trainer SKILL|TYPE NAME|FULL NAME"
      const size_t a = l.find('|'), b = l.find('|', a + 1);
      cur->skill = std::atoi(l.c_str() + 8);
      cur->type_name = l.substr(a + 1, b - a - 1);
      cur->full_name = l.substr(b + 1);
    } else if (l.rfind("sides ", 0) == 0) {
      std::sscanf(l.c_str() + 6, "%d %d %d %d", &cur->sides[0], &cur->sides[1], &cur->ally_start, &cur->second_start);
    } else if (l.rfind("partner ", 0) == 0) {
      read_trainer(l, 8, &cur->partner);
    } else if (l.rfind("second ", 0) == 0) {
      read_trainer(l, 7, &cur->second);
    } else if (l.rfind("mon ", 0) == 0) {
      cur->mon_lines.push_back(l);
    }
  }
  return out;
}

// "mon SIDE ID LEVEL NATURE ABILITY GENDER PID | HP EXP HAPPY | IV x6 | EV x6 | STATS x6 | N (MOVE PP) x N[ | ITEM]"
// lenient: accept moves and abilities the engine doesn't implement.
bool build_mon(const MonData& d, const std::string& line, int* side, Pokemon* p, std::string* why,
               bool lenient = false) {
  unsigned long id = 0, nature = 0, ability = 0, pid = 0, exp = 0;
  int level = 0, gender = 0, hp = 0, happy = 0;
  int iv[6], ev[6], st[6];
  int consumed = 0;
  const int got = std::sscanf(line.c_str(),
                              "mon %d %lu %d %lu %lu %d %lu | %d %lu %d | %d %d %d %d %d %d | %d %d %d %d %d %d | "
                              "%d %d %d %d %d %d | %n",
                              side, &id, &level, &nature, &ability, &gender, &pid, &hp, &exp, &happy, &iv[0], &iv[1],
                              &iv[2], &iv[3], &iv[4], &iv[5], &ev[0], &ev[1], &ev[2], &ev[3], &ev[4], &ev[5], &st[0],
                              &st[1], &st[2], &st[3], &st[4], &st[5], &consumed);
  if (got < 28 || consumed == 0) {
    *why = "bad mon line";
    return false;
  }
  *p = Pokemon();
  const int nb = d.nb_pokemon();
  // id = body * NB_POKEMON + head, head in 1..NB_POKEMON.
  const bool fused = id > static_cast<unsigned long>(nb) && id < mon::kTripleId;
  p->body = fused ? static_cast<uint16_t>((id - 1) / nb) : mon::base_number(static_cast<uint32_t>(id));
  p->head = static_cast<uint16_t>(fused ? id - static_cast<unsigned long>(p->body) * nb : 0);
  p->level = static_cast<uint8_t>(level);
  p->gender = static_cast<uint8_t>(gender);
  p->happiness = static_cast<uint8_t>(happy);
  p->exp = static_cast<uint32_t>(exp);
  p->personal_id = static_cast<uint32_t>(pid);
  p->nature = 0;
  for (int k = 0; k < d.nature_total(); ++k)
    if (d.nature_hash(k) == static_cast<uint32_t>(nature)) p->nature = static_cast<uint8_t>(k);
  p->ability = d.ability_by_hash(static_cast<uint32_t>(ability));
  if (ability && p->ability == kNone16) {
    *why = "unknown ability";
    return false;
  }
  if (!lenient && !ability_implemented(static_cast<uint32_t>(ability))) {
    *why = std::string("ability ") + d.ability_name(p->ability);
    return false;
  }
  // The line has the ability, not its index (needed when evolving): the
  // index that gives this ability, trying @personalID & 1 first.
  {
    mon::Species sp;
    mon::compose(d, p->body, p->head, &sp);
    const int order[] = {static_cast<int>(pid & 1), static_cast<int>((pid & 1) ^ 1), 2, 3, 4, 5};
    for (int k : order) {
      if (mon::ability_for_index(sp, k, static_cast<uint32_t>(pid)) == p->ability) {
        p->ability_index = static_cast<uint8_t>(k);
        break;
      }
    }
  }
  for (int i = 0; i < 6; ++i) {
    p->iv[i] = static_cast<uint8_t>(iv[i]);
    p->ev[i] = static_cast<uint8_t>(ev[i]);
  }
  // Ruby order: HP Atk Def SpA SpD Spe.
  p->stats[mon::kHp] = static_cast<uint16_t>(st[0]);
  p->stats[mon::kAtk] = static_cast<uint16_t>(st[1]);
  p->stats[mon::kDef] = static_cast<uint16_t>(st[2]);
  p->stats[mon::kSpAtk] = static_cast<uint16_t>(st[3]);
  p->stats[mon::kSpDef] = static_cast<uint16_t>(st[4]);
  p->stats[mon::kSpeed] = static_cast<uint16_t>(st[5]);
  p->hp = static_cast<uint16_t>(hp);
  const char* rest = line.c_str() + consumed;
  int n = 0, off = 0;
  std::sscanf(rest, "%d%n", &n, &off);
  rest += off;
  for (int i = 0; i < n && i < mon::kMaxMoves; ++i) {
    unsigned long mh = 0;
    int pp = 0;
    std::sscanf(rest, "%lu %d%n", &mh, &pp, &off);
    rest += off;
    const uint16_t m = d.move_by_hash(static_cast<uint32_t>(mh));
    if (m == kNone16) {
      *why = "unknown move";
      return false;
    }
    MoveInfo mi;
    d.move(m, &mi);
    const uint16_t code = function_code(mi);
    if (!lenient && code == 0x0B6) {  // Metronome draws from upstream's whole move table, which data.pak doesn't hold
      *why = "Metronome";
      return false;
    }
    if (!lenient && !mv::implemented(code)) {
      char buf[64];
      std::snprintf(buf, sizeof buf, "code %03X", code);
      *why = buf;
      return false;
    }
    p->moves[i] = m;
    p->pp[i] = static_cast<uint8_t>(pp);
  }
  unsigned long item = 0;
  if (std::sscanf(rest, " | %lu", &item) == 1) {
    p->item = d.item_number(static_cast<uint32_t>(item));
    if (d.item_hash(p->item) != item) {
      *why = "unknown item";
      return false;
    }
  }
  return true;
}

// Lists the moves whose function code the engine doesn't implement, with the
// levels they are learned at (none: only machines, tutors or eggs teach them),
// and abilities without handlers.
// Also the moves and abilities of the League rematch teams (E4RM).
int coverage(const MonData& d, const PackView& pack) {
  std::map<int, std::map<std::string, std::set<int>>> missing;
  std::set<std::string> abilities;
  for (int i = 0; i < d.move_total(); ++i) {
    MoveInfo mi;
    if (!d.move(static_cast<uint16_t>(i), &mi)) continue;
    const int c = function_code(mi);
    if (!mv::implemented(static_cast<uint16_t>(c))) missing[c][mi.name];
  }
  for (int i = 0; i < d.species_count(); ++i) {
    mon::BaseSpecies s;
    d.species_at(i, &s);
    for (int k = 0; k < MonData::move_count(s); ++k) {
      const mon::LevelMove lm = MonData::level_move(s, k);
      MoveInfo mi;
      d.move(lm.move, &mi);
      const int c = function_code(mi);
      if (!mv::implemented(static_cast<uint16_t>(c))) missing[c][mi.name].insert(lm.level);
    }
    for (uint16_t a : {s.abilities[0], s.abilities[1], s.hidden[0], s.hidden[1]})
      if (a != kNone16 && !ability_implemented(d.ability_hash(a))) abilities.insert(d.ability_name(a));
  }
  std::set<std::string> rematch;
  if (const PackRecord league = pack.find(fourcc("E4RM"))) {
    for (const uint8_t* e = league.data + 4 + 8 * rd16(league.data); e + 24 <= league.data + league.size; e += 24) {
      for (int k = 0; k < 4; ++k) {
        MoveInfo mi;
        if (!d.move(static_cast<uint16_t>(rd16(e + 8 + 2 * k)), &mi)) continue;
        const int c = function_code(mi);
        if (!mv::implemented(static_cast<uint16_t>(c))) rematch.insert(mi.name);
      }
      const uint16_t a = d.ability_by_hash(static_cast<uint32_t>(rd32(e + 20)));
      if (a != kNone16 && !ability_implemented(d.ability_hash(a))) rematch.insert(d.ability_name(a));
    }
  }
  for (auto& [c, moves] : missing) {
    std::printf("%03X", c);
    for (auto& [name, levels] : moves) {
      std::printf("  %s (", name.c_str());
      bool first = true;
      for (int l : levels) std::printf(first ? "%d" : " %d", l), first = false;
      std::printf(")");
    }
    std::printf("\n");
  }
  std::printf("%zu codes missing; abilities without handlers:", missing.size());
  for (auto& a : abilities) std::printf(" %s,", a.c_str());
  std::printf("\nLeague rematch teams:");
  for (auto& a : rematch) std::printf(" %s,", a.c_str());
  std::printf("\n");
  return 0;
}

// --trainers: data.pak's trainers built by build_trainer_party against the
// game's pbLoadTrainer. The personal id is random (it decides the ability
// when the party doesn't set one), so that is not compared; everything
// else must match. With hard, as on hard difficulty.
// how: "" (Classic, normal), "hard", "remix" or "expert".
int check_trainers(const MonData& d, const PackView& pack, const char* path, const std::string& how) {
  const bool hard = how == "hard";
  mon::TrainerData td;
  if (!td.load(pack.find(how == "remix" ? fourcc("TRNM") : how == "expert" ? fourcc("TRNX") : fourcc("TRNR")))) {
    std::fprintf(stderr, "data.pak: bad trainer record\n");
    return 1;
  }
  const std::vector<std::string> lines = read_lines(path);
  int checked = 0, differed = 0;
  for (size_t i = 0; i < lines.size(); ++i) {
    unsigned long type_hash = 0;
    int version = 0, size = 0, off = 0;
    if (std::sscanf(lines[i].c_str(), "trainer %lu %d %d %n", &type_hash, &version, &size, &off) < 3) continue;
    const std::string name = lines[i].substr(static_cast<size_t>(off));
    mon::TrainerInfo t;
    if (!td.find(static_cast<uint32_t>(type_hash), name.c_str(), version, &t)) {
      std::printf("%s: not in TRNR\n", name.c_str());
      ++differed;
      continue;
    }
    Pokemon party[kMaxParty];
    mon::Rng rng;
    auto bulbasaur = [](void*, int var) -> uint32_t { return var == 250 ? 1u : 0u; };
    const int n = mon::build_trainer_party(d, t, bulbasaur, nullptr, 0, rng, party, 0, hard);
    ++checked;
    std::string why;
    bool same = n == size;
    for (int k = 0; same && k < n; ++k) {
      int side = 0;
      Pokemon want;
      std::string reason;
      if (!build_mon(d, lines[i + 1 + k], &side, &want, &reason, true)) {
        why = reason;
        same = false;
        break;
      }
      const Pokemon& got = party[k];
      const uint8_t* e = t.party + t.mon_size * static_cast<uint32_t>(k);
      const bool listed = e[5] != 0xFF || (t.mon_size > 20 && rd32(e + 20));
      if (!listed && got.ability != want.ability && (got.hp == 1 || want.hp == 1)) continue;  // rolled Wonder Guard
      same = got.body == want.body && got.head == want.head && got.level == want.level &&
             got.nature == want.nature && got.gender == want.gender && got.happiness == want.happiness &&
             got.exp == want.exp && got.hp == want.hp && std::memcmp(got.iv, want.iv, sizeof got.iv) == 0 &&
             std::memcmp(got.ev, want.ev, sizeof got.ev) == 0 &&
             std::memcmp(got.stats, want.stats, sizeof got.stats) == 0 &&
             std::memcmp(got.moves, want.moves, sizeof got.moves) == 0 &&
             std::memcmp(got.pp, want.pp, sizeof got.pp) == 0 && got.item == want.item &&
             (!listed || got.ability == want.ability);
      if (!same) {
        why = "Pokémon " + std::to_string(k + 1) + ":";
        if (got.nature != want.nature) why += " nature";
        if (got.gender != want.gender) why += " gender";
        if (got.exp != want.exp || got.level != want.level) why += " level/exp";
        if (std::memcmp(got.stats, want.stats, sizeof got.stats) != 0) why += " stats";
        if (std::memcmp(got.moves, want.moves, sizeof got.moves) != 0) why += " moves";
        if (std::memcmp(got.pp, want.pp, sizeof got.pp) != 0) why += " pp";
        if (got.item != want.item) why += " item";
        if (got.ability != want.ability) why += " ability";
        if (got.happiness != want.happiness) why += " happiness";
      }
    }
    if (n != size) why = "party size " + std::to_string(n) + " vs " + std::to_string(size);
    if (!same) {
      ++differed;
      std::printf("%s %s v%d differs: %s\n", t.type_name, name.c_str(), version, why.c_str());
    }
  }
  std::printf("trainer golden: %d trainers, %d differ\n", checked, differed);
  return differed || checked == 0 ? 1 : 0;
}

// --brock N: is the Brock fight winnable? Plausible teams for the point of
// the game where it happens (a starter around level 12 plus early catches)
// fight Gym Leader Brock's real party (TRNR) N times each. Brock uses the
// game's AI at his skill level; the player picks, every turn, the move the
// same AI would score highest at best skill.
class GreedyScene : public RecordingScene {
 public:
  int fight_menu(Battle& battle, int idx) override {
    Battler& user = battle.battlers[idx];
    Battler& foe = *user.direct_opposing(true);
    int best = -1, best_score = -1;
    for (int i = 0; i < user.move_count; ++i) {
      if (!battle.can_choose_move(idx, i, false)) continue;
      const int sc = TrainerAi::move_score(battle, user.moves[i], user, foe, kSkillBest);
      if (sc > best_score) best = i, best_score = sc;
    }
    return best;
  }
  void display(const char* msg) override {
    if (std::getenv("BROCK_LOG")) std::printf("    %s\n", msg);
  }
};

int brock(const MonData& d, const PackView& pack, int rounds) {
  mon::TrainerData td;
  mon::TrainerInfo t;
  if (!td.load(pack.find(fourcc("TRNR"))) || !td.find(symbol_hash("LEADER_Brock"), "Brock", 0, &t)) {
    std::fprintf(stderr, "data.pak has no Brock (TRNR)\n");
    return 1;
  }
  struct Member {
    const char* species;
    int level;
  };
  struct Team {
    const char* name;
    Member m[3];
    int n;
  };
  const Team teams[] = {
      {"Bulbasaur 12 + Pidgey 9 + Rattata 8", {{"BULBASAUR", 12}, {"PIDGEY", 9}, {"RATTATA", 8}}, 3},
      {"Charmander 12 + Pidgey 9 + Rattata 8", {{"CHARMANDER", 12}, {"PIDGEY", 9}, {"RATTATA", 8}}, 3},
      {"Squirtle 12 + Pidgey 9 + Rattata 8", {{"SQUIRTLE", 12}, {"PIDGEY", 9}, {"RATTATA", 8}}, 3},
      {"Charmander 14 + Mankey 10 + Pidgey 10", {{"CHARMANDER", 14}, {"MANKEY", 10}, {"PIDGEY", 10}}, 3},
      {"Bulbasaur 10 alone", {{"BULBASAUR", 10}}, 1},
      {"Charmander 10 alone", {{"CHARMANDER", 10}}, 1},
  };
  std::printf("Brock: %d Pokémon, skill %d\n", t.party_count, t.skill);
  bool any_winnable = false;
  for (const Team& team : teams) {
    int wins = 0, played = 0;
    for (int r = 0; r < rounds; ++r) {
      mon::Rng rng;
      rng.state = 0x9E3779B9u ^ static_cast<uint32_t>(r * 7919 + 1);
      Pokemon player[kMaxParty], foe_party[kMaxParty];
      int np = 0;
      bool ok = true;
      for (int k = 0; k < team.n; ++k) {
        const uint16_t sp = d.species_by_hash(symbol_hash(team.m[k].species));
        if (!sp || !mon::create_pokemon(d, sp, team.m[k].level, 12345, rng, &player[np++])) {
          ok = false;
          break;
        }
      }
      const int nf = mon::build_trainer_party(d, t, nullptr, nullptr, 54321, rng, foe_party);
      if (!ok || nf == 0) {
        std::fprintf(stderr, "%s: species missing from data.pak\n", team.name);
        return 1;
      }
      GreedyScene scene;
      TrainerAi ai;
      Trainer foe;
      std::snprintf(foe.name, sizeof foe.name, "%s", t.name);
      std::snprintf(foe.type_name, sizeof foe.type_name, "%s", t.type_name);
      std::snprintf(foe.full_name, sizeof foe.full_name, "%s %s", t.type_name, t.name);
      foe.skill = t.skill;
      static Battle battle;
      battle.~Battle();
      new (&battle) Battle();
      battle.init(&d, &scene, &ai, player, np, foe_party, nf, "Red", &foe, rng.next() | 1);
      battle.turn_limit = 100;
      ++played;
      if (battle.start() == 1) ++wins;
    }
    std::printf("  %-40s wins %3d / %d (%d%%)\n", team.name, wins, played, played ? wins * 100 / played : 0);
    if (wins * 2 > played) any_winnable = true;
  }
  return any_winnable ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: pif_battle_golden data.pak battle_ruby.txt [scenario] [-v]\n");
    return 2;
  }
  int only = -1;
  bool verbose = false;
  for (int i = 3; i < argc && argv[2][0] != '-'; ++i) {
    if (std::strcmp(argv[i], "-v") == 0)
      verbose = true;
    else
      only = std::atoi(argv[i]);
  }
  FILE* f = std::fopen(argv[1], "rb");
  if (!f) {
    std::perror(argv[1]);
    return 1;
  }
  std::vector<uint8_t> bytes;
  uint8_t buf[65536];
  size_t got;
  while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + got);
  std::fclose(f);
  PackView pack;
  if (PackError e = pack.open(bytes.data(), bytes.size(), PackKind::Data); e != PackError::None) {
    std::fprintf(stderr, "data.pak: %s\n", pack_error_name(e));
    return 1;
  }
  static MonData d;
  if (!d.load(pack)) {
    std::fprintf(stderr, "data.pak: bad or missing mon records\n");
    return 1;
  }
  if (std::strcmp(argv[2], "--coverage") == 0) return coverage(d, pack);
  if (std::strcmp(argv[2], "--trainers") == 0 && argc > 3) return check_trainers(d, pack, argv[3], argc > 4 ? argv[4] : "");
  if (std::strcmp(argv[2], "--brock") == 0) return brock(d, pack, argc > 3 ? std::atoi(argv[3]) : 200);
  const PackRecord itmn = pack.find(fourcc("ITMN"));
  const std::vector<Scenario> scenarios = parse(read_lines(argv[2]));
  if (scenarios.empty()) {
    std::fprintf(stderr, "%s: no scenarios\n", argv[2]);
    return 1;
  }
  int matched = 0, differed = 0, skipped = 0, ruby_errors = 0;
  std::vector<std::pair<std::string, int>> skip_reasons;
  auto note_skip = [&](const std::string& why) {
    for (auto& r : skip_reasons)
      if (r.first == why) return void(++r.second);
    skip_reasons.emplace_back(why, 1);
  };
  static Battle battle;
  for (const Scenario& sc : scenarios) {
    if (only >= 0 && sc.number != only) continue;
    if (sc.error) {
      ++ruby_errors;
      continue;
    }
    Pokemon parties[2][kMaxSideParty];
    int counts[2] = {0, 0};
    std::string why;
    bool ok = true;
    for (const std::string& l : sc.mon_lines) {
      int side = 0;
      Pokemon p;
      if (!build_mon(d, l, &side, &p, &why)) {
        ok = false;
        break;
      }
      if (side < 0 || side > 1 || counts[side] >= kMaxSideParty) {
        ok = false;
        why = "bad side";
        break;
      }
      parties[side][counts[side]++] = p;
    }
    if (!ok) {
      ++skipped;
      note_skip(why);
      continue;
    }
    RecordingScene scene;
    PolicyAi policy;
    TrainerAi trainer_ai;
    Ai* ai = sc.ai ? static_cast<Ai*>(&trainer_ai) : &policy;
    Trainer foe;
    std::snprintf(foe.name, sizeof foe.name, "Mimi");
    std::snprintf(foe.type_name, sizeof foe.type_name, "%s", sc.type_name.c_str());
    std::snprintf(foe.full_name, sizeof foe.full_name, "%s", sc.full_name.c_str());
    foe.skill = sc.skill;
    foe.item_count = static_cast<int>(sc.foe_items.size());
    for (int k = 0; k < foe.item_count; ++k) foe.items[k] = sc.foe_items[static_cast<size_t>(k)];
    battle.~Battle();
    new (&battle) Battle();
    const int own = sc.ally_start ? sc.ally_start : counts[0], first = sc.second_start ? sc.second_start : counts[1];
    battle.init(&d, &scene, ai, parties[0], own, parties[1], first, "Red", sc.wild ? nullptr : &foe, sc.seed);
    if (sc.ally_start) battle.set_partner(sc.partner, parties[0] + own, counts[0] - own);
    if (sc.second_start) {
      Trainer second = sc.second;
      second.item_count = foe.item_count;
      for (int k = 0; k < foe.item_count; ++k) second.items[k] = foe.items[foe.item_count - 1 - k];
      battle.add_opponent(second, parties[1] + first, counts[1] - first);
    }
    battle.set_sides(sc.sides[0], sc.sides[1]);
    battle.turn_limit = 100;
    if (sc.weather >= 0) {
      constexpr Weather kKinds[] = {Weather::Sun, Weather::Rain, Weather::Sandstorm, Weather::Hail, Weather::StrongWinds};
      battle.default_weather = kKinds[sc.weather];
      battle.wind_side = sc.wind_side;
      battle.foe_flees = sc.flees != 0;
    }
    battle.trace_rng = !sc.rand_callers.empty();
    bool exp_run = false, held_run = false;
    for (const std::string& l : sc.log) {
      exp_run |= l.rfind("after ", 0) == 0;
      held_run |= l.rfind("held ", 0) == 0;
    }
    battle.exp_gain_forced = exp_run;
    GoldenPeer peer;
    peer.itmn = itmn;
    peer.bag = sc.bag;
    peer.items = sc.items;
    battle.peer = &peer;
    if (sc.catching || !sc.items.empty()) {
      scene.peer = &peer;
      battle.items_forced = true;
    }
    const int result = battle.start();
    scene.log.push_back("result " + std::to_string(result) + " turns " + std::to_string(battle.turn_count));
    if (sc.catching) {
      for (int k = 0; k < battle.caught_count; ++k) {
        const Pokemon& p = battle.caught_mons[k];
        std::string ivs;
        for (int i = 0; i < mon::kStatCount; ++i) ivs += (i ? "/" : "") + std::to_string(p.iv[i]);
        scene.log.push_back("caught " + std::to_string(p.species_id(d.nb_pokemon())) + " " + std::to_string(p.level) +
                            " " + std::to_string(p.hp) + " " +
                            std::to_string(p.ball > mon::kRocketBall ? p.ball - 1 : p.ball) +  // the game's index
                            " " + std::to_string(p.happiness) + " " + std::to_string(p.gender) + " " +
                            std::to_string(p.ability_index) + " " + std::to_string(p.shiny ? 1 : 0) + " " + ivs);
      }
      std::string l = "bagleft";
      for (size_t k = 0; k < peer.bag.size(); ++k)
        l += " " + std::to_string(peer.bag[k].first) + " " + std::to_string(peer.bag[k].second);
      scene.log.push_back(l);
    }
    if (!sc.items.empty()) {
      std::string l = "itemsleft";
      for (auto& b : peer.items) l += " " + std::to_string(b.second);
      scene.log.push_back(l);
    }
    if (held_run) {
      std::string l = "held";
      for (int i = 0; i < counts[0]; ++i) l += " " + std::to_string(d.item_hash(parties[0][i].item));
      scene.log.push_back(l);
    }
    for (int i = 0; exp_run && i < counts[0]; ++i) {
      const Pokemon& p = parties[0][i];
      std::string l = "after " + std::to_string(i) + " " + std::to_string(p.level) + " " + std::to_string(p.exp) + " " +
                      std::to_string(p.hp) + " |";
      for (int k = 0; k < 6; ++k) l += " " + std::to_string(p.ev[k]);
      l += " |";
      for (int k = 0; k < 6; ++k) l += " " + std::to_string(p.stats[k]);
      l += " | " + std::to_string(p.happiness) + " |";
      for (int k = 0; k < mon::kMaxMoves; ++k) {
        if (p.moves[k] == kNone16) continue;
        MoveInfo mi;
        d.move(p.moves[k], &mi);
        l += " " + std::to_string(mi.hash) + " " + std::to_string(p.pp[k]);
      }
      scene.log.push_back(l);
      const mon::EvolutionCheck evo = mon::check_evolution_on_level_up(d, p, true);
      if (evo.both_halves)
        scene.log.push_back("evo " + std::to_string(i) + " both " + std::to_string(evo.evolve_head) + " " +
                            std::to_string(evo.evolve_body));
      else
        scene.log.push_back("evo " + std::to_string(i) + " " + std::to_string(evo.target));
      if (evo.target) {
        Pokemon q = p;
        mon::evolve(d, &q, evo.target);
        std::string e = "evolved " + std::to_string(i) + " " + std::to_string(q.hp);
        for (int k = 0; k < 6; ++k) e += " " + std::to_string(q.stats[k]);
        e += " " + std::to_string(d.ability_hash(q.ability));
        scene.log.push_back(e);
      }
    }
    size_t i = 0;
    while (i < sc.log.size() && i < scene.log.size() && sc.log[i] == scene.log[i]) ++i;
    if (i == sc.log.size() && i == scene.log.size()) {
      ++matched;
      continue;
    }
    ++differed;
    std::printf("scenario %d (%s) differs at line %zu:\n", sc.number, sc.wild ? "wild" : "trainer", i + 1);
    const size_t from = i >= 3 ? i - 3 : 0;
    for (size_t k = from; k < i; ++k) std::printf("    %s\n", sc.log[k].c_str());
    for (size_t k = i; k < i + (verbose ? 12 : 3); ++k) {
      if (k < sc.log.size()) std::printf("  - %s\n", sc.log[k].c_str());
    }
    for (size_t k = i; k < i + (verbose ? 12 : 3); ++k) {
      if (k < scene.log.size()) std::printf("  + %s\n", scene.log[k].c_str());
    }
  }
  std::printf("battle golden: %d match, %d differ, %d skipped (unported moves/abilities), %d ruby errors\n", matched,
              differed, skipped, ruby_errors);
  if (skipped) {
    std::printf("skipped for:");
    for (auto& r : skip_reasons) std::printf(" %s (%d);", r.first.c_str(), r.second);
    std::printf("\n");
  }
  return differed ? 1 : 0;
}
