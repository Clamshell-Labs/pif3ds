#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "audio/decoder.h"
#include "audio/director.h"
#include "audio/pack.h"
#include "core/arena.h"
#include "core/symbol.h"
#include "pack_builder.h"
#include "test.h"

using namespace pif;
using namespace pif::audio;

namespace {

void put32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}
void put16(std::vector<uint8_t>& v, uint16_t x) {
  v.push_back(static_cast<uint8_t>(x));
  v.push_back(static_cast<uint8_t>(x >> 8));
}

struct Recorder : Backend {
  std::vector<std::string> log;
  bool jingle = false;
  void add(const char* what, uint32_t key, int a = 0) {
    char b[64];
    std::snprintf(b, sizeof b, "%s %08x %d", what, key, a);
    log.push_back(b);
  }
  void music_play(const Sound& s, int volume, int) override { add("music", s.key, volume); }
  void music_stop(int frames) override { add("stop", 0, frames); }
  void music_pause(bool p) override { add(p ? "pause" : "resume", 0); }
  void music_volume(int v) override { add("volume", 0, v); }
  void jingle_play(const Sound& s, int, int) override {
    jingle = true;
    add("me", s.key);
  }
  void jingle_stop() override { jingle = false; }
  bool jingle_playing() const override { return jingle; }
  void se_play(const Sound& s, int volume, int) override { add("se", s.key, volume); }
  void ambient_play(const Sound& s, int, int pitch) override { add("bgs", s.key, pitch); }
  void ambient_stop(int frames) override { add("bgs stop", 0, frames); }
};

// A pack with three sounds, two maps and one trainer type.
std::string write_pack(uint32_t pallet, uint32_t route, uint32_t heal, uint32_t wild,
                       uint32_t rumble = 0) {
  std::vector<uint32_t> keys = {pallet, route, heal, wild};
  if (rumble) keys.push_back(rumble);
  std::sort(keys.begin(), keys.end());
  std::vector<uint8_t> idx, dat;
  put16(idx, static_cast<uint16_t>(keys.size()));
  put16(idx, 0);
  for (uint32_t k : keys) {
    put32(idx, k);
    put32(idx, static_cast<uint32_t>(dat.size()));
    put32(idx, 4);
    idx.push_back(k == heal ? 1 : k == rumble ? 4 : 0);
    idx.push_back(0);
    put16(idx, 0);
    put32(dat, k);
  }
  std::vector<uint8_t> amap;
  put16(amap, 2);
  put16(amap, 0);
  for (int m = 0; m < 2; ++m) {
    put16(amap, m == 0 ? 42 : 78);
    amap.push_back(1);
    amap.push_back(100);
    amap.push_back(100);
    amap.push_back(0);
    put16(amap, 0);
    put32(amap, m == 0 ? pallet : route);
  }
  std::vector<uint8_t> atrn;
  put16(atrn, 0);
  put16(atrn, 0);
  std::vector<uint8_t> adef;
  for (int i = 0; i < static_cast<int>(Default::Count); ++i) put32(adef, i == 0 ? wild : 0);
  std::vector<uint8_t> abgs;  // the second map starts the background sound
  put16(abgs, 1);
  put16(abgs, 0);
  put16(abgs, 78);
  for (int b : {1, 80, 50, 0, 0, 0}) abgs.push_back(static_cast<uint8_t>(b));
  put32(abgs, rumble);
  test::PackBuilder pack(4);
  pack.add("AIDX", idx);
  if (rumble) pack.add("ABGS", abgs);
  const std::vector<uint8_t> bytes = pack
                                         .add("AMAP", amap)
                                         .add("ATRN", atrn)
                                         .add("ADEF", adef)
                                         .add("ADAT", dat)
                                         .build();
  const std::string path = "build/host/test_audio.pak";
  std::FILE* f = std::fopen(path.c_str(), "wb");
  std::fwrite(bytes.data(), 1, bytes.size(), f);
  std::fclose(f);
  return path;
}

}  // namespace

PIF_TEST(audio_keys_match_the_exporter) {
  // AudioRefs.key: "<cat>/<base name>" lower-cased, no directories or extension.
  PIF_EXPECT_EQ(sound_key(Cat::Bgm, "Pallet Town"), symbol_hash("bgm/pallet town"));
  PIF_EXPECT_EQ(sound_key(Cat::Me, "../../Audio/ME/wild-victory.ogg"), symbol_hash("me/wild-victory"));
  PIF_EXPECT_EQ(sound_key(Cat::Se, "Door exit"), symbol_hash("se/door exit"));
  PIF_EXPECT_EQ(cry_key(25), symbol_hash("cry/25"));
}

PIF_TEST(audio_director_follows_maps_mes_and_battles) {
  const uint32_t pallet = sound_key(Cat::Bgm, "Pallet Town"), route = sound_key(Cat::Bgm, "route1");
  const uint32_t heal = sound_key(Cat::Me, "Pokemon Healing"), wild = sound_key(Cat::Bgm, "Battle wild");
  const std::string path = write_pack(pallet, route, heal, wild);
  static uint8_t mem[64 * 1024];
  Arena arena(mem, sizeof mem);
  AudioPack pack;
  PIF_EXPECT_EQ(pack.open(path.c_str(), arena) == AudioPack::Error::None, true);
  PIF_EXPECT_EQ(pack.count(), 4);
  MapMusic mm;
  PIF_EXPECT_EQ(pack.map_music(78, &mm), true);
  PIF_EXPECT_EQ(mm.key, route);
  Recorder rec;
  Director d;
  d.attach(&pack, &rec);
  d.set_volumes(10, 10);
  d.enter_map(42);
  d.enter_map(42);  // same track: keeps playing
  PIF_EXPECT_EQ(rec.log.size(), static_cast<size_t>(1));
  d.play_me(heal);
  PIF_EXPECT_EQ(rec.log.back() == "me " + std::string([&] { char b[9]; std::snprintf(b, 9, "%08x", heal); return std::string(b); }()) + " 0", true);
  rec.jingle = false;
  d.update();
  PIF_EXPECT_EQ(rec.log.back() == "resume 00000000 0", true);
  d.battle_start(pack.default_key(Default::WildBgm));
  d.enter_map(78);  // a transfer during the battle waits for battle_end
  PIF_EXPECT_EQ(d.bgm().key, wild);
  d.battle_end();
  PIF_EXPECT_EQ(d.bgm().key, route);
  d.set_volumes(5, 10);
  PIF_EXPECT_EQ(rec.log.back() == "volume 00000000 50", true);
  d.play_bgm(sound_key(Cat::Bgm, "not in the pack"));
  PIF_EXPECT_EQ(d.bgm().key, 0u);
}

PIF_TEST(audio_background_sound_loops_beside_the_music) {
  const uint32_t pallet = sound_key(Cat::Bgm, "Pallet Town"), route = sound_key(Cat::Bgm, "route1");
  const uint32_t heal = sound_key(Cat::Me, "Pokemon Healing"), wild = sound_key(Cat::Bgm, "Battle wild");
  const uint32_t rumble = sound_key(Cat::Bgs, "Flee.WAV");
  PIF_EXPECT_EQ(rumble, symbol_hash("bgs/flee"));
  const std::string path = write_pack(pallet, route, heal, wild, rumble);
  static uint8_t mem[64 * 1024];
  Arena arena(mem, sizeof mem);
  AudioPack pack;
  PIF_EXPECT_EQ(pack.open(path.c_str(), arena) == AudioPack::Error::None, true);
  Recorder rec;
  Director d;
  d.attach(&pack, &rec);
  d.set_volumes(10, 10);
  d.enter_map(42);
  PIF_EXPECT_EQ(d.bgs().key, 0u);
  d.enter_map(78);
  PIF_EXPECT_EQ(d.bgs().key, rumble);
  PIF_EXPECT_EQ(d.bgs().pitch, 50);
  PIF_EXPECT_EQ(d.bgm().key, route);
  const size_t plays = rec.log.size();
  d.enter_map(78);  // already on
  PIF_EXPECT_EQ(rec.log.size(), plays);
  d.enter_map(42);  // a map without one keeps it
  PIF_EXPECT_EQ(d.bgs().key, rumble);
  d.battle_start(wild);  // silent in battle, back afterwards
  PIF_EXPECT_EQ(d.bgs().key, 0u);
  d.battle_end();
  PIF_EXPECT_EQ(d.bgs().key, rumble);
  PIF_EXPECT_EQ(d.bgs().pitch, 50);
  d.memorize();
  d.fade_bgs(60);
  PIF_EXPECT_EQ(rec.log.back() == "bgs stop 00000000 60", true);
  PIF_EXPECT_EQ(d.bgs().key, 0u);
  d.restore();
  PIF_EXPECT_EQ(d.bgs().key, rumble);
  d.play_bgs(0);
  PIF_EXPECT_EQ(d.bgs().key, 0u);
}

namespace {
size_t vec_read_at(void* ctx, uint32_t pos, void* dst, size_t n) {
  auto* v = static_cast<std::vector<uint8_t>*>(ctx);
  if (pos >= v->size()) return 0;
  n = std::min(n, v->size() - pos);
  std::copy(v->begin() + pos, v->begin() + pos + n, static_cast<uint8_t*>(dst));
  return n;
}

std::vector<uint8_t> wav(int channels, int bits, int rate, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> w = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'L', 'I', 'S', 'T', 2, 0, 0, 0, 'x', 'y'};
  const uint8_t fmt[] = {'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0};
  w.insert(w.end(), fmt, fmt + sizeof fmt);
  w.push_back(static_cast<uint8_t>(channels));
  w.push_back(0);
  put32(w, static_cast<uint32_t>(rate));
  put32(w, static_cast<uint32_t>(rate * channels * bits / 8));
  w.push_back(static_cast<uint8_t>(channels * bits / 8));
  w.push_back(0);
  w.push_back(static_cast<uint8_t>(bits));
  w.push_back(0);
  w.insert(w.end(), {'d', 'a', 't', 'a'});
  put32(w, static_cast<uint32_t>(data.size()));
  w.insert(w.end(), data.begin(), data.end());
  return w;
}
}  // namespace

PIF_TEST(audio_wav_decoder_reads_8_16_and_24_bit_pcm) {
  struct Case {
    int ch, bits;
    std::vector<uint8_t> data;
    std::vector<int16_t> want;
  } cases[] = {
      {1, 8, {128, 255, 0}, {0, 127 << 8, -32768}},
      {2, 16, {0x34, 0x12, 0xFF, 0xFF, 0, 0x80, 1, 0}, {0x1234, -1, -32768, 1}},
      {1, 24, {0x99, 0x34, 0x12, 0x00, 0x00, 0x80}, {0x1234, -32768}},
  };
  for (const Case& c : cases) {
    std::vector<uint8_t> file = wav(c.ch, c.bits, 12000, c.data);
    Codec codec;
    PIF_EXPECT_EQ(static_cast<int>(sniff_codec(file.data(), file.size(), &codec) && codec == Codec::Wav), 1);
    Decoder* d = make_decoder(Codec::Wav);
    Reader r;
    r.ctx = &file;
    r.size = static_cast<uint32_t>(file.size());
    r.read_at = vec_read_at;
    PIF_EXPECT_EQ(static_cast<int>(d->open(r)), 1);
    PIF_EXPECT_EQ(d->channels(), c.ch);
    PIF_EXPECT_EQ(d->rate(), 12000);
    std::vector<int16_t> out(16, 7);
    const int n = d->read(out.data(), 8);
    PIF_EXPECT_EQ(n * c.ch, static_cast<int>(c.want.size()));
    for (size_t i = 0; i < c.want.size(); ++i) PIF_EXPECT_EQ(out[i], c.want[i]);
    PIF_EXPECT_EQ(d->read(out.data(), 8), 0);
    PIF_EXPECT_EQ(static_cast<int>(d->rewind()), 1);
    PIF_EXPECT_EQ(d->read(out.data(), 8) * c.ch, static_cast<int>(c.want.size()));
    delete d;
  }
  const uint8_t mp3[] = {0xFF, 0xFB, 0x90, 0x00}, ogg[] = {'O', 'g', 'g', 'S'}, junk[] = {'M', 'T', 'h', 'd'};
  Codec codec;
  PIF_EXPECT_EQ(static_cast<int>(sniff_codec(mp3, 4, &codec) && codec == Codec::Mp3), 1);
  PIF_EXPECT_EQ(static_cast<int>(sniff_codec(ogg, 4, &codec) && codec == Codec::Vorbis), 1);
  PIF_EXPECT_EQ(static_cast<int>(!sniff_codec(junk, 4, &codec)), 1);
}
