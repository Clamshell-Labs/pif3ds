#pragma once
// Test-only builder for synthetic map packs (MHDR/LAYR/TTAB/ATLS/EVNT/ESCR/CONN/CHDR/CHTX).
#include <cstring>
#include <cstdint>
#include <vector>

#include "pack_builder.h"
#include "world/events.h"
#include "world/map.h"

namespace pif::test {

struct TestTile {
  uint16_t raw;
  uint8_t passage, priority, terrain, flags;
};

struct TestPage {
  uint8_t cond = 0, self_ch = 0;
  uint16_t sw1 = 0, sw2 = 0, var = 0, var_value = 0;
  uint16_t sheet = world::kNoSheet, tile = 0xFFFF;
  uint8_t dir = 2, pattern = 0, trigger = 0, flags = world::kPageWalkAnime;
  uint8_t move_speed = 3, move_type = 0, move_freq = 3;
  std::vector<uint8_t> script;  // bytecode blob (script_builder.h); empty = no commands
  std::vector<uint8_t> route;   // autonomous route (flags + commands + 0), appended to the blob
};

struct TestEvent {
  uint16_t id;
  int16_t x, y;
  std::vector<TestPage> pages;
  uint8_t sight = 0;
};

struct TestMap {
  uint16_t id = 1;
  int w = 4, h = 4;
  // Local tile indices per layer (layer 0 filled with 1 = floor by default).
  std::vector<uint16_t> layer[3];
  // Local tile table; index 0 = empty tile 0, 1 = floor.
  std::vector<TestTile> tiles = {{0, 0, 5, 0, world::kTileEmpty}, {384, 0, 0, 0, 0}};
  std::vector<TestEvent> events;
  std::vector<world::Connection> conns;
  int sheets = 0;  // character sheets of 8x8 frames
  uint16_t flags = 0;
  const char* name = "M";
  int weather = 0, weather_chance = 0;  // MWTH when set

  TestMap(uint16_t id_, int w_, int h_) : id(id_), w(w_), h(h_) {
    for (auto& l : layer) l.assign(static_cast<size_t>(w * h), 0);
    layer[0].assign(static_cast<size_t>(w * h), 1);
  }
  uint16_t add_tile(TestTile t) {
    tiles.push_back(t);
    return static_cast<uint16_t>(tiles.size() - 1);
  }
  void set(int x, int y, int l, uint16_t local) { layer[l][static_cast<size_t>(y * w + x)] = local; }

  std::vector<uint8_t> build() const {
    using P = PackBuilder;
    std::vector<uint8_t> hdr;
    const uint16_t atlas_tiles = static_cast<uint16_t>(tiles.size());
    for (uint16_t v : {id, uint16_t(w), uint16_t(h), uint16_t(1), uint16_t(tiles.size()), atlas_tiles,
                       uint16_t(512), uint16_t(16), uint16_t(0), uint16_t(0), uint16_t(3), flags})
      P::push16(hdr, v);
    std::vector<uint8_t> lay;
    for (const auto& l : layer)
      for (uint16_t v : l) P::push16(lay, v);
    std::vector<uint8_t> tt;
    for (size_t i = 0; i < tiles.size(); ++i) {
      const TestTile& t = tiles[i];
      P::push16(tt, t.raw);
      tt.push_back(t.passage);
      tt.push_back(t.priority);
      tt.push_back(t.terrain);
      tt.push_back(t.flags);
      P::push16(tt, (t.flags & world::kTileEmpty) ? world::kNoRef : static_cast<uint16_t>(i));
    }
    std::vector<uint8_t> ev, pages;
    uint16_t page_count = 0;
    for (const TestEvent& e : events) {
      P::push16(ev, e.id);
      P::push16(ev, static_cast<uint16_t>(e.x));
      P::push16(ev, static_cast<uint16_t>(e.y));
      P::push16(ev, page_count);
      P::push16(ev, static_cast<uint16_t>(e.pages.size()));
      P::push16(ev, e.sight);
      for (const TestPage& p : e.pages) {
        pages.push_back(p.cond);
        pages.push_back(p.self_ch);
        for (uint16_t v : {p.sw1, p.sw2, p.var, p.var_value, p.sheet, p.tile}) P::push16(pages, v);
        for (uint8_t v : {p.dir, p.pattern, uint8_t(255), p.trigger, p.move_type, p.move_speed, p.move_freq, p.flags})
          pages.push_back(v);
        for (int k = 0; k < 10; ++k) pages.push_back(0);
        ++page_count;
      }
    }
    std::vector<uint8_t> evnt;
    P::push16(evnt, static_cast<uint16_t>(events.size()));
    P::push16(evnt, page_count);
    for (int i = 0; i < 4; ++i) evnt.push_back(0);
    evnt.insert(evnt.end(), ev.begin(), ev.end());
    evnt.insert(evnt.end(), pages.begin(), pages.end());
    // ESCR: per page {u32 offset, u16 length, u16 route address}, then blobs.
    std::vector<uint8_t> escr, blobs;
    P::push16(escr, page_count);
    P::push16(escr, 0);
    const uint32_t base = 4 + 8u * page_count;
    for (const TestEvent& e : events) {
      for (const TestPage& p : e.pages) {
        std::vector<uint8_t> blob = p.script.empty() ? std::vector<uint8_t>{0} : p.script;
        uint16_t route_addr = 0xFFFF;
        if (!p.route.empty()) {
          route_addr = static_cast<uint16_t>(blob.size());
          blob.insert(blob.end(), p.route.begin(), p.route.end());
        }
        P::push32(escr, base + static_cast<uint32_t>(blobs.size()));
        P::push16(escr, static_cast<uint16_t>(blob.size()));
        P::push16(escr, route_addr);
        blobs.insert(blobs.end(), blob.begin(), blob.end());
      }
    }
    escr.insert(escr.end(), blobs.begin(), blobs.end());
    std::vector<uint8_t> conn;
    P::push16(conn, static_cast<uint16_t>(conns.size()));
    P::push16(conn, 0);
    for (const auto& c : conns) {
      P::push16(conn, c.map_id);
      P::push16(conn, static_cast<uint16_t>(c.dx));
      P::push16(conn, static_cast<uint16_t>(c.dy));
      P::push16(conn, 0);
    }
    PackBuilder b(2);
    b.add("MHDR", hdr).add("NAME", std::vector<uint8_t>(name, name + std::strlen(name))).add("LAYR", lay).add("TTAB", tt)
        .add("ATLS", std::vector<uint8_t>(512 * 16 * 4, 0)).add("EVNT", evnt).add("ESCR", escr).add("CONN", conn);
    if (weather) {
      std::vector<uint8_t> w4;
      P::push16(w4, static_cast<uint16_t>(weather));
      P::push16(w4, static_cast<uint16_t>(weather_chance));
      b.add("MWTH", w4);
    }
    if (sheets > 0) {
      // Sheets of 8x8 frames (32x32 each), two per atlas row.
      const uint16_t ah = static_cast<uint16_t>(32 * ((sheets + 1) / 2));
      std::vector<uint8_t> chdr;
      for (uint16_t v : {uint16_t(64), ah, uint16_t(sheets), uint16_t(0)}) P::push16(chdr, v);
      for (int i = 0; i < sheets; ++i)
        for (uint16_t v : {uint16_t((i % 2) * 32), uint16_t((i / 2) * 32), uint16_t(8), uint16_t(8)})
          P::push16(chdr, v);
      b.add("CHDR", chdr).add("CHTX", std::vector<uint8_t>(64u * ah * 4, 0));
    }
    return b.build();
  }
};

}  // namespace pif::test
