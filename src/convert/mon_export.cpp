#include "convert/mon_export.h"

#include "convert/data_export.h"
#include "convert/limits.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <set>
#include <tuple>

#include "core/symbol.h"

namespace pif::convert {

namespace {
const char* const kStats[] = {"HP", "ATTACK", "DEFENSE", "SPECIAL_ATTACK", "SPECIAL_DEFENSE", "SPEED"};
constexpr size_t kSpecSize = 84;
constexpr size_t kMoveSize = 28;
constexpr size_t kTrainerSize = 32;
constexpr size_t kModeMonSize = 40;  // TRNM and TRNX parties
// Remix and Expert Mode have their own data where it differs.
constexpr const char* kEncounterFiles[] = {"encounters.dat", "encounters_remix.dat"};
constexpr const char* kTrainerFiles[] = {"trainers.dat", "trainers_remix.dat", "trainers_expert.dat"};
constexpr uint32_t kPlaceholderFlag = 0x80000000u;

// Encounter types the runtime knows, in its order (src/world/encounters.h).
const char* const kEncounterTypes[] = {
    "Land", "LandDay", "LandNight", "LandMorning", "LandAfternoon", "LandEvening", "Land1", "Land2", "Land3",
    "Cave", "CaveDay", "CaveNight", "CaveMorning", "CaveAfternoon", "CaveEvening",
    "Water", "WaterDay", "WaterNight", "WaterMorning", "WaterAfternoon", "WaterEvening",
    "OldRod", "GoodRod", "SuperRod", "RockSmash"};

int stat_index(const std::string& s) {
  for (int k = 0; k < 6; ++k)
    if (s == kStats[k]) return k;
  return 0;
}

int gender_kind(const std::string& s) {
  if (s == "AlwaysMale") return 1;
  if (s == "AlwaysFemale") return 2;
  if (s == "Genderless") return 3;
  return 0;
}

// /\AB(\d+)H(\d+)\z/
bool fusion_symbol(const std::string& s, int64_t* body, int64_t* head) {
  if (s.size() < 4 || s.size() > 16 || s[0] != 'B') return false;
  size_t k = 1;
  int64_t b = 0, h = 0;
  const size_t b0 = k;
  while (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) b = b * 10 + (s[k++] - '0');
  if (k == b0 || k >= s.size() || s[k] != 'H') return false;
  const size_t h0 = ++k;
  while (k < s.size() && std::isdigit(static_cast<unsigned char>(s[k]))) h = h * 10 + (s[k++] - '0');
  if (k == h0 || k != s.size()) return false;
  *body = b;
  *head = h;
  return true;
}

bool all_digits(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s)
    if (!std::isdigit(static_cast<unsigned char>(c))) return false;
  return s.size() <= 9;
}

int64_t rv_int(const RValue* v, int64_t fallback = 0) { return v && v->kind == RValue::Kind::Int ? v->i : fallback; }
std::string rv_str(const RValue* v) {
  return v && (v->kind == RValue::Kind::Str || v->kind == RValue::Kind::Sym) ? v->s : std::string();
}
}  // namespace

uint32_t MonExport::sym_hash(const std::string& s) const { return pif::symbol_hash(s.c_str()); }

std::vector<const MNode*> MonExport::unique(const Marshal& m) const {
  std::vector<const MNode*> out;
  std::set<std::string> seen;
  for (const auto& kv : m.root().pairs) {
    const MNode& o = m.at(kv.second);
    const std::string id = m.ivar(o, "id").s;
    if (!seen.insert(id).second) continue;
    out.push_back(&o);
  }
  std::stable_sort(out.begin(), out.end(), [&](const MNode* a, const MNode* b) {
    return to_i(m.ivar(*a, "id_number")) < to_i(m.ivar(*b, "id_number"));
  });
  return out;
}

int64_t MonExport::species_number(const std::string& sym) const {
  auto it = species_by_sym_.find(sym);
  return it == species_by_sym_.end() ? -1 : to_i(sp(*it->second, "id_number"));
}

std::string MonExport::species_symbol(int n) const {
  auto it = species_by_number_.find(n);
  return it == species_by_number_.end() ? std::string() : sp(*it->second, "id").s;
}

int64_t MonExport::slash_fusion_number(const std::string& s) const {
  const size_t slash = s.find('/');
  const std::string a = s.substr(0, slash), b = s.substr(slash + 1);
  const int64_t head = all_digits(a) ? std::atoll(a.c_str()) : species_number(a);
  const int64_t body = all_digits(b) ? std::atoll(b.c_str()) : species_number(b);
  return body * nb_pokemon_ + head;
}

bool MonExport::records(std::vector<Record>* out) {
  spm_ = game_.load("species.dat");
  mvm_ = game_.load("moves.dat");
  abm_ = game_.load("abilities.dat");
  tym_ = game_.load("types.dat");
  if (!spm_ || !mvm_ || !abm_ || !tym_) {
    error_ = game_.error();
    return false;
  }
  nb_pokemon_ = rv_int(game_.constant("NB_POKEMON"), -1);
  if (nb_pokemon_ <= 0 || nb_pokemon_ > kMaxSpecies) {
    error_ = "script constant NB_POKEMON not found";
    return false;
  }
  for (const auto& kv : spm_->root().pairs) {
    const MNode& k = spm_->at(kv.first);
    if (k.type == MType::Symbol) species_by_sym_[k.s] = &spm_->at(kv.second);
  }
  for (const MNode* s : unique(*spm_)) species_by_number_[to_i(sp(*s, "id_number"))] = s;

  if (!compute_scope()) return false;
  moves_ = unique(*mvm_);
  for (size_t k = 0; k < moves_.size(); ++k) move_index_[iv(*mvm_, *moves_[k], "id").s] = static_cast<int>(k);
  abilities_ = unique(*abm_);
  for (size_t k = 0; k < abilities_.size(); ++k)
    ability_index_[iv(*abm_, *abilities_[k], "id").s] = static_cast<int>(k);
  game_.table("GrowthRate", true, &growth_);
  for (size_t k = 0; k < growth_.size(); ++k) growth_index_[rv_str(growth_[k].get("id"))] = static_cast<int>(k);
  std::vector<RValue> genders;
  game_.table("GenderRatio", true, &genders);
  for (const RValue& g : genders) female_chance_[rv_str(g.get("id"))] = rv_int(g.get("female_chance"));

  out->push_back({"SPEC", spec_record()});
  out->push_back({"MOVE", move_record()});
  out->push_back({"ABIL", ability_record()});
  out->push_back({"TYPE", type_record()});
  out->push_back({"NATR", nature_record()});
  std::vector<uint8_t> grow;
  if (!growth_record(&grow)) return false;
  out->push_back({"GROW", std::move(grow)});
  out->push_back({"ENCT", encounter_record("encounters.dat")});
  out->push_back({"TRNR", trainer_record("trainers.dat", false)});
  if (game_.exists("Data/encounters_remix.dat")) out->push_back({"ENCM", encounter_record("encounters_remix.dat")});
  if (game_.exists("Data/trainers_remix.dat")) out->push_back({"TRNM", trainer_record("trainers_remix.dat", true)});
  if (game_.exists("Data/trainers_expert.dat")) out->push_back({"TRNX", trainer_record("trainers_expert.dat", true)});
  if (std::vector<uint8_t> bt = frontier_record(); !bt.empty()) out->push_back({"BTTR", std::move(bt)});
  if (std::vector<uint8_t> ga = gallery_record(); !ga.empty()) out->push_back({"GALR", std::move(ga)});
  out->push_back({"LRNM", learnable_record()});
  if (std::vector<uint8_t> e4 = league_record(); !e4.empty()) out->push_back({"E4RM", std::move(e4)});
  out->push_back({"EGGS", egg_record()});
  if (std::vector<uint8_t> art = egg_art_record(); !art.empty()) out->push_back({"EGGI", std::move(art)});
  std::vector<uint8_t> lcap;
  if (level_cap_record(&lcap)) out->push_back({"LCAP", std::move(lcap)});
  return error_.empty();
}

// ---- scope ----------------------------------------------------------------

void MonExport::add_species_sym(const std::string& sym, std::map<int64_t, bool>* out) const {
  int64_t b = 0, h = 0;
  if (fusion_symbol(sym, &b, &h)) {
    (*out)[b] = true;
    (*out)[h] = true;
  } else if (sym.find('/') != std::string::npos) {
    const int64_t id = slash_fusion_number(sym);
    if (id > 0) (*out)[id / nb_pokemon_] = (*out)[id % nb_pokemon_] = true;
  } else {
    const int64_t n = species_number(sym);
    if (n >= 0) (*out)[n] = true;
  }
}

void MonExport::referenced_species(std::map<int64_t, bool>* out) {
  auto in_maps = [&](int64_t id) { return std::find(maps_.begin(), maps_.end(), id) != maps_.end(); };
  for (const char* file : kEncounterFiles) {
    const Marshal* em = game_.exists(std::string("Data/") + file) ? game_.load(file) : nullptr;
    if (em) {
      for (const auto& kv : em->root().pairs) {
        const MNode& e = em->at(kv.second);
        if (!in_maps(to_i(em->ivar(e, "map")))) continue;
        for (const auto& t : em->ivar(e, "types").pairs)
          for (int slot : em->at(t.second).items) add_species_sym(em->item(em->at(slot), 1).s, out);
      }
    }
  }
  static const std::regex r1(
      "TrainerBattle\\w*\\((?:PBTrainers::|:)(\\w+),\\s*\"([^\"]+)\".*?\\),\\s*(?:false|true),\\s*(\\d+)");
  static const std::regex r2(
      "TrainerBattle\\((?:PBTrainers::|:)(\\w+),\\s*\"([^\"]+)\"\\s*(?:,\\s*_I\\(\"[^\"]*\"\\))?\\s*\\)");
  // pbDoubleTrainerBattle(type, name, version, (speech), type, name, version, ...)
  static const std::regex two(
      "DoubleTrainerBattle\\((?:PBTrainers::|:)(\\w+),\\s*\"([^\"]+)\",\\s*(\\d+),.*?\\),\\s*(?:PBTrainers::|:)(\\w+),"
      "\\s*\"([^\"]+)\",\\s*(\\d+)");
  // pbRegisterPartner, where the type or the name may be in `a`, set the line before.
  static const std::regex set_a("^a\\s*=\\s*(?:PBTrainers::|:|\")(\\w+)");
  static const std::regex partner("pbRegisterPartner\\((?:PBTrainers::)?(\\w+),\\s*\"?(\\w+)\"?,\\s*(\\d+)\\)");
  static const std::regex r3("type_expert_battle\\(:(\\w+)\\)");
  std::vector<TrainerKey> trainers;
  std::set<int64_t> called;  // common events
  for (int id : maps_) {
    const Marshal* mm = game_.map(id);
    if (!mm) continue;
    for (const auto& ev : mm->ivar(mm->root(), "events").pairs) {
      for (int pg : mm->ivar(mm->at(ev.second), "pages").items) {
        std::string a;
        for (int ci : mm->ivar(mm->at(pg), "list").items) {
          const MNode& c = mm->at(ci);
          const int64_t code = to_i(mm->ivar(c, "code"));
          if (code == 117) called.insert(to_i(mm->item(mm->ivar(c, "parameters"), 0)));
          if (code != 355 && code != 655 && code != 111) continue;
          std::string text;
          const MNode& params = mm->ivar(c, "parameters");
          for (size_t k = 0; k < params.items.size(); ++k) text += (k ? " " : "") + to_s(*mm, mm->at(params.items[k]));
          // :([A-Za-z][A-Za-z0-9_]*)
          for (size_t p = 0; p + 1 < text.size(); ++p) {
            if (text[p] != ':' || !std::isalpha(static_cast<unsigned char>(text[p + 1]))) continue;
            size_t e = p + 1;
            while (e < text.size() && (std::isalnum(static_cast<unsigned char>(text[e])) || text[e] == '_')) ++e;
            add_species_sym(text.substr(p + 1, e - p - 1), out);
            p = e - 1;
          }
          if (text.size() > kMaxEventScript) continue;
          for (std::sregex_iterator it(text.begin(), text.end(), r1), end; it != end; ++it)
            trainers.push_back({(*it)[1].str(), (*it)[2].str(), std::atoll((*it)[3].str().c_str())});
          for (std::sregex_iterator it(text.begin(), text.end(), r2), end; it != end; ++it)
            trainers.push_back({(*it)[1].str(), (*it)[2].str(), 0});
          for (std::sregex_iterator it(text.begin(), text.end(), two), end; it != end; ++it) {
            trainers.push_back({(*it)[1].str(), (*it)[2].str(), std::atoll((*it)[3].str().c_str())});
            trainers.push_back({(*it)[4].str(), (*it)[5].str(), std::atoll((*it)[6].str().c_str())});
          }
          std::smatch am;
          if (std::regex_search(text, am, set_a)) a = am[1].str();
          for (std::sregex_iterator it(text.begin(), text.end(), partner), end; it != end; ++it) {
            const std::string type = (*it)[1].str(), name = (*it)[2].str();
            trainers.push_back({type == "a" ? a : type, name == "a" ? a : name, std::atoll((*it)[3].str().c_str())});
          }
          // type_expert_battle(:TYPE): the type's only trainer.
          for (std::sregex_iterator it(text.begin(), text.end(), r3), end; it != end; ++it) {
            const std::string type = "TYPE_EXPERT_" + (*it)[1].str();
            const Marshal* tm = game_.exists("Data/trainers.dat") ? game_.load("trainers.dat") : nullptr;
            if (!tm) continue;
            for (const auto& kv : tm->root().pairs) {
              const MNode& k = tm->at(kv.first);
              if (k.type != MType::Array || k.items.size() != 3 || tm->item(k, 0).s != type) continue;
              trainers.push_back({type, tm->item(k, 1).s, to_i(tm->item(k, 2))});
              break;
            }
          }
          // Miguel's team at this level is every fossil the player didn't pick.
          if (text.find("fossilsGuyBattle") != std::string::npos)
            for (const char* sym : {"B89H110", "KABUTOPS", "OMASTAR", "ARMALDO", "CRADILY", "CRANIDOS", "SHIELDON"}) add_species_sym(sym, out);
        }
      }
    }
  }
  // The Pokémon that roam Johto and the Sevii Islands (Settings::ROAMING_SPECIES).
  if (in_maps(262))
    for (const char* sym : {"ENTEI", "RAIKOU", "SUICUNE"}) add_species_sym(sym, out);
  if (in_maps(526))
    for (const char* sym : {"LATIAS", "LATIOS", "FEEBAS"}) add_species_sym(sym, out);
  // League rematches.
  if (const RValue* pool = league_pool())
    for (const auto& [type, mons] : pool->pairs)
      for (const RValue& pk : mons.items) {
        const RValue* s = pk.get("species");
        if (!s) continue;
        if (s->items.empty()) add_species_sym(s->s, out);
        for (const RValue& half : s->items) add_species_sym(half.s, out);
      }
  if (league_pool()) add_species_sym("MINIOR_C", out);  // what Shields Down turns MINIOR_M into
  // Wild battles in the common events the maps call (the sand piles).
  const Marshal* cm =
      !called.empty() && game_.exists("Data/CommonEvents.rxdata") ? game_.load("CommonEvents.rxdata") : nullptr;
  static const std::regex wild("pbWildBattle\\(:([A-Za-z0-9_]+)");
  for (int64_t id : called) {
    if (!cm || id < 0 || static_cast<size_t>(id) >= cm->root().items.size()) continue;
    const MNode& ev = cm->item(cm->root(), static_cast<size_t>(id));
    if (ev.type == MType::Nil) continue;
    for (int ci : cm->ivar(ev, "list").items) {
      const MNode& c = cm->at(ci);
      const int64_t code = to_i(cm->ivar(c, "code"));
      if (code != 355 && code != 655 && code != 111) continue;
      std::string text;
      for (int k : cm->ivar(c, "parameters").items) text += to_s(*cm, cm->at(k)) + " ";
      if (text.size() > kMaxEventScript) continue;
      for (std::sregex_iterator it(text.begin(), text.end(), wild), end; it != end; ++it)
        add_species_sym((*it)[1].str(), out);
    }
  }
  trainer_keys_.clear();
  for (const TrainerKey& k : trainers)
    if (std::find(trainer_keys_.begin(), trainer_keys_.end(), k) == trainer_keys_.end()) trainer_keys_.push_back(k);
  for (const char* file : kTrainerFiles) {
    const Marshal* tm = game_.exists(std::string("Data/") + file) ? game_.load(file) : nullptr;
    if (tm) {
      for (const TrainerKey& key : trainer_keys_) {
        for (const auto& kv : tm->root().pairs) {
          const MNode& k = tm->at(kv.first);
          if (k.type != MType::Array || k.items.size() != 3) continue;
          if (tm->item(k, 0).s != key.type || tm->item(k, 1).s != key.name || to_i(tm->item(k, 2)) != key.version)
            continue;
          for (int pk : tm->ivar(tm->at(kv.second), "pokemon").items)
            add_species_sym(tm->get_sym(tm->at(pk), "species").s, out);
          break;
        }
      }
    }
  }
}

bool MonExport::compute_scope() {
  std::map<int64_t, bool> refs;
  referenced_species(&refs);
  std::set<int64_t> ids;
  if (!species_arg_.empty()) {
    for (int n : species_arg_) ids.insert(n);
  } else {
    for (int64_t n = 1; n <= nb_pokemon_; ++n) ids.insert(n);  // and the three-way fusions the maps use
    for (const auto& kv : refs) ids.insert(kv.first);
  }
  scope_.clear();
  for (int64_t n : ids)
    if (species_by_number_.count(n)) scope_.push_back(static_cast<int>(n));
  return true;
}

// ---- records --------------------------------------------------------------

int MonExport::type_number(const std::string& sym) const {
  const MNode& t = tym_->get_sym(tym_->root(), sym.c_str());
  if (t.type == MType::Nil) return 0;
  return static_cast<int>(to_i(tym_->ivar(t, "id_number")));
}

uint16_t MonExport::ability(const MNode& sym) const {
  if (sym.type == MType::Nil) return 0xFFFF;
  auto it = ability_index_.find(sym.s);
  return it == ability_index_.end() ? 0xFFFF : static_cast<uint16_t>(it->second);
}

std::vector<uint8_t> MonExport::spec_record() {
  const RValue* nat = game_.constant("NAT_DEX_MAPPING");
  const RValue* split = game_.constant("SPLIT_NAMES");
  const size_t base = 4 + kSpecSize * scope_.size();
  StringTable strings(base);
  struct Entry {
    const MNode* sp;
    int64_t nat_dex;
    std::string prefix, suffix;
    std::vector<std::pair<int64_t, int>> moves;
    std::vector<std::tuple<int64_t, uint32_t, uint32_t>> evos;
  };
  std::vector<Entry> entries;
  for (int n : scope_) {
    Entry e;
    e.sp = species_by_number_[n];
    e.nat_dex = n;
    if (nat && nat->kind == RValue::Kind::Hash)
      for (const auto& kv : nat->pairs)
        if (kv.first.kind == RValue::Kind::Int && kv.first.i == n && kv.second.kind == RValue::Kind::Int) e.nat_dex = kv.second.i;
    const RValue* names = nullptr;
    if (split && split->kind == RValue::Kind::Array && e.nat_dex >= 0 && static_cast<size_t>(e.nat_dex) < split->items.size())
      names = &split->items[static_cast<size_t>(e.nat_dex)];
    else if (split && split->kind == RValue::Kind::Hash)
      for (const auto& kv : split->pairs)
        if (kv.first.kind == RValue::Kind::Int && kv.first.i == e.nat_dex) names = &kv.second;
    if (names && names->kind == RValue::Kind::Array && names->items.size() >= 2) {
      e.prefix = rv_str(&names->items[0]);
      e.suffix = rv_str(&names->items[1]);
    }
    for (int mv : sp(*e.sp, "moves").items) {
      const MNode& pair = spm_->at(mv);
      e.moves.emplace_back(to_i(spm_->item(pair, 0)), move_index_[spm_->item(pair, 1).s]);
    }
    for (int ev : sp(*e.sp, "evolutions").items) {
      const MNode& a = spm_->at(ev);
      if (truthy(spm_->item(a, 3))) continue;
      const int64_t tn = species_number(spm_->item(a, 0).s);
      if (std::find(scope_.begin(), scope_.end(), tn) == scope_.end()) continue;
      const MNode& param = spm_->item(a, 2);
      const uint32_t p = param.type == MType::Int ? static_cast<uint32_t>(param.i)
                         : param.type == MType::Symbol ? sym_hash(param.s) : 0u;
      const MNode& method = spm_->item(a, 1);
      e.evos.emplace_back(tn, method.type == MType::Nil ? 0u : sym_hash(method.s), p);
    }
    entries.push_back(std::move(e));
  }
  for (const Entry& e : entries) {
    strings.add(sp(*e.sp, "real_name").s);
    strings.add(e.prefix);
    strings.add(e.suffix);
  }
  size_t list_base = base + strings.bytes().size();
  list_base += (4 - list_base % 4) % 4;
  Bytes fixed, lists;
  for (const Entry& e : entries) {
    const MNode& s = *e.sp;
    const uint32_t moves_off = static_cast<uint32_t>(list_base + lists.size());
    lists.u16(static_cast<int64_t>(e.moves.size())).u16(0);
    for (const auto& m : e.moves) lists.u8(m.first).u8(0).u16(m.second);
    const uint32_t evo_off = static_cast<uint32_t>(list_base + lists.size());
    lists.u16(static_cast<int64_t>(e.evos.size())).u16(0);
    for (const auto& ev : e.evos) lists.u16(std::get<0>(ev)).u16(0).u32(std::get<1>(ev)).u32(std::get<2>(ev));
    const std::string gr = sp(s, "gender_ratio").s;
    const MNode& abil = sp(s, "abilities");
    const MNode& hidden = sp(s, "hidden_abilities");
    const MNode& type1 = sp(s, "type1");
    const MNode& type2 = sp(s, "type2");
    fixed.u16(pack_species(to_i(sp(s, "id_number")))).u16(pack_species(e.nat_dex)).u32(sym_hash(sp(s, "id").s));
    fixed.u32(strings.add(sp(s, "real_name").s)).u32(strings.add(e.prefix)).u32(strings.add(e.suffix));
    fixed.u8(type_number(type1.s)).u8(type_number(truthy(type2) ? type2.s : type1.s));
    for (const char* st : kStats) fixed.u8(to_i(spm_->get_sym(sp(s, "base_stats"), st)));
    for (const char* st : kStats) fixed.u8(to_i(spm_->get_sym(sp(s, "evs"), st)));
    auto gi = growth_index_.find(sp(s, "growth_rate").s);
    auto fc = female_chance_.find(gr);
    fixed.u16(to_i(sp(s, "base_exp"))).u8(gi == growth_index_.end() ? 0 : gi->second).u8(gender_kind(gr));
    fixed.u8(fc == female_chance_.end() ? 0 : fc->second).u8(to_i(sp(s, "catch_rate"))).u8(to_i(sp(s, "happiness")));
    fixed.u8(truthy(sp(s, "alwaysUseGeneratedSprite")) ? 1 : 0);
    fixed.u16(ability(spm_->item(abil, 0))).u16(ability(spm_->item(abil, 1)));
    fixed.u16(ability(spm_->item(hidden, 0))).u16(ability(spm_->item(hidden, 1)));
    fixed.u16(to_i(sp(s, "height"))).u16(to_i(sp(s, "weight")));
    for (const char* k : {"back_sprite_x", "back_sprite_y", "front_sprite_x", "front_sprite_y", "front_sprite_altitude",
                          "shadow_x"})
      fixed.u8(to_i(sp(s, k)));
    int shape = 0;
    for (int k = 0; k < kShapeCount; ++k)
      if (sp(s, "shape").s == kShapes[k]) shape = k + 1;
    fixed.u8(to_i(sp(s, "shadow_size"))).u8(shape).u16(0);
    fixed.u32(moves_off).u32(evo_off);
    for (const char* k : {"wild_item_common", "wild_item_uncommon", "wild_item_rare"})
      fixed.u32(truthy(sp(s, k)) ? sym_hash(sp(s, k).s) : 0u);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(scope_.size())).u16(nb_pokemon_).raw(fixed.b).raw(strings.bytes());
  out.b.resize(out.b.size() + (list_base - base - strings.bytes().size()), 0);
  out.raw(lists.b);
  return out.b;
}

std::vector<uint8_t> MonExport::move_record() {
  std::vector<RValue> target_rows;
  game_.table("Target", true, &target_rows);
  const size_t base = 4 + kMoveSize * moves_.size();
  StringTable strings(base);
  Bytes fixed;
  for (const MNode* m : moves_) {
    auto mv = [&](const char* k) -> const MNode& { return iv(*mvm_, *m, k); };
    uint32_t flags = 0;
    for (char c : to_s(*mvm_, mv("flags")))
      if (c >= 'a' && c <= 'z') flags += 1u << (c - 'a');
    int target = 0xFF;
    const MNode& tgt = mv("target");
    for (size_t k = 0; k < target_rows.size(); ++k) {
      const RValue* id = target_rows[k].get("id");
      if (id && tgt.type == MType::Symbol && id->kind == RValue::Kind::Sym && id->s == tgt.s) {
        target = static_cast<int>(k);
        break;
      }
    }
    fixed.u32(sym_hash(mv("id").s)).u32(strings.add(mv("real_name").s)).u32(strings.add(mv("real_description").s));
    fixed.u32(strings.add(mv("function_code").s)).u8(type_number(mv("type").s)).u8(to_i(mv("category")));
    fixed.u8(clamp(to_i(mv("base_damage")), 0, 255)).u8(clamp(to_i(mv("accuracy")), 0, 255)).u8(to_i(mv("total_pp")));
    fixed.u8(to_i(mv("effect_chance"))).u8(to_i(mv("priority"))).u8(target).u32(flags);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(moves_.size())).u16(0).raw(fixed.b).raw(strings.bytes());
  return out.b;
}

std::vector<uint8_t> MonExport::ability_record() {
  StringTable strings(4 + 12 * abilities_.size());
  Bytes fixed;
  for (const MNode* a : abilities_)
    fixed.u32(sym_hash(iv(*abm_, *a, "id").s))
        .u32(strings.add(iv(*abm_, *a, "real_name").s))
        .u32(strings.add(iv(*abm_, *a, "real_description").s));
  Bytes out;
  out.u16(static_cast<int64_t>(abilities_.size())).u16(0).raw(fixed.b).raw(strings.bytes());
  return out.b;
}

// LRNM: who can be taught what (Pokemon#compatible_with_move?): machines, then
// a row of species bits per move (docs/FORMATS.md).
std::vector<uint8_t> MonExport::learnable_record() {
  std::map<int, std::vector<uint8_t>> rows;  // MOVE index -> bits
  const size_t size = (scope_.size() + 31) / 32 * 4;
  auto index_of = [&](const std::string& id) {
    const auto it = move_index_.find(id);
    return it == move_index_.end() ? -1 : it->second;
  };
  for (int n : scope_)
    for (int mv : sp(*species_by_number_[n], "tutor_moves").items)
      if (const int k = index_of(spm_->at(mv).s); k >= 0) rows[k].resize(size);
  struct Machine {
    uint32_t item;
    int move;
  };
  std::vector<Machine> machines;
  const Marshal* im = game_.exists("Data/items.dat") ? game_.load("items.dat") : nullptr;
  if (im)
    for (const MNode* it : unique(*im)) {
      const MNode& mv = iv(*im, *it, "move");
      const int k = mv.type == MType::Symbol ? index_of(mv.s) : -1;
      if (k < 0) continue;
      machines.push_back({sym_hash(iv(*im, *it, "id").s), k});
      rows[k].resize(size);
    }
  std::sort(machines.begin(), machines.end(), [](const Machine& a, const Machine& b) { return a.item < b.item; });
  for (size_t i = 0; i < scope_.size(); ++i) {
    auto mark = [&](const std::string& id) {
      const auto it = rows.find(index_of(id));
      if (it != rows.end()) it->second[i / 8] = static_cast<uint8_t>(it->second[i / 8] | 1u << (i % 8));
    };
    const MNode& s = *species_by_number_[scope_[i]];
    for (int mv : sp(s, "tutor_moves").items) mark(spm_->at(mv).s);
    for (int mv : sp(s, "egg_moves").items) mark(spm_->at(mv).s);
    for (int mv : sp(s, "moves").items) mark(spm_->item(spm_->at(mv), 1).s);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(rows.size())).u16(static_cast<int64_t>(scope_.size()));
  out.u16(static_cast<int64_t>(machines.size())).u16(0);
  for (const Machine& m : machines)
    out.u32(m.item).u16(static_cast<int64_t>(std::distance(rows.begin(), rows.find(m.move)))).u16(0);
  for (const auto& kv : rows) out.u16(kv.first).u16(0).raw(kv.second);
  return out.b;
}

std::vector<uint8_t> MonExport::type_record() {
  const std::vector<const MNode*> types = unique(*tym_);
  const int64_t count = types.empty() ? 0 : clamp(to_i(iv(*tym_, *types.back(), "id_number")), 0, 254) + 1;
  std::map<int64_t, const MNode*> by_num;
  for (const MNode* t : types) by_num[to_i(iv(*tym_, *t, "id_number"))] = t;
  StringTable strings(static_cast<size_t>(4 + 12 * count + count * count));
  Bytes fixed, chart;
  auto has = [&](const MNode& list, const std::string& sym) {
    for (int k : list.items)
      if (tym_->at(k).s == sym) return true;
    return false;
  };
  for (int64_t n = 0; n < count; ++n) {
    const MNode* t = by_num.count(n) ? by_num[n] : nullptr;
    const int flags = t ? ((truthy(iv(*tym_, *t, "special_type")) ? 1 : 0) | (truthy(iv(*tym_, *t, "pseudo_type")) ? 2 : 0)) : 2;
    fixed.u32(t ? sym_hash(iv(*tym_, *t, "id").s) : 0).u32(strings.add(t ? iv(*tym_, *t, "real_name").s : ""));
    fixed.u8(flags).u8(0).u8(0).u8(0);
  }
  for (int64_t a = 0; a < count; ++a) {
    const MNode* at = by_num.count(a) ? by_num[a] : nullptr;
    for (int64_t d = 0; d < count; ++d) {
      const MNode* dt = by_num.count(d) ? by_num[d] : nullptr;
      int eff = 2;
      if (dt && at) {
        const std::string sym = iv(*tym_, *at, "id").s;
        if (has(iv(*tym_, *dt, "immunities"), sym)) eff = 0;
        else if (has(iv(*tym_, *dt, "weaknesses"), sym)) eff = 4;
        else if (has(iv(*tym_, *dt, "resistances"), sym)) eff = 1;
      }
      chart.u8(eff);
    }
  }
  Bytes out;
  out.u16(count).u16(0).raw(fixed.b).raw(chart.b).raw(strings.bytes());
  return out.b;
}

std::vector<uint8_t> MonExport::nature_record() {
  std::vector<RValue> natures;
  game_.table("Nature", true, &natures);
  std::stable_sort(natures.begin(), natures.end(),
                   [](const RValue& a, const RValue& b) { return rv_int(a.get("id_number")) < rv_int(b.get("id_number")); });
  StringTable strings(4 + 12 * natures.size());
  Bytes fixed;
  for (const RValue& n : natures) {
    int up = 0, down = 0;
    if (const RValue* ch = n.get("stat_changes"))
      for (const RValue& c : ch->items) {
        if (c.items.size() < 2) continue;
        if (rv_int(&c.items[1]) > 0) up = stat_index(c.items[0].s);
        else down = stat_index(c.items[0].s);
      }
    fixed.u32(sym_hash(rv_str(n.get("id")))).u32(strings.add(rv_str(n.get("name")))).u8(up).u8(down).u16(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(natures.size())).u16(0).raw(fixed.b).raw(strings.bytes());
  return out.b;
}

bool MonExport::growth_record(std::vector<uint8_t>* out) {
  const int64_t max = clamp(rv_int(game_.constant("MAXIMUM_LEVEL"), 100), 1, 255);
  Bytes b;
  b.u16(static_cast<int64_t>(growth_.size())).u16(max);
  for (const RValue& g : growth_) {
    const RValue* values = g.get("exp_values");
    if (!values || values->kind != RValue::Kind::Array || static_cast<int64_t>(values->items.size()) <= max) {
      error_ = "growth rate " + rv_str(g.get("id")) + " has no literal exp table up to the level cap";
      return false;
    }
    b.u32(sym_hash(rv_str(g.get("id"))));
    for (int64_t k = 0; k <= max; ++k) b.u32(std::max<int64_t>(rv_int(&values->items[static_cast<size_t>(k)]), 0));
  }
  *out = std::move(b.b);
  return true;
}

std::vector<uint8_t> MonExport::encounter_record(const char* file) {
  struct Entry {
    int64_t n, chance, lo, hi;
  };
  struct Table {
    int type;
    int64_t step;
    std::vector<Entry> entries;
  };
  std::map<int64_t, std::vector<Table>> maps;
  const Marshal* em = game_.exists(std::string("Data/") + file) ? game_.load(file) : nullptr;
  if (em) {
    for (const auto& kv : em->root().pairs) {
      const MNode& e = em->at(kv.second);
      if (to_i(em->ivar(e, "version")) != 0) continue;
      const int64_t id = to_i(em->ivar(e, "map"));
      const std::vector<int>& where = encounter_maps.empty() ? maps_ : encounter_maps;
      if (std::find(where.begin(), where.end(), id) == where.end()) continue;
      const MNode& steps = em->ivar(e, "step_chances");
      std::vector<Table> tables;
      for (const auto& t : em->ivar(e, "types").pairs) {
        const std::string type = em->at(t.first).s;
        int ti = -1;
        for (int k = 0; k < static_cast<int>(sizeof kEncounterTypes / sizeof *kEncounterTypes); ++k)
          if (type == kEncounterTypes[k]) ti = k;
        const MNode& slots = em->at(t.second);
        if (ti < 0 || slots.items.empty()) continue;
        std::vector<const MNode*> list;
        for (int s : slots.items) list.push_back(&em->at(s));
        std::stable_sort(list.begin(), list.end(), [&](const MNode* a, const MNode* b) {
          return to_i(em->item(*a, 0)) > to_i(em->item(*b, 0));
        });
        Table tab{ti, clamp(to_i(em->get_sym(steps, type.c_str())), 0, 255), {}};
        for (const MNode* s : list) {
          const int64_t n = species_number(em->item(*s, 1).s);
          if (n < 0 || std::find(scope_.begin(), scope_.end(), n) == scope_.end()) continue;
          tab.entries.push_back({n, to_i(em->item(*s, 0)), to_i(em->item(*s, 2)), to_i(em->item(*s, 3))});
        }
        if (!tab.entries.empty()) tables.push_back(std::move(tab));
      }
      if (!tables.empty()) maps[id] = std::move(tables);
    }
  }
  Bytes index, body;
  const size_t base = 4 + 8 * maps.size();
  for (const auto& kv : maps) {
    index.u16(kv.first).u16(static_cast<int64_t>(kv.second.size())).u32(static_cast<int64_t>(base + body.size()));
    for (const Table& t : kv.second) {
      body.u8(t.type).u8(t.step).u8(static_cast<int64_t>(t.entries.size())).u8(0);
      for (const Entry& e : t.entries) body.u16(e.n).u8(e.chance).u8(e.lo).u8(e.hi).u8(0);
    }
  }
  Bytes out;
  out.u16(static_cast<int64_t>(maps.size())).u16(0).raw(index.b).raw(body.b);
  return out.b;
}

// TRNR, and the wider TRNM and TRNX for the modes with teams of their own.
std::vector<uint8_t> MonExport::trainer_record(const char* file, bool wide) {
  const Marshal* tm = game_.exists(std::string("Data/") + file) ? game_.load(file) : nullptr;
  const Marshal* ttm = game_.exists("Data/trainer_types.dat") ? game_.load("trainer_types.dat") : nullptr;
  std::vector<RValue> nature_rows;
  game_.table("Nature", true, &nature_rows);
  struct T {
    TrainerKey key;
    const MNode* t;
    const MNode* tt;
  };
  std::vector<T> list;
  if (tm && ttm) {
    for (const TrainerKey& key : trainer_keys_) {
      const MNode* t = nullptr;
      for (const auto& kv : tm->root().pairs) {
        const MNode& k = tm->at(kv.first);
        if (k.type == MType::Array && k.items.size() == 3 && tm->item(k, 0).s == key.type &&
            tm->item(k, 1).s == key.name && to_i(tm->item(k, 2)) == key.version) {
          t = &tm->at(kv.second);
          break;
        }
      }
      const MNode& tt = ttm->get_sym(ttm->root(), key.type.c_str());
      if (!t || tt.type == MType::Nil) continue;
      list.push_back({key, t, &tt});
    }
  }
  std::stable_sort(list.begin(), list.end(), [&](const T& a, const T& b) {
    const uint32_t ha = sym_hash(a.key.type), hb = sym_hash(b.key.type);
    if (ha != hb) return ha < hb;
    if (a.key.name != b.key.name) return a.key.name < b.key.name;
    return a.key.version < b.key.version;
  });
  static const std::map<std::string, uint32_t> kPlaceholders = {{"MEW", 250}, {"DIALGA", 1}, {"PALKIA", 2}, {"GIRATINA", 3}};
  const size_t base = 4 + kTrainerSize * list.size();
  Bytes party_bytes;
  std::vector<size_t> party_offsets, party_sizes, item_counts;
  for (const T& e : list) {
    party_offsets.push_back(party_bytes.size());
    const MNode& mons = tm->ivar(*e.t, "pokemon");
    party_sizes.push_back(mons.items.size());
    for (int pi : mons.items) {
      const MNode& pk = tm->at(pi);
      const std::string sym = tm->get_sym(pk, "species").s;
      int64_t species = 0, b = 0, h = 0;
      if (kPlaceholders.count(sym)) species = kPlaceholderFlag | kPlaceholders.at(sym);
      else if (fusion_symbol(sym, &b, &h)) species = b * nb_pokemon_ + h;
      else if (sym.find('/') != std::string::npos) species = slash_fusion_number(sym);
      else species = species_number(sym);
      std::vector<int64_t> moves;
      for (int m : tm->get_sym(pk, "moves").items) moves.push_back(move_index_[tm->at(m).s]);
      while (moves.size() < 4) moves.push_back(0xFFFF);
      int64_t nature = 0xFF;
      const MNode& nat = tm->get_sym(pk, "nature");
      if (truthy(nat))
        for (const RValue& r : nature_rows)
          if (rv_str(r.get("id")) == nat.s) nature = rv_int(r.get("id_number"));
      const MNode& ai = tm->get_sym(pk, "ability_index");
      const MNode& gender = tm->get_sym(pk, "gender");
      party_bytes.u32(species).u8(to_i(tm->get_sym(pk, "level")));
      party_bytes.u8(truthy(ai) ? to_i(ai) : 0xFF).u8(truthy(gender) ? to_i(gender) : 0xFF).u8(nature);
      for (size_t k = 0; k < 4; ++k) party_bytes.u16(moves[k]);
      const MNode& item = tm->get_sym(pk, "item");
      party_bytes.u32(truthy(item) ? sym_hash(item.s) : 0u);
      if (!wide) continue;
      const MNode& named = tm->get_sym(pk, "ability");
      const MNode& ivs = tm->get_sym(pk, "iv");
      const MNode& evs = tm->get_sym(pk, "ev");
      const MNode& happiness = tm->get_sym(pk, "happiness");
      party_bytes.u32(truthy(named) ? sym_hash(named.s) : 0u);
      for (const MNode* spread : {&ivs, &evs})
        for (const char* stat : kStats) party_bytes.u8(truthy(*spread) ? clamp(to_i(tm->get_sym(*spread, stat)), 0, 255) : 0);
      party_bytes.u8((truthy(ivs) ? 1 : 0) | (truthy(evs) ? 2 : 0) | (truthy(happiness) ? 4 : 0));
      party_bytes.u8(truthy(happiness) ? clamp(to_i(happiness), 0, 255) : 0).u16(0);
    }
    const MNode& carried = tm->ivar(*e.t, "items");
    item_counts.push_back(carried.items.size());
    for (size_t k = 0; k < carried.items.size(); ++k) party_bytes.u32(sym_hash(tm->item(carried, k).s));
  }
  StringTable strings(base + party_bytes.size());
  Bytes fixed;
  for (size_t i = 0; i < list.size(); ++i) {
    const T& e = list[i];
    const MNode& skill_level = ttm->ivar(*e.tt, "skill_level");
    const MNode& base_money = ttm->ivar(*e.tt, "base_money");
    const int64_t skill = truthy(skill_level) ? to_i(skill_level) : truthy(base_money) ? to_i(base_money) : 0;
    const MNode& lose_node = tm->ivar(*e.t, "real_lose_text");
    const std::string lose = truthy(lose_node) ? lose_node.s : "...";
    fixed.u32(sym_hash(e.key.type)).u32(strings.add(e.key.name)).u32(strings.add(ttm->ivar(*e.tt, "real_name").s));
    fixed.u16(e.key.version).u8(clamp(skill, 0, 255)).u8(to_i(ttm->ivar(*e.tt, "gender")));
    fixed.u16(to_i(ttm->ivar(*e.tt, "id_number"))).u8(static_cast<int64_t>(party_sizes[i])).u8(static_cast<int64_t>(item_counts[i]));
    fixed.u32(static_cast<int64_t>(base + party_offsets[i])).u32(strings.add(lose));
    fixed.u16(clamp(truthy(base_money) ? to_i(base_money) : 30, 0, 0xFFFF)).u16(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(list.size())).u16(wide ? static_cast<int64_t>(kModeMonSize) : 0).raw(fixed.b).raw(party_bytes.b).raw(strings.bytes());
  return out.b;
}

const RValue* MonExport::league_pool() {
  if (std::find(maps_.begin(), maps_.end(), 315) == maps_.end()) return nullptr;
  return game_.constant("E4_POKEMON_POOL");
}

// E4RM: the Pokémon the Elite Four and the Champion pick from in League
// rematches (E4_POKEMON_POOL), empty when the League isn't exported.
std::vector<uint8_t> MonExport::league_record() {
  const RValue* pool = league_pool();
  if (!pool) return {};
  std::vector<RValue> nature_rows;
  game_.table("Nature", true, &nature_rows);
  Bytes index, rows;
  int64_t first = 0;
  for (const auto& [type, mons] : pool->pairs) {
    index.u32(sym_hash(type.s)).u16(first).u16(static_cast<int64_t>(mons.items.size()));
    first += static_cast<int64_t>(mons.items.size());
    for (const RValue& pk : mons.items) {
      const RValue* s = pk.get("species");
      int64_t species = 0;
      if (s && s->items.size() == 2) species = species_number(s->items[0].s) * nb_pokemon_ + species_number(s->items[1].s);
      else if (s) species = species_number(s->s);
      int64_t nature = 0xFF;
      if (const std::string n = rv_str(pk.get("nature")); !n.empty())
        for (const RValue& r : nature_rows)
          if (rv_str(r.get("id")) == n) nature = rv_int(r.get("id_number"));
      rows.u32(species).u8(rv_int(pk.get("level"))).u8(rv_int(pk.get("tier"))).u8(nature).u8(0);
      const RValue* moves = pk.get("moves");
      for (size_t k = 0; k < 4; ++k) rows.u16(moves && k < moves->items.size() ? move_index_[moves->items[k].s] : 0xFFFF);
      const std::string item = rv_str(pk.get("item")), ability = rv_str(pk.get("ability"));
      rows.u32(item.empty() ? 0u : sym_hash(item)).u32(ability.empty() ? 0u : sym_hash(ability));
    }
  }
  Bytes out;
  out.u16(static_cast<int64_t>(pool->pairs.size())).u16(0).raw(index.b).raw(rows.b);
  return out.b;
}

// BTTR: every trainer class, then the Battle Tower's trainers (trainer_lists.dat,
// the default list): class, name, greeting and what they say when they lose.
std::vector<uint8_t> MonExport::frontier_record() {
  const Marshal* lm = game_.exists("Data/trainer_lists.dat") ? game_.load("trainer_lists.dat") : nullptr;
  if (!lm) return {};
  const MNode* rows = nullptr;
  for (int li : lm->root().items)
    if (truthy(lm->item(lm->at(li), 5))) {
      rows = &lm->item(lm->at(li), 0);
      break;
    }
  if (!rows) return {};
  const Marshal* ttm = game_.exists("Data/trainer_types.dat") ? game_.load("trainer_types.dat") : nullptr;
  if (!ttm) return {};
  std::vector<std::string> classes;
  for (const auto& kv : ttm->root().pairs)
    if (ttm->at(kv.first).type == MType::Symbol) classes.push_back(ttm->at(kv.first).s);
  StringTable strings(4 + 12 * classes.size() + 16 * rows->items.size());
  Bytes out;
  out.u16(static_cast<int64_t>(classes.size())).u16(static_cast<int64_t>(rows->items.size()));
  for (const std::string& c : classes) {
    const MNode& tt = ttm->get_sym(ttm->root(), c.c_str());
    const MNode& skill = ttm->ivar(tt, "skill_level");
    const MNode& money = ttm->ivar(tt, "base_money");
    out.u32(sym_hash(c)).u32(strings.add(ttm->ivar(tt, "real_name").s));
    out.u16(clamp(truthy(skill) ? to_i(skill) : truthy(money) ? to_i(money) : 0, 0, 255));
    out.u16(clamp(truthy(money) ? to_i(money) : 30, 0, 0xFFFF));
  }
  for (int ri : rows->items) {
    const MNode& r = lm->at(ri);
    const auto it = std::find(classes.begin(), classes.end(), lm->item(r, 0).s);
    out.u16(it == classes.end() ? 0 : it - classes.begin()).u16(0);
    for (int k : {1, 2, 4}) out.u32(strings.add(lm->item(r, k).s));
  }
  out.raw(strings.bytes());
  return out.b;
}

bool MonExport::level_cap_record(std::vector<uint8_t>* out) {
  const RValue* caps = game_.constant("LEVEL_CAPS_KANTO");
  if (!caps || caps->kind != RValue::Kind::Array || caps->items.empty()) return false;
  const int64_t nb = rv_int(game_.constant("NB_BADGES"), static_cast<int64_t>(caps->items.size()));
  Bytes b;
  b.u8(nb).u8(static_cast<int64_t>(caps->items.size())).u16(0);
  for (const RValue& c : caps->items) b.u8(clamp(rv_int(&c), 0, 255));
  *out = std::move(b.b);
  return true;
}

}  // namespace pif::convert
