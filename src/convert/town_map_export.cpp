#include "convert/town_map_export.h"

#include <map>

namespace pif::convert {

namespace {
constexpr int64_t kSide = 64;       // squares each way; the game's map has 52 x 40
constexpr int64_t kMaps = 1024;     // ids GameState::visited keeps
constexpr size_t kMaxPlaces = 2000;

struct Place {
  int64_t x = 0, y = 0;
  std::string name, detail;
  int64_t map = 0, fly_x = 0, fly_y = 0;  // map 0 = Fly can't land here
};
using Square = std::pair<int64_t, int64_t>;

bool on_map(int64_t x, int64_t y) { return x >= 0 && y >= 0 && x < kSide && y < kSide; }

// town_map.dat: per region [name, picture, places]; the game only has the first.
// A place: [x, y, name, point of interest, map, x, y, switch].
std::vector<Place> places(Game& game) {
  std::vector<Place> out;
  const Marshal* m = game.exists("Data/town_map.dat") ? game.load("town_map.dat") : nullptr;
  if (!m) return out;
  for (int idx : m->item(m->item(m->root(), 0), 2).items) {
    const MNode& row = m->at(idx);
    if (row.items.size() < 3 || out.size() >= kMaxPlaces) continue;
    Place p;
    p.x = to_i(m->item(row, 0));
    p.y = to_i(m->item(row, 1));
    if (!on_map(p.x, p.y)) continue;
    p.name = to_s(*m, m->item(row, 2));
    p.detail = to_s(*m, m->item(row, 3));
    const int64_t map = to_i(m->item(row, 4)), fx = to_i(m->item(row, 5)), fy = to_i(m->item(row, 6));
    if (map > 0 && map < kMaps && fx >= 0 && fy >= 0 && fx < 1000 && fy < 1000 && truthy(m->item(row, 5)) && truthy(m->item(row, 6)))
      p.map = map, p.fly_x = fx, p.fly_y = fy;
    out.push_back(std::move(p));
  }
  return out;
}

// Where each map lies. The game itself only knows the maps Fly lands on, and
// stays on the last of those everywhere else. The metadata's positions are
// right for nearly all others, so they are used where the place there has the
// map's name; then places of that name; then the game's own rule; then
// whatever place the metadata points at.
std::map<int64_t, Square> squares(Game& game, const std::vector<Place>& all) {
  struct Map {
    std::string name;
    bool has = false;
    Square at;
  };
  std::map<int64_t, Map> maps;
  if (const Marshal* infos = game.load("MapInfos.rxdata"))
    for (const auto& kv : infos->root().pairs) {
      const int64_t id = to_i(infos->at(kv.first));
      if (id > 0 && id < kMaps) maps[id].name = to_s(*infos, infos->ivar(infos->at(kv.second), "name"));
    }
  if (const Marshal* md = game.exists("Data/map_metadata.dat") ? game.load("map_metadata.dat") : nullptr)
    for (auto& [id, map] : maps) {
      const MNode& meta = md->get_int(md->root(), id);
      if (meta.type == MType::Nil) continue;
      const MNode& pos = md->ivar(meta, "town_map_position");
      if (pos.items.size() < 3) continue;
      map.at = {to_i(md->item(pos, 1)), to_i(md->item(pos, 2))};
      map.has = on_map(map.at.first, map.at.second);
    }
  const auto named = [](const Place& p, const std::string& name) { return p.name == name || p.detail == name; };
  std::map<int64_t, Square> out;
  std::map<std::string, Square> by_name;
  for (const auto& [id, map] : maps)
    for (const Place& p : all)
      if (map.has && !map.name.empty() && Square(p.x, p.y) == map.at && named(p, map.name)) {
        out[id] = map.at;
        by_name.emplace(map.name, map.at);
        break;
      }
  for (const auto& [id, map] : maps) {
    if (out.count(id)) continue;
    if (const auto it = by_name.find(map.name); it != by_name.end()) {
      out[id] = it->second;
      continue;
    }
    const Place* found = nullptr;
    for (const Place& p : all)
      if (!found && !map.name.empty() && named(p, map.name)) found = &p;
    for (const Place& p : all)
      if (!found && p.map == id) found = &p;
    for (const Place& p : all)
      if (!found && map.has && Square(p.x, p.y) == map.at) found = &p;
    if (found) out[id] = {found->x, found->y};
  }
  return out;
}
}  // namespace

std::vector<uint8_t> town_map_record(Game& game) {
  const std::vector<Place> all = places(game);
  const std::map<int64_t, Square> maps = squares(game, all);
  StringTable strings(4 + 16 * all.size() + 4 * maps.size());
  Bytes out;
  out.u16(static_cast<int64_t>(all.size())).u16(static_cast<int64_t>(maps.size()));
  for (const Place& p : all) {
    out.u8(p.x).u8(p.y).u16(p.map).u16(p.fly_x).u16(p.fly_y);
    out.u32(strings.add(p.name));
    out.u32(strings.add(p.detail));
  }
  for (const auto& [id, at] : maps) out.u16(id).u8(at.first).u8(at.second);
  out.raw(strings.bytes());
  return std::move(out.b);
}

std::vector<std::pair<std::string, std::string>> town_map_pictures(Game& game) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const char* n : {"map/map", "map/map_postgame", "map/location_icon", "map/mapFly", "mapCursor"})
    if (game.exists(std::string("Graphics/Pictures/") + n + ".png")) out.emplace_back(n, std::string("Pictures/") + n + ".png");
  return out;
}

}  // namespace pif::convert
