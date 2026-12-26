#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "core/bytes.h"
#include "convert/pack_writer.h"
#include "map_builder.h"
#include "script_builder.h"
#include "test.h"
#include "world/minigames.h"
#include "world/world.h"

using namespace pif::world;
using pif::test::TestEvent;
using pif::test::TestMap;
using pif::test::TestPage;
using pif::test::TestTile;
using pif::test::ScriptAsm;
using Op = pif::world::Op;

namespace {

class MemSource : public PackSource {
 public:
  std::map<int, std::vector<uint8_t>> packs;
  int reads = 0;
  Blob read_map(int id, pif::Arena& arena) override {
    auto it = packs.find(id);
    if (it == packs.end()) return {};
    ++reads;
    void* p = arena.alloc(it->second.size());
    if (!p) return {};
    std::memcpy(p, it->second.data(), it->second.size());
    return Blob{static_cast<const uint8_t*>(p), it->second.size()};
  }
};

// Like MemSource, but background reads finish only after `delay` polls.
class SlowSource : public MemSource {
 public:
  int delay = 10;
  int left = 0;
  Blob pending;
  bool busy = false;
  void begin_read(int id, pif::Arena& arena) override {
    pending = read_map(id, arena);
    busy = true;
    left = delay;
  }
  Poll poll(Blob* out, bool* checked) override {
    *checked = false;
    if (!busy) return Poll::Idle;
    if (left-- > 0) return Poll::Pending;
    busy = false;
    if (!pending) return Poll::Failed;
    *out = pending;
    return Poll::Done;
  }
  void wait() override { left = 0; }
};

constexpr size_t kSlotBytes = 256 * 1024;

template <typename Source = MemSource>
struct HarnessT {
  Source src;
  TerrainTable terrain;
  std::unique_ptr<GameState> gs{new GameState()};
  std::vector<uint8_t> mem = std::vector<uint8_t>(World::kMaxSlots * kSlotBytes + 16);
  World world;

  HarnessT() {
    terrain.flags[1] = kLedge;
    terrain.flags[2] = kMustWalk;
  }
  void add(const TestMap& m) { src.packs[m.id] = m.build(); }
  bool init() {
    auto* aligned = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(mem.data()) + 15) & ~uintptr_t(15));
    return world.init(aligned, World::kMaxSlots * kSlotBytes, &src, &terrain, gs.get());
  }
  // Runs n frames with the given input.
  void run(int n, int dir, bool b = false) {
    PlayerInput in;
    in.dir = dir;
    in.run = b;
    for (int i = 0; i < n; ++i) world.update(in);
  }
  void press_a() {
    PlayerInput in;
    in.action = true;
    world.update(in);
  }
  // Holds dir until the player starts a step; returns frames taken.
  int hold_until_moving(int dir, bool b = false) {
    PlayerInput in;
    in.dir = dir;
    in.run = b;
    int n = 0;
    while (n < 100 && !world.player().moving()) {
      world.update(in);
      ++n;
    }
    return n;
  }
  // Holds dir until the player has left the tile and arrived on the next one.
  int frames_to_step(int dir, bool b = false) {
    const int x0 = world.player().x, y0 = world.player().y;
    int n = 0;
    PlayerInput in;
    in.dir = dir;
    in.run = b;
    while (n < 200) {
      world.update(in);
      ++n;
      const Player& p = world.player();
      if ((p.x != x0 || p.y != y0) && !p.moving()) break;
    }
    return n;
  }
};

using Harness = HarnessT<>;

}  // namespace

PIF_TEST(day_tone_follows_the_clock) {
  PIF_EXPECT_EQ(pif::world::day_tone(12 * 60, false).none(), true);
  const pif::world::DayTone night = pif::world::day_tone(23 * 60 + 30, false);
  PIF_EXPECT_EQ(int(night.r), -70);
  PIF_EXPECT_EQ(int(night.b), 15);
  PIF_EXPECT_EQ(int(night.gray), 55);
  const pif::world::DayTone dusk = pif::world::day_tone(17 * 60 + 30, false);  // halfway to 6 PM
  PIF_EXPECT_EQ(int(dusk.g), -15);
  PIF_EXPECT_EQ(int(pif::world::day_tone(12 * 60, true).g), -100);
}

PIF_TEST(world_tap_turns_hold_walks) {
  Harness h;
  h.add(TestMap(1, 6, 6));
  PIF_EXPECT_EQ(h.init(), true);
  PIF_EXPECT_EQ(h.world.start(1, 2, 2, kDown), true);
  // A 1-frame tap turns without moving.
  h.run(1, kRight);
  h.run(5, 0);
  PIF_EXPECT_EQ(h.world.player().dir, int(kRight));
  PIF_EXPECT_EQ(h.world.player().x, 2);
  // Holding moves after the 1/20 s delay; a step takes 15 frames at walking speed.
  h.run(4, kRight);
  PIF_EXPECT_EQ(h.world.player().x, 2);
  h.run(1, kRight);
  PIF_EXPECT_EQ(h.world.player().x, 3);
  PIF_EXPECT_EQ(h.world.player().moving(), true);
  h.run(13, kRight);
  PIF_EXPECT_EQ(h.world.player().moving(), true);
  h.run(1, 0);
  PIF_EXPECT_EQ(h.world.player().moving(), false);
  PIF_EXPECT_EQ(h.world.player().real_x, 3 * kSub);
}

PIF_TEST(world_walk_and_run_speeds_and_pattern) {
  Harness h;
  h.add(TestMap(1, 12, 3));
  h.init();
  h.world.start(1, 0, 1, kRight);
  h.hold_until_moving(kRight);
  // Continuous walking: no pause between steps; 15 frames per tile.
  const int32_t x0 = h.world.player().real_x;
  h.run(30, kRight);
  PIF_EXPECT_EQ(h.world.player().real_x - x0, 30 * kWalkSpeed);
  PIF_EXPECT_EQ(h.world.player().running, false);
  h.run(15, 0);
  PIF_EXPECT_EQ(h.world.player().pattern, 0);  // stopped: back to standing pattern
  // Running doubles the speed and switches to the run sheet.
  h.hold_until_moving(kRight, true);
  const int32_t x1 = h.world.player().real_x;
  // 7.5 frames per tile on average: 4 tiles in 30 frames.
  h.run(30, kRight, true);
  PIF_EXPECT_EQ(h.world.player().real_x - x1, 30 * kRunSpeed);
  PIF_EXPECT_EQ(h.world.player().running, true);
}

PIF_TEST(world_pattern_advances_twice_per_tile) {
  Harness h;
  h.add(TestMap(1, 12, 3));
  h.init();
  h.world.start(1, 0, 1, kRight);
  h.hold_until_moving(kRight);
  // First moving frame advances the pattern immediately (update_pattern).
  PIF_EXPECT_EQ(h.world.player().pattern, 1);
  // Then every 7.5 frames (half a tile).
  h.run(8, kRight);
  PIF_EXPECT_EQ(h.world.player().pattern, 2);
  h.run(7, kRight);
  PIF_EXPECT_EQ(h.world.player().pattern, 3);
}

PIF_TEST(world_blocking_and_npcs) {
  Harness h;
  TestMap m(1, 5, 1);
  const uint16_t rock = m.add_tile({385, 0x0f, 0, 0, 0});
  m.set(4, 0, 0, rock);
  m.sheets = 1;
  TestPage npc;
  npc.sheet = 0;
  m.events.push_back({1, 2, 0, {npc}});
  TestPage invisible;  // no graphic: does not block the player
  m.events.push_back({2, 1, 0, {invisible}});
  h.add(m);
  h.init();
  h.world.start(1, 0, 0, kRight);
  PIF_EXPECT_EQ(h.world.player_can_pass(0, 0, kRight), true);  // into the invisible event
  PIF_EXPECT_EQ(h.world.player_can_pass(1, 0, kRight), false);  // into the NPC
  PIF_EXPECT_EQ(h.world.player_can_pass(3, 0, kRight), false);  // into the rock
  PIF_EXPECT_EQ(h.world.player_can_pass(4, 0, kRight), false);  // off the map, no connection
  h.frames_to_step(kRight);
  h.run(40, kRight);
  PIF_EXPECT_EQ(h.world.player().x, 1);
}

PIF_TEST(world_ledge_jump) {
  Harness h;
  TestMap m(1, 1, 6);
  const uint16_t ledge = m.add_tile({386, 0x00, 0, 1, 0});  // terrain 1 = ledge
  m.set(0, 2, 0, ledge);
  h.add(m);
  h.init();
  h.world.start(1, 0, 1, kDown);
  h.hold_until_moving(kDown);
  const Player& p = h.world.player();
  PIF_EXPECT_EQ(p.y, 3);  // jumped over the ledge row
  PIF_EXPECT_EQ(p.jumping, true);
  // Two tiles at walking speed: 30 frames. Peak height 12 px at mid-jump.
  int frames = 1;
  int peak = 0;
  while (h.world.player().jumping && frames < 100) {
    h.run(1, 0);
    ++frames;
    if (-h.world.player().jump_offset_px() > peak) peak = -h.world.player().jump_offset_px();
  }
  PIF_EXPECT_EQ(frames, 30);
  PIF_EXPECT_EQ(peak, 12);
  PIF_EXPECT_EQ(h.world.player().real_y, 3 * kSub);
  // Walking up into the ledge is blocked only by passage bits; this ledge has
  // none, so the jump only happens facing it, going up just walks.
}

PIF_TEST(world_followers_walk_behind) {
  Harness h;
  TestMap m(1, 8, 8);
  const uint16_t ledge = m.add_tile({386, 0x07, 0, 1, 0});
  m.set(4, 5, 0, ledge);
  h.add(m);
  h.init();
  h.gs->follower_count = 2;
  h.gs->followers[0].map = h.gs->followers[1].map = 9;
  h.world.start(1, 4, 1, kRight);
  const pif::world::FollowerWalk &a = h.world.follower(0), &b = h.world.follower(1);
  PIF_EXPECT_EQ(a.x == 4 && a.y == 1 && b.x == 4 && b.y == 1, true);  // out from under the player
  h.frames_to_step(kDown);
  PIF_EXPECT_EQ(a.x == 4 && a.y == 1 && a.dir == kDown && !a.moving(), true);
  PIF_EXPECT_EQ(b.x == 3 && b.y == 1, true);
  h.frames_to_step(kDown);
  h.frames_to_step(kDown);
  PIF_EXPECT_EQ(a.x == 4 && a.y == 3 && b.x == 4 && b.y == 2, true);
  // Over a ledge: they jump after the player.
  h.frames_to_step(kDown);
  PIF_EXPECT_EQ(h.world.player().y, 6);
  PIF_EXPECT_EQ(a.y, 4);
  h.hold_until_moving(kDown);
  PIF_EXPECT_EQ(a.y == 6 && a.jumping, true);
  h.run(20, 0);
  PIF_EXPECT_EQ(a.y == 6 && !a.moving() && !a.jumping, true);
  // Saved in the middle of the way: the same places again.
  const int ax = a.x, ay = a.y;
  h.world.start(1, h.world.player().x, h.world.player().y, kDown);
  PIF_EXPECT_EQ(a.x == ax && a.y == ay, true);
  // No bike with them around.
  h.world.use_field_item(pif::symbol_hash("BICYCLE"));
  PIF_EXPECT_EQ(std::strcmp(h.world.message().text, "It can't be used when you have someone with you."), 0);
}

PIF_TEST(world_ledge_blocked_landing_does_not_move) {
  Harness h;
  TestMap m(1, 1, 4);
  const uint16_t ledge = m.add_tile({386, 0x00, 0, 1, 0});
  const uint16_t rock = m.add_tile({385, 0x0f, 0, 0, 0});
  m.set(0, 1, 0, ledge);
  m.set(0, 2, 0, rock);
  h.add(m);
  h.init();
  h.world.start(1, 0, 0, kDown);
  h.run(20, kDown);
  PIF_EXPECT_EQ(h.world.player().y, 0);
}

PIF_TEST(world_warp_on_touch_with_fade) {
  Harness h;
  TestMap a(1, 3, 3);
  TestPage door;
  door.trigger = kPlayerTouch;
  door.script = ScriptAsm().transfer(2, 4, 5, kUp).end().finish();
  a.events.push_back({7, 1, 0, {door}});
  h.add(a);
  h.add(TestMap(2, 8, 8));
  h.init();
  h.world.start(1, 1, 1, kUp);
  h.frames_to_step(kUp);
  PIF_EXPECT_EQ(h.world.transferring(), true);
  h.run(World::kFadeFrames, 0);
  PIF_EXPECT_EQ(h.world.current()->map_id, 2);
  PIF_EXPECT_EQ(h.world.player().x, 4);
  PIF_EXPECT_EQ(h.world.player().y, 5);
  PIF_EXPECT_EQ(h.world.player().dir, int(kUp));
  h.run(World::kFadeFrames, 0);
  PIF_EXPECT_EQ(h.world.transferring(), false);
  PIF_EXPECT_EQ(h.world.fade_alpha(), 0);
}

PIF_TEST(world_warp_to_missing_map_stays) {
  Harness h;
  TestMap a(1, 3, 3);
  TestPage door;
  door.trigger = kPlayerTouch;
  door.script = ScriptAsm().transfer(99, 0, 0, kUp).end().finish();
  a.events.push_back({7, 1, 0, {door}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kUp);
  h.frames_to_step(kUp);
  h.run(2 * World::kFadeFrames + 1, 0);
  PIF_EXPECT_EQ(h.world.current()->map_id, 1);
  PIF_EXPECT_EQ(h.world.player().y, 0);
  PIF_EXPECT_EQ(std::strstr(h.world.status(), "099") != nullptr, true);
}

PIF_TEST(world_bump_triggers_door_with_graphic) {
  // A touch event that blocks (has a graphic) starts when walked into.
  Harness h;
  TestMap a(1, 3, 3);
  a.sheets = 1;
  TestPage door;
  door.sheet = 0;
  door.trigger = kPlayerTouch;
  door.script = ScriptAsm().transfer(2, 0, 0, kUp).end().finish();
  a.events.push_back({3, 1, 0, {door}});
  h.add(a);
  h.add(TestMap(2, 4, 4));
  h.init();
  h.world.start(1, 1, 1, kUp);
  h.run(5, kUp);
  PIF_EXPECT_EQ(h.world.transferring(), true);
  PIF_EXPECT_EQ(h.world.player().y, 1);
}

PIF_TEST(world_door_clips_the_player_and_a_lamp_does_not) {
  Harness h;
  TestMap a(1, 5, 3);
  a.sheets = 1;
  TestPage door, open_door, lamp, dark_lamp;
  door.trigger = kPlayerTouch;
  open_door.trigger = kAutorun;
  open_door.cond = kCondSwitch1;
  open_door.sw1 = 7;
  lamp.trigger = kParallel;  // Viridian City's, marked as a door by older packs
  for (TestPage* p : {&door, &open_door, &lamp, &dark_lamp}) p->flags |= kPageDoor;
  a.events.push_back({1, 1, 1, {door, open_door}});
  a.events.push_back({2, 2, 1, {lamp}});
  a.events.push_back({3, 3, 1, {dark_lamp}});
  h.add(a);
  h.init();
  int y = -1;
  h.world.start(1, 1, 1, kUp);
  PIF_EXPECT_EQ(h.world.door_clip_y(&y), true);
  PIF_EXPECT_EQ(y, kTilePx);
  for (int x : {0, 2, 3}) {
    h.world.start(1, x, 1, kUp);
    PIF_EXPECT_EQ(h.world.door_clip_y(&y), false);
  }
}

PIF_TEST(world_connection_crossing_rebases) {
  // Map 1 (4x4) with map 2 (4x6) directly north of it.
  Harness h;
  TestMap a(1, 4, 4);
  a.conns.push_back({2, 0, -6});
  TestMap b(2, 4, 6);
  b.conns.push_back({1, 0, 6});
  h.add(a);
  h.add(b);
  h.init();
  h.world.start(1, 1, 0, kUp);
  PIF_EXPECT_EQ(h.world.player_can_pass(1, 0, kUp), true);
  int cx0, cy0;
  h.world.camera(400, 240, &cx0, &cy0);
  h.hold_until_moving(kUp);  // the step begins and crosses the edge
  PIF_EXPECT_EQ(h.world.current()->map_id, 2);
  PIF_EXPECT_EQ(h.world.player().y, 5);
  // The camera moved by exactly one frame of walking (1 px), no jump.
  int cx1, cy1;
  h.world.camera(400, 240, &cx1, &cy1);
  PIF_EXPECT_EQ(cx1, cx0);
  PIF_EXPECT_EQ(cy1 - (cy0 + 6 * kTilePx), -1);
  // The old map is still loaded, now south of the current one.
  bool found = false;
  for (int i = 0; i < World::kMaxSlots; ++i) {
    const MapSlot& s = h.world.slot(i);
    if (s.used && s.map_id == 1) {
      found = true;
      PIF_EXPECT_EQ(s.oy, 6);
    }
  }
  PIF_EXPECT_EQ(found, true);
  h.run(14, kUp);
  PIF_EXPECT_EQ(h.world.player().moving(), false);
  PIF_EXPECT_EQ(h.world.player().real_y, 5 * kSub);
}

// The slots share their memory: neighbours that only fit packed together still load.
class SizedSource : public MemSource {
 public:
  std::map<int, size_t> sizes;
  size_t map_bytes(int id) override { return sizes.count(id) ? sizes[id] : 0; }
};

PIF_TEST(world_slots_share_memory) {
  HarnessT<SizedSource> h;
  constexpr size_t K = 1024;
  // Map 1 loads as 1 2 3 4 5 in a row, 36 KB left. Map 5 keeps 3, in the middle
  // of what 1, 2 and 4 leave, and 6 only fits once 3 has moved.
  const std::map<int, std::vector<int>> around = {{1, {2, 3, 4, 5}}, {2, {1}}, {3, {1, 5}}, {4, {1}}, {5, {3, 6}}, {6, {5}}};
  for (const auto& [id, to] : around) {
    TestMap m(id, 4, 4);
    for (int k : to) m.conns.push_back({static_cast<uint16_t>(k), 4, 0});
    h.add(m);
  }
  h.src.sizes = {{1, 60 * K}, {2, 40 * K}, {3, 40 * K}, {4, 40 * K}, {5, 40 * K}, {6, 120 * K}};
  auto* mem = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(h.mem.data()) + 15) & ~uintptr_t(15));
  PIF_EXPECT_EQ(h.world.init(mem, 256 * K, &h.src, &h.terrain, h.gs.get()), true);
  const auto loaded = [&h](int id) {
    for (int i = 0; i < World::kMaxSlots; ++i)
      if (h.world.slot(i).used && h.world.slot(i).map_id == id) return true;
    return false;
  };
  for (int round = 0; round < 3; ++round)
    for (int at : {1, 5, 6, 5, 3}) {
      PIF_EXPECT_EQ(h.world.start(at, 1, 1, kDown), true);
      for (int k : around.at(at)) PIF_EXPECT_EQ(loaded(k), true);
      // Nobody's memory was written over.
      for (int i = 0; i < World::kMaxSlots; ++i) {
        const MapSlot& s = h.world.slot(i);
        if (!s.used) continue;
        const std::vector<uint8_t>& file = h.src.packs[s.map_id];
        pif::PackView v;
        PIF_EXPECT_EQ(static_cast<int>(v.open(file.data(), file.size(), pif::PackKind::Map)), 0);
        for (const uint32_t id : {pif::fourcc("MHDR"), pif::fourcc("LAYR"), pif::fourcc("TTAB")}) {
          const pif::PackRecord want = v.find(id), got = s.pack.find(id);
          PIF_EXPECT_EQ(got.size, want.size);
          PIF_EXPECT_EQ(got && std::memcmp(got.data, want.data, want.size) == 0, true);
        }
      }
    }
}

PIF_TEST(world_connection_respects_target_tile) {
  Harness h;
  TestMap a(1, 4, 4);
  a.conns.push_back({2, 0, -2});
  TestMap b(2, 4, 2);
  const uint16_t rock = b.add_tile({385, 0x0f, 0, 0, 0});
  b.set(1, 1, 0, rock);
  h.add(a);
  h.add(b);
  h.init();
  h.world.start(1, 1, 0, kUp);
  PIF_EXPECT_EQ(h.world.player_can_pass(1, 0, kUp), false);
  PIF_EXPECT_EQ(h.world.player_can_pass(2, 0, kUp), true);
}

PIF_TEST(world_missing_neighbour_blocks_edge) {
  Harness h;
  TestMap a(1, 4, 4);
  a.conns.push_back({5, 0, -4});  // map 5 not exported
  h.add(a);
  h.init();
  h.world.start(1, 1, 0, kUp);
  PIF_EXPECT_EQ(h.world.player_can_pass(1, 0, kUp), false);
  h.run(30, kUp);
  PIF_EXPECT_EQ(h.world.player().y, 0);
}

PIF_TEST(world_page_selection_follows_state) {
  Harness h;
  TestMap a(1, 3, 3);
  a.sheets = 2;
  TestPage p0;
  p0.sheet = 0;
  TestPage p1;
  p1.sheet = 1;
  p1.cond = kCondSwitch1;
  p1.sw1 = 61;
  TestPage p2;  // self switch A: no graphic
  p2.cond = kCondSelf;
  p2.self_ch = 0;
  a.events.push_back({4, 1, 1, {p0, p1, p2}});
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  const MapSlot& s = *h.world.current();
  PIF_EXPECT_EQ(s.events.page(s.ev[0].page).sheet, 0);
  h.gs->set_switch(61, true);
  h.run(1, 0);
  PIF_EXPECT_EQ(s.events.page(s.ev[0].page).sheet, 1);
  h.gs->set_self_switch(1, 4, 0, true);
  h.run(1, 0);
  PIF_EXPECT_EQ(s.events.page(s.ev[0].page).sheet, int(kNoSheet));
  PIF_EXPECT_EQ(h.gs->self_switch(1, 4, 1), false);
  PIF_EXPECT_EQ(h.gs->self_switch(2, 4, 0), false);
}

PIF_TEST(world_must_walk_disables_running) {
  Harness h;
  TestMap m(1, 6, 1);
  const uint16_t grass = m.add_tile({390, 0x40, 0, 2, 0});  // bush + must_walk terrain
  for (int x = 0; x < 6; ++x) m.set(x, 0, 0, grass);
  h.add(m);
  h.init();
  h.world.start(1, 0, 0, kRight);
  h.hold_until_moving(kRight, true);
  const int32_t x0 = h.world.player().real_x;
  h.run(10, kRight, true);
  PIF_EXPECT_EQ(h.world.player().real_x - x0, 10 * kWalkSpeed);
  h.run(30, 0);
  PIF_EXPECT_EQ(h.world.player().bush_depth_px, 6);
}

PIF_TEST(world_tile_event_blocks_like_a_tile) {
  Harness h;
  TestMap m(1, 3, 1);
  const uint16_t sign = m.add_tile({400, 0x0f, 0, 0, 0});
  TestPage p;
  p.tile = sign;
  m.events.push_back({9, 1, 0, {p}});
  h.add(m);
  h.init();
  h.world.start(1, 0, 0, kRight);
  PIF_EXPECT_EQ(h.world.player_can_pass(0, 0, kRight), false);
}

PIF_TEST(world_events_load_rejects_bad_sheet_refs) {
  TestMap m(1, 2, 2);
  TestPage p;
  p.sheet = 3;  // no sheets in the pack
  m.events.push_back({1, 0, 0, {p}});
  const std::vector<uint8_t> bytes = m.build();
  pif::PackView pack;
  PIF_EXPECT_EQ(pack.open(bytes.data(), bytes.size(), pif::PackKind::Map) == pif::PackError::None, true);
  EventTable t;
  PIF_EXPECT_EQ(t.load(pack, 2, 0), false);
}

PIF_TEST(world_neighbours_stream_in_the_background) {
  HarnessT<SlowSource> h;
  TestMap a(1, 4, 4);
  a.conns.push_back({2, 0, -4});
  a.conns.push_back({3, 4, 0});
  TestMap b(2, 4, 4);
  b.conns.push_back({1, 0, 4});
  TestMap c(3, 4, 4);
  c.conns.push_back({1, -4, 0});
  h.add(a);
  h.add(b);
  h.add(c);
  h.init();
  h.world.start(1, 1, 0, kUp);
  // Neither neighbour is ready yet: the edge is closed, nothing blocks.
  PIF_EXPECT_EQ(h.world.player_can_pass(1, 0, kUp), false);
  PIF_EXPECT_EQ(h.world.loading(), true);
  h.run(30, 0);
  PIF_EXPECT_EQ(h.world.loading(), false);
  PIF_EXPECT_EQ(h.world.player_can_pass(1, 0, kUp), true);
  PIF_EXPECT_EQ(h.world.player_can_pass(3, 1, kRight), true);
  // A warp while a load is in flight waits for it and still works.
  h.world.transfer(2, 1, 1, kDown);
  h.run(World::kFadeFrames + 1, 0);
  PIF_EXPECT_EQ(h.world.current()->map_id, 2);
  h.run(30, 0);
  int slot, lx, ly;
  PIF_EXPECT_EQ(h.world.locate(1, 5, &slot, &lx, &ly), true);
  PIF_EXPECT_EQ(h.world.slot(slot).map_id, 1);
  PIF_EXPECT_EQ(ly, 1);
}

// ---------------------------------------------------------------------------
// Milestone 4: events run through the interpreter.

PIF_TEST(world_talk_to_npc_message_choice_self_switch) {
  Harness h;
  TestMap a(1, 4, 3);
  a.sheets = 1;
  TestPage talk;
  talk.sheet = 0;
  talk.dir = kDown;
  {
    ScriptAsm s;
    auto no = s.label(), done = s.label();
    s.text("Hello \\PN!").text("Want it?", true).choices({"Yes", "No"}, 2);
    s.op(Op::Dup).push(0).op(Op::Eq).jump(Op::Jf, no).switches(5, 5, true).jump(Op::Jmp, done);
    s.place(no).place(done).op(Op::Pop).self_switch(0, true).end();
    talk.script = s.finish();
  }
  TestPage after = talk;
  after.cond = kCondSelf;
  after.self_ch = 0;
  after.dir = kUp;
  after.script = ScriptAsm().text("Bye").end().finish();
  a.events.push_back({4, 2, 1, {talk, after}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kRight);
  h.press_a();
  PIF_EXPECT_EQ(h.world.event_running(), true);
  PIF_EXPECT_EQ(h.world.message().active, true);
  PIF_EXPECT_EQ(std::strcmp(h.world.message().text, "Hello Red!"), 0);
  // The NPC turned to face the player (who is to its left).
  PIF_EXPECT_EQ(h.world.current()->ev[0].dir, int(kLeft));
  // The player cannot walk away while the event runs.
  h.run(10, kDown);
  PIF_EXPECT_EQ(h.world.player().y, 1);
  h.world.close_message(-1);
  h.run(1, 0);
  PIF_EXPECT_EQ(std::strcmp(h.world.message().text, "Want it?"), 0);
  PIF_EXPECT_EQ(h.world.message().choice_count, 2);
  PIF_EXPECT_EQ(h.world.message().cancel_value, 1);
  h.world.close_message(0);
  h.run(2, 0);
  PIF_EXPECT_EQ(h.gs->switch_on(5), true);
  PIF_EXPECT_EQ(h.world.event_running(), false);
  PIF_EXPECT_EQ(h.gs->self_switch(1, 4, 0), true);
  // Self switch A selects the second page (facing up again).
  PIF_EXPECT_EQ(h.world.current()->ev[0].page, 1);
  PIF_EXPECT_EQ(h.world.current()->ev[0].dir, int(kUp));
  h.press_a();
  PIF_EXPECT_EQ(std::strcmp(h.world.message().text, "Bye"), 0);
}

PIF_TEST(world_move_route_moves_event_and_waits) {
  Harness h;
  TestMap a(1, 6, 3);
  a.sheets = 1;
  TestPage npc;
  npc.sheet = 0;
  {
    ScriptAsm s;
    auto r = s.label();
    s.move_route(0, r).op(Op::WaitMove).switches(9, 9, true).end();
    s.place(r).u8(0).u8(3).u8(3).u8(16).u8(0);  // right, right, turn down
    npc.script = s.finish();
  }
  npc.trigger = kActionButton;
  a.events.push_back({2, 1, 0, {npc}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kUp);
  h.press_a();
  PIF_EXPECT_EQ(h.world.any_forced_route(), true);
  h.run(16, 0);  // one tile at walking speed, then the next step starts
  PIF_EXPECT_EQ(h.world.current()->ev[0].x, 3);
  PIF_EXPECT_EQ(h.gs->switch_on(9), false);
  h.run(20, 0);
  const EventState& e = h.world.current()->ev[0];
  PIF_EXPECT_EQ(e.x, 3);
  PIF_EXPECT_EQ(e.real_x, 3 * kSub);
  PIF_EXPECT_EQ(e.dir, int(kDown));
  PIF_EXPECT_EQ(h.gs->switch_on(9), true);
  PIF_EXPECT_EQ(h.world.event_running(), false);
}

// Someone whose route ends outside the PC's view (6 tiles down) but on the
// 3DS screen keeps walking until off screen, before and after being removed.
PIF_TEST(world_leaving_npc_walks_off_the_screen) {
  for (int mode = 0; mode < 6; ++mode) {  // 0 open floor, 1 a wall, 2 comes back, 3 the map ends, 4 right there, 5 a doormat
    Harness h;
    TestMap a(1, 5, mode == 3 ? 16 : mode == 4 ? 15 : 24);
    a.sheets = 1;
    if (mode == 1 || mode == 5) {
      const uint16_t wall = a.add_tile({385, 0x0f, 0, 0, 0});
      for (int x = 0; x < 5; ++x) a.set(x, mode == 1 ? 16 : 15, 0, wall);
    }
    TestPage npc, gone;
    npc.sheet = 0;
    gone.cond = kCondSwitch1;
    gone.sw1 = 9;
    {
      ScriptAsm s;
      auto r = s.label(), back = s.label();
      s.move_route(0, r).op(Op::WaitMove).wait(20);
      if (mode == 2) s.move_route(0, back).op(Op::WaitMove);
      s.switches(9, 9, true).end();
      s.place(r).u8(0);
      for (int i = 0; i < 6; ++i) s.u8(1);
      s.u8(0);
      s.place(back).u8(0).u8(4).u8(0);
      npc.script = s.finish();
    }
    npc.trigger = kActionButton;
    a.events.push_back({2, 2, 8, {npc, gone}});
    TestPage mat;
    mat.trigger = kPlayerTouch;
    if (mode == 5) a.events.push_back({3, 1, 14, {mat}});  // the mat is wider than its event
    h.add(a);
    h.init();
    h.world.start(1, 1, 8, kRight);
    h.press_a();
    const ExitWalk& w = h.world.exit_walk(0);
    int guard = 0;
    while (h.world.any_forced_route() && ++guard < 400) h.run(1, 0);
    PIF_EXPECT_EQ(h.world.current()->ev[0].y, 14);
    PIF_EXPECT_EQ(w.active, mode != 2);  // not while the script still needs it
    PIF_EXPECT_EQ(h.world.event_walking_out(h.world.current_slot(), 0), mode != 2);
    if (mode == 2) continue;
    int last = w.real_y, jumps = 0;
    bool was_gone = false, faded = false, faded_early = false;
    for (int f = 0; f < 200 && w.active; ++f) {
      if (w.real_y - last > kWalkSpeed || w.real_y < last) ++jumps;
      last = w.real_y;
      was_gone |= w.gone;
      faded |= w.opacity < 255;
      faded_early |= w.opacity < 255 && !w.gone;
      h.run(1, 0);
    }
    PIF_EXPECT_EQ(w.active, false);
    PIF_EXPECT_EQ(jumps, 0);
    PIF_EXPECT_EQ(was_gone || mode >= 3, true);  // a fade may end in the frame it is removed
    PIF_EXPECT_EQ(faded, mode != 0);
    PIF_EXPECT_EQ(faded_early, mode >= 3);  // out of the door before the script removes them
    // Off the bottom of a 240 px view centred on the player, or at the wall.
    PIF_EXPECT_EQ(mode != 0 ? last == (mode >= 4 ? 14 : 15) * kSub : last > 15 * kSub + kSub / 2, true);
    PIF_EXPECT_EQ(h.world.current()->ev[0].page, int16_t(h.world.current()->events.event(0).first_page + 1));
  }
}

PIF_TEST(world_player_move_route_and_blocked_route_waits) {
  Harness h;
  TestMap a(1, 3, 5);
  TestPage auto_page;
  auto_page.trigger = kAutorun;
  {
    ScriptAsm s;
    auto r = s.label();
    s.move_route(-1, r).op(Op::WaitMove).self_switch(0, true).end();
    s.place(r).u8(0).u8(4).u8(4).u8(0);  // player up, up
    auto_page.script = s.finish();
  }
  TestPage idle;
  idle.cond = kCondSelf;
  a.events.push_back({1, 0, 0, {auto_page, idle}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 4, kDown);
  h.run(1, 0);  // autorun starts by itself
  PIF_EXPECT_EQ(h.world.event_running(), true);
  h.run(5, kDown);  // input is ignored while the route drives the player
  PIF_EXPECT_EQ(h.world.player().real_y < 4 * kSub, true);
  h.run(35, 0);
  PIF_EXPECT_EQ(h.world.player().y, 2);
  PIF_EXPECT_EQ(h.world.player().dir, int(kUp));
  PIF_EXPECT_EQ(h.world.event_running(), false);
  PIF_EXPECT_EQ(h.gs->self_switch(1, 1, 0), true);
}

PIF_TEST(world_choices_without_a_message_answer_their_script) {
  Harness h;
  TestMap a(1, 4, 3);
  a.sheets = 1;
  TestPage talk;
  talk.sheet = 0;
  {
    ScriptAsm s;
    // A message that closes, something else, then the choices on their own.
    s.text("Which?").switches(4, 4, true).choices({"One", "Two"}, 2).op(Op::Pop).switches(5, 5, true).end();
    talk.script = s.finish();
  }
  a.events.push_back({4, 2, 1, {talk}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kRight);
  h.press_a();
  h.world.close_message(-1);
  h.run(1, 0);
  PIF_EXPECT_EQ(h.world.message().choice_count, 2);
  PIF_EXPECT_EQ(std::strcmp(h.world.message().text, ""), 0);
  h.world.close_message(1);
  h.run(2, 0);
  PIF_EXPECT_EQ(h.gs->switch_on(5), true);
  PIF_EXPECT_EQ(h.world.event_running(), false);
}

PIF_TEST(world_message_choice_codes_set_a_variable) {
  Harness h;
  TestMap a(1, 4, 3);
  a.sheets = 1;
  TestPage talk;
  talk.sheet = 0;
  talk.script = ScriptAsm().text("\\CNPick a prize.\\ch[7,3,Abra,Clefairy,Cancel]").end().finish();
  a.events.push_back({4, 2, 1, {talk}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kRight);
  h.press_a();
  PIF_EXPECT_EQ(std::strcmp(h.world.message().text, "Pick a prize."), 0);
  PIF_EXPECT_EQ(h.world.message().purse == MessageState::Purse::Coins, true);
  PIF_EXPECT_EQ(h.world.message().choice_count, 3);
  PIF_EXPECT_EQ(h.world.message().cancel_value, 2);
  h.world.close_message(1);
  h.run(2, 0);
  PIF_EXPECT_EQ(h.gs->variable(7), 1);
  PIF_EXPECT_EQ(h.world.event_running(), false);
}

PIF_TEST(world_empty_autorun_page_does_not_block_the_next) {
  Harness h;
  TestMap a(1, 3, 3);
  TestPage empty, scene;
  empty.trigger = scene.trigger = kAutorun;
  empty.script = ScriptAsm().end().finish();
  scene.script = ScriptAsm().switches(6, 6, true).self_switch(0, true).end().finish();
  TestPage after;
  after.cond = kCondSelf;
  after.self_ch = 0;
  a.events.push_back({1, 0, 0, {empty}});
  a.events.push_back({2, 1, 0, {scene, after}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kDown);
  h.run(3, 0);
  PIF_EXPECT_EQ(h.gs->switch_on(6), true);
  PIF_EXPECT_EQ(h.world.event_running(), false);
}

PIF_TEST(slot_machine_reels_and_payout) {
  pif::mon::Rng rng;
  int spent = 0, won = 0, replays = 0;
  for (int game = 0; game < 4000; ++game) {
    SlotReel r[3];
    for (SlotReel& x : r) {
      x.init(game % 3, rng);
      x.start();
    }
    for (int k = 0; k < 3; ++k) {
      for (int f = rng.below(20); f >= 0; --f)
        for (SlotReel& x : r) x.update();
      r[k].stop(rng, false);
      int left = 200;
      while (r[k].spinning() && left-- > 0)
        for (SlotReel& x : r) x.update();
      PIF_EXPECT_EQ(left > 0 && r[k].offset() == 0, true);  // rests on an icon
    }
    const SlotPayout one = slot_payout(r, 1), three = slot_payout(r, 3);
    PIF_EXPECT_EQ(three.coins >= one.coins, true);
    PIF_EXPECT_EQ(one.row[1] || one.row[3], false);
    const int a = r[0].icon(1), b = r[1].icon(1), c = r[2].icon(1);
    if (a == SlotReel::Pikachu && b == a && c == a) PIF_EXPECT_EQ(one.coins, 15);
    if (a == SlotReel::Cherry) PIF_EXPECT_EQ(one.coins, b == SlotReel::Cherry ? 4 : 2);
    if (a == SlotReel::Replay && b == a && c == a) PIF_EXPECT_EQ(one.replay, true);
    spent += 3;
    won += three.coins;
    replays += three.replay;
  }
  PIF_EXPECT_EQ(won > 0 && won < spent * 4, true);
  PIF_EXPECT_EQ(replays > 0, true);
}

PIF_TEST(voltorb_flip_boards_and_levels) {
  pif::mon::Rng rng;
  VoltorbBoard b;
  for (int i = 0; i < 400; ++i) {
    const int level = 1 + i % VoltorbBoard::kMaxLevel;
    b.start(level, rng);
    int voltorbs = 0, product = 1, sums = 0, lines = 0;
    for (int t = 0; t < VoltorbBoard::kTiles; ++t) {
      voltorbs += b.tile(t) == 0;
      if (b.tile(t)) product *= b.tile(t);
    }
    for (int k = 0; k < VoltorbBoard::kSide; ++k) {
      int sum, v;
      b.line(true, k, &sum, &v);
      sums += sum;
      lines += v;
      b.line(false, k, &sum, &v);
      sums -= sum;
      lines += v;
    }
    PIF_EXPECT_EQ(voltorbs, 5 + level);
    PIF_EXPECT_EQ(sums, 0);
    PIF_EXPECT_EQ(lines, 2 * voltorbs);
    PIF_EXPECT_EQ(b.cleared(), product == 1);
    for (int t = 0; t < VoltorbBoard::kTiles; ++t)
      if (b.tile(t) > 0) PIF_EXPECT_EQ(b.flip(t), true);
    PIF_EXPECT_EQ(b.points(), product);
    PIF_EXPECT_EQ(b.cleared(), true);
    PIF_EXPECT_EQ(b.level_after(true), level < 8 ? level + 1 : 8);
  }
  b.start(5, rng);
  for (int t = 0; t < VoltorbBoard::kTiles; ++t)
    if (b.tile(t) == 0) {
      PIF_EXPECT_EQ(b.flip(t), false);
      break;
    }
  PIF_EXPECT_EQ(b.level_after(false), 1);
}

PIF_TEST(world_parallel_event_repeats_and_wait_timing) {
  Harness h;
  TestMap a(1, 3, 3);
  TestPage par;
  par.trigger = kParallel;
  par.script = ScriptAsm().wait(10).push(1).var_op(3, 3, 1).end().finish();
  a.events.push_back({1, 0, 0, {par}});
  h.add(a);
  h.init();
  h.world.start(1, 1, 1, kDown);
  h.run(10, 0);
  PIF_EXPECT_EQ(h.gs->variable(3), 0);
  h.run(1, 0);
  PIF_EXPECT_EQ(h.gs->variable(3), 1);
  h.run(11, 0);
  PIF_EXPECT_EQ(h.gs->variable(3), 2);
  // The player still walks while a parallel event runs.
  h.frames_to_step(kDown);
  PIF_EXPECT_EQ(h.world.player().y, 2);
}

PIF_TEST(world_erase_and_transfer_from_script) {
  Harness h;
  TestMap a(1, 3, 3);
  TestPage sign;
  sign.trigger = kPlayerTouch;
  sign.script = ScriptAsm().op(Op::Erase).transfer(2, 1, 1, 0, false).end().finish();
  a.events.push_back({6, 1, 0, {sign}});
  h.add(a);
  h.add(TestMap(2, 4, 4));
  h.init();
  h.world.start(1, 1, 1, kUp);
  h.frames_to_step(kUp);
  PIF_EXPECT_EQ(h.world.current()->ev[0].page, -1);  // erased
  h.run(3, 0);  // transfer command, the (instant) transfer, then the end
  PIF_EXPECT_EQ(h.world.current()->map_id, 2);
  PIF_EXPECT_EQ(h.world.player().dir, int(kUp));  // direction 0 keeps the facing
  PIF_EXPECT_EQ(h.world.event_running(), false);
}

PIF_TEST(world_random_mover_stays_on_passable_tiles) {
  Harness h;
  TestMap a(1, 5, 5);
  a.sheets = 1;
  const uint16_t rock = a.add_tile({385, 0x0f, 0, 0, 0});
  for (int i = 0; i < 5; ++i) a.set(i, 0, 0, rock);
  TestPage npc;
  npc.sheet = 0;
  npc.move_type = 1;
  npc.move_freq = 6;
  a.events.push_back({1, 2, 2, {npc}});
  h.add(a);
  h.init();
  h.world.start(1, 0, 4, kDown);
  bool moved = false;
  for (int f = 0; f < 600; ++f) {
    h.run(1, 0);
    const EventState& e = h.world.current()->ev[0];
    moved |= e.x != 2 || e.y != 2;
    PIF_EXPECT_EQ(e.y >= 1, true);
    PIF_EXPECT_EQ(!(e.x == 0 && e.y == 4), true);  // never onto the player
  }
  PIF_EXPECT_EQ(moved, true);
}

// A player route left running by a finished event (the house's stair
// transfer) still fires touch events it walks onto, as upstream does.
PIF_TEST(world_forced_player_step_fires_touch_event) {
  Harness h;
  TestMap a(1, 5, 2);
  TestPage auto_page;
  auto_page.trigger = kAutorun;
  {
    ScriptAsm s;
    auto r = s.label();
    s.move_route(-1, r).self_switch(0, true).end();  // no wait for the route
    s.place(r).u8(0).u8(2).u8(2).u8(0);            // player left, left
    auto_page.script = s.finish();
  }
  TestPage idle;
  idle.cond = kCondSelf;
  a.events.push_back({1, 4, 1, {auto_page, idle}});
  TestPage stair;
  stair.trigger = kPlayerTouch;
  stair.script = ScriptAsm().switches(7, 7, true).end().finish();
  a.events.push_back({2, 1, 0, {stair}});
  h.add(a);
  h.init();
  h.world.start(1, 3, 0, kLeft);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().x, 1);
  PIF_EXPECT_EQ(h.gs->switch_on(7), true);
}

// Game_Player#check_event_trigger_there: talking across a counter tile
// reaches the event behind it (Oak's starter balls, shop clerks, nurses).
PIF_TEST(world_talk_across_counter) {
  Harness h;
  TestMap a(1, 1, 4);
  const uint16_t counter = a.add_tile({386, 0x0f | 0x80, 0, 0, 0});
  a.set(0, 1, 0, counter);
  a.sheets = 1;
  TestPage ball;
  ball.sheet = 0;
  ball.trigger = kActionButton;
  ball.script = ScriptAsm().switches(3, 3, true).end().finish();
  a.events.push_back({1, 0, 0, {ball}});
  h.add(a);
  h.init();
  h.world.start(1, 0, 2, kUp);
  h.press_a();
  h.run(3, 0);
  PIF_EXPECT_EQ(h.gs->switch_on(3), true);
  // Without the counter bit nothing is in reach.
  Harness h2;
  TestMap b(1, 1, 4);
  b.sheets = 1;
  b.set(0, 1, 0, b.add_tile({386, 0x0f, 0, 0, 0}));
  b.events.push_back({1, 0, 0, {ball}});
  h2.add(b);
  h2.init();
  h2.world.start(1, 0, 2, kUp);
  h2.press_a();
  h2.run(3, 0);
  PIF_EXPECT_EQ(h2.gs->switch_on(3), false);
}

// Game_Player#pbCheckEventTriggerFromDistance: a "Trainer(n)" event-touch
// page starts when the player steps into its line of sight, not through a
// wall, and not beyond n tiles.
PIF_TEST(world_trainer_sees_player) {
  auto build = [](Harness& h, bool wall) {
    TestMap a(1, 3, 7);
    a.sheets = 1;
    if (wall) a.set(1, 2, 0, a.add_tile({385, 0x0f, 0, 0, 0}));
    TestPage trainer;
    trainer.sheet = 0;
    trainer.dir = kDown;
    trainer.trigger = kEventTouch;
    trainer.script = ScriptAsm().switches(4, 4, true).end().finish();
    TestEvent ev{1, 1, 0, {trainer}};
    ev.sight = 3;
    a.events.push_back(ev);
    h.add(a);
    h.init();
  };
  {
    Harness h;
    build(h, false);
    h.world.start(1, 0, 4, kRight);
    h.frames_to_step(kRight);  // (1,4): 4 tiles below, out of sight
    h.run(2, 0);
    PIF_EXPECT_EQ(h.gs->switch_on(4), false);
    h.frames_to_step(kUp);  // (1,3): 3 tiles below
    h.run(2, 0);
    PIF_EXPECT_EQ(h.gs->switch_on(4), true);
  }
  {
    Harness h;
    build(h, true);
    h.world.start(1, 0, 3, kRight);
    h.frames_to_step(kRight);  // in line, but the wall at (1,2) blocks the view
    h.run(2, 0);
    PIF_EXPECT_EQ(h.gs->switch_on(4), false);
  }
}

// PokemonSelection.choose / .restore (gym battles): the chosen members are
// the party for the battle, then go back to their slots with what they gained.
PIF_TEST(world_pokemon_selection_choose_and_restore) {
  Harness h;
  TestMap a(1, 4, 4);
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  for (int i = 0; i < 3; ++i) {
    pif::mon::Pokemon p;
    p.body = static_cast<uint16_t>(i + 1);
    p.hp = 10;
    p.level = 5;
    h.gs->party.add(p);
  }
  Interpreter in;
  Value args[3] = {Value::of_int(1), Value::of_int(2), Value::of_bool(true)};
  Value ret;
  PIF_EXPECT_EQ(h.world.call_native(Native::PokemonSelectionChoose, in, args, 3, &ret), false);
  World::SelectionRequest r;
  PIF_EXPECT_EQ(h.world.take_selection_request(&r), true);
  PIF_EXPECT_EQ(r.min, 1);
  PIF_EXPECT_EQ(r.max, 2);
  PIF_EXPECT_EQ(r.can_cancel, true);
  PIF_EXPECT_EQ(h.world.take_selection_request(&r), false);
  const int slots[2] = {2, 0};
  h.world.finish_selection(slots, 2);
  PIF_EXPECT_EQ(h.gs->party.count, 2);
  PIF_EXPECT_EQ(h.gs->party.mons[0].body, 3);
  PIF_EXPECT_EQ(h.gs->party.mons[1].body, 1);
  h.gs->party.mons[0].level = 9;  // gained in the gym battle
  PIF_EXPECT_EQ(h.world.call_native(Native::PokemonSelectionRestore, in, args, 0, &ret), true);
  PIF_EXPECT_EQ(ret.truthy(), true);
  PIF_EXPECT_EQ(h.gs->party.count, 3);
  PIF_EXPECT_EQ(h.gs->party.mons[0].body, 1);
  PIF_EXPECT_EQ(h.gs->party.mons[2].body, 3);
  PIF_EXPECT_EQ(h.gs->party.mons[2].level, 9);
  h.world.call_native(Native::PokemonSelectionRestore, in, args, 0, &ret);
  PIF_EXPECT_EQ(ret.truthy(), false);
  // Choosing the whole party keeps it as it is; a cancel chooses nothing.
  h.world.call_native(Native::PokemonSelectionChoose, in, args, 3, &ret);
  h.world.take_selection_request(&r);
  h.world.finish_selection(slots, 0);
  PIF_EXPECT_EQ(h.gs->party.count, 3);
  PIF_EXPECT_EQ(h.gs->selection_active, false);
}

// The S.S. Anne waiter job keeps its lists in text variables (rewrites.inc).
PIF_TEST(world_waiter_dishes) {
  Harness h;
  TestMap a(1, 4, 4);
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  Interpreter in;
  Value ret;
  auto call = [&](Native id, Value x, Value y) {
    const Value args[2] = {x, y};
    h.world.call_native(id, in, args, 2, &ret);
    return ret;
  };
  const Value menu = Value::of_str("Soup|Pie|Salad");
  PIF_EXPECT_EQ(std::strcmp(call(Native::ListItem, menu, Value::of_int(1)).s, "Pie"), 0);
  PIF_EXPECT_EQ(std::strcmp(call(Native::ListItem, menu, Value::of_int(5)).s, ""), 0);
  // An unset variable holds the number 0: no dishes.
  PIF_EXPECT_EQ(call(Native::HeldDishCount, Value::of_int(0), Value::of_int(0)).i, 0);
  char held[8];
  std::strcpy(held, call(Native::HeldDishAdd, Value::of_int(0), Value::of_int(2)).s);
  std::strcpy(held, call(Native::HeldDishAdd, Value::of_str(held), Value::of_int(0)).s);
  PIF_EXPECT_EQ(std::strcmp(held, "20"), 0);
  PIF_EXPECT_EQ(std::strcmp(call(Native::HeldDishNames, menu, Value::of_str(held)).s, "Salad\n- Soup"), 0);
  PIF_EXPECT_EQ(call(Native::HeldDish, Value::of_str(held), Value::of_int(1)).i, 0);
  PIF_EXPECT_EQ(call(Native::HeldDish, Value::of_str(held), Value::of_int(2)).i, -1);  // Cancel
  PIF_EXPECT_EQ(std::strcmp(call(Native::HeldDishSwap, Value::of_str("20"), Value::of_int(1)).s, "10"), 0);
  PIF_EXPECT_EQ(std::strcmp(call(Native::HeldDishDrop, Value::of_str("201"), Value::of_int(1)).s, "21"), 0);
}

PIF_TEST(world_day_care_and_double_trainers) {
  Harness h;
  TestMap a(1, 4, 4);
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  for (int i = 0; i < 2; ++i) {
    pif::mon::Pokemon p;
    p.body = static_cast<uint16_t>(i + 1);
    p.hp = 10;
    p.level = 5;
    std::strcpy(p.nickname, i ? "Two" : "One");
    h.gs->party.add(p);
  }
  Interpreter in;
  Value ret;
  Value args[8] = {Value::of_int(1)};
  h.world.call_native(Native::PbDayCareDeposit, in, args, 1, &ret);
  PIF_EXPECT_EQ(h.gs->party.count, 1);
  h.world.call_native(Native::PbDayCareDeposited, in, args, 0, &ret);
  PIF_EXPECT_EQ(ret.i, 1);
  h.gs->daycare[0].mon.level = 8;
  args[0] = Value::of_int(0);
  args[1] = Value::of_int(3);
  args[2] = Value::of_int(4);
  h.world.call_native(Native::PbDayCareGetLevelGain, in, args, 3, &ret);
  PIF_EXPECT_EQ(h.gs->variable(4), 3);
  h.world.call_native(Native::PbDayCareGetDeposited, in, args, 3, &ret);
  PIF_EXPECT_EQ(h.gs->variable(4), 400);
  h.world.call_native(Native::PbDayCareWithdraw, in, args, 1, &ret);
  PIF_EXPECT_EQ(h.gs->party.count, 2);
  PIF_EXPECT_EQ(h.gs->daycare[0].mon.exists(), false);

  // pbDoubleTrainerBattle: both at once.
  const Value pair[8] = {Value::of_int(11), Value::of_str("Ann"), Value::of_int(0), Value::of_str("a"),
                         Value::of_int(22), Value::of_str("Ben"), Value::of_int(3), Value::of_str("b")};
  h.world.call_native(Native::PbDoubleTrainerBattle, in, pair, 8, &ret);
  pif::world::BattleRequest r;
  PIF_EXPECT_EQ(h.world.take_battle_request(&r), true);
  PIF_EXPECT_EQ(std::strcmp(r.trainer_name, "Ann"), 0);
  PIF_EXPECT_EQ(std::strcmp(r.second_name, "Ben"), 0);
  PIF_EXPECT_EQ(r.second_type, 22u);
  PIF_EXPECT_EQ(r.second_version, 3);
  PIF_EXPECT_EQ(int(r.rules.mine), 2);
  h.world.finish_battle(r, 1);
  PIF_EXPECT_EQ(h.world.take_battle_request(&r), false);
}

// D-121: what a lost battle and a won one do under the game's options.
PIF_TEST(world_no_reviving_and_autosave) {
  using GS = pif::world::GameState;
  Harness h;
  TestMap a(1, 6, 6);
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  pif::mon::Pokemon p;
  p.body = 1;
  p.level = 5;
  p.stats[pif::mon::kHp] = 20;
  h.gs->party.add(p);  // both fainted
  h.gs->party.add(p);
  h.gs->challenge.no_reviving = true;
  pif::world::BattleRequest r;
  r.kind = pif::world::BattleRequest::Kind::Trainer;
  r.can_lose = true;
  h.world.finish_battle(r, 2);
  PIF_EXPECT_EQ(h.gs->party.mons[0].hp, 1);  // somebody has to walk on
  PIF_EXPECT_EQ(h.gs->party.mons[1].hp, 0);
  h.world.finish_battle(r, 1);
  PIF_EXPECT_EQ(h.gs->autosave_due, false);  // off unless asked for
  h.gs->set_switch(GS::kSwitchAutosave, true);
  h.world.finish_battle(r, 1);
  PIF_EXPECT_EQ(h.gs->autosave_due, false);
  h.gs->set_switch(GS::kSwitchAutosaveWin, true);
  h.world.finish_battle(r, 1);
  PIF_EXPECT_EQ(h.gs->autosave_due, true);
  // Every x steps.
  h.gs->autosave_due = false;
  h.gs->set_switch(GS::kSwitchAutosaveSteps, true);
  h.gs->set_variable(GS::kVarAutosaveSteps, 3);
  h.gs->steps_since_save = 0;
  h.frames_to_step(kDown);
  h.frames_to_step(kDown);
  PIF_EXPECT_EQ(h.gs->autosave_due, false);
  h.frames_to_step(kDown);
  PIF_EXPECT_EQ(h.gs->autosave_due, true);
}

// Quests: accepted once, finished once, and the questman's rewards in order.
PIF_TEST(world_quests_and_rewards) {
  Harness h;
  TestMap a(1, 4, 4);
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  Interpreter in;
  Value ret;
  auto call = [&](Native id, Value x) {
    ret = Value::of_int(0);
    h.world.call_native(id, in, &x, 1, &ret);
    return ret;
  };
  const Value q = Value::of_str("pewter_1"), none = Value::of_int(0);
  PIF_EXPECT_EQ(call(Native::QuestRewardDue, none).truthy(), false);
  PIF_EXPECT_EQ(call(Native::QuestAccept, q).truthy(), true);
  PIF_EXPECT_EQ(call(Native::QuestAccept, q).truthy(), false);
  PIF_EXPECT_EQ(call(Native::PbCompletedQuestP, q).truthy(), false);
  PIF_EXPECT_EQ(call(Native::QuestFinish, q).truthy(), true);
  PIF_EXPECT_EQ(call(Native::QuestFinish, q).truthy(), false);
  PIF_EXPECT_EQ(call(Native::PbCompletedQuestP, q).truthy(), true);
  PIF_EXPECT_EQ(h.gs->variable(98), 1);
  PIF_EXPECT_EQ(call(Native::QuestRewardDue, none).truthy(), true);
  PIF_EXPECT_EQ(static_cast<uint32_t>(call(Native::QuestRewardItem, none).i), pif::symbol_hash("HM08"));
  call(Native::QuestRewardGiven, none);
  PIF_EXPECT_EQ(call(Native::QuestRewardDue, none).truthy(), false);
  PIF_EXPECT_EQ(std::strcmp(call(Native::QuestRewardNext, none).s, "Help 4 more people and I'll give you something good!"), 0);
  // A quest accepted before saves kept them still counts when it ends.
  PIF_EXPECT_EQ(call(Native::QuestFinish, Value::of_int(10)).truthy(), true);
  PIF_EXPECT_EQ(h.gs->quest_count, 2);
}

// The event timer: 30 seconds to bring the Krabby legs to the hotel.
PIF_TEST(world_event_timer) {
  Harness h;
  TestMap a(1, 4, 4);
  h.add(a);
  h.init();
  h.world.start(1, 0, 0, kDown);
  Interpreter in;
  Value ret;
  auto test = [&](int seconds, int cmp) {
    const Value args[2] = {Value::of_int(seconds), Value::of_int(cmp)};
    h.world.call_native(Native::TimerTest, in, args, 2, &ret);
    return ret.truthy();
  };
  PIF_EXPECT_EQ(test(0, 1), false);  // off: neither way
  PIF_EXPECT_EQ(test(0, 0), false);
  const Value start[2] = {Value::of_int(0), Value::of_int(2)};
  h.world.call_native(Native::ControlTimer, in, start, 2, &ret);
  PIF_EXPECT_EQ(h.world.timer_seconds(), 2);
  PIF_EXPECT_EQ(test(1, 0), true);
  for (int i = 0; i < 125; ++i) h.world.update(PlayerInput{});
  PIF_EXPECT_EQ(test(1, 0), false);
  PIF_EXPECT_EQ(test(0, 1), true);
  PIF_EXPECT_EQ(h.world.timer_seconds(), -1);
}

PIF_TEST(world_darkness_spreads_and_the_hidden_ability_map_moves) {
  Harness h;
  TestMap town(50, 4, 4), route7(413, 4, 4), indoors(43, 4, 4);
  h.add(town);
  h.add(route7);
  h.add(indoors);
  h.init();
  auto go = [&](int map) {
    h.world.start(map, 1, 1, kDown);
    h.world.update(PlayerInput{});
  };
  h.gs->hour = 12;
  go(50);
  PIF_EXPECT_EQ(h.gs->dark_map, false);
  h.gs->set_switch(701, true);
  h.gs->set_switch(702, true);
  h.gs->flash_used = true;
  h.world.update(PlayerInput{});
  PIF_EXPECT_EQ(h.gs->dark_map, true);
  PIF_EXPECT_EQ(h.gs->darkness_falls, true);  // around a player already there
  PIF_EXPECT_EQ(h.gs->flash_used, false);
  PIF_EXPECT_EQ(h.gs->day(), false);  // night all day long
  h.world.update(PlayerInput{});
  PIF_EXPECT_EQ(h.gs->darkness_falls, false);
  go(413);  // the second stage's
  PIF_EXPECT_EQ(h.gs->dark_map, false);
  PIF_EXPECT_EQ(h.gs->day(), true);
  h.gs->set_switch(705, true);  // the fourth darkens every outdoor map
  go(413);
  PIF_EXPECT_EQ(h.gs->darkness_falls, false);
  PIF_EXPECT_EQ(h.gs->dark_map, true);
  go(43);
  PIF_EXPECT_EQ(h.gs->dark_map, false);
  PIF_EXPECT_EQ(h.gs->been_to(413), true);
  PIF_EXPECT_EQ(h.gs->been_to(78), false);

  // The first step picks a map, and another one comes 1,500 steps later.
  PIF_EXPECT_EQ(h.world.hidden_ability_map(), false);
  h.gs->hidden_map_steps = 900;
  PlayerInput right;
  right.dir = kRight;
  for (int i = 0; i < 40; ++i) h.world.update(right);
  PIF_EXPECT_EQ(h.gs->variable(226) > 0, true);
  const int steps = h.gs->hidden_map_steps;
  PIF_EXPECT_EQ(steps >= 0 && steps < 4, true);
  h.gs->set_variable(226, 43);
  PIF_EXPECT_EQ(h.world.hidden_ability_map(), true);
}

PIF_TEST(world_weather_and_roaming_pokemon) {
  Harness h;
  TestMap plain(1, 4, 4), rainy(9, 4, 4), route30(262, 4, 4), route29(311, 4, 4);
  rainy.name = "Route 25";
  rainy.weather = static_cast<int>(Weather::Rain);
  rainy.weather_chance = 100;
  route30.name = "Route 30";
  route29.name = "Route 29";
  h.add(plain);
  h.add(rainy);
  h.add(route30);
  h.add(route29);
  h.init();
  auto go = [&](int map) {
    h.world.start(map, 0, 0, kDown);
    h.world.update(PlayerInput{});
  };
  go(1);
  PIF_EXPECT_EQ(h.gs->weather == Weather::None, true);
  PIF_EXPECT_EQ(static_cast<int>(h.gs->roamers[0].map), 0);  // nobody roams until the player does
  go(9);
  PIF_EXPECT_EQ(h.gs->weather == Weather::Rain, true);
  PIF_EXPECT_EQ(static_cast<int>(h.gs->weather_power), 3);
  go(1);
  PIF_EXPECT_EQ(h.gs->weather == Weather::None, true);

  // Entei stays put until its switch is on, then moves along its routes and
  // brings the sun to the one the player is on.
  const int before = h.gs->roamers[0].map;
  go(262);
  PIF_EXPECT_EQ(static_cast<int>(h.gs->roamers[0].map), before);
  h.gs->set_switch(350, true);
  int moves = 0, met = 0;
  for (int i = 0; i < 400; ++i) {
    const int was = h.gs->roamers[0].map, map = i & 1 ? 262 : 311;
    go(map);
    moves += h.gs->roamers[0].map != was;
    const bool here = h.gs->roamers[0].map == map;
    met += here;
    PIF_EXPECT_EQ(h.gs->weather == (here ? Weather::Sunny : Weather::None), true);
  }
  PIF_EXPECT_EQ(moves > 120 && moves < 280, true);
  PIF_EXPECT_EQ(met > 0, true);
  // What is left of it after a battle comes back; once caught it is gone.
  pif::mon::Pokemon fresh, out;
  fresh.body = 244;
  fresh.level = 50;
  fresh.hp = 120;
  h.world.start_roamer_battle(0, fresh, &out);
  PIF_EXPECT_EQ(static_cast<int>(out.hp), 120);
  out.hp = 33;
  h.world.end_roamer_battle(0, 3, out);
  PIF_EXPECT_EQ(h.gs->roamed_already, true);
  h.world.start_roamer_battle(0, fresh, &out);
  PIF_EXPECT_EQ(static_cast<int>(out.hp), 33);
  h.world.end_roamer_battle(0, 4, out);
  PIF_EXPECT_EQ(h.gs->roamers[0].state == GameState::RoamerState::Gone, true);
  for (int i = 0; i < 100; ++i) {
    go(i & 1 ? 262 : 311);
    PIF_EXPECT_EQ(h.gs->weather == Weather::None, true);
  }
}

// The League's rematch ranks (D-091).
PIF_TEST(league_rematch_ranks_unlock_in_order) {
  Harness h;
  TestMap m(1, 4, 4);
  h.add(m);
  h.init();
  h.world.start(1, 0, 0, kDown);
  Interpreter in;
  Value args[1], ret;
  auto call = [&](Native id, int arg) {
    args[0] = Value::of_int(arg);
    h.world.call_native(id, in, args, 1, &ret);
    return ret.i;
  };
  // Nothing is unlocked: the menu stays away and the League is the first one.
  PIF_EXPECT_EQ(h.world.call_native(Native::LeagueTierMenu, in, args, 0, &ret), true);
  PIF_EXPECT_EQ(call(Native::LeagueTierPicked, -1), 0);
  auto beat = [&](int rank) {
    h.gs->set_variable(350, rank);
    call(Native::UnlockLeagueTiers, 0);
  };
  beat(0);
  PIF_EXPECT_EQ(h.gs->switch_on(1155), true);
  PIF_EXPECT_EQ(call(Native::LeagueTierPicked, 0), 1);
  PIF_EXPECT_EQ(call(Native::LeagueTierPicked, 1), -1);  // Cancel
  beat(1);
  PIF_EXPECT_EQ(h.gs->switch_on(1151), true);
  beat(2);
  PIF_EXPECT_EQ(h.gs->switch_on(1152), false);  // Mt. Silver comes first
  h.gs->set_switch(918, true);
  beat(2);
  beat(3);
  beat(4);
  beat(5);
  for (int s : {1152, 1153, 1154}) PIF_EXPECT_EQ(h.gs->switch_on(s), true);
  PIF_EXPECT_EQ(call(Native::LeagueTierPicked, 0), 5);  // hardest first
  PIF_EXPECT_EQ(call(Native::LeagueTierPicked, 4), 1);
  PIF_EXPECT_EQ(call(Native::LeagueTierPicked, 5), -1);
}

PIF_TEST(weather_particles_fall_and_the_tone_fades) {
  uint16_t w[static_cast<int>(WeatherArt::Count)], h[static_cast<int>(WeatherArt::Count)];
  for (uint16_t& v : w) v = 16;
  for (uint16_t& v : h) v = 32;
  WeatherFx fx;
  int r, g, b;
  for (int type = 1; type < kWeatherCount; ++type) {
    int seen = 0;
    for (int f = 0; f < 240; ++f) {
      fx.update(static_cast<Weather>(type), 5, 1000, -300, w, h);
      for (int i = 0; i < WeatherFx::kMaxParticles; ++i) {
        const WeatherFx::Particle& p = fx.particle(i);
        if (!p.on) continue;
        PIF_EXPECT_EQ(i < 72, true);  // twice (5 + 1) * 60 / 10
        const float x = p.x - 1000, y = p.y + 300;
        PIF_EXPECT_EQ(x >= -40 && x < 1000 && y > -450 && y <= 300, true);
        seen += x >= 0 && x < WeatherFx::kW && y >= 0 && y < WeatherFx::kH && p.opacity > 0;
      }
    }
    const bool particles = type != static_cast<int>(Weather::Sunny) && type != static_cast<int>(Weather::Fog);
    PIF_EXPECT_EQ(seen > 0, particles);
  }
  for (int f = 0; f < 60; ++f) fx.update(Weather::Rain, 3, 0, 0, w, h);
  fx.tone(&r, &g, &b);
  PIF_EXPECT_EQ(r == -18 && g == -18 && b == -18, true);  // -strength * 3 / 4
  for (int f = 0; f < 60; ++f) fx.update(Weather::None, 0, 0, 0, w, h);
  fx.tone(&r, &g, &b);
  PIF_EXPECT_EQ(r == 0 && g == 0 && b == 0, true);
  PIF_EXPECT_EQ(fx.particle(0).on, false);
}

// Surf, Strength, the bike and the things a Bag item does on the map (D-072).
// The Surfboard and the Lever stand in for a Pokémon with the move and the badges.
namespace {
void close_with(Harness& h, int choice) { h.world.close_message(choice); }
bool shows(Harness& h, const char* text) {
  return h.world.message().active && std::strstr(h.world.message().text, text) != nullptr;
}
}  // namespace

PIF_TEST(world_surf_starts_and_ends) {
  Harness h;
  h.terrain.flags[3] = kCanSurf | kCanFish;
  TestMap m(1, 6, 1);
  const uint16_t water = m.add_tile({386, 0x0f, 0, 3, 0});  // water blocks walking
  m.set(2, 0, 0, water);
  m.set(3, 0, 0, water);
  h.add(m);
  h.init();
  h.world.start(1, 1, 0, kRight);
  h.press_a();
  PIF_EXPECT_EQ(h.world.message().active, false);  // nothing to surf on
  h.gs->add_item(pif::symbol_hash("SURFBOARD"), 1);
  h.press_a();
  PIF_EXPECT_EQ(shows(h, "Would you like to surf on it?"), true);
  close_with(h, 1);  // No
  PIF_EXPECT_EQ(h.gs->surfing, false);
  h.run(2, 0);
  h.press_a();
  close_with(h, 0);
  PIF_EXPECT_EQ(shows(h, "used Surf!"), true);
  close_with(h, -1);
  PIF_EXPECT_EQ(h.gs->surfing, true);
  PIF_EXPECT_EQ(h.world.player().x, 2);
  PIF_EXPECT_EQ(h.world.player().jumping, true);
  int bx, by;
  PIF_EXPECT_EQ(h.world.surf_base(&bx, &by), true);
  PIF_EXPECT_EQ(bx, 2 * kTilePx);  // already on the water while the player jumps
  h.run(20, 0);
  PIF_EXPECT_EQ(h.world.player().jumping, false);
  PIF_EXPECT_EQ(h.gs->surfing, true);
  // One tile at speed 4 takes 8 frames, as running does.
  h.frames_to_step(kRight);
  PIF_EXPECT_EQ(h.world.player().x, 3);
  h.hold_until_moving(kRight);
  PIF_EXPECT_EQ(h.world.player().x, 4);
  PIF_EXPECT_EQ(h.world.player().jumping, true);
  PIF_EXPECT_EQ(h.gs->surfing, true);  // until the landing
  h.run(20, 0);
  PIF_EXPECT_EQ(h.gs->surfing, false);
  PIF_EXPECT_EQ(h.world.surf_base(&bx, &by), false);
  PIF_EXPECT_EQ(h.world.player_can_pass(4, 0, kLeft), false);
}

PIF_TEST(world_ice_carries_the_player_to_the_far_side) {
  Harness h;
  h.terrain.flags[12] = kIce;
  TestMap m(1, 8, 1);
  const uint16_t ice = m.add_tile({386, 0, 0, 12, 0}), rock = m.add_tile({387, 0x0f, 0, 0, 0});
  for (int x : {2, 3, 4, 6}) m.set(x, 0, 0, ice);
  m.set(7, 0, 0, rock);
  h.add(m);
  h.init();
  h.world.start(1, 1, 0, kRight);
  h.hold_until_moving(kRight);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().x, 5);  // the first tile that isn't ice
  h.hold_until_moving(kRight);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().x, 6);  // stopped by the rock, still on ice
  h.hold_until_moving(kLeft);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().x, 5);
}

PIF_TEST(world_currents_and_waterfalls_carry_the_player) {
  Harness h;
  h.terrain.flags[3] = kCanSurf;
  h.terrain.flags[6] = kCanSurf | kWaterCurrent;
  h.terrain.flags[8] = kCanSurf | kWaterfall;
  h.terrain.flags[9] = kCanSurf | kWaterfallCrest;
  TestMap m(1, 6, 6);
  const uint16_t water = m.add_tile({386, 0x0f, 0, 3, 0});
  const uint16_t right = m.add_tile({387, 0x0f & ~4, 0, 6, 0}), down = m.add_tile({388, 0x0f & ~1, 0, 6, 0});
  const uint16_t fall = m.add_tile({389, 0x0f, 0, 8, 0}), crest = m.add_tile({390, 0x0f, 0, 9, 0});
  for (int i = 0; i < 36; ++i) m.set(i % 6, i / 6, 0, water);
  for (int x = 1; x < 4; ++x) m.set(x, 0, 0, right);
  for (int y = 0; y < 3; ++y) m.set(4, y, 0, down);
  m.set(0, 2, 0, crest);
  m.set(0, 3, 0, fall);
  m.set(0, 4, 0, fall);
  h.add(m);
  h.init();
  h.gs->surfing = true;
  h.world.start(1, 0, 0, kRight);
  h.hold_until_moving(kRight);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().x, 4);  // right, then down with the current
  PIF_EXPECT_EQ(h.world.player().y, 3);
  h.world.start(1, 0, 5, kUp);
  h.press_a();
  PIF_EXPECT_EQ(shows(h, "A wall of water is crashing down"), true);
  close_with(h, -1);
  h.gs->add_item(pif::symbol_hash("JETPACK"), 1);
  h.run(2, 0);
  h.press_a();
  close_with(h, 0);
  PIF_EXPECT_EQ(shows(h, "used Waterfall!"), true);
  close_with(h, -1);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().y, 1);  // past the crest
  h.hold_until_moving(kDown);
  h.run(80, 0);
  PIF_EXPECT_EQ(h.world.player().y, 5);  // and down again
  PIF_EXPECT_EQ(h.gs->surfing, true);
}

namespace {
// ANIM with every animation up to the "splash" one, each of 9 frames at 20 a
// second, with one cell; the first plays a sound on its third frame.
std::vector<uint8_t> anim_pack() {
  std::vector<uint8_t> r, one;
  auto put = [](std::vector<uint8_t>& v, uint32_t x, int bytes) {
    for (int i = 0; i < bytes; ++i) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
  };
  put(one, 0x1234, 4);
  for (int b : {0, 0, 1, 20, 9, 1, 0, 0}) one.push_back(static_cast<uint8_t>(b));
  for (int b : {2, 80, 100, 0}) one.push_back(static_cast<uint8_t>(b));
  put(one, 0x5678, 4);
  for (uint32_t i = 0; i <= 9; ++i) put(one, i, 2);
  for (int i = 0; i < 9; ++i) {
    for (int b : {3, 255, 0, 0}) one.push_back(static_cast<uint8_t>(b));
    put(one, 0, 2);
    put(one, static_cast<uint32_t>(-16), 2);
    put(one, 100, 2);
    put(one, 0, 2);
  }
  put(r, 32, 4);
  for (uint32_t i = 0; i < 32; ++i) put(r, i ? 4 + 4 * 32 : 0, 4);
  r.insert(r.end(), one.begin(), one.end());
  pif::convert::PackWriter w(static_cast<uint16_t>(pif::PackKind::Data));
  w.add("ANIM", r);
  return w.bytes();
}

int playing(const World& w, int id) {
  int n = 0;
  for (int i = 0; i < World::kMaxAnims; ++i) n += w.map_anim(i).id == id;
  return n;
}
}  // namespace

PIF_TEST(world_events_scroll_shake_and_flash_the_screen) {
  Harness h;
  TestMap m(1, 60, 40);
  h.add(m);
  h.init();
  h.world.start(1, 30, 20, kDown);
  int x0, y0, x, y;
  h.world.camera(400, 240, &x0, &y0);
  PIF_EXPECT_EQ(h.world.start_scroll(kRight, 3, 4), true);
  PIF_EXPECT_EQ(h.world.start_scroll(kUp, 1, 4), false);  // waits for the first
  h.run(12, 0);
  h.world.camera(400, 240, &x, &y);
  PIF_EXPECT_EQ(x - x0, 16);  // speed 4: eight of the game's frames a tile
  h.run(40, 0);
  h.world.camera(400, 240, &x, &y);
  PIF_EXPECT_EQ(x - x0, 48);
  PIF_EXPECT_EQ(y, y0);
  h.frames_to_step(kLeft);
  h.world.camera(400, 240, &x, &y);
  PIF_EXPECT_EQ(x - x0, -16);  // back on the player
  h.world.start_flash(255, 0, 0, 200, 10);
  h.world.start_shake(5, 5, 30);
  h.run(5, 0);
  PIF_EXPECT_EQ(static_cast<int>(h.world.screen_fx().flash), 100);
  float most = 0;
  for (int i = 0; i < 60; ++i, h.run(1, 0)) most = std::max(most, h.world.screen_fx().shake);
  PIF_EXPECT_EQ(most > 9 && most < 13, true);
  PIF_EXPECT_EQ(h.world.screen_fx().shake == 0 && h.world.screen_fx().flash == 0, true);
}

PIF_TEST(world_shows_the_maps_small_animations) {
  Harness h;
  h.terrain.flags[2] = kShowsGrassRustle;
  TestMap m(1, 12, 1);
  m.sheets = 1;
  const uint16_t grass = m.add_tile({386, 0, 0, 2, 0}), ledge = m.add_tile({387, 0, 0, 1, 0});
  m.set(1, 0, 0, grass);
  m.set(3, 0, 0, ledge);
  TestPage page;
  page.sheet = 0;
  m.events.push_back({5, 9, 0, {page}});
  h.add(m);
  h.init();
  const std::vector<uint8_t> bytes = anim_pack();
  pif::PackView view;
  PIF_EXPECT_EQ(view.open(bytes.data(), bytes.size(), pif::PackKind::Data) == pif::PackError::None, true);
  ScriptData scripts;
  scripts.load(view);
  auto* aligned = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(h.mem.data()) + 15) & ~uintptr_t(15));
  h.world.init(aligned, World::kMaxSlots * kSlotBytes, &h.src, &h.terrain, h.gs.get(), &scripts);
  h.world.start(1, 0, 0, kRight);
  h.hold_until_moving(kRight);
  while (h.world.player().moving()) h.run(1, 0);
  PIF_EXPECT_EQ(playing(h.world, kAnimGrass), 1);
  World::AudioCmd cmd;
  bool heard = false;
  h.run(28, 0);
  while (h.world.take_audio(&cmd)) heard |= cmd.key == 0x5678 && cmd.volume == 80;
  PIF_EXPECT_EQ(heard, true);
  PIF_EXPECT_EQ(playing(h.world, kAnimGrass), 0);  // 9 frames at 20 a second

  h.hold_until_moving(kRight);
  while (h.world.player().moving()) h.run(1, 0);
  h.hold_until_moving(kRight);
  PIF_EXPECT_EQ(h.world.player().x, 4);
  PIF_EXPECT_EQ(playing(h.world, kAnimDust), 0);
  while (h.world.player().moving()) h.run(1, 0);
  PIF_EXPECT_EQ(playing(h.world, kAnimDust), 1);  // where the jump ends

  // A trainer sees the player: "!", and only then the walk up to them.
  Interpreter in;
  static const std::vector<uint8_t> code = ScriptAsm().end().finish();
  in.start(Script{code.data(), static_cast<uint16_t>(code.size())}, 1, 5);
  Value ret;
  h.world.call_native(Native::PbNoticePlayer, in, nullptr, 0, &ret);
  const EventState& e = h.world.slot(h.world.current_slot()).ev[0];
  h.run(20, 0);
  PIF_EXPECT_EQ(playing(h.world, kAnimExclaim), 1);
  PIF_EXPECT_EQ(e.x, 9);
  h.run(160, 0);
  PIF_EXPECT_EQ(playing(h.world, kAnimExclaim), 0);
  PIF_EXPECT_EQ(e.x, 5);
}

PIF_TEST(world_strength_moves_boulders) {
  Harness h;
  TestMap m(1, 6, 1);
  m.sheets = 1;
  TestPage rock;
  rock.sheet = 0;
  m.events.push_back({5, 2, 0, {rock}});
  h.add(m);
  h.init();
  h.world.start(1, 1, 0, kRight);
  Interpreter in;
  static const std::vector<uint8_t> code = ScriptAsm().end().finish();
  in.start(Script{code.data(), static_cast<uint16_t>(code.size())}, 1, 5);
  Value ret;
  auto push = [&] { h.world.call_native(Native::PbPushThisBoulder, in, nullptr, 0, &ret); };
  push();
  PIF_EXPECT_EQ(shows(h, "It looks heavy"), true);
  close_with(h, -1);
  PIF_EXPECT_EQ(h.world.message().active, false);
  h.gs->add_item(pif::symbol_hash("LEVER"), 1);
  push();
  close_with(h, -1);
  PIF_EXPECT_EQ(shows(h, "Would you like to use Strength?"), true);
  close_with(h, 0);
  close_with(h, -1);
  PIF_EXPECT_EQ(shows(h, "made it possible to move boulders around!"), true);
  PIF_EXPECT_EQ(h.gs->strength_used, true);
  close_with(h, -1);
  push();
  PIF_EXPECT_EQ(h.world.current()->ev[0].x, 3);
  h.run(40, 0);
  PIF_EXPECT_EQ(h.world.current()->ev[0].moving(), false);
}

PIF_TEST(world_repel_and_flutes) {
  Harness h;
  h.add(TestMap(1, 130, 1));
  h.init();
  h.world.start(1, 0, 0, kRight);
  char msg[160];
  GameState& gs = *h.gs;
  gs.add_item(pif::symbol_hash("REPEL"), 2);
  PIF_EXPECT_EQ(World::use_repel_or_flute(gs, pif::symbol_hash("REPEL"), "Repel", msg, sizeof msg), true);
  PIF_EXPECT_EQ(std::strcmp(msg, "You used a Repel."), 0);
  PIF_EXPECT_EQ(gs.repel, 100);
  World::use_repel_or_flute(gs, pif::symbol_hash("REPEL"), "Repel", msg, sizeof msg);
  PIF_EXPECT_EQ(std::strstr(msg, "still lingers") != nullptr, true);
  PIF_EXPECT_EQ(gs.item_quantity(pif::symbol_hash("REPEL")), 1);
  gs.repel = 2;
  h.frames_to_step(kRight);
  h.frames_to_step(kRight);
  h.run(2, 0);
  PIF_EXPECT_EQ(shows(h, "wore off! Would you like to use another one?"), true);
  close_with(h, 0);
  PIF_EXPECT_EQ(shows(h, "Which one"), true);
  close_with(h, 0);
  PIF_EXPECT_EQ(gs.repel, 100);
  close_with(h, -1);
  // Fusion Repel: every wild Pokémon is a fusion while it lasts.
  gs.repel = 0;
  gs.add_item(pif::symbol_hash("FUSIONREPEL"), 1);
  World::use_repel_or_flute(gs, pif::symbol_hash("FUSIONREPEL"), "Fusion Repel", msg, sizeof msg);
  PIF_EXPECT_EQ(gs.repel, 50);
  PIF_EXPECT_EQ(gs.switch_on(828), true);
  World::use_repel_or_flute(gs, pif::symbol_hash("BLACKFLUTE"), "Black Flute", msg, sizeof msg);
  PIF_EXPECT_EQ(gs.black_flute, true);
  World::use_repel_or_flute(gs, pif::symbol_hash("WHITEFLUTE"), "White Flute", msg, sizeof msg);
  PIF_EXPECT_EQ(gs.black_flute, false);
  PIF_EXPECT_EQ(gs.white_flute, true);
  PIF_EXPECT_EQ(World::use_repel_or_flute(gs, pif::symbol_hash("POTION"), "Potion", msg, sizeof msg), false);
}

PIF_TEST(world_escape_rope_bike_and_rod) {
  Harness h;
  h.terrain.flags[3] = kCanSurf | kCanFish;
  TestMap out(1, 8, 4), cave(2, 6, 4);
  out.flags = kMapCanBike;
  const uint16_t water = cave.add_tile({386, 0x0f, 0, 3, 0});
  cave.set(3, 1, 0, water);
  h.add(out);
  h.add(cave);
  h.init();
  h.world.start(1, 3, 2, kUp);
  const uint32_t rope = pif::symbol_hash("ESCAPEROPE"), bike = pif::symbol_hash("BICYCLE");
  h.gs->add_item(rope, 2);
  h.world.use_field_item(rope);
  PIF_EXPECT_EQ(shows(h, "Can't use that here."), true);
  close_with(h, -1);
  // Riding: a tile every 6 frames, and into a building on foot.
  h.world.use_field_item(bike);
  PIF_EXPECT_EQ(h.gs->bicycle, true);
  h.hold_until_moving(kRight);
  int n = 1;
  while (h.world.player().moving() && n < 60) h.run(1, 0), ++n;
  PIF_EXPECT_EQ(n, 6);
  Interpreter in;
  static const std::vector<uint8_t> code = ScriptAsm().end().finish();
  in.start(Script{code.data(), static_cast<uint16_t>(code.size())}, 1, 1);
  Value ret;
  h.world.call_native(Native::PbCaveEntrance, in, nullptr, 0, &ret);
  PIF_EXPECT_EQ(h.gs->escape_x, 3);  // the tile behind the player, facing away
  PIF_EXPECT_EQ(h.gs->escape_dir, int(kLeft));
  h.world.transfer(2, 2, 1, kRight);
  h.run(60, 0);
  PIF_EXPECT_EQ(h.world.current_map(), 2);
  PIF_EXPECT_EQ(h.gs->bicycle, false);
  h.world.use_field_item(bike);
  PIF_EXPECT_EQ(shows(h, "Can't use that here."), true);
  close_with(h, -1);
  // Fishing: pulling early loses the bite. No Pokémon here, so none ever comes.
  h.world.use_field_item(pif::symbol_hash("OLDROD"));
  PIF_EXPECT_EQ(h.world.fishing_dots(), 0);
  h.run(30, kLeft);
  PIF_EXPECT_EQ(h.world.player().x, 2);  // can't walk off meanwhile
  PIF_EXPECT_EQ(h.world.fishing_dots(), 1);
  h.press_a();
  PIF_EXPECT_EQ(shows(h, "Not even a nibble..."), true);
  PIF_EXPECT_EQ(h.world.fishing_dots(), -1);
  close_with(h, -1);
  h.world.use_field_item(rope);
  PIF_EXPECT_EQ(h.gs->item_quantity(rope), 1);
  close_with(h, -1);
  h.run(60, 0);
  PIF_EXPECT_EQ(h.world.current_map(), 1);
  PIF_EXPECT_EQ(h.world.player().x, 3);
  PIF_EXPECT_EQ(h.gs->escape_map, 0);
}

PIF_TEST(world_poke_radar_and_odd_items) {
  Harness h;
  h.terrain.flags[4] = kLandWildEncounters | kShowsGrassRustle;
  TestMap field(5, 20, 20);
  field.flags = kMapCanBike;
  const uint16_t grass = field.add_tile({384, 0, 0, 4, 0});
  for (int y = 0; y < 20; ++y)
    for (int x = 0; x < 20; ++x) field.set(x, y, 0, grass);
  field.flags = kMapOutdoor;  // the Sleeping Bag's
  h.add(field);
  h.init();
  h.world.start(5, 10, 10, kUp);
  const uint32_t radar = pif::symbol_hash("POKERADAR");
  // No wild Pok\xC3\xA9mon here.
  h.world.use_field_item(radar);
  PIF_EXPECT_EQ(shows(h, "Can't use that here."), true);
  close_with(h, -1);
  // Map 5's Land table: species 1, 100 %, Lv 2-4, with a step chance of 1 %.
  static const uint8_t enct[] = {1, 0, 0, 0, 5, 0, 1, 0, 12, 0, 0, 0, kEncLand, 1, 1, 0, 1, 0, 100, 2, 4, 0};
  pif::PackRecord r;
  r.data = enct;
  r.size = sizeof enct;
  h.world.set_encounter_data(r);
  pif::mon::Pokemon lead;
  lead.body = 9;
  lead.level = 50;
  lead.hp = 10;
  h.gs->party.add(lead);
  h.gs->mon_rng.state = 7;
  h.world.use_field_item(radar);
  PIF_EXPECT_EQ(shows(h, "1 you haven't seen yet."), true);
  close_with(h, -1);
  h.run(1, 0);
  PIF_EXPECT_EQ(h.gs->repel, 10);  // its own Repel: nothing but the shaking grass
  // All of it is grass, so a tile of the innermost ring shakes; walking around meets it soon.
  WildEncounter e;
  bool met = false;
  int uses = 0;
  for (int i = 0; i < 400 && !met; ++i) {
    static const int kRound[] = {kUp, kLeft, kDown, kDown, kRight, kRight, kUp, kUp, kLeft, kDown};
    if (i % 10 == 0 && !h.world.message().active) h.world.use_field_item(radar), ++uses;
    if (h.world.message().active) close_with(h, -1);
    h.frames_to_step(kRound[i % 10]);
    met = h.world.take_wild_encounter(&e);
  }
  PIF_EXPECT_EQ(met, true);
  PIF_EXPECT_EQ(e.species, 1u);
  PIF_EXPECT_EQ(uses > 0, true);
  // Winning keeps the chain going, running away ends it and the Repel.
  BattleRequest b;
  b.kind = BattleRequest::Kind::Wild;
  b.species = 1;
  b.level = 3;
  h.world.finish_battle(b, 1);
  PIF_EXPECT_EQ(h.gs->repel > 0, true);
  h.world.finish_battle(b, 3);
  PIF_EXPECT_EQ(h.gs->repel, 0);
  // The Odd Keystone counts; the Sleeping Bag moves the clock on.
  h.gs->set_variable(252, 100);
  h.world.use_field_item(pif::symbol_hash("ODDKEYSTONE"));
  PIF_EXPECT_EQ(shows(h, "Voices can be heard"), true);
  close_with(h, -1);
  PIF_EXPECT_EQ(shows(h, "Bring... us... 8... spirits"), true);
  close_with(h, -1);
  h.world.use_field_item(pif::symbol_hash("SLEEPINGBAG"));
  PIF_EXPECT_EQ(shows(h, "Sleep for how long?"), true);
  close_with(h, 1);
  PIF_EXPECT_EQ(shows(h, "slept for a while"), true);
  PIF_EXPECT_EQ(h.gs->variable(79), 6 * 3600);
  close_with(h, -1);
  PIF_EXPECT_EQ(shows(h, "06:00 AM on Thursday"), true);
  close_with(h, -1);
}
