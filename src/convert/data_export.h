#pragma once
// data.pak (twin of tools/exporter/lib/pif/data_export.rb + player_export.rb
// + title_export.rb). Record order matches the Ruby exporter.
#include <cstdint>
#include <string>
#include <vector>

#include "convert/event_compiler.h"
#include "convert/game.h"
#include "convert/mon_export.h"

namespace pif::convert {

// Species shapes (Species#shape), in the order of the surf sprites.
constexpr const char* kShapes[] = {"Bipedal",  "BipedalTail", "Finned",      "Head",     "HeadArms",  "HeadBase",   "HeadLegs",
                                   "Insectoid", "MultiBody",   "MultiWinged", "Multiped", "Quadruped", "Serpentine", "Winged"};
constexpr int kShapeCount = 14;

class DataExport {
 public:
  DataExport(Game& game, std::vector<int> maps, std::vector<int> species = {})
      : game_(game), mons_(game, std::move(maps), std::move(species)) {}

  // logo_png: the launch-screen logo file's bytes; empty = the game's own logo.
  // common_events: what the exported maps call (MapExport::common_events, in map order).
  bool build(std::vector<Record>* out, const std::vector<int64_t>& common_events,
             const std::vector<uint8_t>& logo_png = {});
  // Maps whose wild encounters are written (default: the story maps).
  void set_encounter_maps(std::vector<int> maps) { mons_.encounter_maps = std::move(maps); }
  Coverage coverage;
  AudioRefs* audio = nullptr;
  const std::string& error() const { return error_; }
  MonExport& mons() { return mons_; }

  // Pieces, public for tests.
  bool terrain_record(std::vector<uint8_t>* out);
  static std::vector<uint8_t> natives_record();
  std::vector<uint8_t> item_names();
  std::vector<uint8_t> item_details();
  bool player_records(std::vector<uint8_t>* chdr, std::vector<uint8_t>* chtx);
  bool logo_record(const std::vector<uint8_t>& logo_png, std::vector<uint8_t>* out);
  std::vector<uint8_t> quest_record();
  bool game_art_record(std::vector<uint8_t>* out);
  bool weather_art_record(std::vector<uint8_t>* out);
  std::vector<uint8_t> pictures_record();
  std::vector<uint8_t> map_names();
  bool art_record(const std::vector<std::pair<std::string, std::string>>& files, std::vector<uint8_t>* out);
  bool credits_record(std::vector<uint8_t>* out);
  bool common_events_record(const std::vector<int64_t>& ids, std::vector<uint8_t>* out);
  std::vector<uint8_t> script_switches();

 private:
  std::vector<const MNode*> sorted_items(const Marshal& m) const;
  std::string spriter_credits();

  Game& game_;
  MonExport mons_;
  std::string error_;
};

}  // namespace pif::convert
