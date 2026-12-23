// Game files made to break the converter (docs/PC_CONVERTER_SECURITY.md): each
// has to be refused, or converted to something harmless, without a crash, a
// huge allocation or a hang. tools/fuzz finds new ones; each bug gets a case here.
#include <zlib.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "convert/font_export.h"
#include "convert/game.h"
#include "convert/game_files.h"
#include "convert/limits.h"
#include "convert/marshal.h"
#include "convert/marshal_scan.h"
#include "convert/png.h"
#include "convert/ruby_literal.h"
#include "convert/script_compiler.h"
#include "test.h"

using namespace pif::convert;

namespace {
using Blob = std::vector<uint8_t>;

void be16(Blob* b, uint32_t v) { b->push_back(static_cast<uint8_t>(v >> 8)), b->push_back(static_cast<uint8_t>(v)); }
void be32(Blob* b, uint32_t v) { be16(b, v >> 16), be16(b, v & 0xFFFF); }
void le16(Blob* b, uint32_t v) { b->push_back(static_cast<uint8_t>(v)), b->push_back(static_cast<uint8_t>(v >> 8)); }
void le32(Blob* b, uint32_t v) { le16(b, v & 0xFFFF), le16(b, v >> 16); }
void text(Blob* b, const std::string& s) { b->insert(b->end(), s.begin(), s.end()); }

void chunk(Blob* png, const char* type, const Blob& body) {
  be32(png, static_cast<uint32_t>(body.size()));
  const size_t at = png->size();
  text(png, std::string(type, 4));
  png->insert(png->end(), body.begin(), body.end());
  be32(png, static_cast<uint32_t>(crc32(0, png->data() + at, static_cast<uInt>(png->size() - at))));
}

Blob png(uint32_t w, uint32_t h, int depth, int colour, const Blob& palette, size_t raw_size) {
  Blob b = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  Blob head;
  be32(&head, w), be32(&head, h);
  for (int v : {depth, colour, 0, 0, 0}) head.push_back(static_cast<uint8_t>(v));
  chunk(&b, "IHDR", head);
  if (!palette.empty()) chunk(&b, "PLTE", palette);
  const Blob raw(raw_size, 0);
  uLongf n = compressBound(static_cast<uLong>(raw.size()));
  Blob data(n);
  compress(data.data(), &n, raw.data(), static_cast<uLong>(raw.size()));
  data.resize(n);
  chunk(&b, "IDAT", data);
  chunk(&b, "IEND", {});
  return b;
}

bool decodes(const Blob& b) {
  Image img;
  std::string err;
  return decode_png(b.data(), b.size(), &img, &err);
}

struct Member {
  std::string name;
  uint32_t method, packed, unpacked;  // as claimed; the data is 4 bytes
};

// A zip whose directory says what `members` say.
bool reads(const std::vector<Member>& members, const std::string& want, uint32_t claimed_dir = 0) {
  Blob z, dir;
  for (const Member& m : members) {
    const uint32_t at = static_cast<uint32_t>(z.size());
    for (Blob* b : {&z, &dir}) {
      le32(b, b == &z ? 0x04034b50 : 0x02014b50);
      if (b == &dir) le16(b, 20);
      le16(b, 20), le16(b, 0), le16(b, m.method), le32(b, 0), le32(b, 0), le32(b, m.packed), le32(b, m.unpacked);
      le16(b, static_cast<uint32_t>(m.name.size())), le16(b, 0);
      if (b == &dir) le16(b, 0), le16(b, 0), le16(b, 0), le32(b, 0), le32(b, at);
      text(b, m.name);
    }
    text(&z, "abcd");
  }
  const uint32_t start = static_cast<uint32_t>(z.size()), n = static_cast<uint32_t>(members.size());
  z.insert(z.end(), dir.begin(), dir.end());
  le32(&z, 0x06054b50), le32(&z, 0), le16(&z, n), le16(&z, n);
  le32(&z, claimed_dir ? claimed_dir : static_cast<uint32_t>(dir.size())), le32(&z, start), le16(&z, 0);
  const char* path = "build/host/test_hostile.zip";
  std::FILE* f = std::fopen(path, "wb");
  if (!f) return true;
  std::fwrite(z.data(), 1, z.size(), f);
  std::fclose(f);
  GameFiles g;
  Blob out;
  return g.add_zip(path) && g.read(want, out);
}

bool parses(const Blob& b) {
  Marshal m;
  if (!m.parse(b.data(), b.size())) return false;
  (void)to_s(m, m.root());
  return true;
}

std::string repeat(const std::string& s, size_t n) {
  std::string o;
  for (size_t i = 0; i < n; ++i) o += s;
  return o;
}

bool compiles(const std::string& src) {
  Assembler a;
  ScriptCompiler sc(a, [](const std::string&) -> const RValue* { return nullptr; });
  Blob blob;
  std::string err;
  return sc.statements(src) && a.finish(&blob, &err);
}
}  // namespace

PIF_TEST(convert_hostile_png) {
  PIF_EXPECT_EQ(decodes(png(2, 2, 8, 6, {}, 18)), true);  // the maker of these files works
  // 16-bit palette indexes don't exist, and once read past the palette.
  PIF_EXPECT_EQ(decodes(png(2, 2, 16, 3, {1, 2, 3}, 10)), false);
  PIF_EXPECT_EQ(decodes(png(2, 2, 4, 6, {}, 6)), false);
  PIF_EXPECT_EQ(decodes(png(0, 2, 8, 6, {}, 2)), false);
  PIF_EXPECT_EQ(decodes(png(0x7FFFFFFF, 0x7FFFFFFF, 8, 6, {}, 100)), false);
  PIF_EXPECT_EQ(decodes(png(0x80000001, 1, 8, 6, {}, 100)), false);
  PIF_EXPECT_EQ(decodes(png(64, 64, 8, 6, {}, 100)), false);  // too little data
  Blob cut = png(2, 2, 8, 6, {}, 18);
  while (!cut.empty()) {
    cut.pop_back();
    (void)decodes(cut);
  }
}

PIF_TEST(convert_images_dont_reach_outside_themselves) {
  Image a(8, 8), big(16, 16);
  a.blit(big, 0, 0), a.blit(big, -4, -4), a.blit(Image(4, 4), 6, 6), a.blit(Image(4, 4), 2147483647, 0);
  const Image c = a.crop(2147483600, 2147483600, 16, 16);
  PIF_EXPECT_EQ(c.w, 16);
  PIF_EXPECT_EQ(c.rgba.size(), size_t{16 * 16 * 4});
  PIF_EXPECT_EQ(a.crop(-2147483647, 4, 16, 16).h, 16);
}

PIF_TEST(convert_hostile_zip) {
  const std::string map = "Data/MapInfos.rxdata";
  PIF_EXPECT_EQ(reads({{map, 0, 4, 4}}, map), false);  // right sizes, wrong checksum
  PIF_EXPECT_EQ(reads({{map, 0, 0xFFFFFFFE, 0xFFFFFFFE}}, map), false);
  PIF_EXPECT_EQ(reads({{map, 8, 4, 0xFFFFFFFE}}, map), false);  // 4 GB out of 4 bytes
  PIF_EXPECT_EQ(reads({{map, 8, 0xFFFFFFFE, 16}}, map), false);
  PIF_EXPECT_EQ(reads({{map, 99, 4, 4}}, map), false);
  PIF_EXPECT_EQ(reads({{map, 0, 4, 4}}, map, 0xFFFFFFF0), false);
  PIF_EXPECT_EQ(reads({{map, 0, 4, 4}, {std::string("Data/x\0y", 8), 0, 4, 4}}, "Data/x"), false);
}

PIF_TEST(convert_hostile_marshal) {
  auto file = [](const std::string& body) {
    Blob b = {4, 8};
    text(&b, body);
    return b;
  };
  PIF_EXPECT_EQ(parses(file(repeat("[\x06", 500) + "0")), true);
  // Nesting costs stack: arrays, and symbols wrapped in links to encodings.
  PIF_EXPECT_EQ(parses(file(repeat("[\x06", 200000) + "0")), false);
  PIF_EXPECT_EQ(parses(file("o" + repeat("I", 200000) + "0")), false);
  PIF_EXPECT_EQ(parses(file(repeat("I", 200000))), false);
  PIF_EXPECT_EQ(parses(file("[\x04\xFF\xFF\xFF\x7F")), false);   // two billion entries
  PIF_EXPECT_EQ(parses(file("\"\x04\xFF\xFF\xFF\x7F" "a")), false);  // a string longer than the file
  PIF_EXPECT_EQ(parses(file("\"\xFF" "a")), false);                 // and one of negative length
  PIF_EXPECT_EQ(parses(file("@\x20")), false);                      // a link to nothing
  PIF_EXPECT_EQ(parses(file(";\x20")), false);
  // An array that holds itself, turned into text.
  PIF_EXPECT_EQ(parses(file(std::string("[\x07@\0@\0", 6))), true);
}

PIF_TEST(convert_hostile_marshal_read_in_place) {
  auto opens = [](const std::string& body) {
    Blob b = {4, 8};
    text(&b, body);
    return MarshalScan().open(b.data(), b.size());
  };
  PIF_EXPECT_EQ(opens(repeat("[\x06", 200000) + "0"), false);
  PIF_EXPECT_EQ(opens(repeat("I", 200000)), false);
  PIF_EXPECT_EQ(opens("[\x04\xFF\xFF\xFF\x7F"), false);
  PIF_EXPECT_EQ(opens("\"\x04\xFF\xFF\xFF\x7F" "a"), false);
  PIF_EXPECT_EQ(opens("\"\xFF" "a"), false);
  PIF_EXPECT_EQ(opens(";\x20"), false);
  // Links: to nothing, to itself, and a good one.
  for (const std::string& body : {std::string("[\x06@\x20"), std::string("[\x06@\0", 4), std::string("[\x07\"\x06" "a@\x06")}) {
    Blob b = {4, 8};
    text(&b, body);
    MarshalScan m;
    if (!m.open(b.data(), b.size())) continue;
    for (MarshalScan::Ref r : m.items(m.root())) (void)m.text(r), (void)m.items(r), (void)m.integer(r);
  }
}

PIF_TEST(convert_hostile_scripts) {
  auto constant = [](const std::string& value) {
    bool found = false;
    RValue v;
    return ruby::constant("X = " + value + "\n", "X", &found, &v) && found;
  };
  PIF_EXPECT_EQ(constant(repeat("[", 50) + repeat("]", 50)), true);
  PIF_EXPECT_EQ(constant(repeat("[", 100000) + repeat("]", 100000)), false);
  PIF_EXPECT_EQ(constant(repeat("{1=>", 100000) + "1" + repeat("}", 100000)), false);
  PIF_EXPECT_EQ(constant(repeat("\"#{", 100000)), false);
  (void)constant("\"" + repeat("\\", 9));  // no end quote
  PIF_EXPECT_EQ(compiles("pbSet(1, " + repeat("(", 30) + "1" + repeat(")", 30) + ")"), true);
  PIF_EXPECT_EQ(compiles("pbSet(1, " + repeat("(", 1000) + "1" + repeat(")", 1000) + ")"), false);
  PIF_EXPECT_EQ(compiles("pbSet(1, " + repeat("!", 3000) + "1)"), false);
  PIF_EXPECT_EQ(compiles("pbSet(1, \"" + std::string(100000, 'a') + "\")"), false);
}

PIF_TEST(convert_hostile_font) {
  // One table of each kind, and a single glyph with `ends` as its contours.
  auto font = [](const std::vector<uint32_t>& ends, uint32_t table_length) {
    Blob glyf;
    be16(&glyf, static_cast<uint32_t>(ends.size()));
    for (int i = 0; i < 4; ++i) be16(&glyf, 0);
    for (uint32_t e : ends) be16(&glyf, e);
    be16(&glyf, 0);
    glyf.resize(glyf.size() + 4096, 0x31);
    Blob head(54, 0), hhea(36, 0), maxp(6, 0), hmtx(4, 0), loca, cmap(4, 0);
    head[18] = 8, head[51] = 1, hhea[35] = 1, maxp[5] = 1;
    be32(&loca, 0), be32(&loca, static_cast<uint32_t>(glyf.size()));
    const std::vector<std::pair<const char*, const Blob*>> tables = {{"head", &head}, {"hhea", &hhea}, {"maxp", &maxp}, {"hmtx", &hmtx},
                                                                      {"loca", &loca}, {"glyf", &glyf}, {"cmap", &cmap}};
    Blob b, body;
    be32(&b, 0x10000), be16(&b, static_cast<uint32_t>(tables.size())), be16(&b, 0), be32(&b, 0);
    for (const auto& t : tables) {
      text(&b, t.first);
      be32(&b, 0), be32(&b, static_cast<uint32_t>(12 + 16 * tables.size() + body.size()));
      be32(&b, table_length ? table_length : static_cast<uint32_t>(t.second->size()));
      body.insert(body.end(), t.second->begin(), t.second->end());
    }
    b.insert(b.end(), body.begin(), body.end());
    return b;
  };
  Blob out;
  PIF_EXPECT_EQ(FontExport::font_record(font({3}, 0), 13, &out), true);
  // Contours that go backwards used the same 65,536 points thousands of times (16 GB).
  std::vector<uint32_t> zigzag;
  for (int i = 0; i < 20000; ++i) zigzag.push_back(i % 2 ? 65535 : 0);
  (void)FontExport::font_record(font(zigzag, 0), 13, &out);
  PIF_EXPECT_EQ(FontExport::font_record(font({3}, 0xFFFFFFF0), 13, &out), false);
}
