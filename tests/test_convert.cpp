// Converter foundations (src/convert): zip/folder game files, Marshal, PNG,
// pack writer. Fixtures were made with Ruby's Marshal, the Ruby exporter's
// PNG and PackWriter, and Python's zipfile (stored + deflated members under a
// "Infinite Fusion/" folder, plus a Game.exe the reader must skip).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "audio/pack.h"
#include "convert/audio_export.h"
#include "convert/chars.h"
#include "convert/dex_export.h"
#include "convert/game_files.h"
#include "convert/json.h"
#include "convert/marshal.h"
#include "convert/pack_writer.h"
#include "convert/png.h"
#include "convert/ruby_literal.h"
#include "convert/script_compiler.h"
#include "convert/sprite_export.h"
#include "convert/wear_export.h"
#include "core/pack.h"
#include "mon/dex_pack.h"
#include "core/pack.h"
#include "mon/sprite_pack.h"
#include "platform/file.h"
#include "test.h"

using namespace pif::convert;

namespace {
const uint8_t kMarshal[] = {
    0x04, 0x08, 0x5b, 0x08, 0x6f, 0x3a, 0x0f, 0x52, 0x50, 0x47, 0x3a, 0x3a, 0x54, 0x68, 0x69, 0x6e,
    0x67, 0x0d, 0x3a, 0x0a, 0x40, 0x6e, 0x61, 0x6d, 0x65, 0x49, 0x22, 0x0e, 0x42, 0x75, 0x6c, 0x62,
    0x61, 0x73, 0x61, 0x75, 0x72, 0x06, 0x3a, 0x06, 0x45, 0x46, 0x3a, 0x0f, 0x40, 0x69, 0x64, 0x5f,
    0x6e, 0x75, 0x6d, 0x62, 0x65, 0x72, 0x69, 0x06, 0x3a, 0x0a, 0x40, 0x6c, 0x69, 0x73, 0x74, 0x5b,
    0x0b, 0x69, 0x06, 0x69, 0xf9, 0x69, 0x02, 0x2c, 0x01, 0x69, 0x03, 0x70, 0x11, 0x01, 0x69, 0xfd,
    0x90, 0xee, 0xfe, 0x6c, 0x2b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x3a, 0x0a, 0x40, 0x66,
    0x6c, 0x61, 0x67, 0x54, 0x3a, 0x0a, 0x40, 0x72, 0x61, 0x74, 0x65, 0x66, 0x08, 0x31, 0x2e, 0x35,
    0x3a, 0x07, 0x40, 0x68, 0x7b, 0x07, 0x3a, 0x06, 0x61, 0x69, 0x06, 0x69, 0x07, 0x49, 0x22, 0x08,
    0x74, 0x77, 0x6f, 0x06, 0x3b, 0x07, 0x46, 0x3a, 0x09, 0x40, 0x73, 0x79, 0x6d, 0x3a, 0x0a, 0x47,
    0x52, 0x41, 0x53, 0x53, 0x3a, 0x0b, 0x40, 0x61, 0x67, 0x61, 0x69, 0x6e, 0x3b, 0x0f, 0x40, 0x06,
    0x22, 0x06, 0x78};
const uint8_t kPng[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d,
    0x24, 0x00, 0x00, 0x00, 0x16, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0,
    0x1f, 0x08, 0x1b, 0x18, 0x40, 0x34, 0x97, 0x88, 0x9c, 0x06, 0x00, 0x36, 0xa9, 0x04, 0xe1, 0x66,
    0x07, 0x05, 0x49, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
const uint8_t kPack[] = {
    0x50, 0x49, 0x46, 0x4b, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
    0xfe, 0x4c, 0xc0, 0x7f, 0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x41, 0x42, 0x43, 0x44, 0x40, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x45, 0x46, 0x47, 0x48, 0x50, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x68, 0x65, 0x6c, 0x6c, 0x6f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78,
    0x78, 0x78, 0x78, 0x78, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
const uint8_t kPalPng[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x04, 0x03, 0x00, 0x00, 0x00, 0xe9, 0xce, 0x09,
    0x87, 0x00, 0x00, 0x00, 0x09, 0x50, 0x4c, 0x54, 0x45, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x25, 0x85, 0x56, 0xf0, 0x00, 0x00, 0x00, 0x01, 0x74, 0x52, 0x4e, 0x53, 0x00, 0x40,
    0xe6, 0xd8, 0x66, 0x00, 0x00, 0x00, 0x0b, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x60, 0x54,
    0x00, 0x00, 0x00, 0x25, 0x00, 0x22, 0x7a, 0x26, 0xf0, 0x02, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
    0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
const uint8_t kZip[] = {
    0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x00, 0x6c, 0x9d,
    0x7a, 0xf9, 0x04, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x24, 0x00, 0x00, 0x00, 0x49, 0x6e,
    0x66, 0x69, 0x6e, 0x69, 0x74, 0x65, 0x20, 0x46, 0x75, 0x73, 0x69, 0x6f, 0x6e, 0x2f, 0x44, 0x61,
    0x74, 0x61, 0x2f, 0x4d, 0x61, 0x70, 0x49, 0x6e, 0x66, 0x6f, 0x73, 0x2e, 0x72, 0x78, 0x64, 0x61,
    0x74, 0x61, 0x04, 0x08, 0x5b, 0x00, 0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00,
    0x00, 0x00, 0x21, 0x00, 0xbb, 0xbb, 0xbc, 0x96, 0x18, 0x00, 0x00, 0x00, 0x54, 0x01, 0x00, 0x00,
    0x2c, 0x00, 0x00, 0x00, 0x49, 0x6e, 0x66, 0x69, 0x6e, 0x69, 0x74, 0x65, 0x20, 0x46, 0x75, 0x73,
    0x69, 0x6f, 0x6e, 0x2f, 0x44, 0x61, 0x74, 0x61, 0x2f, 0x53, 0x63, 0x72, 0x69, 0x70, 0x74, 0x73,
    0x2f, 0x30, 0x30, 0x31, 0x5f, 0x53, 0x65, 0x74, 0x74, 0x69, 0x6e, 0x67, 0x73, 0x2e, 0x72, 0x62,
    0xf3, 0x73, 0x8a, 0x0f, 0xf0, 0xf7, 0x76, 0xf5, 0xf5, 0xf7, 0x53, 0xb0, 0x55, 0x30, 0x35, 0x37,
    0xe3, 0xf2, 0x1b, 0x15, 0xa0, 0x54, 0x00, 0x00, 0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x21, 0x00, 0x5d, 0x9b, 0xb0, 0x8f, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00,
    0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x49, 0x6e, 0x66, 0x69, 0x6e, 0x69, 0x74, 0x65, 0x20, 0x46,
    0x75, 0x73, 0x69, 0x6f, 0x6e, 0x2f, 0x47, 0x61, 0x6d, 0x65, 0x2e, 0x65, 0x78, 0x65, 0x4d, 0x5a,
    0x50, 0x4b, 0x01, 0x02, 0x14, 0x03, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x00,
    0x6c, 0x9d, 0x7a, 0xf9, 0x04, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x24, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x49, 0x6e,
    0x66, 0x69, 0x6e, 0x69, 0x74, 0x65, 0x20, 0x46, 0x75, 0x73, 0x69, 0x6f, 0x6e, 0x2f, 0x44, 0x61,
    0x74, 0x61, 0x2f, 0x4d, 0x61, 0x70, 0x49, 0x6e, 0x66, 0x6f, 0x73, 0x2e, 0x72, 0x78, 0x64, 0x61,
    0x74, 0x61, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x03, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x21, 0x00, 0xbb, 0xbb, 0xbc, 0x96, 0x18, 0x00, 0x00, 0x00, 0x54, 0x01, 0x00, 0x00, 0x2c, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x46, 0x00, 0x00, 0x00,
    0x49, 0x6e, 0x66, 0x69, 0x6e, 0x69, 0x74, 0x65, 0x20, 0x46, 0x75, 0x73, 0x69, 0x6f, 0x6e, 0x2f,
    0x44, 0x61, 0x74, 0x61, 0x2f, 0x53, 0x63, 0x72, 0x69, 0x70, 0x74, 0x73, 0x2f, 0x30, 0x30, 0x31,
    0x5f, 0x53, 0x65, 0x74, 0x74, 0x69, 0x6e, 0x67, 0x73, 0x2e, 0x72, 0x62, 0x50, 0x4b, 0x01, 0x02,
    0x14, 0x03, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x00, 0x5d, 0x9b, 0xb0, 0x8f,
    0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0xa8, 0x00, 0x00, 0x00, 0x49, 0x6e, 0x66, 0x69, 0x6e, 0x69,
    0x74, 0x65, 0x20, 0x46, 0x75, 0x73, 0x69, 0x6f, 0x6e, 0x2f, 0x47, 0x61, 0x6d, 0x65, 0x2e, 0x65,
    0x78, 0x65, 0x50, 0x4b, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x03, 0x00, 0xf2, 0x00,
    0x00, 0x00, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00};

}  // namespace

PIF_TEST(convert_marshal_reads_objects_links_and_symbols) {
  Marshal m;
  PIF_EXPECT_EQ(m.parse(kMarshal, sizeof kMarshal), true);
  const MNode& root = m.root();
  PIF_EXPECT_EQ(int(root.type), int(MType::Array));
  PIF_EXPECT_EQ(root.items.size(), size_t(3));
  const MNode& t = m.item(root, 0);
  PIF_EXPECT_EQ(int(t.type), int(MType::Object));
  PIF_EXPECT_EQ(t.cls == "RPG::Thing", true);
  PIF_EXPECT_EQ(root.items[0], root.items[1]);  // the same object twice: an '@' link
  PIF_EXPECT_EQ(m.ivar(t, "name").s == "Bulbasaur", true);
  PIF_EXPECT_EQ(m.ivar(t, "@id_number").i, 1);
  const MNode& list = m.ivar(t, "list");
  const long long want[] = {1, -2, 300, 70000, -70000, 1LL << 40};
  for (size_t i = 0; i < 6; ++i) PIF_EXPECT_EQ(m.item(list, i).i, want[i]);
  PIF_EXPECT_EQ(int(m.ivar(t, "flag").type), int(MType::True));
  PIF_EXPECT_EQ(m.ivar(t, "rate").f == 1.5, true);
  const MNode& h = m.ivar(t, "h");
  PIF_EXPECT_EQ(m.get_sym(h, "a").i, 1);
  PIF_EXPECT_EQ(m.get_int(h, 2).s == "two", true);
  PIF_EXPECT_EQ(m.ivar(t, "again").s == "GRASS", true);  // a ';' symbol link
  PIF_EXPECT_EQ(m.item(root, 2).s == "x", true);
  PIF_EXPECT_EQ(int(m.ivar(t, "missing").type), int(MType::Nil));
  Marshal bad;
  PIF_EXPECT_EQ(bad.parse(kMarshal, sizeof kMarshal - 3), false);
}

PIF_TEST(convert_png_decodes_rgba_and_palette) {
  Image img;
  std::string err;
  PIF_EXPECT_EQ(decode_png(kPng, sizeof kPng, &img, &err), true);
  PIF_EXPECT_EQ(img.w, 2);
  PIF_EXPECT_EQ(img.h, 2);
  const uint8_t want[] = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 10, 20, 30, 40};
  PIF_EXPECT_EQ(std::memcmp(img.rgba.data(), want, sizeof want), 0);
  PIF_EXPECT_EQ(decode_png(kPalPng, sizeof kPalPng, &img, &err), true);
  const uint8_t pal[] = {1, 2, 3, 0, 4, 5, 6, 255, 7, 8, 9, 255};
  PIF_EXPECT_EQ(img.w, 3);
  PIF_EXPECT_EQ(std::memcmp(img.rgba.data(), pal, sizeof pal), 0);
  PIF_EXPECT_EQ(decode_png(kPng, 20, &img, &err), false);
}

PIF_TEST(convert_pack_writer_matches_the_ruby_writer) {
  PackWriter w(1);
  PIF_EXPECT_EQ(w.add("ABCD", std::vector<uint8_t>{'h', 'e', 'l', 'l', 'o'}), true);
  PIF_EXPECT_EQ(w.add("EFGH", std::vector<uint8_t>(20, 'x')), true);
  PIF_EXPECT_EQ(w.add("ABCD", {}), false);
  const std::vector<uint8_t> b = w.bytes();
  PIF_EXPECT_EQ(b.size(), sizeof kPack);
  PIF_EXPECT_EQ(std::memcmp(b.data(), kPack, sizeof kPack), 0);
}

PIF_TEST(convert_compressed_pack_reads_back_as_the_plain_one) {
  PackWriter w(2);
  w.add("ABCD", std::vector<uint8_t>(50000, 7));
  std::vector<uint8_t> mixed(3000);
  for (size_t i = 0; i < mixed.size(); ++i) mixed[i] = static_cast<uint8_t>(i * i >> 3);
  w.add("EFGH", mixed);
  const char* path = "build/host/test_zip.pak";
  PIF_EXPECT_EQ(w.write_compressed(path), true);
  const std::vector<uint8_t> plain = w.bytes();
  std::vector<uint8_t> mem(plain.size() * 2);
  pif::Arena arena(mem.data(), mem.size());
  const pif::platform::FileData f = pif::platform::read_pack_file(path, arena);
  PIF_EXPECT_EQ(f.size, plain.size());
  PIF_EXPECT_EQ(f && std::memcmp(f.data, plain.data(), plain.size()) == 0, true);
  pif::PackView v;
  PIF_EXPECT_EQ(static_cast<int>(v.open(f.data, f.size, pif::PackKind::Map)), 0);
  // No room to unpack: empty, and the arena is as it was.
  pif::Arena small(mem.data(), plain.size());
  PIF_EXPECT_EQ(static_cast<bool>(pif::platform::read_pack_file(path, small)), false);
  PIF_EXPECT_EQ(small.used(), size_t{0});
  std::remove(path);
}

PIF_TEST(convert_character_atlas_trims_shared_clear_borders) {
  // 4 x 4 frames of 32 x 64 px with an 8 x 8 px mark at the feet's middle.
  Image img(128, 256);
  for (int row = 0; row < 4; ++row)
    for (int col = 0; col < 4; ++col)
      for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) img.rgba[static_cast<size_t>((row * 64 + 56 + y) * 128 + col * 32 + 12 + x) * 4 + 3] = 255;
  CharacterAtlas a;
  PIF_EXPECT_EQ(a.add(img, "t"), 0);
  std::vector<uint8_t> hdr, tex;
  std::string err;
  PIF_EXPECT_EQ(a.build(&hdr, &tex, &err), true);
  // Half size is 16 x 32: 4 px wide is left, and 17 px high (still taller than a tile).
  PIF_EXPECT_EQ(static_cast<int>(hdr[12]), 4);
  PIF_EXPECT_EQ(static_cast<int>(hdr[14]), 17);
  PIF_EXPECT_EQ(tex.size(), size_t{16 * 68 * 4});
}

PIF_TEST(convert_game_files_read_a_zip_with_a_prefix_folder) {
  const char* path = "build/host/test_game.zip";
  FILE* f = std::fopen(path, "wb");
  PIF_EXPECT_EQ(f != nullptr, true);
  if (!f) return;
  std::fwrite(kZip, 1, sizeof kZip, f);
  std::fclose(f);
  GameFiles g;
  PIF_EXPECT_EQ(g.add_zip(path), true);
  PIF_EXPECT_EQ(g.exists("data/mapinfos.RXDATA"), true);  // case-insensitive
  PIF_EXPECT_EQ(g.exists("Game.exe"), false);              // outside Data/Graphics/Audio/Fonts
  std::vector<uint8_t> d;
  PIF_EXPECT_EQ(g.read("Data/Scripts/001_Settings.rb", d), true);  // deflated
  PIF_EXPECT_EQ(d.size(), size_t(17 * 20));
  PIF_EXPECT_EQ(std::memcmp(d.data(), "NB_POKEMON = 576\n", 17), 0);
  PIF_EXPECT_EQ(g.read("Data/MapInfos.rxdata", d), true);  // stored
  PIF_EXPECT_EQ(d.size(), size_t(4));
  const std::vector<std::string> l = g.list_recursive("Data");
  PIF_EXPECT_EQ(l.size(), size_t(2));
  PIF_EXPECT_EQ(g.list("Data").size(), size_t(1));
  GameFiles none;
  PIF_EXPECT_EQ(none.add_zip("build/host/does_not_exist.zip"), false);
}

#define PIF_EXPECT_STR(a, b)                                                    \
  do {                                                                          \
    const std::string pif_sa_ = (a), pif_sb_ = (b);                             \
    if (pif_sa_ != pif_sb_) {                                                   \
      std::printf("  FAIL %s:%d: %s\n    got  %s\n    want %s\n", __FILE__, __LINE__, #a, \
                  pif_sa_.c_str(), pif_sb_.c_str());                            \
      ++::pif::test::failures();                                                \
    }                                                                           \
  } while (0)
#define PIF_EXPECT_TRUE(c) PIF_EXPECT_EQ(static_cast<int>(c), 1)

PIF_TEST(convert_ruby_literals_match_ripper_rules) {
  using pif::convert::RValue;
  using pif::convert::dump;
  namespace ruby = pif::convert::ruby;
  const std::string src =
      "# X = 9\n"
      "=begin\nX = 8\n=end\n"
      "module Settings\n"
      "  NB = 0x1_0\n"
      "  NAME = _INTL(\"Hi {1}\", foo)\n"
      "  LIST = [1, -2, :a, \"b\\n\", 'c', nil,\n    true]\n"
      "  TABLE = { :a => [1], b: { 'x' => 2 }, \"c\": 3 }\n"
      "  FROZEN = [1].freeze\n"
      "  CHAIN = 5\n    .to_s\n"
      "  INTERP = \"#{NB}\"\n"
      "  WORDS = %w[a b]\n"
      "  TEXT = <<_END_\nline #1\n_END_\n"
      "  MOD = 7 if defined?(x)\n"
      "end\n"
      "GameData::Tag.register({ :id => :A, :n => 1, :p => proc { |x| x + 1 } })\n"
      "GameData::Tag.register({ :id => :B, :n => 2 })\n";
  auto get = [&](const char* name) {
    bool found = false;
    RValue v;
    const bool ok = ruby::constant(src, name, &found, &v);
    return !found ? std::string("missing") : ok ? dump(v) : std::string("!");
  };
  PIF_EXPECT_STR(get("X"), std::string("missing"));
  PIF_EXPECT_STR(get("NB"), std::string("16"));
  PIF_EXPECT_STR(get("NAME"), std::string("\"Hi {1}\""));
  PIF_EXPECT_STR(get("LIST"), std::string("[1,-2,:a,\"b\\\\n\",\"c\",nil,true]"));
  PIF_EXPECT_STR(get("TABLE"), std::string("{:a=>[1],:b=>{\"x\"=>2},:c=>3}"));
  PIF_EXPECT_STR(get("FROZEN"), std::string("!"));
  PIF_EXPECT_STR(get("CHAIN"), std::string("!"));
  PIF_EXPECT_STR(get("INTERP"), std::string("!"));
  PIF_EXPECT_STR(get("WORDS"), std::string("!"));
  PIF_EXPECT_STR(get("TEXT"), std::string("\"line #1\\n\""));
  PIF_EXPECT_STR(get("MOD"), std::string("7"));
  std::vector<RValue> rows;
  PIF_EXPECT_TRUE(ruby::call_args(src, {"GameData", "Tag"}, "register", true, &rows));
  PIF_EXPECT_EQ(rows.size(), size_t{2});
  if (rows.size() == 2) {
    PIF_EXPECT_STR(dump(rows[0]), std::string("{:id=>:A,:n=>1}"));
    PIF_EXPECT_STR(dump(rows[1]), std::string("{:id=>:B,:n=>2}"));
  }
  rows.clear();
  PIF_EXPECT_TRUE(!ruby::call_args(src, {"GameData", "Tag"}, "register", false, &rows));
}

PIF_TEST(convert_script_compiler_matches_ruby_bytecode) {
  using pif::convert::Assembler;
  using pif::convert::RValue;
  using pif::convert::ScriptCompiler;
  RValue nb;
  nb.kind = RValue::Kind::Int;
  nb.i = 576;
  auto compile = [&](const std::string& src, bool expr) {
    Assembler a;
    ScriptCompiler sc(a, [&](const std::string& n) { return n == "NB_POKEMON" ? &nb : nullptr; });
    const bool ok = expr ? sc.expression(src) : sc.statements(src);
    std::vector<uint8_t> blob;
    std::string err;
    if (!ok || !a.finish(&blob, &err)) return std::string("!");
    static const char* d = "0123456789abcdef";
    std::string hex;
    for (uint8_t c : blob) hex += d[c >> 4], hex += d[c & 15];
    return hex;
  };
  // Expected bytes come from the Ruby ScriptCompiler (tools/exporter).
  PIF_EXPECT_STR(compile("$game_variables[5] += 1", false), "130500100100000026170500");
  PIF_EXPECT_STR(compile("$game_switches[3] && !$game_switches[4]", true), "120300030a001204002b");
  PIF_EXPECT_STR(compile("x = pbGet(7)\npbSet(8, x)", false), "13070017e00f13e00f170800");
  // rewrites.inc: a trade, and a picker's filter block as a "L10" string.
  PIF_EXPECT_STR(compile("pbStartTrade(pbGet(1), PBSpecies::MACHOP, \"Bulk\", \"Al\")", false),
                 "13010010b7c6fd15111e00112500100000000010010000002c308c000605040042756c6b000200416c00");
  PIF_EXPECT_STR(compile("pbChoosePokemon(1,2,proc {|poke| poke.level >= 10 })", false),
                 "10010000001002000000111200308b00030503004c313000");
  PIF_EXPECT_STR(compile("pbChoosePokemon(1,2,proc {|poke| poke.unknown? })", false), "!");
  PIF_EXPECT_STR(compile("foo bar", false), "!");
  PIF_EXPECT_STR(compile("pbMessage(\"a\" \"b\")", false), "!");
  PIF_EXPECT_STR(compile("if $game_switches[1] then", false), "!");
}

// IF 6.9.5 picks its title track with `Settings::KANTO ? "..." : "..."`, and
// leaves the cursor sound to Essentials' own file. Both were left out once.
PIF_TEST(convert_audio_has_the_title_track_and_the_cursor_sound) {
  using pif::audio::Default;
  const std::string dir = "build/host/title_game";
  PIF_EXPECT_EQ(std::system(("mkdir -p " + dir + "/Data/Scripts " + dir + "/Audio/BGM " + dir + "/Audio/SE").c_str()), 0);
  auto put = [&](const char* rel, const char* text) {
    if (std::FILE* f = std::fopen((dir + "/" + rel).c_str(), "wb")) std::fputs(text, f), std::fclose(f);
  };
  put("Data/MapInfos.rxdata", "x");  // what makes a folder a game
  put("Audio/BGM/Red Opening.mp3", "ID3 title");
  put("Audio/BGM/Other.mp3", "ID3 other");
  put("Audio/SE/GUI sel cursor.ogg", "OggS cursor");
  for (const char* line : {"bgm = \"Red Opening\"", "bgm = Settings::KANTO ? \"Red Opening\" : \"title_screen\"",
                           "bgm = Settings::HOENN ? \"title_screen\" : \"Red Opening\""}) {
    put("Data/Scripts/IntroScreen.rb",
        (std::string("intro_bgm = \"Other\"\nclass GenOneStyle\n  def initialize\n    ") + line + "\n    x = \"Other\"\n").c_str());
    GameFiles files;
    PIF_EXPECT_EQ(files.open_folder(dir), true);
    Game game(files);
    AudioRefs refs;
    AudioExport ae(game, {}, {}, {}, refs);
    PackWriter w(4);
    PIF_EXPECT_EQ(ae.build(&w) && w.write(dir + "/audio.pak"), true);
    static uint8_t mem[16 * 1024];
    pif::Arena arena(mem, sizeof mem);
    pif::audio::AudioPack pack;
    PIF_EXPECT_EQ(int(pack.open((dir + "/audio.pak").c_str(), arena)), int(pif::audio::AudioPack::Error::None));
    PIF_EXPECT_EQ(pack.default_key(Default::TitleBgm), pif::audio::sound_key(pif::audio::Cat::Bgm, "Red Opening"));
    pif::audio::Sound s;
    PIF_EXPECT_EQ(pack.find(pack.default_key(Default::TitleBgm), &s), true);
    PIF_EXPECT_EQ(pack.find(pack.default_key(Default::CursorSe), &s), true);
  }
}

PIF_TEST(convert_json_rows_keep_text_and_skip_the_rest) {
  std::vector<pif::convert::JsonRow> rows;
  PIF_EXPECT_TRUE(pif::convert::parse_json_rows(
      "[ {\"id\": \"a\", \"n\": -12.5, \"x\": null, \"l\": [1, {\"id\": 2}], \"t\": \"\\u00e9\\ud83d\\ude00\\n\\\"\"}, {} ]", &rows));
  PIF_EXPECT_EQ(rows.size(), size_t{2});
  PIF_EXPECT_STR(rows[0].get("id"), std::string("a"));
  PIF_EXPECT_STR(rows[0].get("n"), std::string("-12.5"));
  PIF_EXPECT_STR(rows[0].get("x") + rows[0].get("l") + rows[1].get("id"), std::string());
  PIF_EXPECT_STR(rows[0].get("t"), std::string("\xC3\xA9\xF0\x9F\x98\x80\n\""));
  for (const char* bad : {"", "{}", "[{\"a\" 1}]", "[{\"a\": 1}", "[{\"a\": \"b}]", "[{\"a\": }]"}) {
    rows.clear();
    PIF_EXPECT_TRUE(!pif::convert::parse_json_rows(bad, &rows));
  }
}

PIF_TEST(convert_pokedex_entries_match_their_drawing) {
  using pif::mon::DexText;
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return;
  pif::convert::GameFiles files;
  PIF_EXPECT_EQ(files.open_folder(std::string(dir) + "/game"), true);
  pif::convert::Game game(files);
  PIF_EXPECT_EQ(game.open(), true);
  pif::convert::PackWriter w(7);
  int entries = 0;
  PIF_EXPECT_EQ(pif::convert::dex_pack(game, {1, 2, 3}, &w, &entries), true);
  PIF_EXPECT_EQ(entries, 3);
  const std::string path = std::string(dir) + "/dex.pak";
  PIF_EXPECT_EQ(w.write(path), true);
  const std::vector<uint8_t> bytes = w.bytes();
  pif::PackView view;
  PIF_EXPECT_EQ(view.open(bytes.data(), bytes.size(), pif::PackKind::Dex) == pif::PackError::None, true);

  static pif::mon::DexPack dex;
  PIF_EXPECT_EQ(dex.open(path.c_str()), true);
  pif::mon::Species s;
  s.body = 1;
  s.body_data.name = "Leafo";
  pif::mon::Rng rng;
  DexText t;
  PIF_EXPECT_EQ(dex.text(s, 0, nullptr, 0, 0, rng, &t), true);
  PIF_EXPECT_STR(t.category, std::string("Test Seed"));
  PIF_EXPECT_STR(t.entry, std::string("Leafo is number 1. It rests."));
  PIF_EXPECT_STR(t.author, std::string("Game Freak"));
  // The main drawing is 2.1a: the pack has 2.1 as its alternate (pick 1).
  s.head = 2;
  s.head_data.name = "Birdo";
  std::snprintf(s.name, sizeof s.name, "Leado");
  const uint8_t others[] = {1};
  PIF_EXPECT_EQ(dex.text(s, 0, others, 1, 0, rng, &t), true);
  PIF_EXPECT_STR(t.category, std::string("Test Tiny"));
  PIF_EXPECT_STR(t.entry, std::string("Leado is the main one. Pok\xC3\xA9mon!"));
  PIF_EXPECT_EQ(t.count, 2);
  PIF_EXPECT_EQ(dex.text(s, 0, others, 1, 3, rng, &t), true);
  PIF_EXPECT_STR(t.entry + t.author, std::string("Also Leado.third"));
  PIF_EXPECT_EQ(dex.text(s, 1, others, 1, 0, rng, &t), true);
  PIF_EXPECT_STR(t.entry, std::string("The other drawing."));
  // Nobody wrote about this one, so both halves' sentences, with its name.
  std::swap(s.body, s.head);
  std::swap(s.body_data, s.head_data);
  PIF_EXPECT_EQ(dex.text(s, 0, nullptr, 0, 0, rng, &t), true);
  PIF_EXPECT_EQ(t.generated, true);
  PIF_EXPECT_STR(t.entry, std::string("Leado flies. It naps."));
  s.body = 9;
  PIF_EXPECT_EQ(dex.text(s, 0, nullptr, 0, 0, rng, &t), false);
  dex.close();
}

// The fixture game (tools/exporter/test/fixture.rb): 2.1a is head 2's main
// sprite for body 1 and 2.1 an alternate, 1a an alternate of the unfused 1.
namespace {
struct SpriteRun {
  std::string dir;
  int stop_after = 1000;  // heads
  bool journal = false;
  std::string previous;
  SpriteExport::Report report;

  bool run(const char* name) {
    GameFiles files;
    if (!files.open_folder(dir + "/game")) return false;
    Game game(files);
    if (!game.open()) return false;
    SpriteExport sp(game, {1, 2, 3});
    sp.previous = previous;
    if (journal) sp.journal = dir + "/mons.journal", sp.source = "test\n";
    sp.progress = [&](int head, int) { return head < stop_after; };
    PackWriter w(3);
    const bool ok = sp.build(&w, dir + "/mons.scratch") && w.write(dir + "/" + name);
    sp.close_files();
    report = sp.report;
    return ok;
  }
  std::vector<uint8_t> bytes(const char* name) const {
    std::vector<uint8_t> b;
    if (std::FILE* f = std::fopen((dir + "/" + name).c_str(), "rb")) {
      int c;
      while ((c = std::fgetc(f)) != EOF) b.push_back(static_cast<uint8_t>(c));
      std::fclose(f);
    }
    return b;
  }
};
}  // namespace

PIF_TEST(convert_sprites_main_ones_and_alternates) {
  using pif::mon::SpritePack;
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return;
  SpriteRun r;
  r.dir = dir;
  PIF_EXPECT_EQ(r.run("all.pak"), true);
  PIF_EXPECT_EQ(r.report.sprites, 14);  // 3 species, 9 pairs, 2 alternates
  PIF_EXPECT_EQ(r.report.alternates, 2);

  static uint8_t mem[64 * 1024];
  pif::Arena arena(mem, sizeof mem);
  static SpritePack pack;
  PIF_EXPECT_EQ(int(pack.open((r.dir + "/all.pak").c_str(), arena)), int(SpritePack::Error::None));
  PIF_EXPECT_EQ(pack.count(), 14);
  static pif::mon::IndexedSprite s;
  uint8_t picks[4] = {};
  PIF_EXPECT_EQ(pack.alternates(1, 2, picks, 4), 1);
  PIF_EXPECT_EQ(picks[0], 1);  // the sprite without a letter
  PIF_EXPECT_EQ(pack.load(1, 2, &s), true);
  PIF_EXPECT_EQ(s.palette[1], 0x0000FFFFu);
  PIF_EXPECT_EQ(pack.load(1, 2, &s, 1), true);
  PIF_EXPECT_EQ(s.palette[1], 0xFF0000FFu);
  PIF_EXPECT_EQ(int(s.source), int(pif::mon::SpriteSource::Custom));
  // The main sprite's own letter, or one that is gone: the main sprite.
  PIF_EXPECT_EQ(pack.load(1, 2, &s, 2), true);
  PIF_EXPECT_EQ(s.palette[1], 0x0000FFFFu);
  PIF_EXPECT_EQ(pack.load(1, 2, &s, 77), true);
  PIF_EXPECT_EQ(s.palette[1], 0x0000FFFFu);
  // Unfused, with its artist.
  PIF_EXPECT_EQ(pack.alternates(1, 0, picks, 4), 1);
  PIF_EXPECT_EQ(picks[0], 2);
  PIF_EXPECT_EQ(pack.load(1, 0, &s, 2), true);
  PIF_EXPECT_EQ(s.palette[1], 0xA000A0FFu);
  PIF_EXPECT_EQ(int(s.source), int(pif::mon::SpriteSource::Base));
  PIF_EXPECT_EQ(std::strcmp(pack.author(1, 0, 2), "second artist"), 0);
  PIF_EXPECT_EQ(std::strcmp(pack.author(1, 0), "leaf artist"), 0);
  PIF_EXPECT_EQ(pack.alternates(2, 1, picks, 4), 0);
  PIF_EXPECT_EQ(pack.alternates(9, 9, picks, 4), 0);
  // An exhibition has main sprites only.
  uint16_t art[2][2] = {};
  PIF_EXPECT_EQ(pack.exhibit("someone", 5, 2, art) == nullptr, true);
  PIF_EXPECT_EQ(pack.exhibit("someone", 5, 1, art) != nullptr, true);
  PIF_EXPECT_EQ(art[0][0], 1);
  PIF_EXPECT_EQ(art[0][1], 2);
  pack.close();

  // The main sprites are the Ruby exporter's, byte for byte.
  static SpritePack ruby;
  static pif::mon::IndexedSprite t;
  PIF_EXPECT_EQ(int(ruby.open((r.dir + "/mons.pak").c_str(), arena)), int(SpritePack::Error::None));
  PIF_EXPECT_EQ(int(pack.open((r.dir + "/all.pak").c_str(), arena)), int(SpritePack::Error::None));
  for (uint16_t body = 1; body <= 3; ++body)
    for (uint16_t head = 0; head <= 3; ++head) {
      PIF_EXPECT_EQ(ruby.load(body, head, &s) && pack.load(body, head, &t), true);
      PIF_EXPECT_EQ(std::memcmp(s.pixels, t.pixels, sizeof s.pixels), 0);
      PIF_EXPECT_EQ(s.palette[1], t.palette[1]);
      PIF_EXPECT_EQ(int(s.source), int(t.source));
    }
  pack.close();
  ruby.close();
}

PIF_TEST(convert_sprites_go_on_after_a_stop_and_reuse_a_pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return;
  SpriteRun whole, r;
  whole.dir = r.dir = dir;
  PIF_EXPECT_EQ(whole.run("whole.pak"), true);
  const std::vector<uint8_t> want = whole.bytes("whole.pak");
  std::remove((r.dir + "/mons.journal").c_str());
  r.journal = true;
  r.stop_after = 2;
  PIF_EXPECT_EQ(r.run("part.pak"), false);
  // What a power cut leaves: half an entry, and sprites no entry names.
  for (const char* f : {"/mons.journal", "/mons.scratch"})
    if (std::FILE* t = std::fopen((r.dir + f).c_str(), "ab")) {
      std::fwrite("\3\0\0\0\7junk", 1, 9, t);
      std::fclose(t);
    }
  r.stop_after = 1000;
  PIF_EXPECT_EQ(r.run("part.pak"), true);
  PIF_EXPECT_EQ(r.report.resumed, 2);
  PIF_EXPECT_EQ(r.bytes("part.pak") == want, true);
  // From an earlier pack: everything is copied.
  SpriteRun again;
  again.dir = dir;
  again.previous = r.dir + "/whole.pak";
  PIF_EXPECT_EQ(again.run("again.pak"), true);
  PIF_EXPECT_EQ(again.report.reused, 14);
  PIF_EXPECT_EQ(again.bytes("again.pak") == want, true);
  // And from one without alternates (before D-101).
  again.previous = r.dir + "/mons.pak";
  PIF_EXPECT_EQ(again.run("again.pak"), true);
  PIF_EXPECT_EQ(again.report.reused, 12);
  PIF_EXPECT_EQ(again.bytes("again.pak") == want, true);
}

// Head 354 has a drawing that fades out in thousands of shades.
PIF_TEST(convert_sprite_with_many_shades_still_gets_a_palette) {
  std::vector<uint8_t> px;
  for (int i = 0; i < 96 * 96; ++i) {
    px.push_back(static_cast<uint8_t>(i * 7));
    px.push_back(static_cast<uint8_t>(i * 13));
    px.push_back(static_cast<uint8_t>(i * 29));
    px.push_back(static_cast<uint8_t>(i));
  }
  uint8_t colours = 0;
  std::vector<uint8_t> blob;
  PIF_EXPECT_EQ(SpriteExport::encode(px, &colours, &blob), true);
  PIF_EXPECT_EQ(colours > 0, true);
}

PIF_TEST(pack_folder_probe) {
  pif::platform::PackFolder p = pif::platform::probe_pack_folder("/no/such/folder");
  PIF_EXPECT_EQ(p.opened, false);
  PIF_EXPECT_EQ(p.error != 0, true);
  char dir[] = "/tmp/pif_packs_XXXXXX";
  PIF_EXPECT_EQ(mkdtemp(dir) != nullptr, true);
  const char* names[] = {"map_001.pak", "map_847.pak", "map_002.pak.tmp", "data.pak", "convert.stamp"};
  const auto path = [&](const char* n) { return std::string(dir) + "/" + n; };
  for (int i = 0; i < 4; ++i) std::fclose(std::fopen(path(names[i]).c_str(), "wb"));
  p = pif::platform::probe_pack_folder(dir);
  PIF_EXPECT_EQ(p.opened && p.data && !p.stamp, true);
  PIF_EXPECT_EQ(p.files, 4);
  PIF_EXPECT_EQ(p.maps, 2);
  std::fclose(std::fopen(path(names[4]).c_str(), "wb"));
  PIF_EXPECT_EQ(pif::platform::probe_pack_folder(dir).stamp, true);
  for (const char* n : names) std::remove(path(n).c_str());
  std::remove(dir);
}
