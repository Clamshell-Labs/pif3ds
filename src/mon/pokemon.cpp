#include "mon/pokemon.h"

#include "mon/breeding.h"
#include "core/symbol.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace pif::mon {

int hidden_power_type(const MonData& d, const Pokemon& p) {
  if (p.hidden_power) return p.hidden_power - 1 < d.type_total() ? p.hidden_power - 1 : -1;
  // Of the real types but Normal, by number.
  static const int kIv[] = {kHp, kAtk, kDef, kSpeed, kSpAtk, kSpDef};
  int low = 0;
  for (int i = 0; i < kStatCount; ++i) low |= (p.iv[kIv[i]] & 1) << i;
  int types[64], n = 0;
  for (int t = 0; t < d.type_total() && n < 64; ++t) {
    const uint32_t h = d.type_hash(static_cast<uint8_t>(t));
    if (h && !(d.type_flags(static_cast<uint8_t>(t)) & 2) && h != symbol_hash("NORMAL") && h != symbol_hash("SHADOW")) types[n++] = t;
  }
  return n ? types[(n - 1) * low / 63] : -1;
}

int hidden_power_strength(const Pokemon& p) {
  static const int kIv[] = {kHp, kAtk, kDef, kSpeed, kSpAtk, kSpDef};
  int second = 0;
  for (int i = 0; i < kStatCount; ++i) second |= (p.iv[kIv[i]] >> 1 & 1) << i;
  return 30 + 40 * second / 63;
}

int calc_hp(int base, int level, int iv, int ev) {
  if (base == 1) return 1;  // Shedinja
  return ((base * 2 + iv + (ev / 4)) * level / 100) + level + 10;
}

int calc_stat(int base, int level, int iv, int ev, int nature_pct) {
  return ((((base * 2 + iv + (ev / 4)) * level / 100) + 5) * nature_pct / 100);
}

void calc_stats(const MonData& data, const Species& s, Pokemon* p) {
  uint8_t up = 0, down = 0;
  data.nature_stats(p->nature, &up, &down);
  int stats[kStatCount];
  for (int k = 0; k < kStatCount; ++k) {
    if (k == kHp) {
      stats[k] = calc_hp(s.base[k], p->level, p->iv[k], p->ev[k]);
    } else {
      const int pct = 100 + (up == k ? 10 : 0) - (down == k ? 10 : 0);
      stats[k] = calc_stat(s.base[k], p->level, p->iv[k], p->ev[k], pct);
    }
  }
  // adjustHPForWonderGuard: a fusion with Wonder Guard has 1 HP too.
  static const uint32_t wonder_guard = symbol_hash("WONDERGUARD");
  if (p->ability != kNone16 && data.ability_hash(p->ability) == wonder_guard) stats[kHp] = 1;
  const int lost = p->stats[kHp] - p->hp;
  for (int k = 0; k < kStatCount; ++k) p->stats[k] = static_cast<uint16_t>(stats[k]);
  const int hp = p->stats[kHp] - lost;
  p->hp = static_cast<uint16_t>(hp > 0 ? hp : 0);
}

// Pokemon#gender from the species' ratio and the personal id.
static uint8_t gender_for(const Species& s, uint32_t personal_id) {
  switch (s.gender_kind) {
    case GenderKind::AlwaysMale: return 0;
    case GenderKind::AlwaysFemale: return 1;
    case GenderKind::Genderless: return 2;
    default: return (personal_id & 0xFF) < s.female_chance ? 1 : 0;
  }
}

void reset_moves(const MonData& data, const Species& s, Pokemon* p) {
  // Moves known by this level, duplicates removed keeping the latest copy,
  // then the last four.
  constexpr int kMax = 128;
  uint16_t known[kMax];
  int n = 0;
  const int total = learnset_size(s);
  for (int i = 0; i < total && n < kMax; ++i) {
    const LevelMove m = learnset_move(s, i);
    if (m.level > p->level) continue;
    for (int j = 0; j < n; ++j) {
      if (known[j] == m.move) {
        std::memmove(known + j, known + j + 1, sizeof(uint16_t) * (n - j - 1));
        --n;
        break;
      }
    }
    known[n++] = m.move;
  }
  const int first = n > kMaxMoves ? n - kMaxMoves : 0;
  for (int i = 0; i < kMaxMoves; ++i) {
    const int src = first + i;
    p->moves[i] = src < n ? known[src] : kNone16;
    MoveInfo mi;
    p->pp[i] = (src < n && data.move(p->moves[i], &mi)) ? mi.pp : 0;
    p->pp_ups[i] = 0;
  }
}

uint16_t ability_for_index(const Species& s, int index, uint32_t personal_id) {
  uint16_t a = kNone16;
  if (index >= 2) {
    a = s.hidden[(index - 2) & 3];
    if (a == kNone16) index = static_cast<int>(personal_id & 1);
  }
  if (a == kNone16) {
    a = s.abilities[index & 1];
    if (a == kNone16) a = s.abilities[0];
  }
  return a;
}

void random_ability(const MonData& data, Pokemon* p, Rng& rng) {
  Species s;
  if (!compose(data, p->body, p->head, &s)) return;
  uint8_t slots[6];
  int n = 0;
  for (uint8_t i = 0; i < 2; ++i)
    if (s.abilities[i] != kNone16) slots[n++] = i;
  for (uint8_t i = 0; i < 4; ++i)
    if (s.hidden[i] != kNone16) slots[n++] = static_cast<uint8_t>(i + 2);
  if (!n) return;
  p->ability_index = slots[rng.below(n)];
  p->ability = ability_for_index(s, p->ability_index, p->personal_id);
}

void set_last_hidden_ability(const MonData& data, Pokemon* p) {
  Species s;
  if (!compose(data, p->body, p->head, &s)) return;
  int last = -1;
  for (int i = 0; i < 4; ++i)
    if (s.hidden[i] != kNone16) last = i;
  if (last < 0) return;
  p->ability = s.hidden[last];
  // getAbilityIndexFromID: the first slot that has it.
  p->ability_index = static_cast<uint8_t>(last + 2);
  for (int i = 0; i < 4 && i < last; ++i)
    if (s.hidden[i] == p->ability) {
      p->ability_index = static_cast<uint8_t>(i + 2);
      break;
    }
  for (int i = 1; i >= 0; --i)
    if (s.abilities[i] == p->ability) p->ability_index = static_cast<uint8_t>(i);
}

void set_nickname(Pokemon* p, const Species& s, const char* name) {
  if (!name || std::strcmp(name, s.name) == 0) name = "";
  std::snprintf(p->nickname, sizeof p->nickname, "%s", name);
}

void change_happiness(const MonData* data, Pokemon* p, Happy how, int map_id) {
  static const int8_t kGain[][3] = {{0, 0, 0}, {10, 5, 2}, {5, 3, 2}, {3, 2, 1},
                                    {-5, -5, -10}, {-10, -10, -15}, {-15, -15, -20}, {1, 1, 0}};
  int gain = kGain[static_cast<int>(how)][p->happiness / 100];
  if (gain > 0) {
    if (p->obtain_map == map_id) ++gain;
    if (data && data->item_hash(p->item) == symbol_hash("SOOTHEBELL")) gain = gain * 3 / 2;
  }
  const int h = p->happiness + gain;
  p->happiness = static_cast<uint8_t>(h < 0 ? 0 : h > 255 ? 255 : h);
}

int total_pp(const MonData& data, const Pokemon& p, int slot) {
  MoveInfo mi;
  if (slot < 0 || slot >= kMaxMoves || !data.move(p.moves[slot], &mi)) return 0;
  return mi.pp + mi.pp * p.pp_ups[slot] / 5;
}

const char* display_name(const Pokemon& p, const Species& s) { return p.nickname[0] ? p.nickname : s.name; }

bool create_pokemon(const MonData& data, uint32_t species_id, int level, uint32_t owner_id, Rng& rng,
                    Pokemon* out) {
  Species s;
  if (!compose_id(data, species_id, &s)) return false;
  if (level < 1) level = 1;
  if (level > data.max_level()) level = data.max_level();
  Pokemon p;
  p.body = s.body;
  p.head = s.head;
  p.level = static_cast<uint8_t>(level);
  p.exp = data.min_exp(s.growth, level);
  p.owner_id = owner_id;
  p.personal_id = (rng.next() & 0xFFFF) | ((rng.next() & 0xFFFF) << 16);
  for (int k = 0; k < kStatCount; ++k) p.iv[k] = static_cast<uint8_t>(rng.below(kIvMax + 1));
  p.nature = static_cast<uint8_t>(rng.below(data.nature_total() > 0 ? data.nature_total() : 1));
  p.happiness = s.happiness;
  p.gender = gender_for(s, p.personal_id);
  // Pokemon#shiny?: SHINY_POKEMON_CHANCE = 16 out of 65536.
  const uint32_t a = p.personal_id ^ owner_id;
  p.shiny = ((a & 0xFFFF) ^ (a >> 16)) < 16 ? 1 : 0;
  p.ability_index = static_cast<uint8_t>(p.personal_id & 1);
  p.ability = ability_for_index(s, p.ability_index, p.personal_id);
  p.obtain_level = p.level;
  reset_moves(data, s, &p);
  calc_stats(data, s, &p);
  p.hp = p.stats[kHp];
  if (s.fused()) {
    p.body_exp = p.exp;
    p.head_exp = p.exp;
  }
  *out = p;
  return true;
}

void give_wild_item(const MonData& data, bool compound_eyes, Rng& rng, Pokemon* p) {
  uint32_t items[3] = {};
  BaseSpecies body, head;
  const bool fused = p->fused();
  if (!data.species(p->body, &body) || (fused && !data.species(p->head, &head))) return;
  for (int k = 0; k < 3; ++k) items[k] = fused && rng.below(2) == 0 ? head.wild_items[k] : body.wild_items[k];
  const int common = compound_eyes ? 60 : 50, uncommon = compound_eyes ? 20 : 5, rare = compound_eyes ? 5 : 1;
  const int roll = rng.below(100);
  uint32_t item = 0;
  if ((items[0] == items[1] && items[1] == items[2]) || roll < common) item = items[0];
  else if (roll < common + uncommon) item = items[1];
  else if (roll < common + uncommon + rare) item = items[2];
  p->item = data.item_number(item);
}

void fusion_ability_choices(const Species& s, uint16_t out[2]) {
  out[0] = s.hidden[2];
  out[1] = s.hidden[3];
}

uint8_t fused_shiny(const Pokemon& body, const Pokemon& head) {
  return static_cast<uint8_t>((body.shiny || head.shiny ? kShiny : 0) | (body.shiny ? kShinyBody : 0) | (head.shiny ? kShinyHead : 0));
}

bool fuse(const MonData& data, const Pokemon& body, const Pokemon& head, bool super_splicers,
          const FuseChoices& c, Pokemon* out) {
  if (body.fused() || head.fused()) return false;
  Species s;
  if (!compose(data, body.body, head.body, &s)) return false;
  Pokemon p = body;
  p.head = head.body;
  p.sprite = 0;
  p.body_exp = body.exp;
  p.head_exp = head.exp;
  for (int k = 0; k < kStatCount; ++k) {
    p.iv[k] = super_splicers ? (body.iv[k] >= head.iv[k] ? body.iv[k] : head.iv[k])
                             : static_cast<uint8_t>((body.iv[k] + head.iv[k]) / 2);
  }
  p.shiny = fused_shiny(body, head);
  p.memo.method = Memo::Met;
  for (int i = 0; i < kMaxMoves; ++i) {
    p.moves[i] = c.moves[i];
    p.pp[i] = c.pp[i];
    p.pp_ups[i] = 0;
  }
  // Both halves' memories, and what the choice of moves left out.
  for (const Pokemon* half : {&body, &head}) {
    for (int i = 0; i < half->learned_n; ++i) add_learned_move(&p, half->learned[i]);
    for (uint16_t move : half->moves) add_learned_move(&p, move);
  }
  p.ability = c.ability;
  p.nature = c.nature;
  p.gender = 2;
  const int hi = body.level > head.level ? body.level : head.level;
  const int lo = body.level > head.level ? head.level : body.level;
  const int level = super_splicers ? hi : (2 * hi + lo) / 3;
  p.level = static_cast<uint8_t>(level < 1 ? 1 : level);
  p.exp = data.min_exp(s.growth, p.level);
  calc_stats(data, s, &p);
  *out = p;
  return true;
}

bool unfuse(const MonData& data, Pokemon* p, Pokemon* head_out, Rng& rng) {
  if (!p || !head_out || !p->fused()) return false;
  const uint16_t body = p->body, head = p->head;
  Species bs, hs;
  if (!compose(data, body, 0, &bs) || !compose(data, head, 0, &hs)) return false;
  const int fused_level = p->level;
  int body_level, head_level;
  uint32_t body_exp = 0, head_exp = 0;
  const bool old_method = p->body_exp == 0 && p->head_exp == 0;
  if (old_method) {  // calculateUnfuseLevelOldMethod
    body_level = head_level = fused_level > 1 ? fused_level * 3 / 4 : 1;
    if (body_level < 1) body_level = head_level = 1;
  } else {
    body_exp = p->body_exp;
    head_exp = p->head_exp;
    body_level = data.level_for_exp(bs.growth, body_exp);
    head_level = data.level_for_exp(hs.growth, head_exp);
  }
  // poke2 = Pokemon.new(headPoke, pokemon.level); poke2.exp = exp_head
  Pokemon h;
  if (!create_pokemon(data, head, fused_level, p->owner_id, rng, &h)) return false;
  h.level = static_cast<uint8_t>(head_level);
  h.exp = old_method ? data.min_exp(hs.growth, head_level) : head_exp;
  calc_stats(data, hs, &h);
  h.hp = h.stats[kHp];
  h.obtain_map = p->obtain_map;
  h.memo.received = p->memo.received;
  p->memo.method = Memo::Met;
  h.ball = p->ball;
  // Both halves remember everything the fusion knew.
  for (uint16_t move : p->moves) add_learned_move(p, move);
  for (int i = 0; i < p->learned_n; ++i) add_learned_move(&h, p->learned[i]);
  if (p->shiny) {
    // Each half gets its own back; one met already fused goes to either.
    const uint8_t halves = p->shiny & (kShinyBody | kShinyHead);
    const bool to_body = halves ? halves & kShinyBody : rng.below(2) == 0;
    const bool to_head = halves ? halves & kShinyHead : !to_body;
    p->shiny = to_body ? kShiny : 0;
    if (halves || to_head) h.shiny = to_head ? kShiny : 0;
  }
  // pokemon.species = poke1.species; .level = poke1.level (Pokemon#level=
  // sets the EXP to that level's minimum); .name; .moves = poke1.moves.
  p->head = 0;
  p->sprite = 0;
  p->level = static_cast<uint8_t>(body_level);
  p->exp = data.min_exp(bs.growth, body_level);
  p->level = static_cast<uint8_t>(fused_level);  // Pokemon.new(bodyPoke, pokemon.level)'s moves
  reset_moves(data, bs, p);
  p->level = static_cast<uint8_t>(body_level);
  p->ability = ability_for_index(bs, p->ability_index, p->personal_id);
  p->gender = gender_for(bs, p->personal_id);
  p->nickname[0] = 0;
  p->body_exp = p->head_exp = 0;
  calc_stats(data, bs, p);
  *head_out = h;
  return true;
}

void Party::remove(int i) {
  if (i < 0 || i >= count) return;
  for (int j = i; j + 1 < count; ++j) mons[j] = mons[j + 1];
  mons[--count] = Pokemon{};
}

int Party::able_count() const {
  int n = 0;
  for (int i = 0; i < count; ++i)
    if (mons[i].able()) ++n;
  return n;
}

int Party::count_hatched() const {
  int n = 0;
  for (int i = 0; i < count; ++i) n += !mons[i].egg();
  return n;
}

int Party::first() const {
  for (int i = 0; i < count; ++i)
    if (!mons[i].egg()) return i;
  return -1;
}

int move_count(const Pokemon& p) {
  int n = 0;
  while (n < kMaxMoves && p.moves[n] != kNone16) ++n;
  return n;
}

TeachCheck can_teach(const MonData& data, const Pokemon& p, uint16_t move) {
  if (p.egg()) return TeachCheck::Incompatible;
  for (int i = 0; i < move_count(p); ++i)
    if (p.moves[i] == move) return TeachCheck::Knows;
  const bool ok = data.can_be_taught(p.body, move) || (p.head && data.can_be_taught(p.head, move));
  return ok ? TeachCheck::Ok : TeachCheck::Incompatible;
}

bool teach_move(const MonData& data, Pokemon* p, uint16_t move, int slot) {
  MoveInfo mi;
  const int n = move_count(*p);
  if (slot < 0 || slot >= kMaxMoves || !data.move(move, &mi)) return false;
  if (slot > n) slot = n;
  add_learned_move(p, p->moves[slot]);
  p->moves[slot] = move;
  p->pp[slot] = mi.pp;
  p->pp_ups[slot] = 0;
  return true;
}

void add_learned_move(Pokemon* p, uint16_t move) {
  if (move == kNone16) return;
  for (int i = 0; i < p->learned_n; ++i)
    if (p->learned[i] == move) return;
  if (p->learned_n == kMaxLearned) {
    std::memmove(p->learned, p->learned + 1, sizeof(uint16_t) * (kMaxLearned - 1));
    --p->learned_n;
  }
  p->learned[p->learned_n++] = move;
}

int remembered_moves(const MonData& data, const Pokemon& p, uint16_t* out, int cap) {
  // LRNM only has the moves of tutors and machines, so the species' own moves
  // come from its learnset and egg moves.
  Species s;
  if (!p.learned_n || !compose(data, p.body, p.head, &s)) return 0;
  uint16_t eggs[64];
  const int n_eggs = egg_moves(data, p, eggs, 64);
  int n = 0;
  for (int i = 0; i < p.learned_n && n < cap; ++i) {
    const TeachCheck check = can_teach(data, p, p.learned[i]);
    bool ok = check == TeachCheck::Ok;
    for (int k = 0; !ok && k < learnset_size(s); ++k) ok = learnset_move(s, k).move == p.learned[i];
    for (int k = 0; !ok && k < n_eggs; ++k) ok = eggs[k] == p.learned[i];
    if (ok && check != TeachCheck::Knows) out[n++] = p.learned[i];
  }
  return n;
}

void seed_learned_moves(const MonData& data, Pokemon* p) {
  Species s;
  if (!p->exists() || p->egg() || !p->obtain_level || !compose(data, p->body, p->head, &s)) return;
  Pokemon young = *p;
  if (young.obtain_level < young.level) young.level = young.obtain_level;
  reset_moves(data, s, &young);
  for (uint16_t move : young.moves) {
    bool known = false;
    for (uint16_t m : p->moves) known |= m == move;
    if (!known) add_learned_move(p, move);
  }
}

}  // namespace pif::mon
