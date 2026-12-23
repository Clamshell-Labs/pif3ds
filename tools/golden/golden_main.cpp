// Prints, for every species and every ordered fusion pair in data.pak's
// scope, the same line tools/golden/fusion_golden.rb prints from the game's
// own Ruby code. `make golden` diffs the two files.
//
//   pif_golden build/packs/data.pak > build/golden/fusion_cpp.txt
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "core/pack.h"
#include "mon/fusion.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"

using namespace pif;
using namespace pif::mon;

namespace {
uint32_t abil(const MonData& d, uint16_t i) { return i == kNone16 ? 0 : d.ability_hash(i); }

void line(const MonData& d, uint16_t body, uint16_t head, const Species& s) {
  std::printf("%u %u|%u|%s|%u %u|", body, head, s.id, s.name, s.type1, s.type2);
  for (int k = 0; k < kStatCount; ++k) std::printf(k ? " %u" : "%u", s.base[k]);
  std::printf("|");
  for (int k = 0; k < kStatCount; ++k) std::printf(k ? " %u" : "%u", s.evs[k]);
  std::printf("|%u %u %u %u|", s.base_exp, d.growth_hash(s.growth), s.catch_rate, s.happiness);
  std::printf("%u %u|", abil(d, s.abilities[0]), abil(d, s.abilities[1]));
  for (int k = 0; k < 4; ++k) std::printf(k ? " %u" : "%u", abil(d, s.hidden[k]));
  std::printf("|");
  MoveInfo mi;
  for (int i = 0; i < learnset_size(s); ++i) {
    const LevelMove m = learnset_move(s, i);
    d.move(m.move, &mi);
    std::printf(i ? " %u:%u" : "%u:%u", m.level, mi.hash);
  }
  std::printf("|");
  for (int i = 0; i < evolution_total(s); ++i) {
    const SpeciesEvolution e = evolution_at(d, s, i);
    std::printf(i ? " %u:%u:%d" : "%u:%u:%d", e.target, e.method, e.param);
  }
  // Same derived inputs as the Ruby side.
  Pokemon p;
  p.level = static_cast<uint8_t>((body * 7 + head * 3) % 100 + 1);
  p.nature = static_cast<uint8_t>((body + head) % d.nature_total());
  for (int k = 0; k < kStatCount; ++k) {
    p.iv[k] = static_cast<uint8_t>((body * 7 + head * 3 + k) % 32);
    p.ev[k] = static_cast<uint8_t>((body * 13 + head * 5 + k * 41) % 253);
  }
  calc_stats(d, s, &p);
  std::printf("|L%u", p.level);
  for (int k = 0; k < kStatCount; ++k) std::printf(" %u", p.stats[k]);
  for (int lvl : {5, 20, 50}) {
    p.level = static_cast<uint8_t>(lvl);
    reset_moves(d, s, &p);
    std::printf("|");
    bool first = true;
    for (int i = 0; i < kMaxMoves; ++i) {
      if (p.moves[i] == kNone16) continue;
      d.move(p.moves[i], &mi);
      std::printf(first ? "%u" : " %u", mi.hash);
      first = false;
    }
  }
  std::printf("\n");
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: pif_golden data.pak [limit]\n");
    return 2;
  }
  FILE* f = std::fopen(argv[1], "rb");
  if (!f) {
    std::perror(argv[1]);
    return 1;
  }
  std::vector<uint8_t> bytes;
  uint8_t buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n);
  std::fclose(f);
  PackView pack;
  if (PackError e = pack.open(bytes.data(), bytes.size(), PackKind::Data); e != PackError::None) {
    std::fprintf(stderr, "data.pak: %s\n", pack_error_name(e));
    return 1;
  }
  MonData d;
  if (!d.load(pack)) {
    std::fprintf(stderr, "data.pak: bad or missing mon records\n");
    return 1;
  }
  int count = d.species_count();
  if (argc > 2 && std::atoi(argv[2]) < count) count = std::atoi(argv[2]);
  BaseSpecies b, h;
  Species s;
  for (int i = 0; i < count; ++i) {
    d.species_at(i, &b);
    compose(d, b.id, 0, &s);
    line(d, b.id, 0, s);
    for (int j = 0; j < count; ++j) {
      d.species_at(j, &h);
      compose(d, b.id, h.id, &s);
      line(d, b.id, h.id, s);
    }
  }
  return 0;
}
