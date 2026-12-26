#pragma once
// Pokémon data for data.pak (twin of tools/exporter/lib/pif/mon_export.rb):
// SPEC, MOVE, ABIL, TYPE, NATR, GROW, ENCT, ENCM, TRNR, TRNM, TRNX and LCAP records.
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "convert/game.h"

namespace pif::convert {

struct Record {
  std::string fourcc;
  std::vector<uint8_t> data;
};

// SPEC and mons.pak number the three-way fusions (999999 on) from 60000.
constexpr int64_t kTripleId = 999999;
constexpr int64_t pack_species(int64_t n) { return n >= kTripleId ? n - kTripleId + 60000 : n; }

class MonExport {
 public:
  // species: explicit scope (--species), empty = all of them.
  MonExport(Game& game, std::vector<int> maps, std::vector<int> species = {})
      : game_(game), maps_(std::move(maps)), species_arg_(std::move(species)) {}

  // False with error() set when the game's data can't be read.
  bool records(std::vector<Record>* out);
  const std::string& error() const { return error_; }
  std::vector<int> encounter_maps;  // empty = the same maps

  const std::vector<int>& scope() const { return scope_; }
  struct TrainerKey {
    std::string type, name;
    int64_t version;
    bool operator==(const TrainerKey& o) const { return type == o.type && name == o.name && version == o.version; }
  };
  const std::vector<TrainerKey>& trainer_keys() const { return trainer_keys_; }
  std::string species_symbol(int n) const;

 private:
  using Node = MNode;
  static const Node& iv(const Marshal& m, const Node& obj, const char* name) { return m.ivar(obj, name); }
  const Node& sp(const Node& obj, const char* name) const { return spm_->ivar(obj, name); }
  std::vector<const Node*> unique(const Marshal& m) const;
  int64_t species_number(const std::string& sym) const;  // -1 if unknown
  int64_t slash_fusion_number(const std::string& s) const;
  uint32_t sym_hash(const std::string& s) const;

  bool compute_scope();
  void referenced_species(std::map<int64_t, bool>* out);
  void add_species_sym(const std::string& sym, std::map<int64_t, bool>* out) const;

  std::vector<uint8_t> spec_record();
  std::vector<uint8_t> move_record();
  std::vector<uint8_t> ability_record();
  std::vector<uint8_t> learnable_record();
  std::vector<uint8_t> type_record();
  std::vector<uint8_t> nature_record();
  bool growth_record(std::vector<uint8_t>* out);
  std::vector<uint8_t> encounter_record(const char* file);
  std::vector<uint8_t> trainer_record(const char* file, bool wide);
  std::vector<uint8_t> frontier_record();
  const RValue* league_pool();
  std::vector<uint8_t> league_record();
  std::vector<uint8_t> egg_record();      // egg_export.cpp
  std::vector<uint8_t> egg_art_record();
  std::vector<uint8_t> gallery_record();  // gallery_export.cpp
  bool level_cap_record(std::vector<uint8_t>* out);
  int type_number(const std::string& sym) const;
  uint16_t ability(const Node& sym) const;

  Game& game_;
  std::vector<int> maps_, species_arg_;
  std::string error_;
  const Marshal* spm_ = nullptr;  // species.dat
  const Marshal* mvm_ = nullptr;  // moves.dat
  const Marshal* abm_ = nullptr;  // abilities.dat
  const Marshal* tym_ = nullptr;  // types.dat
  int64_t nb_pokemon_ = 0;
  std::map<int64_t, const Node*> species_by_number_;
  std::map<std::string, const Node*> species_by_sym_;
  std::vector<const Node*> moves_, abilities_;
  std::map<std::string, int> move_index_, ability_index_;
  std::vector<RValue> growth_;
  std::map<std::string, int> growth_index_;
  std::map<std::string, int64_t> female_chance_;
  std::vector<int> scope_;
  std::vector<TrainerKey> trainer_keys_;
};

}  // namespace pif::convert
