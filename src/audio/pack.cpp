#include "audio/pack.h"

#include <cstring>

#include "core/bytes.h"

namespace pif::audio {

namespace {
constexpr uint32_t kFnvBasis = 0x811c9dc5u, kFnvPrime = 0x01000193u;

uint32_t fnv(uint32_t h, const char* s, size_t n) {
  for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<uint8_t>(s[i])) * kFnvPrime;
  return h;
}

bool ext_is_audio(const char* dot) {
  static const char* const kExts[] = {".ogg", ".mp3", ".wav", ".mid", ".midi", ".wma"};
  for (const char* e : kExts) {
    size_t i = 0;
    for (; e[i] && dot[i]; ++i) {
      char c = dot[i];
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      if (c != e[i]) break;
    }
    if (!e[i] && !dot[i]) return true;
  }
  return false;
}

const char* kCatNames[] = {"bgm/", "me/", "se/", "cry/", "bgs/"};
constexpr uint32_t kIndexEntry = 16, kMapEntry = 12, kTrainerEntry = 8;
}  // namespace

uint32_t sound_key(Cat cat, const char* name) {
  if (!name) name = "";
  const char* base = name;
  for (const char* p = name; *p; ++p)
    if (*p == '/' || *p == '\\') base = p + 1;
  size_t n = std::strlen(base);
  const char* dot = std::strrchr(base, '.');
  if (dot && ext_is_audio(dot)) n = static_cast<size_t>(dot - base);
  const char* c = kCatNames[static_cast<int>(cat)];
  uint32_t h = fnv(kFnvBasis, c, std::strlen(c));
  for (size_t i = 0; i < n; ++i) {
    char ch = base[i];
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    h = (h ^ static_cast<uint8_t>(ch)) * kFnvPrime;
  }
  return h;
}

uint32_t cry_key(int species) {
  char buf[24];
  const int n = std::snprintf(buf, sizeof buf, "cry/%d", species);
  return fnv(kFnvBasis, buf, n > 0 ? static_cast<size_t>(n) : 0);
}

AudioPack::Error AudioPack::open(const char* path, Arena& arena) {
  count_ = 0;
  std::FILE* f = std::fopen(path, "rb");
  if (!f) return Error::Missing;
  uint8_t h[32];
  if (std::fread(h, 1, sizeof h, f) != sizeof h || std::memcmp(h, "PIFK", 4) != 0 || rd16(h + 4) != 1 ||
      rd16(h + 6) != 4) {
    std::fclose(f);
    return Error::BadHeader;
  }
  const uint32_t records = rd32(h + 8), toc = rd32(h + 12);
  struct Rec {
    uint32_t off = 0, size = 0;
  } aidx, amap, abgs, atrn, adef, adat;
  for (uint32_t i = 0; i < records; ++i) {
    uint8_t e[16];
    if (std::fseek(f, static_cast<long>(toc + i * 16), SEEK_SET) != 0 || std::fread(e, 1, 16, f) != 16) break;
    const uint32_t cc = rd32(e);
    Rec r{rd32(e + 4), rd32(e + 8)};
    if (cc == fourcc("AIDX")) aidx = r;
    else if (cc == fourcc("AMAP")) amap = r;
    else if (cc == fourcc("ABGS")) abgs = r;
    else if (cc == fourcc("ATRN")) atrn = r;
    else if (cc == fourcc("ADEF")) adef = r;
    else if (cc == fourcc("ADAT")) adat = r;
  }
  if (!aidx.off || !adat.off || aidx.size < 4) {
    std::fclose(f);
    return Error::NoIndex;
  }
  const size_t mark = arena.mark();
  auto load = [&](const Rec& r) -> const uint8_t* {
    if (!r.off || !r.size) return nullptr;
    auto* p = static_cast<uint8_t*>(arena.alloc(r.size, 4));
    if (!p) return nullptr;
    if (std::fseek(f, static_cast<long>(r.off), SEEK_SET) != 0 || std::fread(p, 1, r.size, f) != r.size)
      return nullptr;
    return p;
  };
  const uint8_t* idx = load(aidx);
  const uint8_t* maps = load(amap);
  const uint8_t* amb = load(abgs);
  const uint8_t* trn = load(atrn);
  const uint8_t* def = load(adef);
  std::fclose(f);
  if (!idx || 4u + kIndexEntry * rd16(idx) > aidx.size) {
    arena.rewind(mark);
    return idx ? Error::NoIndex : Error::NoMemory;
  }
  std::snprintf(path_, sizeof path_, "%s", path);
  index_ = idx + 4;
  count_ = rd16(idx);
  data_off_ = adat.off;
  if (maps && 4u + kMapEntry * rd16(maps) <= amap.size) {
    maps_ = maps + 4;
    map_count_ = rd16(maps);
  }
  ambience_count_ = 0;
  if (amb && 4u + kMapEntry * rd16(amb) <= abgs.size) {
    ambience_ = amb + 4;
    ambience_count_ = rd16(amb);
  }
  if (trn && 4u + kTrainerEntry * rd16(trn) <= atrn.size) {
    trainers_ = trn + 4;
    trainer_count_ = rd16(trn);
  }
  if (def)
    for (uint32_t i = 0; i < static_cast<uint32_t>(Default::Count) && 4 * (i + 1) <= adef.size; ++i)
      defaults_[i] = rd32(def + 4 * i);
  return Error::None;
}

bool AudioPack::find(uint32_t key, Sound* out) const {
  if (!key) return false;
  int lo = 0, hi = count_ - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint8_t* e = index_ + mid * kIndexEntry;
    const uint32_t k = rd32(e);
    if (k == key) {
      out->key = k;
      out->offset = data_off_ + rd32(e + 4);
      out->size = rd32(e + 8);
      out->cat = e[12] <= 4 ? static_cast<Cat>(e[12]) : Cat::Se;
      out->codec = e[13] <= 2 ? static_cast<Codec>(e[13]) : Codec::Vorbis;
      return true;
    }
    if (k < key) lo = mid + 1;
    else hi = mid - 1;
  }
  return false;
}

bool AudioPack::map_music(int map_id, MapMusic* out) const { return map_track(maps_, map_count_, map_id, out); }

bool AudioPack::map_track(const uint8_t* table, int count, int map_id, MapMusic* out) {
  for (int i = 0; i < count; ++i) {
    const uint8_t* e = table + i * kMapEntry;
    if (rd16(e) != map_id) continue;
    out->autoplay = e[2] != 0;
    out->volume = e[3];
    out->pitch = e[4];
    out->key = rd32(e + 8);
    return true;
  }
  return false;
}

uint32_t AudioPack::trainer_music(uint32_t type_hash) const {
  for (int i = 0; i < trainer_count_; ++i)
    if (rd32(trainers_ + i * kTrainerEntry) == type_hash) return rd32(trainers_ + i * kTrainerEntry + 4);
  return 0;
}

uint32_t AudioPack::default_key(Default d) const {
  const int i = static_cast<int>(d);
  return i >= 0 && i < static_cast<int>(Default::Count) ? defaults_[i] : 0;
}

}  // namespace pif::audio
