// Events as characters: page setup, autonomous movement, move routes
// (Game_Event / Game_Character), and move routes for the player.
#include "core/bytes.h"
#include "world/world.h"

namespace pif::world {

namespace {
int absi(int v) { return v < 0 ? -v : v; }

// Game_Character#move_frequency_real at 60 fps: (40 - 2f)(6 - f) frames at 40 fps.
int freq_frames(int f) {
  if (f < 1) f = 1;
  if (f > 6) f = 6;
  return (40 - f * 2) * (6 - f) * 3 / 2;
}

int turn_right_90(int d) { return d == kDown ? kLeft : d == kLeft ? kUp : d == kRight ? kDown : kRight; }
int turn_left_90(int d) { return d == kDown ? kRight : d == kLeft ? kDown : d == kRight ? kUp : kLeft; }
int turn_180(int d) { return 10 - d; }
}  // namespace

int EventState::jump_offset_px() const {
  if (!jumping) return 0;
  // Game_Character#screen_y (see Player::jump_offset_px); on-the-spot jumps
  // use the remaining frame count instead of the remaining distance.
  int64_t a, d2;
  if (jump_distance > 0) {
    a = 2 * static_cast<int64_t>(jump_left) - jump_distance;
    d2 = static_cast<int64_t>(jump_distance) * jump_distance;
  } else {
    const int total = kSub / kWalkSpeed;
    a = 2 * static_cast<int64_t>(jump_count) - total;
    d2 = static_cast<int64_t>(total) * total;
  }
  return static_cast<int>(jump_peak_px * (a * a - d2) / d2);
}

// Game_Event#refresh -> setup_page_settings.
void World::setup_page(MapSlot& s, int i, int page) {
  EventState& e = s.ev[i];
  const EventState before = e;
  e.page = static_cast<int16_t>(page);
  if (e.route.pool >= 0) route_used_[e.route.pool] = false;
  e.route = RouteState{};
  e.locked = false;
  if (e.parallel >= 0) {
    parallel_used_[e.parallel] = false;
    parallel_[e.parallel].stop();
    e.parallel = -1;
  }
  const int slot = static_cast<int>(&s - slots_);
  if (page < 0) {
    e.sheet = kNoSheet;
    event_vanished(slot, i, before);
    return;
  }
  const EventPage p = s.events.page(page);
  e.sheet = p.sheet;
  if (e.sheet == kNoSheet) event_vanished(slot, i, before);
  else drop_exit(slot, i);
  e.dir = p.dir;
  e.pattern = e.original_pattern = p.pattern;
  e.opacity = p.opacity;
  e.flags = p.flags;
  e.move_type = p.move_type;
  e.move_speed = p.move_speed;
  e.move_freq = p.move_freq;
  e.anime_acc = 0;
  e.stop_count = 0;
  size_t n = 0;
  if (const uint8_t* r = s.events.route(page, &n); r && e.move_type == 3) {
    e.route.data = r;
    e.route.size = static_cast<uint16_t>(n);
    e.route.pc = 1;
  }
  if (p.trigger == kParallel) start_parallel(s, i);
}

void World::event_turn(EventState& e, int dir) {
  // Game_Character#turn_generic
  if (e.flags & kPageDirectionFix) return;
  e.dir = static_cast<uint8_t>(dir);
  e.stop_count = 0;
}

void World::event_moveto(EventState& e, int x, int y) {
  e.x = static_cast<int16_t>(x);
  e.y = static_cast<int16_t>(y);
  e.real_x = x * kSub;
  e.real_y = y * kSub;
}

// Game_Character#passable? for an event (in its own map's coordinates).
bool World::event_can_move(const MapSlot& s, int ev, int dir) const {
  return event_can_move_from(s, ev, s.ev[ev].x, s.ev[ev].y, dir);
}

// The same check from another tile (Game_Character#can_move_from_coordinate?).
bool World::event_can_move_from(const MapSlot& s, int ev, int x, int y, int dir) const {
  const EventState& e = s.ev[ev];
  const int nx = x + dir_dx(dir), ny = y + dir_dy(dir);
  if (!s.map.valid(nx, ny)) return false;
  if (e.flags & kPageThrough) return true;
  PassState on_foot;  // the player's Surf does not open the water to others
  on_foot.bridge = pass_.bridge;
  if (!tile_passable(s, x, y, dir, on_foot, ev) || !tile_passable(s, nx, ny, 10 - dir, on_foot, ev)) return false;
  for (int i = 0; i < s.events.count(); ++i) {
    if (i == ev) continue;
    const EventState& o = s.ev[i];
    if (o.page < 0 || o.x != nx || o.y != ny || (o.flags & kPageThrough)) continue;
    return false;
  }
  const int px = player_.x - s.ox, py = player_.y - s.oy;
  return !(px == nx && py == ny && !player_.through && e.has_graphic());
}

// Game_Event#check_event_trigger_touch: an event-touch event walks into the player.
void World::event_touch_player(MapSlot& s, int ev, int x, int y) {
  if (main_.running() || &s != &slots_[current_]) return;
  const EventState& e = s.ev[ev];
  if (e.page < 0 || s.events.page(e.page).trigger != kEventTouch) return;
  if (player_.x == x && player_.y == y && !player_.jumping && !over_trigger(s, ev)) start_event(s, ev, true);
}

bool World::event_move(int slot, int ev, int dir, bool turn_enabled) {
  MapSlot& s = slots_[slot];
  EventState& e = s.ev[ev];
  if (turn_enabled) event_turn(e, dir);
  if (event_can_move(s, ev, dir)) {
    event_turn(e, dir);
    e.x = static_cast<int16_t>(e.x + dir_dx(dir));
    e.y = static_cast<int16_t>(e.y + dir_dy(dir));
    e.stop_count = 0;
    if (e.route.forcing) {
      e.walk_dir = static_cast<uint8_t>(dir);
      e.walk_frame = frame_;
    }
    return true;
  }
  event_touch_player(s, ev, e.x + dir_dx(dir), e.y + dir_dy(dir));
  return false;
}

void World::event_jump(int slot, int ev, int dx, int dy) {
  MapSlot& s = slots_[slot];
  EventState& e = s.ev[ev];
  if (dx != 0 || dy != 0) {
    if (absi(dx) > absi(dy)) event_turn(e, dx < 0 ? kLeft : kRight);
    else event_turn(e, dy < 0 ? kUp : kDown);
    const int nx = e.x + dx, ny = e.y + dy;
    if (!(e.flags & kPageThrough) && (!s.map.valid(nx, ny) || !tile_passable(s, nx, ny, 0))) return;
  }
  e.x = static_cast<int16_t>(e.x + dx);
  e.y = static_cast<int16_t>(e.y + dy);
  // Peak: 3/8 of a tile per tile of distance (sqrt rounded down, at least 1).
  int dist = 1;
  while ((dist + 1) * (dist + 1) <= dx * dx + dy * dy) ++dist;
  e.jump_peak_px = dist * kTilePx * 3 / 8;
  e.jump_distance = (absi(dx) > absi(dy) ? absi(dx) : absi(dy)) * kSub;
  e.jump_left = 1;
  e.jump_count = (dx == 0 && dy == 0) ? kSub / kWalkSpeed : 0;
  e.jumping = true;
  e.stop_count = 0;
}

int World::dir_toward_player(const MapSlot& s, const EventState& e, bool away, bool* tie) const {
  const int sx = e.x - (player_.x - s.ox), sy = e.y - (player_.y - s.oy);
  if (sx == 0 && sy == 0) return 0;
  if (tie) *tie = absi(sx) == absi(sy);
  if (absi(sx) > absi(sy)) return (sx > 0) != away ? kLeft : kRight;
  return (sy > 0) != away ? kUp : kDown;
}

void World::event_autonomous_move(int slot, int ev) {
  MapSlot& s = slots_[slot];
  EventState& e = s.ev[ev];
  static const int kDirs[4] = {kDown, kLeft, kRight, kUp};
  switch (e.move_type) {
    case 1: {  // random
      const int r = random(6);
      if (r < 4) event_move(slot, ev, kDirs[random(4)], false);
      else if (r == 4) event_move(slot, ev, e.dir, false);
      else e.stop_count = 0;
      break;
    }
    case 2: {  // approach the player
      const int sx = e.x - (player_.x - s.ox), sy = e.y - (player_.y - s.oy);
      const int r = random(6);
      if (absi(sx) + absi(sy) >= 20 || r == 4) {
        event_move(slot, ev, kDirs[random(4)], false);
      } else if (r < 4) {
        bool tie = false;
        const int d = dir_toward_player(s, e, false, &tie);
        if (d) event_move(slot, ev, d, true);
      } else {
        event_move(slot, ev, e.dir, false);
      }
      break;
    }
    case 3: run_route(slot, ev); break;
    default: break;
  }
}

// pbEventCanReachPlayer? (Trainer(n): in line, facing the player, nothing in
// the way) and pbEventFacesPlayer? (Counter(n)), for an event-touch page.
bool World::event_sees_player(const MapSlot& s, int ev) const {
  const uint8_t sight = s.events.event(ev).sight;
  const EventState& e = s.ev[ev];
  if (!sight || e.page < 0 || e.jumping || over_trigger(s, ev)) return false;
  if (s.events.page(e.page).trigger != kEventTouch) return false;
  const int px = player_.x - s.ox, py = player_.y - s.oy;
  int along;
  switch (e.dir) {
    case kDown: along = px == e.x ? py - e.y : 0; break;
    case kUp: along = px == e.x ? e.y - py : 0; break;
    case kLeft: along = py == e.y ? e.x - px : 0; break;
    case kRight: along = py == e.y ? px - e.x : 0; break;
    default: return false;
  }
  if (along < 1 || along > (sight & ~kSightCounter)) return false;
  if (sight & kSightCounter) return true;
  for (int k = 0; k < along - 1; ++k)
    if (!event_can_move_from(s, ev, e.x + k * dir_dx(e.dir), e.y + k * dir_dy(e.dir), e.dir)) return false;
  return true;
}

// Game_Player#pbCheckEventTriggerFromDistance([2]).
bool World::check_trigger_from_distance() {
  if (main_.running()) return false;
  MapSlot& s = slots_[current_];
  bool any = false;
  for (int i = 0; i < s.events.count(); ++i) {
    if (!event_sees_player(s, i)) continue;
    start_event(s, i, true);
    any = true;
  }
  return any;
}

// Game_Character#update for an event.
void World::update_event(int slot, int ev) {
  MapSlot& s = slots_[slot];
  EventState& e = s.ev[ev];
  if (e.page < 0) return;
  const bool was_moving = e.moving();
  const uint8_t old_dir = e.dir;
  update_event_body(slot, ev);
  if (was_moving && !e.moving() && e.page >= 0) step_effects(slot, e.x, e.y, false);
  if (slot != current_ || main_.running() || e.page < 0) return;
  if (was_moving && !e.moving()) {
    check_trigger_from_distance();  // Game_Event#update after a step
  } else if (e.dir != old_dir && !(s.events.event(ev).sight & kSightCounter) && event_sees_player(s, ev)) {
    start_event(s, ev, true);  // Game_Event#pbCheckEventTriggerAfterTurning
  }
}

void World::update_event_body(int slot, int ev) {
  MapSlot& s = slots_[slot];
  EventState& e = s.ev[ev];
  e.moved_last = e.moved_this;
  // update_command
  if (e.route.wait > 0) {
    --e.route.wait;
  } else if (e.route.forcing) {
    run_route(slot, ev);
  } else if (!e.locked && !e.moving() && !e.jumping && e.move_type != 0) {
    if (e.stop_count >= freq_frames(e.move_freq)) event_autonomous_move(slot, ev);
  }
  if (e.moving() || e.jumping) {
    event_update_move(e);
  } else {
    if (e.flags & kPageStepAnime) e.anime_acc += 2 * move_speed_sub(e.move_speed);
    if (!e.locked) ++e.stop_count;
    e.moved_this = false;
  }
  event_update_pattern(e);
}

void World::event_update_move(EventState& e) {
  const int dist = e.jumping ? kWalkSpeed : move_speed_sub(e.move_speed);
  const int32_t dx = e.x * kSub, dy = e.y * kSub;
  e.real_x = e.real_x < dx ? (e.real_x + dist > dx ? dx : e.real_x + dist)
                           : (e.real_x - dist < dx ? dx : e.real_x - dist);
  e.real_y = e.real_y < dy ? (e.real_y + dist > dy ? dy : e.real_y + dist)
                           : (e.real_y - dist < dy ? dy : e.real_y - dist);
  if (e.jumping) {
    if (e.jump_count > 0) --e.jump_count;
    const int lx = absi(dx - e.real_x), ly = absi(dy - e.real_y);
    e.jump_left = lx > ly ? lx : ly;
    if (e.jump_left == 0 && e.jump_count == 0) e.jumping = false;
  }
  if (e.flags & (kPageWalkAnime | kPageStepAnime)) e.anime_acc += 2 * dist;
  e.moved_this = true;
}

void World::event_update_pattern(EventState& e) {
  const bool step = (e.flags & kPageStepAnime) != 0;
  if (e.moved_last && !e.moved_this && !step) {
    e.pattern = e.original_pattern;
    e.anime_acc = 0;
    return;
  }
  if (!e.moved_last && e.moved_this && !step) {
    if (e.flags & kPageWalkAnime) e.pattern = static_cast<uint8_t>((e.pattern + 1) % 4);
    e.anime_acc = 0;
    return;
  }
  const int limit = e.move_speed >= 5 && !e.jumping ? 2 * kSub : kSub;
  if (e.anime_acc >= limit) {
    e.pattern = static_cast<uint8_t>((e.pattern + 1) % 4);
    e.anime_acc -= limit;
  }
}

// ---------------------------------------------------------------------------
// Walks out of view (ExitWalk)

bool World::event_walking_out(int slot, int ev) const {
  for (const ExitWalk& w : exits_)
    if (w.active && !w.gone && w.slot == slot && w.ev == ev) return true;
  return false;
}

// Whether the PC game would show at most half of the event's tile here.
// outward: only if its last step also led away from the view.
bool World::outside_pc_view(const MapSlot& s, const EventState& e, bool outward) const {
  int cx, cy;
  camera(kPcViewW, kPcViewH, &cx, &cy);
  const int x = s.ox * kTilePx + e.px() + kTilePx / 2 - cx, y = s.oy * kTilePx + e.py() + kTilePx / 2 - cy;
  const bool left = x <= 0, right = x >= kPcViewW, up = y <= 0, down = y >= kPcViewH;
  if (!outward) return left || right || up || down;
  switch (e.walk_dir) {
    case kLeft: return left;
    case kRight: return right;
    case kUp: return up;
    case kDown: return down;
    default: return false;
  }
}

bool World::can_walk_on(const ExitWalk& w) const {
  const MapSlot& s = slots_[w.slot];
  int from, fx, fy, to, tx, ty;
  if (!locate(s.ox + w.x, s.oy + w.y, &from, &fx, &fy)) return false;
  if (!locate(s.ox + w.x + dir_dx(w.dir), s.oy + w.y + dir_dy(w.dir), &to, &tx, &ty)) return false;
  return tile_passable(slots_[from], fx, fy, w.dir) && tile_passable(slots_[to], tx, ty, 10 - w.dir);
}

// They stand on or right beside a doormat (an invisible event the player steps
// on to leave; the mat is often drawn wider), or at the edge of every map: the
// next step takes them out.
bool World::at_way_out(const ExitWalk& w) const {
  const MapSlot& s = slots_[w.slot];
  int next, nx, ny;
  if (!locate(s.ox + w.x + dir_dx(w.dir), s.oy + w.y + dir_dy(w.dir), &next, &nx, &ny)) return true;
  for (int i = 0; i < s.events.count(); ++i) {
    const EventState& e = s.ev[i];
    if (i == w.ev || e.page < 0 || e.sheet != kNoSheet) continue;
    const int ahead = dir_dx(w.dir) ? e.x - w.x : e.y - w.y, beside = dir_dx(w.dir) ? e.y - w.y : e.x - w.x;
    if (ahead != 0 || beside < -1 || beside > 1) continue;
    if (s.events.page(e.page).trigger == kPlayerTouch) return true;
  }
  return false;
}

ExitWalk* World::begin_exit(int slot, int ev, const EventState& e) {
  for (ExitWalk& w : exits_) {
    if (w.active) continue;
    w = ExitWalk{};
    w.active = true;
    w.slot = static_cast<uint8_t>(slot);
    w.generation = slots_[slot].generation;
    w.ev = static_cast<int16_t>(ev);
    w.sheet = e.sheet;
    w.dir = e.walk_dir;
    w.opacity = e.opacity;
    w.pattern = e.pattern;
    w.x = e.x;
    w.y = e.y;
    w.real_x = e.real_x;
    w.real_y = e.real_y;
    w.speed = move_speed_sub(e.move_speed);
    return &w;
  }
  return nullptr;
}

// A forced route that led out of the PC's view: walk on right away, since
// the script often waits a little before it removes the event.
void World::event_route_ended(int slot, int ev) {
  const EventState& e = slots_[slot].ev[ev];
  if (!main_.running() || e.page < 0 || e.sheet == kNoSheet || e.walk_dir == 0 || frame_ - e.walk_frame > 60) return;
  if (!outside_pc_view(slots_[slot], e, true)) return;
  if (main_.moves_event_later(slots_[slot].events.event(ev).id)) return;  // it isn't leaving yet
  ExitWalk* w = begin_exit(slot, ev, e);
  if (w && !can_walk_on(*w) && !at_way_out(*w)) *w = ExitWalk{};
}

void World::event_vanished(int slot, int ev, const EventState& before) {
  if (before.page < 0 || before.sheet == kNoSheet) return;
  // Behind a black screen or a transfer nobody sees it go.
  const bool dark = fade_state_ != Fade::None || tone_[0] + tone_[1] + tone_[2] < -500;
  for (ExitWalk& w : exits_) {
    if (!w.active || w.gone || w.slot != slot || w.ev != ev) continue;
    w.gone = true;
    if (dark) w = ExitWalk{};
    return;
  }
  if (dark || before.walk_dir == 0 || frame_ - before.walk_frame > 240) return;
  if (!outside_pc_view(slots_[slot], before, false)) return;
  if (ExitWalk* w = begin_exit(slot, ev, before)) w->gone = true;
}

void World::drop_exit(int slot, int ev) {
  for (ExitWalk& w : exits_)
    if (w.active && !w.gone && w.slot == slot && w.ev == ev) w = ExitWalk{};
}

void World::update_exits() {
  for (ExitWalk& w : exits_) {
    if (!w.active) continue;
    const MapSlot& s = slots_[w.slot];
    // The map went away, or the script ended and left the event standing.
    if (!s.used || s.generation != w.generation || (!w.gone && !main_.running())) {
      w = ExitWalk{};
      continue;
    }
    if (!w.outside) {
      const SheetInfo sheet = s.chars.sheet(w.sheet);
      int cx, cy;
      camera(kViewW, kViewH, &cx, &cy);
      const int x = s.ox * kTilePx + w.px() + kTilePx / 2 - cx, y = s.oy * kTilePx + w.py() + kTilePx - cy;
      const int half = sheet.frame_w / 2;
      w.outside = x + half <= 0 || x - half >= kViewW || y <= 0 || y - sheet.frame_h >= kViewH;
    }
    if (w.outside) {
      if (w.gone) w = ExitWalk{};
      continue;
    }
    if (!w.moving()) {
      if (can_walk_on(w)) {
        w.x = static_cast<int16_t>(w.x + dir_dx(w.dir));
        w.y = static_cast<int16_t>(w.y + dir_dy(w.dir));
      } else {
        // Something is in the way: wait there, then fade once the event is
        // gone. At a way out fade right away.
        w.pattern = 0;
        if (!w.gone && !at_way_out(w)) continue;
        if (w.opacity <= 16) w.opacity = 0, w.outside = true;
        else w.opacity = static_cast<uint8_t>(w.opacity - 16);
        continue;
      }
    }
    auto step = [&](int32_t from, int32_t to) {
      if (from < to) return from + w.speed > to ? to : from + w.speed;
      return from - w.speed < to ? to : from - w.speed;
    };
    w.real_x = step(w.real_x, w.x * kSub);
    w.real_y = step(w.real_y, w.y * kSub);
    w.anime_acc += 2 * w.speed;
    if (w.anime_acc >= kSub) {
      w.pattern = static_cast<uint8_t>((w.pattern + 1) % 4);
      w.anime_acc -= kSub;
    }
  }
}

// ---------------------------------------------------------------------------
// Move routes

int8_t World::alloc_route(const uint8_t* route, size_t size) {
  if (size > kRouteBytes) return -1;
  for (int i = 0; i < kRoutePool; ++i) {
    if (route_used_[i]) continue;
    route_used_[i] = true;
    for (size_t k = 0; k < size; ++k) route_pool_[i][k] = route[k];
    return static_cast<int8_t>(i);
  }
  return -1;
}

void World::end_forced_route(RouteState& r) {
  if (r.pool >= 0) route_used_[r.pool] = false;
  r.pool = -1;
  r.forcing = false;
  r.data = r.saved;
  r.size = r.saved_size;
  r.pc = r.saved_pc;
  r.saved = nullptr;
}

void World::player_route_move(int dir) {
  Player& p = player_;
  p.dir = dir;
  p.speed = p.route_speed;
  if (player_can_pass(p.x, p.y, dir)) begin_step(dir_dx(dir), dir_dy(dir));
  else check_event_trigger_touch(dir);
}

// Game_Character#move_type_custom. ev = -1 drives the player.
void World::run_route(int slot, int ev) {
  const bool is_player = ev < 0;
  EventState* e = is_player ? nullptr : &slots_[slot].ev[ev];
  RouteState& r = is_player ? player_.route : e->route;
  auto moving = [&] { return is_player ? (player_.moving() || player_.jumping) : (e->moving() || e->jumping); };
  if (moving() || !r.data) return;
  static const int kDirs[4] = {kDown, kLeft, kRight, kUp};
  for (int guard = 0; guard < 256; ++guard) {
    if (r.pc >= r.size) return;
    const uint8_t* c = r.data + r.pc;
    const uint8_t code = c[0];
    const bool repeat = (r.data[0] & kRouteRepeat) != 0;
    const bool skippable = (r.data[0] & kRouteSkippable) != 0;
    if (code == kRouteEnd) {
      if (repeat) {
        r.pc = 1;
        if (r.size <= 2) return;  // empty repeating route
        continue;
      }
      if (r.forcing) {
        end_forced_route(r);
        if (e) event_route_ended(slot, ev);
      }
      if (e) e->stop_count = 0;
      return;
    }
    if (code <= kRouteJump) {
      int dir = 0;
      bool turn = true;
      if (code >= 1 && code <= 4) dir = kDirs[code - 1];
      else if (code == 9) { dir = kDirs[random(4)]; turn = false; }
      else if (code == 10 || code == 11) {
        if (!is_player) dir = dir_toward_player(slots_[slot], *e, code == 11, nullptr);
      } else if (code == 12) { dir = is_player ? player_.dir : e->dir; turn = false; }
      else if (code == 13) { dir = turn_180(is_player ? player_.dir : e->dir); turn = false; }
      // 5..8 diagonal moves: not used by the exported maps; treated as no-ops.
      if (code == kRouteJump) {
        const int jx = static_cast<int8_t>(c[1]), jy = static_cast<int8_t>(c[2]);
        if (is_player) {
          Player& p = player_;
          p.x += jx;
          p.y += jy;
          p.jumping = true;
          int dist = 1;
          while ((dist + 1) * (dist + 1) <= jx * jx + jy * jy) ++dist;
          p.jump_peak_px = dist * kTilePx * 3 / 8;
          p.jump_distance = (absi(jx) > absi(jy) ? absi(jx) : absi(jy)) * kSub;
          p.jump_left = 1;
          if (p.jump_distance == 0) p.jumping = false;
          after_rebase_if_needed();
          if (jx || jy) follow();
        } else {
          event_jump(slot, ev, jx, jy);
        }
      } else if (dir) {
        if (is_player) {
          player_route_move(dir);
        } else {
          const bool backward = code == 13;
          const uint8_t keep = e->flags;
          if (backward) e->flags |= kPageDirectionFix;
          event_move(slot, ev, dir, turn);
          if (backward) e->flags = static_cast<uint8_t>((e->flags & ~kPageDirectionFix) | (keep & kPageDirectionFix));
        }
      }
      if (skippable || moving()) r.pc = static_cast<uint16_t>(r.pc + (code == kRouteJump ? 3 : 1));
      return;
    }
    if (code == kRouteWait) {
      const int frames = rd16(c + 1);
      r.wait = frames > 0 ? frames - 1 : 0;
      r.pc = static_cast<uint16_t>(r.pc + 3);
      return;
    }
    // Instant commands: turns, switches, settings.
    int len = 1;
    const int cur = is_player ? player_.dir : e->dir;
    auto turn = [&](int d) {
      if (is_player) player_.dir = d;
      else event_turn(*e, d);
    };
    auto set_flag = [&](uint8_t bit, bool on) {
      if (is_player) {
        if (bit == kPageThrough) player_.through = on;
        return;
      }
      e->flags = static_cast<uint8_t>(on ? (e->flags | bit) : (e->flags & ~bit));
    };
    switch (code) {
      case 16: turn(kDown); break;
      case 17: turn(kLeft); break;
      case 18: turn(kRight); break;
      case 19: turn(kUp); break;
      case 20: turn(turn_right_90(cur)); break;
      case 21: turn(turn_left_90(cur)); break;
      case 22: turn(turn_180(cur)); break;
      case 23: turn(random(2) ? turn_right_90(cur) : turn_left_90(cur)); break;
      case 24: turn(kDirs[random(4)]); break;
      case 25: case 26:
        if (!is_player) {
          const int d = dir_toward_player(slots_[slot], *e, code == 26, nullptr);
          if (d) turn(d);
        }
        break;
      case kRouteSwitchOn: case kRouteSwitchOff:
        gs_->set_switch(rd16(c + 1), code == kRouteSwitchOn);
        len = 3;
        break;
      case kRouteSpeed:
        if (is_player) player_.route_speed = move_speed_sub(c[1]);
        else e->move_speed = c[1];
        len = 2;
        break;
      case kRouteFreq:
        if (!is_player) e->move_freq = c[1];
        len = 2;
        break;
      case 31: set_flag(kPageWalkAnime, true); break;
      case 32: set_flag(kPageWalkAnime, false); break;
      case 33: set_flag(kPageStepAnime, true); break;
      case 34: set_flag(kPageStepAnime, false); break;
      case 35: set_flag(kPageDirectionFix, true); break;
      case 36: set_flag(kPageDirectionFix, false); break;
      case 37: set_flag(kPageThrough, true); break;
      case 38: set_flag(kPageThrough, false); break;
      case 39: set_flag(kPageAlwaysOnTop, true); break;
      case 40: set_flag(kPageAlwaysOnTop, false); break;
      case kRouteGraphic: {
        len = 5;
        if (is_player) break;  // the player's look comes from the outfit
        const uint16_t sheet = rd16(c + 1);
        const EventState before = *e;
        e->sheet = sheet < slots_[slot].chars.sheet_count() ? sheet : kNoSheet;
        e->flags &= static_cast<uint8_t>(~kPageNamedGraphic);  // the route picked a graphic (or none) itself
        if (e->dir != c[3]) e->dir = c[3];
        e->pattern = e->original_pattern = c[4];
        if (e->sheet == kNoSheet) event_vanished(slot, ev, before);
        break;
      }
      case kRouteAnimation:
        if (MapAnim* a = new_anim(c[1], 3)) {  // playAnimation: over the tile
          a->on_tile = true;
          a->slot = static_cast<int8_t>(slot);
          a->generation = slots_[slot].generation;
          a->x = static_cast<int16_t>(is_player ? player_.x : e->x);
          a->y = static_cast<int16_t>(is_player ? player_.y : e->y);
        }
        len = 2;
        break;
      case kRouteOpacity:
        (is_player ? player_.opacity : e->opacity) = c[1];
        len = 2;
        break;
      default: break;
    }
    r.pc = static_cast<uint16_t>(r.pc + len);
  }
}

void World::force_move_route(int target, const uint8_t* route, size_t size, int map_id, int event_id) {
  int slot = -1, ev = -1;
  if (resolve_target(target, map_id, event_id, &slot, &ev) < 0) return;
  RouteState& r = ev < 0 ? player_.route : slots_[slot].ev[ev].route;
  if (ev >= 0) drop_exit(slot, ev);
  const int8_t pool = alloc_route(route, size);
  if (pool < 0) {
    report_unsupported("move route pool full", 0);
    return;
  }
  if (!r.forcing) {
    r.saved = r.data;
    r.saved_size = r.size;
    r.saved_pc = r.pc;
  } else if (r.pool >= 0) {
    route_used_[r.pool] = false;
  }
  r.data = route_pool_[pool];
  r.size = static_cast<uint16_t>(size);
  r.pc = 1;
  r.pool = pool;
  r.forcing = true;
  r.wait = 0;
  if (ev < 0) player_.route_speed = kWalkSpeed;
  run_route(slot, ev);
}

bool World::any_forced_route() const {
  if (player_.route.forcing) return true;
  for (const MapSlot& s : slots_) {
    if (!s.used) continue;
    for (int i = 0; i < s.events.count(); ++i)
      if (s.ev[i].route.forcing) return true;
  }
  return false;
}

}  // namespace pif::world
