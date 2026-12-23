#include "mon/fusion.h"

#include <cstring>

#include "core/symbol.h"

namespace pif::mon {

namespace {
// calculate_fused_stats: each term is divided separately.
int fused_stat(int dominant, int other) { return (2 * dominant) / 3 + other / 3; }

// Start of the last UTF-8 character of s (len > 0).
size_t last_char(const char* s, size_t len) {
  size_t i = len - 1;
  while (i > 0 && (static_cast<uint8_t>(s[i]) & 0xC0) == 0x80) --i;
  return i;
}
size_t first_char_len(const char* s) {
  size_t n = 1;
  while (s[n] && (static_cast<uint8_t>(s[n]) & 0xC0) == 0x80) ++n;
  return n;
}

void copy(char* dst, const char* src, size_t n) {
  if (n >= static_cast<size_t>(kNameBytes)) n = kNameBytes - 1;
  std::memcpy(dst, src, n);
  dst[n] = 0;
}

// calculate_name: head's prefix + body's suffix; a letter repeated across
// the join is written once.
void fusion_name(const BaseSpecies& head, const BaseSpecies& body, char* out) {
  const char* p = head.prefix;
  const char* s = body.suffix;
  size_t pl = std::strlen(p);
  if (pl > 0 && *s) {
    const size_t lc = last_char(p, pl);
    const size_t fl = first_char_len(s);
    if (pl - lc == fl && std::memcmp(p + lc, s, fl) == 0) pl = lc;
  }
  copy(out, p, pl);
  const size_t used = std::strlen(out);
  copy(out + used, s, std::strlen(s) < kNameBytes - 1 - used ? std::strlen(s) : kNameBytes - 1 - used);
  // IF 6.9: a prefix ending in a space ("Mr. ") capitalizes the suffix (Ruby
  // String#capitalize: first letter up, the rest down; ASCII is all the tables use).
  if (used > 0 && out[used - 1] == ' ') {
    for (char* c = out + used; *c; ++c) {
      if (c == out + used) {
        if (*c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
      } else if (*c >= 'A' && *c <= 'Z') {
        *c = static_cast<char>(*c - 'A' + 'a');
      }
    }
  }
}

uint16_t or_first(uint16_t a, uint16_t fallback) { return a != kNone16 ? a : fallback; }
}  // namespace

bool split_fusion_id(uint32_t id, int nb, uint16_t* body, uint16_t* head) {
  if (nb <= 0 || id <= static_cast<uint32_t>(nb) || id >= kTripleId) return false;
  const uint32_t b = (id % nb == 0) ? id / nb - 1 : id / nb;
  *body = static_cast<uint16_t>(b);
  *head = static_cast<uint16_t>(id - b * nb);
  return true;
}

bool compose_id(const MonData& data, uint32_t id, Species* out) {
  uint16_t b = 0, h = 0;
  if (split_fusion_id(id, data.nb_pokemon(), &b, &h)) return compose(data, b, h, out);
  return compose(data, base_number(id), 0, out);
}

bool compose(const MonData& data, uint16_t body, uint16_t head, Species* out) {
  Species s;
  if (!data.species(body, &s.body_data)) return false;
  const BaseSpecies& b = s.body_data;
  s.body = body;
  s.head = head;
  if (head == 0) {
    s.head_data = b;
    s.id = base_id(body);
    copy(s.name, b.name, std::strlen(b.name));
    s.type1 = b.type1;
    s.type2 = b.type2;
    for (int k = 0; k < kStatCount; ++k) {
      s.base[k] = b.base[k];
      s.evs[k] = b.evs[k];
    }
    s.base_exp = b.base_exp;
    s.growth = b.growth;
    s.gender_kind = b.gender_kind;
    s.female_chance = b.female_chance;
    s.catch_rate = b.catch_rate;
    s.happiness = b.happiness;
    s.abilities[0] = b.abilities[0];
    s.abilities[1] = b.abilities[1];
    s.hidden[0] = b.hidden[0];
    s.hidden[1] = b.hidden[1];
    *out = s;
    return true;
  }
  if (!data.species(head, &s.head_data)) return false;
  const BaseSpecies& h = s.head_data;
  s.id = static_cast<uint32_t>(body) * data.nb_pokemon() + head;
  fusion_name(h, b, s.name);

  // calculate_type1 / calculate_type2 (compared by type symbol).
  const uint32_t normal = symbol_hash("NORMAL"), flying = symbol_hash("FLYING");
  s.type1 = (data.type_hash(h.type1) == normal && data.type_hash(h.type2) == flying) ? h.type2 : h.type1;
  s.type2 = (b.type2 == s.type1) ? b.type1 : b.type2;

  // Head-dominant HP, Sp.Atk, Sp.Def; body-dominant Atk, Def, Speed.
  const bool head_dominant[kStatCount] = {true, false, false, true, true, false};
  for (int k = 0; k < kStatCount; ++k) {
    int v = head_dominant[k] ? fused_stat(h.base[k], b.base[k]) : fused_stat(b.base[k], h.base[k]);
    if (v <= 0) v = 1;  // adjust_stats_with_evs
    if (v > 255) v = 255;
    s.base[k] = static_cast<uint8_t>(v);
    s.evs[k] = static_cast<uint8_t>((b.evs[k] + h.evs[k]) / 2);
  }
  s.base_exp = static_cast<uint16_t>((h.base_exp + b.base_exp) / 2);
  s.catch_rate = b.catch_rate < h.catch_rate ? b.catch_rate : h.catch_rate;
  s.happiness = h.happiness;
  // calculate_gender, IF 6.9: genderless if either part is, else the body's ratio
  // (6.4 made every fusion genderless).
  if (h.gender_kind == GenderKind::Genderless || b.gender_kind == GenderKind::Genderless) {
    s.gender_kind = GenderKind::Genderless;
    s.female_chance = 0;
  } else {
    s.gender_kind = b.gender_kind;
    s.female_chance = b.female_chance;
  }

  // calculate_growth_rate: first of this priority list either part has.
  static const char* const kGrowthOrder[] = {"Fast", "Medium", "Parabolic", "Fluctuating", "Erratic", "Slow"};
  const uint32_t bg = data.growth_hash(b.growth), hg = data.growth_hash(h.growth);
  s.growth = 0xFF;
  for (const char* name : kGrowthOrder) {
    const uint32_t want = symbol_hash(name);
    if (bg == want) { s.growth = b.growth; break; }
    if (hg == want) { s.growth = h.growth; break; }
  }
  if (s.growth == 0xFF) {  // :Medium
    s.growth = 0;
    for (int g = 0; g < data.growth_total(); ++g)
      if (data.growth_hash(static_cast<uint8_t>(g)) == symbol_hash("Medium")) s.growth = static_cast<uint8_t>(g);
  }

  // calculate_abilities / calculate_hidden_abilities.
  s.abilities[0] = b.abilities[0];
  s.abilities[1] = h.abilities[0];
  const uint16_t a1 = or_first(b.abilities[1], b.abilities[0]);
  const uint16_t a2 = or_first(h.abilities[1], h.abilities[0]);
  s.hidden[0] = a1;
  s.hidden[1] = a2;
  s.hidden[2] = or_first(b.hidden[0], a1);
  s.hidden[3] = or_first(h.hidden[0], a2);
  *out = s;
  return true;
}

int learnset_size(const Species& s) {
  return MonData::move_count(s.body_data) + (s.fused() ? MonData::move_count(s.head_data) : 0);
}

LevelMove learnset_move(const Species& s, int i) {
  const int nb = MonData::move_count(s.body_data);
  return i < nb ? MonData::level_move(s.body_data, i) : MonData::level_move(s.head_data, i - nb);
}

int evolution_total(const Species& s) {
  return MonData::evolution_count(s.body_data) + (s.fused() ? MonData::evolution_count(s.head_data) : 0);
}

SpeciesEvolution evolution_at(const MonData& data, const Species& s, int i) {
  const int nb_body = MonData::evolution_count(s.body_data);
  const uint32_t nb = static_cast<uint32_t>(data.nb_pokemon());
  if (i < nb_body) {
    const Evolution e = MonData::evolution(s.body_data, i);
    const uint32_t t = s.fused() ? e.target * nb + s.head : e.target;
    return SpeciesEvolution{t, e.method, e.param};
  }
  const Evolution e = MonData::evolution(s.head_data, i - nb_body);
  return SpeciesEvolution{static_cast<uint32_t>(s.body) * nb + e.target, e.method, e.param};
}

}  // namespace pif::mon
