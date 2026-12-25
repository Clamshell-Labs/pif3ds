#include "mon/evolution.h"

#include "core/symbol.h"
#include "mon/fusion.h"

namespace pif::mon {

namespace {
bool level_up_passes(const MonData& data, const Pokemon& p, uint32_t method, int32_t param, bool day) {
  switch (method) {
    case symbol_hash("Level"): case symbol_hash("Ninjask"): return p.level >= param;
    case symbol_hash("LevelMale"): return p.level >= param && p.gender == 0;
    case symbol_hash("LevelFemale"): return p.level >= param && p.gender == 1;
    case symbol_hash("LevelDay"): return p.level >= param && day;
    case symbol_hash("LevelNight"): return p.level >= param && !day;
    case symbol_hash("DayHoldItem"): return data.item_hash(p.item) == static_cast<uint32_t>(param) && day;
    case symbol_hash("AttackGreater"): return p.level >= param && p.stats[kAtk] > p.stats[kDef];
    case symbol_hash("AtkDefEqual"): return p.level >= param && p.stats[kAtk] == p.stats[kDef];
    case symbol_hash("DefenseGreater"): return p.level >= param && p.stats[kAtk] < p.stats[kDef];
    case symbol_hash("HasMove"):
      for (uint16_t m : p.moves) {
        MoveInfo mi;
        if (m != kNone16 && data.move(m, &mi) && mi.hash == static_cast<uint32_t>(param)) return true;
      }
      return false;
    default: return false;
  }
}

// check_evolution_internal over one half's own (base) evolutions.
uint32_t half_evolution(const MonData& data, const Pokemon& p, uint16_t species, bool day) {
  BaseSpecies s;
  if (!data.species(species, &s)) return 0;
  for (int i = 0; i < MonData::evolution_count(s); ++i) {
    const Evolution e = MonData::evolution(s, i);
    if (level_up_passes(data, p, e.method, e.param, day)) return e.target;
  }
  return 0;
}
}  // namespace

EvolutionCheck check_evolution_on_level_up(const MonData& data, const Pokemon& p, bool day) {
  EvolutionCheck out;
  Species s;
  if (p.egg() || data.item_hash(p.item) == symbol_hash("EVERSTONE")) return out;
  if (!compose(data, p.body, p.head, &s)) return out;
  const uint32_t nb = static_cast<uint32_t>(data.nb_pokemon());
  if (s.fused()) {
    const uint32_t body_evo = half_evolution(data, p, p.body, day);
    const uint32_t head_evo = half_evolution(data, p, p.head, day);
    if (body_evo && head_evo) {
      out.both_halves = true;
      out.evolve_head = p.body * nb + head_evo;
      out.evolve_body = body_evo * nb + p.head;
      return out;
    }
  }
  for (int i = 0; i < evolution_total(s); ++i) {
    const SpeciesEvolution e = evolution_at(data, s, i);
    if (level_up_passes(data, p, e.method, e.param, day)) {
      out.target = e.target;
      return out;
    }
  }
  return out;
}

EvolutionCheck check_evolution_on_item(const MonData& data, const Pokemon& p, uint32_t item, bool day) {
  EvolutionCheck out;
  Species s;
  if (!item || p.egg() || data.item_hash(p.item) == symbol_hash("EVERSTONE") || !compose(data, p.body, p.head, &s)) return out;
  for (int i = 0; i < evolution_total(s); ++i) {
    const SpeciesEvolution e = evolution_at(data, s, i);
    if (static_cast<uint32_t>(e.param) != item) continue;
    bool ok = false;
    switch (e.method) {
      case symbol_hash("Item"): ok = true; break;
      case symbol_hash("ItemMale"): ok = p.gender == 0; break;
      case symbol_hash("ItemFemale"): ok = p.gender == 1; break;
      case symbol_hash("ItemDay"): ok = day; break;
      case symbol_hash("ItemNight"): ok = !day; break;
      case symbol_hash("ItemHappiness"): ok = p.happiness >= 220; break;
      default: break;
    }
    if (!ok) continue;
    out.target = e.target;
    break;
  }
  return out;
}

bool evolve(const MonData& data, Pokemon* p, uint32_t new_species) {
  uint16_t body = 0, head = 0;
  if (!split_fusion_id(new_species, data.nb_pokemon(), &body, &head)) {
    body = base_number(new_species);
    head = 0;
  }
  Species s;
  if (compose(data, p->body, p->head, &s))  // action_after_evolution
    for (int i = 0; i < evolution_total(s); ++i) {
      const SpeciesEvolution e = evolution_at(data, s, i);
      if (e.target == new_species && e.method == symbol_hash("DayHoldItem") && p->item &&
          data.item_hash(p->item) == static_cast<uint32_t>(e.param))
        p->item = 0;
    }
  if (!compose(data, body, head, &s)) return false;
  // Pokemon#species= clears @ability, so the ability is the new species'
  // ability at the same index, even one chosen when fusing.
  p->body = body;
  p->head = head;
  p->sprite = 0;
  p->ability = ability_for_index(s, p->ability_index, p->personal_id);
  calc_stats(data, s, p);
  return true;
}

int evolution_moves(const MonData& data, const Pokemon& p, uint16_t* out, int max) {
  Species s;
  if (!compose(data, p.body, p.head, &s)) return 0;
  int n = 0;
  for (int i = 0; i < learnset_size(s) && n < max; ++i) {
    const LevelMove lm = learnset_move(s, i);
    if (lm.level == 0 || lm.level == p.level) out[n++] = lm.move;
  }
  return n;
}

}  // namespace pif::mon
