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
