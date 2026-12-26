#include "mon/breeding.h"

#include <cstdio>
#include <utility>

#include "core/symbol.h"
#include "mon/balls.h"

namespace pif::mon {

namespace {
constexpr uint16_t kDittoGroup = 1u << 12, kUndiscovered = 1u << 14;  // EGGS group bits
constexpr int kMale = 0, kFemale = 1;

// A fusion is Undiscovered if either half is (FusedSpecies#calculate_egg_groups).
uint16_t egg_groups(const MonData& data, const Pokemon& p) {
  EggInfo b, h;
  if (!data.egg(p.body, &b) || (p.head && !data.egg(p.head, &h))) return kUndiscovered;
  if ((b.groups | h.groups) & kUndiscovered) return kUndiscovered;
  return b.groups | h.groups;
}
bool ditto(const MonData& data, const Pokemon& p) { return (egg_groups(data, p) & kDittoGroup) != 0; }

uint32_t held(const MonData& data, const Pokemon& p) { return p.item ? data.item_hash(p.item) : 0; }
bool holds(const MonData& data, const Pokemon& p, const char* item) { return p.item && held(data, p) == symbol_hash(item); }

bool knows(const Pokemon& p, uint16_t move) {
  for (uint16_t m : p.moves)
    if (m != kNone16 && m == move) return true;
  return false;
}

uint32_t species_of(const MonData& data, uint16_t body, uint16_t head) {
  Pokemon p;
  p.body = body;
  p.head = head;
  return p.species_id(data.nb_pokemon());
}

// determineDayCareEggSpecies: either half of either parent, and at times a
// fusion of one of each.
Pokemon egg_parentage(const MonData&, const Pokemon& father, const Pokemon& mother, const Pokemon& father_sp,
                      const Pokemon& mother_sp, Rng& rng) {
  const int chance = 30 + (father.fused() ? 20 : 0) + (mother.fused() ? 20 : 0);
  auto half = [&](const Pokemon& p) { return p.head && rng.below(2) ? p.head : p.body; };
  const uint16_t dad = half(father_sp), mum = half(mother_sp);
  Pokemon out;
  out.body = mum;
  if (dad != mum && rng.below(100) <= chance) {
    const bool swap = rng.below(2) != 0;
    out.body = swap ? dad : mum;  // fusionOf(head, body)
    out.head = swap ? mum : dad;
  }
  return out;
}

// The moves an egg could know, the last four of which it does.
struct MoveList {
  uint16_t moves[128];
  int n = 0;
  void push(uint16_t m) {  // a repeated move counts where it comes last
    int at = 0;
    for (int i = 0; i < n; ++i)
      if (moves[i] != m) moves[at++] = moves[i];
    n = at;
    if (n < 128) moves[n++] = m;
  }
};
}  // namespace

static void make_egg(const MonData& data, Pokemon* p) {
  EggInfo b, h;
  data.egg(p->body, &b);
  if (p->head) data.egg(p->head, &h);
  const int steps = p->head ? (b.hatch_steps + h.hatch_steps) / 2 : b.hatch_steps;
  p->egg_steps = static_cast<uint16_t>(steps > 0 ? steps : 1);
  std::snprintf(p->nickname, sizeof p->nickname, "Egg");
}

bool create_egg(const MonData& data, uint32_t species_id, uint32_t owner_id, Rng& rng, Pokemon* out) {
  if (!create_pokemon(data, species_id, kEggLevel, owner_id, rng, out)) return false;
  make_egg(data, out);
  return true;
}

int breeding_compat(const MonData& data, const Pokemon& a, const Pokemon& b) {
  const uint16_t ga = egg_groups(data, a), gb = egg_groups(data, b);
  if ((ga | gb) & kUndiscovered) return 0;
  const bool da = ga & kDittoGroup, db = gb & kDittoGroup;
  if (!da && !db && !(ga & gb)) return 0;
  const bool pair = (a.gender == kFemale && b.gender == kMale) || (a.gender == kMale && b.gender == kFemale);
  if (!pair && da == db) return 0;
  return 1 + (a.body == b.body && a.head == b.head) + (a.owner_id != b.owner_id);
}

int egg_chance(int compat, bool oval_charm) {
  static constexpr int kPlain[] = {0, 20, 50, 70}, kCharm[] = {0, 40, 80, 88};
  return compat < 0 || compat > 3 ? 0 : (oval_charm ? kCharm : kPlain)[compat];
}

uint32_t baby_species(const MonData& data, const Pokemon& p, uint32_t item1, uint32_t item2, bool check_items) {
  auto baby = [&](uint16_t id) {
    EggInfo e;
    if (!data.egg(id, &e)) return id;
    // A fusion has no incense of its own, so it goes back all the way.
    const bool all = !check_items || p.head || !e.incense || e.incense == item1 || e.incense == item2;
    return all ? e.baby : e.plain_baby;
  };
  return species_of(data, baby(p.body), p.head ? baby(p.head) : 0);
}

bool breed(const MonData& data, const Pokemon& a, const Pokemon& b, uint32_t owner_id, bool shiny_charm, Rng& rng,
           Pokemon* out) {
  const bool ditto_a = ditto(data, a), ditto_b = ditto(data, b);
  const bool a_first = a.gender == kFemale || ditto_a;
  const Pokemon& mother = a_first ? a : b;
  const Pokemon& father = a_first ? b : a;
  // Next to a Ditto both parents count as the other one.
  const uint16_t kDitto = data.species_by_hash(symbol_hash("DITTO"));
  auto plain_ditto = [&](const Pokemon& p) { return p.body == kDitto && !p.head; };
  const Pokemon& father_sp = plain_ditto(father) && !plain_ditto(mother) ? mother : father;
  const Pokemon& mother_sp = plain_ditto(mother) && !plain_ditto(father) ? father : mother;
  const uint32_t item_m = held(data, mother), item_f = held(data, father);
  uint32_t species = baby_species(data, egg_parentage(data, father, mother, father_sp, mother_sp, rng), item_m, item_f, true);
  auto either = [&](const char* x, const char* y) {
    const uint16_t ix = data.species_by_hash(symbol_hash(x)), iy = data.species_by_hash(symbol_hash(y));
    if (ix && iy && (species == ix || species == iy)) species = rng.below(2) ? iy : ix;
  };
  either("NIDORANfE", "NIDORANmA");
  either("VOLBEAT", "ILLUMISE");

  Pokemon egg;
  if (!create_pokemon(data, species, kEggLevel, owner_id, rng, &egg)) return false;
  Species s;
  compose(data, egg.body, egg.head, &s);

  // Moves: its own, those both parents know by nature, the father's machines
  // and egg moves; the last four stay.
  const bool swapped = ditto(data, father) && mother.gender != kFemale;
  const Pokemon& move_father = swapped ? mother : father;
  MoveList list;
  for (int i = 0; i < learnset_size(s); ++i)
    if (const LevelMove m = learnset_move(s, i); m.level <= kEggLevel) list.push(m.move);
  for (int i = 0; i < learnset_size(s); ++i)
    if (const LevelMove m = learnset_move(s, i); m.level > kEggLevel && knows(mother, m.move) && knows(father, m.move))
      list.push(m.move);
  for (int i = 0; i < data.machine_count(); ++i) {
    const uint16_t m = data.machine_at(i);
    if (knows(move_father, m) && can_teach(data, egg, m) != TeachCheck::Incompatible) list.push(m);
  }
  if (move_father.gender == kMale)
    for (uint16_t id : {egg.body, egg.head}) {
      EggInfo e;
      if (!id || !data.egg(id, &e)) continue;
      for (int i = 0; i < e.move_count; ++i)
        if (knows(move_father, e.move(i))) list.push(e.move(i));
    }
  const uint16_t pichu = data.species_by_hash(symbol_hash("PICHU"));
  auto light_ball = [&](const Pokemon& p) {
    return !p.head && holds(data, p, "LIGHTBALL") &&
           (p.body == data.species_by_hash(symbol_hash("PIKACHU")) || p.body == data.species_by_hash(symbol_hash("RAICHU")));
  };
  if (pichu && species == pichu && (light_ball(father) || light_ball(mother)))
    if (const uint16_t m = data.move_by_hash(symbol_hash("VOLTTACKLE")); m != kNone16) list.push(m);
  const int first = list.n > kMaxMoves ? list.n - kMaxMoves : 0;
  for (int i = 0; i < kMaxMoves; ++i) {
    MoveInfo mi;
    egg.moves[i] = first + i < list.n ? list.moves[first + i] : kNone16;
    egg.pp[i] = data.move(egg.moves[i], &mi) ? mi.pp : 0;
    egg.pp_ups[i] = 0;
  }

  // IVs: one through a Power item, then up to three (five with a Destiny Knot).
  static constexpr std::pair<const char*, int> kPower[] = {{"POWERWEIGHT", kHp},   {"POWERBRACER", kAtk},
                                                           {"POWERBELT", kDef},    {"POWERLENS", kSpAtk},
                                                           {"POWERBAND", kSpDef},  {"POWERANKLET", kSpeed}};
  const Pokemon* parents[2] = {&mother, &father};
  bool taken[kStatCount] = {};
  int power[2] = {-1, -1}, count = 0;
  for (int i = 0; i < 2; ++i)
    for (const auto& pw : kPower)
      if (holds(data, *parents[i], pw.first)) power[i] = pw.second, taken[pw.second] = true;
  for (int i = 0, r = rng.below(2); i < 2 && !count; ++i, r ^= 1)
    if (power[r] >= 0) {
      egg.iv[power[r]] = parents[r]->iv[power[r]];
      ++count;
    }
  const int limit = holds(data, mother, "DESTINYKNOT") || holds(data, father, "DESTINYKNOT") ? 5 : 3;
  for (;;) {
    int free[kStatCount], n = 0;
    for (int k = 0; k < kStatCount; ++k)
      if (!taken[k]) free[n++] = k;
    if (!n) break;
    const int k = free[rng.below(n)];
    egg.iv[k] = parents[rng.below(2)]->iv[k];
    taken[k] = true;
    if (++count >= limit) break;
  }

  const bool stone_m = holds(data, mother, "EVERSTONE"), stone_f = holds(data, father, "EVERSTONE");
  if (stone_m || stone_f) egg.nature = stone_m && (!stone_f || !rng.below(2)) ? mother.nature : father.nature;

  for (int i = 0; i < (shiny_charm ? 2 : 0) && !egg.shiny; ++i) {
    egg.personal_id = (rng.next() & 0xFFFF) | ((rng.next() & 0xFFFF) << 16);
    const uint32_t x = egg.personal_id ^ owner_id;
    egg.shiny = ((x & 0xFFFF) ^ (x >> 16)) < 16;
  }

  if (!ditto_a || !ditto_b) {
    const Pokemon& parent = ditto_a ? father : mother;
    if (parent.ability_index >= 2) {
      if (rng.below(100) < 60) egg.ability_index = parent.ability_index;
    } else if (!ditto_a && !ditto_b) {
      egg.ability_index = static_cast<uint8_t>(rng.below(100) < 80 ? mother.ability_index : (mother.ability_index + 1) % 2);
    }
    egg.ability = ability_for_index(s, egg.ability_index, egg.personal_id);

    uint8_t balls[2];
    int n = 0;
    auto ball = [&](const Pokemon& p) {
      const uint32_t item = ball_at(p.ball);
      if (item != symbol_hash("MASTERBALL") && item != symbol_hash("CHERISHBALL")) balls[n++] = p.ball;
    };
    if (mother.body == father.body && mother.head == father.head) {
      ball(mother);
      ball(father);
    } else {
      if (a.gender == kFemale || ditto_b) ball(a);
      if (b.gender == kFemale || ditto_a) ball(b);
    }
    if (n) egg.ball = balls[rng.below(n)];
  }

  egg.happiness = 120;
  calc_stats(data, s, &egg);
  egg.hp = egg.stats[kHp];
  make_egg(data, &egg);
  *out = egg;
  return true;
}

void hatch(const MonData& data, Pokemon* p, uint32_t owner_id, int map_id, bool hidden_map, Rng& rng) {
  p->egg_steps = 0;
  p->nickname[0] = 0;
  p->owner_id = owner_id;
  p->happiness = 120;
  p->memo.method = Memo::Egg;
  p->memo.hatched_map = static_cast<uint16_t>(map_id > 0 ? map_id : 0);
  if (hidden_map) random_ability(data, p, rng);
}

int egg_moves(const MonData& data, const Pokemon& p, uint16_t* out, int max) {
  int n = 0;
  if (p.egg()) return 0;
  for (uint16_t id : {p.body, p.head}) {
    EggInfo e, baby;
    if (!id || !data.egg(id, &e) || !data.egg(e.baby, &baby)) continue;
    for (int i = 0; i < baby.move_count; ++i) {
      const uint16_t m = baby.move(i);
      bool have = knows(p, m);
      for (int k = 0; k < n; ++k) have |= out[k] == m;
      if (!have && n < max) out[n++] = m;
    }
  }
  return n;
}

}  // namespace pif::mon
