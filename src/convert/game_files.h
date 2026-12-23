#pragma once
// The player's Infinite Fusion files, from a folder or from zip archives
// (docs/ON_DEVICE_CONVERTER.md §4.1). Paths are game-relative with '/'
// ("Data/MapInfos.rxdata") and matched case-insensitively, as the game runs on
// Windows. Same code on the 3DS and in the host converter.
#include <cstdint>
#include <string>
#include <vector>

namespace pif::convert {

class GameFiles {
 public:
  // A game folder (the one holding Data/). Returns false if it has no
  // Data/MapInfos.rxdata.
  bool open_folder(const std::string& root);
  // A zip of the game. The game folder may sit at most two levels deep inside
  // it; that prefix is found and stripped. More zips (e.g. graphics.zip) can be
  // added on top; later ones win for the same path.
  bool add_zip(const std::string& path);

  bool exists(const std::string& rel) const;
  // Whole file; false if missing or unreadable (corrupt zip member, bad CRC).
  bool read(const std::string& rel, std::vector<uint8_t>& out) const;
  // Files directly in a directory ("Data/Scripts"), game-relative, sorted.
  std::vector<std::string> list(const std::string& dir) const;
  // Every file under a directory, recursively, sorted (the game loads its
  // script tree in this order).
  std::vector<std::string> list_recursive(const std::string& dir) const;

  const std::string& error() const { return error_; }

 private:
  struct Entry {
    std::string rel;     // original case, game-relative
    int source = -1;     // index into sources_
    uint64_t offset = 0; // zip: local header offset; folder: unused
    uint64_t csize = 0, usize = 0;
    uint32_t crc = 0;
    uint16_t method = 0;  // 0 stored, 8 deflate
  };
  struct Source {
    std::string path;  // folder root or zip path
    bool zip = false;
  };

  void index_folder(int src, const std::string& abs, const std::string& rel, int depth);
  void put(Entry e);
  void finalize();
  const Entry* find(const std::string& rel) const;

  std::vector<Source> sources_;
  std::vector<Entry> entries_;  // sorted by lower-case path (keys_) after each open
  std::vector<std::string> keys_;
  std::string error_;
};

std::string lower_path(const std::string& s);

}  // namespace pif::convert
