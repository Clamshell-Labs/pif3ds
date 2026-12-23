#include <vector>

#include "core/swizzle.h"
#include "test.h"

PIF_TEST(morton_offsets_match_pica_layout) {
  PIF_EXPECT_EQ(pif::morton_offset(0, 0, 64), 0u);
  PIF_EXPECT_EQ(pif::morton_offset(1, 0, 64), 1u);
  PIF_EXPECT_EQ(pif::morton_offset(0, 1, 64), 2u);
  PIF_EXPECT_EQ(pif::morton_offset(1, 1, 64), 3u);
  PIF_EXPECT_EQ(pif::morton_offset(2, 0, 64), 4u);
  PIF_EXPECT_EQ(pif::morton_offset(7, 7, 64), 63u);
  PIF_EXPECT_EQ(pif::morton_offset(8, 0, 64), 64u);        // next tile to the right
  PIF_EXPECT_EQ(pif::morton_offset(0, 8, 64), 8u * 64u);   // first tile of the 2nd tile row
}

PIF_TEST(swizzle_is_a_permutation_and_packs_rgba) {
  const uint32_t w = 16, h = 8;
  std::vector<uint8_t> src(w * h * 4);
  for (uint32_t i = 0; i < w * h; ++i) {
    src[i * 4 + 0] = static_cast<uint8_t>(i);
    src[i * 4 + 1] = 0x11;
    src[i * 4 + 2] = 0x22;
    src[i * 4 + 3] = 0xFF;
  }
  std::vector<uint32_t> dst(w * h, 0xDEADBEEF);
  pif::swizzle_rgba8(dst.data(), w, h, src.data(), w, h);
  std::vector<int> seen(w * h, 0);
  for (uint32_t v : dst) seen[v >> 24]++;
  int ok = 1;
  for (int s : seen) ok &= (s == 1);
  PIF_EXPECT_EQ(ok, 1);
  PIF_EXPECT_EQ(dst[pif::morton_offset(3, 5, w)], ((5u * w + 3u) << 24) | 0x1122FFu);
}

PIF_TEST(swizzle_clears_padding) {
  std::vector<uint8_t> src(4 * 4, 0xFF);
  std::vector<uint32_t> dst(8 * 8, 0x12345678);
  pif::swizzle_rgba8(dst.data(), 8, 8, src.data(), 2, 2);
  PIF_EXPECT_EQ(dst[pif::morton_offset(1, 1, 8)], 0xFFFFFFFFu);
  PIF_EXPECT_EQ(dst[pif::morton_offset(2, 0, 8)], 0u);
  PIF_EXPECT_EQ(dst[pif::morton_offset(7, 7, 8)], 0u);
}
