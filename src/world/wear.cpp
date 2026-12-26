#include "world/wear.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

#include "core/bytes.h"
#include "core/symbol.h"
#include "world/wear_offsets.h"

namespace pif::world {

namespace {
constexpr uint32_t kEntry = 24;

// Straight-alpha "over", clipped to both pictures.
void over(uint8_t* to, int size, const Picture& from, int sx, int sy, int w, int h, int dx, int dy) {
  for (int y = 0; y < h; ++y) {
    if (sy + y >= from.h || dy + y < 0 || dy + y >= size) continue;
    for (int x = 0; x < w; ++x) {
      if (sx + x >= from.w || dx + x < 0 || dx + x >= size) continue;
      const uint8_t* s = from.rgba.get() + ((sy + y) * from.w + sx + x) * 4;
      uint8_t* d = to + ((dy + y) * size + dx + x) * 4;
      if (s[3] == 0) continue;
      if (s[3] == 255 || d[3] == 0) {
        std::memcpy(d, s, 4);
        continue;
      }
      const int a = s[3], under = d[3] * (255 - a) / 255, sum = a + under;
      for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>((s[c] * a + d[c] * under) / sum);
      d[3] = static_cast<uint8_t>(sum);
    }
  }
}
}  // namespace

void WearData::load(const PackRecord& r) {
  *this = WearData{};
  if (!r || r.size < 8) return;
  int n[3], total = 0;
  for (int i = 0; i < 3; ++i) total += n[i] = rd16(r.data + 2 * i);
  const uint32_t tags = 8 + kEntry * static_cast<uint32_t>(total);
  if (total > kMaxItems || tags + 4u * rd16(r.data + 6) >= r.size || r.data[r.size - 1] != 0) return;
  for (int i = 0; i < total; ++i) {
    const uint8_t* p = r.data + 8 + kEntry * i;
    if (rd32(p + 4) >= r.size || rd32(p + 8) >= r.size || rd32(p + 12) >= r.size) return;
    if (rd16(p + 20) + p[22] > rd16(r.data + 6)) return;
  }
  rec_ = r;
  tags_ = tags;
  for (int i = 0; i < 3; ++i) counts_[i] = n[i];
}

const uint8_t* WearData::entry(WearKind k, int i) const {
  if (i < 0 || i >= count(k)) return nullptr;
  for (int before = 0; before < static_cast<int>(k); ++before) i += counts_[before];
  return rec_.data + 8 + kEntry * i;
}

bool WearData::get(WearKind k, int i, Item* out) const {
  const uint8_t* p = entry(k, i);
  if (!p) return false;
  const char* text = reinterpret_cast<const char*>(rec_.data);
  *out = {rd32(p), text + rd32(p + 4), text + rd32(p + 8), text + rd32(p + 12), static_cast<int>(rd32(p + 16)), p[23]};
  if (!out->name[0]) out->name = out->key;
  return true;
}

int WearData::index_of(WearKind k, uint32_t id) const {
  for (int i = 0; id && i < count(k); ++i)
    if (rd32(entry(k, i)) == id) return i;
  return -1;
}

bool WearData::find(WearKind k, uint32_t id, Item* out) const { return get(k, index_of(k, id), out); }

bool WearData::has_tag(WearKind k, int i, uint32_t tag) const {
  const uint8_t* p = entry(k, i);
  if (!p) return false;
  for (int t = 0; t < p[22]; ++t)
    if (rd32(rec_.data + tags_ + 4u * (rd16(p + 20) + t)) == tag) return true;
  return false;
}

bool LookPainter::open(const char* path, const WearData* wear, Arena& arena) {
  close();
  std::FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  uint8_t h[32], e[16];
  uint32_t index = 0, index_size = 0;
  bool good = std::fread(h, 1, sizeof h, f) == sizeof h && std::memcmp(h, "PIFK", 4) == 0 && rd16(h + 4) == PackView::kVersion &&
              rd16(h + 6) == static_cast<uint16_t>(PackKind::Wear);
  for (uint32_t i = 0; good && i < rd32(h + 8) && i < 16; ++i) {
    good = std::fseek(f, static_cast<long>(rd32(h + 12) + i * 16), SEEK_SET) == 0 && std::fread(e, 1, 16, f) == 16;
    if (good && rd32(e) == fourcc("WIDX")) index = rd32(e + 4), index_size = rd32(e + 8);
    if (good && rd32(e) == fourcc("WDAT")) data_ = rd32(e + 4), data_size_ = rd32(e + 8);
  }
  const size_t mark = arena.mark();
  auto* idx = good && index && data_ && index_size >= 4 ? static_cast<uint8_t*>(arena.alloc(index_size, 4)) : nullptr;
  if (!idx || std::fseek(f, static_cast<long>(index), SEEK_SET) != 0 || std::fread(idx, 1, index_size, f) != index_size ||
      rd32(idx) > (index_size - 4) / 12) {
    arena.rewind(mark);
    std::fclose(f);
    return false;
  }
  file_ = f;
  index_ = idx + 4;
  count_ = rd32(idx);
  wear_ = wear;
  return true;
}

void LookPainter::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  for (Layer& l : layers_) l = Layer{};
}

// A picture at half size. The game's sheets are drawn in blocks of 2x2, so
// this takes one pixel of each instead of mixing them.
bool LookPainter::read(uint32_t name, int dye, Picture* out) {
  uint32_t lo = 0, hi = count_;
  while (lo < hi) {
    const uint32_t mid = (lo + hi) / 2;
    if (rd32(index_ + 12 * mid) < name) lo = mid + 1;
    else hi = mid;
  }
  if (lo >= count_ || rd32(index_ + 12 * lo) != name) return false;
  const uint32_t at = rd32(index_ + 12 * lo + 4), size = rd32(index_ + 12 * lo + 8);
  if (at > data_size_ || size > data_size_ - at) return false;
  std::unique_ptr<uint8_t[]> file(new (std::nothrow) uint8_t[size]);
  if (!file || std::fseek(file_, static_cast<long>(data_ + at), SEEK_SET) != 0 || std::fread(file.get(), 1, size, file_) != size ||
      !decode_picture(file.get(), size, false, out))
    return false;
  uint8_t* px = out->rgba.get();
  const int w = out->w, hw = out->w / 2, hh = out->h / 2;
  for (int y = 0; y < hh; ++y)
    for (int x = 0; x < hw; ++x) std::memmove(px + (y * hw + x) * 4, px + (2 * y * w + 2 * x) * 4, 4);
  out->w = hw;
  out->h = hh;
  if (dye % 360) turn_hue(out, dye);
  return true;
}

const Picture* LookPainter::layer(uint32_t name, int dye) {
  Layer* oldest = &layers_[0];
  for (Layer& l : layers_) {
    if (l.name == name && l.dye == dye) {
      l.used = ++clock_;
      return l.pic.rgba ? &l.pic : nullptr;
    }
    if (l.used < oldest->used) oldest = &l;
  }
  oldest->pic = Picture{};
  oldest->name = name;
  oldest->dye = dye;
  oldest->used = ++clock_;
  if (!read(name, dye, &oldest->pic)) oldest->pic = Picture{};
  return oldest->pic.rgba ? &oldest->pic : nullptr;
}

const Picture* LookPainter::hat(uint32_t id) {
  WearData::Item it;
  if (!ok() || !wear_ || !wear_->find(WearKind::Hat, id, &it)) return nullptr;
  char name[96];
  std::snprintf(name, sizeof name, "hat_trainer_%s", it.key);
  return layer(symbol_hash(name), 0);
}

bool LookPainter::wallpaper(int n, Picture* out) {
  char name[24];
  std::snprintf(name, sizeof name, "wallpaper_%d", n);
  return ok() && read(symbol_hash(name), 0, out);
}

bool LookPainter::compose(const Look& look, Action a, uint8_t* out) {
  static const char* const kNames[] = {"walk", "run", "bike", "surf", "dive", "trainer"};
  if (!ok()) return false;
  const int full = size(a);
  const bool front = a == Portrait;
  std::memset(out, 0, static_cast<size_t>(full) * full * 4);
  char name[96];
  auto hash = [&](const char* format, const char* x, const char* y) {
    std::snprintf(name, sizeof name, format, x, y);
    return symbol_hash(name);
  };
  Picture body;
  const char skin[2] = {static_cast<char>('0' + look.skin % 10), 0};
  if (!(look.skin && read(hash("base_%s_%s", kNames[a], skin), 0, &body)) && !read(hash("base_%s_%s", kNames[a], "default"), 0, &body))
    return false;
  over(out, full, body, 0, 0, full, full, 0, 0);

  WearData::Item it;
  Picture clothes;
  const bool known = wear_ && wear_->find(WearKind::Clothes, look.clothes, &it) && (front || it.looks);
  if (read(hash("clothes_%s_%s", kNames[a], known ? it.key : "temp"), look.clothes_dye, &clothes))
    over(out, full, clothes, 0, 0, full, full, 0, 0);

  // Hair and hats move with the head, frame by frame.
  if (wear_ && wear_->find(WearKind::Hair, look.hair, &it) && it.looks) {
    const char version[2] = {static_cast<char>('0' + std::clamp(static_cast<int>(look.hair_version), 1, std::min(it.looks, 9))), 0};
    if (const Picture* p = layer(hash(front ? "hair_trainer_%s_%s" : "hair_%s_%s", version, it.key), look.hair_dye)) {
      if (front) over(out, full, *p, 0, 0, full, full, 0, 0);
      for (int f = 0; !front && f < 16; ++f) {
        const int row = f / 4, col = f % 4, from = a == Surf ? 0 : col;
        const int8_t* o = kWearOffsets[a][row][from];
        over(out, full, *p, from * kFrame, row * kFrame, kFrame, kFrame, col * kFrame + o[0] / 2, row * kFrame + o[1] / 2);
      }
    }
  }
  const uint32_t hats[2] = {look.hat2, look.hat};
  const int dyes[2] = {look.hat2_dye, look.hat_dye};
  for (int i = 0; i < 2; ++i) {
    if (!hats[i] || !wear_ || !wear_->find(WearKind::Hat, hats[i], &it)) continue;
    const Picture* p = layer(hash(front ? "hat_trainer_%s%s" : "hat_%s%s", it.key, ""), dyes[i]);
    if (!p) continue;
    if (front) over(out, full, *p, 0, 0, full, full, 0, 0);
    for (int f = 0; !front && f < 16; ++f) {
      const int row = f / 4, col = f % 4;
      const int8_t* o = kWearOffsets[a][row][col];
      over(out, full, *p, 0, row * kFrame, kFrame, kFrame, col * kFrame + o[0] / 2, row * kFrame + o[1] / 2 - (col & 1));
    }
  }
  return true;
}

}  // namespace pif::world
