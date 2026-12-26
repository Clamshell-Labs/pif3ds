#include "world/encounters.h"

#include <algorithm>

#include "core/bytes.h"
#include "core/symbol.h"
#include "world/terrain.h"

namespace pif::world {

namespace {
constexpr uint32_t h(const char* s) { return symbol_hash(s); }

// The time-of-day variants that exist for a base type, in ENCT order after it.
bool has_time_variants(int base) { return base == kEncLand || base == kEncCave || base == kEncWater; }
}  // namespace

bool Encounters::load(const PackRecord& enct, const mon::MonData* mons, const PackRecord& encm) {
  enct_ = enct;
  encm_ = encm;
  mons_ = mons;
  for (Table& t : tables_) t = Table{};
  return (!enct || enct.size >= 4) && (!encm || encm.size >= 4);
}

void Encounters::setup(int map_id) {
  step_count_ = 0;
  for (Table& t : tables_) t = Table{};
  if (!remix || !setup_from(encm_, map_id)) setup_from(enct_, map_id);
}

// False when the record has nothing for this map.
bool Encounters::setup_from(const PackRecord& rec, int map_id) {
  if (!rec || rec.size < 4) return false;
  const int n = rd16(rec.data);
  if (4u + 8u * n > rec.size) return false;
  for (int i = 0; i < n; ++i) {
    const uint8_t* e = rec.data + 4 + 8 * i;
    if (rd16(e) != map_id) continue;
    const int tables = rd16(e + 2);
    uint32_t off = rd32(e + 4);
    for (int k = 0; k < tables; ++k) {
      if (off + 4 > rec.size) return true;
      const uint8_t* t = rec.data + off;
      const int count = t[2];
      if (off + 4 + 6u * count > rec.size) return true;
      if (t[0] < kEncTypeCount) tables_[t[0]] = Table{t + 4, count, t[1]};
      off += 4 + 6 * count;
    }
    return true;
  }
  return false;
}

bool Encounters::has_land() const {
  for (int t = kEncLand; t <= kEncLand3; ++t)
    if (has_type(t)) return true;
  return false;
}

bool Encounters::has_cave() const {
  for (int t = kEncCave; t <= kEncCaveEvening; ++t)
    if (has_type(t)) return true;
  return false;
}

bool Encounters::possible_here(const EncounterContext& c) const {
  if (c.surfing) return true;
  if (c.terrain_flags & kIce) return false;
  if (has_cave()) return true;
  return has_land() && (c.terrain_flags & kLandWildEncounters);
}

// find_valid_encounter_type_for_time (PBDayNight: day 5-19, morning 5-9,
// afternoon 14-16, evening 17-19, night 20-4).
int Encounters::find_for_time(int base, int hour) const {
  if (has_time_variants(base)) {
    int ret = -1;
    if (hour >= 5 && hour < 20) {
      int try_type = -1;
      if (hour < 10) try_type = base + 3;
      else if (hour >= 14 && hour < 17) try_type = base + 4;
      else if (hour >= 17) try_type = base + 5;
      if (try_type >= 0 && has_type(try_type)) ret = try_type;
      if (ret < 0 && has_type(base + 1)) ret = base + 1;
    } else if (has_type(base + 2)) {
      ret = base + 2;
    }
    if (ret >= 0) return ret;
  }
  return has_type(base) ? base : -1;
}

int Encounters::encounter_type(const EncounterContext& c) const {
  if (c.surfing) return find_for_time(kEncWater, c.hour);
  int ret = -1;
  if (has_land() && (c.terrain_flags & kLandWildEncounters)) {
    int base = kEncLand;
    if (c.terrain_tag == kTagGrassAlt1) base = kEncLand1;
    else if (c.terrain_tag == kTagGrassAlt2) base = kEncLand2;
    else if (c.terrain_tag == kTagGrassAlt3) base = kEncLand3;
    ret = find_for_time(base, c.hour);
  }
  if (ret < 0 && has_cave()) ret = find_for_time(kEncCave, c.hour);
  return ret;
}

// encounter_triggered?
bool Encounters::triggered(int type, const EncounterContext& c, bool by_step) {
  if (!has_type(type)) return false;
  if (c.shaking_grass) return true;
  const int step = tables_[type].step_chance;
  if (step == 0) return false;
  double chance = step;
  double min_steps = std::clamp(8 - chance / 10, 0.0, 8.0);
  if (by_step) {
    chance += chance_accumulator_ / 200;
    if (c.bicycle) chance *= 0.8;
  }
  if (c.black_flute) chance /= 2, min_steps *= 2;
  if (c.white_flute) chance *= 1.5, min_steps /= 2;
  if (c.has_lead && (c.lead_item == h("CLEANSETAG") || c.lead_item == h("PUREINCENSE"))) {
    chance *= 2.0 / 3;
    min_steps *= 4 / 3.0;
  } else if (c.has_lead) {
    switch (c.lead_ability) {
      case h("STENCH"): case h("WHITESMOKE"): case h("QUICKFEET"):
        chance /= 2;
        min_steps *= 2;
        break;
      case h("SNOWCLOAK"): case h("SANDVEIL"):
        if (c.lead_ability == h("SANDVEIL") ? c.weather == Weather::Sandstorm
                                            : c.weather == Weather::Snow || c.weather == Weather::Blizzard)
          chance /= 2, min_steps *= 2;
        break;
      case h("SWARM"):
        chance *= 1.5;
        min_steps /= 2;
        break;
      case h("ILLUMINATE"): case h("ARENATRAP"): case h("NOGUARD"):
        chance *= 2;
        min_steps /= 2;
        break;
      default: break;
    }
  }
  if (by_step && step_count_ < min_steps) {
    ++step_count_;
    if (rand(100) >= chance * 5 / (step + chance_accumulator_ / 200)) return false;
  }
  if (rand(100) < chance) return true;
  if (by_step) {
    chance_accumulator_ += step;
    if (c.repel) chance_accumulator_ = 0;
  }
  return false;
}

bool Encounters::choose(int type, const EncounterContext& c, WildEncounter* out, int rolls) {
  if (!has_type(type)) return false;
  const Table& t = tables_[type];
  // Static / Magnet Pull: half the time only species of that type, if any.
  // The list was sorted at export; filtering keeps that order.
  bool keep[256];
  for (int i = 0; i < t.count; ++i) keep[i] = true;
  uint32_t favored = 0;
  if (c.has_lead) {
    if (c.lead_ability == h("STATIC") && rand(100) < 50) favored = h("ELECTRIC");
    else if (c.lead_ability == h("MAGNETPULL") && rand(100) < 50) favored = h("STEEL");
  }
  if (favored && mons_) {
    int n = 0;
    for (int i = 0; i < t.count; ++i) {
      mon::Species s;
      keep[i] = mon::compose_id(*mons_, species_at(type, i), &s) &&
                (mons_->type_hash(s.type1) == favored || mons_->type_hash(s.type2) == favored);
      n += keep[i];
    }
    if (n == 0)
      for (int i = 0; i < t.count; ++i) keep[i] = true;
  }
  int total = 0;
  for (int i = 0; i < t.count; ++i)
    if (keep[i]) total += t.entries[6 * i + 2];
  if (total <= 0) return false;
  int rnd = 0;
  for (int i = 0; i < rolls; ++i) rnd = std::max(rnd, rand(total));
  int chosen = -1;
  for (int i = 0; i < t.count; ++i) {
    if (!keep[i]) continue;
    rnd -= t.entries[6 * i + 2];
    if (rnd >= 0) continue;
    chosen = i;
    break;
  }
  if (chosen < 0) return false;
  const uint8_t* pick = t.entries + 6 * chosen;
  const int lo = pick[3], hi = pick[4];
  int level = lo + rand(hi - lo + 1);
  if (c.has_lead && (c.lead_ability == h("HUSTLE") || c.lead_ability == h("PRESSURE") ||
                     c.lead_ability == h("VITALSPIRIT"))) {
    if (rand(100) < 50) level = hi;
  }
  out->species = species_at(type, chosen);
  out->level = level;
  return true;
}

bool Encounters::allow(const WildEncounter& e, const EncounterContext& c) {
  if (c.shaking_grass) return true;
  if (c.repel && c.has_lead && e.level < c.lead_level) {
    chance_accumulator_ = 0;
    return false;
  }
  if (c.has_lead && (c.lead_ability == h("INTIMIDATE") || c.lead_ability == h("KEENEYE"))) {
    if (e.level <= c.lead_level - 5 && rand(100) < 50) return false;
  }
  return true;
}

bool Encounters::on_step_taken(const EncounterContext& c, WildEncounter* out) {
  if (c.able_count == 0) return false;
  if (!possible_here(c)) return false;
  const int type = encounter_type(c);
  if (type < 0) return false;
  if (!triggered(type, c)) return false;
  WildEncounter e;
  if (!choose(type, c, &e)) return false;
  // isFusedEncounter: one in fusion_rate encounters fuses a second roll in
  // as the head (getFusionSpeciesSymbol(body, head)).
  const int rate = fusion_rate > 0 ? fusion_rate : 5;
  if (fuse && (force_fusion || rand(rate) == 0)) {
    WildEncounter head;
    if (choose(type, c, &head) && head.species != e.species && mons_)
      e.species = e.species * static_cast<uint32_t>(mons_->nb_pokemon()) + head.species;
  }
  if (modify) modify(modify_self, type, &e);
  if (!allow(e, c)) return false;
  *out = e;
  reset_step_count();  // pbBattleAnimation does this as the battle starts
  return true;
}

}  // namespace pif::world
