#include "convert/pack_writer.h"

#include <cstring>

#include <zlib.h>

#include "convert/fs.h"
#include "convert/game_files.h"
#include "convert/limits.h"
#include "core/crc32.h"
#include "core/pack.h"

namespace pif::convert {

namespace {
constexpr uint32_t kHeader = 32, kTocEntry = 16, kAlign = 16;
uint32_t align(uint32_t n) { return (n + kAlign - 1) / kAlign * kAlign; }
void put16(uint8_t* v, uint32_t x) {
  v[0] = static_cast<uint8_t>(x);
  v[1] = static_cast<uint8_t>(x >> 8);
}
void put32(uint8_t* v, uint32_t x) {
  put16(v, x & 0xFFFF);
  put16(v + 2, x >> 16);
}
}  // namespace

bool PackWriter::add(const char* fourcc, std::vector<uint8_t> payload, uint32_t flags) {
  std::vector<PackPart> parts(1);
  parts[0].mem = std::move(payload);
  return add_parts(fourcc, std::move(parts), flags);
}

bool PackWriter::add_parts(const char* fourcc, std::vector<PackPart> parts, uint32_t flags) {
  if (std::strlen(fourcc) != 4) return false;
  for (const Rec& r : recs_)
    if (std::memcmp(r.id, fourcc, 4) == 0) return false;
  Rec r;
  std::memcpy(r.id, fourcc, 4);
  uint64_t size = 0;
  for (const PackPart& p : parts) size += p.length();
  if (size > kMaxPackSize) return false;
  r.size = static_cast<uint32_t>(size);
  r.parts = std::move(parts);
  r.flags = flags;
  recs_.push_back(std::move(r));
  return true;
}

template <typename Sink>
bool PackWriter::emit(Sink&& sink, uint32_t* crc, uint32_t* total) const {
  const uint32_t data_off = align(kHeader + static_cast<uint32_t>(recs_.size()) * kTocEntry);
  uint64_t sum = data_off;
  for (const Rec& r : recs_) sum += static_cast<uint64_t>(r.size) + kAlign;
  if (sum > kMaxPackSize) return false;
  uint32_t end = data_off;
  for (const Rec& r : recs_) end = align(end + r.size);
  *total = end;
  *crc = 0;
  uint8_t head[kHeader] = {};
  std::memcpy(head, "PIFK", 4);
  put16(head + 4, 1);
  put16(head + 6, kind_);
  put32(head + 8, static_cast<uint32_t>(recs_.size()));
  put32(head + 12, kHeader);
  put32(head + 20, end);
  if (!sink(head, kHeader)) return false;
  auto out = [&](const uint8_t* p, size_t n) {
    *crc = crc32_update(*crc, p, n);
    return sink(p, n);
  };
  std::vector<uint8_t> toc(data_off - kHeader, 0);
  uint32_t off = data_off;
  for (size_t i = 0; i < recs_.size(); ++i) {
    uint8_t* e = &toc[i * kTocEntry];
    std::memcpy(e, recs_[i].id, 4);
    put32(e + 4, off);
    put32(e + 8, recs_[i].size);
    put32(e + 12, recs_[i].flags);
    off = align(off + recs_[i].size);
  }
  if (!out(toc.data(), toc.size())) return false;
  static const uint8_t kZero[kAlign] = {};
  std::vector<uint8_t> buf;
  for (const Rec& r : recs_) {
    for (const PackPart& p : r.parts) {
      if (p.files) {
        if (!p.files->read(p.rel, buf) || buf.size() != p.size || !out(buf.data(), buf.size())) return false;
      } else if (p.scratch) {
        buf.resize(64 * 1024);
        uint64_t at = p.offset;
        for (uint32_t left = p.size; left > 0;) {
          const size_t n = left < buf.size() ? left : buf.size();
          if (std::fseek(p.scratch, static_cast<long>(at), SEEK_SET) != 0 || std::fread(buf.data(), 1, n, p.scratch) != n ||
              !out(buf.data(), n))
            return false;
          at += n;
          left -= static_cast<uint32_t>(n);
        }
      } else if (!p.mem.empty() && !out(p.mem.data(), p.mem.size())) {
        return false;
      }
      for (uint32_t z = p.pad; z > 0;) {
        const uint32_t n = z < kAlign ? z : kAlign;
        if (!out(kZero, n)) return false;
        z -= n;
      }
    }
    const uint32_t padding = align(r.size) - r.size;
    if (padding && !out(kZero, padding)) return false;
  }
  return true;
}

std::vector<uint8_t> PackWriter::bytes() const {
  std::vector<uint8_t> v;
  uint32_t crc = 0, total = 0;
  if (!emit([&](const uint8_t* p, size_t n) { v.insert(v.end(), p, p + n); return true; }, &crc, &total)) return {};
  put32(&v[16], crc);
  return v;
}

bool PackWriter::write_compressed(const std::string& path) const {
  const std::string tmp = path + ".tmp";
  FILE* f = fs::open(tmp, "wb");
  if (!f) return false;
  uint8_t h[kZipPackHeader] = {};
  z_stream z{};
  std::vector<uint8_t> buf(32 * 1024);
  // Level 2: map atlases are mostly runs, and a 3DS does this 700 times.
  bool ok = std::fwrite(h, 1, sizeof h, f) == sizeof h && deflateInit(&z, 2) == Z_OK;
  if (ok) {
    auto put = [&](const uint8_t* p, size_t n, int flush) {
      z.next_in = const_cast<uint8_t*>(p);
      z.avail_in = static_cast<uInt>(n);
      do {
        z.next_out = buf.data();
        z.avail_out = static_cast<uInt>(buf.size());
        if (deflate(&z, flush) == Z_STREAM_ERROR) return false;
        const size_t have = buf.size() - z.avail_out;
        if (std::fwrite(buf.data(), 1, have, f) != have) return false;
      } while (z.avail_out == 0);
      return true;
    };
    uint32_t crc = 0, total = 0;
    ok = emit([&](const uint8_t* p, size_t n) { return put(p, n, Z_NO_FLUSH); }, &crc, &total) && put(nullptr, 0, Z_FINISH);
    std::memcpy(h, "PIFZ", 4);
    put32(h + 4, total);
    put32(h + 8, static_cast<uint32_t>(z.total_out));
    put32(h + 12, crc);
    deflateEnd(&z);
  }
  ok = ok && std::fseek(f, 0, SEEK_SET) == 0 && std::fwrite(h, 1, sizeof h, f) == sizeof h && std::fflush(f) == 0;
  std::fclose(f);
  if (!ok) {
    fs::remove(tmp);
    return false;
  }
  return fs::rename(tmp, path);
}

bool PackWriter::write(const std::string& path) const {
  const std::string tmp = path + ".tmp";
  FILE* f = fs::open(tmp, "wb");
  if (!f) return false;
  uint32_t crc = 0, total = 0;
  bool ok = emit([&](const uint8_t* p, size_t n) { return std::fwrite(p, 1, n, f) == n; }, &crc, &total);
  uint8_t c[4];
  put32(c, crc);
  ok = ok && std::fseek(f, 16, SEEK_SET) == 0 && std::fwrite(c, 1, 4, f) == 4 && std::fflush(f) == 0;
  std::fclose(f);
  if (!ok) {
    fs::remove(tmp);
    return false;
  }
  return fs::rename(tmp, path);
}

}  // namespace pif::convert
