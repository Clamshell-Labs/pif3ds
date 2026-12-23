#pragma once
#include <cstddef>
#include <cstdint>

namespace pif {

// Read-only view of a pack file already in memory (docs/FORMATS.md).
// Validates header, TOC bounds and CRC once in open(); lookups are then cheap.
// A compressed pack: "PIFZ", u32 plain size, u32 zlib size, u32 checksum, then
// the whole plain pack as one zlib stream, its own checksum field left 0.
constexpr size_t kZipPackHeader = 16;

enum class PackKind : uint16_t { Data = 1, Map = 2, Mons = 3, Audio = 4, Ui = 5, Wear = 6, Dex = 7, Battle = 8 };

enum class PackError {
  None,
  TooSmall,
  BadMagic,
  BadVersion,
  BadKind,
  SizeMismatch,
  BadToc,
  BadCrc,
};
const char* pack_error_name(PackError e);

struct PackRecord {
  const uint8_t* data = nullptr;
  uint32_t size = 0;
  uint32_t flags = 0;
  explicit operator bool() const { return data != nullptr; }
};

class PackView {
 public:
  static constexpr uint16_t kVersion = 1;
  static constexpr size_t kHeaderSize = 32;
  static constexpr size_t kTocEntrySize = 16;

  // verify_crc = false only when the same bytes were already verified (e.g.
  // by the background loader).
  PackError open(const uint8_t* data, size_t size, PackKind expected, bool verify_crc = true);
  PackRecord find(uint32_t fourcc) const;
  uint32_t record_count() const { return count_; }
  uint32_t crc() const { return crc_; }

 private:
  const uint8_t* data_ = nullptr;
  size_t size_ = 0;
  uint32_t count_ = 0;
  uint32_t toc_ = 0;
  uint32_t crc_ = 0;
};

}  // namespace pif
