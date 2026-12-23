// Attacks the converter with broken game files: `make fuzz GAME=folder`.
// Runs a whole conversion again and again; each round damages some of the files
// as they are read (after decoding, so the damage gets past the checksums and
// the .dat encoding) and expects a clean "no", never a crash. Built with
// AddressSanitizer and UBSan, which turn any bad read or write into one.
//   pif_fuzz GAME SEED ROUNDS [MAPS]   MAPS: just these maps, for a real game
//   pif_fuzz --files ROUNDS FILE... : each file through every parser that takes bytes
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

#include "audio/decoder.h"
#include "convert/font_export.h"
#include "convert/fs.h"
#include "convert/game.h"
#include "convert/game_data.h"
#include "convert/job.h"
#include "convert/json.h"
#include "convert/marshal.h"
#include "convert/marshal_scan.h"
#include "convert/png.h"
#include "convert/ruby_literal.h"
#include "convert/script_compiler.h"
#include "convert/wear_export.h"
#include "core/inflate.h"

using namespace pif::convert;

namespace {

uint64_t g_rng = 1;
uint32_t rnd(uint32_t n) {
  g_rng ^= g_rng << 13, g_rng ^= g_rng >> 7, g_rng ^= g_rng << 17;
  return n ? static_cast<uint32_t>((g_rng >> 16) % n) : 0;
}

// Swaps values inside a Marshal file for ones the game never has, leaving the
// file itself well formed, so the code behind the parser sees them.
void swap_values(std::vector<uint8_t>* b) {
  static const std::vector<uint8_t> kValues[] = {
      {'0'}, {'T'}, {'[', 0}, {'{', 0}, {'"', 0}, {'i', 0}, {'i', 0xFA}, {'i', 6}, {'i', 1, 0xFF}, {'i', 2, 0xFF, 0xFF},
      {'i', 4, 0xFF, 0xFF, 0xFF, 0x7F}, {'i', 0xFC, 0, 0, 0, 0x80}, {'i', 3, 0, 0, 1}, {'f', 8, 'n', 'a', 'n'}, {'f', 8, 'i', 'n', 'f'},
      {'f', 10, '1', 'e', '3', '0', '8'}, {'l', '-', 9, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, {'@', 6}, {'@', 0}};
  std::vector<size_t> at;
  for (size_t i = 2; i + 1 < b->size(); ++i)
    if ((*b)[i] == 'i' && ((*b)[i + 1] == 0 || ((*b)[i + 1] > 4 && (*b)[i + 1] < 0xFC))) at.push_back(i);
  if (at.empty()) return;
  const uint32_t hits = 1 + rnd(4);
  std::vector<size_t> pick;
  for (uint32_t i = 0; i < hits; ++i) pick.push_back(at[rnd(static_cast<uint32_t>(at.size()))]);
  std::sort(pick.rbegin(), pick.rend());
  pick.erase(std::unique(pick.begin(), pick.end()), pick.end());
  for (size_t i : pick) {
    const std::vector<uint8_t>& v = kValues[rnd(sizeof kValues / sizeof *kValues)];
    b->erase(b->begin() + static_cast<long>(i), b->begin() + static_cast<long>(i) + 2);
    b->insert(b->begin() + static_cast<long>(i), v.begin(), v.end());
  }
}

// Damages a buffer in one of the ways that reach deep into a parser.
void damage(std::vector<uint8_t>* b) {
  if (b->empty()) return;
  const uint32_t n = static_cast<uint32_t>(b->size());
  const int hits = 1 + static_cast<int>(rnd(8));
  for (int i = 0; i < hits; ++i) {
    const uint32_t at = rnd(2) ? rnd(n) : rnd(std::min<uint32_t>(n, 400));
    switch (rnd(7)) {
      case 0: (*b)[at] = static_cast<uint8_t>(rnd(256)); break;
      case 1: (*b)[at] = static_cast<uint8_t>((*b)[at] ^ (1u << rnd(8))); break;
      case 2: (*b)[at] = rnd(2) ? 0xFF : 0x00; break;
      case 3:
        for (uint32_t k = at; k < std::min(at + 4, n); ++k) (*b)[k] = rnd(2) ? 0xFF : 0x7F;
        break;
      case 4: {  // copy a piece somewhere else
        const uint32_t from = rnd(n), len = std::min(rnd(64), n - std::max(at, from));
        std::memmove(b->data() + at, b->data() + from, len);
        break;
      }
      case 5: (*b)[at] = static_cast<uint8_t>("@;oI[{}il\"u"[rnd(11)]); break;  // Marshal's type bytes
      case 6:
        if (rnd(12) == 0) b->resize(at);
        break;
    }
    if (b->size() != n) return;
  }
}

std::vector<uint8_t> slurp(const char* path) {
  std::vector<uint8_t> b;
  if (std::FILE* f = std::fopen(path, "rb")) {
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    std::fclose(f);
  }
  return b;
}

std::string g_game;
uint32_t g_odds = 0;      // one file in this many is damaged; 0 = none
uint32_t g_only = 0;      // or just the files opened as number g_only, g_only + 1, ...
uint32_t g_opened = 0;
std::vector<uint8_t> g_key;
std::vector<std::string> g_hit;

// fs::open for the game's files: the real one, or a damaged copy in memory.
std::FILE* open_file(const char* path, const char* mode) {
  if (mode[0] != 'r' || std::strncmp(path, g_game.c_str(), g_game.size()) != 0) return std::fopen(path, mode);
  const uint32_t n = ++g_opened;
  if (g_only ? n < g_only || n > g_only + 2 : rnd(g_odds) != 0) return std::fopen(path, mode);
  std::vector<uint8_t> b = slurp(path);
  if (b.empty()) return std::fopen(path, mode);
  const bool coded = b.size() > 2 && !(b[0] == 4 && b[1] == 8) && std::strstr(path, ".dat") && !g_key.empty();
  auto code = [&] {
    for (size_t i = 0; coded && i < b.size(); ++i) b[i] ^= g_key[i % g_key.size()];
  };
  code();
  if (b.size() > 2 && b[0] == 4 && b[1] == 8 && rnd(4)) swap_values(&b);
  else damage(&b);
  code();
  if (b.empty()) b.push_back(0);
  g_hit.push_back(path + g_game.size());
  std::FILE* f = std::tmpfile();
  std::fwrite(b.data(), 1, b.size(), f);
  std::rewind(f);
  return f;
}

// One buffer through everything that takes one.
void feed(const std::vector<uint8_t>& b) {
  const std::string text(b.begin(), b.end());
  Marshal m;
  if (m.parse(b.data(), b.size())) (void)to_s(m, m.root());
  MarshalScan scan;
  if (scan.open(b.data(), b.size())) {
    std::vector<MarshalScan::Ref> todo{scan.root()};
    for (size_t i = 0; i < todo.size() && i < 10000; ++i) {
      (void)scan.text(todo[i]), (void)scan.integer(todo[i]), (void)scan.dump(todo[i]);
      for (const char* name : {"array", "timing", "name"}) todo.push_back(scan.ivar(todo[i], name));
      const std::vector<MarshalScan::Ref> in = scan.items(todo[i]);
      todo.insert(todo.end(), in.begin(), in.end());
      if (todo.size() > 100000) break;
    }
  }
  Image img;
  std::string err;
  if (decode_png(b.data(), b.size(), &img, &err)) {
    bool exact;
    (void)img.half(&exact);
  }
  std::vector<uint8_t> out(1 << 20);
  (void)pif::zlib_inflate(b.data(), b.size(), out.data(), out.size());
  (void)pif::raw_inflate(b.data(), b.size(), out.data(), out.size());
  std::vector<uint8_t> rec;
  (void)FontExport::font_record(b, 13, &rec);
  bool found;
  RValue v;
  (void)ruby::constant(text, "X", &found, &v);
  Assembler a;
  ScriptCompiler sc(a, [](const std::string&) -> const RValue* { return nullptr; });
  if (sc.statements(text)) (void)a.finish(&rec, &err);
  std::vector<JsonRow> rows;
  (void)parse_json_rows(text, &rows);
  char name[] = "/tmp/pif_fuzz_zip_XXXXXX";
  const int fd = mkstemp(name);
  if (fd >= 0) {
    if (write(fd, b.data(), b.size()) == static_cast<ssize_t>(b.size())) {
      GameFiles z;
      std::vector<uint8_t> data;
      if (z.add_zip(name))
        for (const std::string& f : z.list_recursive("Data")) (void)z.read(f, data);
    }
    close(fd);
    unlink(name);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 3 && !std::strcmp(argv[1], "--files")) {
    const int rounds = std::atoi(argv[2]);
    for (int i = 3; i < argc; ++i) {
      const std::vector<uint8_t> whole = slurp(argv[i]);
      feed(whole);
      for (int r = 0; r < rounds; ++r) {
        g_rng = 0x9E3779B97F4A7C15ull * static_cast<uint64_t>(r + 1) + static_cast<uint64_t>(i);
        std::vector<uint8_t> b = whole;
        damage(&b);
        feed(b);
      }
    }
    std::printf("%d files, %d damaged copies each: no crash\n", argc - 3, rounds);
    return 0;
  }
  if (argc < 4) return 2;
  g_game = argv[1];
  const uint64_t seed = std::strtoull(argv[2], nullptr, 10);
  const int rounds = std::atoi(argv[3]);
  char out[] = "/tmp/pif_fuzz_out_XXXXXX";
  if (!mkdtemp(out)) return 2;
  GameFiles files;
  if (!files.open_folder(g_game)) return 2;
  g_key = read_xor_key(files);
  fs::Ops ops = fs::ops();
  ops.open = open_file;
  fs::set(ops);
  std::map<std::string, int> ends;
  double slowest = 0;
  int slowest_round = 0;
  uint32_t last = 0;  // files a whole conversion opens
  // PIF_FUZZ_ROUND=n: just that round, to look at a failure again.
  const char* only = std::getenv("PIF_FUZZ_ROUND");
  for (int r = only ? std::atoi(only) : 0; r < rounds; ++r) {
    g_rng = 0x9E3779B97F4A7C15ull * (seed * 100000 + static_cast<uint64_t>(r) + 1);
    const uint32_t odds[] = {2, 5, 20, 60};
    g_odds = odds[rnd(4)];
    g_only = rnd(4) ? 1 + rnd(last ? last : 200) : 0;
    g_opened = 0;
    g_hit.clear();
    if (std::getenv("PIF_FUZZ_VERBOSE")) std::fprintf(stderr, "seed %llu round %d\n", static_cast<unsigned long long>(seed), r);
    JobOptions opt;
    opt.out_dir = out;
    if (argc > 4)
      for (const char* p = argv[4]; *p;) {
        char* e;
        opt.maps.push_back(static_cast<int>(std::strtol(p, &e, 10)));
        p = *e ? e + 1 : e;
      }
    opt.reuse_sprites = rnd(2) == 0;
    if (argc > 4) opt.species = {1, 4, 7, 16};  // the whole of a real game would take minutes a round
    opt.sprites = argc <= 4 || rnd(8) == 0;
    opt.audio = argc <= 4 || rnd(8) == 0;
    alarm(argc > 4 ? 60 : 20);  // a file that keeps the converter busy forever is a bug too
    const auto start = std::chrono::steady_clock::now();
    ConvertJob job(files, opt);
    const bool ok = job.run();
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (took > slowest) slowest = took, slowest_round = r;
    last = std::max(last, g_opened);
    ends[ok ? "converted anyway" : job.error().substr(0, 24)]++;
  }
  for (const auto& e : ends) std::printf("%6d  %s\n", e.second, e.first.c_str());
  std::printf("seed %llu: %d damaged conversions, no crash; slowest %.1f s (round %d)\n", static_cast<unsigned long long>(seed), rounds,
              slowest, slowest_round);
  return 0;
}
