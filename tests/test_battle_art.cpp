// Battle backgrounds and what moves look like, from a game's files to the
// screen: convert/battle_export.h, battle/fx_pack.h, battle/fx_player.h. The
// game is the exporter tests' made-up one (tools/exporter/test/fixture.rb).
#include <cstdlib>
#include <string>
#include <vector>

#include "battle/fx_pack.h"
#include "battle/fx_player.h"
#include "convert/audio_export.h"
#include "convert/battle_export.h"
#include "convert/game.h"
#include "convert/game_files.h"
#include "convert/marshal_scan.h"
#include "core/swizzle.h"
#include "core/symbol.h"
#include "test.h"

using namespace pif;
using namespace pif::battle;

namespace {
constexpr FxPoint kPlaces[FxPlayer::kPlaces] = {{96, 130}, {304, 50}};

// Converts the fixture's battle art once; null without the fixture.
const FxPack* art() {
  static FxPack pack;
  static bool tried = false;
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (tried || !dir) return pack.is_open() ? &pack : nullptr;
  tried = true;
  const std::string path = std::string(dir) + "/battle.pak";
  convert::GameFiles files;
  if (!files.open_folder(std::string(dir) + "/game")) return nullptr;
  convert::Game game(files);
  convert::PackWriter w(static_cast<int>(PackKind::Battle));
  convert::BattleArtReport report;
  PIF_EXPECT_EQ(game.open() && convert::battle_pack(game, &w, &report) && w.write(path), true);
  PIF_EXPECT_EQ(report.animations, 5);  // the empty slot isn't one
  PIF_EXPECT_EQ(report.sheets, 2);      // one of them a second time in other colours
  PIF_EXPECT_EQ(report.backgrounds, 7);
  const std::vector<std::string> sounds = convert::battle_sounds(game);
  PIF_EXPECT_EQ(sounds.size() == 1 && sounds[0] == "Hit", true);
  return pack.open(path.c_str()) ? &pack : nullptr;
}

const FxSprite* of(const FxPlayer& p, int battler) {
  for (const FxSprite& s : p.sprites())
    if (s.battler == battler) return &s;
  return nullptr;
}

const FxSprite* cell(const FxPlayer& p, int pattern) {
  for (const FxSprite& s : p.sprites())
    if (s.battler < 0 && s.pattern == pattern) return &s;
  return nullptr;
}

// The picture's pixel, 0xRRGGBB.
uint32_t pixel(const FxPack& a, int id, uint32_t x, uint32_t y) {
  FxPicture p;
  if (!a.picture(id, &p)) return 0xFFFFFFFF;
  std::vector<uint8_t> t(p.bytes());
  if (!a.pixels(p, t.data())) return 0xFFFFFFFF;
  const size_t at = morton_offset(x, y, static_cast<uint32_t>(p.tex_w));
  if (p.alpha) return static_cast<uint32_t>(t[at * 4 + 3] << 16 | t[at * 4 + 2] << 8 | t[at * 4 + 1]);
  const int v = t[at * 2] | t[at * 2 + 1] << 8;
  return static_cast<uint32_t>((v >> 11) * 255 / 31 << 16 | (v >> 5 & 63) * 255 / 63 << 8 | (v & 31) * 255 / 31);
}
}  // namespace

PIF_TEST(marshal_scan_reads_in_place) {
  // [1, -300, 2.5, "hi", :sym, :sym, nil, the string again, an object]
  const std::string body = std::string("\x04\x08[\x0E" "i\x06" "i\xFE\xD4\xFE" "f\x08" "2.5" "I\"\x07" "hi\x06:\x06" "ET" ":\x08" "sym" ";\x06" "0" "@\x07" "o:\x06O\x06:\x07@ai\x0A");
  const auto* p = reinterpret_cast<const uint8_t*>(body.data());
  convert::MarshalScan m;
  PIF_EXPECT_EQ(m.open(p, body.size()), true);
  const auto v = m.items(m.root());
  PIF_EXPECT_EQ(int(v.size()), 9);
  if (v.size() != 9) return;
  PIF_EXPECT_EQ(m.integer(v[0]), 1);
  PIF_EXPECT_EQ(m.integer(v[1]), -300);
  PIF_EXPECT_EQ(m.number(v[2]) == 2.5, true);
  PIF_EXPECT_EQ(m.text(v[3]) == "hi", true);
  PIF_EXPECT_EQ(m.text(v[4]) == "sym" && m.text(v[5]) == "sym", true);
  PIF_EXPECT_EQ(m.is_nil(v[6]), true);
  PIF_EXPECT_EQ(m.integer(m.ivar(v[8], "a")), 5);
  PIF_EXPECT_EQ(m.is_nil(m.ivar(v[8], "b")), true);
  PIF_EXPECT_EQ(m.items(v[0]).empty(), true);
  for (size_t cut = 0; cut < body.size(); ++cut) PIF_EXPECT_EQ(convert::MarshalScan().open(p, cut), false);
}

PIF_TEST(battle_art_finds_each_moves_animation) {
  const FxPack* a = art();
  if (!a) return;
  bool swapped = false;
  const uint32_t tackle = symbol_hash("TACKLE"), gust = symbol_hash("GUST");
  PIF_EXPECT_EQ(a->move(tackle, false, 0, &swapped), 1);
  PIF_EXPECT_EQ(swapped, false);
  PIF_EXPECT_EQ(a->move(tackle, true, 0, &swapped), 2);  // the foe has its own
  PIF_EXPECT_EQ(swapped, true);
  PIF_EXPECT_EQ(a->move(gust, true, 0, &swapped), 3);
  PIF_EXPECT_EQ(swapped, false);
  PIF_EXPECT_EQ(a->move(gust, false, 1, &swapped), 4);  // the second hit
  PIF_EXPECT_EQ(a->move(symbol_hash("VINEWHIP"), false, 0, &swapped), 1);  // has none: Tackle's
  PIF_EXPECT_EQ(a->move(symbol_hash("NOSUCH"), false, 0, &swapped), kNoFx);
  PIF_EXPECT_EQ(a->common(symbol_hash("Burn")), 5);
  PIF_EXPECT_EQ(a->common(symbol_hash("Rain")), kNoFx);
  FxAnim none;
  PIF_EXPECT_EQ(a->load(0, &none) || a->load(6, &none) || a->load(99, &none) || a->load(-1, &none), false);
}

PIF_TEST(battle_art_cuts_sheets_at_half_size) {
  const FxPack* a = art();
  if (!a) return;
  FxAnim anim;
  PIF_EXPECT_EQ(a->load(1, &anim), true);
  std::vector<FxCut> cuts;
  const int pic = a->sheet(anim.sheet(), &cuts);
  PIF_EXPECT_EQ(int(cuts.size()), 3);
  for (const FxCut& c : cuts) {
    if (c.pattern == 0) {
      PIF_EXPECT_EQ(c.ox == 24 && c.oy == 32 && c.w == 48 && c.h == 32, true);
      PIF_EXPECT_EQ(pixel(*a, pic, c.x, c.y), 0xFF0000u);
    }
    if (c.pattern == 1) PIF_EXPECT_EQ(c.w == 96 && c.h == 96 && pixel(*a, pic, c.x + 5u, c.y + 5u) == 0x0000FF, true);
    if (c.pattern == 6) PIF_EXPECT_EQ(c.w == 10 && c.h == 10, true);
  }
  // The second hit of Gust has the sheet a third of the way round the colours.
  PIF_EXPECT_EQ(a->load(4, &anim), true);
  const int turned = a->sheet(anim.sheet(), &cuts);
  PIF_EXPECT_EQ(int(cuts.size()), 1);
  PIF_EXPECT_EQ(cuts.size() == 1 && pixel(*a, turned, cuts[0].x, cuts[0].y) != 0xFF0000, true);
  PIF_EXPECT_EQ(a->sheet(99, &cuts), -1);
}

PIF_TEST(battle_art_backdrops_by_map_ground_and_time) {
  const FxPack* a = art();
  if (!a) return;
  int back, base;
  a->backdrop(1, false, 0, 0, &back, &base);  // outdoors: the field, and no ground of that name
  PIF_EXPECT_EQ(pixel(*a, back, 9, 9) >> 8 & 0xFF, 161u);
  PIF_EXPECT_EQ(pixel(*a, base, 9, 9) >> 16, 123u);
  a->backdrop(1, false, 2, 2, &back, &base);  // at night, in grass
  PIF_EXPECT_EQ(pixel(*a, back, 9, 9) >> 8 & 0xFF, 40u);
  PIF_EXPECT_EQ(pixel(*a, base, 9, 9) >> 8 & 0xFF, 198u);
  a->backdrop(1, true, 0, 1, &back, &base);  // surfing; water looks the same in the evening
  PIF_EXPECT_EQ(pixel(*a, back, 9, 9) & 0xFF, 156u);
  PIF_EXPECT_EQ(pixel(*a, base, 9, 9) & 0xFF, 197u);
  a->backdrop(777, false, -5, 9, &back, &base);  // a map the game says nothing about
  PIF_EXPECT_EQ(pixel(*a, back, 9, 9) >> 16, 90u);
}

PIF_TEST(battle_art_plays_a_move) {
  const FxPack* a = art();
  if (!a) return;
  FxPlayer p;
  PIF_EXPECT_EQ(p.start(*a, 1, 0, 1, false, kPlaces), true);
  // Until its first step both stand there as always.
  PIF_EXPECT_EQ(p.playing() && !p.takes_part(0) && !p.takes_part(1), true);
  PIF_EXPECT_EQ(p.step(), true);
  PIF_EXPECT_EQ(p.takes_part(0) && p.takes_part(1), true);
  PIF_EXPECT_EQ(int(p.sounds().size()), 1);
  PIF_EXPECT_EQ(p.sounds()[0].key, convert::AudioExport::key("anim", "Hit"));
  PIF_EXPECT_EQ(p.sounds()[0].volume, 80);
  const FxSprite* s = of(p, 0);
  PIF_EXPECT_EQ(s && s->x == 96 && s->y == 130, true);
  s = of(p, 1);
  PIF_EXPECT_EQ(s && s->x == 304 && s->y == 50, true);
  for (int i = 0; i < FxPlayer::kTicks; ++i) {
    p.step();
    if (i < FxPlayer::kTicks - 1) PIF_EXPECT_EQ(p.sounds().empty(), true);
  }
  // The second frame: 20 PC pixels on are 10 of ours, a cry, and half way
  // between the two on the PC is half way between them here.
  PIF_EXPECT_EQ(p.sounds().size() == 1 && p.sounds()[0].key == 0 && p.cry() == 0, true);
  s = of(p, 0);
  PIF_EXPECT_EQ(s && s->x == 106 && s->y == 120, true);
  s = cell(p, 1);
  PIF_EXPECT_EQ(s && s->x == 200 && s->y == 90, true);
  for (int i = 0; i < FxPlayer::kTicks; ++i) p.step();
  s = of(p, 1);
  PIF_EXPECT_EQ(s && s->light == 0xFF0000 && s->shade == 0x002800 && (s->tint & 0xFF) == 0, true);
  for (int i = 0; i < FxPlayer::kTicks && p.playing(); ++i) p.step();
  PIF_EXPECT_EQ(p.playing() || p.takes_part(0), false);
  PIF_EXPECT_EQ(p.step(), false);
}

PIF_TEST(battle_art_plays_for_the_foe) {
  const FxPack* a = art();
  if (!a) return;
  FxPlayer p;
  PIF_EXPECT_EQ(p.start(*a, 3, 1, 0, false, kPlaces), true);  // made for our side: turned round
  p.step();
  const FxSprite* s = of(p, 1);
  PIF_EXPECT_EQ(s && s->x == 304 && s->y == 50, true);
  PIF_EXPECT_EQ(p.back().picture != kNoFx && p.back().opacity == 0, true);
  for (int i = 0; i < 4 * FxPlayer::kTicks; ++i) p.step();
  PIF_EXPECT_EQ(p.back().opacity == 200 && p.back().ox == -40, true);  // it came in and moved along
  PIF_EXPECT_EQ(p.front().picture, kNoFx);

  PIF_EXPECT_EQ(p.start(*a, 2, 1, 0, true, kPlaces), true);  // made for theirs
  p.step();
  s = of(p, 0);
  PIF_EXPECT_EQ(s && s->x == 96 && s->y == 130, true);
  // On itself: one picture, not two.
  PIF_EXPECT_EQ(p.start(*a, 5, 1, 1, false, kPlaces), true);
  p.step();
  int shown = 0;
  for (const FxSprite& f : p.sprites()) shown += f.battler == 1;
  PIF_EXPECT_EQ(shown, 1);
  s = cell(p, 6);
  PIF_EXPECT_EQ(s && s->x == 304 && s->y == 50, true);
  PIF_EXPECT_EQ(p.start(*a, 0, 0, 1, false, kPlaces) || p.playing(), false);
}
