#pragma once
#include <cstdint>
#include <initializer_list>

#include "core/symbol.h"
#include "mon/balls.h"
#include "mon/fusion.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"

// The battle engine: a port of Essentials v19.1 / Infinite Fusion's
// PokeBattle_Battle, PokeBattle_Battler and PokeBattle_Move (Data/Scripts/
// 011_Battle) for battles of up to three a side. Names follow upstream so the two can be
// read side by side; the method each function ports is named in a comment.
// Random numbers are drawn in upstream's order (D-037): the golden test
// (tools/golden/battle_golden.rb) replays the game's own engine with the
// same generator and compares every message and HP change.
//
// No 3DS APIs and no allocation: a Battle is one fixed-size object.
namespace pif::battle {

using mon::kNone16;
using mon::MonData;
using mon::MoveInfo;
using mon::Pokemon;
using mon::Status;

constexpr int kMaxBattlers = 6;  // even = the player's side, odd = the foe's; up to three on each
constexpr int kMaxParty = mon::kPartySize;
constexpr int kMaxTeams = 3;                      // trainers on one side
constexpr int kMaxSideParty = 2 * kMaxParty;      // a side's teams, one after the other
constexpr int kMsgBytes = 192;
constexpr int kNameBytes = 32;

// PBEffects (battler effects). Values are ints; "nil" is -1 for ids.
enum Effect : uint8_t {
  AquaRing, Attract, BanefulBunker, BeakBlast, Bide, BideDamage, BideTarget, BurnUp, Charge, ChoiceBand,
  Confusion, Counter, CounterTarget, Curse, Dancer, DefenseCurl, DestinyBond, DestinyBondPrevious,
  DestinyBondTarget, Disable, DisableMove, Electrify, Embargo, Encore, EncoreMove, Endure, FirstPledge,
  FlashFire, Flinch, FocusEnergy, FocusPunch, FollowMe, Foresight, FuryCutter, GastroAcid, GemConsumed,
  Grudge, HealBlock, HelpingHand, HyperBeam, Illusion, Imprison, Ingrain, Instruct, Instructed, KingsShield,
  LaserFocus, LeechSeed, LockOn, LockOnPos, MagicBounce, MagicCoat, MagnetRise, MeanLook, MeFirst, Metronome,
  MicleBerry, Minimize, MiracleEye, MirrorCoat, MirrorCoatTarget, MoveNext, MudSport, Nightmare, Outrage,
  ParentalBond, PerishSong, PerishSongUser, PickupItem, PickupUse, Pinch, Powder, PowerTrick, Prankster,
  PriorityAbility, PriorityItem, Protect, ProtectRate, Pursuit, Quash, Rage, RagePowder, Rollout, Roost,
  ShellTrap, SkyDrop, SlowStart, SmackDown, Snatch, SpikyShield, Spotlight, Stockpile, StockpileDef,
  StockpileSpDef, Substitute, Taunt, Telekinesis, ThroatChop, Torment, Toxic, Transform, TransformSpecies,
  Trapping, TrappingMove, TrappingUser, Truant, TwoTurnAttack, Type3, Unburden, Uproar, WaterSport,
  WeightChange, Yawn, kEffectCount
};
enum PosEffect : uint8_t {
  FutureSightCounter, FutureSightMove, FutureSightUserIndex, FutureSightUserPartyIndex, HealingWish,
  LunarDance, Wish, WishAmount, WishMaker, kPosEffectCount
};
enum SideEffect : uint8_t {
  AuroraVeil, CraftyShield, EchoedVoiceCounter, EchoedVoiceUsed, LastRoundFainted, LightScreen, LuckyChant,
  MatBlock, Mist, QuickGuard, Rainbow, Reflect, Round, Safeguard, SeaOfFire, Spikes, StealthRock, StickyWeb,
  Swamp, Tailwind, ToxicSpikes, WideGuard, kSideEffectCount
};
enum FieldEffect : uint8_t {
  AmuletCoin, FairyLock, FusionBolt, FusionFlare, Gravity, HappyHour, IonDeluge, MagicRoom, MudSportField,
  PayDay, TrickRoom, WaterSportField, WonderRoom, kFieldEffectCount
};

enum class Weather : uint8_t { None, Sun, Rain, Sandstorm, Hail, HarshSun, HeavyRain, StrongWinds, ShadowSky };
enum class Terrain : uint8_t { None, Electric, Grassy, Misty, Psychic };
// Battle backdrop environment (@environment), set from the map.
enum class Environment : uint8_t {
  None, Grass, TallGrass, MovingWater, StillWater, Puddle, Underwater, Cave, Rock, Sand, Forest, ForestGrass, Snow,
  Ice, Volcano, Graveyard, Sky, Space, UltraSpace
};

// Symbols as integers: "LEVITATE"_h == symbol_hash("LEVITATE").
constexpr uint32_t operator""_h(const char* s, size_t) { return symbol_hash(s); }

// Type indices of the types the engine names, resolved from data.pak.
struct TypeIds {
  int NORMAL = -1, FIGHTING = -1, FLYING = -1, POISON = -1, GROUND = -1, ROCK = -1, BUG = -1, GHOST = -1,
      STEEL = -1, QMARKS = -1, FIRE = -1, WATER = -1, GRASS = -1, ELECTRIC = -1, PSYCHIC = -1, ICE = -1,
      DRAGON = -1, DARK = -1, FAIRY = -1;
};

// Battle stats (GameData::Stat battle stats): stage index.
enum BStat : uint8_t { kAtk, kDef, kSpAtk, kSpDef, kSpeed, kAccuracy, kEvasion, kBStatCount };
const char* stat_name(BStat s);

// Effectiveness (upstream Effectiveness module): one type 0/1/2/4, three
// multiplied; NORMAL_EFFECTIVE = 8.
constexpr int kNormalEffective = 8;

// Move targets (GameData::Target, in 017_Target registration order).
enum class Target : uint8_t {
  None, User, NearAlly, UserOrNearAlly, UserAndAllies, NearFoe, RandomNearFoe, AllNearFoes, Foe, AllFoes,
  NearOther, AllNearOthers, Other, AllBattlers, UserSide, FoeSide, BothSides
};
int target_num_targets(Target t);
bool target_affects_foe_side(Target t);
bool target_can_target_one_foe(Target t);
bool target_targets_all(Target t);

enum Category : uint8_t { kPhysical, kSpecial, kStatus };

// PokeBattle_Move: one move as used in battle. Behaviour by function code
// lives in move.cpp (move.h).
constexpr uint8_t kNoType = 0xFF;  // a move with type nil (Struggle, confusion)
struct Move {
  uint16_t id = kNone16;  // MOVE index
  MoveInfo info;
  uint16_t code = 0;      // function code ("0A5" -> 0x0A5)
  int pp = 0, total_pp = 0;  // pp -1: called move, no PP
  int8_t real_slot = -1;     // index in the Pokémon's moves (PP is written back)
  bool confusion = false;    // PokeBattle_Confusion
  int calc_type = -1;
  bool snatched = false;
  bool power_boost = false;
  // Per-use state of subclasses (TwoTurnMove, Bide, Magnitude, Growth...).
  bool charging_turn = false, damaging_turn = true, power_herb = false;
  int ext[48] = {};  // Conversion 2 lists types here (28 with the triple fusions' own)
  int ext_n = 0;
  bool exists() const { return id != kNone16 || confusion; }
  bool flag(char c) const { return (info.flags >> (c - 'a')) & 1; }
  int type() const { return info.type == kNoType ? -1 : info.type; }
};
uint16_t function_code(const MoveInfo& mi);

// PokeBattle_DamageState
struct DamageState {
  int initial_hp = 0, type_mod = 0;
  bool unaffected = false, protected_ = false, magic_coat = false, magic_bounce = false;
  int total_hp_lost = 0;
  bool fainted = false;
  bool missed = false;
  int calc_damage = 0, hp_lost = 0;
  bool critical = false, substitute = false, focus_band = false, focus_sash = false, sturdy = false,
       disguise = false, endured = false, berry_weakened = false;
  void reset() { *this = DamageState(); }
  void reset_per_hit() {
    missed = false;
    calc_damage = hp_lost = 0;
    critical = substitute = focus_band = focus_sash = sturdy = disguise = endured = berry_weakened = false;
  }
};

class Battle;
struct TargetList;

// PokeBattle_Battler
struct Battler {
  Battle* battle = nullptr;
  int index = 0;
  Pokemon* pokemon = nullptr;
  int pokemon_index = -1;
  char name[kNameBytes] = {};
  uint32_t species = 0;  // id_number
  int level = 0;
  int hp = 0, totalhp = 0;
  int type1 = 0, type2 = 0;
  uint32_t ability = 0;  // symbol hash of the ability (0 = none)
  uint32_t original_ability = 0;  // what it came in with
  int form = 0;  // 1 once Mimikyu's disguise is busted
  uint32_t item = 0;     // symbol hash of the held item (0 = none), see set_item
  int gender = 0;
  int attack = 0, defense_ = 0, spatk = 0, spdef_ = 0, speed = 0;
  Status status = Status::None;
  int status_count = 0;
  int stages[kBStatCount] = {};
  int32_t effects[kEffectCount] = {};
  Move moves[4];
  int move_count = 0;
  bool present = false;  // a battler stands in this place (or stood there and left)
  bool fainted_ = false, captured = false;
  int turn_count = 0;
  int participants[kMaxSideParty] = {};
  int participant_count = 0;
  bool has_participant(int party_index) const {
    for (int k = 0; k < participant_count; ++k)
      if (participants[k] == party_index) return true;
    return false;
  }
  int last_attacker[8] = {}, last_attacker_count = 0;  // @lastAttacker (battler indices)
  int last_foe_attacker[8] = {}, last_foe_attacker_count = 0;
  void push_last_attacker(int i) {
    if (last_attacker_count < 8) last_attacker[last_attacker_count++] = i;
  }
  void push_last_foe_attacker(int i) {
    if (last_foe_attacker_count < 8) last_foe_attacker[last_foe_attacker_count++] = i;
  }
  bool was_attacked_by(int i) const {
    for (int k = 0; k < last_attacker_count; ++k)
      if (last_attacker[k] == i) return true;
    return false;
  }
  int weight_ = 0;  // species weight (kg x 1), fusions averaged
  int last_hp_lost = 0, last_hp_lost_from_foe = 0;
  int last_move_used = -1, last_move_used_type = -1;
  int last_regular_move_used = -1, last_regular_move_target = -1;
  int last_round_moved = -1;
  bool last_move_failed = false, last_round_move_failed = false;
  int current_move = -1;  // move id being used (@currentMove)
  bool took_damage = false, took_physical_hit = false;
  int initial_hp = 0;
  DamageState damage_state;
  uint16_t moves_used[8] = {};
  int moves_used_count = 0;
  Move multi_turn_move;  // the move object of a multi-turn attack in progress
  // A move in use runs on a copy (exec_move) so that Mimic and Transform can
  // replace the moveset mid-use, as upstream swaps in new move objects;
  // moves_gen counts those replacements.
  Move exec_move;
  int exec_slot = -1, exec_gen = 0;  // where exec_move came from
  int moves_gen = 0;

  // --- 001_PokeBattle_Battler
  bool fainted() const { return hp <= 0; }
  void set_hp(int v);
  void set_status(Status s);
  void set_status_count(int c);
  int defense() const;
  int spdef() const;
  const char* ability_name() const;
  bool opposes(int i = 0) const { return (index & 1) != (i & 1); }
  bool owned_by_player() const;
  const char* this_name(bool lower = false) const;  // pbThis
  const char* team_name(bool lower = false) const;  // pbTeam
  const char* opposing_team_name(bool lower = false) const;
  bool exists() const { return pokemon != nullptr && !fainted(); }  // not fainted and present
  bool unstoppable_ability(uint32_t a = 0) const;
  bool ungainable_ability(uint32_t a = 0) const;
  bool can_change_type() const;
  int pb_speed() const;
  int pb_weight() const;
  int types(int out[3], bool with_type3 = false) const;
  bool has_type(int t) const;
  bool has_other_type(int t) const;
  bool ability_active(bool ignore_fainted = false) const;
  bool has_active_ability(uint32_t h, bool ignore_fainted = false) const;
  bool has_active_ability_any(std::initializer_list<uint32_t> hs, bool ignore_fainted = false) const;
  bool item_active(bool ignore_fainted = false) const;
  bool has_active_item(uint32_t h, bool ignore_fainted = false) const;
  bool has_active_item_any(std::initializer_list<uint32_t> hs, bool ignore_fainted = false) const;
  bool has_mold_breaker() const;
  bool airborne() const;
  bool affected_by_terrain() const;
  bool takes_indirect_damage(bool show_msg = false);
  bool takes_sandstorm_damage();
  bool takes_hail_damage();
  bool affected_by_powder(bool show_msg = false);
  bool can_heal() const;
  bool affected_by_contact_effect(bool show_msg = false) const;
  bool moved_this_round() const;
  bool using_multi_turn_attack() const;
  bool in_two_turn_attack(std::initializer_list<uint16_t> codes) const;
  bool semi_invulnerable() const;
  int encored_move_index() const;
  bool has_move(int move_id) const;
  bool has_move_function(uint16_t code) const;
  Battler* direct_opposing(bool unfainted_only = false) const;
  int own_side() const { return index & 1; }
  int opposing_side() const { return (index & 1) ^ 1; }
  bool near(const Battler& o) const;  // near?
  int ally_count() const;             // eachAlly: unfainted ones on its side, without itself
  // --- 002_Battler_Initialize
  void init_blank();
  void initialize(Pokemon* p, int idx_party, bool baton_pass = false);
  void init_pokemon(Pokemon* p, int idx_party);
  void init_dummy_pokemon(Pokemon* p, int idx_party);
  void init_effects(bool baton_pass);
  void update(bool full_change = false);
  void reset();
  void update_participants();
  // --- 003_Battler_ChangeSelf
  int reduce_hp(double amt, bool anim = true, bool register_damage = true, bool any_anim = true);
  int recover_hp(double amt, bool anim = true, bool any_anim = true);
  void recover_hp_from_drain(int amt, Battler& target, const char* msg = nullptr);
  void faint(bool show_message = true);
  void set_pp(Move& m, int pp);
  void set_battle_pp(Move& m, int pp);
  bool reduce_pp(Move& m);
  void change_types_to(int type);
  void change_types_from(const Battler& b);
  void transform(Battler& target);
  // --- 004_Battler_Statuses
  bool has_status(Status s) const { return status == s; }
  bool can_inflict_status(Status s, Battler* user, bool show, const Move* move = nullptr,
                          bool ignore_status = false);
  bool can_synchronize_status(Status s, Battler* target);
  void inflict_status(Status s, int count = 0, const char* msg = nullptr, Battler* user = nullptr);
  bool can_sleep(Battler* user, bool show, const Move* m = nullptr, bool ignore = false) {
    return can_inflict_status(Status::Sleep, user, show, m, ignore);
  }
  bool can_sleep_yawn();
  void sleep(const char* msg = nullptr) { inflict_status(Status::Sleep, sleep_duration(), msg); }
  int sleep_duration(int duration = -1);
  bool can_poison(Battler* user, bool show, const Move* m = nullptr) {
    return can_inflict_status(Status::Poison, user, show, m);
  }
  void poison(Battler* user = nullptr, const char* msg = nullptr, bool toxic = false) {
    inflict_status(Status::Poison, toxic ? 1 : 0, msg, user);
  }
  bool can_burn(Battler* user, bool show, const Move* m = nullptr) {
    return can_inflict_status(Status::Burn, user, show, m);
  }
  void burn(Battler* user = nullptr, const char* msg = nullptr) { inflict_status(Status::Burn, 0, msg, user); }
  bool can_paralyze(Battler* user, bool show, const Move* m = nullptr) {
    return can_inflict_status(Status::Paralysis, user, show, m);
  }
  void paralyze(Battler* user = nullptr, const char* msg = nullptr) {
    inflict_status(Status::Paralysis, 0, msg, user);
  }
  bool can_freeze(Battler* user, bool show, const Move* m = nullptr) {
    return can_inflict_status(Status::Frozen, user, show, m);
  }
  void freeze(const char* msg = nullptr) { inflict_status(Status::Frozen, 0, msg); }
  void continue_status_message();  // pbContinueStatus's message part
  void cure_status(bool show = true);
  bool can_confuse(Battler* user = nullptr, bool show = true, const Move* m = nullptr, bool self = false);
  bool can_confuse_self(bool show) { return can_confuse(nullptr, show, nullptr, true); }
  void confuse(const char* msg = nullptr);
  int confusion_duration(int duration = -1);
  void cure_confusion() { effects[Confusion] = 0; }
  bool can_attract(Battler* user, bool show = true);
  void attract(Battler& user, const char* msg = nullptr);
  void flinch(Battler* user = nullptr);
  // --- 005_Battler_StatStages
  bool can_raise_stat_stage(BStat s, Battler* user = nullptr, const Move* m = nullptr, bool show = false,
                            bool ignore_contrary = false);
  int raise_stat_stage_basic(BStat s, int inc, bool ignore_contrary = false);
  bool raise_stat_stage(BStat s, int inc, Battler* user, bool anim = true, bool ignore_contrary = false);
  bool raise_stat_stage_by_cause(BStat s, int inc, Battler* user, const char* cause, bool anim = true,
                                 bool ignore_contrary = false);
  bool raise_stat_stage_by_ability(BStat s, int inc, Battler* user, bool splash = true);
  bool can_lower_stat_stage(BStat s, Battler* user = nullptr, const Move* m = nullptr, bool show = false,
                            bool ignore_contrary = false);
  int lower_stat_stage_basic(BStat s, int inc, bool ignore_contrary = false);
  bool lower_stat_stage(BStat s, int inc, Battler* user, bool anim = true, bool ignore_contrary = false);
  bool lower_stat_stage_by_cause(BStat s, int inc, Battler* user, const char* cause, bool anim = true,
                                 bool ignore_contrary = false);
  bool lower_stat_stage_by_ability(BStat s, int inc, Battler* user, bool splash = true, bool check_contact = false);
  bool lower_attack_stat_stage_intimidate(Battler& user);
  bool has_altered_stat_stages() const;
  bool has_raised_stat_stages() const;
  bool has_lowered_stat_stages() const;
  void reset_stat_stages();
  // --- 006_Battler_AbilityAndItem
  void effects_on_switch_in(bool switch_in = false);
  void abilities_on_switch_out();
  void abilities_on_fainting();
  bool abilities_on_damage_taken(int old_hp, int new_hp = -1);
  void ability_status_cure_check();
  void on_ability_changed(uint32_t old_ability);
  void end_illusion();
  const Pokemon* display_pokemon() const;  // what an Illusion shows
  void change_form(int new_form, const char* msg);
  void stance_change(bool attacking);
  void shields_down(int new_hp);
  void continual_ability_checks(bool on_switch_in = false);
  void set_item(uint32_t h);  // also changes the Pokémon's
  const char* item_name() const;
  bool unlosable_item(uint32_t h) const;
  uint32_t& initial_item();  // what the Pokémon holds again after the battle
  uint32_t& recycle_item();
  bool& belched() const;  // has eaten a Berry it held this battle
  bool can_consume_berry();
  bool can_consume_pinch_berry(bool check_gluttony = true);
  void remove_item(bool permanent = true);
  void consume_item(bool recoverable = true, bool belch = true);
  void held_item_triggered(uint32_t item_used, bool own_item = true);
  void held_item_trigger_check(uint32_t item_to_use = 0);
  void item_hp_heal_check(uint32_t item_to_use = 0);
  void item_status_cure_check(uint32_t item_to_use = 0);
  void item_end_of_move_check(uint32_t item_to_use = 0);
  void item_stat_restore_check();
  void item_terrain_check();
  void item_intimidated_check();
  // --- 007 - 010 move use
  bool process_turn(bool try_flee = true);
  void begin_turn();
  void cancel_moves(bool full = false);
  void end_turn();
  void confusion_damage(const char* msg);
  void use_move_simple(int move_id, int target = -1, int idx_move = -1, bool special = true);
  void use_move(struct Choice& choice, bool special_usage = false);
  bool can_choose_move(const Move& m, bool command_phase, bool show, bool special = false);
  bool try_use_move(struct Choice& choice, Move& m, bool special, bool skip_accuracy);
  bool success_check_against_target(Move& m, Battler& user, Battler& target);
  bool success_check_per_hit(Move& m, Battler& user, Battler& target, bool skip_accuracy);
  void miss_message(Move& m, Battler& user, Battler& target);
  void find_targets(Move& m, Battler& user, TargetList& out, int pre_target);
  void change_targets(Move& m, Battler& user, TargetList& targets);
  bool add_target(TargetList& targets, Battler& user, Battler* target, Move& m, bool near_only = true,
                  bool allow_user = false);
  // pbAddTargetRandomAlly / pbAddTargetRandomFoe
  void add_target_random(TargetList& targets, Battler& user, bool ally, Move& m, bool near_only = true);
  bool process_move_hit(Move& m, Battler& user, TargetList& targets, int hit_num, bool skip_accuracy);
  void effects_on_making_hit(Move& m, Battler& user, Battler& target);
  void effects_after_move(Battler& user, TargetList& targets, Move& m, int num_hits);
  void effects_after_move2(Battler& user, TargetList& targets, Move& m, int num_hits, bool switched[]);
};

// The choice a battler made this round (@choices[i]).
struct Choice {
  enum Kind : uint8_t { None, UseMove, SwitchOut, UseItem, Call, Run, Shift };
  Kind kind = None;
  int index = 0;        // move slot, party index, item
  Move* move = nullptr;
  int target = -1;
  int priority = 0;     // @choices[i][4]
  uint32_t item = 0;    // UseItem: the item's symbol hash
};

// The player's Bag and Pokédex as the battle sees them ($PokemonBag,
// $Trainer.pokedex, @peer). Items are symbol hashes.
class Peer {
 public:
  virtual ~Peer() = default;
  virtual bool has_item(uint32_t item) = 0;
  virtual int quantity(uint32_t item) { return has_item(item) ? 1 : 0; }
  virtual void consume_item(uint32_t item) = 0;
  virtual void return_item(uint32_t item) = 0;
  virtual const char* item_name(uint32_t item) = 0;
  virtual bool owned(uint32_t species) = 0;
  virtual int owned_count() = 0;
  virtual bool storage_full() = 0;  // party and PC both full
  // Pokédex and storage for real (internal) battles; the defaults do nothing.
  virtual void set_seen(uint32_t /*species*/) {}
  virtual void set_owned(uint32_t /*species*/) {}
  virtual bool has_pokedex() { return false; }
  // pbStorePokemon: -1 = added to the party, >= 0 = the PC box, -2 = no room.
  virtual int store_pokemon(const Pokemon&) { return -2; }
  // IF's "Your team is full!" menu (promptCaughtPokemonAction): the party
  // size, and "Add to your party" (swapCaughtPokemon), which sends party
  // member `index` to the PC and puts the catch in its place.
  virtual int party_size() { return 0; }
  virtual bool swap_into_party(int /*index*/, const Pokemon&) { return false; }
  virtual void ghost_fainted() {}  // a Ghost Pokémon of either side
  // Pinkan Island has no PC (promptKeepOrRelease): with a full party a member
  // or the catch is set free. release_for puts the catch in the member's place.
  virtual bool keep_or_release() { return false; }
  virtual bool release_for(int /*index*/, const Pokemon&) { return false; }
};

using mon::ball_at;
using mon::ball_count;
using mon::ball_index;
bool is_poke_ball(uint32_t item);  // one the port can throw

// Everything the engine shows or asks: implemented by the battle screen on
// the 3DS and by a recorder in tests (the golden scene).
class Scene {
 public:
  virtual ~Scene() = default;
  virtual void display(const char* msg) = 0;  // pbDisplay / pbDisplayPaused / pbDisplayBrief
  virtual bool display_confirm(const char* msg) = 0;
  virtual void hp_changed(const Battler& b, int old_hp, bool anim) = 0;
  // pbHitAndHPLossAnimation: an attack's damage. effectiveness: 0 normal, 1 weak, 2 strong.
  virtual void hit(const Battler& b, int old_hp, int /*effectiveness*/) { hp_changed(b, old_hp, true); }
  // pbAnimation: what a move looks like. hit: which of its hits, or of its looks. target may be null.
  virtual void move_animation(uint32_t /*move*/, int /*hit*/, const Battler& /*user*/, const Battler* /*target*/) {}
  // pbCommonAnimation, by the hash of its name ("StatUp"); null: on nobody.
  virtual void common_animation(uint32_t /*name*/, const Battler* /*user*/, const Battler* /*target*/) {}
  virtual void start_battle(Battle&) {}
  virtual void begin_command_phase() {}
  virtual void begin_attack_phase() {}
  virtual void begin_end_of_round() {}
  virtual void send_out(const Battler&, bool /*start_battle*/) {}
  virtual void recall(int /*idx*/) {}
  virtual void faint(const Battler&) {}
  virtual void hide_ability_splash(const Battler&) {}
  virtual void end_battle(int /*decision*/) {}
  virtual void level_up(const Pokemon&, int /*new_level*/) {}
  // pbForgetMove: the move slot to forget for new_move, or -1 to keep them.
  virtual int forget_move(const Pokemon&, int /*new_move*/) { return -1; }
  // Bag command: an item, and for a ball the battler to throw it at; false = back.
  virtual bool item_menu(Battle&, int /*idx*/, uint32_t* /*item*/, int* /*target*/) { return false; }
  virtual void throw_ball(uint32_t /*ball*/, int /*shakes*/, bool /*critical*/, int /*target*/) {}
  virtual void throw_and_deflect(uint32_t /*ball*/) {}
  virtual void throw_success() {}
  // pbWildBattleSuccess / pbTrainerBattleSuccess: the victory music starts.
  virtual void wild_battle_success() {}
  virtual void trainer_battle_success() {}
  // pbShowOpponent: which of the trainers is about to speak.
  virtual void show_opponent(int /*team*/) {}
  // pbSwapBattlerSprites: two of a side have changed places.
  virtual void swap_battlers(int /*a*/, int /*b*/) {}
  virtual void hide_capture_ball(int /*idx*/) {}
  virtual void ability_splash(const Battler& b) = 0;
  virtual void refresh() {}
  // Player choices. command: 0 fight, 1 bag, 2 party, 3 run.
  // first: nobody has been given an action this round yet; otherwise -1 goes
  // back to the Pokémon before, and there is no running.
  virtual int command_menu(Battle& battle, int idx, bool first) = 0;
  virtual int fight_menu(Battle& battle, int idx) = 0;   // move slot, -1 back, -3 Shift (triples)
  // pbChooseTarget, in battles larger than 1v1: a battler, or -1 for back.
  virtual int choose_target(Battle& battle, int idx, Target target);
  virtual int party_screen(Battle& battle, int idx, bool can_cancel) = 0;  // party index or -1
  // pbMessage with choices: returns the choice, or cancel_value for B.
  virtual int choose(const char* /*msg*/, const char* const* /*options*/, int /*n*/, int cancel_value) {
    return cancel_value;
  }
  // pbChoosePokemon over the player's party: an index, or -1 for cancel.
  virtual int choose_party_member(Battle&, const char* /*prompt*/) { return -1; }
  // The Pokédex page of a species caught for the first time.
  virtual void dex_entry(const Pokemon&) {}
  // pbNickname: asks whether to nickname a catch, then for the name. False
  // (or an empty name) keeps the species' name.
  virtual bool nickname(const Pokemon&, const char* /*species*/, char* /*out*/, size_t /*size*/) { return false; }
};

// The opponent's decisions (PokeBattle_AI): battle/ai.h ports upstream's;
// the golden test can swap in its fixed policy.
class Ai {
 public:
  virtual ~Ai() = default;
  virtual void choose_command(Battle& battle, int idx) = 0;
  virtual int choose_new_enemy(Battle& battle, int idx) = 0;
};

constexpr int kMaxFoeItems = 8;

// A side's Pokémon: its trainers' teams one after the other (@party1/@party2).
struct SideParty {
  Pokemon* mon[kMaxSideParty] = {};
  Pokemon& operator[](int i) const { return *mon[i]; }
};

// One T per place on the field. Ally Switch and Shift swap two of them; what
// points at one keeps pointing at the same battler, as in Ruby.
template <typename T>
class Places {
 public:
  Places() { reset(); }
  Places(const Places&) = delete;
  Places& operator=(const Places&) = delete;
  void reset() {
    for (int i = 0; i < kMaxBattlers; ++i) at_[i] = &store_[i];
  }
  void swap(int a, int b) {
    T* t = at_[a];
    at_[a] = at_[b];
    at_[b] = t;
  }
  T& operator[](int i) { return *at_[i]; }
  const T& operator[](int i) const { return *at_[i]; }
  template <typename U>
  struct Iter {
    T* const* p;
    U& operator*() const { return **p; }
    Iter& operator++() {
      ++p;
      return *this;
    }
    bool operator!=(const Iter& o) const { return p != o.p; }
  };
  Iter<T> begin() { return {at_}; }
  Iter<T> end() { return {at_ + kMaxBattlers}; }
  Iter<const T> begin() const { return {at_}; }
  Iter<const T> end() const { return {at_ + kMaxBattlers}; }

 private:
  T store_[kMaxBattlers];
  T* at_[kMaxBattlers];
};

struct Trainer {
  char name[24] = {};
  char type_name[24] = {};  // "Lass"
  char full_name[48] = {};
  char lose_text[kMsgBytes] = {};  // shown when the player wins
  char win_text[kMsgBytes] = {};   // shown when the player loses
  int skill = 0;  // the trainer type's skill_level (AI cleverness, battle/ai.h)
  int base_money = 0;  // the trainer type's base_money (prize = max level x this)
  uint32_t items[kMaxFoeItems] = {};
  int item_count = 0;
};

struct PriorityEntry {
  Battler* b;
  int speed, sub_pri, pri, random;
};

class Battle {
 public:
  // Sets up a battle; nothing is shown until start(). foe == nullptr: wild.
  void init(const MonData* data, Scene* scene, Ai* ai, Pokemon* party1, int n1, Pokemon* party2, int n2,
            const char* player_name, const Trainer* foe, uint32_t rng_seed);
  // Before start(): a second trainer against the player, the player's partner,
  // and how many Pokémon fight on each side (setBattleMode).
  void add_opponent(const Trainer& foe, Pokemon* mons, int n);
  void set_partner(const Trainer& ally, Pokemon* mons, int n);
  void set_sides(int mine, int foes);
  int start();  // pbStartBattle: runs to the end, returns @decision

  // --- state (public, like upstream's attr_accessors)
  const MonData* data = nullptr;
  Scene* scene = nullptr;
  Ai* ai = nullptr;
  mon::Rng rng;
  Places<Battler> battlers;
  Places<Choice> choices;
  int side_size[2] = {1, 1};  // @sideSizes
  SideParty party[2];
  int team_count[2] = {1, 1};             // trainers on each side (1 for wild Pokémon)
  int team_start[2][kMaxTeams + 1] = {};  // @party1starts/@party2starts, and the party's end
  int party_count[2] = {};
  int party_order[2][kMaxSideParty] = {};
  bool used_in_battle[2][kMaxSideParty] = {};
  uint32_t initial_items[2][kMaxSideParty] = {};  // @initialItems: the party's items after the battle
  uint32_t recycle_items[2][kMaxSideParty] = {};  // @recycleItems
  bool belch[2][kMaxSideParty] = {};              // @belch
  int pickup_use = 0;                         // @nextPickupUse
  int32_t pos_effects[kMaxBattlers][kPosEffectCount] = {};
  int32_t side_effects[2][kSideEffectCount] = {};
  int32_t field_effects[kFieldEffectCount] = {};
  Weather weather = Weather::None, default_weather = Weather::None;
  int weather_duration = 0;
  int wind_side = -1;  // strong winds: the side they help, -1 = either
  bool foe_flees = false;  // a wild roaming Pokémon runs as soon as it can
  Terrain terrain = Terrain::None, default_terrain = Terrain::None;
  int terrain_duration = 0;
  bool wild = true;
  Trainer opponents[kMaxTeams];
  Trainer partner;  // fights with the player when team_count[0] is 2
  uint32_t foe_items[kMaxTeams][kMaxFoeItems] = {};  // @items: what each opponent carries
  int foe_item_count[kMaxTeams] = {};
  char player_name[24] = {};
  int turn_count = 0;
  int decision = 0;
  bool internal_battle = false;
  bool mold_breaker = false;
  bool switching = false;
  bool future_sight = false;
  bool end_of_round = false;
  int last_move_used = -1, last_move_user = -1;
  Move struggle;
  TypeIds T;
  int caught_count = 0;
  // PokeBattle_SafariZone (start_safari): balls left, and the catch rate that
  // bait and rocks change (throw_poke_ball uses it instead of the species').
  bool safari = false;
  int safari_balls = 0;
  int safari_catch_rate = 0;
  bool can_run_flag = true;  // @canRun
  bool no_balls = false;     // the foe is "too agitated to aim"
  int turn_limit = 0;      // > 0: draw (decision 5) after this many rounds (golden test)
  bool trace_rng = false;  // golden test: show every draw as "[rand n v]"
  bool exp_gain = true;          // @expGain
  bool exp_gain_forced = false;  // golden test: EXP outside an internal battle
  uint32_t player_id = 0;        // the player's trainer id (outsider EXP boost)
  int map_id = 0;                // current map (level-up happiness bonus)
  Peer* peer = nullptr;          // Bag and Pokédex (none: no items)
  bool items_forced = false;     // golden test: the Bag outside an internal battle
  int run_command = 0;           // @runCommand
  int time_of_day = 0;           // pbGetTimeNow: 0 day, 1 evening, 2 night
  bool critical_capture = false;
  bool can_lose = false;         // @canLose (no "You blacked out!")
  bool money_gain = true;        // @moneyGain
  int32_t* money = nullptr;      // the player's money (internal battles)
  int badge_count = 0;           // pbLoseMoney's multiplier
  // Difficulty and challenge options (D-121).
  bool easy = false, hard = false;
  bool switch_style = true;      // @switchStyle: "Will you switch your Pokémon?"
  bool level_caps = false;       // no EXP at or over the level cap
  bool no_reviving = false, no_healing = false;  // items from the Bag
  Pokemon caught_mons[kMaxParty];  // @caughtPokemon (caught_count of them)
  Move replaced_moves[kMaxBattlers];  // chosen moves forgotten mid-round (learn_move)

  // --- helpers
  int random(int n);  // pbRandom
  bool wild_battle() const { return wild; }
  bool trainer_battle() const { return !wild; }
  bool opposes(int a, int b = 0) const { return (a & 1) != (b & 1); }
  int battler_slots() const;  // maxBattlerIndex + 1
  bool single_battle() const { return side_size[0] == 1 && side_size[1] == 1; }
  int owner_index(int idx) const;                        // pbGetOwnerIndexFromBattlerIndex
  int team_of(int side, int idx_party) const;            // pbGetOwnerIndexFromPartyIndex
  bool is_owner(int idx, int idx_party) const { return owner_index(idx) == team_of(idx & 1, idx_party); }
  const Trainer* owner(int idx) const;  // null: the player, or nobody (wild)
  bool owned_by_player(int idx) const { return !opposes(idx) && owner_index(idx) == 0; }
  int opposing_indices(int idx, int out[3]) const;       // pbGetOpposingIndicesInOrder
  bool near_battlers(int a, int b) const;                // nearBattlers?
  bool move_can_target(int user, int target, Target t) const;  // pbMoveCanTarget?
  int side_battler_count(int idx) const;                 // pbSideBattlerCount (unfainted)
  void swap_battlers(int a, int b);                      // pbSwapBattlers, checks aside
  bool can_swap_battlers(int a, int b) const;
  bool can_shift(int idx) const;                         // pbCanShift?
  const SideParty& party_of(int idx) const { return party[idx & 1]; }
  int party_size(int idx) const { return party_count[idx & 1]; }
  bool able(const Pokemon& p) const { return p.able(); }
  int able_count(int idx) const;
  bool all_fainted(int idx) const { return able_count(idx) == 0; }
  Battler* find_battler(int idx_party, int idx_other = 0);
  const char* this_ex(int idx, int idx_party);
  const char* owner_name(int idx) const;
  const char* mon_name(const Pokemon& p);
  Weather pb_weather() const;
  void start_weather(Battler* user, Weather w, bool fixed_duration = false);
  Battler* check_global_ability(uint32_t h);
  Battler* check_opposing_ability(uint32_t h, int idx);
  void start_terrain(Battler* user, Terrain t, bool fixed_duration = true);
  Environment environment = Environment::None;
  int camouflage_type() const;
  bool type_pseudo(int t) const;
  const char* itoa(int v);
  const char* ability_name(uint32_t h) const;
  const char* move_name(int id) const;
  const char* item_name(uint32_t h) const;
  bool item_is(uint32_t h, const char* suffix) const;  // by the end of its name
  // A battler eats or uses up what it holds.
  void item_animation(const Battler& b, uint32_t item) { scene->common_animation(symbol_hash(item_is_berry(item) ? "EatBerry" : "UseItem"), &b, nullptr); }
  void common_animation(const char* name, const Battler* user = nullptr, const Battler* target = nullptr) {
    scene->common_animation(symbol_hash(name), user, target);
  }
  void weather_animation();
  void terrain_animation();
  bool item_is_berry(uint32_t h) const { return h != 0 && item_is(h, "Berry"); }
  int species_weight(const mon::Species& s) const;
  void make_move(Move& m, uint16_t id, int pp, int slot);
  void displayf(const char* fmt, const char* a = nullptr, const char* b = nullptr, const char* c = nullptr,
                const char* d = nullptr);
  void hide_ability_splash(Battler& b) { scene->hide_ability_splash(b); }
  // Messages (all variants go to Scene::display).
  void display(const char* msg);
  void show_ability_splash(Battler& b) { scene->ability_splash(b); }
  bool display_confirm(const char* msg) { return scene->display_confirm(msg); }
  // --- phases
  void command_phase();
  void attack_phase();
  void end_of_round_phase();
  void calculate_priority(bool full = false, int only = -1);
  int priority(Battler** out, bool only_speed_sort = false);
  bool can_choose_move(int idx, int slot, bool show, bool sleep_talk = false);
  bool can_choose_any_move(int idx, bool sleep_talk = false);
  bool auto_choose_move(int idx, bool show = true);
  bool register_move(int idx, int slot, bool show = true);
  void register_target(int idx, int target) { choices[idx].target = target; }
  bool choose_target(int idx, const Move& m);  // pbChooseTarget
  void clear_choice(int idx);
  bool can_show_commands(int idx);
  bool can_show_fight_menu(int idx);
  bool chose_move_function(int idx, uint16_t code);
  bool can_switch_lax(int idx, int idx_party);
  bool can_switch(int idx, int idx_party = -1);
  bool can_choose_non_active(int idx);
  int switch_in_between(int idx, bool lax = false, bool can_cancel = false);
  void eor_switch(bool favor_draws = false);
  void recall_and_replace(int idx, int idx_party, bool random_replacement = false, bool baton_pass = false);
  int replacement_index(int idx, bool random);  // pbGetReplacementPokemonIndex
  void command_phase_loop(bool is_player);
  bool fight_menu(int idx);
  int party_screen(int idx, bool lax_only, bool can_cancel, bool should_register);
  bool register_switch(int idx, int idx_party);
  void cancel_choice(int idx);
  int run(int idx) { return run(idx, false); }
  int run(int idx, bool during_battle);  // pbRun: 1 fled, -1 failed, 0 not possible
  // --- Poké Balls (capture.cpp)
  bool item_menu(int idx, bool first_action);
  void return_unused_item(int idx);
  // battle_items.cpp. party_index: who gets it; move: Ether's slot.
  bool can_use_item(uint32_t item, int idx, int party_index, int move, bool show);
  void use_item(Battler& user, Choice& ch);
  bool enemy_use_item(int idx);  // pbEnemyShouldUseItem?: true when it registered one
  void attack_phase_items();
  void throw_poke_ball(int idx, uint32_t ball);
  void start_safari();
  int capture_calc(const Pokemon& pkmn, Battler& battler, int catch_rate, uint32_t ball);
  double modify_catch_rate(uint32_t ball, double rate, Battler& battler, const mon::Species& s);
  void pursuit(int idx_switcher);
  void message_on_recall(Battler& b);
  bool offer_switch(int foe, int idx_party);
  const char* replacement_name(int idx, int idx_party);
  void messages_on_replace(int idx, int idx_party);
  int last_in_team(int idx) const;  // pbLastInTeam: whom an Illusion copies
  void set_seen(const Battler& b);  // pbSetSeen
  void replace(int idx, int idx_party, bool baton_pass = false);
  void send_out(int idx, bool start_battle);
  void on_active_all();
  bool on_active_one(Battler& b);
  void gain_exp();
  void gain_evs_one(int idx_party, Battler& defeated);
  void gain_exp_one(int idx_party, Battler& defeated, int num_partic, const bool exp_share[kMaxSideParty], int sharers,
                    bool exp_all, bool show_message = true);
  void learn_move(int idx_party, uint16_t new_move);
  void judge();
  void gain_money();   // pbGainMoney
  void lose_money();   // pbLoseMoney
  void record_and_store_caught();  // pbRecordAndStoreCaughtPokemon
  int max_level_in_team(int side, int team) const;
  int64_t prize_money() const;  // calculateMoneyGain
  bool can_run(int idx);

  // Scratch for pbThis and friends: a small ring of strings.
  char* scratch();

 private:
  void add_team(int side, Pokemon* mons, int n);
  void ensure_participants();
  void start_battle_send_out(const int (&sent)[2][kMaxTeams][3], const int (&counts)[2][kMaxTeams]);
  void eor_shift_distant_battlers();
  void eor_future_sight(int idx);
  void sort_priority(PriorityEntry* list, int n, bool only_speed) const;
  void battle_loop();
  void end_of_battle();
  void announce_weather();
  void eor_weather(Battler** prio, int n);
  void eor_count_down_battler(Battler** prio, int n, Effect e, const char* fmt);
  void eor_count_down_side(int side, SideEffect e, const char* msg);
  void eor_count_down_field(FieldEffect e, const char* msg);
  void eor_terrain();

  PriorityEntry priority_[kMaxBattlers];
  int priority_count_ = 0;
  bool priority_trick_room_ = false;
  static constexpr int kScratchCount = 16;
  char scratch_[kScratchCount][kMsgBytes] = {};
  int scratch_i_ = 0;
};

// _INTL-style formatting: "{1} used {2}!" with up to four string arguments.
void format(char* out, int cap, const char* fmt, const char* a = nullptr, const char* b = nullptr,
            const char* c = nullptr, const char* d = nullptr);

// Ruby's Float#round (half away from zero) on doubles, as an int.
int ruby_round(double v);

}  // namespace pif::battle
