#pragma once
// SHA-256 (FIPS 180-4), small and portable: checks a downloaded update
// against update.json before anything is installed (docs/SELF_UPDATE.md §4).
#include <cstddef>
#include <cstdint>
#include <string>

namespace pif::update {

class Sha256 {
 public:
  Sha256();
  void add(const void* data, size_t n);
  // 64 lowercase hex digits. Call once; the object is spent afterwards.
  std::string hex();

 private:
  void block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t used_ = 0;
  uint64_t bytes_ = 0;
};

std::string sha256_hex(const void* data, size_t n);

}  // namespace pif::update
