// Trainer parties (TRNR) and the battle AI on the exporter's synthetic
// fixture (tools/exporter/test: Joey and Rocky on map 2). The full-scale
// checks against the game's own Ruby are `make battle-golden` (AI) and
// `make trainer-golden` (parties).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#include "battle/ai.h"
#include "battle/battle.h"
#include "core/pack.h"
#include "core/bytes.h"
#include "core/symbol.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "mon/trainers.h"
#include "test.h"

using namespace pif;
using namespace pif::mon;

namespace {
bool fixture_pack(std::vector<uint8_t>& bytes, PackView& pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) {
    std::printf("  skip: PIF_FIXTURE_DIR not set\n");
    return false;
  }
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  bytes.resize(static_cast<size_t>(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  const bool ok = std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size();
  std::fclose(f);
  return ok && pack.open(bytes.data(), bytes.size(), PackKind::Data) == PackError::None;
}

uint32_t leafo_for_rival(void*, int var) { return var == 250 ? 1u : 0u; }

class QuietScene : public battle::Scene {
 public:
  int messages = 0;
  void display(const char*) override { ++messages; }
  bool display_confirm(const char*) override { return true; }
  void hp_changed(const battle::Battler&, int, bool) override {}
  void ability_splash(const battle::Battler&) override {}
  int command_menu(battle::Battle&, int, bool) override { return 0; }
  int fight_menu(battle::Battle& b, int idx) override {
    for (int i = 0; i < b.battlers[idx].move_count; ++i)
      if (b.can_choose_move(idx, i, false)) return i;
    return -1;
  }
  int party_screen(battle::Battle& b, int idx, bool) override {
    for (int i = 0; i < b.party_size(idx); ++i)
      if (b.able(b.party_of(idx)[i]) && !b.find_battler(i, idx)) return i;
    return -1;
  }
};
}  // namespace

PIF_TEST(trainers_load_and_build_parties) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_pack(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  TrainerData td;
  PIF_EXPECT_EQ(td.load(pack.find(fourcc("TRNR"))), true);
  PIF_EXPECT_EQ(td.count(), 2);
  TrainerInfo t;
  PIF_EXPECT_EQ(td.find(symbol_hash("LEADER_Rocky"), "Rocky", 0, &t), false);  // only version 1 exists
  PIF_EXPECT_EQ(td.find(symbol_hash("LEADER_Rocky"), "Rocky", 1, &t), true);
  PIF_EXPECT_EQ(std::strcmp(t.type_name, "Gym Leader"), 0);
  PIF_EXPECT_EQ(t.skill, 100);
  Rng rng;
  Pokemon party[kPartySize];
  PIF_EXPECT_EQ(build_trainer_party(d, t, nullptr, nullptr, 99, rng, party), 1);
  const Pokemon& rocko = party[0];
  PIF_EXPECT_EQ(rocko.body, 3);
  PIF_EXPECT_EQ(rocko.level, 9);
  PIF_EXPECT_EQ(rocko.moves[0], d.move_by_hash(symbol_hash("ROCKTHROW")));
  PIF_EXPECT_EQ(rocko.moves[1], d.move_by_hash(symbol_hash("TACKLE")));
  PIF_EXPECT_EQ(rocko.moves[2], kNone16);
  PIF_EXPECT_EQ(rocko.pp[0], 15);
  PIF_EXPECT_EQ(rocko.nature, 1);  // Lonely, as listed
  PIF_EXPECT_EQ(rocko.gender, 2);  // genderless species ignore the trainer's gender
  PIF_EXPECT_EQ(rocko.ability, d.ability_by_hash(symbol_hash("STURDY")));
  PIF_EXPECT_EQ(rocko.iv[kSpeed], 4);   // level / 2
  PIF_EXPECT_EQ(rocko.ev[kSpeed], 13);  // level * 3 / 2
  PIF_EXPECT_EQ(rocko.hp, rocko.stats[kHp]);
  PIF_EXPECT_EQ(rocko.item, d.item_number(symbol_hash("LEFTOVERS")));
  PIF_EXPECT_EQ(rocko.item != 0, true);
  // On hard: 1.1 times the level, rounded up. IVs and EVs stay as listed.
  PIF_EXPECT_EQ(build_trainer_party(d, t, nullptr, nullptr, 99, rng, party, 0, true), 1);
  PIF_EXPECT_EQ(rocko.level, 10);
  PIF_EXPECT_EQ(rocko.iv[kSpeed], 4);
  PIF_EXPECT_EQ(rocko.ev[kSpeed], 13);

  // Expert Mode's table, with an ability, IVs, EVs and happiness of its own.
  TrainerData expert;
  PIF_EXPECT_EQ(expert.load(pack.find(fourcc("TRNX"))), true);
  PIF_EXPECT_EQ(expert.find(symbol_hash("LEADER_Rocky"), "Rocky", 1, &t), true);
  PIF_EXPECT_EQ(build_trainer_party(d, t, nullptr, nullptr, 99, rng, party), 1);
  PIF_EXPECT_EQ(rocko.level, 10);
  PIF_EXPECT_EQ(rocko.ability, d.ability_by_hash(symbol_hash("KEENEYE")));
  PIF_EXPECT_EQ(rocko.iv[kSpeed], 31);
  PIF_EXPECT_EQ(rocko.ev[kAtk], 4);
  PIF_EXPECT_EQ(rocko.happiness, 7);
  // The randomizer's species comes with moves of its own.
  PIF_EXPECT_EQ(build_trainer_party(d, t, nullptr, nullptr, 99, rng, party, 0, false,
                                    [](void*, uint32_t, int) -> uint32_t { return 1; }), 1);
  PIF_EXPECT_EQ(party[0].body, 1);
  PIF_EXPECT_EQ(party[0].level, 10);

  PIF_EXPECT_EQ(td.find(symbol_hash("YOUNGSTER"), "Joey", 0, &t), true);
  // MEW stands for the rival's starter (variable 250): left out while unset.
  PIF_EXPECT_EQ(build_trainer_party(d, t, nullptr, nullptr, 99, rng, party), 2);
  PIF_EXPECT_EQ(build_trainer_party(d, t, leafo_for_rival, nullptr, 99, rng, party), 3);
  PIF_EXPECT_EQ(party[0].body, 2);
  PIF_EXPECT_EQ(party[0].item, 0);
  PIF_EXPECT_EQ(party[0].gender, 0);  // the Youngster is male
  PIF_EXPECT_EQ(party[0].nature, (2 + 3) % 2);  // (species id + type id) % natures
  PIF_EXPECT_EQ(party[1].body, 3);
  PIF_EXPECT_EQ(party[1].head, 1);
  PIF_EXPECT_EQ(party[2].body, 1);
  PIF_EXPECT_EQ(party[2].level, 5);
  // Level-up moves at level 6 for Birdo: Tackle, Gust.
  PIF_EXPECT_EQ(party[0].moves[1], d.move_by_hash(symbol_hash("GUST")));
}

PIF_TEST(ai_scores_moves_and_finishes_battles) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_pack(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  TrainerData td;
  td.load(pack.find(fourcc("TRNR")));
  TrainerInfo t;
  td.find(symbol_hash("LEADER_Rocky"), "Rocky", 1, &t);
  Rng rng;
  Pokemon foe[kPartySize], player[kPartySize];
  const int nf = build_trainer_party(d, t, nullptr, nullptr, 99, rng, foe);
  PIF_EXPECT_EQ(create_pokemon(d, 2, 9, 1, rng, &player[0]), true);  // Birdo, Normal/Flying
  QuietScene scene;
  battle::TrainerAi ai;
  battle::Trainer tr;
  std::snprintf(tr.full_name, sizeof tr.full_name, "Gym Leader Rocky");
  tr.skill = t.skill;
  static battle::Battle b;
  b.~Battle();
  new (&b) battle::Battle();
  b.init(&d, &scene, &ai, player, 1, foe, nf, "Red", &tr, 7);
  b.battlers[1].initialize(&foe[0], 0);
  b.battlers[0].initialize(&player[0], 0);
  // Rock Throw is super effective on a Flying type: it outscores Tackle at
  // every skill level that looks at damage.
  battle::Battler& rocko = b.battlers[1];
  const int rock = battle::TrainerAi::move_score(b, rocko.moves[0], rocko, b.battlers[0], battle::kSkillBest);
  const int tackle = battle::TrainerAi::move_score(b, rocko.moves[1], rocko, b.battlers[0], battle::kSkillBest);
  PIF_EXPECT_EQ(rock > tackle, true);
  // A whole battle against the AI ends (win, loss or the turn limit).
  b.~Battle();
  new (&b) battle::Battle();
  b.init(&d, &scene, &ai, player, 1, foe, nf, "Red", &tr, 7);
  b.turn_limit = 100;
  const int result = b.start();
  PIF_EXPECT_EQ(result >= 1 && result <= 5, true);
  PIF_EXPECT_EQ(scene.messages > 3, true);
}

PIF_TEST(wild_pokemon_hold_their_species_items) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_pack(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  const uint16_t oran = d.item_number(symbol_hash("ORANBERRY")), leftovers = d.item_number(symbol_hash("LEFTOVERS"));
  Rng rng;
  Pokemon p;
  // Leafo: all three are Oran Berries, so it always holds one.
  PIF_EXPECT_EQ(create_pokemon(d, 1, 5, 1, rng, &p), true);
  bool always = true;
  for (int i = 0; i < 200; ++i) {
    p.item = 0;
    give_wild_item(d, false, rng, &p);
    always = always && p.item == oran;
  }
  PIF_EXPECT_EQ(always, true);
  // Birdo: only the rare one, 1 % or 5 % with Compound Eyes.
  PIF_EXPECT_EQ(create_pokemon(d, 2, 5, 1, rng, &p), true);
  int plain = 0, eyes = 0;
  for (int i = 0; i < 20000; ++i) {
    give_wild_item(d, false, rng, &p);
    plain += p.item == leftovers;
    give_wild_item(d, true, rng, &p);
    eyes += p.item == leftovers;
  }
  PIF_EXPECT_EQ(plain > 120 && plain < 290, true);
  PIF_EXPECT_EQ(eyes > 850 && eyes < 1160, true);
  // A fusion has items from either half.
  PIF_EXPECT_EQ(create_pokemon(d, 2 * d.nb_pokemon() + 1, 5, 1, rng, &p), true);
  int berries = 0;
  for (int i = 0; i < 20000; ++i) {
    give_wild_item(d, false, rng, &p);
    berries += p.item == oran;
  }
  PIF_EXPECT_EQ(berries > 4500 && berries < 8500, true);
}

PIF_TEST(held_items_work_in_battle) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_pack(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  const uint32_t oran = symbol_hash("ORANBERRY"), leftovers = symbol_hash("LEFTOVERS"), share = symbol_hash("EXPSHARE");
  Rng rng;
  Pokemon foe[1], player[2];
  PIF_EXPECT_EQ(create_pokemon(d, 2, 3, 1, rng, &foe[0]), true);
  PIF_EXPECT_EQ(create_pokemon(d, 3, 20, 1, rng, &player[0]), true);
  PIF_EXPECT_EQ(create_pokemon(d, 1, 5, 1, rng, &player[1]), true);
  player[0].item = d.item_number(oran);
  player[1].item = d.item_number(share);
  PIF_EXPECT_EQ(player[0].item, 5);
  QuietScene scene;
  battle::TrainerAi ai;
  static battle::Battle b;
  b.~Battle();
  new (&b) battle::Battle();
  b.init(&d, &scene, &ai, player, 2, foe, 1, "Red", nullptr, 7);
  battle::Battler& m = b.battlers[0];
  m.initialize(&player[0], 0);
  b.battlers[1].initialize(&foe[0], 0);
  PIF_EXPECT_EQ(m.item, oran);
  PIF_EXPECT_EQ(b.item_is_berry(oran), true);
  PIF_EXPECT_EQ(b.item_is_berry(leftovers), false);
  // Oran Berry: 10 HP at half HP or less, then it is gone for good.
  m.item_hp_heal_check();
  PIF_EXPECT_EQ(m.item, oran);
  m.set_hp(m.totalhp / 2);
  m.item_hp_heal_check();
  PIF_EXPECT_EQ(m.hp, m.totalhp / 2 + 10);
  PIF_EXPECT_EQ(m.item, 0u);
  PIF_EXPECT_EQ(player[0].item, 0);
  PIF_EXPECT_EQ(m.initial_item(), 0u);
  PIF_EXPECT_EQ(m.recycle_item(), oran);
  // Knocked off is only lost for this battle.
  m.set_item(leftovers);
  m.initial_item() = leftovers;
  m.remove_item(false);
  PIF_EXPECT_EQ(m.item, 0u);
  PIF_EXPECT_EQ(m.initial_item(), leftovers);

  // A whole battle: the Exp. Share holder gains from the bench, and the
  // party holds its items again afterwards.
  player[0].hp = player[0].stats[kHp];
  player[0].item = d.item_number(leftovers);
  const uint32_t before = player[1].exp;
  b.~Battle();
  new (&b) battle::Battle();
  b.init(&d, &scene, &ai, player, 2, foe, 1, "Red", nullptr, 7);
  b.exp_gain_forced = true;
  b.turn_limit = 100;
  PIF_EXPECT_EQ(b.start(), 1);
  PIF_EXPECT_EQ(player[1].exp > before, true);
  PIF_EXPECT_EQ(player[0].item, d.item_number(leftovers));
  PIF_EXPECT_EQ(player[1].item, d.item_number(share));
}

// D-093: Illusion wears the last party member's name and picture until it
// ends, and Stance Change swaps attack with defence.
PIF_TEST(abilities_that_change_a_battlers_looks_and_stats) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_pack(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Rng rng;
  Pokemon mine[2], foe;
  PIF_EXPECT_EQ(create_pokemon(d, 1, 9, 1, rng, &mine[0]), true);
  PIF_EXPECT_EQ(create_pokemon(d, 2, 9, 0, rng, &mine[1]), true);
  PIF_EXPECT_EQ(create_pokemon(d, 3, 9, 1, rng, &foe), true);
  QuietScene scene;
  battle::TrainerAi ai;
  static battle::Battle b;
  b.~Battle();
  new (&b) battle::Battle();
  b.init(&d, &scene, &ai, mine, 2, &foe, 1, "Red", nullptr, 7);
  b.battlers[1].initialize(&foe, 0);
  battle::Battler& me = b.battlers[0];
  me.initialize(&mine[0], 0);
  PIF_EXPECT_EQ(me.display_pokemon() == &mine[0], true);
  me.ability = symbol_hash("ILLUSION");
  me.init_effects(false);
  PIF_EXPECT_EQ(me.display_pokemon() == &mine[1], true);
  PIF_EXPECT_EQ(std::strcmp(me.name, b.mon_name(mine[1])), 0);
  me.ability = symbol_hash("STANCECHANGE");
  me.on_ability_changed(symbol_hash("ILLUSION"));
  PIF_EXPECT_EQ(me.display_pokemon() == &mine[0], true);
  PIF_EXPECT_EQ(std::strcmp(me.name, b.mon_name(mine[0])), 0);
  me.attack = 10;
  me.defense_ = 20;
  me.stance_change(true);
  me.stance_change(true);  // already in Sword Mode
  PIF_EXPECT_EQ(me.attack, 20);
  me.stance_change(false);
  PIF_EXPECT_EQ(me.attack, 10);
}
