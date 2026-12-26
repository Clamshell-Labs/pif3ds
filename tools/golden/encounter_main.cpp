// Wild encounter golden test, C++ side: replays the walks that
// `battle_golden.rb --encounters` recorded with the game's own
// PokemonEncounters (same shared random generator, D-037) and compares every
// encounter: the step it happened on, the species (fusions included) and the
// level.
//
// usage: pif_encounter_golden data.pak encounters_ruby.txt
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/bytes.h"
#include "core/pack.h"
#include "mon/mon_data.h"
#include "world/encounters.h"
#include "world/terrain.h"

using namespace pif;
using namespace pif::world;

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: pif_encounter_golden data.pak encounters_ruby.txt [remix]\n");
    return 2;
  }
  FILE* f = std::fopen(argv[1], "rb");
  if (!f) {
    std::perror(argv[1]);
    return 1;
  }
  std::vector<uint8_t> bytes;
  uint8_t buf[65536];
  size_t got;
  while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + got);
  std::fclose(f);
  PackView pack;
  if (pack.open(bytes.data(), bytes.size(), PackKind::Data) != PackError::None) {
    std::fprintf(stderr, "data.pak: bad pack\n");
    return 1;
  }
  static mon::MonData d;
  if (!d.load(pack)) {
    std::fprintf(stderr, "data.pak: no mon records\n");
    return 1;
  }
  FILE* in = std::fopen(argv[2], "r");
  if (!in) {
    std::perror(argv[2]);
    return 1;
  }
  int matched = 0, differed = 0;
  char line[256];
  static Encounters enc;
  enc.load(pack.find(fourcc("ENCT")), &d, pack.find(fourcc("ENCM")));
  enc.remix = argc > 3;
  while (std::fgets(line, sizeof line, in)) {
    int n = 0, map_id = 0, hour = 0, lead_level = 0;
    unsigned long ability = 0, seed = 0;
    if (std::sscanf(line, "enc %d %d %d %lu %d %lu", &n, &map_id, &hour, &ability, &lead_level, &seed) != 6) continue;
    std::vector<std::string> want, have;
    while (std::fgets(line, sizeof line, in) && std::strncmp(line, "end", 3) != 0) {
      line[std::strcspn(line, "\r\n")] = 0;
      want.emplace_back(line);
    }
    EncounterContext c;
    c.terrain_tag = 2;  // Grass
    c.terrain_flags = kLandWildEncounters | kShowsGrassRustle;
    c.hour = hour;
    c.has_lead = true;
    c.lead_ability = static_cast<uint32_t>(ability);
    c.lead_level = lead_level;
    c.able_count = 1;
    enc.rng.state = static_cast<uint32_t>(seed);
    enc.reset_step_count();  // a new PokemonEncounters per walk
    enc.setup(map_id);
    for (int i = 0; i < 400; ++i) {
      WildEncounter e;
      if (!enc.on_step_taken(c, &e)) continue;
      have.push_back(std::to_string(i) + " " + std::to_string(e.species) + " " + std::to_string(e.level));
    }
    size_t k = 0;
    while (k < want.size() && k < have.size() && want[k] == have[k]) ++k;
    if (k == want.size() && k == have.size()) {
      ++matched;
      continue;
    }
    ++differed;
    std::printf("walk %d (map %d, hour %d, lead %lu Lv.%d) differs at encounter %zu: want \"%s\", have \"%s\"\n", n,
                map_id, hour, ability, lead_level, k + 1, k < want.size() ? want[k].c_str() : "(none)",
                k < have.size() ? have[k].c_str() : "(none)");
  }
  std::fclose(in);
  std::printf("encounter golden: %d walks match, %d differ\n", matched, differed);
  return differed ? 1 : 0;
}
