// pif_convert: host front end of the on-device converter (src/convert).
// C1 skeleton: opens the player's game (folder and/or zips), reports what it
// found and times the core readers. Later milestones add the pack outputs.
//   pif_convert info [--game DIR] [--zip FILE]...
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <new>
#include <string>
#include <vector>

#include "audio/decoder.h"
#include "convert/audio_export.h"
#include "convert/font_export.h"
#include "convert/game_data.h"
#include "convert/job.h"
#include "convert/game.h"
#include "convert/game_files.h"
#include "convert/data_export.h"
#include "convert/map_export.h"
#include "convert/mon_export.h"
#include "convert/pack_writer.h"
#include "convert/marshal.h"
#include "convert/png.h"
#include "convert/ruby_literal.h"
#include "convert/script_compiler.h"
#include "convert/sprite_export.h"
#include "core/inflate.h"
#include "core/pack.h"

using namespace pif::convert;


// Debug aid (PIF_RSS): live and peak C++ heap per step, to size the 3DS budget.
namespace {
size_t g_live = 0, g_peak = 0;
}
void* operator new(size_t n) {
  void* p = std::malloc(n ? n : 1);
  if (!p) std::abort();
  g_live += malloc_usable_size(p);
  if (g_live > g_peak) g_peak = g_live;
  return p;
}
void operator delete(void* p) noexcept {
  if (p) g_live -= malloc_usable_size(p);
  std::free(p);
}
void operator delete(void* p, size_t) noexcept { operator delete(p); }

namespace {
void rss(const char* at) {
  if (!std::getenv("PIF_RSS")) return;
  std::FILE* f = std::fopen("/proc/self/status", "r");
  char line[256];
  while (f && std::fgets(line, sizeof line, f))
    if (!std::strncmp(line, "VmRSS", 5) || !std::strncmp(line, "VmHWM", 5)) std::fprintf(stderr, "%s: %s", at, line);
  if (f) std::fclose(f);
  std::fprintf(stderr, "%s: heap in use %zu kB, C++ peak %zu kB\n", at, mallinfo2().uordblks / 1024, g_peak / 1024);
  g_peak = g_live;
}
double now_ms() {
  using namespace std::chrono;
  return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

int usage() {
  std::fprintf(stderr, "usage: pif_convert info|literals|data [--game DIR] [--zip FILE]... [--maps LIST] [--sprites] [--audio] [--ui] [--all] [--reuse-sprites] [--resume] [--logo PNG] [--out DIR]\n       pif_convert compare REF.pak NEW.pak\n       pif_convert audio-check audio.pak\n");
  return 2;
}

int info(GameFiles& files) {
  const GameVersion v = read_game_version(files);
  std::printf("game version: %s\n", v.game.empty() ? "(not found)" : v.game.c_str());
  if (!v.data_file.empty()) std::printf("Data/VERSION: %s\n", v.data_file.c_str());
  const std::vector<uint8_t> key = read_xor_key(files);
  std::printf("data key: %s\n", key.empty() ? "none (plain Marshal)" : "found");
  for (const char* dir : {"Data", "Graphics", "Audio", "Fonts"})
    std::printf("%-9s %zu files\n", dir, files.list_recursive(dir).size());

  std::vector<uint8_t> buf;
  Marshal m;
  double t = now_ms();
  if (!load_marshal(files, "Data/MapInfos.rxdata", key, &buf, &m)) {
    std::fprintf(stderr, "MapInfos.rxdata: %s\n", m.error().empty() ? "missing" : m.error().c_str());
    return 1;
  }
  std::printf("maps: %zu (MapInfos %.1f ms)\n", m.root().pairs.size(), now_ms() - t);

  t = now_ms();
  if (load_marshal(files, "Data/species.dat", key, &buf, &m))
    std::printf("species.dat: %zu entries, %zu bytes (%.1f ms)\n", m.root().pairs.size(), buf.size(), now_ms() - t);
  else
    std::printf("species.dat: %s\n", m.error().empty() ? "missing" : m.error().c_str());

  // PNG decode speed on a sample of battler sprites (C1 speed spike, host side).
  t = now_ms();
  size_t n = 0, px = 0;
  for (const std::string& f : files.list_recursive("Graphics/Battlers")) {
    if (n >= 200) break;
    if (lower_path(f).size() < 4 || lower_path(f).compare(f.size() - 4, 4, ".png") != 0) continue;
    Image img;
    if (files.read(f, buf) && decode_png(buf.data(), buf.size(), &img, nullptr)) {
      ++n;
      px += static_cast<size_t>(img.w) * static_cast<size_t>(img.h);
    }
  }
  if (n) std::printf("png: %zu battlers, %.2f Mpx, %.2f ms each\n", n, px / 1e6, (now_ms() - t) / n);
  return 0;
}
// Everything read from the game's scripts, in literal_golden.rb's format.
int literals(GameFiles& files) {
  ScriptLiterals lit;
  const double t = now_ms();
  if (!lit.load(files)) return 1;
  std::fprintf(stderr, "scripts scanned in %.0f ms\n", now_ms() - t);
  for (const auto& kv : lit.constants()) std::printf("const %s %s\n", kv.first.c_str(), dump(kv.second).c_str());
  for (const std::string& name : lit.table_names()) {
    std::vector<RValue> rows;
    if (!lit.table(name, name != "TerrainTag", &rows)) {
      std::printf("table %s !\n", name.c_str());
      continue;
    }
    for (const RValue& r : rows) std::printf("table %s %s\n", name.c_str(), dump(r).c_str());
  }
  return 0;
}

std::vector<int> parse_list(const char* s) {
  std::vector<int> out;
  while (*s) {
    char* e = nullptr;
    const long a = std::strtol(s, &e, 10);
    long b = a;
    if (*e == '-') b = std::strtol(e + 1, &e, 10);
    for (long k = a; k <= b; ++k) out.push_back(static_cast<int>(k));
    s = *e == ',' ? e + 1 : e;
    if (e == s && *s) break;
  }
  return out;
}

// The packs, like export.rb (--no-sprites --no-audio unless asked for).
int data(GameFiles& files, const std::vector<int>& maps, const std::vector<int>& species, const std::string& out_dir,
         bool sprites, bool audio_pak, bool ui, const std::string& logo, bool reuse, bool resume) {
  JobOptions opt;
  if (!maps.empty()) opt.maps = maps;
  opt.species = species;
  opt.out_dir = out_dir;
  opt.logo = logo;
  opt.reuse_sprites = reuse;
  opt.resume = resume;
  opt.sprites = sprites;
  opt.audio = audio_pak;
  opt.ui = ui;
  ConvertJob job(files, opt);
  const double t = now_ms();
  std::string last;
  job.progress = [&](const std::string& step, int done, int total) {
    if (step != last) {
      rss(last.c_str());
      last = step;
      if (std::getenv("PIF_PROGRESS")) std::fprintf(stderr, "[%d/%d] %s\n", done, total, step.c_str());
    }
    return true;
  };
  job.log = [&](const std::string& line) { std::fprintf(stderr, "%s (%.0f ms)\n", line.c_str(), now_ms() - t); };
  if (!job.run()) {
    std::fprintf(stderr, "convert: %s\n", job.error().c_str());
    return 1;
  }
  return 0;
}

bool read_file(const char* path, std::vector<uint8_t>* out) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  uint8_t buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->insert(out->end(), buf, buf + n);
  std::fclose(f);
  return true;
}

uint32_t le32(const std::vector<uint8_t>& b, size_t o) {
  return o + 4 <= b.size() ? b[o] | b[o + 1] << 8 | b[o + 2] << 16 | static_cast<uint32_t>(b[o + 3]) << 24 : 0;
}

// Compiles every script in a script_golden.rb list, printing its format.
int scripts(GameFiles& files, const std::string& list_path) {
  Game game(files);
  if (!game.open()) return 1;
  std::vector<uint8_t> list;
  if (!read_file(list_path.c_str(), &list)) return 2;
  auto unhex = [](const std::string& h) {
    std::string o;
    for (size_t i = 0; i + 1 < h.size(); i += 2) o += static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16));
    return o;
  };
  auto hex = [](const std::vector<uint8_t>& b) {
    static const char* d = "0123456789abcdef";
    std::string o;
    for (uint8_t c : b) o += d[c >> 4], o += d[c & 15];
    return o;
  };
  const std::string text(list.begin(), list.end());
  const double t = now_ms();
  size_t p = 0, n = 0;
  while (p < text.size()) {
    size_t e = text.find('\n', p);
    if (e == std::string::npos) e = text.size();
    const std::string line = text.substr(p, e - p);
    p = e + 1;
    if (line.size() < 2) continue;
    const char kind = line[0];
    const std::string src_hex = line.substr(2);
    Assembler a;
    ScriptCompiler sc(a, [&](const std::string& name) { return game.constant(name); });
    const bool ok = kind == 'S' ? sc.statements(unhex(src_hex)) : sc.expression(unhex(src_hex));
    std::vector<uint8_t> blob;
    std::string err;
    std::printf("%c %s %s\n", kind, src_hex.c_str(), ok && a.finish(&blob, &err) ? hex(blob).c_str() : "!");
    ++n;
  }
  std::fprintf(stderr, "%zu scripts in %.0f ms\n", n, now_ms() - t);
  return 0;
}

// A compressed pack (PIFZ) as the plain pack inside.
bool read_pack(const char* path, std::vector<uint8_t>* out) {
  if (!read_file(path, out)) return false;
  if (out->size() < pif::kZipPackHeader || std::memcmp(out->data(), "PIFZ", 4) != 0) return true;
  std::vector<uint8_t> raw(le32(*out, 4));
  const long n = pif::zlib_inflate(out->data() + pif::kZipPackHeader, out->size() - pif::kZipPackHeader, raw.data(), raw.size());
  if (n != static_cast<long>(raw.size())) return false;
  *out = std::move(raw);
  return true;
}

// Record-by-record comparison of two packs (A = reference).
int compare(const char* a_path, const char* b_path) {
  std::vector<uint8_t> a, b;
  if (!read_pack(a_path, &a) || !read_pack(b_path, &b)) return 2;
  auto toc = [](const std::vector<uint8_t>& p) {
    std::vector<std::pair<std::string, std::pair<uint32_t, uint32_t>>> out;
    const uint32_t n = le32(p, 8), off = le32(p, 12);
    for (uint32_t i = 0; i < n; ++i) {
      const size_t e = off + 16 * i;
      if (e + 16 > p.size()) break;
      out.push_back({std::string(reinterpret_cast<const char*>(&p[e]), 4), {le32(p, e + 4), le32(p, e + 8)}});
    }
    return out;
  };
  const auto ta = toc(a), tb = toc(b);
  int bad = 0;
  for (const auto& ra : ta) {
    const auto* rb = static_cast<const std::pair<std::string, std::pair<uint32_t, uint32_t>>*>(nullptr);
    for (const auto& x : tb)
      if (x.first == ra.first) rb = &x;
    if (!rb) {
      std::printf("%s missing\n", ra.first.c_str());
      continue;
    }
    const uint32_t la = ra.second.second, lb = rb->second.second;
    size_t diff = SIZE_MAX;
    for (size_t k = 0; k < std::min(la, lb); ++k)
      if (a[ra.second.first + k] != b[rb->second.first + k]) {
        diff = k;
        break;
      }
    if (diff == SIZE_MAX && la == lb) {
      std::printf("%s same (%u bytes)\n", ra.first.c_str(), la);
    } else {
      ++bad;
      std::printf("%s DIFFERS: %u vs %u bytes, first difference at %zu\n", ra.first.c_str(), la, lb,
                  diff == SIZE_MAX ? static_cast<size_t>(std::min(la, lb)) : diff);
    }
  }
  return bad ? 1 : 0;
}
// Decodes every MP3/WAV sound in an audio.pak (Vorbis needs Tremor, 3DS only)
// and prints its format and length; exit 1 if any fails to decode.
int audio_check(const char* path) {
  std::FILE* f = std::fopen(path, "rb");
  if (!f) return 1;
  std::vector<uint8_t> pak;
  uint8_t buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) pak.insert(pak.end(), buf, buf + n);
  std::fclose(f);
  auto rd32 = [&](size_t o) { return pak[o] | pak[o + 1] << 8 | pak[o + 2] << 16 | static_cast<uint32_t>(pak[o + 3]) << 24; };
  if (pak.size() < 32) return 1;
  const uint32_t records = rd32(8), toc = rd32(12);
  uint32_t aidx = 0, adat = 0;
  for (uint32_t i = 0; i < records; ++i) {
    const size_t e = toc + i * 16;
    if (!std::memcmp(&pak[e], "AIDX", 4)) aidx = rd32(e + 4);
    if (!std::memcmp(&pak[e], "ADAT", 4)) adat = rd32(e + 4);
  }
  const int count = pak[aidx] | pak[aidx + 1] << 8;
  int bad = 0, checked = 0;
  struct Ctx { const uint8_t* p; };
  for (int i = 0; i < count; ++i) {
    const size_t e = aidx + 4 + i * 16;
    const auto codec = static_cast<pif::audio::Codec>(pak[e + 13]);
    if (codec == pif::audio::Codec::Vorbis) continue;
    Ctx ctx{&pak[adat + rd32(e + 4)]};
    pif::audio::Reader r;
    r.ctx = &ctx;
    r.size = rd32(e + 8);
    r.read_at = [](void* c, uint32_t pos, void* dst, size_t len) {
      std::memcpy(dst, static_cast<Ctx*>(c)->p + pos, len);
      return len;
    };
    const uint32_t size = r.size;
    r.read_at = nullptr;
    struct Bounded { const uint8_t* p; uint32_t size; } b{ctx.p, size};
    r.ctx = &b;
    r.read_at = [](void* c, uint32_t pos, void* dst, size_t len) -> size_t {
      auto* bb = static_cast<Bounded*>(c);
      if (pos >= bb->size) return 0;
      if (len > bb->size - pos) len = bb->size - pos;
      std::memcpy(dst, bb->p + pos, len);
      return len;
    };
    pif::audio::Decoder* d = pif::audio::make_decoder(codec);
    long frames = 0;
    bool ok = d && d->open(r);
    if (ok) {
      static int16_t pcm[4096 * 2];
      int got;
      // PIF_AUDIO_DUMP=dir writes each sound's PCM (s16le) as <key>.raw, to compare with ffmpeg.
      std::FILE* dump = nullptr;
      if (const char* dir = std::getenv("PIF_AUDIO_DUMP")) {
        char name[512];
        std::snprintf(name, sizeof name, "%s/%08x.raw", dir, rd32(e));
        dump = std::fopen(name, "wb");
      }
      while ((got = d->read(pcm, 4096)) > 0) {
        frames += got;
        if (dump) std::fwrite(pcm, 2, static_cast<size_t>(got) * d->channels(), dump);
      }
      if (dump) std::fclose(dump);
    }
    std::printf("%08x %s %s %ld Hz %d ch %.2f s\n", rd32(e), codec == pif::audio::Codec::Mp3 ? "mp3" : "wav",
                ok ? "ok" : "FAILED", ok ? d->rate() : 0, ok ? d->channels() : 0, ok ? double(frames) / d->rate() : 0.0);
    bad += !ok || frames == 0;
    checked++;
    delete d;
  }
  std::printf("%d decoded, %d failed\n", checked - bad, bad);
  return bad ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  const std::string cmd = argv[1];
  if (cmd == "compare" && argc == 4) return compare(argv[2], argv[3]);
  if (cmd == "audio-check" && argc == 3) return audio_check(argv[2]);
  std::vector<int> maps, species;
  std::string out = "data.pak", logo;
  GameFiles files;
  bool any = false, sprites = false, audio_pak = false, ui = false, reuse = false, resume = false;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--game") && i + 1 < argc) {
      if (!files.open_folder(argv[++i])) { std::fprintf(stderr, "cannot open folder %s\n", argv[i]); return 1; }
      any = true;
    } else if (!std::strcmp(argv[i], "--zip") && i + 1 < argc) {
      if (!files.add_zip(argv[++i])) { std::fprintf(stderr, "cannot read zip %s\n", argv[i]); return 1; }
      any = true;
    } else if (!std::strcmp(argv[i], "--maps") && i + 1 < argc) {
      maps = parse_list(argv[++i]);
    } else if (!std::strcmp(argv[i], "--species") && i + 1 < argc) {
      species = parse_list(argv[++i]);
    } else if (!std::strcmp(argv[i], "--logo") && i + 1 < argc) {
      logo = argv[++i];
    } else if (!std::strcmp(argv[i], "--ui")) {
      ui = true;
    } else if (!std::strcmp(argv[i], "--all")) {
      ui = audio_pak = sprites = true;
    } else if (!std::strcmp(argv[i], "--audio")) {
      audio_pak = true;
    } else if (!std::strcmp(argv[i], "--reuse-sprites")) {
      reuse = true;
    } else if (!std::strcmp(argv[i], "--resume")) {
      resume = true;
    } else if (!std::strcmp(argv[i], "--sprites")) {
      sprites = true;
    } else if (!std::strcmp(argv[i], "--out") && i + 1 < argc) {
      out = argv[++i];
    } else {
      return usage();
    }
  }
  if (!any) return usage();
  if (cmd == "info") return info(files);
  if (cmd == "literals") return literals(files);
  if (cmd == "data") return data(files, maps, species, out, sprites, audio_pak, ui, logo, reuse, resume);
  if (cmd == "scripts") return scripts(files, out);
  return usage();
}
