#pragma once
// Writes the pack container of docs/FORMATS.md (C++ twin of
// tools/exporter/lib/pif/pack_writer.rb; the reader is core/pack).
// A record's payload can be in memory or streamed at write time from the
// game's files or a scratch file, so a 76 MB audio.pak never sits in RAM.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace pif::convert {

class GameFiles;

// One piece of a record's payload.
struct PackPart {
  std::vector<uint8_t> mem;           // used when neither of the others is set
  const GameFiles* files = nullptr;   // a whole game file
  std::string rel;
  std::FILE* scratch = nullptr;       // a range of a scratch file
  uint64_t offset = 0;
  uint32_t size = 0;                  // bytes from files/scratch (mem: mem.size())
  uint32_t pad = 0;                   // zero bytes after it
  uint32_t length() const { return (files || scratch ? size : static_cast<uint32_t>(mem.size())) + pad; }
};

class PackWriter {
 public:
  explicit PackWriter(uint16_t kind) : kind_(kind) {}
  // False on a duplicate or malformed fourcc.
  bool add(const char* fourcc, std::vector<uint8_t> payload, uint32_t flags = 0);
  bool add_parts(const char* fourcc, std::vector<PackPart> parts, uint32_t flags = 0);
  std::vector<uint8_t> bytes() const;
  // Writes path.tmp, flushes, then renames over path (a crash leaves the old pack).
  bool write(const std::string& path) const;
  // The same as one zlib stream (docs/FORMATS.md "Compressed packs"), for packs read whole.
  bool write_compressed(const std::string& path) const;

 private:
  struct Rec {
    char id[4];
    std::vector<PackPart> parts;
    uint32_t size = 0;
    uint32_t flags = 0;
  };
  // Header (CRC left 0) then the rest, through sink; *crc = CRC of the rest.
  template <typename Sink>
  bool emit(Sink&& sink, uint32_t* crc, uint32_t* total) const;
  uint16_t kind_;
  std::vector<Rec> recs_;
};

}  // namespace pif::convert
