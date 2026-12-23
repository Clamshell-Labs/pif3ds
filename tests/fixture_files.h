#pragma once
// Reading the Ruby exporter's fixture packs (build/test-fixture) in tests.
#include <cstdio>
#include <cstring>
#include <vector>

#include "core/arena.h"
#include "world/world.h"

namespace fixture {
inline bool read_all(const char* path, std::vector<uint8_t>& out) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  out.resize(static_cast<size_t>(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

// Serves map_NNN.pak from a directory.
class DirSource : public pif::world::PackSource {
 public:
  explicit DirSource(const char* d) : dir_(d) {}
  pif::world::Blob read_map(int id, pif::Arena& arena) override {
    char path[512];
    std::snprintf(path, sizeof path, "%s/map_%03d.pak", dir_, id);
    std::vector<uint8_t> b;
    if (!read_all(path, b)) return {};
    void* p = arena.alloc(b.size());
    if (!p) return {};
    std::memcpy(p, b.data(), b.size());
    return pif::world::Blob{static_cast<const uint8_t*>(p), b.size()};
  }

 private:
  const char* dir_;
};
}  // namespace fixture
