#include "convert/follower_export.h"

#include "convert/bytecode.h"
#include "convert/quest_export.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {
struct Follower {
  int map, event;
  const char* sheet;
};
// Every pbAddDependency2 in the Kanto game's story maps. (FOLLOWERS in follower_export.rb)
constexpr const char* kBlue = "gary_oak_overworld_bw_completed_by_malice936-d5ruwuc";
constexpr Follower kFollowers[] = {
    {235, 14, "493_0"},                                                                    // Ruins of Alph
    {411, 11, "BW2_rocket(male)"}, {411, 13, "BW2_rocket(male)"},                          // Rocket mission
    {431, 38, "BW_Erika"}, {431, 54, "BW_Erika"}, {446, 33, "BW_Erika"}, {447, 5, "BW_Erika"},  // Celadon Sewers
    {498, 9, "239_0"}, {509, 4, "133"},                                                    // the borrowed Eevee
    {757, 29, kBlue},                                                                      // Silph Co. 11F
};
}  // namespace

const std::vector<int64_t>& follower_common_events() {
  static const std::vector<int64_t> ids = {2, 3, 5, 31, 76};
  return ids;
}

std::vector<uint8_t> follower_record(Game& game) {
  Bytes rows;
  int n = 0;
  for (const Follower& f : kFollowers) {
    int w = 0, h = 0;
    if (!sheet_frame(game, f.sheet, &w, &h)) continue;
    rows.u16(f.map).u16(f.event).u32(pif::symbol_hash((std::string("walk/") + f.sheet).c_str())).u8(w).u8(h).u16(0);
    ++n;
  }
  Bytes out;
  out.u16(n).u16(0).raw(rows.b);
  return out.b;
}

std::vector<std::pair<std::string, std::string>> follower_pictures(Game& game) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const Follower& f : kFollowers) {
    int w, h;
    const std::string name = std::string("walk/") + f.sheet;
    bool known = false;
    for (const auto& p : out) known |= p.first == name;
    if (!known && sheet_frame(game, f.sheet, &w, &h)) out.emplace_back(name, std::string("Characters/") + f.sheet + ".png");
  }
  return out;
}

}  // namespace pif::convert
