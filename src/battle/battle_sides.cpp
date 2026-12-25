// Who stands where and who owns whom: the sides, trainers and places of
// 002_PokeBattle_Battle, pbEnsureParticipants, and moving battlers around
// (009_Battle_Action_Other, pbEORShiftDistantBattlers).
//
//   1v1      2v2        3v3
//    1      3   1     5  3  1
//    0      0   2     0  2  4
#include <algorithm>

#include "battle/battle.h"

namespace pif::battle {

// --- setting up ----------------------------------------------------------------

void Battle::add_team(int side, Pokemon* mons, int n) {
  int& count = party_count[side];
  for (int i = 0; i < n && count < kMaxSideParty; ++i, ++count) {
    party[side].mon[count] = &mons[i];
    initial_items[side][count] = data->item_hash(mons[i].item);
  }
  team_start[side][++team_count[side]] = count;
}

void Battle::add_opponent(const Trainer& foe, Pokemon* mons, int n) {
  const int team = team_count[1];
  if (team >= kMaxTeams) return;
  opponents[team] = foe;
  foe_item_count[team] = foe.item_count;
  for (int i = 0; i < foe.item_count; ++i) foe_items[team][i] = foe.items[i];
  add_team(1, mons, n);
}

void Battle::set_partner(const Trainer& ally, Pokemon* mons, int n) {
  if (team_count[0] != 1) return;
  partner = ally;
  add_team(0, mons, n);
}

void Battle::set_sides(int mine, int foes) {
  side_size[0] = std::clamp(mine, 1, 3);
  side_size[1] = std::clamp(foes, 1, 3);
}

// pbEnsureParticipants: a side shrinks until each of its trainers has a
// Pokémon for every place that is theirs.
void Battle::ensure_participants() {
  int able_in[2][kMaxTeams] = {};
  for (int side = 0; side < 2; ++side)
    for (int i = 0; i < party_count[side]; ++i) able_in[side][team_of(side, i)] += able(party[side][i]);
  if (wild && able_in[1][0] != side_size[1]) {
    if (side_size[0] == side_size[1]) side_size[0] = able_in[1][0];
    side_size[1] = able_in[1][0];
  }
  for (;;) {
    bool short_of[2] = {};
    for (int side = 0; side < (wild ? 1 : 2); ++side) {
      int required[kMaxTeams] = {};
      for (int i = 0; i < side_size[side]; ++i) ++required[owner_index(i * 2 + side)];
      for (int t = 0; t < team_count[side]; ++t) short_of[side] |= required[t] == 0 || required[t] > able_in[side][t];
    }
    if (!short_of[0] && !short_of[1]) return;
    const int before[2] = {side_size[0], side_size[1]};
    if (short_of[0] && !short_of[1]) {
      --side_size[0];
    } else if (short_of[1] && !short_of[0]) {
      --side_size[1];
      side_size[0] = std::min(side_size[0], side_size[1]);
    } else {
      --side_size[side_size[1] > side_size[0] ? 1 : 0];
    }
    if (side_size[0] > 0 && side_size[1] > 0) continue;
    // Upstream stops with an error here: a trainer has no place left, as when
    // two trainers face a single Pokémon. Fight with who there is.
    side_size[0] = std::max(before[0], team_count[0]);
    side_size[1] = std::max(before[1], team_count[1]);
    return;
  }
}

// --- places and owners -----------------------------------------------------------

int Battle::battler_slots() const {
  return side_size[0] > side_size[1] ? (side_size[0] - 1) * 2 + 1 : side_size[1] * 2;
}

int Battle::owner_index(int idx) const {
  const int side = idx & 1, place = idx / 2;
  if (side == 1 && wild) return 0;
  switch (team_count[side]) {
    case 2: return side_size[side] == 3 ? (place == 2 ? 1 : 0) : std::min(place, 1);
    case 3: return place;
    default: return 0;
  }
}

int Battle::team_of(int side, int idx_party) const {
  int t = 0;
  while (t + 1 < team_count[side] && team_start[side][t + 1] <= idx_party) ++t;
  return t;
}

const Trainer* Battle::owner(int idx) const {
  if (opposes(idx)) return wild ? nullptr : &opponents[owner_index(idx)];
  return owner_index(idx) == 0 ? nullptr : &partner;
}

int Battle::opposing_indices(int idx, int out[3]) const {
  // [player's side size][foe's side size][battler], -1 = no more.
  static const int8_t kOrder[3][3][6][3] = {
      {{{1, -1, -1}, {0, -1, -1}},
       {{3, 1, -1}, {0, -1, -1}, {3, 1, -1}, {0, -1, -1}},
       {{3, 5, 1}, {0, -1, -1}, {3, 5, 1}, {0, -1, -1}, {3, 5, 1}, {0, -1, -1}}},
      {{{1, -1, -1}, {0, 2, -1}, {1, -1, -1}, {0, 2, -1}},
       {{3, 1, -1}, {2, 0, -1}, {1, 3, -1}, {0, 2, -1}},
       {{5, 3, 1}, {2, 0, -1}, {3, 1, 5}, {0, 2, -1}, {-1, -1, -1}, {0, 2, -1}}},
      {{{1, -1, -1}, {2, 0, 4}, {1, -1, -1}, {2, 0, 4}, {1, -1, -1}, {2, 0, 4}},
       {{3, 1, -1}, {2, 4, 0}, {3, 1, -1}, {2, 0, 4}, {1, 3, -1}, {-1, -1, -1}},
       {{5, 3, 1}, {4, 2, 0}, {3, 5, 1}, {2, 0, 4}, {1, 3, 5}, {0, 2, 4}}}};
  const int8_t* row = kOrder[side_size[0] - 1][side_size[1] - 1][idx];
  int n = 0;
  while (n < 3 && row[n] >= 0) {
    out[n] = row[n];
    ++n;
  }
  return n;
}

bool Battle::near_battlers(int a, int b) const {
  if (a == b) return false;
  if (side_size[0] <= 2 && side_size[1] <= 2) return true;
  const auto pair = [&](int x, int y) { return (a == x && b == y) || (a == y && b == x); };
  if (pair(0, 4) || pair(1, 5)) return false;
  if (side_size[0] == 3 && side_size[1] == 3) return !pair(0, 1) && !pair(4, 5);
  if (side_size[0] == 3 && side_size[1] == 2) return !pair(0, 1) && !pair(3, 4);
  if (side_size[0] == 2) return !pair(0, 1) && !pair(2, 5);
  return true;
}

bool Battle::move_can_target(int user, int target, Target t) const {
  const bool foe = opposes(user, target), near = near_battlers(user, target);
  switch (t) {
    case Target::NearAlly: return !foe && near;
    case Target::UserOrNearAlly: return user == target || (!foe && near);
    case Target::UserAndAllies: return !foe;
    case Target::NearFoe: case Target::RandomNearFoe: case Target::AllNearFoes: return foe && near;
    case Target::Foe: case Target::AllFoes: return foe;
    case Target::NearOther: case Target::AllNearOthers: return near;
    case Target::Other: return user != target;
    case Target::AllBattlers: return true;
    default: return false;  // no targets at all
  }
}

int Battle::side_battler_count(int idx) const {
  int n = 0;
  for (const Battler& b : battlers) n += !b.fainted() && !b.opposes(idx);
  return n;
}

// The screen's choice when it can't ask: straight across, or the user itself.
int Scene::choose_target(Battle& battle, int idx, Target target) {
  int order[3];
  const int n = battle.opposing_indices(idx, order);
  if (target_can_target_one_foe(target) && target != Target::RandomNearFoe) {
    for (int i = 0; i < n; ++i)
      if (!battle.battlers[order[i]].fainted() && battle.move_can_target(idx, order[i], target)) return order[i];
  } else if (target == Target::NearAlly) {
    for (const Battler& b : battle.battlers)
      if (!b.fainted() && battle.move_can_target(idx, b.index, target)) return b.index;
  }
  return idx;
}

// --- moving around ---------------------------------------------------------------

bool Battle::can_swap_battlers(int a, int b) const {
  return battlers[a].present && battlers[b].present && !opposes(a, b) && owner_index(a) == owner_index(b);
}

void Battle::swap_battlers(int a, int b) {
  battlers.swap(a, b);
  battlers[a].index = a;
  battlers[b].index = b;
  choices.swap(a, b);
  scene->swap_battlers(a, b);
  // Whatever points at one of the two still points at the same Pokémon. Leech
  // Seed doesn't: its HP goes to whoever stands where it was used from.
  for (Battler& x : battlers) {
    if (x.fainted()) continue;
    for (Effect e : {Attract, BideTarget, CounterTarget, LockOnPos, MeanLook, MirrorCoatTarget, SkyDrop, TrappingUser}) {
      if (x.effects[e] == a)
        x.effects[e] = b;
      else if (x.effects[e] == b)
        x.effects[e] = a;
    }
  }
}

bool Battle::can_shift(int idx) const {
  if (side_size[0] <= 2 && side_size[1] <= 2) return false;
  int other;
  switch (side_size[idx & 1]) {
    case 2: other = (idx + 2) % 4; break;
    case 3:
      if (idx / 2 == 1) return false;  // in the middle already
      other = 2 + (idx & 1);
      break;
    default: return false;
  }
  return owner_index(idx) == owner_index(other);
}

// In battles of three on a side: when nobody left on a side is near a foe,
// its last Pokémon walks up to one.
void Battle::eor_shift_distant_battlers() {
  if (single_battle()) return;
  int from[2], to[2], n = 0, last_side = 0;
  for (int side = 0; side < 2; ++side) {
    last_side = side;
    if (side_size[side] == 1) continue;
    bool any_near = false;
    for (const Battler& b : battlers)
      for (const Battler& o : battlers)
        any_near |= !b.fainted() && !o.fainted() && !b.opposes(side) && o.opposes(side) && near_battlers(o.index, b.index);
    if (any_near) break;
    for (const Battler& b : battlers) {
      if (b.fainted() || b.opposes(side)) continue;
      const int pos = side_size[side] == 2 ? b.index ^ 2 : 2 + side;
      if (owner_index(pos) != owner_index(b.index) || n >= 2) continue;
      from[n] = b.index;
      to[n++] = pos;
    }
  }
  for (int i = 0; i < n; ++i) {
    if (side_size[from[i] & 1] == 2 && n > 1) continue;
    if (!can_swap_battlers(from[i], to[i])) continue;
    swap_battlers(from[i], to[i]);
    const int size = side_size[last_side];  // sic: the side looked at last, not the Pokémon's
    if (size > 1) displayf(size == 2 ? "{1} moved across!" : "{1} moved to the center!", battlers[to[i]].this_name());
  }
}

}  // namespace pif::battle
