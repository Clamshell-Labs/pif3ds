// People and Pokémon who walk behind the player for a while: Erika in the
// sewers, Blue on Silph Co.'s top floor, a borrowed Eevee
// (004_Game classes/012_Game_DependentEvents.rb). The event itself is gone
// from its map meanwhile; a FollowerWalk is drawn instead, with a sheet from PICT.
#include <cstdlib>

#include "world/world.h"

namespace pif::world {

int FollowerWalk::jump_offset_px() const {
  if (!jumping || jump_distance <= 0) return 0;
  // See Player::jump_offset_px.
  const int64_t a = 2 * static_cast<int64_t>(jump_left) - jump_distance;
  const int64_t d2 = static_cast<int64_t>(jump_distance) * jump_distance;
  return static_cast<int>(jump_peak_px * (a * a - d2) / d2);
}

int World::find_follower(uint32_t name) const {
  for (int i = 0; i < gs_->follower_count; ++i)
    if (gs_->followers[i].name == name) return i;
  return -1;
}

// DependentEvents#addEvent: they start where the event stands.
void World::add_follower(int event, uint32_t name, int common_event) {
  GameState& gs = *gs_;
  const int map = current_map();
  for (int i = 0; i < gs.follower_count; ++i)
    if (gs.followers[i].map == map && gs.followers[i].event == event) return;  // already here
  ScriptData::FollowerSheet sheet;
  int slot, ev;
  if (gs.follower_count >= GameState::kFollowers || !find_event(map, event, &slot, &ev)) return;
  if (!scripts_ || !scripts_->follower_sheet(map, event, &sheet)) return;  // nothing to draw them with
  const EventState& e = slots_[slot].ev[ev];
  GameState::Follower& f = gs.followers[gs.follower_count];
  FollowerWalk& w = walks_[gs.follower_count];
  f = GameState::Follower{};
  f.map = map;
  f.event = event;
  f.name = name;
  f.common_event = common_event;
  f.picture = sheet.picture;
  f.frame_w = sheet.frame_w;
  f.frame_h = sheet.frame_h;
  w = FollowerWalk{};
  w.x = slots_[slot].ox + e.x;
  w.y = slots_[slot].oy + e.y;
  w.real_x = w.x * kSub;
  w.real_y = w.y * kSub;
  w.dir = e.dir;
  ++gs.follower_count;
  erase_event(map, event);
  gs.touch();
}

void World::remove_follower(int i) {
  GameState& gs = *gs_;
  if (i < 0 || i >= gs.follower_count) return;
  for (int k = i + 1; k < gs.follower_count; ++k) {
    gs.followers[k - 1] = gs.followers[k];
    walks_[k - 1] = walks_[k];
  }
  gs.followers[--gs.follower_count] = GameState::Follower{};
  gs.touch();
}

// The one scene that sends everyone away at once (map 411, the Rocket mission)
// goes on with the events themselves, which $scene.reset_map brings back.
void World::remove_followers(bool back) {
  while (gs_->follower_count > 0) {
    const GameState::Follower f = gs_->followers[gs_->follower_count - 1];
    remove_follower(gs_->follower_count - 1);
    int slot, ev;
    if (!back || f.map != current_map() || !find_event(f.map, f.event, &slot, &ev)) continue;
    slots_[slot].ev[ev].erased = false;
    refresh_pages(slots_[slot]);
  }
}

void World::hide_followers_at_home(MapSlot& s) {
  for (int i = 0; i < gs_->follower_count; ++i) {
    const GameState::Follower& f = gs_->followers[i];
    if (f.map != s.map_id) continue;
    for (int e = 0; e < s.events.count(); ++e)
      if (s.events.event(e).id == f.event) s.ev[e].erased = true;
  }
}

// PokemonMapFactory#isPassableStrict?: open on every side, and never water.
bool World::open_to_follower(int x, int y) const {
  int si, lx, ly;
  if (!locate(x, y, &si, &lx, &ly)) return false;
  PassState on_foot;
  on_foot.bridge = pass_.bridge;
  for (int d : {kDown, kLeft, kRight, kUp})
    if (!tile_passable(slots_[si], lx, ly, d, on_foot)) return false;
  return true;
}

// Each one goes to the tile behind the one before (pbFollowEventAcrossMaps),
// or where that one stands if there is no room behind.
void World::follow() {
  int lx = player_.x, ly = player_.y, ld = player_.dir;
  const int speed = player_.jumping ? kWalkSpeed : player_.route.forcing ? player_.route_speed : player_.speed;
  for (int i = 0; i < gs_->follower_count; ++i) {
    FollowerWalk& w = walks_[i];
    int facings[2] = {10 - ld, 0}, n = 1;
    if (i > 0) {
      const int rx = w.x - lx, ry = w.y - ly;
      if (ry == 0 && rx == 2) facings[0] = kRight;
      else if (ry == 0 && rx == -2) facings[0] = kLeft;
      else if (rx == 0 && ry == -2) facings[0] = kUp;
      else if (rx == 0 && ry == 2) facings[0] = kDown;
      facings[n++] = ld;
    }
    bool found = false;
    int tx = lx, ty = ly, best = 0;
    for (int k = 0; k < n; ++k) {
      int x = lx + dir_dx(facings[k]), y = ly + dir_dy(facings[k]);
      bool open = open_to_follower(x, y);
      if (k == 0 && !open && (terrain_at(x, y) & kLedge)) {
        x += dir_dx(facings[k]);
        y += dir_dy(facings[k]);
        open = open_to_follower(x, y);
      }
      if (!open) continue;
      const int far = (w.x - x) * (w.x - x) + (w.y - y) * (w.y - y);
      if (!found || far < best) {
        found = true;
        best = far;
        tx = x;
        ty = y;
      }
      if (k == 0 && far <= 1) break;  // behind, if that is only a step away
    }
    if (!found) {
      w.x = tx;
      w.y = ty;
      w.real_x = tx * kSub;
      w.real_y = ty * kSub;
      w.jumping = false;
    } else {
      if (std::abs(w.x - tx) + std::abs(w.y - ty) > 1 && w.x != tx && w.y != ty) {
        // Around a corner: from the tile behind that one.
        w.x = tx - dir_dx(ld);
        w.y = ty - dir_dy(ld);
        w.real_x = w.x * kSub;
        w.real_y = w.y * kSub;
      }
      step_follower(w, tx, ty, speed);
    }
    lx = w.x;
    ly = w.y;
    ld = w.dir;
  }
}

// pbFancyMoveTo: a step, two steps or a jump over what is in the way.
void World::step_follower(FollowerWalk& w, int x, int y, int speed) {
  const int dx = x - w.x, dy = y - w.y, far = std::abs(dx) + std::abs(dy);
  if (far == 0) return;
  const int dir = dx > 0 ? kRight : dx < 0 ? kLeft : dy > 0 ? kDown : kUp;
  w.speed = speed;
  if ((dx != 0 && dy != 0) || far > 2) {
    w.x = x;
    w.y = y;
    w.real_x = x * kSub;
    w.real_y = y * kSub;
    w.jumping = false;
    return;
  }
  w.dir = static_cast<uint8_t>(dir);
  if (far == 2 && !open_to_follower(w.x + dir_dx(dir), w.y + dir_dy(dir)) && open_to_follower(w.x, w.y)) {
    w.jumping = true;
    w.jump_distance = 2 * kSub;
    w.jump_left = 1;
    w.jump_peak_px = 2 * kTilePx * 3 / 8;
  }
  w.x = x;
  w.y = y;
}

// Where they were when the game was saved; else on the player's tile, from
// which they step out behind (as after a transfer).
void World::place_followers(bool restore) {
  const int map = current_map();
  bool kept = restore;
  for (int i = 0; i < gs_->follower_count && kept; ++i) {
    const GameState::Follower& f = gs_->followers[i];
    kept = f.at_map == map && std::abs(f.x - player_.x) + std::abs(f.y - player_.y) <= 2 * (i + 1);
  }
  for (int i = 0; i < gs_->follower_count; ++i) {
    const GameState::Follower& f = gs_->followers[i];
    FollowerWalk& w = walks_[i];
    w = FollowerWalk{};
    w.x = kept ? f.x : player_.x;
    w.y = kept ? f.y : player_.y;
    w.dir = kept ? f.dir : static_cast<uint8_t>(player_.dir);
    w.real_x = w.x * kSub;
    w.real_y = w.y * kSub;
  }
}

// pbTurnTowardEvent, each toward the one before, when a step ends.
void World::turn_followers() {
  int lx = player_.x, ly = player_.y;
  for (int i = 0; i < gs_->follower_count; ++i) {
    FollowerWalk& w = walks_[i];
    const int dx = lx - w.x, dy = ly - w.y;
    if (std::abs(dx) > std::abs(dy)) w.dir = dx > 0 ? kRight : kLeft;
    else if (dy != 0) w.dir = dy > 0 ? kDown : kUp;
    lx = w.x;
    ly = w.y;
  }
}

void World::update_followers() {
  for (int i = 0; i < gs_->follower_count; ++i) {
    FollowerWalk& w = walks_[i];
    if (w.moving()) {
      const int32_t tx = w.x * kSub, ty = w.y * kSub;
      const int32_t left = std::abs(tx - w.real_x) + std::abs(ty - w.real_y);
      const int32_t dist = left > kSub || w.jumping ? 2 * w.speed : w.speed;  // two tiles: catching up
      const auto step = [dist](int32_t from, int32_t to) {
        if (from < to) return from + dist > to ? to : from + dist;
        return from - dist < to ? to : from - dist;
      };
      w.real_x = step(w.real_x, tx);
      w.real_y = step(w.real_y, ty);
      if (w.jumping) {
        w.jump_left = std::abs(tx - w.real_x) + std::abs(ty - w.real_y);
        w.jumping = w.jump_left > 0;
      }
      if (w.anime_acc == 0 && w.pattern == 0) w.pattern = 1;
      w.anime_acc += 2 * static_cast<int>(dist);
      if (w.anime_acc >= kSub) {
        w.pattern = static_cast<uint8_t>((w.pattern + 1) % 4);
        w.anime_acc -= kSub;
      }
    } else if (!player_.moving()) {
      w.pattern = 0;
      w.anime_acc = 0;
    }
    GameState::Follower& f = gs_->followers[i];
    f.at_map = current_map();
    f.x = w.x;
    f.y = w.y;
    f.dir = w.dir;
  }
}

// updateDependentEvents: A in front of one of them.
bool World::talk_to_follower() {
  const int x = player_.x + dir_dx(player_.dir), y = player_.y + dir_dy(player_.dir);
  for (int i = 0; i < gs_->follower_count; ++i) {
    FollowerWalk& w = walks_[i];
    if (w.x != x || w.y != y || w.jumping || !scripts_) continue;
    const Script code = scripts_->common_event(gs_->followers[i].common_event);
    if (!code) continue;
    w.dir = static_cast<uint8_t>(10 - player_.dir);
    if (main_.start(code, current_map(), 0)) run(main_);
    return true;
  }
  return false;
}

}  // namespace pif::world
