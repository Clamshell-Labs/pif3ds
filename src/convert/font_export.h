#pragma once
// ui.pak: the game's Power Green pixel fonts as 1x glyph atlases (D-062). The
// C++ twin of tools/skin/ui_pack.py: a small TrueType reader and a 1-bit
// rasteriser sampling pixel centres, which for Power Green (every outline edge
// on the pixel grid at 13 and 11 px) gives the exact bitmaps FreeType draws.
#include <cstdint>
#include <string>
#include <vector>

#include "convert/game.h"
#include "convert/mon_export.h"

namespace pif::convert {

class FontExport {
 public:
  explicit FontExport(Game& game) : game_(game) {}
  // FNT0 (power green, 13 px) and FNT1 (power green small, 11 px); false if neither font is there.
  bool build(std::vector<Record>* out);
  // One font record from TTF bytes (exposed for tests); false if the font can't be read.
  static bool font_record(const std::vector<uint8_t>& ttf, int size, std::vector<uint8_t>* out);

 private:
  Game& game_;
};

}  // namespace pif::convert
