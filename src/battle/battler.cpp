// PokeBattle_Battler: 001_PokeBattle_Battler, 002_Battler_Initialize,
// 003_Battler_ChangeSelf and 004_Battler_Statuses.
#include <cstdio>
#include <cstring>
#include <utility>

#include "battle/items.h"
#include "battle/abilities.h"
#include "battle/battle.h"
#include "battle/move.h"

namespace pif::battle {

namespace {
// Effects whose "nil" or "false" start value is -1 rather than 0.
constexpr Effect kNilEffects[] = {
    Attract,  BideTarget,  ChoiceBand,  Counter, CounterTarget, DestinyBondTarget, DisableMove, EncoreMove,
    GemConsumed, LeechSeed, LockOnPos, MeanLook, MirrorCoat, MirrorCoatTarget, PerishSongUser, PickupItem,
    SkyDrop, TrappingMove, TrappingUser, TwoTurnAttack, Type3, Illusion};
}  // namespace

// --- 001_PokeBattle_Battler ------------------------------------------------

void Battler::set_hp(int v) {
  if (ability == "SHIELDSDOWN"_h) shields_down(v);
  hp = v;
  if (pokemon) pokemon->hp = static_cast<uint16_t>(v < 0 ? 0 : v);
}

void Battler::set_status(Status s) {
  if (status == Status::Sleep && s != Status::Sleep) effects[Truant] = 0;
  if (s != Status::Poison) effects[Toxic] = 0;
  status = s;
  if (pokemon) pokemon->status = s;
  if (s != Status::Poison && s != Status::Sleep) set_status_count(0);
  battle->scene->refresh();
}

void Battler::set_status_count(int c) {
  status_count = c;
  if (pokemon) pokemon->status_count = static_cast<uint8_t>(c);
}

int Battler::defense() const { return battle->field_effects[WonderRoom] > 0 ? spdef_ : defense_; }
int Battler::spdef() const { return battle->field_effects[WonderRoom] > 0 ? defense_ : spdef_; }

const char* Battler::ability_name() const { return battle->ability_name(ability); }

bool Battler::owned_by_player() const { return battle->owned_by_player(index); }

const char* Battler::this_name(bool lower) const {
  char* out = battle->scratch();
  if (opposes()) {
    if (battle->trainer_battle())
      format(out, kMsgBytes, lower ? "the opposing {1}" : "The opposing {1}", name);
    else
      format(out, kMsgBytes, lower ? "the wild {1}" : "The wild {1}", name);
    return out;
  }
  if (!owned_by_player()) {
    format(out, kMsgBytes, lower ? "the ally {1}" : "The ally {1}", name);
    return out;
  }
  return name;
}

const char* Battler::team_name(bool lower) const {
  if (opposes()) return lower ? "the opposing team" : "The opposing team";
  return lower ? "your team" : "Your team";
}

const char* Battler::opposing_team_name(bool lower) const {
  if (opposes()) return lower ? "your team" : "Your team";
  return lower ? "the opposing team" : "The opposing team";
}

int Battler::pb_speed() const {
  if (fainted()) return 1;
  static const int mul[13] = {2, 2, 2, 2, 2, 2, 2, 3, 4, 5, 6, 7, 8};
  static const int div[13] = {8, 7, 6, 5, 4, 3, 2, 2, 2, 2, 2, 2, 2};
  const int stage = stages[kSpeed] + 6;
  const int spd = speed * mul[stage] / div[stage];
  double mult = 1.0;
  if (ability_active()) mult = ability_speed_calc(*this, mult);
  if (item_active()) mult = item_speed_calc(*this, mult);
  if (battle->side_effects[own_side()][Tailwind] > 0) mult *= 2;
  if (battle->side_effects[own_side()][Swamp] > 0) mult /= 2;
  // MECHANICS_GENERATION is 5 in Infinite Fusion: paralysis quarters Speed.
  if (status == Status::Paralysis && !has_active_ability("QUICKFEET"_h)) mult /= 4;
  // NUM_BADGES_BOOST_SPEED is 999 (gen >= 4): no badge boost.
  const int r = ruby_round(spd * mult);
  return r > 1 ? r : 1;
}

int Battler::pb_weight() const {
  int ret = pokemon ? weight_ : 500;
  ret += effects[WeightChange];
  if (ret < 1) ret = 1;
  if (ability_active()) {
    if (ability == "HEAVYMETAL"_h) ret *= 2;
    if (ability == "LIGHTMETAL"_h) ret = ret > 1 ? ret / 2 : 1;
  }
  if (item_active()) ret = item_weight_calc(*this, ret);
  return ret > 1 ? ret : 1;
}

int Battler::types(int out[3], bool with_type3) const {
  int n = 0;
  out[n++] = type1;
  if (type2 != type1) out[n++] = type2;
  auto remove = [&](int t) {
    for (int i = 0; i < n; ++i)
      if (out[i] == t) {
        for (int j = i; j + 1 < n; ++j) out[j] = out[j + 1];
        --n;
        return;
      }
  };
  const TypeIds& T = battle->T;
  if (effects[BurnUp]) remove(T.FIRE);
  if (effects[Roost]) {
    remove(T.FLYING);
    if (n == 0) out[n++] = T.NORMAL;
  }
  if (with_type3 && effects[Type3] >= 0) {
    bool has = false;
    for (int i = 0; i < n; ++i) has |= out[i] == effects[Type3];
    if (!has) out[n++] = effects[Type3];
  }
  return n;
}

bool Battler::has_type(int t) const {
  if (t < 0) return false;
  int ts[3];
  const int n = types(ts, true);
  for (int i = 0; i < n; ++i)
    if (ts[i] == t) return true;
  return false;
}

bool Battler::has_other_type(int t) const {
  if (t < 0) return false;
  int ts[3];
  const int n = types(ts, true);
  int others = 0;
  for (int i = 0; i < n; ++i)
    if (ts[i] != t) ++others;
  return others > 0;
}

bool Battler::ability_active(bool ignore_fainted) const {
  if (fainted() && !ignore_fainted) return false;
  if (effects[GastroAcid]) return false;
  return true;
}

bool Battler::has_active_ability(uint32_t h, bool ignore_fainted) const {
  if (!ability_active(ignore_fainted)) return false;
  return ability == h && h != 0;
}

bool Battler::has_active_ability_any(std::initializer_list<uint32_t> hs, bool ignore_fainted) const {
  if (!ability_active(ignore_fainted)) return false;
  for (uint32_t h : hs)
    if (ability == h && h != 0) return true;
  return false;
}

bool Battler::item_active(bool ignore_fainted) const {
  if (fainted() && !ignore_fainted) return false;
  if (effects[Embargo] > 0) return false;
  if (battle->field_effects[MagicRoom] > 0) return false;
  if (has_active_ability("KLUTZ"_h, ignore_fainted)) return false;
  return true;
}

bool Battler::unstoppable_ability(uint32_t a) const {
  if (a == 0) a = ability;
  switch (a) {
    case "BATTLEBOND"_h: case "DISGUISE"_h: case "MULTITYPE"_h: case "POWERCONSTRUCT"_h: case "SCHOOLING"_h:
    case "SHIELDSDOWN"_h: case "STANCECHANGE"_h: case "ZENMODE"_h: case "COMATOSE"_h: case "RKSSYSTEM"_h:
      return true;
    default:
      return false;
  }
}

bool Battler::ungainable_ability(uint32_t a) const {
  if (a == 0) a = ability;
  switch (a) {
    case "BATTLEBOND"_h: case "DISGUISE"_h: case "FLOWERGIFT"_h: case "FORECAST"_h: case "MULTITYPE"_h:
    case "POWERCONSTRUCT"_h: case "SCHOOLING"_h: case "SHIELDSDOWN"_h: case "STANCECHANGE"_h: case "ZENMODE"_h:
    case "ILLUSION"_h: case "IMPOSTER"_h: case "COMATOSE"_h: case "RKSSYSTEM"_h:
      return true;
    default:
      return false;
  }
}

bool Battler::has_move(int move_id) const {
  if (move_id < 0) return false;
  for (int i = 0; i < move_count; ++i)
    if (moves[i].id == move_id) return true;
  return false;
}

bool Battler::has_move_function(uint16_t code) const {
  for (int i = 0; i < move_count; ++i)
    if (moves[i].code == code) return true;
  return false;
}

bool Battler::has_mold_breaker() const {
  return has_active_ability_any({"MOLDBREAKER"_h, "TERAVOLT"_h, "TURBOBLAZE"_h});
}

bool Battler::can_change_type() const { return ability != "MULTITYPE"_h && ability != "RKSSYSTEM"_h; }

bool Battler::airborne() const {
  if (has_active_item("IRONBALL"_h)) return false;
  if (effects[Ingrain]) return false;
  if (effects[SmackDown]) return false;
  if (battle->field_effects[Gravity] > 0) return false;
  if (has_type(battle->T.FLYING)) return true;
  if (has_active_ability("LEVITATE"_h) && !battle->mold_breaker) return true;
  if (has_active_item("AIRBALLOON"_h)) return true;
  if (effects[MagnetRise] > 0) return true;
  if (effects[Telekinesis] > 0) return true;
  return false;
}

bool Battler::affected_by_terrain() const {
  if (airborne()) return false;
  if (semi_invulnerable()) return false;
  return true;
}

bool Battler::takes_indirect_damage(bool show_msg) {
  if (fainted()) return false;
  if (has_active_ability("MAGICGUARD"_h)) {
    if (show_msg) {
      battle->show_ability_splash(*this);
      battle->displayf("{1} is unaffected!", this_name());
      battle->hide_ability_splash(*this);
    }
    return false;
  }
  return true;
}

bool Battler::takes_sandstorm_damage() {
  if (!takes_indirect_damage()) return false;
  const TypeIds& T = battle->T;
  if (has_type(T.GROUND) || has_type(T.ROCK) || has_type(T.STEEL)) return false;
  if (in_two_turn_attack({0x0CA, 0x0CB})) return false;
  if (has_active_ability_any({"OVERCOAT"_h, "SANDFORCE"_h, "SANDRUSH"_h, "SANDVEIL"_h})) return false;
  if (has_active_item("SAFETYGOGGLES"_h)) return false;
  return true;
}

bool Battler::takes_hail_damage() {
  if (!takes_indirect_damage()) return false;
  if (has_type(battle->T.ICE)) return false;
  if (in_two_turn_attack({0x0CA, 0x0CB})) return false;
  if (has_active_ability_any({"OVERCOAT"_h, "ICEBODY"_h, "SNOWCLOAK"_h})) return false;
  if (has_active_item("SAFETYGOGGLES"_h)) return false;
  return true;
}

bool Battler::affected_by_powder(bool show_msg) {
  if (fainted()) return false;
  if (has_type(battle->T.GRASS)) {  // MORE_TYPE_EFFECTS (gen >= 5)
    if (show_msg) battle->displayf("{1} is unaffected!", this_name());
    return false;
  }
  return true;  // Overcoat and Safety Goggles only block powder from gen 6
}

bool Battler::can_heal() const {
  if (fainted() || hp >= totalhp) return false;
  if (effects[HealBlock] > 0) return false;
  return true;
}

bool Battler::affected_by_contact_effect(bool show_msg) const {
  if (fainted()) return false;
  if (has_active_item("PROTECTIVEPADS"_h)) {
    if (show_msg) battle->displayf("{1} protected itself with the {2}!", this_name(), item_name());
    return false;
  }
  return true;
}

bool Battler::moved_this_round() const { return last_round_moved >= 0 && last_round_moved == battle->turn_count; }

bool Battler::using_multi_turn_attack() const {
  return effects[TwoTurnAttack] >= 0 || effects[HyperBeam] > 0 || effects[Rollout] > 0 || effects[Outrage] > 0 ||
         effects[Uproar] > 0 || effects[Bide] > 0;
}

bool Battler::in_two_turn_attack(std::initializer_list<uint16_t> codes) const {
  if (effects[TwoTurnAttack] < 0) return false;
  MoveInfo mi;
  if (!battle->data->move(static_cast<uint16_t>(effects[TwoTurnAttack]), &mi)) return false;
  const uint16_t code = function_code(mi);
  for (uint16_t c : codes)
    if (c == code) return true;
  return false;
}

bool Battler::semi_invulnerable() const {
  return in_two_turn_attack({0x0C9, 0x0CA, 0x0CB, 0x0CC, 0x0CD, 0x0CE, 0x14D});
}

int Battler::encored_move_index() const {
  if (effects[Encore] == 0 || effects[EncoreMove] < 0) return -1;
  for (int i = 0; i < move_count; ++i)
    if (moves[i].id == effects[EncoreMove]) return i;
  return -1;
}

// pbDirectOpposing: the first place across that anybody stands (or stood) in.
// Asking for an unfainted one changes nothing: upstream falls back to the
// same battler when the first one has fainted.
Battler* Battler::direct_opposing(bool) const {
  int order[3];
  const int n = battle->opposing_indices(index, order);
  for (int i = 0; i < n; ++i)
    if (battle->battlers[order[i]].present) return &battle->battlers[order[i]];
  return &battle->battlers[index ^ 1];
}

bool Battler::near(const Battler& o) const { return battle->near_battlers(index, o.index); }

int Battler::ally_count() const {
  int n = 0;
  for (const Battler& b : battle->battlers) n += !b.fainted() && !b.opposes(index) && b.index != index;
  return n;
}

// --- 002_Battler_Initialize ------------------------------------------------

void Battler::init_blank() {
  name[0] = 0;
  species = 0;
  level = 0;
  hp = totalhp = 0;
  type1 = type2 = -1;
  ability = 0;
  item = 0;
  gender = 0;
  attack = defense_ = spatk = spdef_ = speed = 0;
  status = Status::None;
  status_count = 0;
  pokemon = nullptr;
  pokemon_index = -1;
  participant_count = 0;
  move_count = 0;
  ++moves_gen;  // U-turn: the move in use is not the new Pokémon's
}

// Pokemon#type1/type2: Multitype turns a Normal half into the held plate's type.
static int held_type(const Battle& battle, uint32_t ability, uint32_t item, int type) {
  const TypeIds& t = battle.T;
  if (ability != "MULTITYPE"_h || type != t.NORMAL) return type;
  switch (item) {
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
    default: return type;
  }
}

void Battler::init_pokemon(Pokemon* p, int idx_party) {
  mon::Species s;
  mon::compose(*battle->data, p->body, p->head, &s);
  std::snprintf(name, sizeof(name), "%s", mon::display_name(*p, s));
  species = p->species_id(battle->data->nb_pokemon());
  level = p->level;
  hp = p->hp;
  totalhp = p->stats[mon::kHp];
  ability = battle->data->ability_hash(p->ability);
  original_ability = ability;
  item = battle->data->item_hash(p->item);
  type1 = held_type(*battle, ability, item, s.type1);
  type2 = held_type(*battle, ability, item, s.type2);
  form = 0;
  gender = p->gender;
  attack = p->stats[mon::kAtk];
  defense_ = p->stats[mon::kDef];
  spatk = p->stats[mon::kSpAtk];
  spdef_ = p->stats[mon::kSpDef];
  speed = p->stats[mon::kSpeed];
  weight_ = battle->species_weight(s);
  status = p->status;
  status_count = p->status_count;
  pokemon = p;
  pokemon_index = idx_party;
  participant_count = 0;
  move_count = 0;
  ++moves_gen;
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    if (p->moves[i] == kNone16) continue;
    battle->make_move(moves[move_count], p->moves[i], p->pp[i], i);
    ++move_count;
  }
}

// pbInitDummyPokemon: a stand-in for an absent Future Sight user.
void Battler::init_dummy_pokemon(Pokemon* p, int idx_party) {
  mon::Species s;
  mon::compose(*battle->data, p->body, p->head, &s);
  std::snprintf(name, sizeof(name), "%s", mon::display_name(*p, s));
  species = p->species_id(battle->data->nb_pokemon());
  level = p->level;
  hp = p->hp;
  totalhp = p->stats[mon::kHp];
  type1 = s.type1;
  type2 = s.type2;
  gender = p->gender;
  attack = p->stats[mon::kAtk];
  defense_ = p->stats[mon::kDef];
  spatk = p->stats[mon::kSpAtk];
  spdef_ = p->stats[mon::kSpDef];
  speed = p->stats[mon::kSpeed];
  weight_ = battle->species_weight(s);
  status = p->status;
  status_count = p->status_count;
  pokemon = p;
  pokemon_index = idx_party;
  participant_count = 0;
}

void Battler::initialize(Pokemon* p, int idx_party, bool baton_pass) {
  init_pokemon(p, idx_party);
  init_effects(baton_pass);
  damage_state.reset();
}

void Battler::init_effects(bool baton_pass) {
  if (baton_pass) {
    effects[LaserFocus] = effects[LaserFocus] > 0 ? 2 : 0;
    effects[LockOn] = effects[LockOn] > 0 ? 2 : 0;
    if (effects[PowerTrick]) {
      const int t = attack;
      attack = defense_;
      defense_ = t;
    }
    if (unstoppable_ability()) effects[GastroAcid] = 0;
    // The rest of the list carries over; reset the others below.
    const int32_t keep[] = {effects[AquaRing], effects[Confusion], effects[Curse], effects[Embargo],
                            effects[FocusEnergy], effects[GastroAcid], effects[HealBlock], effects[Ingrain],
                            effects[LaserFocus], effects[LeechSeed], effects[LockOn], effects[LockOnPos],
                            effects[MagnetRise], effects[PerishSong], effects[PerishSongUser],
                            effects[PowerTrick], effects[Substitute], effects[Telekinesis]};
    const Effect keys[] = {AquaRing, Confusion, Curse, Embargo, FocusEnergy, GastroAcid, HealBlock,
                           Ingrain, LaserFocus, LeechSeed, LockOn, LockOnPos, MagnetRise, PerishSong,
                           PerishSongUser, PowerTrick, Substitute, Telekinesis};
    std::memset(effects, 0, sizeof(effects));
    for (Effect e : kNilEffects) effects[e] = -1;
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) effects[keys[i]] = keep[i];
  } else {
    for (int& st : stages) st = 0;
    std::memset(effects, 0, sizeof(effects));
    for (Effect e : kNilEffects) effects[e] = -1;
  }
  fainted_ = hp == 0;
  initial_hp = 0;
  last_attacker_count = 0;
  last_foe_attacker_count = 0;
  last_hp_lost = 0;
  last_hp_lost_from_foe = 0;
  took_damage = false;
  took_physical_hit = false;
  last_move_used = -1;
  last_move_used_type = -1;
  last_regular_move_used = -1;
  last_regular_move_target = -1;
  last_round_moved = -1;
  last_move_failed = false;
  last_round_move_failed = false;
  moves_used_count = 0;
  turn_count = 0;
  effects[Attract] = -1;
  for (Battler& b : battle->battlers) {
    if (!b.exists()) continue;
    if (b.effects[Attract] == index) b.effects[Attract] = -1;
    if (b.effects[LockOn] != 0 && b.effects[LockOnPos] == index) {
      b.effects[LockOn] = 0;
      b.effects[LockOnPos] = -1;
    }
    if (b.effects[MeanLook] == index) b.effects[MeanLook] = -1;
    if (b.effects[SkyDrop] == index) b.effects[SkyDrop] = -1;
    if (b.effects[TrappingUser] == index) {
      b.effects[Trapping] = 0;
      b.effects[TrappingUser] = -1;
    }
  }
  effects[ProtectRate] = 1;
  if (has_active_ability("ILLUSION"_h)) {
    const int last = battle->last_in_team(index);
    if (last >= 0 && last != pokemon_index) {
      effects[Illusion] = last;
      std::snprintf(name, sizeof(name), "%s", battle->mon_name(battle->party_of(index)[last]));
    }
  }
}

void Battler::update(bool full_change) {
  if (!pokemon) return;
  mon::Species s;
  mon::compose(*battle->data, pokemon->body, pokemon->head, &s);
  mon::calc_stats(*battle->data, s, pokemon);
  level = pokemon->level;
  hp = pokemon->hp;
  totalhp = pokemon->stats[mon::kHp];
  if (!effects[Transform]) {
    attack = pokemon->stats[mon::kAtk];
    defense_ = pokemon->stats[mon::kDef];
    spatk = pokemon->stats[mon::kSpAtk];
    spdef_ = pokemon->stats[mon::kSpDef];
    speed = pokemon->stats[mon::kSpeed];
    if (effects[PowerTrick]) std::swap(attack, defense_);
    if (full_change) {
      ability = battle->data->ability_hash(pokemon->ability);
      type1 = held_type(*battle, ability, item, s.type1);
      type2 = held_type(*battle, ability, item, s.type2);
    }
  }
}

void Battler::reset() {
  pokemon = nullptr;
  pokemon_index = -1;
  hp = 0;
  init_effects(false);
  participant_count = 0;
  status = Status::None;
  status_count = 0;
  battle->clear_choice(index);
}

void Battler::update_participants() {
  if (fainted() || !battle->opposes(index)) return;
  for (const Battler& b : battle->battlers)
    if (!b.fainted() && b.opposes(index) && !has_participant(b.pokemon_index))
      participants[participant_count++] = b.pokemon_index;
}

// --- 003_Battler_ChangeSelf ------------------------------------------------

int Battler::reduce_hp(double amt_d, bool anim, bool register_damage, bool any_anim) {
  int amt = ruby_round(amt_d);
  if (amt > hp) amt = hp;
  if (amt < 1 && !fainted()) amt = 1;
  const int old = hp;
  set_hp(hp - amt);
  if (any_anim && amt > 0) battle->scene->hp_changed(*this, old, anim);
  if (amt > 0 && register_damage) took_damage = true;
  return amt;
}

int Battler::recover_hp(double amt_d, bool anim, bool any_anim) {
  int amt = ruby_round(amt_d);
  if (amt > totalhp - hp) amt = totalhp - hp;
  if (amt < 1 && hp < totalhp) amt = 1;
  const int old = hp;
  set_hp(hp + amt);
  if (any_anim && amt > 0) battle->scene->hp_changed(*this, old, anim);
  return amt;
}

void Battler::recover_hp_from_drain(int amt, Battler& target, const char* msg) {
  if (target.has_active_ability("LIQUIDOOZE"_h, true)) {
    battle->show_ability_splash(target);
    reduce_hp(amt);
    battle->displayf("{1} sucked up the liquid ooze!", this_name());
    battle->hide_ability_splash(target);
    item_hp_heal_check();
    return;
  }
  if (msg && *msg)
    battle->display(msg);
  else
    battle->displayf("{1} had its energy drained!", target.this_name());
  if (can_heal()) {
    if (has_active_item("BIGROOT"_h)) amt = static_cast<int>(amt * 1.3);
    recover_hp(amt);
  }
}

void Battler::faint(bool show_message) {
  if (!fainted()) return;
  if (fainted_) return;
  if (show_message) battle->displayf("{1} fainted!", this_name());
  battle->scene->faint(*this);
  init_effects(false);
  set_status(Status::None);
  set_status_count(0);
  if (pokemon && battle->internal_battle) {
    bool bad = false;
    for (const Battler& b : battle->battlers) bad |= !b.fainted() && b.opposes(index) && b.level >= level + 30;
    // Pokemon#changeHappiness("faintbad" / "faint")
    const int range = pokemon->happiness / 100;
    const int gain = bad ? (range >= 2 ? -10 : -5) : -1;
    const int h = pokemon->happiness + gain;
    pokemon->happiness = static_cast<uint8_t>(h < 0 ? 0 : h);
  }
  if (battle->peer && has_type(battle->T.GHOST)) battle->peer->ghost_fainted();
  battle->clear_choice(index);
  battle->side_effects[own_side()][LastRoundFainted] = battle->turn_count;
  abilities_on_fainting();
}

// Only for this battle: the Pokémon's own PP stays.
void Battler::set_battle_pp(Move& m, int pp) {
  m.pp = pp;
  // The move in use is a copy (use_move); Cursed Body and others read the moveset.
  if (&m == &exec_move && exec_slot >= 0 && exec_gen == moves_gen && moves[exec_slot].id == m.id) moves[exec_slot].pp = pp;
}

void Battler::set_pp(Move& m, int pp) {
  set_battle_pp(m, pp);
  if (m.real_slot >= 0 && pokemon && !effects[Transform] && pokemon->moves[m.real_slot] == m.id)
    pokemon->pp[m.real_slot] = static_cast<uint8_t>(pp);
}

bool Battler::reduce_pp(Move& m) {
  if (using_multi_turn_attack()) return true;
  if (m.pp < 0) return true;
  if (m.total_pp <= 0) return true;
  if (m.pp == 0) return false;
  set_pp(m, m.pp - 1);
  return true;
}

void Battler::change_types_to(int type) {
  type1 = type2 = type;
  effects[Type3] = -1;
  effects[BurnUp] = 0;
  effects[Roost] = 0;
}

// pbTransform
void Battler::transform(Battler& target) {
  const uint32_t old_ability = ability;
  effects[Transform] = 1;
  effects[TransformSpecies] = static_cast<int32_t>(target.species);
  change_types_from(target);
  ability = target.ability;
  attack = target.attack;
  defense_ = target.defense_;
  spatk = target.spatk;
  spdef_ = target.spdef_;
  speed = target.speed;
  for (int s = 0; s < kBStatCount; ++s) stages[s] = target.stages[s];
  effects[FocusEnergy] = target.effects[FocusEnergy];  // NEW_CRITICAL_HIT_RATE_MECHANICS
  effects[LaserFocus] = target.effects[LaserFocus];
  move_count = target.move_count;
  ++moves_gen;
  for (int i = 0; i < move_count; ++i) {
    battle->make_move(moves[i], target.moves[i].id, 5, -1);
    moves[i].total_pp = 5;
  }
  effects[Disable] = 0;
  effects[DisableMove] = -1;
  effects[WeightChange] = target.effects[WeightChange];
  battle->scene->refresh();
  battle->displayf("{1} transformed into {2}!", this_name(), target.this_name(true));
  on_ability_changed(old_ability);
}

void Battler::change_types_from(const Battler& b) {
  int ts[3];
  int n = b.types(ts);
  if (n == 0) ts[n++] = battle->T.NORMAL;
  int t3 = b.effects[Type3];
  for (int i = 0; i < n; ++i)
    if (ts[i] == t3) t3 = -1;
  type1 = ts[0];
  type2 = n == 1 ? ts[0] : ts[1];
  effects[Type3] = t3;
  effects[BurnUp] = 0;
  effects[Roost] = 0;
}

// --- 004_Battler_Statuses --------------------------------------------------

bool Battler::can_inflict_status(Status s, Battler* user, bool show, const Move* move, bool ignore_status) {
  if (fainted()) return false;
  const bool self_inflicted = user && user->index == index;
  if (status == s && !ignore_status) {
    if (show) {
      switch (status) {
        case Status::Sleep: battle->displayf("{1} is already asleep!", this_name()); break;
        case Status::Poison: battle->displayf("{1} is already poisoned!", this_name()); break;
        case Status::Burn: battle->displayf("{1} already has a burn!", this_name()); break;
        case Status::Paralysis: battle->displayf("{1} is already paralyzed!", this_name()); break;
        case Status::Frozen: battle->displayf("{1} is already frozen solid!", this_name()); break;
        default: battle->display(""); break;
      }
    }
    return false;
  }
  if (status != Status::None && !ignore_status && !self_inflicted) {
    if (show) battle->displayf("It doesn't affect {1}...", this_name(true));
    return false;
  }
  if (effects[Substitute] > 0 && !(move && mv::ignores_substitute(*move, user)) && !self_inflicted) {
    if (show) battle->displayf("It doesn't affect {1}...", this_name(true));
    return false;
  }
  const Weather w = battle->pb_weather();
  if (s == Status::Frozen && (w == Weather::Sun || w == Weather::HarshSun)) {
    if (show) battle->displayf("It doesn't affect {1}...", this_name(true));
    return false;
  }
  if (affected_by_terrain()) {
    if (battle->terrain == Terrain::Electric && s == Status::Sleep) {
      if (show) battle->displayf("{1} surrounds itself with electrified terrain!", this_name(true));
      return false;
    }
    if (battle->terrain == Terrain::Misty) {
      if (show) battle->displayf("{1} surrounds itself with misty terrain!", this_name(true));
      return false;
    }
  }
  if (s == Status::Sleep && !(has_active_ability("SOUNDPROOF"_h) && !battle->mold_breaker)) {
    for (Battler& b : battle->battlers) {
      if (!b.exists() || b.fainted()) continue;
      if (b.effects[Uproar] == 0) continue;
      if (show) battle->displayf("But the uproar kept {1} awake!", this_name(true));
      return false;
    }
  }
  const TypeIds& T = battle->T;
  bool immune_type = false;
  switch (s) {
    case Status::Poison:
      if (!(user && user->has_active_ability("CORROSION"_h))) immune_type = has_type(T.POISON) || has_type(T.STEEL);
      break;
    case Status::Burn: immune_type = has_type(T.FIRE); break;
    case Status::Paralysis: immune_type = has_type(T.ELECTRIC); break;
    case Status::Frozen: immune_type = has_type(T.ICE); break;
    default: break;
  }
  if (immune_type) {
    if (show) battle->displayf("It doesn't affect {1}...", this_name(true));
    return false;
  }
  bool immune_ability = ability_active() && shields_up(*this);
  if (self_inflicted || !battle->mold_breaker) {
    if (ability_active() && ability_status_immunity(*this, s)) immune_ability = true;
  }
  if (immune_ability) {
    if (show) {
      battle->show_ability_splash(*this);
      switch (s) {
        case Status::Sleep: battle->displayf("{1} stays awake!", this_name()); break;
        case Status::Poison: battle->displayf("{1} cannot be poisoned!", this_name()); break;
        case Status::Burn: battle->displayf("{1} cannot be burned!", this_name()); break;
        case Status::Paralysis: battle->displayf("{1} cannot be paralyzed!", this_name()); break;
        case Status::Frozen: battle->displayf("{1} cannot be frozen solid!", this_name()); break;
        default: battle->display(""); break;
      }
      battle->hide_ability_splash(*this);
    }
    return false;
  }
  if (battle->side_effects[own_side()][Safeguard] > 0 && !self_inflicted && move &&
      !(user && user->has_active_ability("INFILTRATOR"_h))) {
    if (show) battle->displayf("{1}'s team is protected by Safeguard!", this_name());
    return false;
  }
  return true;
}

bool Battler::can_synchronize_status(Status s, Battler* target) {
  if (fainted()) return false;
  if (status != Status::None) return false;
  if (battle->terrain == Terrain::Misty && affected_by_terrain()) return false;
  const TypeIds& T = battle->T;
  bool immune_type = false;
  switch (s) {
    case Status::Poison:
      if (!(target && target->has_active_ability("CORROSION"_h)))
        immune_type = has_type(T.POISON) || has_type(T.STEEL);
      break;
    case Status::Burn: immune_type = has_type(T.FIRE); break;
    case Status::Paralysis: immune_type = has_type(T.ELECTRIC); break;
    default: break;
  }
  if (immune_type) return false;
  if (ability_active() && ability_status_immunity(*this, s)) return false;
  // Upstream reads an undefined `user` here when Safeguard is up (a
  // NameError); Safeguard always blocks in this port.
  if (battle->side_effects[own_side()][Safeguard] > 0) return false;
  return true;
}

namespace {
void status_animation(const Battler& b, Status s, bool toxic) {
  switch (s) {
    case Status::Sleep: return b.battle->common_animation("Sleep", &b);
    case Status::Poison: return b.battle->common_animation(toxic ? "Toxic" : "Poison", &b);
    case Status::Burn: return b.battle->common_animation("Burn", &b);
    case Status::Paralysis: return b.battle->common_animation("Paralysis", &b);
    case Status::Frozen: return b.battle->common_animation("Frozen", &b);
    default: return;
  }
}
}  // namespace

void Battler::inflict_status(Status s, int count, const char* msg, Battler* user) {
  set_status(s);
  set_status_count(count);
  effects[Toxic] = 0;
  status_animation(*this, s, count > 0);
  if (msg && *msg) {
    battle->display(msg);
  } else {
    switch (s) {
      case Status::Sleep: battle->displayf("{1} fell asleep!", this_name()); break;
      case Status::Poison:
        battle->displayf(count > 0 ? "{1} was badly poisoned!" : "{1} was poisoned!", this_name());
        break;
      case Status::Burn: battle->displayf("{1} was burned!", this_name()); break;
      case Status::Paralysis: battle->displayf("{1} is paralyzed! It may be unable to move!", this_name()); break;
      case Status::Frozen: battle->displayf("{1} was frozen solid!", this_name()); break;
      default: break;
    }
  }
  if (ability_active()) ability_on_status_inflicted(*this, user, s);
  item_status_cure_check();
  ability_status_cure_check();
  if (status == Status::Sleep && effects[Outrage] > 0) {
    effects[Outrage] = 0;
    current_move = -1;
  }
}

bool Battler::can_sleep_yawn() {
  if (status != Status::None) return false;
  if (affected_by_terrain() && (battle->terrain == Terrain::Electric || battle->terrain == Terrain::Misty))
    return false;
  if (!has_active_ability("SOUNDPROOF"_h)) {
    for (Battler& b : battle->battlers)
      if (b.exists() && !b.fainted() && b.effects[Uproar] > 0) return false;
  }
  if (ability_active() && ability_status_immunity(*this, Status::Sleep)) return false;
  if (battle->side_effects[own_side()][Safeguard] > 0) return false;
  return true;
}

int Battler::sleep_duration(int duration) {
  if (duration <= 0) duration = 2 + battle->random(3);
  if (has_active_ability("EARLYBIRD"_h)) duration /= 2;
  return duration;
}

void Battler::continue_status_message() {
  status_animation(*this, status, status_count > 0);
  switch (status) {
    case Status::Sleep: battle->displayf("{1} is fast asleep.", this_name()); break;
    case Status::Poison: battle->displayf("{1} was hurt by poison!", this_name()); break;
    case Status::Burn: battle->displayf("{1} was hurt by its burn!", this_name()); break;
    case Status::Paralysis: battle->displayf("{1} is paralyzed! It can't move!", this_name()); break;
    case Status::Frozen: battle->displayf("{1} is frozen solid!", this_name()); break;
    default: break;
  }
}

void Battler::cure_status(bool show) {
  const Status old = status;
  set_status(Status::None);
  if (!show) return;
  switch (old) {
    case Status::Sleep: battle->displayf("{1} woke up!", this_name()); break;
    case Status::Poison: battle->displayf("{1} was cured of its poisoning.", this_name()); break;
    case Status::Burn: battle->displayf("{1}'s burn was healed.", this_name()); break;
    case Status::Paralysis: battle->displayf("{1} was cured of paralysis.", this_name()); break;
    case Status::Frozen: battle->displayf("{1} thawed out!", this_name()); break;
    default: break;
  }
}

bool Battler::can_confuse(Battler* user, bool show, const Move* move, bool self_inflicted) {
  if (fainted()) return false;
  if (effects[Confusion] > 0) {
    if (show) battle->displayf("{1} is already confused.", this_name());
    return false;
  }
  if (effects[Substitute] > 0 && !(move && mv::ignores_substitute(*move, user)) && !self_inflicted) {
    if (show) battle->display("But it failed!");
    return false;
  }
  if (affected_by_terrain() && battle->terrain == Terrain::Misty) {
    if (show) battle->displayf("{1} surrounds itself with misty terrain!", this_name(true));
    return false;
  }
  if ((self_inflicted || !battle->mold_breaker) && has_active_ability("OWNTEMPO"_h)) {
    if (show) {
      battle->show_ability_splash(*this);
      battle->displayf("{1} doesn't become confused!", this_name());
      battle->hide_ability_splash(*this);
    }
    return false;
  }
  if (battle->side_effects[own_side()][Safeguard] > 0 && !self_inflicted &&
      !(user && user->has_active_ability("INFILTRATOR"_h))) {
    if (show) battle->displayf("{1}'s team is protected by Safeguard!", this_name());
    return false;
  }
  return true;
}

void Battler::confuse(const char* msg) {
  effects[Confusion] = confusion_duration();
  if (msg && *msg)
    battle->display(msg);
  else
    battle->displayf("{1} became confused!", this_name());
  item_status_cure_check();
  ability_status_cure_check();
}

int Battler::confusion_duration(int duration) {
  if (duration <= 0) duration = 2 + battle->random(4);
  return duration;
}

bool Battler::can_attract(Battler* user, bool show) {
  if (fainted()) return false;
  if (!user || user->fainted()) return false;
  if (effects[Attract] >= 0) {
    if (show) battle->displayf("{1} is unaffected!", this_name());
    return false;
  }
  const int ag = user->gender, og = gender;
  if (ag == 2 || og == 2 || ag == og) {
    if (show) battle->displayf("{1} is unaffected!", this_name());
    return false;
  }
  if (!battle->mold_breaker && has_active_ability_any({"AROMAVEIL"_h, "OBLIVIOUS"_h})) {
    if (show) {
      battle->show_ability_splash(*this);
      battle->displayf("{1} is unaffected!", this_name());
      battle->hide_ability_splash(*this);
    }
    return false;
  }
  return true;
}

void Battler::attract(Battler& user, const char* msg) {
  effects[Attract] = user.index;
  battle->common_animation("Attract", this);
  if (msg && *msg)
    battle->display(msg);
  else
    battle->displayf("{1} fell in love!", this_name());
  if (has_active_item("DESTINYKNOT"_h) && user.can_attract(this, false)) {
    char buf[kMsgBytes];
    format(buf, sizeof buf, "{1} fell in love from the {2}!", user.this_name(true), item_name());
    user.attract(*this, buf);
  }
  item_status_cure_check();
  ability_status_cure_check();
}

void Battler::flinch(Battler*) {
  if (has_active_ability("INNERFOCUS"_h) && !battle->mold_breaker) return;
  effects[Flinch] = 1;
}

}  // namespace pif::battle
