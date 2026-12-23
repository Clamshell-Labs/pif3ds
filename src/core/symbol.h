#pragma once
#include <cstdint>

namespace pif {
// 32-bit FNV-1a, how the exporter turns symbols (:POTION) into integers.
constexpr uint32_t symbol_hash(const char* s) {
  uint32_t h = 0x811c9dc5u;
  while (*s) h = (h ^ static_cast<uint8_t>(*s++)) * 0x01000193u;
  return h;
}
// The hash of a name that goes on with s.
constexpr uint32_t symbol_hash(uint32_t h, const char* s) {
  while (*s) h = (h ^ static_cast<uint8_t>(*s++)) * 0x01000193u;
  return h;
}
}  // namespace pif
