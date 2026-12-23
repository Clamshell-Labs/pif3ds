// What the Windows converter's locked-down process may ask for
// (tools/winconvert/policy.h): everything it sends counts as hostile.
#include <string>

#include "../tools/winconvert/policy.h"
#include "test.h"

using namespace pif::winconvert;

namespace {
const std::vector<std::unordered_set<std::string>> kListed = {{"Data/Map001.rxdata", "Graphics/Tilesets/a.png"}, {}};
const std::vector<bool> kIsZip = {false, true};
Target::Kind kind(const std::string& text) { return resolve(text, kListed, kIsZip).kind; }
bool refused(const std::string& text) { return kind(text) == Target::Kind::None; }
}  // namespace

PIF_TEST(winconvert_worker_reaches_only_listed_game_files) {
  const Target t = resolve("game0/Data/Map001.rxdata", kListed, kIsZip);
  PIF_EXPECT_EQ(t.kind == Target::Kind::Game, true);
  PIF_EXPECT_EQ(t.source, size_t{0});
  PIF_EXPECT_EQ(t.name == "Data/Map001.rxdata", true);
  PIF_EXPECT_EQ(kind("zip1") == Target::Kind::Zip, true);
  for (const char* bad : {"", "game0", "game0/", "game0/Data", "game0/Data/Map002.rxdata", "game0/../secret.txt", "game0/Data/../Data/Map001.rxdata",
                          "game0/Data\\Map001.rxdata", "game0/Data/Map001.rxdata:stream", "game0/Data/Map001.rxdata ", "game1/Data/Map001.rxdata",
                          "game2/Data/Map001.rxdata", "game/Data/Map001.rxdata", "game00/Data/Map001.rxdata", "zip0", "zip2", "zip1/", "zip1x", "zip",
                          "C:\\Windows\\win.ini", "\\\\server\\share\\x", "/etc/passwd", "Data/Map001.rxdata", "GAME0/Data/Map001.rxdata"})
    PIF_EXPECT_EQ(refused(bad), true);
  PIF_EXPECT_EQ(refused(std::string("game0/Data/Map001.rxdata\0x", 26)), true);
}

PIF_TEST(winconvert_worker_writes_only_the_packs) {
  for (const char* good : {"data.pak", "map_001.pak", "map_1234.pak", "mons.pak", "dex.pak", "battle.pak", "convert.stamp", "data.pak.tmp", "mons.scratch"}) {
    PIF_EXPECT_EQ(kind(std::string("out/") + good) == Target::Kind::Out, true);
  }
  for (const char* bad : {"", ".", "..", "x.pak", "map_.pak", "map_1.pak", "map_12345.pak", "map_0a1.pak", "map_001.pak.tmp.tmp", "map_001.pak ",
                          "data.pak:x", "data.pak.exe", "sub/data.pak", "../data.pak", "..\\data.pak", "DATA.PAK", "data.pak.", ".tmp", "con", "boot.firm"})
    PIF_EXPECT_EQ(refused(std::string("out/") + bad), true);
  PIF_EXPECT_EQ(refused(std::string("out/data.pak\0", 13)), true);
  // A finished pack is only ever replaced by a whole new one.
  PIF_EXPECT_EQ(is_writable("data.pak"), false);
  PIF_EXPECT_EQ(is_writable("convert.stamp"), false);
  PIF_EXPECT_EQ(is_writable("data.pak.tmp"), true);
  PIF_EXPECT_EQ(is_writable("map_001.pak.tmp"), true);
  PIF_EXPECT_EQ(is_writable("evil.tmp"), false);
}

PIF_TEST(winconvert_text_from_the_worker_is_one_short_line) {
  PIF_EXPECT_EQ(printable("Map 1\r\n\x1b[2Jx\x7f") == "Map 1   [2Jx ", true);
  PIF_EXPECT_EQ(printable(std::string(500, 'a')).size(), size_t{303});
  // Cut between characters, never inside one.
  PIF_EXPECT_EQ(printable("ab\xC3\xA9 more", 3) == "ab...", true);
}
