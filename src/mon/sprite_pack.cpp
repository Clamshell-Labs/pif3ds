#include "mon/sprite_pack.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "core/bytes.h"
#include "core/inflate.h"
#include "mon/pokemon.h"

namespace pif::mon {

namespace {
constexpr uint32_t kEntry = 16;
}

bool SpritePack::read_at(uint32_t off, void* dst, size_t size) const {
  return file_ && std::fseek(file_, static_cast<long>(off), SEEK_SET) == 0 && std::fread(dst, 1, size, file_) == size;
}

SpritePack::Error SpritePack::open(const char* path, Arena& arena) {
  close();
  file_ = std::fopen(path, "rb");
  if (!file_) return Error::Missing;
  uint8_t h[32];
  if (!read_at(0, h, sizeof h) || std::memcmp(h, "PIFK", 4) != 0 || rd16(h + 4) != 1 || rd16(h + 6) != 3) {
    close();
    return Error::BadHeader;
  }
  const uint32_t count = rd32(h + 8), toc = rd32(h + 12);
  uint32_t mhed_off = 0, mhed_size = 0, maut_off = 0, maut_size = 0;
  for (uint32_t i = 0; i < count; ++i) {
    uint8_t e[16];
    if (!read_at(toc + i * 16, e, 16)) break;
    const uint32_t off = rd32(e + 4), size = rd32(e + 8);
    switch (rd32(e)) {
      case fourcc("MIDX"):
      case fourcc("MALT"): {
        const int k = rd32(e) == fourcc("MALT");
        uint8_t n[4];
        if (size < 8 || !read_at(off, n, 4) || rd32(n) > (size - 8) / kEntry) break;
        index_off_[k] = off + 8;
        index_n_[k] = rd32(n);
        break;
      }
      case fourcc("MHED"): mhed_off = off, mhed_size = size; break;
      case fourcc("MDAT"): data_off_ = off; break;
      case fourcc("MAUT"): maut_off = off, maut_size = size; break;
      case fourcc("MART"): works_off_ = off, works_size_ = size; break;
      default: break;
    }
  }
  if (!index_off_[0] || !data_off_ || !load_heads(mhed_off, mhed_size)) {
    close();
    return Error::NoIndex;
  }
  load_authors(maut_off, maut_size, arena);
  count_ = static_cast<int>(index_n_[0] + index_n_[1]);
  return Error::None;
}

// MHED: u32 count, then u16 head, u16 0, u32 first and count in MIDX, u32
// first and count in MALT. Without one (the Ruby exporter's packs, which are
// small and have no alternates) the rows are read through once.
bool SpritePack::load_heads(uint32_t off, uint32_t size) {
  std::vector<uint8_t> b;
  if (off) {
    if (size < 4 || size > 1024 * 1024) return false;
    b.resize(size);
    if (!read_at(off, b.data(), size) || rd32(b.data()) > (size - 4) / 20) return false;
    heads_.resize(rd32(b.data()));
    for (size_t i = 0; i < heads_.size(); ++i) {
      const uint8_t* p = b.data() + 4 + 20 * i;
      Head& h = heads_[i];
      h.head = rd16(p);
      for (int k = 0; k < 2; ++k) {
        h.first[k] = rd32(p + 4 + 8 * k);
        h.count[k] = rd32(p + 8 + 8 * k);
        if (h.first[k] > index_n_[k] || h.count[k] > index_n_[k] - h.first[k]) return false;
      }
      if (i && h.head <= heads_[i - 1].head) return false;
    }
    return true;
  }
  b.resize(256 * kEntry);
  for (uint32_t i = 0; i < index_n_[0];) {
    const uint32_t n = index_n_[0] - i < 256 ? index_n_[0] - i : 256;
    if (!read_at(index_off_[0] + i * kEntry, b.data(), n * kEntry)) return false;
    for (uint32_t k = 0; k < n; ++k, ++i) {
      const auto head = static_cast<uint16_t>(rd32(b.data() + k * kEntry) >> 16);
      if (heads_.empty() || heads_.back().head != head) {
        Head h;
        h.head = head;
        h.first[0] = i;
        heads_.push_back(h);
      }
      ++heads_.back().count[0];
    }
  }
  return true;
}

const SpritePack::Rows* SpritePack::rows(uint16_t head) const {
  ++clock_;
  Rows* slot = &cache_[0];
  for (Rows& r : cache_) {
    if (r.head == head) {
      r.used = clock_;
      return &r;
    }
    if (r.used < slot->used) slot = &r;
  }
  const auto h = std::lower_bound(heads_.begin(), heads_.end(), head, [](const Head& a, uint16_t want) { return a.head < want; });
  if (h == heads_.end() || h->head != head) return nullptr;
  slot->head = -1;
  slot->used = 0;
  for (int k = 0; k < 2; ++k) {
    slot->row[k].resize(h->count[k] * kEntry);
    if (h->count[k] && !read_at(index_off_[k] + h->first[k] * kEntry, slot->row[k].data(), slot->row[k].size())) return nullptr;
  }
  slot->head = head;
  slot->used = clock_;
  return slot;
}

int SpritePack::lower(const std::vector<uint8_t>& rows, uint32_t k) {
  int lo = 0, hi = static_cast<int>(rows.size() / kEntry);
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    if (rd32(rows.data() + kEntry * static_cast<size_t>(mid)) < k) lo = mid + 1;
    else hi = mid;
  }
  return lo;
}

const uint8_t* SpritePack::row(uint16_t body, uint16_t head, uint8_t pick) const {
  const Rows* r = file_ ? rows(head ? head : body) : nullptr;
  if (!r) return nullptr;
  const uint32_t k = key(body, head);
  auto at = [&](int which, int i) {
    const std::vector<uint8_t>& v = r->row[which];
    const size_t off = kEntry * static_cast<size_t>(i);
    return off < v.size() && rd32(v.data() + off) == k ? v.data() + off : nullptr;
  };
  if (pick)
    for (int i = lower(r->row[1], k); const uint8_t* e = at(1, i); ++i)
      if (e[12] + 1 == pick) return e;
  return at(0, lower(r->row[0], k));
}

int SpritePack::alternates(uint16_t body, uint16_t head, uint8_t* picks, int max) const {
  const Rows* r = file_ ? rows(head ? head : body) : nullptr;
  if (!r) return 0;
  const std::vector<uint8_t>& v = r->row[1];
  int n = 0;
  for (size_t off = kEntry * static_cast<size_t>(lower(v, key(body, head))); off < v.size() && rd32(v.data() + off) == key(body, head); off += kEntry, ++n)
    if (n < max) picks[n] = static_cast<uint8_t>(v[off + 12] + 1);
  return n;
}

// MAUT: u32 count, then count NUL-terminated UTF-8 names. Optional (older
// packs have none); a bad table just means no credits.
void SpritePack::load_authors(uint32_t off, uint32_t size, Arena& arena) {
  authors_n_ = 0;
  if (!off || size < 4 || size > 4u * 1024 * 1024) return;
  const size_t mark = arena.mark();
  auto* buf = static_cast<char*>(arena.alloc(size + 1, 4));
  if (!buf) return;
  if (!read_at(off, buf, size)) {
    arena.rewind(mark);
    return;
  }
  buf[size] = 0;
  const uint32_t n = rd32(reinterpret_cast<const uint8_t*>(buf));
  auto** table = static_cast<const char**>(arena.alloc(sizeof(char*) * (n ? n : 1), alignof(const char*)));
  if (!table) {
    arena.rewind(mark);
    return;
  }
  uint32_t pos = 4, i = 0;
  for (; i < n && pos < size; ++i) {
    table[i] = buf + pos;
    pos += static_cast<uint32_t>(std::strlen(buf + pos)) + 1;
  }
  authors_ = table;
  authors_n_ = static_cast<int>(i);
}

const char* SpritePack::author(uint16_t body, uint16_t head, uint8_t pick) const {
  const uint8_t* e = row(body, head, pick);
  const int a = e ? rd16(e + 14) : 0;
  return a > 0 && a <= authors_n_ ? authors_[a - 1] : nullptr;
}

// MART: u32 count, each artist's number of main sprites, then their keys, one
// artist after the other.
const char* SpritePack::exhibit(const char* name, uint32_t seed, int want, uint16_t (*out)[2]) const {
  if (authors_n_ <= 0 || want <= 0 || !works_off_) return nullptr;
  if (works_.empty()) {
    std::vector<uint8_t> b(4 + 4 * static_cast<size_t>(authors_n_));
    if (b.size() > works_size_ || !read_at(works_off_, b.data(), b.size()) || rd32(b.data()) != static_cast<uint32_t>(authors_n_)) return nullptr;
    for (int a = 0; a < authors_n_; ++a) works_.push_back(rd32(b.data() + 4 + 4 * a));
  }
  Rng rng;
  rng.state = seed | 1;
  int chosen = 0, able = 0;
  uint32_t first = 0, before = 0;
  for (int a = 1; a <= authors_n_; before += works_[static_cast<size_t>(a) - 1], ++a) {
    if (works_[static_cast<size_t>(a) - 1] < static_cast<uint32_t>(want)) continue;
    if (name ? std::strcmp(name, authors_[a - 1]) != 0 : rng.below(++able) != 0) continue;
    chosen = a;
    first = before;
  }
  if (!chosen) return nullptr;
  const uint32_t have = works_[static_cast<size_t>(chosen) - 1], at = 4 + 4 * static_cast<uint32_t>(authors_n_);
  std::vector<uint8_t> keys;
  if (have > (works_size_ - at) / 4 || first > (works_size_ - at) / 4 - have) return nullptr;
  keys.resize(have * 4);
  if (!read_at(works_off_ + at + first * 4, keys.data(), keys.size())) return nullptr;
  int left = static_cast<int>(have), got = 0;  // each with the same chance
  for (uint32_t i = 0; i < have && got < want; ++i) {
    if (rng.below(left--) >= want - got) continue;
    const uint32_t k = rd32(keys.data() + 4 * i);
    out[got][0] = static_cast<uint16_t>(k & 0xFFFF ? k & 0xFFFF : k >> 16);
    out[got][1] = static_cast<uint16_t>(k & 0xFFFF ? k >> 16 : 0);
    ++got;
  }
  for (int i = got - 1; i > 0; --i) {
    const int j = rng.below(i + 1);
    std::swap(out[i][0], out[j][0]);
    std::swap(out[i][1], out[j][1]);
  }
  return authors_[chosen - 1];
}

void SpritePack::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  count_ = 0;
  for (int k = 0; k < 2; ++k) index_off_[k] = index_n_[k] = 0;
  data_off_ = works_off_ = works_size_ = 0;
  heads_.clear();
  works_.clear();
  for (Rows& r : cache_) r = Rows{};
  authors_ = nullptr;
  authors_n_ = 0;
}

bool SpritePack::load(uint16_t body, uint16_t head, IndexedSprite* out, uint8_t pick) {
  const uint8_t* e = row(body, head, pick);
  if (!e) return false;
  const bool alternate = pick && e != row(body, head, 0);
  const auto source = alternate ? (head ? SpriteSource::Custom : SpriteSource::Base) : static_cast<SpriteSource>(e[12]);
  const uint32_t off = rd32(e + 4), size = rd32(e + 8);
  if (size > sizeof packed_ || !read_at(data_off_ + off, packed_, size) || !decode(packed_, size, out)) return false;
  out->source = source;
  return true;
}

bool SpritePack::decode(const uint8_t* blob, uint32_t size, IndexedSprite* out) {
  const long raw_len = zlib_inflate(blob, size, raw_, sizeof raw_);
  if (raw_len < 1) return false;
  const int n = raw_[0];
  if (raw_len != 1L + 4L * n + kSpritePx * kSpritePx) return false;
  out->colours = static_cast<uint8_t>(n);
  out->palette[0] = 0;
  for (int c = 0; c < n; ++c) {
    const uint8_t* p = raw_ + 1 + 4 * c;
    out->palette[c + 1] = (static_cast<uint32_t>(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
  }
  std::memcpy(out->pixels, raw_ + 1 + 4 * n, sizeof out->pixels);
  // Indices beyond the palette would read stale colours: treat as transparent.
  for (uint8_t& px : out->pixels)
    if (px > n) px = 0;
  return true;
}

void SpritePack::expand(const IndexedSprite& s, uint32_t* dst, int pitch, bool mirror) {
  for (int y = 0; y < kSpritePx; ++y) {
    const uint8_t* row = s.pixels + y * kSpritePx;
    uint32_t* d = dst + y * pitch;
    for (int x = 0; x < kSpritePx; ++x) d[x] = s.palette[row[mirror ? kSpritePx - 1 - x : x]];
  }
}

}  // namespace pif::mon
