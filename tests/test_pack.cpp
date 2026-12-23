#include "core/bytes.h"
#include "core/pack.h"
#include "pack_builder.h"
#include "test.h"

using pif::PackError;
using pif::PackKind;
using pif::PackView;
using pif::test::PackBuilder;

static std::vector<uint8_t> sample() {
  return PackBuilder(2).add("AAAA", {1, 2, 3}).add("BBBB", {9, 8, 7, 6, 5}).build();
}

PIF_TEST(pack_opens_and_finds_records) {
  auto bytes = sample();
  PackView v;
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), bytes.size(), PackKind::Map)), static_cast<int>(PackError::None));
  PIF_EXPECT_EQ(v.record_count(), 2u);
  auto b = v.find(pif::fourcc("BBBB"));
  PIF_EXPECT_EQ(b.size, 5u);
  PIF_EXPECT_EQ(b.data[0], 9);
  PIF_EXPECT_EQ(static_cast<bool>(v.find(pif::fourcc("ZZZZ"))), false);
  // Records are 16-byte aligned within the file.
  PIF_EXPECT_EQ((b.data - bytes.data()) % 16, 0);
}

PIF_TEST(pack_rejects_corruption) {
  PackView v;
  auto bytes = sample();
  bytes.back() ^= 0xFF;
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), bytes.size(), PackKind::Map)), static_cast<int>(PackError::BadCrc));
  bytes = sample();
  bytes[0] = 'X';
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), bytes.size(), PackKind::Map)), static_cast<int>(PackError::BadMagic));
  bytes = sample();
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), bytes.size() - 1, PackKind::Map)),
                static_cast<int>(PackError::SizeMismatch));
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), bytes.size(), PackKind::Data)), static_cast<int>(PackError::BadKind));
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), 10, PackKind::Map)), static_cast<int>(PackError::TooSmall));
  // Out-of-range TOC offset.
  bytes = sample();
  PackBuilder::put32(bytes.data() + 32 + 4, 0xFFFFFF);
  PIF_EXPECT_EQ(static_cast<int>(v.open(bytes.data(), bytes.size(), PackKind::Map)), static_cast<int>(PackError::BadToc));
}
