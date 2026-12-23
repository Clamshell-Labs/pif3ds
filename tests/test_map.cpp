#include <vector>

#include "core/pack.h"
#include "pack_builder.h"
#include "test.h"
#include "world/map.h"

using namespace pif::world;
using pif::test::PackBuilder;

namespace {

// 3x1 map. Local tiles:
//  0: raw 0   (empty; RMXP gives tile 0 priority 5, passage 0)
//  1: raw 384 grass floor, passable, priority 0
//  2: raw 385 rock, blocks all (0x0f)
//  3: raw 386 fence top: blocks only "up" (0x08), priority 0
//  4: raw 387 bridge tile (terrain 4), passage 0x0f, priority 0
//  5: raw 48  animated water (terrain 7), passage 0x0f
struct Fixture {
  std::vector<uint8_t> bytes;
  pif::PackView pack;
  TerrainTable terrain;
  MapData map;
};

void ttab(std::vector<uint8_t>& t, uint16_t raw, uint8_t pass, uint8_t prio, uint8_t ter, uint8_t flags, uint16_t ref) {
  PackBuilder::push16(t, raw);
  t.push_back(pass);
  t.push_back(prio);
  t.push_back(ter);
  t.push_back(flags);
  PackBuilder::push16(t, ref);
}

bool build(Fixture& f, const uint16_t (&layer0)[3], const uint16_t (&layer1)[3]) {
  std::vector<uint8_t> hdr;
  for (uint16_t v : {uint16_t(1), uint16_t(3), uint16_t(1), uint16_t(23), uint16_t(6), uint16_t(4), uint16_t(32),
                     uint16_t(8), uint16_t(1), uint16_t(2), uint16_t(3), uint16_t(0)})
    PackBuilder::push16(hdr, v);
  std::vector<uint8_t> lay;
  for (uint16_t v : layer0) PackBuilder::push16(lay, v);
  for (uint16_t v : layer1) PackBuilder::push16(lay, v);
  for (int i = 0; i < 3; ++i) PackBuilder::push16(lay, 0);
  std::vector<uint8_t> t;
  ttab(t, 0, 0, 5, 0, kTileEmpty, kNoRef);
  ttab(t, 384, 0x00, 0, 0, 0, 0);
  ttab(t, 385, 0x0f, 0, 0, 0, 1);
  ttab(t, 386, 0x08, 0, 0, 0, 2);
  ttab(t, 387, 0x0f, 0, 4, 0, 3);
  ttab(t, 48, 0x0f, 0, 7, kTileAnim, 0);
  std::vector<uint8_t> anim;
  for (uint16_t v : {uint16_t(0), uint16_t(2), uint16_t(250), uint16_t(0)}) PackBuilder::push16(anim, v);
  std::vector<uint8_t> anfr;
  PackBuilder::push16(anfr, 1);
  PackBuilder::push16(anfr, 3);
  f.bytes = PackBuilder(2)
                .add("MHDR", hdr)
                .add("NAME", {'T', 'e', 's', 't'})
                .add("LAYR", lay)
                .add("TTAB", t)
                .add("ANIM", anim)
                .add("ANFR", anfr)
                .add("ATLS", std::vector<uint8_t>(32 * 8 * 4, 0))
                .add("DIVE", {9, 0, 7, 0, 3, 0, 1, 0, 0b010})  // down to 9, up to 7; deep water above x=1
                .build();
  f.terrain.flags[4] = kBridge;
  f.terrain.flags[7] = kCanSurf | kCanFish;
  if (f.pack.open(f.bytes.data(), f.bytes.size(), pif::PackKind::Map) != pif::PackError::None) return false;
  return f.map.load(f.pack, &f.terrain) == MapError::None;
}

}  // namespace

PIF_TEST(map_loads_header_and_name) {
  Fixture f;
  PIF_EXPECT_EQ(build(f, {1, 1, 1}, {0, 0, 0}), true);
  PIF_EXPECT_EQ(f.map.width(), 3);
  PIF_EXPECT_EQ(f.map.height(), 1);
  PIF_EXPECT_EQ(f.map.tileset_id(), 23);
  PIF_EXPECT_EQ(f.map.name()[0], 'T');
}

PIF_TEST(map_dive_record) {
  Fixture f;
  PIF_EXPECT_EQ(build(f, {1, 1, 1}, {0, 0, 0}), true);
  PIF_EXPECT_EQ(f.map.dive_below(), 9);
  PIF_EXPECT_EQ(f.map.dive_above(), 7);
  PIF_EXPECT_EQ(f.map.can_surface(0, 0), false);
  PIF_EXPECT_EQ(f.map.can_surface(1, 0), true);
  PIF_EXPECT_EQ(f.map.can_surface(3, 0), false);
}

PIF_TEST(map_passability_follows_rmxp_layer_rules) {
  Fixture f;
  // Floor everywhere on layer 0; rock on layer 1 at x=2.
  PIF_EXPECT_EQ(build(f, {1, 1, 1}, {0, 0, 2}), true);
  PassState s;
  PIF_EXPECT_EQ(f.map.can_move(0, 0, kRight, s), true);
  PIF_EXPECT_EQ(f.map.can_move(1, 0, kRight, s), false);  // rock blocks
  PIF_EXPECT_EQ(f.map.can_move(0, 0, kLeft, s), false);   // off the map
}

PIF_TEST(map_directional_passage_bits) {
  Fixture f;
  PIF_EXPECT_EQ(build(f, {1, 3, 1}, {0, 0, 0}), true);
  PassState s;
  // Tile 3 blocks only "up" (bit 8): entering from the left means its left edge (bit 2) is checked.
  PIF_EXPECT_EQ(f.map.can_move(0, 0, kRight, s), true);
  PIF_EXPECT_EQ(f.map.player_passable(1, 0, kUp, s), false);
  PIF_EXPECT_EQ(f.map.player_passable(1, 0, kDown, s), true);
}

PIF_TEST(map_bridge_and_surf_state) {
  Fixture f;
  PIF_EXPECT_EQ(build(f, {1, 5, 1}, {0, 4, 0}), true);  // water under a bridge tile at x=1
  PassState s;
  // Not on the bridge: bridge tile is skipped, the water below blocks.
  PIF_EXPECT_EQ(f.map.can_move(0, 0, kRight, s), false);
  s.bridge = 1;  // on the bridge: the bridge tile's own passage decides (0x0f blocks)
  PIF_EXPECT_EQ(f.map.can_move(0, 0, kRight, s), false);
  s.bridge = 0;
  s.surfing = true;  // surfing: water becomes passable
  PIF_EXPECT_EQ(f.map.player_passable(1, 0, kLeft, s), true);
}

PIF_TEST(map_animation_frame_selection) {
  Fixture f;
  PIF_EXPECT_EQ(build(f, {5, 1, 1}, {0, 0, 0}), true);
  const TileInfo water = f.map.tile(f.map.cell(0, 0, 0));
  PIF_EXPECT_EQ(f.map.atlas_for(water, 0), 1);
  PIF_EXPECT_EQ(f.map.atlas_for(water, 249), 1);
  PIF_EXPECT_EQ(f.map.atlas_for(water, 250), 3);
  PIF_EXPECT_EQ(f.map.atlas_for(water, 500), 1);
  PIF_EXPECT_EQ(f.map.atlas_for(f.map.tile(0), 0), kNoRef);
}

PIF_TEST(map_rejects_out_of_range_refs) {
  Fixture f;
  PIF_EXPECT_EQ(build(f, {9, 1, 1}, {0, 0, 0}), false);  // local index 9 >= 6 tiles
}
