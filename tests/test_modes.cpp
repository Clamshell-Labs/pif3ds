// The game modes: the randomizer's rules, Remix Mode's encounters and New
// Game+, on the exporter's synthetic fixture (five species).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/pack.h"
#include "core/symbol.h"
#include "mon/breeding.h"
#include "mon/mon_data.h"
#include "test.h"
#include "world/encounters.h"
#include "world/game_state.h"
#include "world/new_game.h"
#include "world/randomizer.h"
#include "world/script.h"

using namespace pif;
using namespace pif::world;

namespace {
struct Fixture {
  std::vector<uint8_t> bytes;
  PackView pack;
  mon::MonData mons;
  ScriptData scripts;
};
Fixture* fixture() {
  static Fixture f;
  static int state = 0;
  if (state) return state > 0 ? &f : nullptr;
  state = -1;
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) {
    std::printf("  skip: PIF_FIXTURE_DIR not set\n");
    return nullptr;
  }
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  if (FILE* file = std::fopen(path, "rb")) {
    std::fseek(file, 0, SEEK_END);
    f.bytes.resize(static_cast<size_t>(std::ftell(file)));
    std::fseek(file, 0, SEEK_SET);
    const bool ok = std::fread(f.bytes.data(), 1, f.bytes.size(), file) == f.bytes.size();
    std::fclose(file);
    if (ok && f.pack.open(f.bytes.data(), f.bytes.size(), PackKind::Data) == PackError::None && f.mons.load(f.pack) &&
        f.scripts.load(f.pack))
      state = 1;
  }
  return state > 0 ? &f : nullptr;
}
GameState g_gs;

std::vector<uint8_t> one_table(int species) {  // map 5: Land, always this one
  return {1, 0, 0, 0, 5, 0, 1, 0, 12, 0, 0, 0, kEncLand, 21, 1, 0, static_cast<uint8_t>(species), 0, 100, 3, 3, 0};
}
}  // namespace

PIF_TEST(game_modes_set_and_clear_the_switches) {
  g_gs = GameState();
  for (int m = 0; m < kGameModes; ++m) {
    apply_game_mode(g_gs, static_cast<GameMode>(m), 5);
    PIF_EXPECT_EQ(static_cast<int>(game_mode(g_gs)), m);
  }
  apply_game_mode(g_gs, GameMode::Randomized, 5);
  apply_game_mode(g_gs, GameMode::Classic, 5);
  PIF_EXPECT_EQ(g_gs.switch_on(kSwWild) || g_gs.switch_on(kSwTrainers) || g_gs.switch_on(kSwItemsGeneral), false);
  Randomizer r;
  r.init(nullptr, nullptr, &g_gs);
  char text[128];
  r.summary(text, sizeof text);
  PIF_EXPECT_EQ(std::strcmp(text, "Nothing is randomized."), 0);
  // Every setting on still fits a text variable, cut off at worst.
  for (int s : {kSwWild, kSwWildArea, kSwFuseEverything, kSwStarters, kSwTrainers, kSwGymTypes, kSwItemsGeneral,
                kSwFoundItems, kSwFoundTms, kSwShopItems, kSwHeldItems})
    g_gs.set_switch(s, true);
  r.summary(text, sizeof text);
  PIF_EXPECT_EQ(std::strlen(text) < 127, true);
}

PIF_TEST(gym_types_shuffle_and_reset) {
  g_gs = GameState();
  Randomizer r;
  r.init(nullptr, nullptr, &g_gs);
  PIF_EXPECT_EQ(r.gym_type(1), symbol_hash("ROCK"));
  PIF_EXPECT_EQ(r.gym_type(2), symbol_hash("WATER"));
  PIF_EXPECT_EQ(r.gym_type(99), 0u);
  uint32_t plain[26], shuffled[26];
  for (int i = 0; i < 26; ++i) plain[i] = r.gym_type(i);
  g_gs.set_switch(kSwTrainers, true);
  g_gs.set_switch(kSwGymTypes, true);
  bool moved = false;
  uint32_t a = 0, b = 0;
  for (int i = 0; i < 26; ++i) {
    shuffled[i] = r.gym_type(i);
    moved |= shuffled[i] != plain[i];
    a += shuffled[i], b += plain[i];
    PIF_EXPECT_EQ(r.gym_type(i), shuffled[i]);  // the same each time
  }
  PIF_EXPECT_EQ(moved, true);
  PIF_EXPECT_EQ(a, b);  // the same types in another order
  g_gs.set_switch(kSwGymTypes, false);
  PIF_EXPECT_EQ(r.gym_type(1), symbol_hash("ROCK"));
}

PIF_TEST(randomizer_species_keep_until_reshuffled) {
  Fixture* f = fixture();
  if (!f) return;
  g_gs = GameState();
  Randomizer r;
  r.init(&f->mons, &f->scripts, &g_gs);
  PIF_EXPECT_EQ(r.gift(1), 1u);  // off
  PIF_EXPECT_EQ(r.trainer(1, "Joey", 0, 0, 2, 9), 2u);
  apply_game_mode(g_gs, GameMode::Randomized, 5);
  g_gs.set_variable(kVarWildRange, 500);
  g_gs.set_variable(kVarTrainerRange, 500);
  const uint32_t nb = static_cast<uint32_t>(f->mons.nb_pokemon());
  int changed = 0;
  bool differs = false;
  for (uint32_t s = 1; s <= nb; ++s) {
    mon::Species sp;
    if (!mon::compose_id(f->mons, s, &sp)) continue;
    const uint32_t to = r.mapped(s);
    PIF_EXPECT_EQ(mon::compose_id(f->mons, to, &sp), true);
    PIF_EXPECT_EQ(to <= nb, true);  // no fusions unless asked
    PIF_EXPECT_EQ(r.mapped(s), to);
    PIF_EXPECT_EQ(r.gift(s), to);
    PIF_EXPECT_EQ(r.static_encounter(s), to);
    changed += to != s;
    const uint32_t before = to;
    for (int k = 0; k < 8 && !differs; ++k) {
      ++g_gs.modes.seed[Modes::kWild];
      differs = r.mapped(s) != before;
    }
    g_gs.modes.reseed(5);
  }
  PIF_EXPECT_EQ(changed > 0, true);
  PIF_EXPECT_EQ(differs, true);
  g_gs.set_switch(kSwDontRandomize, true);
  PIF_EXPECT_EQ(r.gift(1), 1u);
  g_gs.set_switch(kSwReversed, true);
  PIF_EXPECT_EQ(r.reversed(nb * 2 + 1), nb * 1 + 2);
  PIF_EXPECT_EQ(r.reversed(3), 3u);
}

PIF_TEST(randomizer_items_are_shuffled_among_themselves) {
  Fixture* f = fixture();
  if (!f) return;
  g_gs = GameState();
  Randomizer r;
  r.init(&f->mons, &f->scripts, &g_gs);
  for (int s : {kSwItemsGeneral, kSwFoundItems}) g_gs.set_switch(s, true);
  const int n = f->scripts.item_total();
  std::vector<int> hits(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) {
    const uint32_t item = f->scripts.item_at(i), to = r.item(item, Randomizer::Source::Found);
    ScriptData::ItemInfo info;
    PIF_EXPECT_EQ(f->scripts.item_info(to, &info), true);
    PIF_EXPECT_EQ(r.item(item, Randomizer::Source::Given), item);  // not switched on
    for (int k = 0; k < n; ++k) hits[static_cast<size_t>(k)] += f->scripts.item_at(k) == to;
  }
  for (int h : hits) PIF_EXPECT_EQ(h, 1);  // one to one
}

PIF_TEST(remix_mode_has_its_own_encounters) {
  std::vector<uint8_t> usual = one_table(1), remix = one_table(2);
  Encounters e;
  PIF_EXPECT_EQ(e.load(PackRecord{usual.data(), static_cast<uint32_t>(usual.size())}, nullptr,
                       PackRecord{remix.data(), static_cast<uint32_t>(remix.size())}), true);
  auto first = [&](int map) {
    e.setup(map);
    uint32_t got = 0;
    e.each_species(kEncLand, [&](uint32_t s) { got = s; });
    return got;
  };
  PIF_EXPECT_EQ(first(5), 1u);
  e.remix = true;
  PIF_EXPECT_EQ(first(5), 2u);
  remix[4] = 6;  // no table for map 5: the usual one stands
  PIF_EXPECT_EQ(first(5), 1u);
  e.swap = [](void*, int, int index, uint32_t species) { return species + 10 + static_cast<uint32_t>(index); };
  PIF_EXPECT_EQ(first(5), 11u);
  WildEncounter w;
  EncounterContext c;
  PIF_EXPECT_EQ(e.choose(kEncLand, c, &w), true);
  PIF_EXPECT_EQ(w.species, 11u);
}

PIF_TEST(new_game_plus_keeps_the_pokemon) {
  Fixture* f = fixture();
  if (!f) return;
  g_gs = GameState();
  mon::Pokemon p;
  PIF_EXPECT_EQ(mon::create_pokemon(f->mons, 2, 40, 7, g_gs.mon_rng, &p), true);
  p.sprite = 3;
  p.hp = 1;
  std::snprintf(p.nickname, sizeof p.nickname, "Buddy");
  g_gs.party.add(p);
  g_gs.send_to_pc(p);
  g_gs.new_game_plus = true;
  g_gs.badges = 0xFF;
  g_gs.set_switch(kSwBeatLeague, true);
  g_gs.add_item(symbol_hash("POTION"), 3);
  g_gs.add_outfit(symbol_hash("rocketm"));
  g_gs.win_wallpaper(20);
  g_gs.box_papers[3] = 21;
  PIF_EXPECT_EQ(start_new_game_plus(&g_gs), true);
  PIF_EXPECT_EQ(g_gs.party.count, 0);
  PIF_EXPECT_EQ(g_gs.pc_count(), 2);
  PIF_EXPECT_EQ(static_cast<int>(g_gs.badges), 0);
  PIF_EXPECT_EQ(g_gs.switch_on(kSwBeatLeague), false);
  PIF_EXPECT_EQ(g_gs.item_quantity(symbol_hash("POTION")), 0);
  PIF_EXPECT_EQ(g_gs.has_outfit(symbol_hash("rocketm")), true);
  PIF_EXPECT_EQ(g_gs.has_wallpaper(20), true);
  PIF_EXPECT_EQ(g_gs.wallpaper(3), 20);
  PIF_EXPECT_EQ(g_gs.new_game_plus, true);
  g_gs.trainer_id = 1234;
  settle_carried_pokemon(g_gs, f->mons);
  const mon::Pokemon& q = g_gs.pc[0];
  PIF_EXPECT_EQ(static_cast<int>(q.level), 5);
  PIF_EXPECT_EQ(q.species_id(f->mons.nb_pokemon()), mon::baby_species(f->mons, p));
  PIF_EXPECT_EQ(q.owner_id, 1234u);
  PIF_EXPECT_EQ(q.hp, q.stats[mon::kHp]);
  PIF_EXPECT_EQ(static_cast<int>(q.sprite), 0);
  PIF_EXPECT_EQ(std::strcmp(q.nickname, "Buddy"), 0);
  PIF_EXPECT_EQ(g_gs.dex_owned(q.species_id(f->mons.nb_pokemon())), true);
}
