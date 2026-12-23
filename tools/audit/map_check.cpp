// pif_map_check: reads every map pack the way the console does and checks how
// the maps hang together: each transfer lands on a map that exists, inside it,
// on a tile the player can leave; each connection joins two walkable edges;
// and each map, with its neighbours, fits the runtime's memory.
// With --walk it also plays every door, stair and warp the player can use in a
// new game: walks into it with the real World and checks where they come out.
//   pif_map_check PACK_DIR [--from MAP] [--walk] [--untranslated LIST] [--verbose]
// --untranslated LIST prints what the event compiler could not translate on
// those maps (commas and ranges; "all" for every map), most frequent first.
// Exit 1 if a transfer or connection reachable from the start map is broken.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/arena.h"
#include "core/bytes.h"
#include "core/pack.h"
#include "core/swizzle.h"
#include "platform/file.h"
#include "world/charset.h"
#include "world/events.h"
#include "world/map.h"
#include "world/script.h"
#include "world/world.h"

using namespace pif;
using namespace pif::world;

namespace {
constexpr size_t kSlotBytes = 4u << 20;        // to read any one map
constexpr size_t kWorldBytes = 13u << 20;      // app::Overworld::kMemoryBytes
constexpr size_t kTextureBytes = 16u << 20;    // what the maps may use of the 28 MB linear heap
constexpr int kIntro = 295;

struct Transfer {
  int event, page, map, x, y;  // map 0: decided by variables at run time
};
struct Map {
  std::vector<uint8_t> mem;
  Arena arena;
  PackView pack;
  MapData data;
  EventTable events;
  std::vector<Transfer> transfers;
  std::vector<int> commons;
  size_t memory = 0, textures = 0, slot = 0;  // slot: what the app sets aside
};

// The code of a blob ends where its first route or string starts.
size_t code_end(const Script& s) {
  size_t end = s.size;
  auto cap = [&](uint16_t addr) { end = std::min<size_t>(end, addr); };
  for (size_t pc = 0; pc < end;) {
    const uint8_t* p = s.base + pc;
    const size_t n = op_size(p, end - pc);
    if (!n || pc + n > end) return pc;
    switch (static_cast<Op>(p[0])) {
      case Op::PushStr: case Op::Text: case Op::ScriptUnsupported: cap(static_cast<uint16_t>(rd16(p + 1) - 0)); break;
      case Op::MoveRoute: cap(rd16(p + 3)); break;
      case Op::Choices:
        for (int k = 0; k < p[1]; ++k) cap(rd16(p + 3 + 2 * k));
        break;
      default: break;
    }
    pc += n;
  }
  return end;
}

void scan(const ScriptData& sd, const Script& s, int event, int page, std::vector<Transfer>* out, std::vector<int>* commons) {
  if (!s) return;
  const size_t end = code_end(s);
  std::vector<int32_t> pushed;  // consecutive constants before this instruction
  for (size_t pc = 0; pc < end;) {
    const uint8_t* p = s.base + pc;
    const Op op = static_cast<Op>(p[0]);
    if (op == Op::PushI32) {
      pushed.push_back(static_cast<int32_t>(rd32(p + 1)));
    } else {
      const size_t n = pushed.size();
      if (op == Op::Transfer) {
        if (n >= 3) out->push_back({event, page, pushed[n - 3], pushed[n - 2], pushed[n - 1]});
        else out->push_back({event, page, 0, 0, 0});
      } else if (op == Op::Call) {
        const char* name = native_name(sd.native(rd16(p + 1)));
        const size_t argc = p[3];
        if (std::strstr(name, "pbTransfer")) {
          if (n >= argc && argc >= 3) out->push_back({event, page, pushed[n - argc], pushed[n - argc + 1], pushed[n - argc + 2]});
          else out->push_back({event, page, 0, 0, 0});
        }
      } else if (op == Op::CallCommon) {
        commons->push_back(rd16(p + 1));
      }
      pushed.clear();
    }
    pc += op_size(p, end - pc);
  }
}

struct MemorySource : PackSource {
  std::map<int, Map>* maps;
  size_t map_bytes(int id) override {
    auto it = maps->find(id);
    return it == maps->end() ? 0 : it->second.slot;
  }
  Blob read_map(int id, Arena& arena) override {
    auto it = maps->find(id);
    if (it == maps->end()) return {};
    auto* p = static_cast<uint8_t*>(arena.alloc(it->second.mem.size(), 16));
    if (!p) return {};
    std::memcpy(p, it->second.mem.data(), it->second.mem.size());
    return {p, it->second.mem.size()};
  }
};

// Walks into the event at (x, y) from one side; true once the player stands
// where one of its transfers leads.
bool walk_in(World& w, int map, int x, int y, int d, const std::vector<Transfer>& to, int event) {
  // Scenes that start by themselves play out first.
  for (int scene = 0; scene < 4; ++scene) {
    if (!w.start(map, x - dir_dx(d), y - dir_dy(d), d)) return false;
    int quiet = 0;
    for (int f = 0; f < 4000 && quiet < 5; ++f) {
      w.update(PlayerInput{});
      if (w.message().active) w.close_message(0);
      quiet = w.event_running() || w.transferring() || w.message().active ? 0 : quiet + 1;
    }
    const MapSlot* c = w.current();
    if (c && c->map_id == map && w.player().x == x - dir_dx(d) && w.player().y == y - dir_dy(d)) break;
  }
  for (int f = 0; f < 900; ++f) {
    PlayerInput in;
    if (f < 40 && !w.event_running() && !w.transferring()) in.dir = d;
    w.update(in);
    if (w.message().active) w.close_message(0);
    const MapSlot* c = w.current();
    for (const Transfer& t : to)
      if (t.event == event && c && c->map_id == t.map && (t.map != map || (w.player().x == t.x && w.player().y == t.y)))
        return true;
    if (f > 60 && !w.event_running() && !w.transferring()) return false;
  }
  return false;
}

// What the event compiler gave up on, with the maps it is on (0 = a common event).
void untranslated(const Script& s, int map, std::map<std::string, std::set<int>>* where, std::map<std::string, int>* count) {
  if (!s) return;
  const size_t end = code_end(s);
  for (size_t pc = 0; pc < end; pc += op_size(s.base + pc, end - pc)) {
    const uint8_t* p = s.base + pc;
    std::string what;
    if (static_cast<Op>(p[0]) == Op::Unsupported) what = "command " + std::to_string(rd16(p + 1));
    else if (static_cast<Op>(p[0]) == Op::ScriptUnsupported) what = s.str(rd16(p + 1));
    else continue;
    (*where)[what].insert(map);
    ++(*count)[what];
  }
}

bool standable(const Map& m, int x, int y) {
  for (int bridge = 0; bridge < 2; ++bridge)
    for (int surf = 0; surf < 2; ++surf) {
      PassState ps;
      ps.bridge = bridge;
      ps.surfing = surf != 0;
      for (int d = 2; d <= 8; d += 2)
        if (m.data.player_passable(x, y, d, ps)) return true;
    }
  return false;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: pif_map_check PACK_DIR [--from MAP] [--walk] [--untranslated LIST] [--verbose]\n");
    return 2;
  }
  const std::string dir = argv[1];
  int from = kIntro;
  bool verbose = false, walk = false;
  std::string list;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--from") && i + 1 < argc) from = std::atoi(argv[++i]);
    else if (!std::strcmp(argv[i], "--verbose")) verbose = true;
    else if (!std::strcmp(argv[i], "--walk")) walk = true;
    else if (!std::strcmp(argv[i], "--untranslated") && i + 1 < argc) list = argv[++i];
  }
  std::vector<uint8_t> data_mem(8u << 20);
  Arena data_arena(data_mem.data(), data_mem.size());
  const platform::FileData df = platform::read_file((dir + "/data.pak").c_str(), data_arena);
  PackView data;
  ScriptData scripts;
  TerrainTable terrain;
  if (!df || data.open(df.data, df.size, PackKind::Data) != PackError::None || !scripts.load(data)) {
    std::fprintf(stderr, "%s/data.pak is missing or broken\n", dir.c_str());
    return 2;
  }
  const PackRecord terr = data.find(fourcc("TERR"));
  for (int i = 0; i < kTerrainSlots && i * 4u + 4 <= terr.size; ++i) terrain.flags[i] = rd32(terr.data + i * 4);

  std::vector<int> ids(4096);
  ids.resize(static_cast<size_t>(platform::list_map_packs(dir.c_str(), ids.data(), 4096)));
  std::map<int, Map> maps;
  std::vector<uint8_t> slot(kSlotBytes);
  int broken = 0;
  for (int id : ids) {
    char path[512];
    std::snprintf(path, sizeof path, "%s/map_%03d.pak", dir.c_str(), id);
    Arena a(slot.data(), slot.size());
    const platform::FileData f = platform::read_pack_file(path, a);
    if (!f) {
      std::printf("map %d: does not fit a map slot\n", id);
      ++broken;
      continue;
    }
    Map& m = maps[id];
    m.mem.assign(f.data, f.data + f.size);
    CharAtlas chars;
    if (m.pack.open(m.mem.data(), m.mem.size(), PackKind::Map) != PackError::None ||
        m.data.load(m.pack, &terrain) != MapError::None || !chars.load(m.pack) ||
        !m.events.load(m.pack, m.data.tile_count(), chars.sheet_count())) {
      std::printf("map %d: broken pack\n", id);
      ++broken;
      maps.erase(id);
      continue;
    }
    m.memory = a.peak() + static_cast<size_t>(m.events.count()) * sizeof(EventState) + m.data.atlas_tiles() * 32u;
    m.slot = platform::map_slot_bytes(path);
    if (m.memory > m.slot) std::printf("map %d: needs %zu KB of a slot of %zu KB\n", id, m.memory / 1024, m.slot / 1024), ++broken;
    m.textures = 4u * texture_dim(m.data.atlas_w()) * texture_dim(m.data.atlas_h());
    if (!chars.empty()) m.textures += 4u * texture_dim(chars.atlas_w()) * texture_dim(chars.atlas_h());
    for (int e = 0; e < m.events.count(); ++e) {
      const EventInfo info = m.events.event(e);
      for (int p = 0; p < info.page_count; ++p)
        scan(scripts, m.events.script(info.first_page + p), info.id, p + 1, &m.transfers, &m.commons);
    }
  }
  // Common events' transfers count for the maps that call them.
  std::map<int, std::vector<Transfer>> common;
  std::map<int, std::vector<int>> common_calls;
  for (int id = 1; id < scripts.common_count(); ++id) scan(scripts, scripts.common_event(id), 0, id, &common[id], &common_calls[id]);
  for (auto& [id, m] : maps) {
    std::set<int> seen;
    for (size_t k = 0; k < m.commons.size(); ++k) {
      const int c = m.commons[k];
      if (!seen.insert(c).second) continue;
      m.transfers.insert(m.transfers.end(), common[c].begin(), common[c].end());
      m.commons.insert(m.commons.end(), common_calls[c].begin(), common_calls[c].end());
    }
  }

  if (!list.empty()) {
    std::set<int> pick, calls;
    for (const char* s = list.c_str(); *s;) {
      char* e;
      const long a = std::strtol(s, &e, 10);
      const long b = *e == '-' ? std::strtol(e + 1, &e, 10) : a;
      if (e == s) break;
      for (long k = a; k <= b; ++k) pick.insert(static_cast<int>(k));
      s = *e == ',' ? e + 1 : e;
    }
    std::map<std::string, std::set<int>> where;
    std::map<std::string, int> count;
    for (const auto& [id, m] : maps) {
      if (list != "all" && !pick.count(id)) continue;
      for (int e = 0; e < m.events.count(); ++e)
        for (int p = 0; p < m.events.event(e).page_count; ++p)
          untranslated(m.events.script(m.events.event(e).first_page + p), id, &where, &count);
      calls.insert(m.commons.begin(), m.commons.end());
    }
    for (int c : calls) untranslated(scripts.common_event(c), 0, &where, &count);
    std::vector<std::pair<int, std::string>> order;
    for (const auto& [what, n] : count) order.push_back({-n, what});
    std::sort(order.begin(), order.end());
    for (const auto& [n, what] : order) {
      std::printf("%d x on", -n);
      int shown = 0;
      for (int id : where[what])
        if (++shown <= 8) std::printf(" %d", id);
      std::printf("%s:\n    ", shown > 8 ? " ..." : "");
      for (char ch : what) ch == '\n' ? std::printf("\n    ") : std::putchar(ch);
      std::printf("\n");
    }
    return 0;
  }

  std::set<int> reach = {from};
  std::vector<int> todo = {from};
  while (!todo.empty()) {
    const int id = todo.back();
    todo.pop_back();
    auto it = maps.find(id);
    if (it == maps.end()) continue;
    std::vector<int> next;
    for (const Transfer& t : it->second.transfers) next.push_back(t.map);
    for (int c = 0; c < it->second.data.connection_count(); ++c) next.push_back(it->second.data.connection(c).map_id);
    for (int n : next)
      if (n > 0 && reach.insert(n).second) todo.push_back(n);
  }

  int transfers = 0, by_variable = 0, missing = 0, outside = 0, blocked = 0, conns = 0, bad_conns = 0;
  size_t most_textures = 0;
  int most_textures_map = 0, most_neighbours = 0;
  for (const auto& [id, m] : maps) {
    const bool live = reach.count(id) != 0;
    if (!live && !verbose) continue;
    const char* note = live ? "" : " (map not reachable)";
    std::set<std::vector<int>> told;
    for (const Transfer& t : m.transfers) {
      ++transfers;
      if (t.map <= 0) {
        ++by_variable;
        if (verbose) std::printf("map %d event %d page %d: destination from variables%s\n", id, t.event, t.page, note);
        continue;
      }
      const auto d = maps.find(t.map);
      const char* why = nullptr;
      if (d == maps.end()) why = "no such map", missing += live;
      else if (!d->second.data.valid(t.x, t.y)) why = "outside the map", outside += live;
      else if (!standable(d->second, t.x, t.y)) why = "lands on a solid tile", blocked += live;
      if (why && told.insert({t.event, t.map, t.x, t.y}).second)
        std::printf("map %d \"%s\" event %d page %d -> map %d (%d,%d): %s%s\n", id, m.data.name(), t.event, t.page, t.map, t.x,
                    t.y, why, note);
    }
    size_t textures = m.textures;
    most_neighbours = std::max(most_neighbours, m.data.connection_count());
    for (int c = 0; c < m.data.connection_count(); ++c) {
      ++conns;
      const Connection k = m.data.connection(c);
      const auto d = maps.find(k.map_id);
      const char* why = nullptr;
      if (d == maps.end()) {
        why = "no such map";
      } else {
        const Map& o = d->second;
        textures += o.textures;
        // Walk every pair of touching tiles across the shared edge.
        bool touch = false, cross = false, back = false;
        for (int y = 0; y < m.data.height(); ++y)
          for (int x = 0; x < m.data.width(); ++x)
            for (int dir_ = 2; dir_ <= 8; dir_ += 2) {
              const int nx = x + dir_dx(dir_), ny = y + dir_dy(dir_);
              if (m.data.valid(nx, ny) || !o.data.valid(nx - k.dx, ny - k.dy)) continue;
              touch = true;
              PassState walk, surf;
              surf.surfing = true;
              for (const PassState& ps : {walk, surf})
                if (m.data.player_passable(x, y, dir_, ps) && o.data.player_passable(nx - k.dx, ny - k.dy, 10 - dir_, ps))
                  cross = true;
            }
        for (int b = 0; b < o.data.connection_count(); ++b) {
          const Connection r = o.data.connection(b);
          back |= r.map_id == id && r.dx == -k.dx && r.dy == -k.dy;
        }
        why = !touch ? "edges do not touch" : !back ? "one-way" : !cross ? "no tile to cross at" : nullptr;
      }
      if (why) {
        bad_conns += live;
        std::printf("map %d \"%s\" edge to map %d: %s%s\n", id, m.data.name(), k.map_id, why, note);
      }
    }
    if (textures > most_textures) most_textures = textures, most_textures_map = id;
    if (textures > kTextureBytes) std::printf("map %d with its neighbours needs %zu KB of textures%s\n", id, textures / 1024, note);
  }
  // Every map with its neighbours must fit the shared slot memory, in whatever
  // order the player comes by: a long walk over random edges, now and then a warp.
  int crowded = 0;
  size_t most_around = 0;
  int most_around_map = 0;
  {
    std::vector<uint8_t> world_mem(kWorldBytes + 16);
    auto world = std::make_unique<World>();
    auto gs = std::make_unique<GameState>();
    MemorySource source;
    source.maps = &maps;
    world->init(world_mem.data() + (16 - reinterpret_cast<uintptr_t>(world_mem.data()) % 16) % 16, kWorldBytes, &source, &terrain,
                gs.get());
    std::vector<int> stops;
    for (const auto& [id, m] : maps)
      if (m.data.connection_count() > 0) stops.push_back(id);
    uint32_t rng = 1;
    const auto below = [&rng](size_t n) {
      rng = rng * 1664525u + 1013904223u;
      return static_cast<size_t>((rng >> 8) % n);
    };
    int at = stops.empty() ? 0 : stops[0];
    for (size_t step = 0; !stops.empty() && step < stops.size() * 6; ++step) {
      const Map& m = maps[at];
      size_t around = m.slot;
      bool ok = world->start(at, 0, 0, kDown);
      for (int c = 0; ok && c < m.data.connection_count(); ++c) {
        const int to = m.data.connection(c).map_id;
        if (!maps.count(to) || to == at) continue;
        around += maps[to].slot;
        bool there = false;
        for (int i = 0; i < World::kMaxSlots; ++i) there |= world->slot(i).used && world->slot(i).map_id == to;
        if (!there) ok = false;
      }
      if (around > most_around) most_around = around, most_around_map = at;
      if (!ok) {
        ++crowded;
        std::printf("map %d with its neighbours (%zu KB) does not fit the slot memory\n", at, around / 1024);
      }
      const Connection next = m.data.connection(static_cast<int>(below(static_cast<size_t>(m.data.connection_count()))));
      at = step % 6 == 5 || !maps.count(next.map_id) || !maps[next.map_id].data.connection_count() ? stops[below(stops.size())] : next.map_id;
    }
  }
  int walked = 0, stuck = 0, closed = 0;
  if (walk) {
    std::vector<uint8_t> world_mem(kWorldBytes);
    auto world = std::make_unique<World>();
    MemorySource source;
    source.maps = &maps;
    for (auto& [id, m] : maps) {
      if (!reach.count(id)) continue;
      for (int e = 0; e < m.events.count(); ++e) {
        const EventInfo info = m.events.event(e);
        auto gs = std::make_unique<GameState>();
        world->init(world_mem.data(), world_mem.size(), &source, &terrain, gs.get(), &scripts);
        const int page = m.events.active_page(e, id, *gs, world.get());
        if (page < 0) continue;
        const uint8_t trigger = m.events.page(page).trigger;
        if (trigger != kPlayerTouch && trigger != kEventTouch) continue;
        std::vector<Transfer> to;
        for (const Transfer& t : m.transfers)
          if (t.event == info.id && t.page == page - info.first_page + 1 && maps.count(t.map)) to.push_back(t);
        if (to.empty()) continue;
        bool ok = false, side = false;
        for (int d = 2; d <= 8 && !ok; d += 2) {
          const int sx = info.x - dir_dx(d), sy = info.y - dir_dy(d);
          if (!m.data.player_passable(sx, sy, d, PassState{})) continue;
          side = true;
          gs = std::make_unique<GameState>();
          world->init(world_mem.data(), world_mem.size(), &source, &terrain, gs.get(), &scripts);
          ok = walk_in(*world, id, info.x, info.y, d, to, info.id);
        }
        if (!side) {
          ++closed;
          continue;
        }
        ++walked;
        if (ok) continue;
        ++stuck;
        std::printf("map %d \"%s\" event %d (%d,%d): walking in does not lead to map %d\n", id, m.data.name(), info.id, info.x,
                    info.y, to[0].map);
      }
    }
  }
  size_t most_memory = 0;
  int most_memory_map = 0;
  for (const auto& [id, m] : maps)
    if (m.memory > most_memory) most_memory = m.memory, most_memory_map = id;
  std::printf("%zu maps, %zu reachable from map %d\n", maps.size(), reach.size(), from);
  std::printf("transfers: %d (%d by variables), %d to a missing map, %d outside the map, %d onto a solid tile\n", transfers,
              by_variable, missing, outside, blocked);
  std::printf("connections: %d, %d bad; most on one map: %d (the runtime loads %d)\n", conns, bad_conns, most_neighbours,
              World::kMaxSlots - 1);
  if (walk)
    std::printf("walked into %d doors, stairs and warps: %d do not lead where they say (%d more can't be reached on foot)\n",
                walked, stuck, closed);
  std::printf("largest slot: map %d, %zu KB; most textures: map %d, %zu KB\n", most_memory_map, most_memory / 1024,
              most_textures_map, most_textures / 1024);
  std::printf("most memory with neighbours: map %d, %zu KB of %zu KB; %d times it did not fit\n", most_around_map, most_around / 1024,
              kWorldBytes / 1024, crowded);
  return broken || missing || outside || crowded ? 1 : 0;
}
