#include "mon/mon_data.h"

#include "core/bytes.h"

namespace pif::mon {

namespace {
constexpr uint32_t kSpecSize = 84;
constexpr uint32_t kMoveSize = 28;

bool table(const PackRecord& r, uint32_t entry, int* count) {
  if (!r || r.size < 4) return false;
  *count = rd16(r.data);
  return 4u + entry * static_cast<uint32_t>(*count) <= r.size;
}
}  // namespace

const char* MonData::str(const PackRecord& r, uint32_t off) const {
  if (!r || off >= r.size) return "";
  // Strings are NUL-terminated; the exporter guarantees the NUL is inside.
  return reinterpret_cast<const char*>(r.data + off);
}

bool MonData::load(const PackView& data) {
  *this = MonData{};
  spec_ = data.find(fourcc("SPEC"));
  move_ = data.find(fourcc("MOVE"));
  abil_ = data.find(fourcc("ABIL"));
  type_ = data.find(fourcc("TYPE"));
  natr_ = data.find(fourcc("NATR"));
  grow_ = data.find(fourcc("GROW"));
  lcap_ = data.find(fourcc("LCAP"));
  lrnm_ = data.find(fourcc("LRNM"));
  itmn_ = data.find(fourcc("ITMN"));
  eggs_ = data.find(fourcc("EGGS"));
  eggi_ = data.find(fourcc("EGGI"));
  if (itmn_ && (itmn_.size < 4 || 4u + 16u * rd16(itmn_.data) > itmn_.size)) itmn_ = PackRecord{};
  if (lrnm_) {
    const uint8_t* d = lrnm_.data;
    if (lrnm_.size < 8 || 8u + 8u * rd16(d + 4) + rd16(d) * (4u + (rd16(d + 2) + 31u) / 32 * 4) > lrnm_.size)
      lrnm_ = PackRecord{};
  }
  if (lcap_ && (lcap_.size < 4 || 4u + lcap_.data[1] > lcap_.size)) lcap_ = PackRecord{};
  int n = 0;
  if (!table(spec_, kSpecSize, &n)) return false;
  nb_pokemon_ = rd16(spec_.data + 2);
  if (!table(move_, kMoveSize, &move_count_)) return false;
  if (!table(abil_, 12, &ability_count_)) return false;
  if (!table(type_, 12, &type_count_)) return false;
  if (4u + 12u * type_count_ + static_cast<uint32_t>(type_count_ * type_count_) > type_.size) return false;
  if (!table(natr_, 12, &nature_count_)) return false;
  if (!grow_ || grow_.size < 4) return false;
  growth_count_ = rd16(grow_.data);
  max_level_ = rd16(grow_.data + 2);
  if (4u + growth_count_ * (4u + 4u * (max_level_ + 1)) > grow_.size) return false;
  // One EGGS row per SPEC row.
  if (eggs_ && (eggs_.size < 4 || rd16(eggs_.data) != n || 4u + 20u * n > eggs_.size)) eggs_ = PackRecord{};
  if (eggi_ && (eggi_.size < 4 || 4u + 12u * rd16(eggi_.data) > eggi_.size)) eggi_ = PackRecord{};
  // Validate the list offsets once so accessors need no checks.
  for (int i = 0; i < n; ++i) {
    const uint8_t* e = spec_.data + 4 + kSpecSize * i;
    const uint32_t mo = rd32(e + 64), eo = rd32(e + 68);
    if (mo + 4 > spec_.size || eo + 4 > spec_.size) return false;
    if (mo + 4 + 4u * rd16(spec_.data + mo) > spec_.size) return false;
    if (eo + 4 + 12u * rd16(spec_.data + eo) > spec_.size) return false;
  }
  spec_count_ = n;
  return true;
}

int MonData::index_of(uint16_t id) const {
  int lo = 0, hi = spec_count_ - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint16_t v = rd16(spec_.data + 4 + kSpecSize * mid);
    if (v == id) return mid;
    if (v < id) lo = mid + 1; else hi = mid - 1;
  }
  return -1;
}

bool MonData::species(uint16_t id, BaseSpecies* out) const {
  const int i = index_of(id);
  return i >= 0 && species_at(i, out);
}

bool MonData::species_at(int index, BaseSpecies* out) const {
  if (index < 0 || index >= spec_count_) return false;
  const uint8_t* e = spec_.data + 4 + kSpecSize * index;
  BaseSpecies s;
  s.id = rd16(e);
  s.nat_dex = rd16(e + 2);
  s.hash = rd32(e + 4);
  s.name = str(spec_, rd32(e + 8));
  s.prefix = str(spec_, rd32(e + 12));
  s.suffix = str(spec_, rd32(e + 16));
  s.type1 = e[20];
  s.type2 = e[21];
  for (int k = 0; k < kStatCount; ++k) {
    s.base[k] = e[22 + k];
    s.evs[k] = e[28 + k];
  }
  s.base_exp = rd16(e + 34);
  s.growth = e[36];
  s.gender_kind = static_cast<GenderKind>(e[37]);
  s.female_chance = e[38];
  s.catch_rate = e[39];
  s.happiness = e[40];
  s.flags = e[41];
  s.abilities[0] = rd16(e + 42);
  s.abilities[1] = rd16(e + 44);
  s.hidden[0] = rd16(e + 46);
  s.hidden[1] = rd16(e + 48);
  s.height = rd16(e + 50);
  s.weight = rd16(e + 52);
  s.back_x = static_cast<int8_t>(e[54]);
  s.back_y = static_cast<int8_t>(e[55]);
  s.front_x = static_cast<int8_t>(e[56]);
  s.front_y = static_cast<int8_t>(e[57]);
  s.altitude = static_cast<int8_t>(e[58]);
  s.shadow_x = static_cast<int8_t>(e[59]);
  s.shadow_size = e[60];
  s.shape = e[61];
  s.moves = spec_.data + rd32(e + 64);
  s.evos = spec_.data + rd32(e + 68);
  for (int k = 0; k < 3; ++k) s.wild_items[k] = rd32(e + 72 + 4 * k);
  *out = s;
  return true;
}

uint16_t MonData::species_by_hash(uint32_t hash) const {
  for (int i = 0; i < spec_count_; ++i) {
    const uint8_t* e = spec_.data + 4 + kSpecSize * i;
    if (rd32(e + 4) == hash) return rd16(e);
  }
  return 0;
}

int MonData::move_count(const BaseSpecies& s) { return s.moves ? rd16(s.moves) : 0; }
LevelMove MonData::level_move(const BaseSpecies& s, int i) {
  const uint8_t* p = s.moves + 4 + 4 * i;
  return LevelMove{p[0], rd16(p + 2)};
}
int MonData::evolution_count(const BaseSpecies& s) { return s.evos ? rd16(s.evos) : 0; }
Evolution MonData::evolution(const BaseSpecies& s, int i) {
  const uint8_t* p = s.evos + 4 + 12 * i;
  return Evolution{rd16(p), rd32(p + 4), static_cast<int32_t>(rd32(p + 8))};
}

bool MonData::move(uint16_t index, MoveInfo* out) const {
  if (index >= move_count_) return false;
  const uint8_t* e = move_.data + 4 + kMoveSize * index;
  MoveInfo m;
  m.hash = rd32(e);
  m.name = str(move_, rd32(e + 4));
  m.description = str(move_, rd32(e + 8));
  m.function = str(move_, rd32(e + 12));
  m.type = e[16];
  m.category = e[17];
  m.power = e[18];
  m.accuracy = e[19];
  m.pp = e[20];
  m.effect_chance = e[21];
  m.priority = static_cast<int8_t>(e[22]);
  m.target = e[23];
  m.flags = rd32(e + 24);
  *out = m;
  return true;
}

uint32_t MonData::item_hash(uint16_t number) const {
  const int n = itmn_ && number ? rd16(itmn_.data) : 0;
  for (int i = 0; i < n; ++i)
    if (rd16(itmn_.data + 16 + 16 * i) == number) return rd32(itmn_.data + 4 + 16 * i);
  return 0;
}

uint16_t MonData::item_number(uint32_t hash) const {
  int lo = 0, hi = itmn_ ? rd16(itmn_.data) - 1 : -1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint32_t v = rd32(itmn_.data + 4 + 16 * mid);
    if (v == hash) return rd16(itmn_.data + 16 + 16 * mid);
    if (v < hash) lo = mid + 1; else hi = mid - 1;
  }
  return 0;
}

const char* MonData::item_name(uint16_t number) const {
  const int n = itmn_ && number ? rd16(itmn_.data) : 0;
  for (int i = 0; i < n; ++i)
    if (rd16(itmn_.data + 16 + 16 * i) == number) return str(itmn_, rd32(itmn_.data + 8 + 16 * i));
  return "";
}

uint16_t MonData::machine_move(uint32_t item) const {
  if (!lrnm_) return kNone16;
  const uint8_t* d = lrnm_.data;
  const int rows = rd16(d), machines = rd16(d + 4);
  const uint32_t stride = 4u + (rd16(d + 2) + 31u) / 32 * 4;
  for (int i = 0; i < machines; ++i)
    if (rd32(d + 8 + 8 * i) == item && rd16(d + 12 + 8 * i) < rows)
      return rd16(d + 8 + 8 * machines + stride * rd16(d + 12 + 8 * i));
  return kNone16;
}

int MonData::machine_count() const { return lrnm_ ? rd16(lrnm_.data + 4) : 0; }
uint16_t MonData::machine_at(int i) const {
  return i >= 0 && i < machine_count() ? machine_move(rd32(lrnm_.data + 8 + 8 * i)) : kNone16;
}

bool MonData::egg(uint16_t id, EggInfo* out) const {
  const int i = eggs_ ? index_of(id) : -1;
  if (i < 0) return false;
  const uint8_t* e = eggs_.data + 4 + 20 * i;
  EggInfo o;
  o.hatch_steps = rd16(e);
  o.groups = rd16(e + 2);
  o.baby = rd16(e + 4);
  o.plain_baby = rd16(e + 6);
  o.incense = rd32(e + 8);
  const uint32_t at = rd32(e + 12), count = rd16(e + 16);
  if (at <= eggs_.size && 2 * count <= eggs_.size - at) {
    o.moves = eggs_.data + at;
    o.move_count = static_cast<int>(count);
  }
  *out = o;
  return true;
}

const uint8_t* MonData::egg_art(int id, uint32_t* size) const {
  const int n = eggi_ ? rd16(eggi_.data) : 0;
  const uint8_t* plain = nullptr;
  for (int i = 0; i < n; ++i) {
    const uint8_t* e = eggi_.data + 4 + 12 * i;
    const uint32_t at = rd32(e + 4), len = rd32(e + 8);
    if ((rd16(e) != id && rd16(e) != 0) || at > eggi_.size || len > eggi_.size - at) continue;
    if (rd16(e) != 0 || id == 0) {
      *size = len;
      return eggi_.data + at;
    }
    plain = eggi_.data + at;
    *size = len;
  }
  return plain;
}

bool MonData::can_be_taught(int species, uint16_t move) const {
  if (!lrnm_) return false;
  const uint8_t* d = lrnm_.data;
  const int rows = rd16(d), count = rd16(d + 2);
  const uint32_t stride = 4u + (count + 31u) / 32 * 4;
  int at = -1;  // the species' SPEC entry
  for (int i = 0; i < count && i < rd16(spec_.data) && at < 0; ++i)
    if (rd16(spec_.data + 4 + kSpecSize * i) == species) at = i;
  if (at < 0) return false;
  const uint8_t* row = d + 8 + 8 * rd16(d + 4);
  for (int i = 0; i < rows; ++i, row += stride)
    if (rd16(row) == move) return (row[4 + at / 8] >> (at % 8) & 1) != 0;
  return false;
}

uint16_t MonData::move_by_hash(uint32_t hash) const {
  for (int i = 0; i < move_count_; ++i)
    if (rd32(move_.data + 4 + kMoveSize * i) == hash) return static_cast<uint16_t>(i);
  return kNone16;
}

uint32_t MonData::ability_hash(uint16_t i) const {
  return i < ability_count_ ? rd32(abil_.data + 4 + 12 * i) : 0;
}
const char* MonData::ability_name(uint16_t i) const {
  return i < ability_count_ ? str(abil_, rd32(abil_.data + 4 + 12 * i + 4)) : "";
}
const char* MonData::ability_description(uint16_t i) const {
  return i < ability_count_ ? str(abil_, rd32(abil_.data + 4 + 12 * i + 8)) : "";
}
uint16_t MonData::ability_by_hash(uint32_t hash) const {
  for (int i = 0; i < ability_count_; ++i)
    if (rd32(abil_.data + 4 + 12 * i) == hash) return static_cast<uint16_t>(i);
  return kNone16;
}

uint32_t MonData::type_hash(uint8_t t) const { return t < type_count_ ? rd32(type_.data + 4 + 12 * t) : 0; }
const char* MonData::type_name(uint8_t t) const {
  return t < type_count_ ? str(type_, rd32(type_.data + 4 + 12 * t + 4)) : "";
}
uint8_t MonData::type_flags(uint8_t t) const { return t < type_count_ ? type_.data[4 + 12 * t + 8] : 0; }
uint8_t MonData::effectiveness(uint8_t a, uint8_t d) const {
  if (a >= type_count_ || d >= type_count_) return 2;
  return type_.data[4 + 12 * type_count_ + a * type_count_ + d];
}

uint32_t MonData::nature_hash(int n) const { return n >= 0 && n < nature_count_ ? rd32(natr_.data + 4 + 12 * n) : 0; }
const char* MonData::nature_name(int n) const {
  return n >= 0 && n < nature_count_ ? str(natr_, rd32(natr_.data + 4 + 12 * n + 4)) : "";
}
void MonData::nature_stats(int n, uint8_t* up, uint8_t* down) const {
  *up = *down = 0;
  if (n < 0 || n >= nature_count_) return;
  *up = natr_.data[4 + 12 * n + 8];
  *down = natr_.data[4 + 12 * n + 9];
}

uint32_t MonData::growth_hash(uint8_t g) const {
  return g < growth_count_ ? rd32(grow_.data + 4 + g * (4u + 4u * (max_level_ + 1))) : 0;
}
uint32_t MonData::min_exp(uint8_t g, int level) const {
  if (g >= growth_count_ || level < 1) return 0;
  if (level > max_level_) level = max_level_;
  return rd32(grow_.data + 4 + g * (4u + 4u * (max_level_ + 1)) + 4 + 4u * level);
}
int MonData::level_for_exp(uint8_t g, uint32_t exp) const {
  // GrowthRate#level_from_exp.
  if (exp >= min_exp(g, max_level_)) return max_level_;
  for (int l = 1; l <= max_level_; ++l)
    if (exp < min_exp(g, l)) return l - 1;
  return max_level_;
}

int MonData::level_cap(int badges, bool hard) const {
  if (!lcap_ || badges < 0) return 0;
  const int nb_badges = lcap_.data[0], count = lcap_.data[1];
  if (badges >= nb_badges || badges >= count) return 0;
  const int cap = lcap_.data[4 + badges];
  return hard ? static_cast<int>(cap * kHardLevels) : cap;
}

}  // namespace pif::mon
