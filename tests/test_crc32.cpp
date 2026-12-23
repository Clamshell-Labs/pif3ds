#include <cstring>

#include "core/crc32.h"
#include "core/version.h"
#include "test.h"

PIF_TEST(crc32_check_value) {
  // Standard CRC-32/ISO-HDLC check value.
  PIF_EXPECT_EQ(pif::crc32("123456789", 9), 0xCBF43926u);
}

PIF_TEST(crc32_empty_is_zero) { PIF_EXPECT_EQ(pif::crc32("", 0), 0u); }

PIF_TEST(crc32_incremental_matches_one_shot) {
  const char* s = "The quick brown fox jumps over the lazy dog";
  const size_t n = std::strlen(s);
  const uint32_t whole = pif::crc32(s, n);
  PIF_EXPECT_EQ(whole, 0x414FA339u);
  const uint32_t part = pif::crc32_update(pif::crc32(s, 10), s + 10, n - 10);
  PIF_EXPECT_EQ(part, whole);
}

PIF_TEST(version_strings_present) {
  PIF_EXPECT_EQ(std::strlen(pif::kVersion) > 0, true);
  PIF_EXPECT_EQ(std::strcmp(pif::kAppName, "PIF-3DS"), 0);
}
