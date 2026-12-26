#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "core/crc32.h"
#include "core/serial.h"
#include "test.h"
#include "world/save.h"

using pif::world::GameState;
using pif::world::SaveError;
using pif::world::SaveSpot;
using pif::world::Weather;

namespace {
uint8_t g_buf[pif::world::kSaveMaxBytes];
GameState g_a, g_b;

void fill(GameState& gs) {
  std::strcpy(gs.player_name, "Alex");
  gs.money = 1234;
  gs.badges = 1;
  gs.has_pokedex = true;
  gs.set_switch(5, true);
  gs.set_switch(4000, true);
  gs.set_variable(12, -7);
  gs.set_variable_str(13, "Blue");
  gs.set_self_switch(42, 3, 1, true);
  gs.set_event_time(78, 2, 1700000000);
  gs.partner.type = 0x1234567;
  std::strcpy(gs.partner.name, "Erika");
  gs.partner.version = 1;
  pif::mon::Pokemon ally;
  ally.body = 45;
  ally.level = 33;
  gs.partner.party.add(ally);
  gs.set_registered(0xABCD, true);
  gs.store_item(0x77, 12);
  gs.box_papers[3] = 84;
  gs.win_wallpaper(83);
  gs.follower_count = 1;
  gs.followers[0] = {431, 38, 0x77, 3, 0x1234, 16, 24, 8, 446, -1, 12};
  gs.add_item(0xABCD, 5);
  gs.add_item(0x1234, 1);
  gs.set_dex_seen(16);
  gs.set_dex_owned(19);
  gs.set_dex_seen(16 * 501 + 19);
  pif::mon::Pokemon p;
  p.body = 4;
  p.level = 9;
  p.moves[0] = 33;
  p.pp[0] = 30;
  p.hp = 21;
  p.stats[0] = 28;
  p.status = pif::mon::Status::Poison;
  std::strcpy(p.nickname, "Spark");
  gs.party.add(p);
  gs.party.mons[0].memo.received = 1800000000;
  gs.party.mons[0].memo.method = pif::mon::Memo::Egg;
  gs.party.mons[0].memo.hatched_map = 78;
  gs.party.mons[0].memo.hatched = 1800000100;
  gs.party.mons[0].hat = {0x1234, -32, 60, true, false};
  p.body = 19;
  p.nickname[0] = 0;
  gs.pc[37] = p;
  gs.center_map = 42;
  gs.center_x = 7;
  gs.play_seconds = 3600;
}
}  // namespace

PIF_TEST(serial_round_trip_and_bounds) {
  uint8_t b[16];
  pif::ByteWriter w(b, sizeof b);
  w.u8(1);
  w.u16(0x1234);
  w.i32(-5);
  w.i64(-9);
  PIF_EXPECT_EQ(w.ok(), true);
  w.u32(1);  // does not fit
  PIF_EXPECT_EQ(w.ok(), false);
  pif::ByteReader r(b, 15);
  PIF_EXPECT_EQ(r.u8(), 1u);
  PIF_EXPECT_EQ(r.u16(), 0x1234u);
  PIF_EXPECT_EQ(r.i32(), -5);
  PIF_EXPECT_EQ(r.i64(), -9);
  PIF_EXPECT_EQ(r.ok(), true);
  r.u8();
  PIF_EXPECT_EQ(r.ok(), false);
}

// Saves from before hats kept clothes as "OUTF": u8 worn, u8 owned bits.
PIF_TEST(save_reads_the_old_outfit_section) {
  g_a = GameState{};
  fill(g_a);
  const size_t n = pif::world::encode_save(g_a, SaveSpot{78, 10, 20, 8, "Route 1"}, g_buf, sizeof g_buf);
  size_t at = 16;
  while (at + 8 < n && std::memcmp(g_buf + at, "OUT3", 4) != 0) ++at;
  PIF_EXPECT_EQ(at + 8 < n, true);
  std::memcpy(g_buf + at, "OUTF", 4);
  g_buf[at + 8] = 2;  // wearing the pajamas
  g_buf[at + 9] = 6;  // owns leaf's clothes and the pajamas
  const uint32_t crc = pif::crc32(g_buf + 16, n - 16);
  for (int i = 0; i < 4; ++i) g_buf[12 + i] = static_cast<uint8_t>(crc >> (8 * i));
  SaveSpot got;
  g_b = GameState{};
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &got)), 0);
  PIF_EXPECT_EQ(g_b.clothes, pif::symbol_hash("pikajamas"));
  PIF_EXPECT_EQ(g_b.has_outfit(pif::symbol_hash("leaf")), true);
  PIF_EXPECT_EQ(g_b.has_outfit(pif::symbol_hash("red")), false);
  // The default hat, which used to be drawn with the default clothes only.
  PIF_EXPECT_EQ(g_b.has_outfit(g_b.gender_clothes() ^ GameState::kHatBit) && !g_b.hat, true);
}

PIF_TEST(save_round_trip_keeps_state) {
  g_a = GameState{};
  fill(g_a);
  g_a.clothes = pif::symbol_hash("pikajamas");
  g_a.hat = 77;
  g_a.hat2 = 78;
  g_a.hair = 79;
  g_a.hair_version = 2;
  g_a.skin = 6;
  g_a.hair_dye = 350;
  g_a.favorite = {5, 6, 7};
  g_a.set_dye(77 ^ GameState::kHatBit, -10);
  g_a.gallery.art[0][0] = 6;
  g_a.gallery.art[5][1] = 450;
  g_a.gallery.flags[3] = 81;
  g_a.add_card(0x1234);
  g_a.card = 0x1234;
  g_a.add_outfit(77 ^ GameState::kHatBit);
  const char* kLong = "A text variable longer than the forty-seven characters old saves had room for";
  g_a.set_variable_str(300, kLong);
  g_a.daycare[1].mon.body = 25;
  g_a.daycare[1].mon.shiny = pif::mon::kShiny | pif::mon::kShinyHead;
  g_a.daycare[1].mon.sprite = 28;
  pif::mon::add_learned_move(&g_a.daycare[1].mon, 33);
  pif::mon::add_learned_move(&g_a.daycare[1].mon, 45);
  g_a.flash_used = true;
  g_a.town_x = 37;
  g_a.town_y = 7;
  g_a.quests[g_a.quest_count++] = {77, true};
  g_a.quest_rewards = 5;
  g_a.repel = 250;
  g_a.surfing = g_a.white_flute = true;
  g_a.surf_shape = 9;
  g_a.diving = true;
  g_a.door_mons[2].body = 87;
  g_a.door_mons[2].head = 87;
  g_a.door_mons[2].level = 40;
  g_a.coins = 4321;
  g_a.safari_map = 473;
  g_a.safari_balls = 12;
  g_a.safari_steps = 345;
  g_a.escape_map = 49;
  g_a.escape_y = -1;
  g_a.kept.body = 41;
  g_a.kept.head = 252;
  g_a.daycare[1].mon.level = 12;
  g_a.daycare[1].start_level = 9;
  g_a.daycare[1].mon.egg_steps = 4097;
  g_a.daycare[1].mon.hidden_power = 18;
  g_a.daycare_egg = true;
  g_a.daycare_steps = 200;
  g_a.weather = Weather::Storm;
  g_a.weather_power = 4;
  g_a.roamed_already = true;
  g_a.roamers[1].map = 288;
  g_a.roamers[1].state = GameState::RoamerState::Met;
  g_a.roamers[1].mon.body = 245;
  g_a.roamers[1].mon.hp = 71;
  g_a.roamers[4].state = GameState::RoamerState::Gone;
  g_a.hidden_map_steps = 1499;
  g_a.visited[78 >> 3] = 1 << (78 & 7);
  pif::world::Pictures::Place at;
  at.x = -288;
  at.opacity = 85;
  g_a.pictures.show(2, 0xABCDEF01u, at);
  SaveSpot spot{78, 10, 20, 8, "Route 1"};
  const size_t n = pif::world::encode_save(g_a, spot, g_buf, sizeof g_buf);
  PIF_EXPECT_EQ(n > 0 && n < 8 * 1024, true);  // sparse sections keep it small
  g_b = GameState{};
  SaveSpot got;
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &got)), 0);
  PIF_EXPECT_EQ(g_b.partner.type == 0x1234567 && g_b.partner.version == 1 && !std::strcmp(g_b.partner.name, "Erika"), true);
  PIF_EXPECT_EQ(g_b.partner.party.count == 1 && g_b.partner.party.mons[0].body == 45 && g_b.partner.party.mons[0].level == 33, true);
  {
    const pif::mon::Pokemon& m = g_b.party.mons[0];
    PIF_EXPECT_EQ(m.memo.received == 1800000000 && m.memo.method == pif::mon::Memo::Egg && m.memo.hatched_map == 78 &&
                      m.memo.hatched == 1800000100 && !m.memo.day_care, true);
    PIF_EXPECT_EQ(m.hat == g_a.party.mons[0].hat, true);
    int hats = 0;
    g_b.each_place([&](int, const pif::mon::Pokemon& p) { hats += p.hat.id != 0; });
    PIF_EXPECT_EQ(hats, 1);
  }
  PIF_EXPECT_EQ(g_b.stored_count == 2 && g_b.stored_quantity(0x77) == 12 && g_b.stored_quantity(pif::symbol_hash("POTION")) == 1, true);
  PIF_EXPECT_EQ(g_b.wallpaper(3) == 83 && g_b.wallpaper(17) == 1 && g_b.has_wallpaper(83) && !g_b.has_wallpaper(82), true);
  PIF_EXPECT_EQ(g_b.is_registered(0xABCD) && g_b.registered_count == 1, true);
  PIF_EXPECT_EQ(g_b.follower_count == 1 && g_b.followers[0].map == 431 && g_b.followers[0].event == 38 && g_b.followers[0].x == -1 &&
                    g_b.followers[0].y == 12 && g_b.followers[0].dir == 8 && g_b.followers[0].picture == 0x1234,
                true);
  PIF_EXPECT_EQ(g_b.gallery.art[0][0] == 6 && g_b.gallery.art[5][1] == 450 && g_b.gallery.flags[3] == 81, true);
  PIF_EXPECT_EQ(g_b.card == 0x1234 && g_b.card_count == 2, true);
  PIF_EXPECT_EQ(g_b.safari_map == 473 && g_b.safari_balls == 12 && g_b.safari_steps == 345, true);
  PIF_EXPECT_EQ(std::strcmp(g_b.player_name, "Alex"), 0);
  PIF_EXPECT_EQ(g_b.diving, true);
  PIF_EXPECT_EQ(g_b.door_mons[0].exists(), false);
  PIF_EXPECT_EQ(g_b.door_mons[2].body == 87 && g_b.door_mons[2].level == 40, true);
  PIF_EXPECT_EQ(g_b.money, 1234);
  PIF_EXPECT_EQ(g_b.coins, 4321);
  PIF_EXPECT_EQ(g_b.badges, 1);
  PIF_EXPECT_EQ(g_b.has_pokedex, true);
  PIF_EXPECT_EQ(g_b.switch_on(5), true);
  PIF_EXPECT_EQ(g_b.switch_on(4000), true);
  PIF_EXPECT_EQ(g_b.switch_on(6), false);
  PIF_EXPECT_EQ(g_b.variable(12), -7);
  PIF_EXPECT_EQ(std::strcmp(g_b.variable_str(13), "Blue"), 0);
  PIF_EXPECT_EQ(g_b.self_switch(42, 3, 1), true);
  PIF_EXPECT_EQ(g_b.self_switch(42, 3, 0), false);
  int64_t t = 0;
  PIF_EXPECT_EQ(g_b.event_time(78, 2, &t), true);
  PIF_EXPECT_EQ(t, 1700000000);
  PIF_EXPECT_EQ(g_b.item_quantity(0xABCD), 5);
  PIF_EXPECT_EQ(g_b.item_quantity(0x1234), 1);
  PIF_EXPECT_EQ(g_b.dex_seen(16), true);
  PIF_EXPECT_EQ(g_b.dex_seen(16 * 501 + 19), true);
  PIF_EXPECT_EQ(g_b.dex_owned(19), true);
  PIF_EXPECT_EQ(g_b.dex_owned_count(), 1);
  PIF_EXPECT_EQ(g_b.party.count, 1);
  PIF_EXPECT_EQ(g_b.party.mons[0].body, 4);
  PIF_EXPECT_EQ(g_b.party.mons[0].hp, 21);
  PIF_EXPECT_EQ(static_cast<int>(g_b.party.mons[0].status), static_cast<int>(pif::mon::Status::Poison));
  PIF_EXPECT_EQ(std::strcmp(g_b.party.mons[0].nickname, "Spark"), 0);
  PIF_EXPECT_EQ(g_b.pc[37].body, 19);
  PIF_EXPECT_EQ(g_b.pc_count(), 1);
  PIF_EXPECT_EQ(g_b.center_map, 42);
  PIF_EXPECT_EQ(g_b.play_seconds, 3600u);
  PIF_EXPECT_EQ(g_b.clothes, pif::symbol_hash("pikajamas"));
  PIF_EXPECT_EQ(g_b.hat, 77u);
  PIF_EXPECT_EQ(g_b.look() == g_a.look() && g_b.look().hat_dye == 350 && g_b.look().hair == 79 && g_b.skin == 6 && g_b.favorite == g_a.favorite, true);
  PIF_EXPECT_EQ(std::strcmp(g_b.variable_str(300), kLong), 0);
  PIF_EXPECT_EQ(g_b.daycare[0].mon.exists(), false);
  PIF_EXPECT_EQ(g_b.daycare[1].mon.level, 12);
  PIF_EXPECT_EQ(int(g_b.daycare[1].mon.sprite), 28);
  PIF_EXPECT_EQ(int(g_b.daycare[1].mon.learned_n), 2);
  PIF_EXPECT_EQ(int(g_b.daycare[1].mon.learned[1]), 45);
  PIF_EXPECT_EQ(g_b.moves_kept, true);
  PIF_EXPECT_EQ(int(g_b.daycare[1].mon.shiny), int(pif::mon::kShiny | pif::mon::kShinyHead));
  PIF_EXPECT_EQ(g_b.weather == Weather::Storm && g_b.weather_power == 4 && g_b.roamed_already, true);
  PIF_EXPECT_EQ(g_b.roamers[1].map == 288 && g_b.roamers[1].mon.hp == 71 && g_b.roamers[1].mon.body == 245, true);
  PIF_EXPECT_EQ(g_b.hidden_map_steps, 1499);
  PIF_EXPECT_EQ(g_b.been_to(78), true);
  PIF_EXPECT_EQ(g_b.been_to(79), false);
  PIF_EXPECT_EQ(g_b.pictures.at(0).name, 0xABCDEF01u);
  PIF_EXPECT_EQ(static_cast<int>(g_b.pictures.at(0).x), -288);
  PIF_EXPECT_EQ(static_cast<int>(g_b.pictures.at(0).opacity), 85);
  PIF_EXPECT_EQ(static_cast<int>(g_b.pictures.at(1).number), 0);
  PIF_EXPECT_EQ(g_b.roamers[4].state == GameState::RoamerState::Gone, true);
  PIF_EXPECT_EQ(g_b.flash_used, true);
  PIF_EXPECT_EQ(g_b.town_x, 37);
  PIF_EXPECT_EQ(g_b.town_y, 7);
  PIF_EXPECT_EQ(g_b.quest_count, 1);
  PIF_EXPECT_EQ(g_b.quests[0].id, 77u);
  PIF_EXPECT_EQ(g_b.quests[0].done, true);
  PIF_EXPECT_EQ(g_b.quest_rewards, 5);
  PIF_EXPECT_EQ(g_b.repel, 250);
  PIF_EXPECT_EQ(g_b.surfing && g_b.white_flute && !g_b.bicycle && !g_b.black_flute && !g_b.strength_used, true);
  PIF_EXPECT_EQ(g_b.surf_shape, 9);
  PIF_EXPECT_EQ(g_b.escape_map, 49);
  PIF_EXPECT_EQ(g_b.escape_y, -1);
  PIF_EXPECT_EQ(g_b.kept.head, 252);
  PIF_EXPECT_EQ(g_b.daycare[1].start_level, 9);
  PIF_EXPECT_EQ(g_b.has_outfit(77 ^ GameState::kHatBit), true);
  PIF_EXPECT_EQ(got.map_id, 78);
  PIF_EXPECT_EQ(got.y, 20);
  PIF_EXPECT_EQ(got.dir, 8);
  PIF_EXPECT_EQ(std::strcmp(got.map_name, "Route 1"), 0);
  // Encoding again gives the same bytes (self switches re-hash identically).
  static uint8_t again[pif::world::kSaveMaxBytes];
  PIF_EXPECT_EQ(pif::world::encode_save(g_b, got, again, sizeof again), n);
  PIF_EXPECT_EQ(std::memcmp(again, g_buf, n), 0);
}

// All 40 boxes full of the longest records there are, with every box named.
PIF_TEST(full_pc_and_box_names_fit_the_save) {
  g_a = GameState{};
  fill(g_a);
  pif::mon::Pokemon p = g_a.party.mons[0];
  p.head = 7;
  p.sprite = 3;
  p.egg_steps = 9;
  p.learned_n = 0;
  for (int i = 0; i < pif::mon::kMaxLearned; ++i) pif::mon::add_learned_move(&p, static_cast<uint16_t>(600 + i));
  std::snprintf(p.nickname, sizeof p.nickname, "%s", "ABCDEFGHIJKLMNOPQRSTUVW");
  for (pif::mon::Pokemon& slot : g_a.pc) slot = p;
  g_a.pc[1199].level = 88;
  for (auto& name : g_a.box_names) std::snprintf(name, sizeof name, "%s", "Twenty letters long!");
  g_a.current_box = 39;
  // Every fusion in the Pok\xC3\xA9dex as well.
  for (uint32_t i = 1; i < 20000; ++i) g_a.set_dex_seen(i), g_a.set_dex_owned(i);
  const size_t n = pif::world::encode_save(g_a, SaveSpot{1, 2, 3, 4, "x"}, g_buf, sizeof g_buf);
  PIF_EXPECT_EQ(n > 0, true);
  SaveSpot got;
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &got)), static_cast<int>(SaveError::None));
  PIF_EXPECT_EQ(g_b.pc_count(), 1200);
  PIF_EXPECT_EQ(int(g_b.pc[1199].level), 88);
  PIF_EXPECT_EQ(int(g_b.pc[1199].learned[31]), 631);
  PIF_EXPECT_EQ(std::strcmp(g_b.box_names[39], "Twenty letters long!"), 0);
  PIF_EXPECT_EQ(int(g_b.current_box), 39);
}

// Pinkan Island: the party and the Bag stay behind, also across a save.
PIF_TEST(battle_challenge_and_streaks_are_saved) {
  g_a = GameState{};
  fill(g_a);
  GameState::Frontier& f = g_a.frontier;
  f.records[7] = {7, 9, 300};
  f.in_progress = f.resting = true;
  f.kind = 5;
  f.battle = 3;
  f.wins = 16;
  f.swaps = 4;
  f.trainers[6] = 299;
  f.map = 734;
  f.x = 13;
  f.y = 6;
  f.own = g_a.party;
  f.foe.add(g_a.party.mons[0]);
  f.last_foe.add(g_a.party.mons[0]);
  f.last_foe.mons[0].level = 77;
  const size_t n = pif::world::encode_save(g_a, SaveSpot{734, 13, 6, 8, "Battle Factory"}, g_buf, sizeof g_buf);
  SaveSpot got;
  g_b = GameState{};
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &got)), 0);
  const GameState::Frontier& b = g_b.frontier;
  PIF_EXPECT_EQ(b.records[7].current == 7 && b.records[7].previous == 9 && b.records[7].best == 300, true);
  PIF_EXPECT_EQ(b.in_progress && b.resting && b.factory() && b.open_level(), true);
  PIF_EXPECT_EQ(b.battle == 3 && b.wins == 16 && b.swaps == 4 && b.trainers[6] == 299, true);
  PIF_EXPECT_EQ(b.map == 734 && b.x == 13 && b.y == 6, true);
  PIF_EXPECT_EQ(b.own.count, g_a.party.count);
  PIF_EXPECT_EQ(b.foe.count == 1 && b.last_foe.count == 1 && b.last_foe.mons[0].level == 77, true);
}

PIF_TEST(difficulty_and_challenge_options_are_saved) {
  using GS = GameState;
  g_a = GameState{};
  fill(g_a);
  g_a.set_difficulty(GS::kHard);
  g_a.lowest_difficulty = GS::kEasy;
  g_a.new_game_plus = true;
  g_a.modes.reseed(77);
  g_a.challenge.level_caps = g_a.challenge.no_reviving = g_a.challenge.no_heals_field = true;
  g_a.set_switch(GS::kSwitchAutosave, true);
  g_a.set_variable(GS::kVarAutosaveSteps, 200);
  size_t n = pif::world::encode_save(g_a, SaveSpot{1, 1, 1, 2, "x"}, g_buf, sizeof g_buf);
  SaveSpot got;
  g_b = GameState{};
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &got)), 0);
  PIF_EXPECT_EQ(int(g_b.difficulty()), int(GS::kHard));
  PIF_EXPECT_EQ(std::strcmp(g_b.shown_difficulty(), "Easy"), 0);  // the lowest ever played on
  PIF_EXPECT_EQ(g_b.new_game_plus, true);
  for (int i = 0; i < pif::world::Modes::kSeeds; ++i) PIF_EXPECT_EQ(g_b.modes.seed[i], g_a.modes.seed[i]);
  const GS::Challenge& c = g_b.challenge;
  PIF_EXPECT_EQ(c.level_caps && c.no_reviving && c.no_heals_field, true);
  PIF_EXPECT_EQ(c.set_style || c.no_heals_battle, false);
  PIF_EXPECT_EQ(g_b.autosave_on(), true);
  PIF_EXPECT_EQ(g_b.variable(GS::kVarAutosaveSteps), 200);
}

PIF_TEST(trip_keeps_party_and_bag_across_a_save) {
  g_a = GameState{};
  fill(g_a);
  g_a.door_mons[GameState::kEusineDoor].body = 25;
  g_a.door_mons[GameState::kEusineDoor].level = 33;
  g_a.set_self_switch(51, 7, 2, true);
  g_a.keep_party();
  g_a.keep_bag();
  PIF_EXPECT_EQ(g_a.on_trip() && g_a.party.count == 0 && g_a.bag_count() == 0, true);
  g_a.add_item(0x77, 3);  // found on the island
  g_a.party.mons[0].body = 209;
  g_a.party.mons[0].gender = 2;
  g_a.party.mons[0].hidden_power = 12;  // shares the gender's byte
  g_a.party.count = 1;
  g_a.keep_party();  // a second call never replaces the real party
  const size_t n = pif::world::encode_save(g_a, SaveSpot{51, 1, 2, 2, "Pinkan Island"}, g_buf, sizeof g_buf);
  g_b = GameState{};
  SaveSpot got;
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &got)), 0);
  PIF_EXPECT_EQ(g_b.on_trip() && g_b.party.count == 1 && g_b.party.mons[0].body == 209, true);
  PIF_EXPECT_EQ(g_b.party.mons[0].gender == 2 && g_b.party.mons[0].hidden_power == 12, true);
  PIF_EXPECT_EQ(g_b.item_quantity(0x77), 3);
  PIF_EXPECT_EQ(g_b.door_mons[GameState::kEusineDoor].level, 33);
  PIF_EXPECT_EQ(g_b.return_party(), true);
  g_b.return_bag();
  PIF_EXPECT_EQ(g_b.party.count == 1 && g_b.party.mons[0].body == 4, true);
  PIF_EXPECT_EQ(g_b.item_quantity(0xABCD) == 5 && g_b.item_quantity(0x77) == 0, true);
  PIF_EXPECT_EQ(g_b.return_party(), false);
  PIF_EXPECT_EQ(g_b.self_switch(51, 7, 2), true);
  g_b.clear_self_switches(51);
  PIF_EXPECT_EQ(g_b.self_switch(51, 7, 2), false);
  PIF_EXPECT_EQ(g_b.self_switch(42, 3, 1), true);
}

PIF_TEST(save_rejects_damage_without_touching_state) {
  g_a = GameState{};
  fill(g_a);
  const size_t n = pif::world::encode_save(g_a, SaveSpot{}, g_buf, sizeof g_buf);
  g_b = GameState{};
  g_b.money = 77;
  SaveSpot s;
  g_buf[n / 2] ^= 0x40;
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &s)), static_cast<int>(SaveError::Checksum));
  g_buf[n / 2] ^= 0x40;
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n - 1, &g_b, &s)), static_cast<int>(SaveError::Short));
  g_buf[4] = 99;  // version from the future
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &s)), static_cast<int>(SaveError::Version));
  g_buf[0] = 'X';
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, n, &g_b, &s)), static_cast<int>(SaveError::Magic));
  PIF_EXPECT_EQ(g_b.money, 77);
  PIF_EXPECT_EQ(static_cast<int>(pif::world::decode_save(g_buf, 3, &g_b, &s)), static_cast<int>(SaveError::Short));
}

PIF_TEST(save_file_is_atomic_and_falls_back_to_backup) {
  char path[] = "/tmp/pif_save_test.sav";
  char other[64];
  std::remove(path);
  std::snprintf(other, sizeof other, "%s.bak", path);
  std::remove(other);
  std::snprintf(other, sizeof other, "%s.tmp", path);
  std::remove(other);

  g_a = GameState{};
  fill(g_a);
  PIF_EXPECT_EQ(pif::world::write_save_file(path, g_a, SaveSpot{42, 1, 2, 2}, g_buf, sizeof g_buf), true);
  g_a.money = 5000;
  PIF_EXPECT_EQ(pif::world::write_save_file(path, g_a, SaveSpot{78, 3, 4, 2}, g_buf, sizeof g_buf), true);

  int which = -1;
  SaveSpot s;
  g_b = GameState{};
  PIF_EXPECT_EQ(static_cast<int>(pif::world::load_save_file(path, g_buf, sizeof g_buf, &g_b, &s, &which)), 0);
  PIF_EXPECT_EQ(which, 0);
  PIF_EXPECT_EQ(g_b.money, 5000);

  // Damage the main file: the previous save (.bak) loads instead.
  FILE* f = std::fopen(path, "r+b");
  std::fseek(f, 40, SEEK_SET);
  std::fputc(0x5A, f);
  std::fclose(f);
  g_b = GameState{};
  PIF_EXPECT_EQ(static_cast<int>(pif::world::load_save_file(path, g_buf, sizeof g_buf, &g_b, &s, &which)), 0);
  PIF_EXPECT_EQ(which, 2);
  PIF_EXPECT_EQ(g_b.money, 1234);
  PIF_EXPECT_EQ(s.map_id, 42);

  // No file at all.
  PIF_EXPECT_EQ(static_cast<int>(pif::world::load_save_file("/tmp/pif_no_such.sav", g_buf, sizeof g_buf, &g_b, &s)),
                static_cast<int>(SaveError::Short));
  std::remove(path);
  std::snprintf(other, sizeof other, "%s.bak", path);
  std::remove(other);
}
