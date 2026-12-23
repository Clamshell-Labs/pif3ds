#include "battle/fx_pack.h"

#include <cstring>

#include "core/bytes.h"
#include "core/inflate.h"
#include "core/pack.h"

namespace pif::battle {

namespace {
constexpr size_t kTiming = 24, kCell = 28, kPicture = 20, kSheet = 8, kCut = 10, kIndex = 12, kMove = 10, kCommon = 8, kMap = 32;
constexpr int kTags = 64, kBlank = 0xFFFE;
constexpr uint32_t kMaxTable = 1024 * 1024, kMaxAnim = 4 * 1024 * 1024;

int16_t s16(const uint8_t* p) { return static_cast<int16_t>(rd16(p)); }
}  // namespace

int FxAnim::sheet() const { return data_.size() > 3 ? rd16(data_.data()) : kNoFx; }

int FxAnim::start(int frame) const {
  if (frame < 0 || frame > frames()) return 0;
  return rd16(data_.data() + 4 + static_cast<size_t>(timings()) * kTiming + static_cast<size_t>(frame) * 2);
}

bool FxAnim::check() const {
  if (data_.size() < 4) return false;
  const size_t fixed = 4 + static_cast<size_t>(timings()) * kTiming + (static_cast<size_t>(frames()) + 1) * 2;
  if (data_.size() < fixed) return false;
  for (int f = 0; f < frames(); ++f)
    if (start(f) > start(f + 1)) return false;
  return data_.size() >= fixed + static_cast<size_t>(start(frames())) * kCell;
}

FxTiming FxAnim::timing(int i) const {
  const uint8_t* p = data_.data() + 4 + static_cast<size_t>(i) * kTiming;
  FxTiming t{p[0], p[1], p[2], p[3], rd32(p + 4), rd16(p + 8), s16(p + 10), s16(p + 12), p[14], p[15], {}, p[20]};
  std::memcpy(t.color, p + 16, 4);
  return t;
}

FxCell FxAnim::cell(int frame, int i) const {
  const uint8_t* p = data_.data() + 4 + static_cast<size_t>(timings()) * kTiming + (static_cast<size_t>(frames()) + 1) * 2 +
                     static_cast<size_t>(start(frame) + i) * kCell;
  FxCell c{};
  c.x = s16(p), c.y = s16(p + 2), c.zoom_x = s16(p + 4), c.zoom_y = s16(p + 6), c.angle = s16(p + 8);
  c.slot = p[10], c.pattern = p[11], c.opacity = p[12];
  c.mirror = p[13] & 1, c.blend = (p[13] >> 1) & 3, c.priority = (p[13] >> 3) & 3, c.focus = p[14];
  std::memcpy(c.color, p + 15, 4);
  c.gray = p[19];
  for (int k = 0; k < 3; ++k) c.tone[k] = s16(p + 20 + 2 * k);
  return c;
}

bool FxPack::read_at(uint32_t off, void* dst, size_t size) const {
  return file_ && std::fseek(file_, static_cast<long>(off), SEEK_SET) == 0 && std::fread(dst, 1, size, file_) == size;
}

void FxPack::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  for (auto* v : {&pictures_, &sheets_, &cells_, &index_, &moves_, &common_, &maps_, &env_}) v->clear();
}

bool FxPack::open(const char* path) {
  close();
  file_ = std::fopen(path, "rb");
  uint8_t h[32];
  if (!read_at(0, h, sizeof h) || std::memcmp(h, "PIFK", 4) != 0 || rd16(h + 4) != PackView::kVersion ||
      rd16(h + 6) != static_cast<uint16_t>(PackKind::Battle)) {
    close();
    return false;
  }
  const uint32_t count = rd32(h + 8), toc = rd32(h + 12);
  const struct {
    uint32_t id;
    std::vector<uint8_t>* to;
  } kTables[] = {{fourcc("BPIC"), &pictures_}, {fourcc("BSHT"), &sheets_}, {fourcc("BCEL"), &cells_}, {fourcc("BANX"), &index_},
                 {fourcc("BMOV"), &moves_},    {fourcc("BCOM"), &common_}, {fourcc("BMAP"), &maps_},  {fourcc("BENV"), &env_}};
  data_off_ = data_size_ = 0;
  for (uint32_t i = 0; i < count && i < 16; ++i) {
    uint8_t e[16];
    if (!read_at(toc + i * 16, e, sizeof e)) break;
    const uint32_t off = rd32(e + 4), size = rd32(e + 8);
    if (rd32(e) == fourcc("BDAT")) data_off_ = off, data_size_ = size;
    for (const auto& t : kTables)
      if (t.id == rd32(e) && size <= kMaxTable) {
        t.to->resize(size);
        if (size && !read_at(off, t.to->data(), size)) t.to->clear();
      }
  }
  if (data_off_ && env_.size() >= kTags * 6u && maps_.size() >= kMap) return true;
  close();
  return false;
}

int FxPack::move(uint32_t hash, bool foe, int hit, bool* swapped) const {
  size_t lo = 0, hi = moves_.size() / kMove;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (rd32(&moves_[mid * kMove]) < hash) lo = mid + 1;
    else hi = mid;
  }
  *swapped = false;
  if (lo * kMove >= moves_.size() || rd32(&moves_[lo * kMove]) != hash) return kNoFx;
  const uint8_t* r = &moves_[lo * kMove];
  const int side = foe ? 1 : 0, first = rd16(r + 4 + side * 2);
  if (first == kNoFx) return kNoFx;
  *swapped = foe && (r[8] & 4);
  return first + ((r[8] >> side) & 1 ? hit : 0);
}

int FxPack::common(uint32_t name) const {
  for (size_t i = 0; i + kCommon <= common_.size(); i += kCommon)
    if (rd32(&common_[i]) == name) return static_cast<int>(rd32(&common_[i + 4]));
  return kNoFx;
}

bool FxPack::load(int anim, FxAnim* out) const {
  out->data_.clear();
  if (anim < 0 || (static_cast<size_t>(anim) + 1) * kIndex > index_.size()) return false;
  const uint8_t* r = &index_[static_cast<size_t>(anim) * kIndex];
  const uint32_t off = rd32(r), packed = rd32(r + 4), size = rd32(r + 8);
  if (!size || size > kMaxAnim || off > data_size_ || packed > data_size_ - off) return false;
  std::vector<uint8_t> z(packed);
  out->data_.resize(size);
  if (!read_at(data_off_ + off, z.data(), z.size()) || zlib_inflate(z.data(), z.size(), out->data_.data(), size) != static_cast<long>(size) ||
      !out->check()) {
    out->data_.clear();
    return false;
  }
  return true;
}

bool FxPack::picture(int id, FxPicture* out) const {
  if (id < 0 || (static_cast<size_t>(id) + 1) * kPicture > pictures_.size()) return false;
  const uint8_t* r = &pictures_[static_cast<size_t>(id) * kPicture];
  *out = {rd32(r), rd32(r + 4), rd16(r + 8), rd16(r + 10), rd16(r + 12), rd16(r + 14), r[16] != 0};
  auto side = [](int n) { return n >= 8 && n <= 1024 && (n & (n - 1)) == 0; };
  return side(out->tex_w) && side(out->tex_h) && out->w > 0 && out->h > 0 && out->w <= out->tex_w && out->h <= out->tex_h &&
         out->offset <= data_size_ && out->packed <= data_size_ - out->offset;
}

bool FxPack::pixels(const FxPicture& p, void* dst) const {
  std::vector<uint8_t> z(p.packed);
  return read_at(data_off_ + p.offset, z.data(), z.size()) &&
         zlib_inflate(z.data(), z.size(), static_cast<uint8_t*>(dst), p.bytes()) == static_cast<long>(p.bytes());
}

int FxPack::sheet(int id, std::vector<FxCut>* cuts) const {
  cuts->clear();
  if (id < 0 || (static_cast<size_t>(id) + 1) * kSheet > sheets_.size()) return -1;
  const uint8_t* r = &sheets_[static_cast<size_t>(id) * kSheet];
  const size_t n = rd16(r + 2), first = rd32(r + 4);
  if (first > cells_.size() / kCut || n > cells_.size() / kCut - first) return -1;
  for (size_t i = 0; i < n; ++i) {
    const uint8_t* c = &cells_[(first + i) * kCut];
    cuts->push_back({c[0], c[1], c[2], c[3], c[4], rd16(c + 6), rd16(c + 8)});
  }
  return rd16(r);
}

void FxPack::backdrop(int map, bool surfing, int terrain, int time, int* back, int* base) const {
  *back = *base = kNoFx;
  if (maps_.size() < kMap) return;
  time = time < 0 || time > 2 ? 0 : time;
  const uint8_t* row = &maps_[maps_.size() / kMap * kMap - kMap];  // the last is for maps without one
  for (size_t i = 0; i + kMap <= maps_.size(); i += kMap)
    if (rd16(&maps_[i]) == map) {
      row = &maps_[i];
      break;
    }
  // Per time of day: background, its ground here, its own ground, then the first and last on water.
  auto at = [&](int group) { return static_cast<int>(rd16(row + 2 + group * 6 + time * 2)); };
  const int tag = terrain >= 0 && terrain < kTags ? rd16(&env_[static_cast<size_t>(terrain * 6 + time * 2)]) : kNoFx;
  *back = at(surfing ? 3 : 0);
  *base = tag == kNoFx ? at(surfing ? 4 : 1) : tag == kBlank ? at(surfing ? 4 : 2) : tag;
}

}  // namespace pif::battle
