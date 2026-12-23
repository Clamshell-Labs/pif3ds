#pragma once
// Test-only C++ twin of tools/exporter/lib/pif/pack_writer.rb.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/crc32.h"

namespace pif::test {

class PackBuilder {
 public:
  explicit PackBuilder(uint16_t kind) : kind_(kind) {}
  PackBuilder& add(const char (&fourcc)[5], std::vector<uint8_t> payload) {
    recs_.push_back({std::string(fourcc, 4), std::move(payload)});
    return *this;
  }
  std::vector<uint8_t> build() const {
    const uint32_t toc = 32;
    const uint32_t data_off = align(toc + static_cast<uint32_t>(recs_.size()) * 16);
    std::vector<uint8_t> out(data_off, 0);
    std::vector<uint8_t> body;
    uint32_t i = 0;
    for (const auto& r : recs_) {
      const uint32_t off = data_off + static_cast<uint32_t>(body.size());
      uint8_t* e = out.data() + toc + i * 16;
      std::memcpy(e, r.id.data(), 4);
      put32(e + 4, off);
      put32(e + 8, static_cast<uint32_t>(r.data.size()));
      put32(e + 12, 0);
      body.insert(body.end(), r.data.begin(), r.data.end());
      body.resize(align(static_cast<uint32_t>(body.size())), 0);
      ++i;
    }
    out.insert(out.end(), body.begin(), body.end());
    std::memcpy(out.data(), "PIFK", 4);
    put16(out.data() + 4, 1);
    put16(out.data() + 6, kind_);
    put32(out.data() + 8, static_cast<uint32_t>(recs_.size()));
    put32(out.data() + 12, toc);
    put32(out.data() + 20, static_cast<uint32_t>(out.size()));
    put32(out.data() + 16, crc32(out.data() + 32, out.size() - 32));
    return out;
  }

  static void put16(uint8_t* p, uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
  static void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = (v >> (8 * i)) & 0xFF; }
  static void push16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); }
  static void push32(std::vector<uint8_t>& v, uint32_t x) { push16(v, x & 0xFFFF); push16(v, x >> 16); }

 private:
  struct Rec { std::string id; std::vector<uint8_t> data; };
  static uint32_t align(uint32_t n) { return (n + 15) & ~15u; }
  uint16_t kind_;
  std::vector<Rec> recs_;
};

}  // namespace pif::test
