#pragma once
#include <cstddef>
#include <cstdint>

namespace pif {

// Bump allocator over caller-owned memory. No per-object free: callers take a
// mark() before a scene/map load and rewind() to it on unload.
class Arena {
 public:
  Arena() = default;
  Arena(void* base, size_t capacity) : base_(static_cast<uint8_t*>(base)), cap_(capacity) {}

  void* alloc(size_t size, size_t align = 16) {
    size_t p = (used_ + (align - 1)) & ~(align - 1);
    if (p > cap_ || size > cap_ - p) return nullptr;
    used_ = p + size;
    if (used_ > peak_) peak_ = used_;
    return base_ + p;
  }

  template <typename T>
  T* alloc_array(size_t n) {
    return static_cast<T*>(alloc(sizeof(T) * n, alignof(T) < 16 ? 16 : alignof(T)));
  }

  size_t mark() const { return used_; }
  void rewind(size_t m) { used_ = m <= used_ ? m : used_; }
  void reset() { used_ = 0; }

  size_t used() const { return used_; }
  size_t peak() const { return peak_; }
  size_t capacity() const { return cap_; }

 private:
  uint8_t* base_ = nullptr;
  size_t cap_ = 0;
  size_t used_ = 0;
  size_t peak_ = 0;
};

}  // namespace pif
