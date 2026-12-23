#pragma once
#include <cstddef>
#include <cstdint>

#include "core/arena.h"

namespace pif::platform {

struct FileData {
  const uint8_t* data = nullptr;
  size_t size = 0;
  explicit operator bool() const { return data != nullptr; }
};

// Reads a whole file into the arena (16-byte aligned). Returns empty on failure
// (missing file, or not enough arena space); the arena is left unchanged then.
FileData read_file(const char* path, Arena& arena);
// The same for a pack that may be compressed (docs/FORMATS.md "Compressed
// packs"): returns the plain pack. The arena needs room for both while it is
// unpacked; afterwards only the plain pack stays.
FileData read_pack_file(const char* path, Arena& arena);

// Arena bytes a map slot needs for the pack: read_pack_file's, and room for the
// tables made from it (a 24-byte entry per KB of tiles, the events). 0 if missing.
size_t map_slot_bytes(const char* path);

// Collects map ids from files named map_NNN.pak in dir, sorted ascending.
int list_map_packs(const char* dir, int* out_ids, int max_ids);

// What a packs folder holds, to tell the player why it can't be used.
struct PackFolder {
  bool opened = false;
  int error = 0;  // errno when it could not be opened
  int files = 0, maps = 0;
  bool data = false, stamp = false;  // data.pak and convert.stamp can be opened
};
PackFolder probe_pack_folder(const char* dir);

// Reads a whole file into buf. Returns the byte count, or -1 if the file is
// missing, empty or larger than cap.
long read_file_into(const char* path, uint8_t* buf, size_t cap);

// Atomic replace for saves (D-047): writes path.tmp and flushes it, then
// moves the current file to path.bak and path.tmp to path. Plain stdio, so it
// runs on the host too. The 3DS SD card's rename fails when the target
// exists, hence the explicit remove steps. A crash at any point leaves either
// path, path.tmp or path.bak holding a complete file; the loader checks each
// one's CRC in that order.
bool write_file_atomic(const char* path, const void* data, size_t size);

}  // namespace pif::platform
