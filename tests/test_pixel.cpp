#include <algorithm>
#include <cstdio>
#include <vector>

#include "core/crc32.h"
#include "test.h"
#include "ui/pixel.h"

namespace {
#include "pixel_golden.inc"

uint32_t crc_of(const pif::ui::px::Image& img) {
  std::vector<uint8_t> b;
  b.reserve(img.px.size() * 4);
  for (uint32_t c : img.px) {
    if (!(c & 0xFF)) c = 0;
    b.push_back(static_cast<uint8_t>(c >> 24));
    b.push_back(static_cast<uint8_t>(c >> 16));
    b.push_back(static_cast<uint8_t>(c >> 8));
    b.push_back(static_cast<uint8_t>(c));
  }
  return pif::crc32(b.data(), b.size());
}
}  // namespace

using namespace pif::ui;

PIF_TEST(pixel_shade_matches_design_tools) { PIF_EXPECT_EQ(px::shade(0x6A7880FFu, .42), kShade42); }

PIF_TEST(pixel_capsule_reproduces_the_hand_corrected_base) {
  // The hand-corrected Fusion Lab "back" button, 301 x 47.
  PIF_EXPECT_EQ(crc_of(px::capsule(301, 47, 0x6A7880FFu, false)), kHandBackCrc);
}

PIF_TEST(pixel_capsules_match_design_tools) {
  for (const CapsuleCase& c : kCapsuleCases) PIF_EXPECT_EQ(crc_of(px::capsule(c.w, c.h, c.base, c.sel, c.round)), c.crc);
}

PIF_TEST(pixel_cards_match_design_tools) {
  for (const CardCase& c : kCardCases) {
    px::CardStyle s;
    s.fill = c.fill, s.outline = c.outline, s.inner = c.inner, s.lip = c.lip, s.r = c.r;
    PIF_EXPECT_EQ(crc_of(c.sel ? px::card_selected(c.w, c.h, s) : px::card(c.w, c.h, s)), c.crc);
  }
}

PIF_TEST(pixel_party_balls_match_design_tools) {
  for (const BallCase& c : kBallCases) PIF_EXPECT_EQ(crc_of(px::party_ball(c.state, c.edge, c.empty)), c.crc);
}

PIF_TEST(pixel_ground_matches_design_tools) { PIF_EXPECT_EQ(crc_of(px::dna_ground(320, 240)), kGroundCrc); }

namespace {
// The visible part, as the exported pieces are cut.
px::Image trimmed(const px::Image& a) {
  int x0 = a.w, y0 = a.h, x1 = -1, y1 = -1;
  for (int y = 0; y < a.h; ++y)
    for (int x = 0; x < a.w; ++x)
      if (a.at(x, y) & 0xFF) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
  px::Image o(x1 - x0 + 1, y1 - y0 + 1);
  for (int y = 0; y < o.h; ++y)
    for (int x = 0; x < o.w; ++x) o.at(x, y) = a.at(x0 + x, y0 + y);
  return o;
}
}  // namespace

PIF_TEST(pixel_styles_match_the_exported_pieces) {
#define X(name, call, crc)                                      \
  if (crc_of(trimmed(call)) != crc) std::printf("%s\n", name); \
  PIF_EXPECT_EQ(crc_of(trimmed(call)), crc);
  PIF_STYLE_PIECES(X)
#undef X
}

PIF_TEST(pixel_labels_have_letters_only) {
  PIF_EXPECT_EQ(px::label_ok("Pok\xC3\xA9mon"), true);
  PIF_EXPECT_EQ(px::label_ok("Safari Ball x5"), false);
  PIF_EXPECT_EQ(px::label_ok("Bag", true), false);  // the large cut only has FIGHT
  PIF_EXPECT_EQ(px::label("Bag", 0xFFFFFFFFu, 0x000000FFu).h, 12);
}
