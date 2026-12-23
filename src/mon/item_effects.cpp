#include "mon/item_effects.h"

#include <cstdio>

#include "core/symbol.h"
#include "mon/fusion.h"

namespace pif::mon {

namespace {
constexpr uint32_t kIncubator = symbol_hash("INCUBATOR"), kIncubatorNormal = symbol_hash("INCUBATOR_NORMAL");
constexpr uint32_t kAbilityCapsule = symbol_hash("ABILITYCAPSULE"), kSecretCapsule = symbol_hash("SECRETCAPSULE");
constexpr uint32_t kMistStone = symbol_hash("MISTSTONE"), kSlowpokeTail = symbol_hash("SLOWPOKETAIL");
}  // namespace

bool is_incubator(uint32_t item) { return item == kIncubator || item == kIncubatorNormal; }
bool is_capsule(uint32_t item) { return item == kAbilityCapsule || item == kSecretCapsule; }
bool forces_evolution(uint32_t item) { return item == kMistStone || item == kSlowpokeTail; }

bool is_special_item(uint32_t item) {
  return is_incubator(item) || item == symbol_hash("TRANSGENDERSTONE") || item == symbol_hash("RAGECANDYBAR") ||
         item == symbol_hash("GRACIDEA");
}

UseResult use_special_item(uint32_t item, const MonData& data, Pokemon* p, const char* name, char* msg, size_t cap) {
  std::snprintf(msg, cap, "It won't have any effect.");
  if (!is_special_item(item)) return UseResult::NotHandled;
  if (is_incubator(item)) {
    if (!p->egg()) return UseResult::NoEffect;
    if (item == kIncubatorNormal) {  // stays in the Bag
      const int steps = (p->egg_steps * 2 + 2) / 3;  // (steps / 1.5).ceil
      p->egg_steps = static_cast<uint16_t>(steps < 1 ? 1 : steps);
      std::snprintf(msg, cap, "Incubating... The egg is closer to hatching!");
      return UseResult::NoEffect;
    }
    if (p->egg_steps <= 1) {
      std::snprintf(msg, cap, "The egg is already ready to hatch!");
      return UseResult::NoEffect;
    }
    p->egg_steps = 1;
    std::snprintf(msg, cap, "Incubating... Your egg is ready to hatch!");
    return UseResult::Used;
  }
  if (p->egg()) return UseResult::NoEffect;
  if (item == symbol_hash("TRANSGENDERSTONE") && p->gender < 2) {
    p->gender ^= 1;
    std::snprintf(msg, cap, "The Pok\xC3\xA9mon became %s!", p->gender ? "female" : "male");
    return UseResult::Used;
  }
  if (item == symbol_hash("RAGECANDYBAR") && p->level > 1) {  // pbChangeLevel, one down
    Species s;
    if (!compose(data, p->body, p->head, &s)) return UseResult::NoEffect;
    --p->level;
    p->exp = data.min_exp(s.growth, p->level);
    calc_stats(data, s, p);
    std::snprintf(msg, cap, "%s dropped to Lv. %u!", name, p->level);
    return UseResult::Used;
  }
  return UseResult::NoEffect;  // the Gracidea has nothing to change here
}

uint16_t ability_at(const MonData& data, const Pokemon& p, int index) {
  Species s;
  if (index < 0 || index > 5 || !compose(data, p.body, p.head, &s)) return kNone16;
  return index < 2 ? s.abilities[index] : s.hidden[index - 2];
}

int capsule_abilities(uint32_t item, const MonData& data, const Pokemon& p, uint8_t out[kMaxAbilityChoices]) {
  if (item == kAbilityCapsule) {
    if (p.ability_index > 1 || ability_at(data, p, 0) == kNone16 || ability_at(data, p, 1) == kNone16) return 0;
    out[0] = p.ability_index ^ 1;
    return 1;
  }
  int n = 0;
  for (uint8_t i = 2; item == kSecretCapsule && i < 6; ++i) {
    const uint16_t a = ability_at(data, p, i);
    bool again = a == kNone16 || a == p.ability;
    for (int k = 0; k < n; ++k) again |= ability_at(data, p, out[k]) == a;
    if (!again) out[n++] = i;
  }
  return n;
}

void set_ability(const MonData& data, Pokemon* p, int index) {
  const uint16_t a = ability_at(data, *p, index);
  if (a == kNone16) return;
  p->ability_index = static_cast<uint8_t>(index);
  p->ability = a;
}

uint32_t forced_evolution(uint32_t item, const MonData& data, const Pokemon& p, Rng& rng) {
  Species s;
  if (p.egg() || !compose(data, p.body, p.head, &s)) return 0;
  if (item == kSlowpokeTail) {
    const uint32_t shellder = data.species_by_hash(symbol_hash("SHELLDER"));
    const uint32_t slowbro = data.species_by_hash(symbol_hash("SLOWBRO"));
    if (p.fused() || !shellder || !slowbro || p.body != shellder) return 0;
    return shellder * static_cast<uint32_t>(data.nb_pokemon()) + slowbro;
  }
  if (item != kMistStone) return 0;
  const int n = evolution_total(s);
  return n ? evolution_at(data, s, rng.below(n)).target : 0;
}

}  // namespace pif::mon
