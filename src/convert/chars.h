#pragma once
// Character sheets (4 patterns x 4 directions) packed into one atlas at half
// size: the CHDR + CHTX records (twin of tools/exporter/lib/pif/chars.rb).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "convert/png.h"

namespace pif::convert {

class CharacterAtlas {
 public:
  static constexpr int kMaxW = 1024, kMaxH = 1024;

  // Adds a full-size sheet; returns its index, or -1 if it is too small.
  int add(const Image& img, const std::string& name);
  bool empty() const { return sheets_.empty(); }
  size_t size() const { return sheets_.size(); }
  // Packs the sheets, tallest first, into the smallest texture; false (error set) if they don't fit.
  // CHDR/CHTX sizes are what the sheets use; the runtime rounds the texture up to powers of two.
  bool build(std::vector<uint8_t>* chdr, std::vector<uint8_t>* chtx, std::string* error);
  const std::vector<std::string>& lossy() const { return lossy_; }

 private:
  bool place(const std::vector<size_t>& order, int max_w, std::vector<std::pair<int, int>>* pos, int* used_w,
             int* used_h) const;
  struct Sheet {
    Image image;
    int frame_w, frame_h, x = 0, y = 0;
  };
  std::vector<Sheet> sheets_;
  std::vector<std::string> lossy_;
};

}  // namespace pif::convert
