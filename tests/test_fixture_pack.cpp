// Contract test: load packs written by the Ruby exporter's synthetic fixture
// (tools/exporter/test/test_exporter.rb). `make test` generates them into
// build/test-fixture first; if Ruby is unavailable the test is skipped.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/bytes.h"
#include "core/pack.h"
#include "fixture_files.h"
#include "test.h"
#include "world/charset.h"
#include "world/events.h"
#include "world/map.h"
#include "world/world.h"

using fixture::DirSource;
using fixture::read_all;

PIF_TEST(fixture_packs_from_ruby_exporter_load) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) {
    std::printf("  skip: PIF_FIXTURE_DIR not set\n");
    return;
  }
  char path[512];
  std::vector<uint8_t> data_bytes, map_bytes;
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  PIF_EXPECT_EQ(read_all(path, data_bytes), true);
  std::snprintf(path, sizeof path, "%s/map_001.pak", dir);
  PIF_EXPECT_EQ(read_all(path, map_bytes), true);
  if (data_bytes.empty() || map_bytes.empty()) return;

  pif::PackView data, mp;
  PIF_EXPECT_EQ(static_cast<int>(data.open(data_bytes.data(), data_bytes.size(), pif::PackKind::Data)), 0);
  PIF_EXPECT_EQ(static_cast<int>(mp.open(map_bytes.data(), map_bytes.size(), pif::PackKind::Map)), 0);
  pif::world::TerrainTable terrain;
  const pif::PackRecord terr = data.find(pif::fourcc("TERR"));
  PIF_EXPECT_EQ(terr.size, 64u * 4u);
  for (int i = 0; i < pif::world::kTerrainSlots; ++i) terrain.flags[i] = pif::rd32(terr.data + i * 4);
  PIF_EXPECT_EQ(terrain.get(7) & pif::world::kCanSurf, pif::world::kCanSurf);

  pif::world::MapData map;
  PIF_EXPECT_EQ(static_cast<int>(map.load(mp, &terrain)), 0);
  PIF_EXPECT_EQ(map.width(), 4);
  PIF_EXPECT_EQ(map.height(), 3);
  using namespace pif::world;
  PassState s;
  // Fixture layout (layer 0): grass, water, rock, lossy / grass row / grass row.
  PIF_EXPECT_EQ(map.can_move(0, 0, kDown, s), true);
  PIF_EXPECT_EQ(map.can_move(0, 0, kRight, s), false);  // into water
  PIF_EXPECT_EQ(map.can_move(1, 1, kUp, s), false);
  s.surfing = true;
  PIF_EXPECT_EQ(map.player_passable(1, 0, kLeft, s), true);
  // The high-priority tile sits on layer 1 at (0,1).
  PIF_EXPECT_EQ(map.tile(map.cell(0, 1, 1)).priority, 1);
  PIF_EXPECT_EQ(map.terrain_flags(0, 0, 0) & kLandWildEncounters, kLandWildEncounters);

  // M3 records.
  PIF_EXPECT_EQ(map.snap_edges(), true);
  PIF_EXPECT_EQ(map.connection_count(), 1);
  PIF_EXPECT_EQ(map.connection(0).map_id, 2);
  PIF_EXPECT_EQ(map.connection(0).dy, -2);
  CharAtlas chars;
  PIF_EXPECT_EQ(chars.load(mp), true);
  PIF_EXPECT_EQ(chars.sheet_count(), 1);
  PIF_EXPECT_EQ(chars.sheet(0).frame_h, 12);
  EventTable ev;
  PIF_EXPECT_EQ(ev.load(mp, map.tile_count(), chars.sheet_count()), true);
  PIF_EXPECT_EQ(ev.count(), 6);
  GameState gs;
  const int door = ev.active_page(1, 1, gs);
  PIF_EXPECT_EQ(door, 1);
  PIF_EXPECT_EQ(ev.script(door).base[0], uint8_t(Op::GetSw));
  gs.set_switch(7, true);
  PIF_EXPECT_EQ(ev.active_page(1, 1, gs), 2);

  CharAtlas player;
  PIF_EXPECT_EQ(player.load(data), true);
  PIF_EXPECT_EQ(player.sheet_count(), 40);
}


PIF_TEST(fixture_world_walks_through_exported_door) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) {
    std::printf("  skip: PIF_FIXTURE_DIR not set\n");
    return;
  }
  using namespace pif::world;
  DirSource src(dir);
  TerrainTable terrain;
  static GameState gs;
  static uint8_t mem[World::kMaxSlots * 128 * 1024] alignas(16);
  World w;
  PIF_EXPECT_EQ(w.init(mem, sizeof mem, &src, &terrain, &gs), true);
  PIF_EXPECT_EQ(w.start(1, 0, 1, kDown), true);
  // Map 2 (north) is loaded as a neighbour.
  int slot = -1, lx = 0, ly = 0;
  PIF_EXPECT_EQ(w.locate(0, -1, &slot, &lx, &ly), true);
  PIF_EXPECT_EQ(ly, 1);
  // The NPC at (3,2) blocks; the sign tile event at (2,2) blocks like a rock.
  PIF_EXPECT_EQ(w.player_can_pass(3, 1, kDown), false);
  PIF_EXPECT_EQ(w.player_can_pass(2, 1, kDown), false);
  PlayerInput in;
  in.dir = kDown;
  for (int i = 0; i < 40 && !w.transferring(); ++i) w.update(in);
  PIF_EXPECT_EQ(w.transferring(), true);
  in.dir = 0;
  for (int i = 0; i < World::kFadeFrames; ++i) w.update(in);
  PIF_EXPECT_EQ(w.current()->map_id, 2);
  PIF_EXPECT_EQ(w.player().x, 2);
  PIF_EXPECT_EQ(w.player().y, 1);
  PIF_EXPECT_EQ(w.player().dir, int(kUp));
}

PIF_TEST(fixture_exported_talker_runs_in_the_interpreter) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) {
    std::printf("  skip: PIF_FIXTURE_DIR not set\n");
    return;
  }
  using namespace pif::world;
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  static std::vector<uint8_t> data;
  PIF_EXPECT_EQ(read_all(path, data), true);
  pif::PackView dp;
  PIF_EXPECT_EQ(dp.open(data.data(), data.size(), pif::PackKind::Data) == pif::PackError::None, true);
  static ScriptData sd;
  PIF_EXPECT_EQ(sd.load(dp), true);
  // Every native the exporter can emit is implemented by name.
  const pif::PackRecord natv = dp.find(pif::fourcc("NATV"));
  const int names = pif::rd16(natv.data);
  for (int i = 0; i < names; ++i) PIF_EXPECT_EQ(sd.native(i) != Native::Unknown, true);
  PIF_EXPECT_EQ(std::strcmp(sd.item_name(symbol_hash("POTION")), "Potion"), 0);
  PIF_EXPECT_EQ(sd.is_script_switch(30), true);

  DirSource src(dir);
  TerrainTable terrain;
  static GameState gs;
  static uint8_t mem[World::kMaxSlots * 128 * 1024] alignas(16);
  static World w;
  PIF_EXPECT_EQ(w.init(mem, sizeof mem, &src, &terrain, &gs, &sd), true);
  PIF_EXPECT_EQ(w.start(1, 2, 1, kRight), true);
  // Script switch 30 is s:tsOff?("A"): true for an event without temp switches.
  PIF_EXPECT_EQ(w.switch_value(30, 1, 5), true);
  PlayerInput a;
  a.action = true;
  PlayerInput idle;
  w.update(a);
  PIF_EXPECT_EQ(std::strcmp(w.message().text, "Hi Red! Pick one."), 0);
  PIF_EXPECT_EQ(w.message().choice_count, 2);
  w.close_message(1);  // "Blue": variable 11 = 42
  w.update(idle);
  PIF_EXPECT_EQ(gs.variable(11), 42);
  PIF_EXPECT_EQ(gs.variable(12), 7);
  PIF_EXPECT_EQ(gs.self_switch(1, 5, 0), true);
  PIF_EXPECT_EQ(std::strcmp(w.message().text, "You obtained a \x01" "1Potion\x01" "0!"), 0);
  PIF_EXPECT_EQ(gs.item_quantity(symbol_hash("POTION")), 1);
  w.close_message(-1);
  for (int i = 0; i < 3; ++i) w.update(idle);
  // The untranslated call was reported; the route turned the event up.
  PIF_EXPECT_EQ(std::strstr(w.status(), "not supported yet") != nullptr, true);
  int slot, ev;
  PIF_EXPECT_EQ(w.find_event(1, 5, &slot, &ev), true);
  PIF_EXPECT_EQ(std::strcmp(w.message().text, "From a common event."), 0);
  w.close_message(-1);
  w.update(idle);
  PIF_EXPECT_EQ(gs.switch_on(20), true);
  PIF_EXPECT_EQ(w.event_running(), false);
  w.update(idle);
  PIF_EXPECT_EQ(w.slot(slot).ev[ev].page, w.slot(slot).events.event(ev).first_page + 1);
}
