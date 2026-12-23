// The town map: its data, its screen, and Fly, Dig and the Teleporter.
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/bytes.h"
#include "core/symbol.h"
#include "fixture_files.h"
#include "map_builder.h"
#include "screens/bag.h"
#include "screens/party.h"
#include "screens/town_map.h"
#include "test.h"
#include "ui/touch.h"
#include "world/world.h"

using namespace pif;
using namespace pif::ui;
using namespace pif::world;
using screens::TownMapScreen;

namespace {
class TextPainter : public Painter {
 public:
  void rect(float, float, float, float, uint32_t, float) override {}
  void text(float, float, const char* s, float, uint32_t, Align, float) override { texts.emplace_back(s); }
  float text_width(const char* s, float scale) override { return std::strlen(s) * 12.0f * scale; }
  void battler(int, float, float, float, bool, float) override {}
  bool has(const char* s) const {
    for (const auto& t : texts)
      if (t.find(s) != std::string::npos) return true;
    return false;
  }
  std::vector<std::string> texts;
};

struct Driver {
  TextPainter p;
  Ui ui;
  TouchTracker tt;
  BottomStack stack;
  void step(Act a = Act::None) {
    InputFrame f;
    f.act = a;
    f.touch = tt.touch();
    p.texts.clear();
    ui.begin(f, p);
    stack.update(ui);
    ui.end();
    if (Screen* s = stack.top()) s->draw_top(p);
    if (tt.touch().released) tt.feed(false, 0, 0);
  }
  void tap(int x, int y) {
    tt.feed(true, x, y);
    step();
    tt.feed(true, x, y);
    step();
    tt.feed(false, 0, 0);
    step();
  }
  void tap_square(const TownMapScreen& s, int x, int y) { tap(s.screen_x(x) + 4, s.screen_y(y) + 4); }
};

// The fixture's data.pak: Fixture Town (25,3) and North (30,3), where Fly
// lands, and a cave (25,9), where it doesn't.
struct Data {
  std::vector<uint8_t> bytes;
  PackView pack;
  ScriptData scripts;
  mon::MonData mons;
  bool load() {
    const char* dir = std::getenv("PIF_FIXTURE_DIR");
    return dir && fixture::read_all((std::string(dir) + "/data.pak").c_str(), bytes) &&
           pack.open(bytes.data(), bytes.size(), PackKind::Data) == PackError::None && scripts.load(pack) && mons.load(pack);
  }
};
Data g_data;
GameState g_gs;

void visit(int map) { g_gs.visited[map >> 3] |= static_cast<uint8_t>(1 << (map & 7)); }

void at_fixture_town(bool been_north) {
  g_gs = GameState{};
  g_gs.badges = 1;
  g_gs.outdoor = true;
  g_gs.town_x = 25;
  g_gs.town_y = 3;
  visit(1);
  if (been_north) visit(2);
}

class MemSource : public PackSource {
 public:
  Blob read_map(int id, Arena& arena) override {
    for (const auto& m : maps) {
      if (m.id != id) continue;
      const std::vector<uint8_t> b = m.build();
      void* p = arena.alloc(b.size());
      if (!p) return {};
      std::memcpy(p, b.data(), b.size());
      return Blob{static_cast<const uint8_t*>(p), b.size()};
    }
    return {};
  }
  std::vector<test::TestMap> maps;
};

struct Outside {
  static constexpr size_t kSlot = 256 * 1024;
  MemSource src;
  TerrainTable terrain;
  std::unique_ptr<GameState> gs{new GameState()};
  std::vector<uint8_t> mem = std::vector<uint8_t>(World::kMaxSlots * kSlot + 16);
  World world;
  Outside() {
    test::TestMap town(1, 8, 6), cave(2, 6, 4);
    town.flags = kMapOutdoor;
    src.maps = {town, cave};
    auto* p = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(mem.data()) + 15) & ~uintptr_t(15));
    PIF_EXPECT_EQ(world.init(p, World::kMaxSlots * kSlot, &src, &terrain, gs.get()), true);
    gs->badges = 1;
  }
  void run(int n) {
    for (int i = 0; i < n; ++i) world.update(PlayerInput{});
  }
  bool shows(const char* s) {
    if (!world.message().active) run(2);
    return world.message().active && std::strstr(world.message().text, s) != nullptr;
  }
};
}  // namespace

PIF_TEST(town_map_record_places_and_maps) {
  if (!g_data.load()) return;
  const TownMap& m = g_data.scripts.town_map();
  PIF_EXPECT_EQ(m.count(), 3);  // the one off the map is left out
  TownMap::Place p;
  PIF_EXPECT_EQ(m.get(m.at(30, 3), &p), true);
  PIF_EXPECT_EQ(std::strcmp(p.name, "North"), 0);
  PIF_EXPECT_EQ(std::strcmp(p.detail, "Old Tower"), 0);
  PIF_EXPECT_EQ(p.map, 2);
  PIF_EXPECT_EQ(m.at(1, 1), -1);
  int x = 0, y = 0;
  PIF_EXPECT_EQ(m.locate(2, &x, &y), true);
  PIF_EXPECT_EQ(x, 30);
  PIF_EXPECT_EQ(m.locate(3, &x, &y), false);
  // Damage: cut off anywhere, it is refused or stays inside the record.
  const PackRecord whole = g_data.pack.find(fourcc("TMAP"));
  for (uint32_t n = 0; n < whole.size; ++n) {
    const std::vector<uint8_t> cut(whole.data, whole.data + n);
    PackRecord r = whole;
    r.data = cut.data();
    r.size = n;
    TownMap t;
    t.load(r);
    for (int i = 0; t.get(i, &p); ++i) PIF_EXPECT_EQ(std::strlen(p.name) <= whole.size, true);
    t.locate(1, &x, &y);
  }
}

PIF_TEST(town_map_screen_views_every_square) {
  if (!g_data.load()) return;
  at_fixture_town(false);
  static TownMapScreen scr;
  scr.init(&g_data.scripts.town_map(), &g_gs);
  scr.open(TownMapScreen::Mode::View, "Town Map");
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Fixture Town"), true);
  PIF_EXPECT_EQ(dr.p.has("You are here"), true);
  dr.step(Act::Right);
  PIF_EXPECT_EQ(scr.cursor_x(), 26);
  PIF_EXPECT_EQ(dr.p.has("---"), true);
  dr.tap_square(scr, 25, 9);
  PIF_EXPECT_EQ(scr.cursor_y(), 9);
  PIF_EXPECT_EQ(dr.p.has("Fixture Cave"), true);
  // Johto stays hidden: the cursor stops at Kanto's edge.
  for (int i = 0; i < 40; ++i) dr.step(Act::Left);
  PIF_EXPECT_EQ(scr.cursor_x(), 22);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  TownMap::Place to;
  PIF_EXPECT_EQ(scr.chosen(&to), false);
  // Once there, it scrolls all the way.
  visit(248);
  scr.open(TownMapScreen::Mode::View, "Town Map");
  dr.stack.push(&scr, dr.ui);
  for (int i = 0; i < 60; ++i) dr.step(Act::Left);
  PIF_EXPECT_EQ(scr.cursor_x(), 0);
}

PIF_TEST(party_flies_to_a_town_it_has_been_to) {
  if (!g_data.load()) return;
  at_fixture_town(false);
  mon::Rng rng;
  mon::Pokemon a;
  mon::create_pokemon(g_data.mons, 2, 9, 1, rng, &a);
  a.moves[0] = static_cast<uint16_t>(g_data.mons.move_by_hash(symbol_hash("FLY")));
  g_gs.party.add(a);
  static TownMapScreen map;
  static screens::PartyScreen party;
  map.init(&g_data.scripts.town_map(), &g_gs);
  party.set_state(&g_gs, &map);
  party.open(&g_data.mons, &g_gs.party, nullptr, nullptr, "Red", 1);
  Driver dr;
  dr.stack.push(&party, dr.ui);
  dr.step();
  const auto fly = [&] {
    dr.tap(screens::PartyScreen::card_rect(0).cx(), screens::PartyScreen::card_rect(0).cy());
    dr.tap(screens::PartyScreen::move_rect(0).cx(), screens::PartyScreen::move_rect(0).cy());
  };
  // Indoors, it says why not.
  g_gs.outdoor = false;
  fly();
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Can't use that here."), true);
  dr.step(Act::Confirm);
  g_gs.outdoor = true;
  // Only towns the player has been to: not North, and B goes back to the party.
  fly();
  PIF_EXPECT_EQ(dr.stack.top() == &map, true);
  dr.step(Act::Right);
  PIF_EXPECT_EQ(map.cursor_x(), 25);
  dr.step(Act::Cancel);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &party, true);
  PIF_EXPECT_EQ(g_gs.field_move.move, 0u);
  // Once there, the D-pad goes to it and A flies.
  visit(2);
  fly();
  dr.step(Act::Right);
  PIF_EXPECT_EQ(map.cursor_x(), 30);
  dr.step(Act::NextPage);
  PIF_EXPECT_EQ(map.cursor_x(), 25);
  dr.step(Act::PrevPage);
  PIF_EXPECT_EQ(map.cursor_x(), 30);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(g_gs.field_move.move, symbol_hash("FLY"));
  PIF_EXPECT_EQ(g_gs.field_move.map, 2);
  PIF_EXPECT_EQ(g_gs.field_move.x, 1);
  // By touch: a tap picks the town, a second one flies.
  g_gs.field_move = GameState::FieldMove{};
  party.open(&g_data.mons, &g_gs.party, nullptr, nullptr, "Red", 1);
  dr.stack.push(&party, dr.ui);
  fly();
  dr.tap_square(map, 30, 3);
  PIF_EXPECT_EQ(dr.stack.top() == &map, true);
  dr.tap_square(map, 30, 3);
  dr.step();
  PIF_EXPECT_EQ(g_gs.field_move.map, 2);
}

PIF_TEST(world_flies_and_digs) {
  Outside o;
  PIF_EXPECT_EQ(o.world.start(1, 2, 2, kUp), true);
  o.run(2);
  PIF_EXPECT_EQ(o.gs->outdoor, true);
  o.gs->escape_map = 9;
  o.gs->set_variable(291, 4);
  o.gs->field_move = {symbol_hash("TELEPORTER"), -1, 1, 5, 3};
  o.world.use_field_move();
  PIF_EXPECT_EQ(o.shows("used the teleporter!"), true);
  o.world.close_message(-1);
  o.run(90);
  PIF_EXPECT_EQ(o.world.player().x, 5);
  PIF_EXPECT_EQ(o.world.player().y, 3);
  PIF_EXPECT_EQ(o.world.player().dir, int(kDown));
  PIF_EXPECT_EQ(o.gs->escape_map, 0);
  PIF_EXPECT_EQ(o.gs->variable(291), 0);
  // In a cave: no Fly, and Dig leads back out.
  o.world.transfer(2, 2, 1, kUp);
  o.run(90);
  PIF_EXPECT_EQ(o.gs->outdoor, false);
  o.gs->field_move = {symbol_hash("FLY"), 0, 1, 5, 3};
  o.world.use_field_move();
  PIF_EXPECT_EQ(o.shows("Can't use that here."), true);
  o.world.close_message(-1);
  o.run(5);
  o.gs->escape_map = 1;
  o.gs->escape_x = 3;
  o.gs->escape_y = 2;
  o.gs->escape_dir = kDown;
  o.gs->field_move = {symbol_hash("DIG"), 0, 0, 0, 0};
  o.world.use_field_move();
  PIF_EXPECT_EQ(o.shows("escape from here"), true);
  o.world.close_message(0);
  PIF_EXPECT_EQ(o.shows("used Dig!"), true);
  o.world.close_message(-1);
  o.run(90);
  PIF_EXPECT_EQ(o.world.current_map(), 1);
  PIF_EXPECT_EQ(o.world.player().x, 3);
}
