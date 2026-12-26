#pragma once
#include <cstddef>
#include <cstdint>

#include "core/pack.h"

// Read-only Pokémon tables from data.pak (docs/FORMATS.md: SPEC, MOVE, ABIL,
// TYPE, NATR, GROW). No 3DS APIs; the records stay in the pack's memory.
namespace pif::mon {

constexpr int kStatCount = 6;  // HP, Atk, Def, SpAtk, SpDef, Speed
enum Stat : uint8_t { kHp, kAtk, kDef, kSpAtk, kSpDef, kSpeed };
constexpr uint16_t kNone16 = 0xFFFF;

// The game's three-way fusions are species of their own, numbered from 999999
// (Settings::ZAPMOLCUNO_NB). SPEC and a Pokémon's body hold them from 60000 on.
constexpr uint32_t kTripleId = 999999;
constexpr uint16_t kTripleBase = 60000;
constexpr uint16_t base_number(uint32_t id) {
  return static_cast<uint16_t>(id >= kTripleId ? id - kTripleId + kTripleBase : id);
}
constexpr uint32_t base_id(uint16_t number) {
  return number >= kTripleBase ? number - kTripleBase + kTripleId : number;
}

enum class GenderKind : uint8_t { Ratio = 0, AlwaysMale = 1, AlwaysFemale = 2, Genderless = 3 };

// One base species (a SPEC entry).
struct BaseSpecies {
  uint16_t id = 0;        // the game's id_number (1..NB_POKEMON)
  uint16_t nat_dex = 0;
  uint32_t hash = 0;      // FNV-1a of the symbol
  const char* name = "";
  const char* prefix = "";  // fusion name parts (SPLIT_NAMES)
  const char* suffix = "";
  uint8_t type1 = 0, type2 = 0;
  uint8_t base[kStatCount] = {};
  uint8_t evs[kStatCount] = {};
  uint16_t base_exp = 0;
  uint8_t growth = 0;
  GenderKind gender_kind = GenderKind::Ratio;
  uint8_t female_chance = 0;
  uint8_t catch_rate = 0;
  uint8_t happiness = 0;
  uint8_t shape = 0;  // 1..14 (PlayerExport::SHAPES), 0 = unknown: what the player surfs on
  uint8_t flags = 0;  // 1 = always use the generated (autogen) sprite
  uint16_t abilities[2] = {kNone16, kNone16};  // ABIL indices
  uint16_t hidden[2] = {kNone16, kNone16};
  uint16_t height = 0, weight = 0;
  int8_t back_x = 0, back_y = 0, front_x = 0, front_y = 0, altitude = 0, shadow_x = 0;
  uint8_t shadow_size = 0;
  const uint8_t* moves = nullptr;  // u16 count, u16 0, {u8 level, u8 0, u16 move}
  uint32_t wild_items[3] = {};     // symbol hashes: common, uncommon, rare; 0 = none
  const uint8_t* evos = nullptr;   // u16 count, u16 0, {u16 target, u16 0, u32 method, s32 param}
};

struct LevelMove {
  uint8_t level;
  uint16_t move;
};

struct Evolution {
  uint16_t target;  // base species id
  uint32_t method;  // symbol hash (:Level, :Item, ...)
  int32_t param;
};

// EGGS: what breeding needs of a base species.
struct EggInfo {
  uint16_t hatch_steps = 0;
  uint16_t groups = 0;  // bits in the game's EggGroup order: Monster .. Ditto = 12, Undiscovered = 14
  uint16_t baby = 0;    // the first of its line, as far back as this build has species
  uint16_t plain_baby = 0;  // the same without the incense a parent must hold
  uint32_t incense = 0;     // that item's symbol hash, 0 = none needed
  const uint8_t* moves = nullptr;
  int move_count = 0;
  uint16_t move(int i) const { return static_cast<uint16_t>(moves[2 * i] | moves[2 * i + 1] << 8); }
};

struct MoveInfo {
  uint32_t hash = 0;
  const char* name = "";
  const char* description = "";
  const char* function = "";
  uint8_t type = 0, category = 0, power = 0, accuracy = 0, pp = 0, effect_chance = 0;
  int8_t priority = 0;
  uint8_t target = 0;
  uint32_t flags = 0;  // bit n = flag letter 'a' + n
};

// Settings::HARD_MODE_LEVEL_MODIFIER: trainers' levels and the level cap in hard mode.
constexpr double kHardLevels = 1.1;

class MonData {
 public:
  bool load(const PackView& data);
  bool loaded() const { return spec_count_ > 0; }

  int species_count() const { return spec_count_; }
  int nb_pokemon() const { return nb_pokemon_; }
  // By the game's id_number; false if not in scope.
  bool species(uint16_t id, BaseSpecies* out) const;
  bool species_at(int index, BaseSpecies* out) const;
  // By symbol hash; returns the id or 0.
  uint16_t species_by_hash(uint32_t hash) const;
  bool in_scope(uint16_t id) const { return index_of(id) >= 0; }

  static int move_count(const BaseSpecies& s);
  static LevelMove level_move(const BaseSpecies& s, int i);
  static int evolution_count(const BaseSpecies& s);
  static Evolution evolution(const BaseSpecies& s, int i);

  int move_total() const { return move_count_; }
  bool move(uint16_t index, MoveInfo* out) const;
  // LRNM: the move a TM or HM item teaches (kNone16: not a machine), and
  // whether a species can be taught a move (Pokemon#compatible_with_move?).
  uint16_t machine_move(uint32_t item) const;
  int machine_count() const;
  uint16_t machine_at(int i) const;  // the i-th machine's move
  bool can_be_taught(int species, uint16_t move) const;
  uint16_t move_by_hash(uint32_t hash) const;  // kNone16 if unknown

  // ITMN: a held item is stored by id_number, everything else names items by
  // symbol hash. 0 = no such item.
  uint32_t item_hash(uint16_t number) const;
  uint16_t item_number(uint32_t hash) const;
  const char* item_name(uint16_t number) const;

  int ability_total() const { return ability_count_; }
  uint32_t ability_hash(uint16_t index) const;
  const char* ability_name(uint16_t index) const;
  const char* ability_description(uint16_t index) const;
  uint16_t ability_by_hash(uint32_t hash) const;

  int type_total() const { return type_count_; }
  uint32_t type_hash(uint8_t t) const;
  const char* type_name(uint8_t t) const;
  uint8_t type_flags(uint8_t t) const;  // bit0 special, bit1 pseudo-type
  // 0 immune, 1 not very effective, 2 normal, 4 super effective.
  uint8_t effectiveness(uint8_t attack, uint8_t defend) const;

  int nature_total() const { return nature_count_; }
  const char* nature_name(int n) const;
  uint32_t nature_hash(int n) const;
  // Stat raised / lowered by 10% (0 = none; HP is never changed).
  void nature_stats(int n, uint8_t* up, uint8_t* down) const;

  int growth_total() const { return growth_count_; }
  int max_level() const { return max_level_; }
  uint32_t growth_hash(uint8_t g) const;
  uint32_t min_exp(uint8_t growth, int level) const;
  int level_for_exp(uint8_t growth, uint32_t exp) const;

  bool egg(uint16_t id, EggInfo* out) const;  // by species; false without EGGS
  // EGGI: an egg picture, encoded like a mons.pak sprite. 0 = the plain egg.
  const uint8_t* egg_art(int id, uint32_t* size) const;

  // IF 6.9 soft level cap (LCAP, Settings::LEVEL_CAPS_KANTO): the cap for this
  // many badges, or 0 when there is none (older packs, or all badges earned).
  // getCurrentLevelCap: hard mode raises it by 10%.
  int level_cap(int badges, bool hard = false) const;

 private:
  int index_of(uint16_t id) const;
  const char* str(const PackRecord& r, uint32_t off) const;

  PackRecord spec_, move_, abil_, type_, natr_, grow_, lcap_, lrnm_, itmn_, eggs_, eggi_;
  int spec_count_ = 0, nb_pokemon_ = 0;
  int move_count_ = 0, ability_count_ = 0, type_count_ = 0, nature_count_ = 0;
  int growth_count_ = 0, max_level_ = 0;
};

}  // namespace pif::mon
