// PokeBattle_Battle: 002_PokeBattle_Battle, 003_Battle_StartAndEnd,
// 005_Battle_Action_AttacksPriority, 006_Battle_Action_Switching,
// 010_Battle_Phase_Command, 011_Battle_Phase_Attack and
// 012_Battle_Phase_EndOfRound. Who stands where is in battle_sides.cpp.
#include "battle/items.h"
#include "battle/battle.h"
#include "battle/move.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "battle/abilities.h"

namespace pif::battle {

// --- helpers -----------------------------------------------------------------

void format(char* out, int cap, const char* fmt, const char* a, const char* b, const char* c, const char* d) {
  const char* args[4] = {a, b, c, d};
  int n = 0;
  for (const char* p = fmt; *p && n < cap - 1; ++p) {
    if (p[0] == '{' && p[1] >= '1' && p[1] <= '4' && p[2] == '}') {
      const char* s = args[p[1] - '1'];
      if (s)
        while (*s && n < cap - 1) out[n++] = *s++;
      p += 2;
      continue;
    }
    out[n++] = *p;
  }
  out[n] = 0;
}

int ruby_round(double v) { return static_cast<int>(v < 0 ? -std::floor(-v + 0.5) : std::floor(v + 0.5)); }

uint16_t function_code(const MoveInfo& mi) {
  uint16_t v = 0;
  for (const char* p = mi.function; *p; ++p) {
    const char ch = *p;
    v = static_cast<uint16_t>(v * 16 + (ch >= '0' && ch <= '9' ? ch - '0' : (ch & ~0x20) - 'A' + 10));
  }
  return v;
}

char* Battle::scratch() {
  char* s = scratch_[scratch_i_];
  scratch_i_ = (scratch_i_ + 1) % kScratchCount;
  return s;
}

const char* Battle::itoa(int v) {
  char* s = scratch();
  std::snprintf(s, kMsgBytes, "%d", v);
  return s;
}

int Battle::random(int n) {
  const int v = rng.below(n);
  if (trace_rng) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "[rand %d %d]", n, v);
    scene->display(buf);
  }
  return v;
}

void Battle::display(const char* msg) { scene->display(msg); }

void Battle::displayf(const char* fmt, const char* a, const char* b, const char* c, const char* d) {
  char buf[kMsgBytes * 2];
  format(buf, sizeof(buf), fmt, a, b, c, d);
  scene->display(buf);
}

const char* Battle::ability_name(uint32_t h) const {
  const uint16_t i = data->ability_by_hash(h);
  return i == kNone16 ? "" : data->ability_name(i);
}

const char* Battle::item_name(uint32_t h) const { return h ? data->item_name(data->item_number(h)) : ""; }

bool Battle::item_is(uint32_t h, const char* suffix) const {
  const char* n = item_name(h);
  const size_t a = std::strlen(n), b = std::strlen(suffix);
  return a >= b && std::strcmp(n + a - b, suffix) == 0;
}

const char* Battle::move_name(int id) const {
  MoveInfo mi;
  return id >= 0 && data->move(static_cast<uint16_t>(id), &mi) ? mi.name : "";
}

int Battle::species_weight(const mon::Species& s) const {
  // IF 6.9 uses species weight as is (0.1 kg units); 6.4 divided it by 10 again.
  return s.fused() ? (s.body_data.weight + s.head_data.weight) / 2 : s.body_data.weight;
}

const char* Battle::mon_name(const Pokemon& p) {
  mon::Species s;
  mon::compose(*data, p.body, p.head, &s);
  char* out = scratch();
  std::snprintf(out, kMsgBytes, "%s", mon::display_name(p, s));
  return out;
}

void Battle::make_move(Move& m, uint16_t id, int pp, int slot) {
  m = Move();
  m.id = id;
  data->move(id, &m.info);
  m.code = function_code(m.info);
  m.pp = pp;
  m.total_pp = m.info.pp;  // PP Ups are not used in scope
  m.real_slot = static_cast<int8_t>(slot);
  // @damagingTurn starts nil; Bide reads it before setting it (first use shows "used Bide!").
  if (m.code == 0x0D4) m.damaging_turn = false;
}

// GameData::Target properties.
int target_num_targets(Target t) {
  switch (t) {
    case Target::None: case Target::User: case Target::UserSide: case Target::FoeSide: case Target::BothSides:
      return 0;
    case Target::UserAndAllies: case Target::AllNearFoes: case Target::AllFoes: case Target::AllNearOthers:
    case Target::AllBattlers:
      return 2;
    default:
      return 1;
  }
}
bool target_affects_foe_side(Target t) { return t == Target::FoeSide || t == Target::BothSides; }
bool target_targets_all(Target t) { return t == Target::AllBattlers; }
bool target_can_target_one_foe(Target t) {
  if (target_num_targets(t) != 1) return false;
  switch (t) {
    case Target::NearFoe: case Target::RandomNearFoe: case Target::Foe: case Target::NearOther: case Target::Other:
      return true;
    default:
      return false;
  }
}

// Camouflage's type from the environment. Upstream's first `when` ends in a
// comma, so `@newType = :GRASS` is one of its values: it is evaluated (and
// sticks) whenever the environment is not one of the grass ones, and the
// grass environments themselves leave the type Normal.
int Battle::camouflage_type() const {
  switch (environment) {
    case Environment::Grass: case Environment::TallGrass: return T.GRASS;  // IF 6.9 (6.4 swapped these two)
    case Environment::MovingWater: case Environment::StillWater: case Environment::Puddle:
    case Environment::Underwater: return T.WATER;
    case Environment::Cave: return T.ROCK;
    case Environment::Rock: case Environment::Sand: return T.GROUND;
    case Environment::Forest: case Environment::ForestGrass: return T.BUG;
    case Environment::Snow: case Environment::Ice: return T.ICE;
    case Environment::Volcano: return T.FIRE;
    case Environment::Graveyard: return T.GHOST;
    case Environment::Sky: return T.FLYING;
    case Environment::Space: return T.DRAGON;
    case Environment::UltraSpace: return T.PSYCHIC;
    default: return T.NORMAL;
  }
}

bool Battle::type_pseudo(int t) const {
  return t >= 0 && (data->type_flags(static_cast<uint8_t>(t)) & 2) != 0;
}

// pbCanRun?
bool Battle::can_run(int idx) {
  if (trainer_battle()) return false;
  Battler& b = battlers[idx];
  if (!can_run_flag && !b.opposes()) return false;
  if (b.has_type(T.GHOST)) return true;  // MORE_TYPE_EFFECTS
  if (b.ability_active() && ability_run_from_battle(b)) return true;
  if (b.item_active() && item_run_from_battle(b)) return true;
  if (b.effects[Trapping] > 0 || b.effects[MeanLook] >= 0 || b.effects[Ingrain] ||
      field_effects[FairyLock] > 0)
    return false;
  for (Battler& o : battlers)
    if (!o.fainted() && o.opposes(idx) && o.ability_active() && ability_trapping_target(o, b)) return false;
  return true;
}

// pbGetReplacementPokemonIndex
int Battle::replacement_index(int idx, bool random_pick) {
  if (!random_pick) return switch_in_between(idx, true);
  if (!can_switch(idx)) return -1;
  int choices_[kMaxSideParty];
  int n = 0;
  for (int i = 0; i < party_size(idx); ++i)
    if (can_switch_lax(idx, i)) choices_[n++] = i;
  if (n == 0) return -1;
  return choices_[random(n)];
}

// --- set-up ------------------------------------------------------------------

void Battle::init(const MonData* d, Scene* sc, Ai* a, Pokemon* party1, int n1, Pokemon* party2, int n2,
                  const char* player, const Trainer* foe, uint32_t seed) {
  data = d;
  scene = sc;
  ai = a;
  rng.state = seed ? seed : 0x2545F491u;
  for (int s = 0; s < 2; ++s) {
    party[s] = SideParty();
    party_count[s] = team_count[s] = 0;
    side_size[s] = 1;
    for (int i = 0; i < kMaxSideParty; ++i) {
      party_order[s][i] = i;
      used_in_battle[s][i] = false;
      initial_items[s][i] = 0;
      recycle_items[s][i] = 0;
      belch[s][i] = false;
    }
  }
  for (int& n : foe_item_count) n = 0;
  battlers.reset();
  choices.reset();
  add_team(0, party1, n1);
  wild = foe == nullptr;
  if (foe)
    add_opponent(*foe, party2, n2);
  else
    add_team(1, party2, n2);
  std::snprintf(player_name, sizeof(player_name), "%s", player);
  std::memset(pos_effects, 0, sizeof(pos_effects));
  for (auto& p : pos_effects) {
    p[FutureSightMove] = -1;
    p[FutureSightUserIndex] = -1;
    p[FutureSightUserPartyIndex] = -1;
    p[WishMaker] = -1;
  }
  std::memset(side_effects, 0, sizeof(side_effects));
  side_effects[0][LastRoundFainted] = side_effects[1][LastRoundFainted] = -1;
  std::memset(field_effects, 0, sizeof(field_effects));
  weather = default_weather = Weather::None;
  weather_duration = 0;
  terrain = default_terrain = Terrain::None;
  terrain_duration = 0;
  turn_count = 0;
  pickup_use = 0;
  decision = 0;
  last_move_used = -1;
  last_move_user = -1;
  switching = future_sight = end_of_round = mold_breaker = false;
  priority_count_ = 0;
  priority_trick_room_ = false;
  // Type ids by symbol.
  struct {
    const char* sym;
    int TypeIds::*field;
  } const kTypes[] = {{"NORMAL", &TypeIds::NORMAL}, {"FIGHTING", &TypeIds::FIGHTING}, {"FLYING", &TypeIds::FLYING},
                      {"POISON", &TypeIds::POISON}, {"GROUND", &TypeIds::GROUND},     {"ROCK", &TypeIds::ROCK},
                      {"BUG", &TypeIds::BUG},       {"GHOST", &TypeIds::GHOST},       {"STEEL", &TypeIds::STEEL},
                      {"QMARKS", &TypeIds::QMARKS}, {"FIRE", &TypeIds::FIRE},         {"WATER", &TypeIds::WATER},
                      {"GRASS", &TypeIds::GRASS},   {"ELECTRIC", &TypeIds::ELECTRIC}, {"PSYCHIC", &TypeIds::PSYCHIC},
                      {"ICE", &TypeIds::ICE},       {"DRAGON", &TypeIds::DRAGON},     {"DARK", &TypeIds::DARK},
                      {"FAIRY", &TypeIds::FAIRY}};
  T = TypeIds();
  for (const auto& t : kTypes) {
    const uint32_t h = symbol_hash(t.sym);
    for (int i = 0; i < data->type_total(); ++i)
      if (data->type_hash(static_cast<uint8_t>(i)) == h) T.*(t.field) = i;
  }
  const uint16_t struggle_id = data->move_by_hash("STRUGGLE"_h);
  make_move(struggle, struggle_id, -1, -1);
  struggle.total_pp = 0;
  struggle.info.type = kNoType;  // PokeBattle_Struggle: @type nil, typeless damage
  struggle.info.flags = 0;       // @flags ""
  for (int i = 0; i < kMaxBattlers; ++i) {
    battlers[i] = Battler();
    battlers[i].battle = this;
    battlers[i].index = i;
    battlers[i].init_blank();
    battlers[i].init_effects(false);
    clear_choice(i);
  }
}

int Battle::able_count(int idx) const {
  int n = 0;
  for (int i = 0; i < party_count[idx & 1]; ++i)
    if (able(party[idx & 1][i])) ++n;
  return n;
}

Battler* Battle::find_battler(int idx_party, int idx_other) {
  for (Battler& b : battlers)
    if (!b.fainted() && !b.opposes(idx_other) && b.pokemon_index == idx_party) return &b;
  return nullptr;
}

const char* Battle::this_ex(int idx, int idx_party) {
  char* out = scratch();
  const char* nm = mon_name(party_of(idx)[idx_party]);
  if (opposes(idx)) {
    format(out, kMsgBytes, trainer_battle() ? "The opposing {1}" : "The wild {1}", nm);
    return out;
  }
  if (!owned_by_player(idx)) {
    format(out, kMsgBytes, "The ally {1}", nm);
    return out;
  }
  return nm;
}

const char* Battle::owner_name(int idx) const {
  const Trainer* t = owner(idx);
  return t ? t->full_name : player_name;
}

Weather Battle::pb_weather() const {
  for (const Battler& b : battlers)
    if (!b.fainted() && b.has_active_ability_any({"CLOUDNINE"_h, "AIRLOCK"_h})) return Weather::None;
  return weather;
}

void Battle::weather_animation() {
  switch (weather) {
    // The game asks for "Sun", which it hasn't got; this is the one it means.
    case Weather::Sun: return common_animation("Sunny");
    case Weather::Rain: return common_animation("Rain");
    case Weather::Sandstorm: return common_animation("Sandstorm");
    case Weather::Hail: return common_animation("Hail");
    case Weather::HarshSun: return common_animation("HarshSun");
    case Weather::HeavyRain: return common_animation("HeavyRain");
    case Weather::StrongWinds: return common_animation("StrongWinds");
    case Weather::ShadowSky: return common_animation("ShadowSky");
    default: return;
  }
}

void Battle::terrain_animation() {
  switch (terrain) {
    case Terrain::Electric: return common_animation("ElectricTerrain");
    case Terrain::Grassy: return common_animation("GrassyTerrain");
    case Terrain::Misty: return common_animation("MistyTerrain");
    case Terrain::Psychic: return common_animation("PsychicTerrain");
    default: return;
  }
}

void Battle::start_weather(Battler* user, Weather w, bool fixed_duration) {
  if (weather == w) return;
  weather = w;
  weather_duration = fixed_duration ? 5 : -1;
  if (fixed_duration && user && user->item_active()) weather_duration = item_weather_duration(*user, w, 5);
  weather_animation();
  if (user) hide_ability_splash(*user);
  switch (weather) {
    case Weather::Sun: display("The sunlight turned harsh!"); break;
    case Weather::Rain: display("It started to rain!"); break;
    case Weather::Sandstorm: display("A sandstorm brewed!"); break;
    case Weather::Hail: display("It started to hail!"); break;
    case Weather::HarshSun: display("The sunlight turned extremely harsh!"); break;
    case Weather::HeavyRain: display("A heavy rain began to fall!"); break;
    case Weather::StrongWinds: display("Mysterious strong winds are protecting Flying-type Pokémon!"); break;
    case Weather::ShadowSky: display("A shadow sky appeared!"); break;
    default: break;
  }
}

void Battle::start_terrain(Battler* user, Terrain t, bool fixed_duration) {
  if (terrain == t) return;
  terrain = t;
  terrain_duration = fixed_duration ? 5 : -1;
  if (fixed_duration && user && user->item_active()) terrain_duration = item_terrain_duration(*user, 5);
  terrain_animation();
  if (user) hide_ability_splash(*user);
  switch (terrain) {
    case Terrain::Electric: display("An electric current runs across the battlefield!"); break;
    case Terrain::Grassy: display("Grass grew to cover the battlefield!"); break;
    case Terrain::Misty: display("Mist swirled about the battlefield!"); break;
    case Terrain::Psychic: display("The battlefield got weird!"); break;
    default: break;
  }
  for (Battler& b : battlers)
    if (b.pokemon && !b.fainted()) b.item_terrain_check();
}

Battler* Battle::check_global_ability(uint32_t h) {
  for (Battler& b : battlers)
    if (!b.fainted() && b.has_active_ability(h)) return &b;
  return nullptr;
}

Battler* Battle::check_opposing_ability(uint32_t h, int idx) {
  for (Battler& b : battlers)
    if (!b.fainted() && b.opposes(idx) && b.has_active_ability(h)) return &b;
  return nullptr;
}

// --- start and end -----------------------------------------------------------

int Battle::start() {
  ensure_participants();
  // pbSetUpSides: every wild Pokémon, and each trainer's first able ones.
  int sent[2][kMaxTeams][3] = {}, counts[2][kMaxTeams] = {};
  for (int side = 0; side < 2; ++side) {
    int number = 0;
    for (int team = 0; team < team_count[side]; ++team) {
      int required = 0;
      for (int i = 0; i < side_size[side]; ++i) required += owner_index(i * 2 + side) == team;
      for (int i = team_start[side][team]; i < team_start[side][team + 1] && counts[side][team] < required; ++i) {
        if (!able(party[side][i])) continue;
        const int idx = 2 * number++ + side;
        clear_choice(idx);
        battlers[idx].present = true;
        battlers[idx].initialize(&party[side][i], i);
        used_in_battle[side][i] = true;
        // A wild one is there from the start: send_out never runs for it.
        if (wild && side == 1) set_seen(battlers[idx]);
        sent[side][team][counts[side][team]++] = idx;
      }
    }
  }
  scene->start_battle(*this);
  start_battle_send_out(sent, counts);
  announce_weather();
  on_active_all();
  battle_loop();
  return decision;
}

// pbStartBattleSendOut
void Battle::start_battle_send_out(const int (&sent)[2][kMaxTeams][3], const int (&counts)[2][kMaxTeams]) {
  if (wild) {
    static const char* const kAppeared[] = {"Oh! A wild {1} appeared!", "Oh! A wild {1} and {2} appeared!",
                                            "Oh! A wild {1}, {2} and {3} appeared!"};
    const int n = party_count[1] < 3 ? party_count[1] : 3;
    displayf(kAppeared[n - 1], mon_name(party[1][0]), n > 1 ? mon_name(party[1][1]) : nullptr,
             n > 2 ? mon_name(party[1][2]) : nullptr);
  } else {
    static const char* const kChallenged[] = {"You are challenged by {1}!", "You are challenged by {1} and {2}!",
                                              "You are challenged by {1}, {2} and {3}!"};
    displayf(kChallenged[team_count[1] - 1], opponents[0].full_name, opponents[1].full_name, opponents[2].full_name);
  }
  for (int side : {1, 0}) {
    if (side == 1 && wild) continue;
    char msg[kMsgBytes * 2] = {};
    int used = 0;
    // The other trainers' lines come first and the player's last.
    const auto line = [&](int team) {
      static const char* const kSent[] = {"{1} sent out {2}!", "{1} sent out {2} and {3}!",
                                          "{1} sent out {2}, {3} and {4}!"};
      static const char* const kGo[] = {"Go! {1}!", "Go! {1} and {2}!", "Go! {1}, {2} and {3}!"};
      const int n = counts[side][team];
      if (n == 0) return;
      const char* names[3] = {};
      for (int i = 0; i < n; ++i) names[i] = battlers[sent[side][team][i]].name;
      if (used > 0) msg[used++] = '\n';
      char* out = msg + used;
      const int room = static_cast<int>(sizeof(msg)) - used - 1;
      if (side == 0 && team == 0)
        format(out, room, kGo[n - 1], names[0], names[1], names[2]);
      else
        format(out, room, kSent[n - 1], side == 1 ? opponents[team].full_name : partner.full_name, names[0], names[1],
               names[2]);
      used += static_cast<int>(std::strlen(out));
    };
    for (int team = side == 0 ? 1 : 0; team < team_count[side]; ++team) line(team);
    if (side == 0) line(0);
    if (used > 0) display(msg);
    for (int team = side == 0 ? 1 : 0; team < team_count[side]; ++team)
      for (int i = 0; i < counts[side][team]; ++i) send_out(sent[side][team][i], true);
    if (side == 0)
      for (int i = 0; i < counts[0][0]; ++i) send_out(sent[0][0][i], true);
  }
}

// The overworld's weather goes on in the battle (no terrain does).
void Battle::announce_weather() {
  if (default_weather == Weather::None) return;
  weather = default_weather;
  weather_duration = -1;
  weather_animation();
  switch (weather) {
    case Weather::Sun: display("The sunlight is strong."); break;
    case Weather::Rain: display("It is raining."); break;
    case Weather::Sandstorm: display("A sandstorm is raging."); break;
    case Weather::Hail: display("Hail is falling."); break;
    case Weather::StrongWinds: {  // pbApplyBattleStartWeatherEffects
      const int side = wind_side >= 0 ? wind_side : random(2);
      side_effects[side][Tailwind] = 4;
      display(side == 0 ? "The wind is blowing from your side." : "The wind is blowing from the opponent's side.");
      break;
    }
    default: break;
  }
}

void Battle::battle_loop() {
  turn_count = 0;
  for (;;) {
    command_phase();
    if (decision > 0) break;
    attack_phase();
    if (decision > 0) break;
    end_of_round_phase();
    if (decision == 0 && turn_limit > 0 && turn_count >= turn_limit) decision = 5;
    if (decision > 0) break;
    ++turn_count;
  }
  end_of_battle();
}

void Battle::end_of_battle() {
  const int old = decision;
  if (decision == 1 && wild && caught_count > 0) decision = 4;
  switch (old) {
    case 1:
      if (trainer_battle()) {
        scene->trainer_battle_success();
        static const char* const kDefeated[] = {"You defeated {1}!", "You defeated {1} and {2}!",
                                                "You defeated {1}, {2} and {3}!"};
        displayf(kDefeated[team_count[1] - 1], opponents[0].full_name, opponents[1].full_name,
                 opponents[2].full_name);
        for (int i = 0; i < team_count[1]; ++i) {
          scene->show_opponent(i);
          display(opponents[i].lose_text[0] ? opponents[i].lose_text : "...");
        }
      }
      if (decision != 4) gain_money();
      break;
    case 2:
    case 5:
      if (internal_battle) {
        display("You have no more Pokémon that can fight!");
        static const char* const kLost[] = {"You lost against {1}!", "You lost against {1} and {2}!",
                                            "You lost against {1}, {2} and {3}!"};
        if (trainer_battle())
          displayf(kLost[team_count[1] - 1], opponents[0].full_name, opponents[1].full_name, opponents[2].full_name);
        lose_money();
        if (!can_lose) display("You blacked out!");
      } else if (decision == 2 && trainer_battle()) {
        for (int i = 0; i < team_count[1]; ++i) {
          scene->show_opponent(i);
          display(opponents[i].win_text[0] ? opponents[i].win_text : "...");
        }
      }
      break;
    default:
      break;
  }
  // Items used up for this battle only (Knock Off, stolen by a trainer) come
  // back; upstream does this last, but a catch can't change it.
  for (int i = 0; i < party_count[0]; ++i) party[0][i].item = data->item_number(initial_items[0][i]);
  if (internal_battle) record_and_store_caught();
  scene->end_battle(decision);
  for (Battler& b : battlers)
    if (b.ability_active()) ability_on_switch_out(b, true);
}

constexpr int32_t kMaxMoney = 999999;  // Settings::MAX_MONEY

int Battle::max_level_in_team(int side, int team) const {
  int ret = 1;
  for (int i = team_start[side][team]; i < team_start[side][team + 1]; ++i)
    if (party[side][i].exists() && party[side][i].level > ret) ret = party[side][i].level;
  return ret;
}

int64_t Battle::prize_money() const {
  int64_t prize = 0;
  for (int i = 0; i < team_count[1]; ++i) prize += static_cast<int64_t>(max_level_in_team(1, i)) * opponents[i].base_money;
  if (field_effects[AmuletCoin]) prize *= 2;
  if (field_effects[HappyHour]) prize *= 2;
  return prize;
}

void Battle::gain_money() {
  if (!internal_battle || !money_gain || !money) return;
  if (trainer_battle()) {
    const int64_t prize = prize_money();
    const int32_t old = *money;
    *money = static_cast<int32_t>(old + prize > kMaxMoney ? kMaxMoney : old + prize);
    if (*money > old) {
      char n[16];
      std::snprintf(n, sizeof n, "%d", static_cast<int>(*money - old));
      displayf("You got ${1} for winning!", n);
    }
  }
  if (field_effects[PayDay] > 0) {
    int64_t gain = field_effects[PayDay];
    if (field_effects[AmuletCoin]) gain *= 2;
    if (field_effects[HappyHour]) gain *= 2;
    const int32_t old = *money;
    *money = static_cast<int32_t>(old + gain > kMaxMoney ? kMaxMoney : old + gain);
    if (*money > old) {
      char n[16];
      std::snprintf(n, sizeof n, "%d", static_cast<int>(*money - old));
      displayf("You picked up ${1}!", n);
    }
  }
}

void Battle::lose_money() {
  if (!internal_battle || !money_gain || !money) return;
  static const int kMultiplier[] = {8, 16, 24, 36, 48, 64, 80, 100, 120};
  const int i = badge_count < 8 ? badge_count : 8;
  int32_t lost = max_level_in_team(0, 0) *  // the player's own, not the partner's
                  kMultiplier[i];
  if (lost > *money) lost = *money;
  *money -= lost;
  if (lost > 0) {
    char n[16];
    std::snprintf(n, sizeof n, "%d", static_cast<int>(lost));
    displayf(trainer_battle() ? "You gave ${1} to the winner..." : "You panicked and dropped ${1}...", n);
  }
}

void Battle::judge() {
  const bool f1 = all_fainted(0), f2 = all_fainted(1);
  if (f1 && f2)
    decision = 5;
  else if (f1)
    decision = 2;
  else if (f2)
    decision = 1;
}

// --- priority ----------------------------------------------------------------

void Battle::calculate_priority(bool full, int only) {
  bool rearrange = false;
  if (full) {
    priority_trick_room_ = field_effects[TrickRoom] > 0;
    const int slots = battler_slots();
    int order[kMaxBattlers];
    for (int i = 0; i < slots; ++i) order[i] = i;
    for (int i = 0; i < slots - 1; ++i) {
      const int r = i + random(slots - i);
      const int t = order[i];
      order[i] = order[r];
      order[r] = t;
    }
    priority_count_ = 0;
    for (int i = 0; i < slots; ++i) {
      Battler& b = battlers[i];
      if (!b.present) continue;
      PriorityEntry e{&b, b.pb_speed(), 0, 0, order[i]};
      if (choices[i].kind == Choice::UseMove || choices[i].kind == Choice::Shift) {
        if (choices[i].kind == Choice::UseMove) {
          int pri = choices[i].move->info.priority;
          if (b.ability_active() && b.ability == "PRANKSTER"_h && mv::status_move(*choices[i].move)) ++pri;
          if (b.ability_active() && b.ability == "GALEWINGS"_h && b.hp == b.totalhp && choices[i].move->info.type == T.FLYING)
            ++pri;
          e.pri = pri;
          choices[i].priority = pri;
        }
        if (b.ability_active() && b.ability == "STALL"_h) {
          e.sub_pri = -1;
          b.effects[PriorityAbility] = 1;
          b.effects[PriorityItem] = 0;
        }
        // Quick Claw, Custap Berry, Lagging Tail, Full Incense
        if (b.item_active()) {
          const int by_ability = e.sub_pri;
          e.sub_pri = item_priority_bracket(b, by_ability);
          if (e.sub_pri != by_ability) {
            b.effects[PriorityAbility] = 0;
            b.effects[PriorityItem] = 1;
          }
        }
      }
      priority_[priority_count_++] = e;
    }
    rearrange = true;
  } else {
    if ((field_effects[TrickRoom] > 0) != priority_trick_room_) {
      rearrange = true;
      priority_trick_room_ = field_effects[TrickRoom] > 0;
    }
    for (int i = 0; i < priority_count_; ++i) {
      PriorityEntry& e = priority_[i];
      if (only >= 0 && e.b->index != only) continue;
      const int old = e.speed;
      e.speed = e.b->pb_speed();
      if (e.speed != old) rearrange = true;
    }
  }
  if (rearrange) sort_priority(priority_, priority_count_, false);
}

void Battle::sort_priority(PriorityEntry* list, int n, bool only_speed) const {
  const auto before = [&](const PriorityEntry& a, const PriorityEntry& b) {
    if (!only_speed) {
      if (a.pri != b.pri) return a.pri > b.pri;
      if (a.sub_pri != b.sub_pri) return a.sub_pri > b.sub_pri;
    }
    if (a.speed == b.speed) return a.random > b.random;
    return !only_speed && priority_trick_room_ ? a.speed < b.speed : a.speed > b.speed;
  };
  for (int i = 1; i < n; ++i) {
    const PriorityEntry e = list[i];
    int k = i;
    for (; k > 0 && before(e, list[k - 1]); --k) list[k] = list[k - 1];
    list[k] = e;
  }
}

int Battle::priority(Battler** out, bool only_speed_sort) {
  int n = 0;
  if (only_speed_sort) {
    PriorityEntry tmp[kMaxBattlers];
    for (int i = 0; i < priority_count_; ++i) tmp[i] = priority_[i];
    sort_priority(tmp, priority_count_, true);
    for (int i = 0; i < priority_count_; ++i) out[n++] = tmp[i].b;
  } else {
    for (int i = 0; i < priority_count_; ++i)
      if (!priority_[i].b->fainted()) out[n++] = priority_[i].b;
  }
  return n;
}

// --- choosing moves ------------------------------------------------------------

bool Battle::can_choose_move(int idx, int slot, bool show, bool sleep_talk) {
  Battler& b = battlers[idx];
  if (slot < 0 || slot >= b.move_count) return false;
  Move& m = b.moves[slot];
  if (m.pp == 0 && m.total_pp > 0 && !sleep_talk) {
    if (show) display("There's no PP left for this move!");
    return false;
  }
  if (b.effects[Encore] > 0) {
    const int e = b.encored_move_index();
    if (e >= 0 && slot != e) return false;
  }
  return b.can_choose_move(m, true, show, sleep_talk);
}

bool Battle::can_choose_any_move(int idx, bool sleep_talk) {
  Battler& b = battlers[idx];
  for (int i = 0; i < b.move_count; ++i) {
    Move& m = b.moves[i];
    if (m.pp == 0 && m.total_pp > 0 && !sleep_talk) continue;
    if (b.effects[Encore] > 0) {
      const int e = b.encored_move_index();
      if (e >= 0 && i != e) continue;
    }
    if (!b.can_choose_move(m, true, false, sleep_talk)) continue;
    return true;
  }
  return false;
}

bool Battle::auto_choose_move(int idx, bool show) {
  Battler& b = battlers[idx];
  if (b.fainted()) {
    clear_choice(idx);
    return true;
  }
  const int e = b.encored_move_index();
  if (e >= 0 && can_choose_move(idx, e, false)) {
    choices[idx] = Choice{Choice::UseMove, e, &b.moves[e], -1, 0};
    if (single_battle() || !owned_by_player(idx)) return true;
    if (show) displayf("{1} has to use {2}!", b.name, b.moves[e].info.name);
    return choose_target(idx, b.moves[e]);
  }
  if (owned_by_player(idx) && show) displayf("{1} has no moves left!", b.name);
  choices[idx] = Choice{Choice::UseMove, -1, &struggle, -1, 0};
  return true;
}

bool Battle::register_move(int idx, int slot, bool show) {
  if (!can_choose_move(idx, slot, show)) return false;
  choices[idx] = Choice{Choice::UseMove, slot, &battlers[idx].moves[slot], -1, 0};
  return true;
}

bool Battle::choose_target(int idx, const Move& m) {
  const int t = scene->choose_target(*this, idx, mv::target(m, battlers[idx]));
  if (t < 0) return false;
  register_target(idx, t);
  return true;
}

void Battle::clear_choice(int idx) { choices[idx] = Choice{Choice::None, 0, nullptr, -1, 0}; }

bool Battle::chose_move_function(int idx, uint16_t code) {
  if (battlers[idx].fainted()) return false;
  return choices[idx].kind == Choice::UseMove && choices[idx].move && choices[idx].move->code == code;
}

bool Battle::can_show_commands(int idx) {
  Battler& b = battlers[idx];
  if (b.fainted()) return false;
  if (b.using_multi_turn_attack()) return false;
  return true;
}

bool Battle::can_show_fight_menu(int idx) {
  Battler& b = battlers[idx];
  if (b.effects[Encore] > 0) return false;
  for (int i = 0; i < b.move_count; ++i)
    if (can_choose_move(idx, i, false)) return true;
  return false;
}

// --- command phase -----------------------------------------------------------

void Battle::command_phase() {
  scene->begin_command_phase();
  for (int i = 0; i < kMaxBattlers; ++i)
    if (can_show_commands(i)) clear_choice(i);
  command_phase_loop(true);
  if (decision != 0) return;
  command_phase_loop(false);
}

void Battle::command_phase_loop(bool is_player) {
  int actioned[kMaxBattlers];  // who has been given an action, in order
  int n = 0;
  for (int idx = 0; idx < kMaxBattlers; ++idx) {
    if (decision != 0) break;
    if (!battlers[idx].present || owned_by_player(idx) != is_player) continue;
    if (choices[idx].kind != Choice::None) continue;
    if (!can_show_commands(idx)) continue;
    if (!owned_by_player(idx)) {
      ai->choose_command(*this, idx);
      continue;
    }
    actioned[n++] = idx;
    for (;;) {
      const int cmd = scene->command_menu(*this, idx, n == 1);
      if (cmd > 0 && battlers[idx].effects[SkyDrop] >= 0) {
        displayf("Sky Drop won't let {1} go!", battlers[idx].this_name(true));
        continue;
      }
      bool done = false;
      if (cmd == 0) {
        done = fight_menu(idx);
      } else if (cmd == 1) {
        done = item_menu(idx, n == 1);
        // A ball uses all of this round's actions (pbItemUsesAllActions?).
        if (done && is_poke_ball(choices[idx].item)) return;
      } else if (cmd == 2) {
        const int p = party_screen(idx, false, true, true);
        done = p >= 0;
      } else if (cmd == 3) {
        done = run(idx) != 0;
        if (done) return;
      } else if (cmd == -1) {  // back to the Pokémon before
        if (n <= 1) continue;
        idx = actioned[n - 2] - 1;  // the loop's ++ makes it that one again
        cancel_choice(idx + 1);
        n -= 2;
        break;
      }
      if (done) break;
      cancel_choice(idx);
    }
  }
}

bool Battle::fight_menu(int idx) {
  if (!can_show_fight_menu(idx)) return auto_choose_move(idx);
  for (;;) {
    const int cmd = scene->fight_menu(*this, idx);
    if (cmd == -3 && can_shift(idx)) {
      choices[idx] = Choice{Choice::Shift, 0, nullptr, -1, 0};
      return true;
    }
    if (cmd < 0) return false;
    if (cmd >= battlers[idx].move_count) continue;
    if (!register_move(idx, cmd)) continue;
    if (!single_battle() && !choose_target(idx, battlers[idx].moves[cmd])) continue;
    return true;
  }
}

int Battle::party_screen(int idx, bool lax_only, bool can_cancel, bool should_register) {
  for (;;) {
    const int p = scene->party_screen(*this, idx, can_cancel);
    if (p < 0 && can_cancel) return -1;
    if (lax_only ? !can_switch_lax(idx, p) : !can_switch(idx, p)) continue;
    if (should_register && (p < 0 || !register_switch(idx, p))) continue;
    return p;
  }
}

bool Battle::register_switch(int idx, int idx_party) {
  if (!can_switch(idx, idx_party)) return false;
  choices[idx] = Choice{Choice::SwitchOut, idx_party, nullptr, -1, 0};
  return true;
}

void Battle::cancel_choice(int idx) {
  return_unused_item(idx);
  clear_choice(idx);
}


// --- switching -----------------------------------------------------------------

bool Battle::can_switch_lax(int idx, int idx_party) {
  if (idx_party < 0) return true;
  if (idx_party >= party_size(idx)) return false;
  const Pokemon& p = party_of(idx)[idx_party];
  if (!is_owner(idx, idx_party) || !able(p)) return false;
  if (find_battler(idx_party, idx)) return false;
  return true;
}

bool Battle::can_switch(int idx, int idx_party) {
  if (!can_switch_lax(idx, idx_party)) return false;
  Battler& b = battlers[idx];
  // Somebody else is already changing to that one.
  for (const Battler& o : battlers)
    if (!o.fainted() && !o.opposes(idx) && choices[o.index].kind == Choice::SwitchOut &&
        choices[o.index].index == idx_party)
      return false;
  if (b.fainted()) return true;
  if (b.has_type(T.GHOST)) return true;  // MORE_TYPE_EFFECTS
  if (b.item_active() && item_certain_switching(b)) return true;
  if (b.effects[Trapping] > 0 || b.effects[MeanLook] >= 0 || b.effects[Ingrain] || field_effects[FairyLock] > 0)
    return false;
  for (Battler& o : battlers)
    if (!o.fainted() && o.opposes(idx) && o.ability_active() && ability_trapping_target(o, b)) return false;
  return true;
}

bool Battle::can_choose_non_active(int idx) {
  for (int i = 0; i < party_size(idx); ++i)
    if (can_switch_lax(idx, i)) return true;
  return false;
}

int Battle::switch_in_between(int idx, bool lax, bool can_cancel) {
  if (owned_by_player(idx)) return party_screen(idx, lax, can_cancel, false);
  return ai->choose_new_enemy(*this, idx);
}

void Battle::eor_switch(bool favor_draws) {
  if (decision > 0 && !favor_draws) return;
  if (decision == 5 && favor_draws) return;
  judge();
  if (decision > 0) return;
  for (;;) {
    bool switched[kMaxBattlers] = {};
    bool any = false;
    for (int idx = 0; idx < kMaxBattlers; ++idx) {
      Battler& b = battlers[idx];
      if (!b.present || !b.fainted()) continue;
      if (!can_choose_non_active(idx)) continue;
      if (!owned_by_player(idx)) {
        if (wild && opposes(idx)) continue;
        const int p = switch_in_between(idx);
        // Only in single battles, and before the foe's next one comes out.
        if (internal_battle && switch_style && trainer_battle() && side_size[0] == 1 && opposes(idx) &&
            !battlers[0].fainted() && !switched[0] && can_choose_non_active(0) && battlers[0].effects[Outrage] == 0 &&
            offer_switch(idx, p))
          switched[0] = true;
        recall_and_replace(idx, p);
        switched[idx] = any = true;
      } else if (trainer_battle()) {
        const int p = switch_in_between(idx, true);
        recall_and_replace(idx, p);
        switched[idx] = any = true;
      } else {
        bool sw = true;
        if (!display_confirm("Use next Pokémon?")) sw = run(idx, true) <= 0;
        if (sw) {
          const int p = switch_in_between(idx, true);
          recall_and_replace(idx, p);
          switched[idx] = any = true;
        }
      }
    }
    if (!any) break;
    Battler* prio[kMaxBattlers];
    const int n = priority(prio, true);
    for (int i = 0; i < n; ++i)
      if (switched[prio[i]->index]) prio[i]->effects_on_switch_in(true);
  }
}


// "Will you switch your Pokémon?" (pbEORSwitch); true if the player did.
bool Battle::offer_switch(int foe, int idx_party) {
  char q[kMsgBytes];
  const char* who = owner_name(foe);
  if (hard) format(q, sizeof q, "{1} is about to send in a new Pokémon. Will you switch your Pokémon?", who);
  else format(q, sizeof q, "{1} is about to send in {2}. Will you switch your Pokémon?", who, replacement_name(foe, idx_party));
  if (!display_confirm(q)) return false;
  const int p = switch_in_between(0, false, true);
  if (p < 0) return false;
  message_on_recall(battlers[0]);
  recall_and_replace(0, p);
  return true;
}

void Battle::recall_and_replace(int idx, int idx_party, bool random_replacement, bool baton_pass) {
  if (!battlers[idx].fainted()) scene->recall(idx);
  battlers[idx].abilities_on_switch_out();
  if (!random_replacement) messages_on_replace(idx, idx_party);
  replace(idx, idx_party, baton_pass);
}

void Battle::message_on_recall(Battler& b) {
  if (b.owned_by_player()) {
    if (b.hp <= b.totalhp / 4)
      displayf("Good job, {1}! Come back!", b.name);
    else if (b.hp <= b.totalhp / 2)
      displayf("OK, {1}! Come back!", b.name);
    else if (b.turn_count >= 5)
      displayf("{1}, that's enough! Come back!", b.name);
    else if (b.turn_count >= 2)
      displayf("{1}, come back!", b.name);
    else
      displayf("{1}, switch out! Come back!", b.name);
  } else {
    displayf("{1} withdrew {2}!", owner_name(b.index), b.name);
  }
}

// The name to announce: with Illusion, that of the team's last Pokémon.
const char* Battle::replacement_name(int idx, int idx_party) {
  const Pokemon* p = &party_of(idx)[idx_party];
  if (p->ability != kNone16 && data->ability_hash(p->ability) == "ILLUSION"_h) {
    const int last = last_in_team(idx);
    if (last >= 0) p = &party_of(idx)[last];
  }
  return mon_name(*p);
}

void Battle::messages_on_replace(int idx, int idx_party) {
  const char* nm = replacement_name(idx, idx_party);
  if (owned_by_player(idx)) {
    const Battler& o = *battlers[idx].direct_opposing();
    if (o.fainted() || o.hp == o.totalhp)
      displayf("You're in charge, {1}!", nm);
    else if (o.hp >= o.totalhp / 2)
      displayf("Go for it, {1}!", nm);
    else if (o.hp >= o.totalhp / 4)
      displayf("Just a little more! Hang in there, {1}!", nm);
    else
      displayf("Your opponent's weak! Get 'em, {1}!", nm);
  } else {
    displayf("{1} sent out {2}!", owner_name(idx), nm);
  }
}

void Battle::replace(int idx, int idx_party, bool baton_pass) {
  const int old = battlers[idx].pokemon_index;
  battlers[idx].initialize(&party_of(idx)[idx_party], idx_party, baton_pass);
  int* order = party_order[idx & 1];
  if (old >= 0) {
    const int t = order[idx_party];
    order[idx_party] = order[old];
    order[old] = t;
  }
  send_out(idx, false);
}

int Battle::last_in_team(int idx) const {
  const int* order = party_order[idx & 1];
  int ret = -1;
  const int side = idx & 1, team = owner_index(idx);
  for (int i = team_start[side][team]; i < team_start[side][team + 1]; ++i)
    if (ret < 0 || order[i] > order[ret]) ret = i;
  return ret;
}

void Battle::set_seen(const Battler& b) {
  if (internal_battle && peer && b.pokemon) peer->set_seen(b.display_pokemon()->species_id(data->nb_pokemon()));
}

void Battle::send_out(int idx, bool start_battle) {
  scene->send_out(battlers[idx], start_battle);
  if (!owned_by_player(idx)) set_seen(battlers[idx]);
  used_in_battle[idx & 1][battlers[idx].pokemon_index] = true;
}

void Battle::on_active_all() {
  calculate_priority(true);
  Battler* prio[kMaxBattlers];
  const int n = priority(prio, true);
  for (int i = 0; i < n; ++i) prio[i]->effects_on_switch_in(true);
  calculate_priority();
}

bool Battle::on_active_one(Battler& b) {
  if (b.fainted()) return false;
  if (!b.opposes() && (b.item == "AMULETCOIN"_h || b.item == "LUCKINCENSE"_h)) field_effects[AmuletCoin] = 1;
  for (Battler& x : battlers)
    if (!x.fainted()) x.update_participants();
  int32_t* pos = pos_effects[b.index];
  if (pos[HealingWish] || pos[LunarDance]) {
    if (pos[HealingWish]) displayf("The healing wish came true for {1}!", b.this_name(true));
    if (pos[HealingWish]) {
      b.recover_hp(b.totalhp);
      b.cure_status(false);
    }
    if (pos[LunarDance]) {
      displayf("{1} became cloaked in mystical moonlight!", b.this_name());
      b.recover_hp(b.totalhp);
      b.cure_status(false);
      for (int i = 0; i < b.move_count; ++i) b.moves[i].pp = b.moves[i].total_pp;
    }
    pos[HealingWish] = pos[LunarDance] = 0;
  }
  const int side = b.own_side();
  if (side_effects[side][StealthRock] && b.takes_indirect_damage() && T.ROCK >= 0) {
    int ts[3];
    const int n = b.types(ts, true);
    int eff = 1;
    for (int i = 0; i < 3; ++i) eff *= i < n ? data->effectiveness(T.ROCK, ts[i]) : 2;
    if (eff != 0) {
      const double f = static_cast<double>(eff) / kNormalEffective;
      const int old = b.hp;
      b.reduce_hp(b.totalhp * f / 8, false);
      displayf("Pointed stones dug into {1}!", b.this_name());
      b.item_hp_heal_check();
      if (b.abilities_on_damage_taken(old)) return on_active_one(b);
    }
  }
  if (side_effects[side][Spikes] > 0 && b.takes_indirect_damage() && !b.airborne()) {
    static const int kDiv[3] = {8, 6, 4};
    const int old = b.hp;
    b.reduce_hp(b.totalhp / kDiv[side_effects[side][Spikes] - 1], false);
    displayf("{1} is hurt by the spikes!", b.this_name());
    b.item_hp_heal_check();
    if (b.abilities_on_damage_taken(old)) return on_active_one(b);
  }
  if (side_effects[side][ToxicSpikes] > 0 && !b.fainted() && !b.airborne()) {
    if (b.has_type(T.POISON)) {
      side_effects[side][ToxicSpikes] = 0;
      displayf("{1} absorbed the poison spikes!", b.this_name());
    } else if (b.can_poison(nullptr, false)) {
      char buf[kMsgBytes];
      if (side_effects[side][ToxicSpikes] == 2) {
        format(buf, sizeof(buf), "{1} was badly poisoned by the poison spikes!", b.this_name());
        b.poison(nullptr, buf, true);
      } else {
        format(buf, sizeof(buf), "{1} was poisoned by the poison spikes!", b.this_name());
        b.poison(nullptr, buf);
      }
    }
  }
  if (side_effects[side][StickyWeb] && !b.fainted() && !b.airborne()) {
    displayf("{1} was caught in a sticky web!", b.this_name());
    if (b.can_lower_stat_stage(kSpeed)) {
      b.lower_stat_stage(kSpeed, 1, nullptr);
      b.item_stat_restore_check();
    }
  }
  if (b.fainted()) {
    b.faint();
    gain_exp();
    judge();
    return false;
  }
  return true;
}

// --- attack phase ----------------------------------------------------------------

void Battle::attack_phase() {
  scene->begin_attack_phase();
  for (int i = 0; i < kMaxBattlers; ++i) {
    Battler& b = battlers[i];
    if (!b.present) continue;
    if (!b.fainted()) ++b.turn_count;
    if (choices[i].kind != Choice::UseMove && choices[i].kind != Choice::Shift &&
        choices[i].kind != Choice::SwitchOut) {
      b.effects[DestinyBond] = 0;
      b.effects[Grudge] = 0;
    }
    if (!chose_move_function(i, 0x093)) b.effects[Rage] = 0;
  }
  calculate_priority(true);
  Battler* prio[kMaxBattlers];
  // pbAttackPhasePriorityChangeMessages (no ability in scope has one)
  int n = priority(prio);
  for (int i = 0; i < n; ++i)
    if (prio[i]->effects[PriorityItem] && prio[i]->item_active()) item_priority_use(*prio[i]);
  // pbAttackPhaseSwitch
  n = priority(prio);
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (choices[b.index].kind != Choice::SwitchOut || b.fainted()) continue;
    const int idx_new = choices[b.index].index;
    b.last_move_failed = false;
    last_move_user = b.index;
    message_on_recall(b);
    pursuit(b.index);
    if (decision > 0) return;
    recall_and_replace(b.index, idx_new);
    b.effects_on_switch_in(true);
  }
  if (decision > 0) return;
  attack_phase_items();
  if (decision > 0) return;
  // pbAttackPhaseMoves
  n = priority(prio);
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (choices[b.index].kind != Choice::UseMove || b.fainted()) continue;
    if (b.moved_this_round()) continue;
    mv::display_charge_message(*choices[b.index].move, b);
  }
  for (;;) {
    n = priority(prio);
    bool advance = false;
    for (int i = 0; i < n && !advance; ++i) {
      Battler& b = *prio[i];
      if (!b.effects[MoveNext] || b.fainted()) continue;
      if (choices[b.index].kind != Choice::UseMove && choices[b.index].kind != Choice::Shift) continue;
      if (b.moved_this_round()) continue;
      advance = b.process_turn();
    }
    if (decision > 0) return;
    if (advance) continue;
    for (int i = 0; i < n && !advance; ++i) {
      Battler& b = *prio[i];
      if (b.effects[Quash] > 0 || b.fainted()) continue;
      if (choices[b.index].kind != Choice::UseMove && choices[b.index].kind != Choice::Shift) continue;
      if (b.moved_this_round()) continue;
      advance = b.process_turn();
    }
    if (decision > 0) return;
    if (advance) continue;
    for (int level = 1;; ++level) {
      bool more = false;
      for (int i = 0; i < n; ++i) {
        Battler& b = *prio[i];
        more |= b.effects[Quash] > level;
        if (b.effects[Quash] != level || b.fainted()) continue;
        if (choices[b.index].kind != Choice::UseMove && choices[b.index].kind != Choice::Shift) continue;
        if (b.moved_this_round()) continue;
        advance = b.process_turn();
        break;
      }
      if (advance || !more) break;
    }
    if (decision > 0) return;
    if (advance) continue;
    for (int i = 0; i < n && !advance; ++i) {
      Battler& b = *prio[i];
      if (!b.fainted() && !b.moved_this_round())
        advance = choices[b.index].kind == Choice::UseMove || choices[b.index].kind == Choice::Shift;
    }
    if (advance) continue;
    break;
  }
}

void Battle::pursuit(int idx_switcher) {
  switching = true;
  Battler* prio[kMaxBattlers];
  const int n = priority(prio);
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || !b.opposes(idx_switcher)) continue;
    if (b.moved_this_round() || !chose_move_function(b.index, 0x088)) continue;
    if (!move_can_target(b.index, idx_switcher, mv::target(*choices[b.index].move, b))) continue;
    if (!can_choose_move(b.index, choices[b.index].index, false)) continue;
    if (b.status == Status::Sleep || b.status == Status::Frozen) continue;
    if (b.effects[SkyDrop] >= 0) continue;
    if (b.has_active_ability("TRUANT"_h) && b.effects[Truant]) continue;
    choices[b.index].target = idx_switcher;
    if (b.process_turn(false)) b.effects[Pursuit] = 1;
    if (decision > 0 || battlers[idx_switcher].fainted()) break;
  }
  switching = false;
}

// --- end of round ----------------------------------------------------------------

void Battle::eor_weather(Battler** prio, int n) {
  if (weather_duration > 0) --weather_duration;
  if (weather_duration == 0) {
    switch (weather) {
      case Weather::Sun: display("The sunlight faded."); break;
      case Weather::Rain: display("The rain stopped."); break;
      case Weather::Sandstorm: display("The sandstorm subsided."); break;
      case Weather::Hail: display("The hail stopped."); break;
      case Weather::ShadowSky: display("The shadow sky faded."); break;
      default: break;
    }
    weather = Weather::None;
    if (default_weather != Weather::None) start_weather(nullptr, default_weather);
    if (weather == Weather::None) return;
  }
  weather_animation();
  switch (weather) {
    case Weather::Sandstorm: display("The sandstorm is raging."); break;
    case Weather::Hail: display("The hail is crashing down."); break;
    case Weather::ShadowSky: display("The shadow sky continues."); break;
    default: break;
  }
  const Weather cur = pb_weather();
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.ability_active()) {
      ability_eor_weather(b, cur);
      if (b.fainted()) b.faint();
    }
    if (cur == Weather::Sandstorm) {
      if (!b.takes_sandstorm_damage()) continue;
      displayf("{1} is buffeted by the sandstorm!", b.this_name());
      b.reduce_hp(b.totalhp / 16, false);
      b.item_hp_heal_check();
      if (b.fainted()) b.faint();
    } else if (cur == Weather::Hail) {
      if (!b.takes_hail_damage()) continue;
      displayf("{1} is buffeted by the hail!", b.this_name());
      b.reduce_hp(b.totalhp / 16, false);
      b.item_hp_heal_check();
      if (b.fainted()) b.faint();
    }
  }
}

void Battle::eor_terrain() {
  if (terrain_duration > 0) --terrain_duration;
  if (terrain != Terrain::None && terrain_duration == 0) {
    switch (terrain) {
      case Terrain::Electric: display("The electric current disappeared from the battlefield!"); break;
      case Terrain::Grassy: display("The grass disappeared from the battlefield!"); break;
      case Terrain::Misty: display("The mist disappeared from the battlefield!"); break;
      case Terrain::Psychic: display("The weirdness disappeared from the battlefield!"); break;
      default: break;
    }
    terrain = Terrain::None;
    if (default_terrain != Terrain::None) start_terrain(nullptr, default_terrain, false);
    if (terrain == Terrain::None) return;
  }
  terrain_animation();
  switch (terrain) {
    case Terrain::Electric: display("An electric current is running across the battlefield."); break;
    case Terrain::Grassy: display("Grass is covering the battlefield."); break;
    case Terrain::Misty: display("Mist is swirling about the battlefield."); break;
    case Terrain::Psychic: display("The battlefield is weird."); break;
    default: break;
  }
}

void Battle::eor_count_down_side(int side, SideEffect e, const char* msg) {
  if (side_effects[side][e] > 0) {
    --side_effects[side][e];
    if (side_effects[side][e] == 0) display(msg);
  }
}

void Battle::eor_count_down_field(FieldEffect e, const char* msg) {
  if (field_effects[e] > 0) {
    --field_effects[e];
    if (field_effects[e] == 0) display(msg);
  }
}

namespace {
// Aqua Ring and Ingrain, 30% more with Big Root.
int root_heal(const Battler& b) {
  const int gain = b.totalhp / 16;
  return b.has_active_item("BIGROOT"_h) ? static_cast<int>(gain * 1.3) : gain;
}
}  // namespace

// pbEORUseFutureSight
void Battle::eor_future_sight(int idx) {
  int32_t* pos = pos_effects[idx];
  if (pos[FutureSightCounter] == 0) return;
  if (--pos[FutureSightCounter] > 0) return;
  const int move = pos[FutureSightMove], user_idx = pos[FutureSightUserIndex];
  const int user_party = pos[FutureSightUserPartyIndex];
  pos[FutureSightMove] = pos[FutureSightUserIndex] = pos[FutureSightUserPartyIndex] = -1;
  if (move < 0 || battlers[idx].fainted()) return;
  Battler* user = nullptr;
  for (Battler& b : battlers) {
    if (b.fainted() || b.opposes(user_idx) || b.pokemon_index != user_party) continue;
    user = &b;
    break;
  }
  if (user && user->index == idx) return;
  Battler dummy;
  if (!user) {
    Pokemon& p = party_of(user_idx)[user_party];
    if (!able(p)) return;
    dummy.battle = this;
    dummy.index = user_idx;
    dummy.init_blank();
    dummy.init_effects(false);
    dummy.init_dummy_pokemon(&p, user_party);
    user = &dummy;
  }
  displayf("{1} took the {2} attack!", battlers[idx].this_name(), move_name(move));
  const bool failed = user->last_move_failed;
  future_sight = true;
  user->use_move_simple(move, idx);
  future_sight = false;
  user->last_move_failed = failed;
  if (battlers[idx].fainted()) battlers[idx].faint();
}

void Battle::end_of_round_phase() {
  end_of_round = true;
  scene->begin_end_of_round();
  calculate_priority();
  Battler* prio[kMaxBattlers];
  const int n = priority(prio, true);
  eor_weather(prio, n);
  for (int idx = 0; idx < kMaxBattlers; ++idx) eor_future_sight(idx);
  // Wish
  for (int idx = 0; idx < kMaxBattlers; ++idx) {
    int32_t* pos = pos_effects[idx];
    if (pos[Wish] == 0) continue;
    --pos[Wish];
    if (pos[Wish] > 0) continue;
    if (!battlers[idx].can_heal()) continue;
    const char* maker = this_ex(idx, pos[WishMaker]);
    battlers[idx].recover_hp(pos[WishAmount]);
    displayf("{1}'s wish came true!", maker);
  }
  // Sea of Fire (Fire Pledge with Grass Pledge)
  const Weather cur_weather = pb_weather();
  for (int side = 0; side < 2; ++side) {
    if (side_effects[side][SeaOfFire] == 0 || cur_weather == Weather::Rain || cur_weather == Weather::HeavyRain) continue;
    common_animation(side == 0 ? "SeaOfFire" : "SeaOfFireOpp");
    for (int i = 0; i < n; ++i) {
      Battler& b = *prio[i];
      if (b.opposes(side) || !b.takes_indirect_damage() || b.has_type(T.FIRE)) continue;
      const int old = b.hp;
      b.reduce_hp(b.totalhp / 8, false);
      displayf("{1} is hurt by the sea of fire!", b.this_name());
      b.item_hp_heal_check();
      b.abilities_on_damage_taken(old);
      if (b.fainted()) b.faint();
    }
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted()) continue;
    if (terrain == Terrain::Grassy && b.affected_by_terrain() && b.can_heal()) {
      b.recover_hp(b.totalhp / 16);
      displayf("{1}'s HP was restored.", b.this_name());
    }
    if (b.ability_active()) ability_eor_healing(b);
    if (b.item_active()) item_eor_healing(b);
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (!b.effects[AquaRing] || !b.can_heal()) continue;
    b.recover_hp(root_heal(b));
    displayf("Aqua Ring restored {1}'s HP!", b.this_name(true));
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (!b.effects[Ingrain] || !b.can_heal()) continue;
    b.recover_hp(root_heal(b));
    displayf("{1} absorbed nutrients with its roots!", b.this_name());
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.effects[LeechSeed] < 0) continue;
    if (!b.takes_indirect_damage()) continue;
    Battler& r = battlers[b.effects[LeechSeed]];
    if (r.fainted()) continue;
    const int old = b.hp, old_r = r.hp;
    common_animation("LeechSeed", &r, &b);
    const int loss = b.reduce_hp(b.totalhp / 8);
    char buf[kMsgBytes];
    format(buf, sizeof(buf), "{1}'s health is sapped by Leech Seed!", b.this_name());
    r.recover_hp_from_drain(loss, b, buf);
    if (r.hp < old_r) r.abilities_on_damage_taken(old_r);
    b.item_hp_heal_check();
    b.abilities_on_damage_taken(old);
    if (b.fainted()) b.faint();
    if (r.fainted()) r.faint();
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.status != Status::Poison) continue;
    if (b.status_count > 0) {
      ++b.effects[Toxic];
      if (b.effects[Toxic] > 15) b.effects[Toxic] = 15;
    }
    if (b.has_active_ability("POISONHEAL"_h)) {
      if (b.can_heal()) {
        show_ability_splash(b);
        b.recover_hp(b.totalhp / 8);
        displayf("{1}'s HP was restored.", b.this_name());
        hide_ability_splash(b);
      }
    } else if (b.takes_indirect_damage()) {
      const int old = b.hp;
      const int dmg = b.status_count == 0 ? b.totalhp / 8 : b.totalhp * b.effects[Toxic] / 16;
      b.reduce_hp(dmg, false);
      b.continue_status_message();
      b.item_hp_heal_check();
      b.abilities_on_damage_taken(old);
      if (b.fainted()) b.faint();
    }
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.status != Status::Burn || !b.takes_indirect_damage()) continue;
    const int old = b.hp;
    int dmg = b.totalhp / 8;  // gen 5
    if (b.has_active_ability("HEATPROOF"_h)) dmg = ruby_round(dmg / 2.0);
    b.reduce_hp(dmg, false);
    b.continue_status_message();
    b.item_hp_heal_check();
    b.abilities_on_damage_taken(old);
    if (b.fainted()) b.faint();
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.status != Status::Sleep) b.effects[Nightmare] = 0;
    if (!b.effects[Nightmare] || !b.takes_indirect_damage()) continue;
    const int old = b.hp;
    b.reduce_hp(b.totalhp / 4);
    displayf("{1} is locked in a nightmare!", b.this_name());
    b.item_hp_heal_check();
    b.abilities_on_damage_taken(old);
    if (b.fainted()) b.faint();
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (!b.effects[Curse] || !b.takes_indirect_damage()) continue;
    const int old = b.hp;
    b.reduce_hp(b.totalhp / 4);
    displayf("{1} is afflicted by the curse!", b.this_name());
    b.item_hp_heal_check();
    b.abilities_on_damage_taken(old);
    if (b.fainted()) b.faint();
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Trapping] == 0) continue;
    --b.effects[Trapping];
    const char* mv = move_name(b.effects[TrappingMove]);
    if (b.effects[Trapping] == 0) {
      displayf("{1} was freed from {2}!", b.this_name(), mv);
    } else if (b.takes_indirect_damage()) {
      // gen 5: 1/16, or 1/8 with a Binding Band
      const bool band = battlers[b.effects[TrappingUser]].has_active_item("BINDINGBAND"_h);
      static const struct {
        uint32_t move;
        const char* name;
      } kTraps[] = {{"BIND"_h, "Bind"}, {"CLAMP"_h, "Clamp"}, {"FIRESPIN"_h, "FireSpin"}, {"MAGMASTORM"_h, "MagmaStorm"},
                    {"SANDTOMB"_h, "SandTomb"}, {"INFESTATION"_h, "Infestation"}};
      const char* name = "Wrap";
      mon::MoveInfo info;
      if (data->move(static_cast<uint16_t>(b.effects[TrappingMove]), &info))
        for (const auto& t : kTraps)
          if (t.move == info.hash) name = t.name;
      common_animation(name, &b);
      b.reduce_hp(b.totalhp / (band ? 8 : 16), false);
      displayf("{1} is hurt by {2}!", b.this_name(), mv);
      b.item_hp_heal_check();
      if (b.fainted()) b.faint();
    }
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Taunt] == 0) continue;
    if (--b.effects[Taunt] == 0) displayf("{1}'s taunt wore off!", b.this_name());
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Encore] == 0) continue;
    const int e = b.encored_move_index();
    if (e >= 0) {
      --b.effects[Encore];
      if (b.effects[Encore] == 0 || b.moves[e].pp == 0) {
        b.effects[Encore] = 0;
        displayf("{1}'s encore ended!", b.this_name());
      }
    } else {
      b.effects[Encore] = 0;
      b.effects[EncoreMove] = -1;
    }
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Disable] == 0) continue;
    if (--b.effects[Disable] == 0) {
      b.effects[DisableMove] = -1;
      displayf("{1} is no longer disabled!", b.this_name());
    }
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[MagnetRise] == 0) continue;
    if (--b.effects[MagnetRise] == 0) displayf("{1}'s electromagnetism wore off!", b.this_name());
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Telekinesis] == 0) continue;
    if (--b.effects[Telekinesis] == 0) displayf("{1} was freed from the telekinesis!", b.this_name());
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[HealBlock] == 0) continue;
    if (--b.effects[HealBlock] == 0) displayf("{1}'s Heal Block wore off!", b.this_name());
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Embargo] == 0) continue;
    if (--b.effects[Embargo] == 0) {
      displayf("{1} can use items again!", b.this_name());
      b.item_terrain_check();
    }
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[Yawn] == 0) continue;
    if (--b.effects[Yawn] == 0 && b.can_sleep_yawn()) b.sleep();
  }
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted() || b.effects[PerishSong] == 0) continue;
    --b.effects[PerishSong];
    displayf("{1}'s perish count fell to {2}!", b.this_name(), itoa(b.effects[PerishSong]));
    if (b.effects[PerishSong] == 0) b.reduce_hp(b.hp);
    b.item_hp_heal_check();
    if (b.fainted()) b.faint();
  }
  if (decision > 0) {
    gain_exp();
    return;
  }
  for (int side = 0; side < 2; ++side) {
    char buf[kMsgBytes];
    const Battler& b = battlers[side];
    struct {
      SideEffect e;
      const char* fmt;
      bool lower;
    } const kSide[] = {{Reflect, "{1}'s Reflect wore off!", false},
                       {LightScreen, "{1}'s Light Screen wore off!", false},
                       {Safeguard, "{1} is no longer protected by Safeguard!", false},
                       {Mist, "{1} is no longer protected by mist!", false},
                       {Tailwind, "{1}'s Tailwind petered out!", false},
                       {LuckyChant, "{1}'s Lucky Chant wore off!", false},
                       {Rainbow, "The rainbow on {1}'s side disappeared!", true},
                       {SeaOfFire, "The sea of fire around {1} disappeared!", true},
                       {Swamp, "The swamp around {1} disappeared!", true},
                       {AuroraVeil, "{1}'s Aurora Veil wore off!", true}};
    for (const auto& s : kSide) {
      format(buf, sizeof(buf), s.fmt, b.team_name(s.lower));
      eor_count_down_side(side, s.e, buf);
    }
  }
  eor_count_down_field(TrickRoom, "The twisted dimensions returned to normal!");
  eor_count_down_field(Gravity, "Gravity returned to normal!");
  eor_count_down_field(WaterSportField, "The effects of Water Sport have faded.");
  eor_count_down_field(MudSportField, "The effects of Mud Sport have faded.");
  eor_count_down_field(WonderRoom, "Wonder Room wore off, and Defense and Sp. Def stats returned to normal!");
  const bool magic_room = field_effects[MagicRoom] > 0;
  eor_count_down_field(MagicRoom, "Magic Room wore off, and held items' effects returned to normal!");
  if (magic_room && field_effects[MagicRoom] == 0) {
    Battler* order[kMaxBattlers];
    const int k = priority(order, true);
    for (int i = 0; i < k; ++i) order[i]->item_terrain_check();
  }
  eor_terrain();
  for (int i = 0; i < n; ++i) {
    Battler& b = *prio[i];
    if (b.fainted()) continue;
    if (b.effects[Uproar] > 0) {
      --b.effects[Uproar];
      displayf(b.effects[Uproar] == 0 ? "{1} calmed down." : "{1} is making an uproar!", b.this_name());
    }
    if (b.effects[SlowStart] > 0) {
      if (--b.effects[SlowStart] == 0) displayf("{1} finally got its act together!", b.this_name());
    }
    if (b.ability_active()) ability_eor_effect(b);
    if (b.item_active()) item_eor_effect(b);
    if (b.ability_active()) ability_eor_gain_item(b);
  }
  gain_exp();
  if (decision > 0) return;
  eor_switch();
  if (decision > 0) return;
  eor_shift_distant_battlers();
  for (int i = 0; i < n; ++i) prio[i]->continual_ability_checks();
  for (Battler& b : battlers) {
    if (b.fainted()) continue;
    int32_t* e = b.effects;
    e[BanefulBunker] = 0;
    if (e[Charge] > 0) --e[Charge];
    e[Counter] = -1;
    e[CounterTarget] = -1;
    e[Electrify] = 0;
    e[Endure] = 0;
    e[FirstPledge] = 0;
    e[Flinch] = 0;
    e[FocusPunch] = 0;
    e[FollowMe] = 0;
    e[HelpingHand] = 0;
    if (e[HyperBeam] > 0) --e[HyperBeam];
    e[KingsShield] = 0;
    if (e[LaserFocus] > 0) --e[LaserFocus];
    if (e[LockOn] > 0) {
      --e[LockOn];
      if (e[LockOn] == 0) e[LockOnPos] = -1;
    }
    e[MagicBounce] = 0;
    e[MagicCoat] = 0;
    e[MirrorCoat] = -1;
    e[MirrorCoatTarget] = -1;
    e[Powder] = 0;
    e[Prankster] = 0;
    e[PriorityAbility] = 0;
    e[PriorityItem] = 0;
    e[Protect] = 0;
    e[RagePowder] = 0;
    e[Roost] = 0;
    e[Snatch] = 0;
    e[SpikyShield] = 0;
    e[Spotlight] = 0;
    if (e[ThroatChop] > 0) --e[ThroatChop];
    b.last_hp_lost = 0;
    b.last_hp_lost_from_foe = 0;
    b.took_damage = false;
    b.took_physical_hit = false;
    b.last_round_move_failed = b.last_move_failed;
    b.last_attacker_count = 0;
    b.last_foe_attacker_count = 0;
  }
  for (int side = 0; side < 2; ++side) {
    int32_t* s = side_effects[side];
    s[CraftyShield] = 0;
    if (!s[EchoedVoiceUsed]) s[EchoedVoiceCounter] = 0;
    s[EchoedVoiceUsed] = 0;
    s[MatBlock] = 0;
    s[QuickGuard] = 0;
    s[Round] = 0;
    s[WideGuard] = 0;
  }
  field_effects[IonDeluge] = 0;
  if (field_effects[FairyLock] > 0) --field_effects[FairyLock];
  field_effects[FusionBolt] = 0;
  field_effects[FusionFlare] = 0;
  end_of_round = false;
}

}  // namespace pif::battle
