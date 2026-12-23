#pragma once
#include <cstdint>

#include "core/pack.h"

namespace pif::world {

// Character sheet atlas ("CHDR" + "CHTX"): RPG Maker character sheets,
// 4 patterns (columns) x 4 directions (rows: down, left, right, up), already
// downscaled to the 16 px grid. docs/FORMATS.md "Character atlas".
struct SheetInfo {
  uint16_t x, y;            // top-left of the sheet in the atlas
  uint16_t frame_w, frame_h;
};

class CharAtlas {
 public:
  // Returns false on malformed records. A pack without CHDR loads as empty.
  bool load(const PackView& pack);

  int sheet_count() const { return count_; }
  SheetInfo sheet(int i) const;
  uint16_t atlas_w() const { return w_; }
  uint16_t atlas_h() const { return h_; }
  const uint8_t* rgba() const { return tex_; }
  bool empty() const { return count_ == 0; }

 private:
  const uint8_t* hdr_ = nullptr;
  const uint8_t* tex_ = nullptr;
  uint16_t w_ = 0, h_ = 0;
  int count_ = 0;
};

// Row in a sheet for an RMXP direction (2, 4, 6, 8).
inline int sheet_row(int dir) { return dir >= 2 && dir <= 8 ? (dir - 2) / 2 : 0; }

}  // namespace pif::world
