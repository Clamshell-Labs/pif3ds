#include "platform/file.h"

#include <dirent.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/bytes.h"
#include "core/inflate.h"
#include "core/pack.h"

namespace pif::platform {

FileData read_file(const char* path, Arena& arena) {
  FileData out;
  FILE* f = std::fopen(path, "rb");
  if (!f) return out;
  std::fseek(f, 0, SEEK_END);
  const long len = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (len <= 0) {
    std::fclose(f);
    return out;
  }
  const size_t mark = arena.mark();
  auto* buf = static_cast<uint8_t*>(arena.alloc(static_cast<size_t>(len), 16));
  if (!buf || std::fread(buf, 1, static_cast<size_t>(len), f) != static_cast<size_t>(len)) {
    arena.rewind(mark);
    std::fclose(f);
    return out;
  }
  std::fclose(f);
  out.data = buf;
  out.size = static_cast<size_t>(len);
  return out;
}

FileData read_pack_file(const char* path, Arena& arena) {
  FileData out;
  FILE* f = std::fopen(path, "rb");
  if (!f) return out;
  uint8_t h[kZipPackHeader];
  if (std::fread(h, 1, sizeof h, f) != sizeof h || rd32(h) != fourcc("PIFZ")) {
    std::fclose(f);
    return read_file(path, arena);
  }
  const size_t raw_size = rd32(h + 4), zip_size = rd32(h + 8);
  const size_t mark = arena.mark();
  auto* raw = static_cast<uint8_t*>(arena.alloc(raw_size, 16));
  const size_t keep = arena.mark();
  auto* zip = raw ? static_cast<uint8_t*>(arena.alloc(zip_size, 16)) : nullptr;
  if (!zip) std::printf("%s: %u KB do not fit\n", path, static_cast<unsigned>((raw_size + zip_size) / 1024));
  const bool ok = zip && std::fread(zip, 1, zip_size, f) == zip_size &&
                  zlib_inflate(zip, zip_size, raw, raw_size) == static_cast<long>(raw_size);
  std::fclose(f);
  arena.rewind(ok ? keep : mark);
  if (!ok) return out;
  if (raw_size >= PackView::kHeaderSize) std::memcpy(raw + 16, h + 12, 4);  // the checksum
  out.data = raw;
  out.size = raw_size;
  return out;
}

size_t map_slot_bytes(const char* path) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return 0;
  uint8_t h[kZipPackHeader] = {};
  size_t raw = 0, zip = 0;
  if (std::fread(h, 1, sizeof h, f) == sizeof h && rd32(h) == fourcc("PIFZ")) {
    raw = rd32(h + 4);
    zip = rd32(h + 8);
  } else if (std::fseek(f, 0, SEEK_END) == 0) {
    const long len = std::ftell(f);
    raw = len > 0 ? static_cast<size_t>(len) : 0;
  }
  std::fclose(f);
  return raw + zip + raw / 32 + 64 * 1024;
}

int list_map_packs(const char* dir, int* out_ids, int max_ids) {
  DIR* d = opendir(dir);
  if (!d) return 0;
  int n = 0;
  while (dirent* e = readdir(d)) {
    int id = 0;
    char tail[8] = {};
    if (std::sscanf(e->d_name, "map_%d.%7s", &id, tail) == 2 && std::strcmp(tail, "pak") == 0 && n < max_ids) {
      out_ids[n++] = id;
    }
  }
  closedir(d);
  for (int i = 1; i < n; ++i)  // insertion sort, n is small
    for (int j = i; j > 0 && out_ids[j - 1] > out_ids[j]; --j) {
      const int t = out_ids[j];
      out_ids[j] = out_ids[j - 1];
      out_ids[j - 1] = t;
    }
  return n;
}

PackFolder probe_pack_folder(const char* dir) {
  PackFolder p;
  DIR* d = opendir(dir);
  if (!d) {
    p.error = errno;
    return p;
  }
  p.opened = true;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    ++p.files;
    int id = 0;
    char tail[8] = {};
    if (std::sscanf(e->d_name, "map_%d.%7s", &id, tail) == 2 && std::strcmp(tail, "pak") == 0) ++p.maps;
  }
  closedir(d);
  const auto readable = [dir](const char* name) {
    char path[256];
    if (std::snprintf(path, sizeof path, "%s/%s", dir, name) >= static_cast<int>(sizeof path)) return false;
    FILE* f = std::fopen(path, "rb");
    if (f) std::fclose(f);
    return f != nullptr;
  };
  p.data = readable("data.pak");
  p.stamp = readable("convert.stamp");
  return p;
}

long read_file_into(const char* path, uint8_t* buf, size_t cap) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return -1;
  std::fseek(f, 0, SEEK_END);
  const long len = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  long got = -1;
  if (len > 0 && static_cast<size_t>(len) <= cap &&
      std::fread(buf, 1, static_cast<size_t>(len), f) == static_cast<size_t>(len))
    got = len;
  std::fclose(f);
  return got;
}

bool write_file_atomic(const char* path, const void* data, size_t size) {
  char tmp[256], bak[256];
  if (std::snprintf(tmp, sizeof tmp, "%s.tmp", path) >= static_cast<int>(sizeof tmp)) return false;
  if (std::snprintf(bak, sizeof bak, "%s.bak", path) >= static_cast<int>(sizeof bak)) return false;
  FILE* f = std::fopen(tmp, "wb");
  if (!f) return false;
  const bool wrote = std::fwrite(data, 1, size, f) == size && std::fflush(f) == 0;
  if (std::fclose(f) != 0 || !wrote) {
    std::remove(tmp);
    return false;
  }
  if (FILE* cur = std::fopen(path, "rb")) {
    std::fclose(cur);
    std::remove(bak);
    if (std::rename(path, bak) != 0) return false;  // tmp stays; the old save is intact
  }
  return std::rename(tmp, path) == 0;
}

}  // namespace pif::platform
