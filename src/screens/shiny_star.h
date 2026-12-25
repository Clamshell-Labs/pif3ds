#pragma once
#include <cstdint>

#include "mon/shiny.h"
#include "ui/painter.h"
#include "ui/pixel.h"

namespace pif::screens {

// A shiny Pokémon's star at (x, y), 11 px wide, and a second one beside it for
// a fusion of two shiny ones (addShinyStarsToGraphicsArray). Returns the width.
inline int draw_shiny_stars(ui::Painter& p, uint8_t shiny, float x, float y, float depth) {
  if (!shiny) return 0;
  constexpr uint64_t kStar = 0x57A20001ull;
  if (!p.has_pixmap(kStar)) p.put_pixmap(kStar, ui::px::star());
  const int n = (shiny & mon::kShinyBody) && (shiny & mon::kShinyHead) ? 2 : 1;
  for (int i = 0; i < n; ++i) p.pixmap(kStar, x + static_cast<float>(12 * i), y, depth);
  return 12 * n;
}

}  // namespace pif::screens
