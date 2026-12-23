#include "core/pack.h"

#include "core/bytes.h"
#include "core/crc32.h"

namespace pif {

const char* pack_error_name(PackError e) {
  switch (e) {
    case PackError::None: return "ok";
    case PackError::TooSmall: return "file too small";
    case PackError::BadMagic: return "bad magic";
    case PackError::BadVersion: return "unsupported pack version (re-run exporter)";
    case PackError::BadKind: return "wrong pack kind";
    case PackError::SizeMismatch: return "size mismatch (truncated copy?)";
    case PackError::BadToc: return "corrupt table of contents";
    case PackError::BadCrc: return "checksum mismatch (corrupt file)";
  }
  return "?";
}

PackError PackView::open(const uint8_t* data, size_t size, PackKind expected, bool verify_crc) {
  data_ = nullptr;
  if (size < kHeaderSize) return PackError::TooSmall;
  if (rd32(data) != fourcc("PIFK")) return PackError::BadMagic;
  if (rd16(data + 4) != kVersion) return PackError::BadVersion;
  if (rd16(data + 6) != static_cast<uint16_t>(expected)) return PackError::BadKind;
  const uint32_t count = rd32(data + 8);
  const uint32_t toc = rd32(data + 12);
  const uint32_t crc = rd32(data + 16);
  const uint32_t total = rd32(data + 20);
  if (total != size) return PackError::SizeMismatch;
  if (toc < kHeaderSize || toc > size || count > (size - toc) / kTocEntrySize) return PackError::BadToc;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* e = data + toc + i * kTocEntrySize;
    const uint32_t off = rd32(e + 4);
    const uint32_t len = rd32(e + 8);
    if (off > size || len > size - off) return PackError::BadToc;
  }
  if (verify_crc && crc32(data + kHeaderSize, size - kHeaderSize) != crc) return PackError::BadCrc;
  data_ = data;
  size_ = size;
  count_ = count;
  toc_ = toc;
  crc_ = crc;
  return PackError::None;
}

PackRecord PackView::find(uint32_t id) const {
  PackRecord r;
  if (!data_) return r;
  for (uint32_t i = 0; i < count_; ++i) {
    const uint8_t* e = data_ + toc_ + i * kTocEntrySize;
    if (rd32(e) == id) {
      r.data = data_ + rd32(e + 4);
      r.size = rd32(e + 8);
      r.flags = rd32(e + 12);
      return r;
    }
  }
  return r;
}

}  // namespace pif
