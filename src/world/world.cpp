#include "world/world.h"

#include <cstdarg>
#include <cstdio>

#include "mon/breeding.h"

namespace pif::world {

namespace {
int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
int absi(int v) { return v < 0 ? -v : v; }
constexpr uint8_t trig_bit(int t) { return static_cast<uint8_t>(1u << t); }
}  // namespace

int move_speed_sub(int speed) {
  static const int kTable[7] = {kWalkSpeed, 4, 8, 16, 32, 40, 80};
  return speed >= 1 && speed <= 6 ? kTable[speed] : kWalkSpeed;
}

int Player::jump_offset_px() const {
  if (!jumping || jump_distance <= 0) return 0;
  // Game_Character#screen_y: peak * (4 * f^2 - 1), f = |left / distance - 0.5|.
  const int64_t a = 2 * static_cast<int64_t>(jump_left) - jump_distance;
  const int64_t d2 = static_cast<int64_t>(jump_distance) * jump_distance;
  return static_cast<int>(jump_peak_px * (a * a - d2) / d2);
}

bool World::init(void* slot_mem, size_t mem_bytes, PackSource* source, const TerrainTable* terrain,
                 GameState* gs, const ScriptData* scripts, const mon::MonData* mons) {
  if (!slot_mem || !source || !gs) return false;
  mem_ = static_cast<uint8_t*>(slot_mem);
  mem_bytes_ = mem_bytes;
  for (int i = 0; i < kMaxSlots; ++i) {
    slots_[i] = MapSlot{};
    room_[i] = Room{};
  }
  source_ = source;
  terrain_ = terrain;
  gs_ = gs;
  scripts_ = scripts;
  if (scripts_) anim_data_.load(scripts_->animations());
  mons_ = mons;
  randomizer_.init(mons, scripts, gs);
  gs_revision_ = gs->revision();
  current_ = -1;
  weather_map_ = 0;
  main_.stop();
  main_.set_buffer(main_buf_, sizeof main_buf_);
  for (Interpreter& p : parallel_) p.stop();
  for (bool& u : parallel_used_) u = false;
  for (bool& u : route_used_) u = false;
  msg_ = MessageState{};
  msg_owner_ = nullptr;
  gift_state_ = Gift::None;
  return true;
}

void World::set_status(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(status_, sizeof status_, fmt, ap);
  va_end(ap);
  status_frame_ = frame_;
  std::printf("world: %s\n", status_);
}

// ---------------------------------------------------------------------------
// Map slots

int World::pick_slot(const bool* keep) const {
  for (int i = 0; i < kMaxSlots; ++i)
    if (!slots_[i].used && i != loading_slot_) return i;
  for (int i = 0; i < kMaxSlots; ++i)
    if (i != current_ && i != loading_slot_ && !(keep && keep[i])) return i;
  return -1;
}

int World::take_slot(int map_id, const bool* keep) {
  size_t need = source_->map_bytes(map_id);
  if (!need) need = mem_bytes_ / kMaxSlots;
  need = (need + 15) & ~size_t{15};
  for (;;) {
    const int idx = pick_slot(keep);
    if (idx < 0) return -1;
    if (slots_[idx].used) {  // no free slot: this map goes
      slots_[idx].used = false;
      continue;
    }
    // The smallest gap that fits, between the maps in use.
    const auto held = [this](int i) { return slots_[i].used || i == loading_slot_; };
    size_t best = SIZE_MAX, best_at = 0;
    for (int g = -1; g < kMaxSlots; ++g) {
      if (g >= 0 && !held(g)) continue;
      const size_t at = g < 0 ? 0 : room_[g].at + room_[g].size;
      size_t end = mem_bytes_;
      for (int i = 0; i < kMaxSlots; ++i)
        if (i != g && held(i) && room_[i].at >= at && room_[i].at < end) end = room_[i].at;
      if (end - at >= need && end - at < best) {
        best = end - at;
        best_at = at;
      }
    }
    if (best != SIZE_MAX) {
      room_[idx] = Room{best_at, need};
      slots_[idx].arena = Arena(mem_ + best_at, need);
      return idx;
    }
    int drop = -1;
    for (int i = 0; i < kMaxSlots && drop < 0; ++i)
      if (slots_[i].used && i != current_ && !(keep && keep[i])) drop = i;
    if (drop < 0) return -1;
    slots_[drop].used = false;
  }
}

int World::load_slot(int map_id, const bool* keep) {
  const int idx = take_slot(map_id, keep);
  if (idx < 0) return -1;
  MapSlot& s = slots_[idx];
  const Blob b = source_->read_map(map_id, s.arena);
  if (!b) return -1;
  return finish_slot(idx, map_id, b, false) ? idx : -1;
}

bool World::finish_slot(int idx, int map_id, Blob b, bool crc_checked) {
  MapSlot& s = slots_[idx];
  s.used = false;
  if (s.pack.open(b.data, b.size, PackKind::Map, !crc_checked) != PackError::None ||
      s.map.load(s.pack, terrain_) != MapError::None || !s.chars.load(s.pack) ||
      !s.events.load(s.pack, s.map.tile_count(), s.chars.sheet_count())) {
    set_status("map_%03d.pak is invalid", map_id);
    return false;
  }
  s.ev = s.arena.alloc_array<EventState>(static_cast<size_t>(s.events.count() > 0 ? s.events.count() : 1));
  if (!s.ev) {
    set_status("map %03d: slot memory full", map_id);
    return false;
  }
  for (int i = 0; i < s.events.count(); ++i) {
    const EventInfo e = s.events.event(i);
    s.ev[i] = EventState{};
    s.ev[i].x = e.x;
    s.ev[i].y = e.y;
    s.ev[i].real_x = e.x * kSub;
    s.ev[i].real_y = e.y * kSub;
  }
  s.map_id = map_id;
  hide_followers_at_home(s);
  s.ox = s.oy = 0;
  s.used = true;
  s.generation = ++generation_;
  s.backdrop = Backdrop{};
  stop_parallels(idx);
  refresh_pages(s);
  return true;
}

bool World::neighbour_offset(int map_id, int* dx, int* dy) const {
  if (current_ < 0) return false;
  const MapData& m = slots_[current_].map;
  for (int c = 0; c < m.connection_count(); ++c) {
    const Connection k = m.connection(c);
    if (k.map_id != map_id) continue;
    *dx = k.dx;
    *dy = k.dy;
    return true;
  }
  return false;
}

void World::cancel_loads() {
  queue_n_ = 0;
  if (loading_slot_ < 0) return;
  source_->wait();
  Blob b;
  bool checked;
  while (source_->poll(&b, &checked) == PackSource::Poll::Pending) source_->wait();
  slots_[loading_slot_].used = false;
  loading_slot_ = -1;
}

void World::pump_loads() {
  // Loops so that a source that completes reads immediately (host tests, the
  // default PackSource) finishes every queued neighbour in one call.
  for (int guard = 0; guard < 2 * kMaxQueue + 2; ++guard) {
    if (loading_slot_ >= 0) {
      Blob b;
      bool checked = false;
      const PackSource::Poll r = source_->poll(&b, &checked);
      if (r == PackSource::Poll::Pending) return;
      const int idx = loading_slot_;
      loading_slot_ = -1;
      int dx, dy;
      if (r == PackSource::Poll::Idle || !neighbour_offset(loading_map_, &dx, &dy)) {
        // Nothing arrived, or the player moved on while it loaded: drop it.
      } else if (r == PackSource::Poll::Done && finish_slot(idx, loading_map_, b, checked)) {
        slots_[idx].ox = dx;
        slots_[idx].oy = dy;
      } else {
        std::printf("world: neighbour map %03d not available\n", loading_map_);
        if (failed_n_ < kMaxQueue) failed_[failed_n_++] = loading_map_;
      }
    }
    if (queue_n_ == 0) return;
    const int map_id = queue_[0];
    for (int i = 1; i < queue_n_; ++i) queue_[i - 1] = queue_[i];
    --queue_n_;
    int dx, dy;
    if (!neighbour_offset(map_id, &dx, &dy)) continue;
    bool keep[kMaxSlots] = {};
    for (int i = 0; i < kMaxSlots; ++i)
      keep[i] = slots_[i].used && (i == current_ || neighbour_offset(slots_[i].map_id, &dx, &dy));
    int idx = take_slot(map_id, keep);
    if (idx < 0 && !repacked_) {
      // The free memory is in pieces: load the other neighbours again, behind this one.
      repacked_ = true;
      for (int i = 0; i < kMaxSlots; ++i) {
        if (!slots_[i].used || i == current_) continue;
        slots_[i].used = false;
        if (queue_n_ < kMaxQueue) queue_[queue_n_++] = slots_[i].map_id;
      }
      idx = take_slot(map_id, nullptr);
    }
    if (idx < 0) {
      std::printf("world: no room for neighbour map %03d\n", map_id);
      if (failed_n_ < kMaxQueue) failed_[failed_n_++] = map_id;
      continue;
    }
    MapSlot& s = slots_[idx];
    loading_slot_ = idx;
    loading_map_ = map_id;
    source_->begin_read(map_id, s.arena);
  }
}

void World::refresh_if_needed() {
  if (gs_->revision() == gs_revision_) return;
  gs_revision_ = gs_->revision();
  for (MapSlot& s : slots_)
    if (s.used) refresh_pages(s);
}

void World::refresh_pages(MapSlot& s) {
  for (int i = 0; i < s.events.count(); ++i) {
    const int np = s.ev[i].erased ? -1 : s.events.active_page(i, s.map_id, *gs_, this);
    if (np != s.ev[i].page) setup_page(s, i, np);
  }
}

bool World::set_current_map(int map_id) {
  cancel_loads();
  failed_n_ = 0;
  int idx = -1;
  for (int i = 0; i < kMaxSlots; ++i)
    if (slots_[i].used && slots_[i].map_id == map_id) idx = i;
  if (idx < 0) idx = load_slot(map_id, nullptr);
  if (idx < 0) return false;
  current_ = idx;
  slots_[idx].ox = slots_[idx].oy = 0;
  if (last_map_ && last_map_ != map_id) gs_->strength_used = gs_->black_flute = gs_->white_flute = false;
  if (last_map_ != map_id) cancel_radar();
  last_map_ = map_id;
  gs_->map_id = map_id;
  update_place();
  // Events.onMapChange: force cycling or walking.
  if (slots_[idx].map.always_bike()) gs_->bicycle = true;
  else if (!slots_[idx].map.can_bike()) gs_->bicycle = false;
  refresh_neighbours();
  return true;
}

void World::refresh_neighbours() {
  bool keep[kMaxSlots] = {};
  keep[current_] = true;
  const MapData& m = slots_[current_].map;
  queue_n_ = 0;
  repacked_ = false;
  for (int c = 0; c < m.connection_count(); ++c) {
    const Connection k = m.connection(c);
    bool found = false;
    for (int i = 0; i < kMaxSlots; ++i) {
      if (i == current_ || !slots_[i].used || slots_[i].map_id != k.map_id) continue;
      keep[i] = true;
      found = true;
      slots_[i].ox = k.dx;
      slots_[i].oy = k.dy;
    }
    if (found || (loading_slot_ >= 0 && loading_map_ == k.map_id)) continue;
    bool failed = false;
    for (int f = 0; f < failed_n_; ++f) failed |= failed_[f] == k.map_id;
    if (!failed && queue_n_ < kMaxQueue) queue_[queue_n_++] = k.map_id;
  }
  for (int i = 0; i < kMaxSlots; ++i)
    if (!keep[i] && i != loading_slot_) slots_[i].used = false;
  pump_loads();
}

void World::rebase_onto(int idx) {
  fx_.away = false;
  fx_.scroll_left = 0;
  const int ox = slots_[idx].ox, oy = slots_[idx].oy;
  player_.x -= ox;
  player_.y -= oy;
  player_.real_x -= ox * kSub;
  player_.real_y -= oy * kSub;
  for (FollowerWalk& w : walks_) {
    w.x -= ox;
    w.y -= oy;
    w.real_x -= ox * kSub;
    w.real_y -= oy * kSub;
  }
  for (MapSlot& s : slots_) {
    s.ox -= ox;
    s.oy -= oy;
  }
  current_ = idx;
  failed_n_ = 0;
  refresh_neighbours();
}

bool World::locate(int x, int y, int* slot, int* lx, int* ly) const {
  if (current_ < 0) return false;
  if (slots_[current_].map.valid(x, y)) {
    *slot = current_;
    *lx = x;
    *ly = y;
    return true;
  }
  for (int i = 0; i < kMaxSlots; ++i) {
    const MapSlot& s = slots_[i];
    if (i == current_ || !s.used || !s.map.valid(x - s.ox, y - s.oy)) continue;
    *slot = i;
    *lx = x - s.ox;
    *ly = y - s.oy;
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Passability

bool World::tile_passable(const MapSlot& s, int lx, int ly, int d, const PassState& pass, int self) const {
  if (!s.map.valid(lx, ly)) return false;
  const uint8_t bit = d >= 2 ? static_cast<uint8_t>((1 << (d / 2 - 1)) & 0x0f) : 0;
  // Events with tile graphics act as tiles (Game_Map#passable?).
  for (int i = 0; i < s.events.count(); ++i) {
    const EventState& e = s.ev[i];
    if (i == self || e.page < 0 || e.x != lx || e.y != ly) continue;
    const EventPage p = s.events.page(e.page);
    if (p.tile == 0xFFFF || (e.flags & kPageThrough)) continue;
    const TileInfo t = s.map.tile(p.tile);
    if (terrain_ && (terrain_->get(t.terrain) & kIgnorePassability)) continue;
    if ((t.passage & bit) != 0 || (t.passage & 0x0f) == 0x0f) return false;
    if (t.priority == 0) return true;
  }
  return s.map.player_passable(lx, ly, d, pass);
}

namespace {
bool event_blocks_player(const MapSlot& s, int lx, int ly) {
  for (int i = 0; i < s.events.count(); ++i) {
    const EventState& e = s.ev[i];
    if (e.page < 0 || e.x != lx || e.y != ly) continue;
    if (!(e.flags & kPageThrough) && e.has_graphic()) return true;
  }
  return false;
}
}  // namespace

bool World::passable_from_edge(int x, int y) const {
  int si, lx, ly;
  if (!locate(x, y, &si, &lx, &ly)) return false;
  const MapSlot& s = slots_[si];
  return tile_passable(s, lx, ly, 0) && !event_blocks_player(s, lx, ly);
}

bool World::player_can_pass(int x, int y, int d) const {
  if (current_ < 0) return false;
  if (gs_->switch_on(815)) return false;  // SWITCH_LOCK_PLAYER_MOVEMENT: turning only
  const MapSlot& cur = slots_[current_];
  const int nx = x + dir_dx(d), ny = y + dir_dy(d);
  if (player_.through) {
    int si, lx, ly;
    return locate(nx, ny, &si, &lx, &ly);
  }
  if (!cur.map.valid(nx, ny)) return passable_from_edge(nx, ny);
  if (!tile_passable(cur, x, y, d)) return false;
  if (!tile_passable(cur, nx, ny, 10 - d)) return false;
  return !event_blocks_player(cur, nx, ny);
}

namespace {
// Packs of converter version 36 and older also mark the "OutdoorLight" of a
// lamp post as a door. Those run in parallel or have one empty page.
bool lamp_post(const EventTable& events, int e) {
  const EventInfo info = events.event(e);
  for (int i = 0; i < info.page_count; ++i)
    if (events.page(info.first_page + i).trigger == kParallel) return true;
  if (info.page_count != 1) return false;
  const EventPage p = events.page(info.first_page);
  return p.trigger == kActionButton && p.tile == 0xFFFF && !(p.flags & kPageNamedGraphic);
}
}  // namespace

bool World::door_clip_y(int* out_px) const {
  // On a door event's tile (D-059) the door frame would hide the player
  // above the doorway, so the app clips the sprite at the tile's top edge.
  // Checks the tile the player is on and, mid-step, the one being left.
  if (current_ < 0) return false;
  const Player& p = player_;
  int tiles[2][2] = {{p.x, p.y}, {p.x, p.y}};
  int n = 1;
  if (p.moving()) {
    auto sign = [](int32_t v) { return v > 0 ? 1 : (v < 0 ? -1 : 0); };
    const int fx = p.x + sign(p.real_x - p.x * kSub), fy = p.y + sign(p.real_y - p.y * kSub);
    if (fx != p.x || fy != p.y) {
      tiles[1][0] = fx;
      tiles[1][1] = fy;
      n = 2;
    }
  }
  for (int i = 0; i < n; ++i) {
    int si, lx, ly;
    if (!locate(tiles[i][0], tiles[i][1], &si, &lx, &ly)) continue;
    const MapSlot& s = slots_[si];
    for (int e = 0; e < s.events.count(); ++e) {
      const EventState& ev = s.ev[e];
      if (ev.page < 0 || ev.erased || ev.x != lx || ev.y != ly || !(ev.flags & kPageDoor) || lamp_post(s.events, e)) continue;
      *out_px = tiles[i][1] * kTilePx;
      return true;
    }
  }
  return false;
}

int World::terrain_tag_at(int x, int y) const {
  int si, lx, ly;
  if (!locate(x, y, &si, &lx, &ly)) return 0;
  return slots_[si].map.terrain_tag_at(lx, ly, pass_);
}

void World::set_encounter_data(const PackRecord& enct, const PackRecord& encm) {
  encounters_.load(enct, mons_, encm);
  encounters_.modify_self = encounters_.swap_self = this;
  encounters_.modify = [](void* self, int type, WildEncounter* e) {
    auto* w = static_cast<World*>(self);
    return w->radar_encounter(type, e) || w->meet_roamer(type, e);
  };
  encounters_.rng.state = rng_ | 1;
  enc_map_ = -1;
}

void World::step_encounter() {
  if (main_.running() || transferring() || current_ < 0) return;
  const EncounterContext c = encounter_context();
  WildEncounter e;
  if (encounters_.on_step_taken(c, &e)) {
    add_second_wild(encounters_.encounter_type(c), c, &e);
    wild_ = e;
    wild_pending_ = true;
  }
}

// 007_Overworld_DayCare.rb: each step is worth 1 EXP to a Pokémon left there;
// a new move replaces its oldest one (Pokemon#learn_move).
void World::step_daycare() {
  if (!mons_) return;
  GameState& gs = *gs_;
  if (gs.daycare[0].mon.exists() && gs.daycare[1].mon.exists() && !gs.daycare_egg && ++gs.daycare_steps >= 256) {
    gs.daycare_steps = 0;
    const int chance = mon::egg_chance(mon::breeding_compat(*mons_, gs.daycare[0].mon, gs.daycare[1].mon),
                                       gs.item_quantity(symbol_hash("OVALCHARM")) > 0);
    gs.daycare_egg = gs.mon_rng.below(100) < chance;
  }
  for (GameState::DayCareSlot& slot : gs_->daycare) {
    mon::Pokemon& p = slot.mon;
    mon::Species s;
    if (!p.exists() || !mon::compose(*mons_, p.body, p.head, &s)) continue;
    if (p.exp >= mons_->min_exp(s.growth, mons_->max_level())) continue;
    ++p.exp;
    const int level = mons_->level_for_exp(s.growth, p.exp);
    if (level == p.level) continue;
    p.level = static_cast<uint8_t>(level);
    mon::calc_stats(*mons_, s, &p);
    for (int i = 0; i < mon::learnset_size(s); ++i) {
      const mon::LevelMove lm = mon::learnset_move(s, i);
      if (lm.level != level) continue;
      int n = 0;
      bool known = false;
      for (; n < mon::kMaxMoves && p.moves[n] != mon::kNone16; ++n) known |= p.moves[n] == lm.move;
      if (known) continue;
      if (n == mon::kMaxMoves) {
        mon::add_learned_move(&p, p.moves[0]);
        for (n = 0; n + 1 < mon::kMaxMoves; ++n) {
          p.moves[n] = p.moves[n + 1];
          p.pp[n] = p.pp[n + 1];
          p.pp_ups[n] = p.pp_ups[n + 1];
        }
      }
      mon::MoveInfo mi;
      p.moves[n] = lm.move;
      p.pp[n] = mons_->move(lm.move, &mi) ? mi.pp : 0;
      p.pp_ups[n] = 0;
    }
  }
}

// Autosave "every x steps". The game counts all steps ever taken; here it is
// the steps since the last save.
void World::step_autosave() {
  GameState& gs = *gs_;
  ++gs.steps_since_save;
  const int every = gs.variable(GameState::kVarAutosaveSteps);
  if (gs.autosave_on() && gs.switch_on(GameState::kSwitchAutosaveSteps) && every > 0 && gs.steps_since_save >= every)
    gs.autosave_due = true;
}

// 001_Overworld.rb, "Poison party Pokémon": 1 HP every fourth step, down to
// the last one, where the poison fades. Not on easy.
void World::step_poison() {
  GameState& gs = *gs_;
  if (!mons_ || gs.difficulty() == GameState::kEasy || msg_.active || main_.running() || transferring()) return;
  if (++poison_steps_ % 4 != 0) return;
  bool flashed = false;
  for (int i = 0; i < gs.party.count; ++i) {
    mon::Pokemon& p = gs.party.mons[i];
    if (p.egg() || p.hp == 0 || p.status != mon::Status::Poison ||
        mons_->ability_hash(p.ability) == symbol_hash("IMMUNITY"))
      continue;
    if (!flashed) start_flash(163, 73, 164, 128, 8);
    flashed = true;
    if (p.hp > 1) --p.hp;
    if (p.hp > 1) continue;
    p.status = mon::Status::None;
    p.status_count = 0;
    char text[128];
    std::snprintf(text, sizeof text, "%s survived the poisoning.\nThe poison faded away!", mon_name(p));
    say(text);
    break;  // one at a time; the next one is due with the next message
  }
  if (flashed) gs.touch();
}

constexpr int kVarHiddenMap = 226, kVarEggsHatched = 298;

// 003_UI_EggHatching.rb: each step brings every egg closer to hatching, faster
// in the breeder's clothes and next to a Flame Body or Magma Armor.
void World::step_eggs() {
  if (!mons_ || game_pending_) return;
  GameState& gs = *gs_;
  int steps = gs.clothes == symbol_hash("PKMBreeder") ? 2 : 1;
  for (int i = 0; i < gs.party.count; ++i) {
    const mon::Pokemon& p = gs.party.mons[i];
    const uint32_t a = p.egg() ? 0 : mons_->ability_hash(p.ability);
    if (a != symbol_hash("FLAMEBODY") && a != symbol_hash("MAGMAARMOR")) continue;
    ++steps;
    break;
  }
  int ready = -1;
  for (int i = 0; i < gs.party.count; ++i) {
    mon::Pokemon& p = gs.party.mons[i];
    if (!p.egg()) continue;
    if (p.egg_steps <= steps) ready = ready < 0 ? i : ready;
    p.egg_steps = static_cast<uint16_t>(p.egg_steps > steps ? p.egg_steps - steps : 1);
  }
  // One at a time, and never in the middle of an event: another waits a step.
  if (ready < 0 || main_.running() || msg_.active || transferring() || player_.route.forcing) return;
  mon::Pokemon& p = gs.party.mons[ready];
  mon::hatch(*mons_, &p, gs.trainer_id, gs.map_id, gs.map_id == gs.variable(kVarHiddenMap), gs.mon_rng);
  p.memo.hatched = gs.real_time();
  const uint32_t species = p.species_id(mons_->nb_pokemon());
  game_req_ = GameRequest{};
  game_req_.kind = GameRequest::Kind::Hatch;
  game_req_.slot = ready;
  game_req_.new_species = !gs.dex_owned(species);
  gs.set_dex_seen(species);
  gs.set_dex_owned(species);
  gs.set_variable(kVarEggsHatched, gs.variable(kVarEggsHatched) + 1);
  game_pending_ = true;
  game_taken_ = false;
  game_owner_ = nullptr;
  gs.touch();
}

// pathFindingGetDirection (Pathfinding.rb): the way an event at (x, y) should
// step to get to a goal direction, looking up to 4 tiles sideways for a gap.
int World::path_direction(int x, int y, int goal) const {
  auto free = [&](int tx, int ty) {
    for (int i = 0; i < gs_->follower_count; ++i)
      if (tx == walks_[i].x && ty == walks_[i].y) return false;
    return !(tx == player_.x && ty == player_.y) && player_can_pass(tx, ty, goal);
  };
  const int fx = dir_dx(goal), fy = dir_dy(goal);
  if (free(x + fx, y + fy)) return goal;
  for (int i = 1; i <= 4; ++i)
    for (int side = 1; side >= -1; side -= 2) {
      const int sx = fx ? 0 : side, sy = fx ? side : 0;
      if (free(x + fx + sx * i, y + fy + sy * i) && free(x + sx, y + sy))
        return sx > 0 ? kRight : sx < 0 ? kLeft : sy > 0 ? kDown : kUp;
    }
  return 0;
}

EncounterContext World::encounter_context() {
  const int map_id = slots_[current_].map_id;
  GameState& gs = *gs_;
  if (map_id != enc_map_ || encounters_.remix != gs.switch_on(kSwRemix)) {  // Events.onMapChange: PokemonEncounters#setup
    encounters_.remix = gs.switch_on(kSwRemix);
    encounters_.setup(map_id);
    enc_map_ = map_id;
  }
  encounters_.swap = nullptr;
  if (gs.switch_on(kSwWild))
    encounters_.swap = [](void* self, int type, int index, uint32_t species) {
      auto* w = static_cast<World*>(self);
      return w->randomizer_.wild_area() ? w->randomizer_.area(w->enc_map_, type, index, species)
                                        : w->randomizer_.mapped(species);
    };
  encounters_.fuse = !(gs.switch_on(kSwWild) && gs.switch_on(kSwFuseEverything));
  EncounterContext c;
  c.terrain_tag = terrain_tag_at(player_.x, player_.y);
  c.terrain_flags = terrain_at(player_.x, player_.y);
  c.hour = gs.hour;
  c.weather = gs.weather;
  c.surfing = gs.surfing;
  c.bicycle = gs.bicycle;
  c.shaking_grass = shaking_grass() != nullptr;
  c.repel = gs.repel > 0 && !gs.switch_on(798);  // SWITCH_USED_AN_INCENSE
  c.black_flute = gs.black_flute;
  c.white_flute = gs.white_flute;
  encounters_.force_fusion = gs.switch_on(828);
  c.able_count = gs.party.able_count();
  if (const int first = gs.party.first(); first >= 0) {
    const mon::Pokemon& lead = gs.party.mons[first];
    c.has_lead = true;
    c.lead_level = lead.level;
    c.lead_item = mons_ ? mons_->item_hash(lead.item) : 0;
    c.lead_ability = mons_ ? mons_->ability_hash(lead.ability) : 0;
  }
  return c;
}

uint32_t World::terrain_at(int x, int y) const {
  int si, lx, ly;
  if (!locate(x, y, &si, &lx, &ly)) return 0;
  return slots_[si].map.terrain_at(lx, ly, pass_);
}

bool World::over_trigger(const MapSlot& s, int ev) const {
  const EventState& e = s.ev[ev];
  if (e.has_graphic() && !(e.flags & kPageThrough)) return false;
  return tile_passable(s, e.x, e.y, 0);
}

// ---------------------------------------------------------------------------
// Public control

bool World::start(int map_id, int x, int y, int dir) {
  fade_state_ = Fade::None;
  if (!set_current_map(map_id)) {
    set_status("map %03d is not exported", map_id);
    return false;
  }
  clear_exits();
  slide_ = Slide::None;
  fx_.away = false;
  fx_.scroll_left = 0;
  for (MapAnim& a : anims_) a.id = 0;
  if (gs_->diving) slots_[current_].backdrop.caustics();
  player_ = Player{};
  player_.x = x;
  player_.y = y;
  player_.real_x = x * kSub;
  player_.real_y = y * kSub;
  if (dir == kDown || dir == kLeft || dir == kRight || dir == kUp) player_.dir = dir;
  place_followers(true);
  return true;
}

// After a fall: the open tile nearest to where the player landed.
void World::land_on_open_tile() {
  const MapSlot& s = slots_[current_];
  for (int r = 0; r < 12; ++r)
    for (int dy = -r; dy <= r; ++dy)
      for (int dx = -r; dx <= r; ++dx) {
        const int x = player_.x + dx, y = player_.y + dy;
        if ((dx != -r && dx != r && dy != -r && dy != r) || !s.map.valid(x, y) || !tile_passable(s, x, y, 0)) continue;
        player_.x = x;
        player_.y = y;
        player_.real_x = x * kSub;
        player_.real_y = y * kSub;
        return;
      }
}

void World::transfer(int map_id, int x, int y, int dir, bool fade) {
  if (fade_state_ != Fade::None) return;
  pending_fade_ = fade;
  pending_map_ = map_id;
  pending_x_ = x;
  pending_y_ = y;
  pending_dir_ = dir;
  fade_state_ = Fade::Out;
  fade_t_ = 0;
}

uint8_t World::fade_alpha() const {
  switch (fade_state_) {
    case Fade::Out: return static_cast<uint8_t>(255 * fade_t_ / kFadeFrames);
    case Fade::In: return static_cast<uint8_t>(255 - 255 * fade_t_ / kFadeFrames);
    default: return 0;
  }
}

void World::camera(int view_w, int view_h, int* cam_x, int* cam_y) const {
  // Game_Player#center: the player's tile sits at (view/2 - tile/2).
  int cx = player_.px() - (view_w / 2 - kTilePx / 2);
  int cy = player_.py() - (view_h / 2 - kTilePx / 2);
  if (fx_.away) {
    cx = fx_.x / ScreenFx::kUnit + (kPcViewW - view_w) / 2;
    cy = fx_.y / ScreenFx::kUnit + (kPcViewH - view_h) / 2;
  }
  if (const MapSlot* c = current(); c && c->map.snap_edges()) {
    const int max_x = c->map.width() * kTilePx - view_w;
    const int max_y = c->map.height() * kTilePx - view_h;
    cx = max_x < 0 ? 0 : clampi(cx, 0, max_x);
    cy = max_y < 0 ? 0 : clampi(cy, 0, max_y);
  }
  *cam_x = cx;
  *cam_y = cy;
}

// ---------------------------------------------------------------------------
// Frame update (Scene_Map#update: events and interpreters, then the player)

void World::update(const PlayerInput& in) {
  ++frame_;
  input_ = in;
  if (current_ < 0) return;
  if (timer_ > 0) --timer_;
  pass_.surfing = gs_->surfing;
  pass_.bicycle = gs_->bicycle;
  pass_.bridge = gs_->bridge;
  pump_loads();
  refresh_if_needed();
  if (gs_->safari_map && fade_state_ == Fade::None && !in_safari()) end_safari();
  check_map_change();
  advance_tone();
  update_place();
  gs_->pictures.update();
  update_anims();
  for (MapSlot& s : slots_)
    if (s.used) s.backdrop.update();
  if (fade_state_ != Fade::None) {
    const int frames = pending_fade_ ? kFadeFrames : 0;
    if (++fade_t_ >= frames) {
      if (fade_state_ == Fade::Out) {
        const Player keep = player_;
        gs_->surfing = pending_surf_;  // pbCancelVehicles
        gs_->diving = pending_dive_;
        surf_jump_ = pending_surf_ = pending_dive_ = false;
        if (start(pending_map_, pending_x_, pending_y_, pending_dir_ ? pending_dir_ : keep.dir)) {
          player_.lastdir = keep.lastdir;
          player_.lastdir_frame = keep.lastdir_frame;
          player_.through = keep.through;
          player_.transparent = keep.transparent;
          player_.opacity = keep.opacity;
          player_.route_speed = keep.route_speed;
          player_.route = keep.route;
          if (pending_land_) land_on_open_tile();
          place_followers(false);
          arrived_ = true;
          arrived_x_ = player_.x;
          arrived_y_ = player_.y;
        } else {
          player_ = keep;
          set_current_map(slots_[current_].map_id);
        }
        // The event that started the transfer no longer exists here
        // (Interpreter#update forgets @event_id off its map).
        int si, ei;
        if (main_.running() && !find_event(main_.map_id(), main_.event_id(), &si, &ei)) main_.forget_event();
        pending_land_ = false;
        fade_state_ = frames ? Fade::In : Fade::None;
        fade_t_ = 0;
      } else {
        fade_state_ = Fade::None;
      }
    }
    for (int i = 0; i < kMaxSlots; ++i)
      if (slots_[i].used)
        for (int e = 0; e < slots_[i].events.count(); ++e) update_event(i, e);
    update_exits();
    update_followers();
    return;
  }

  update_interpreters();
  if (fade_state_ != Fade::None) return;  // an event started a transfer

  Player& p = player_;
  p.moved_last = p.moved_this;
  // At 60 fps running is 7.5 frames per tile; carrying the distance left over
  // at the end of a step into the next one keeps the game's 40 fps timing
  // (walking 250 ms, running 125 ms per tile) exact.
  const int carry = p.carry;
  p.carry = 0;
  step_started_ = false;
  if (fish_ != Fish::None) update_fishing(in.action);
  const bool busy = main_.running() || msg_.active || fish_ != Fish::None;
  if (p.route.wait > 0) {
    --p.route.wait;
  } else if (p.route.forcing) {
    if (!p.moving()) run_route(current_, -1);
  } else if (!busy) {
    if (slide_ != Slide::None && !p.moving()) continue_slide();
    if (slide_ == Slide::None) update_command(in);
  }
  if (p.moving()) {
    update_move(step_started_ && !p.jumping ? carry : 0);
  } else {
    p.moved_this = false;
  }
  update_pattern();
  // Run sheet (Game_Player#character_name).
  const bool can_run = in.run && !p.jumping && !(terrain_at(p.x, p.y) & kMustWalk) && !p.route.forcing && !busy && slide_ == Slide::None &&
                       !gs_->surfing && !gs_->diving && !gs_->bicycle;
  const bool now_moving = p.moving();
  p.running = can_run && (now_moving || p.was_moving) && in.dir != 0;
  p.was_moving = now_moving;
  update_bush_depth();
  for (int i = 0; i < kMaxSlots; ++i)
    if (slots_[i].used)
      for (int e = 0; e < slots_[i].events.count(); ++e) update_event(i, e);
  update_exits();
  update_followers();
  update_view();

  // Game_Player#update_event_triggering: only while no event is running.
  // Touch triggers fire after forced steps too (a stair transfer can leave the
  // player walking a route onto the next stair); only pbOnStepTaken's wild
  // battles wait for the route to end.
  if (!p.moving() && p.moved_this && !transferring()) {
    step_effects(current_, p.x, p.y, true);
    if (ledge_hop_) animate_tile(kAnimDust, current_, p.x, p.y, 1);
    ledge_hop_ = false;
  }
  if (main_.running() || msg_.active || transferring() || fish_ != Fish::None) return;
  if (!p.moving() && p.moved_this) {
    if (slide_ == Slide::Fall && (terrain_at(p.x, p.y) & (kWaterfall | kWaterfallCrest))) return;
    step_sound();
    turn_followers();
    if (surf_jump_) {
      surf_jump_ = false;
      if (surf_ending_) {  // on land again
        gs_->surfing = pass_.surfing = false;
        gs_->touch();
        push_audio(AudioCmd{AudioCmd::Kind::MapBgm});
      }
    }
    // pbOnStepTaken: a step that triggered no event may start a wild battle.
    // pbCheckEventTriggerFromDistance (trainers that see the player), then
    // check_event_trigger_here.
    bool triggered = check_trigger_from_distance();
    triggered |= check_event_trigger_here(trig_bit(kPlayerTouch) | trig_bit(kEventTouch));
    step_daycare();
    step_eggs();
    step_hidden_map();
    if (slide_ == Slide::None && !p.route.forcing) begin_slide();
    if (game_pending_) return;
    if (!p.route.forcing) update_repel();
    if (step_safari()) return;
    step_radar();
    step_autosave();
    if (!p.route.forcing) step_poison();
    if (!triggered && !p.route.forcing && !msg_.active) step_encounter();
  }
  if (p.route.forcing) return;
  if (in.action && !main_.running()) {
    // Game_Player#check_event_trigger_there / here for the action button.
    int fx = p.x + dir_dx(p.dir), fy = p.y + dir_dy(p.dir);
    MapSlot& s = slots_[current_];
    bool started = talk_to_follower();
    for (int pass = 0; pass < 2 && !started; ++pass) {
      if (pass == 1) {
        // No event in front: across a counter, one tile further.
        if (!s.map.counter(fx, fy)) break;
        fx += dir_dx(p.dir);
        fy += dir_dy(p.dir);
      }
      for (int i = 0; i < s.events.count() && !main_.running(); ++i) {
        const EventState& e = s.ev[i];
        if (e.page < 0 || e.jumping) continue;
        const bool here = pass == 0 && e.x == p.x && e.y == p.y && over_trigger(s, i);
        const bool there = e.x == fx && e.y == fy && !over_trigger(s, i);
        const uint8_t t = s.events.page(e.page).trigger;
        if (there && (t == kActionButton || t == kPlayerTouch || t == kEventTouch)) {
          start_event(s, i, true);
          started = true;
        } else if (here && t == kActionButton) {
          start_event(s, i, true);
        }
      }
    }
    if (!started && !main_.running() && !p.moving()) field_action();
  }
}

void World::update_command(const PlayerInput& in) {
  Player& p = player_;
  if (p.moving()) return;
  // Game_Player#update_command: speed is chosen between steps.
  const bool can_run = in.run && !gs_->diving && !(terrain_at(p.x, p.y) & kMustWalk);
  const bool must_walk = (terrain_at(p.x, p.y) & kMustWalk) != 0;
  p.speed = gs_->bicycle ? (must_walk ? kWalkSpeed : kBikeSpeed) : can_run || gs_->surfing ? kRunSpeed : kWalkSpeed;
  // Game_Player#update_command_new (Input.dir4 with the 1/20 s hold delay).
  const int dir = in.dir;
  if (p.moved_last || (dir > 0 && dir == p.lastdir && frame_ - p.lastdir_frame > 3)) {
    if (dir) move_generic(dir);
  } else if (dir != p.lastdir && dir) {
    p.dir = dir;
  }
  if (dir != p.lastdir) p.lastdir_frame = frame_;
  p.lastdir = dir;
}

void World::move_generic(int dir) {
  Player& p = player_;
  p.dir = dir;
  if (player_can_pass(p.x, p.y, dir)) {
    if (try_ledge(dir) || try_end_surf(dir)) return;
    begin_step(dir_dx(dir), dir_dy(dir));
  } else {
    check_event_trigger_touch(dir);
  }
}

bool World::try_ledge(int dir) {
  // pbLedge: facing a ledge tile jumps two tiles if the landing spot is free.
  Player& p = player_;
  const int dx = dir_dx(dir), dy = dir_dy(dir);
  if (!(terrain_at(p.x + dx, p.y + dy) & kLedge)) return false;
  if (!player_can_pass(p.x + 2 * dx, p.y + 2 * dy, 0)) return true;
  p.x += 2 * dx;
  p.y += 2 * dy;
  p.jumping = true;
  p.jump_peak_px = 2 * kTilePx * 3 / 8;
  p.jump_distance = 2 * kSub;
  p.jump_left = 1;
  after_rebase_if_needed();
  follow();
  ledge_hop_ = true;
  return true;
}

void World::begin_step(int dx, int dy) {
  step_started_ = true;
  player_.x += dx;
  player_.y += dy;
  after_rebase_if_needed();
  follow();
}

void World::after_rebase_if_needed() {
  int si, lx, ly;
  if (slots_[current_].map.valid(player_.x, player_.y)) return;
  if (locate(player_.x, player_.y, &si, &lx, &ly) && si != current_) rebase_onto(si);
}

void World::update_move(int extra) {
  Player& p = player_;
  const int dist = (p.jumping ? kWalkSpeed : p.speed) + extra;
  const int32_t dx = p.x * kSub, dy = p.y * kSub;
  const int32_t rx0 = p.real_x, ry0 = p.real_y;
  p.real_x = p.real_x < dx ? (p.real_x + dist > dx ? dx : p.real_x + dist)
                           : (p.real_x - dist < dx ? dx : p.real_x - dist);
  p.real_y = p.real_y < dy ? (p.real_y + dist > dy ? dy : p.real_y + dist)
                           : (p.real_y - dist < dy ? dy : p.real_y - dist);
  if (p.jumping) {
    const int lx = absi(dx - p.real_x), ly = absi(dy - p.real_y);
    p.jump_left = lx > ly ? lx : ly;
    if (p.jump_left == 0) p.jumping = false;
  } else if (!p.moving()) {
    const int mx = absi(p.real_x - rx0), my = absi(p.real_y - ry0);
    p.carry = dist - (mx > my ? mx : my);
  }
  p.anime_acc += 2 * dist;
  p.moved_this = true;
}

void World::update_pattern() {
  // Game_Character#update_pattern for a walk-animated, non-step-animated character.
  Player& p = player_;
  if (gs_->surfing || gs_->diving) {
    p.pattern = surf_pattern();
    return;
  }
  if (slide_ != Slide::None) {  // walk_anime is off on ice
    p.pattern = 0;
    p.anime_acc = 0;
    return;
  }
  if (p.moved_last && !p.moved_this) {
    p.pattern = 0;
    p.anime_acc = 0;
    return;
  }
  if (!p.moved_last && p.moved_this) {
    p.pattern = (p.pattern + 1) % 4;
    p.anime_acc = 0;
    return;
  }
  if (p.anime_acc >= kSub) {
    p.pattern = (p.pattern + 1) % 4;
    p.anime_acc -= kSub;
  }
}

void World::update_bush_depth() {
  // Game_Character#calculate_bush_depth, in 16 px units (12 -> 6, 32 -> 16).
  Player& p = player_;
  p.bush_depth_px = 0;
  if (p.jumping) return;
  int si, lx, ly, bi, bx, by;
  if (!locate(p.x, p.y, &si, &lx, &ly)) return;
  const int xb = p.x - dir_dx(p.dir), yb = p.y - dir_dy(p.dir);
  const bool behind_deep = locate(xb, yb, &bi, &bx, &by) && slots_[bi].map.deep_bush(bx, by, pass_);
  if (slots_[si].map.deep_bush(lx, ly, pass_) && behind_deep) {
    p.bush_depth_px = kTilePx;
  } else if (!p.moving() && slots_[si].map.bush(lx, ly, pass_)) {
    p.bush_depth_px = 6;
  }
}

bool World::check_event_trigger_here(uint8_t triggers) {
  MapSlot& s = slots_[current_];
  bool any = false;
  for (int i = 0; i < s.events.count() && !transferring() && !main_.running(); ++i) {
    const EventState& e = s.ev[i];
    if (e.page < 0 || e.jumping || e.x != player_.x || e.y != player_.y) continue;
    if (!(triggers & trig_bit(s.events.page(e.page).trigger))) continue;
    if (!over_trigger(s, i)) continue;
    start_event(s, i, true);
    any = true;
  }
  return any;
}

bool World::check_event_trigger_touch(int dir) {
  if (main_.running()) return false;
  MapSlot& s = slots_[current_];
  const int fx = player_.x + dir_dx(dir), fy = player_.y + dir_dy(dir);
  bool any = false;
  for (int i = 0; i < s.events.count() && !transferring() && !main_.running(); ++i) {
    const EventState& e = s.ev[i];
    if (e.page < 0 || e.jumping || e.x != fx || e.y != fy) continue;
    const uint8_t t = s.events.page(e.page).trigger;
    if (t != kPlayerTouch && t != kEventTouch) continue;
    if (over_trigger(s, i)) continue;
    start_event(s, i, true);
    any = true;
  }
  return any;
}

}  // namespace pif::world
