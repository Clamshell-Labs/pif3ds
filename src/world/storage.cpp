#include "world/storage.h"

#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace pif::world {

namespace {
bool able(const mon::Pokemon& p) { return p.able(); }  // pbAble?
}  // namespace

mon::Pokemon* PokemonStorage::slot(BoxLoc loc) {
  if (!gs_) return nullptr;
  if (loc.box < 0) return loc.slot >= 0 && loc.slot < mon::kPartySize ? &gs_->party.mons[loc.slot] : nullptr;
  if (loc.box >= GameState::kBoxes || loc.slot < 0 || loc.slot >= GameState::kBoxSize) return nullptr;
  return &gs_->pc[loc.box * GameState::kBoxSize + loc.slot];
}

const mon::Pokemon* PokemonStorage::at(BoxLoc loc) const {
  const mon::Pokemon* p = const_cast<PokemonStorage*>(this)->slot(loc);
  if (!p) return nullptr;
  if (loc.box < 0 && loc.slot >= gs_->party.count) return nullptr;
  return p->exists() ? p : nullptr;
}

int PokemonStorage::box_count(int box) const {
  int n = 0;
  for (int i = 0; i < GameState::kBoxSize; ++i) n += at(BoxLoc{box, i}) ? 1 : 0;
  return n;
}

PokemonStorage::Result PokemonStorage::hold(BoxLoc loc) {
  if (holding_) return Result::Nothing;
  const mon::Pokemon* p = at(loc);
  if (!p) return Result::Nothing;
  if (loc.box < 0 && able(*p) && gs_->party.able_count() <= 1) return Result::LastPokemon;
  held_ = *p;
  from_ = loc;
  holding_ = true;
  if (loc.box < 0) gs_->party.remove(loc.slot);
  else *slot(loc) = mon::Pokemon{};
  gs_->touch();
  return Result::Done;
}

PokemonStorage::Result PokemonStorage::put(BoxLoc loc) {
  if (!holding_) return Result::Nothing;
  mon::Pokemon* s = slot(loc);
  if (!s) return Result::CantPlace;
  const mon::Pokemon* target = at(loc);
  if (!target) {
    // pbPlace: the party has no gaps, so the Pokémon joins at the end.
    if (loc.box < 0) {
      if (!gs_->party.add(held_)) return Result::CantPlace;
    } else {
      *s = held_;
    }
    holding_ = false;
    gs_->touch();
    return Result::Done;
  }
  // pbSwap: taking the party's last able Pokémon needs an able one in return.
  if (loc.box < 0 && able(*target) && gs_->party.able_count() <= 1 && !able(held_)) return Result::LastPokemon;
  const mon::Pokemon tmp = *s;
  *s = held_;
  held_ = tmp;
  from_ = loc;
  gs_->touch();
  return Result::Done;
}

void PokemonStorage::cancel() {
  if (!holding_) return;
  if (!at(from_) && put(from_) == Result::Done) return;
  if (gs_->store_pokemon(held_) != -2) holding_ = false;  // its spot was taken: the first free one
  gs_->touch();
}

PokemonStorage::Result PokemonStorage::check_release(BoxLoc loc) const {
  const mon::Pokemon* p = holding_ ? &held_ : at(loc);
  if (!p) return Result::Nothing;
  if (p->egg()) return Result::Egg;
  if (!holding_ && loc.box < 0 && able(*p) && gs_->party.able_count() <= 1) return Result::LastPokemon;
  return Result::Done;
}

PokemonStorage::Result PokemonStorage::release(BoxLoc loc) {
  const Result r = check_release(loc);
  if (r != Result::Done) return r;
  if (holding_) holding_ = false;
  else if (loc.box < 0) gs_->party.remove(loc.slot);
  else *slot(loc) = mon::Pokemon{};
  gs_->touch();
  return r;
}

PokemonStorage::Result PokemonStorage::store(BoxLoc loc, int box) {
  if (box < 0 || box >= GameState::kBoxes) return Result::CantPlace;
  const int free = gs_->free_box_slot(box);
  if (free < 0) return Result::BoxFull;
  if (!holding_) {
    const Result r = hold(loc);
    if (r != Result::Done) return r;
  }
  return put(BoxLoc{box, free % GameState::kBoxSize});
}

PokemonStorage::Result PokemonStorage::withdraw(BoxLoc loc) {
  if (gs_->party.count >= mon::kPartySize) return Result::PartyFull;
  if (!holding_) {
    const Result r = hold(loc);
    if (r != Result::Done) return r;
  }
  return put(BoxLoc{-1, gs_->party.count});
}

uint32_t PokemonStorage::rectangle(int box, int from, int to) {
  const int cols = box < 0 ? 1 : kCols;
  const int x0 = std::min(from % cols, to % cols), x1 = std::max(from % cols, to % cols);
  const int y0 = std::min(from / cols, to / cols), y1 = std::max(from / cols, to / cols);
  uint32_t cells = 0;
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) cells |= 1u << (y * cols + x);
  return cells;
}

int PokemonStorage::count(int box, uint32_t cells) const {
  int n = 0;
  for (int i = 0; i < GameState::kBoxSize; ++i) n += (cells >> i & 1) && at(BoxLoc{box, i});
  return n;
}

bool PokemonStorage::leaves_none_able(int box, uint32_t cells) const {
  if (box >= 0) return false;
  for (int i = 0; i < gs_->party.count; ++i)
    if (!(cells >> i & 1) && able(gs_->party.mons[i])) return false;
  return true;
}

PokemonStorage::Result PokemonStorage::release_many(int box, uint32_t cells) {
  if (holding_ || group_n_ || !count(box, cells)) return Result::Nothing;
  for (int i = 0; i < GameState::kBoxSize; ++i)
    if (const mon::Pokemon* p = cells >> i & 1 ? at(BoxLoc{box, i}) : nullptr; p && p->egg()) return Result::Egg;
  if (leaves_none_able(box, cells)) return Result::LastPokemon;
  for (int i = GameState::kBoxSize - 1; i >= 0; --i)
    if (cells >> i & 1) release(BoxLoc{box, i});
  return Result::Done;
}

PokemonStorage::Result PokemonStorage::hold_many(int box, uint32_t cells) {
  if (holding_ || group_n_ || !count(box, cells)) return Result::Nothing;
  if (leaves_none_able(box, cells)) return Result::LastPokemon;
  const int cols = box < 0 ? 1 : kCols;
  int x0 = cols, y0 = GameState::kBoxSize;
  for (int i = 0; i < GameState::kBoxSize; ++i)
    if (cells >> i & 1) x0 = std::min(x0, i % cols), y0 = std::min(y0, i / cols);
  for (int i = 0; i < GameState::kBoxSize; ++i) {
    const mon::Pokemon* p = cells >> i & 1 ? at(BoxLoc{box, i}) : nullptr;
    if (!p) continue;
    Carried& c = group_[group_n_++];
    c.mon = *p;
    c.from = BoxLoc{box, i};
    c.dx = static_cast<int8_t>(i % cols - x0);
    c.dy = static_cast<int8_t>(i / cols - y0);
  }
  for (int i = GameState::kBoxSize - 1; i >= 0; --i) {
    if (!(cells >> i & 1) || !at(BoxLoc{box, i})) continue;
    if (box < 0) gs_->party.remove(i);
    else *slot(BoxLoc{box, i}) = mon::Pokemon{};
  }
  gs_->touch();
  return Result::Done;
}

PokemonStorage::Result PokemonStorage::put_many(BoxLoc loc) {
  if (!group_n_) return Result::Nothing;
  if (loc.box < 0) {
    if (gs_->party.count + group_n_ > mon::kPartySize) return Result::CantPlace;
    for (int i = 0; i < group_n_; ++i) gs_->party.add(group_[i].mon);
  } else {
    if (!slot(loc) || box_count(loc.box) + group_n_ > GameState::kBoxSize) return Result::CantPlace;
    const int x = loc.slot % kCols, y = loc.slot / kCols;
    bool fits = true;
    for (int i = 0; i < group_n_; ++i) {
      const int cx = x + group_[i].dx, cy = y + group_[i].dy;
      fits = fits && cx < kCols && cy < kRows && !at(BoxLoc{loc.box, cy * kCols + cx});
    }
    for (int i = 0; i < group_n_; ++i) {
      int to = (y + group_[i].dy) * kCols + x + group_[i].dx;
      if (!fits) {  // the free place nearest to the cursor
        int best = 1000;
        for (int s = 0; s < GameState::kBoxSize; ++s) {
          const int d = std::abs(s % kCols - x) + std::abs(s / kCols - y);
          if (!at(BoxLoc{loc.box, s}) && d < best) best = d, to = s;
        }
      }
      *slot(BoxLoc{loc.box, to}) = group_[i].mon;
    }
  }
  group_n_ = 0;
  gs_->touch();
  return Result::Done;
}

void PokemonStorage::cancel_many() {
  if (!group_n_) return;
  // Nothing else moves while a group is in hand, so its places are still free.
  for (int i = 0; i < group_n_; ++i) {
    const Carried& c = group_[i];
    if (c.from.box >= 0) *slot(c.from) = c.mon;
    else if (gs_->party.add(c.mon))
      for (int k = gs_->party.count - 1; k > c.from.slot; --k) std::swap(gs_->party.mons[k], gs_->party.mons[k - 1]);
  }
  group_n_ = 0;
  gs_->touch();
}

void PokemonStorage::sort(const mon::MonData& data, int box, uint32_t cells, SortBy by, bool descending) {
  struct Key {
    char text[mon::kNameBytes * 2 + 2] = {};
    uint32_t number = 0;
    uint8_t order = 0;
  };
  // Static: too big for the 3DS's stack. group_ is free while nothing is held.
  static Key keys[GameState::kBoxSize];
  if (holding_ || group_n_) return;
  int places[GameState::kBoxSize], n = 0, places_n = 0;
  for (int i = 0; i < GameState::kBoxSize; ++i) {
    if (!(cells >> i & 1)) continue;
    const mon::Pokemon* p = at(BoxLoc{box, i});
    if (box >= 0 || p) places[places_n++] = i;
    if (!p) continue;
    group_[n].mon = *p;
    Key k;
    k.order = static_cast<uint8_t>(n);
    mon::Species sp;
    mon::compose(data, p->body, p->head, &sp);
    switch (by) {
      case SortBy::Number: k.number = p->species_id(data.nb_pokemon()); break;
      case SortBy::Head: k.number = p->head ? p->head : p->body; break;
      case SortBy::Body: k.number = p->body; break;
      case SortBy::Species: std::snprintf(k.text, sizeof k.text, "%s", sp.name); break;
      case SortBy::Name: std::snprintf(k.text, sizeof k.text, "%s", mon::display_name(*p, sp)); break;
      case SortBy::BaseStats:
        for (uint8_t b : sp.base) k.number += b;
        break;
      case SortBy::Level: k.number = p->level; break;
      case SortBy::Date: k.number = p->memo.received; break;
      case SortBy::Type:
        std::snprintf(k.text, sizeof k.text, "%s %s", data.type_name(sp.type1), data.type_name(sp.type2));
        break;
      case SortBy::Shuffle: k.number = gs_->mon_rng.next(); break;
      default: k.number = static_cast<uint32_t>(GameState::kBoxSize - n); break;
    }
    keys[n++] = k;
  }
  std::sort(keys, keys + n, [&](const Key& a, const Key& b) {
    const int t = strcasecmp(a.text, b.text);
    const int c = t ? t : a.number < b.number ? -1 : a.number > b.number;
    return c ? (descending ? c > 0 : c < 0) : a.order < b.order;
  });
  for (int i = 0; i < places_n; ++i)
    *slot(BoxLoc{box, places[i]}) = i < n ? group_[keys[i].order].mon : mon::Pokemon{};
  gs_->touch();
}

}  // namespace pif::world
