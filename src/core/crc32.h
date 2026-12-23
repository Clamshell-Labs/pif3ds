#pragma once
#include <cstddef>
#include <cstdint>

namespace pif {
// CRC-32 (IEEE 802.3, reflected, poly 0xEDB88320), as used by zlib/PNG.
// Used for pack headers and save checksums. Table-free nibble variant: small
// and fast enough for load-time use; no static constructors, no allocation.
uint32_t crc32_update(uint32_t crc, const void* data, size_t len);
inline uint32_t crc32(const void* data, size_t len) { return crc32_update(0, data, len); }
}  // namespace pif
