#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Little-endian writer and reader over fixed buffers, for the save file.
// Neither allocates; overflow / underflow sets ok() false and stops.
namespace pif {

class ByteWriter {
 public:
  ByteWriter(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap) {}
  void u8(uint32_t v) { put(&v, 1); }
  void u16(uint32_t v) {
    const uint8_t b[2] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)};
    put(b, 2);
  }
  void u32(uint32_t v) {
    const uint8_t b[4] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
                          static_cast<uint8_t>(v >> 24)};
    put(b, 4);
  }
  void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
  void i64(int64_t v) {
    u32(static_cast<uint32_t>(static_cast<uint64_t>(v)));
    u32(static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32));
  }
  void bytes(const void* p, size_t n) { put(p, n); }
  // Fixed-size string field (NUL padded).
  void str(const char* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      const char c = s && i < n - 1 ? s[i] : 0;
      u8(static_cast<uint8_t>(c));
      if (s && !s[i]) s = nullptr;
    }
  }
  // Patches a u32 written earlier (section sizes).
  void patch32(size_t at, uint32_t v) {
    if (at + 4 > used_) return;
    for (int i = 0; i < 4; ++i) buf_[at + i] = static_cast<uint8_t>(v >> (8 * i));
  }
  size_t size() const { return used_; }
  bool ok() const { return ok_; }
  const uint8_t* data() const { return buf_; }

 private:
  void put(const void* p, size_t n) {
    if (!ok_ || used_ + n > cap_) {
      ok_ = false;
      return;
    }
    std::memcpy(buf_ + used_, p, n);
    used_ += n;
  }
  uint8_t* buf_;
  size_t cap_;
  size_t used_ = 0;
  bool ok_ = true;
};

class ByteReader {
 public:
  ByteReader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
  uint32_t u8() { return take(1) ? p_[pos_ - 1] : 0; }
  uint32_t u16() {
    if (!take(2)) return 0;
    return static_cast<uint32_t>(p_[pos_ - 2] | (p_[pos_ - 1] << 8));
  }
  uint32_t u32() {
    if (!take(4)) return 0;
    const uint8_t* q = p_ + pos_ - 4;
    return static_cast<uint32_t>(q[0]) | (static_cast<uint32_t>(q[1]) << 8) | (static_cast<uint32_t>(q[2]) << 16) |
           (static_cast<uint32_t>(q[3]) << 24);
  }
  int32_t i32() { return static_cast<int32_t>(u32()); }
  int64_t i64() {
    const uint64_t lo = u32(), hi = u32();
    return static_cast<int64_t>(lo | (hi << 32));
  }
  void bytes(void* out, size_t n) {
    if (take(n)) std::memcpy(out, p_ + pos_ - n, n);
    else std::memset(out, 0, n);
  }
  void str(char* out, size_t n) {
    bytes(out, n);
    if (n) out[n - 1] = 0;
  }
  void skip(size_t n) { take(n); }
  size_t pos() const { return pos_; }
  size_t left() const { return n_ - pos_; }
  bool ok() const { return ok_; }
  const uint8_t* here() const { return p_ + pos_; }

 private:
  bool take(size_t n) {
    if (!ok_ || pos_ + n > n_) {
      ok_ = false;
      return false;
    }
    pos_ += n;
    return true;
  }
  const uint8_t* p_;
  size_t n_;
  size_t pos_ = 0;
  bool ok_ = true;
};

}  // namespace pif
