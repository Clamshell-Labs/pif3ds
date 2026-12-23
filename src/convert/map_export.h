#pragma once
// map_NNN.pak (twin of tools/exporter/lib/pif/map_export.rb, tiles.rb and
// event_export.rb): tile layers, tile table, 16 px atlas, animations, events,
// event scripts, connections and the map's character atlas.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "convert/limits.h"
#include "convert/event_compiler.h"
#include "convert/game.h"
#include "convert/mon_export.h"

namespace pif::convert {

// RGSS Table (Marshal _dump bytes).
struct Table {
  int xsize = 0, ysize = 0, zsize = 0;
  std::vector<int16_t> data;
  bool load(const MNode& n);
  // A map's tiles: a size the game could have, three layers, nothing missing.
  bool is_map() const {
    return xsize > 0 && ysize > 0 && xsize <= kMaxMapSide && ysize <= kMaxMapSide &&
           data.size() == static_cast<size_t>(xsize) * static_cast<size_t>(ysize) * 3;
  }
  // Ruby Table#[] for 1-D use: nullptr past the end (nil).
  const int16_t* at(size_t i) const { return i < data.size() ? &data[i] : nullptr; }
};

class MapExport {
 public:
  MapExport(Game& game, int map_id, Coverage& cov, AudioRefs* audio)
      : game_(game), id_(map_id), cov_(cov), audio_(audio) {}
  bool build(std::vector<Record>* out);
  void dive_record(std::vector<Record>* out);
  const std::string& error() const { return error_; }
  // Common events this map calls (in first-seen order).
  const std::vector<int64_t>& common_events() const { return common_events_; }

 private:
  Game& game_;
  int id_;
  Coverage& cov_;
  AudioRefs* audio_;
  std::string error_;
  std::vector<int64_t> common_events_;
};

}  // namespace pif::convert
