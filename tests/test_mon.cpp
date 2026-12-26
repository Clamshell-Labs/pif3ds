// Pokémon data, fusion composition and creation against the Ruby exporter's
// synthetic fixture (three species: Leafo GRASS, Birdo NORMAL/FLYING, Rocko
// ROCK; NB_POKEMON = 10, MAXIMUM_LEVEL = 10). The full-scale check against
// the game's own Ruby code is `make golden` (tools/golden).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/pack.h"
#include "core/symbol.h"
#include "mon/breeding.h"
#include "mon/fusion.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "mon/shiny.h"
#include "mon/sprite_pack.h"
#include "fixture_files.h"
#include "test.h"
#include "world/world.h"

using namespace pif;
using namespace pif::mon;

namespace {
bool fixture_data(std::vector<uint8_t>& bytes, PackView& pack) {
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

uint8_t type_index(const MonData& d, const char* name) {
  for (int t = 0; t < d.type_total(); ++t)
    if (d.type_hash(static_cast<uint8_t>(t)) == symbol_hash(name)) return static_cast<uint8_t>(t);
  return 0xFF;
}
}  // namespace

PIF_TEST(mon_tables_load) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  PIF_EXPECT_EQ(d.species_count(), 3);
  PIF_EXPECT_EQ(d.nb_pokemon(), 10);
  BaseSpecies s;
  PIF_EXPECT_EQ(d.species(2, &s), true);
  PIF_EXPECT_EQ(std::strcmp(s.name, "Birdo"), 0);
  PIF_EXPECT_EQ(s.base[kSpeed], 56);
  PIF_EXPECT_EQ(s.front_y, -2);
  PIF_EXPECT_EQ(d.species_by_hash(symbol_hash("ROCKO")), 3);
  PIF_EXPECT_EQ(d.species(4, &s), false);
  PIF_EXPECT_EQ(MonData::move_count(s), 2);  // still Birdo's
  MoveInfo m;
  PIF_EXPECT_EQ(d.move(d.move_by_hash(symbol_hash("VINEWHIP")), &m), true);
  PIF_EXPECT_EQ(std::strcmp(m.name, "Vinewhip"), 0);
  PIF_EXPECT_EQ(m.pp, 25);
  PIF_EXPECT_EQ(m.type, type_index(d, "GRASS"));
  PIF_EXPECT_EQ(m.flags, (1u << 0) | (1u << 1) | (1u << 4) | (1u << 5));
  // Effectiveness chart: ROCK hits FLYING hard, NORMAL cannot touch GHOST.
  PIF_EXPECT_EQ(d.effectiveness(type_index(d, "ROCK"), type_index(d, "FLYING")), 4);
  PIF_EXPECT_EQ(d.effectiveness(type_index(d, "NORMAL"), type_index(d, "GHOST")), 0);
  PIF_EXPECT_EQ(d.effectiveness(type_index(d, "NORMAL"), type_index(d, "ROCK")), 1);
  PIF_EXPECT_EQ(d.effectiveness(type_index(d, "GRASS"), type_index(d, "NORMAL")), 2);
  uint8_t up, down;
  d.nature_stats(1, &up, &down);
  PIF_EXPECT_EQ(std::strcmp(d.nature_name(1), "Lonely"), 0);
  PIF_EXPECT_EQ(up, kAtk);
  PIF_EXPECT_EQ(down, kDef);
  PIF_EXPECT_EQ(d.min_exp(0, 5), 125u);  // Medium = n^3
  PIF_EXPECT_EQ(d.level_for_exp(0, 124), 4);
  PIF_EXPECT_EQ(d.level_for_exp(0, 999999), 10);
  PIF_EXPECT_EQ(std::strcmp(d.ability_name(d.ability_by_hash(symbol_hash("STURDY"))), "Sturdy"), 0);
}

PIF_TEST(mon_fusion_composition_rules) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Species s;
  // Body Leafo, head Birdo (NORMAL/FLYING head gives FLYING first).
  PIF_EXPECT_EQ(compose(d, 1, 2, &s), true);
  PIF_EXPECT_EQ(s.id, 12u);
  PIF_EXPECT_EQ(std::strcmp(s.name, "Birfo"), 0);  // "Birf" + "fo": the shared f once
  PIF_EXPECT_EQ(s.type1, type_index(d, "FLYING"));
  PIF_EXPECT_EQ(s.type2, type_index(d, "GRASS"));
  PIF_EXPECT_EQ(s.base[kHp], 40 * 2 / 3 + 45 / 3);  // head dominant
  PIF_EXPECT_EQ(s.base[kAtk], 49 * 2 / 3 + 45 / 3);  // body dominant
  PIF_EXPECT_EQ(s.base[kSpeed], 45 * 2 / 3 + 56 / 3);
  PIF_EXPECT_EQ(s.evs[kSpAtk], 0);  // (1 + 0) / 2
  PIF_EXPECT_EQ(s.catch_rate, 41);   // the lower
  PIF_EXPECT_EQ(s.base_exp, (51 + 52) / 2);
  PIF_EXPECT_EQ(d.growth_hash(s.growth), symbol_hash("Fast"));  // Fast beats Medium
  // IF 6.9: a fusion takes its body's gender ratio unless either part is genderless.
  PIF_EXPECT_EQ(int(s.gender_kind), int(GenderKind::Ratio));
  PIF_EXPECT_EQ(s.abilities[0], d.ability_by_hash(symbol_hash("OVERGROW")));
  PIF_EXPECT_EQ(s.abilities[1], d.ability_by_hash(symbol_hash("KEENEYE")));
  PIF_EXPECT_EQ(s.hidden[2], d.ability_by_hash(symbol_hash("CHLOROPHYLL")));
  PIF_EXPECT_EQ(s.hidden[3], d.ability_by_hash(symbol_hash("KEENEYE")));  // no hidden: falls back
  // Learnset: the body's list, then the head's.
  PIF_EXPECT_EQ(learnset_size(s), 5);
  PIF_EXPECT_EQ(learnset_move(s, 3).move, d.move_by_hash(symbol_hash("TACKLE")));
  // Evolutions: Leafo -> Rocko as the body keeps Birdo's head.
  PIF_EXPECT_EQ(evolution_total(s), 1);
  PIF_EXPECT_EQ(evolution_at(d, s, 0).target, 3u * 10 + 2);
  // Body Rocko (ROCK/ROCK), head Leafo (GRASS/GRASS): type2 = body.type2 = ROCK.
  PIF_EXPECT_EQ(compose(d, 3, 1, &s), true);
  PIF_EXPECT_EQ(s.type1, type_index(d, "GRASS"));
  PIF_EXPECT_EQ(s.type2, type_index(d, "ROCK"));
  PIF_EXPECT_EQ(std::strcmp(s.name, "Leafko"), 0);
  // Body Birdo, head Rocko: body.type2 (FLYING) != ROCK.
  PIF_EXPECT_EQ(compose(d, 2, 3, &s), true);
  PIF_EXPECT_EQ(s.type1, type_index(d, "ROCK"));
  PIF_EXPECT_EQ(s.type2, type_index(d, "FLYING"));
  // Fusion ids split back (getBodyID / getHeadID), including head == NB.
  uint16_t b, h;
  PIF_EXPECT_EQ(split_fusion_id(32, 10, &b, &h), true);
  PIF_EXPECT_EQ(b, 3);
  PIF_EXPECT_EQ(h, 2);
  PIF_EXPECT_EQ(split_fusion_id(30, 10, &b, &h), true);
  PIF_EXPECT_EQ(b, 2);
  PIF_EXPECT_EQ(h, 10);
  PIF_EXPECT_EQ(split_fusion_id(7, 10, &b, &h), false);
  PIF_EXPECT_EQ(compose(d, 1, 9, &s), false);  // head not in scope
}

PIF_TEST(mon_create_stats_moves_and_fuse) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Rng rng;
  Pokemon leafo;
  PIF_EXPECT_EQ(create_pokemon(d, 1, 8, 1234, rng, &leafo), true);
  PIF_EXPECT_EQ(leafo.level, 8);
  PIF_EXPECT_EQ(leafo.exp, 512u);
  PIF_EXPECT_EQ(leafo.hp, leafo.stats[kHp]);
  // reset_moves: Tackle (1), Vinewhip (3), Tackle again (7): one Tackle, the later.
  PIF_EXPECT_EQ(leafo.moves[0], d.move_by_hash(symbol_hash("VINEWHIP")));
  PIF_EXPECT_EQ(leafo.moves[1], d.move_by_hash(symbol_hash("TACKLE")));
  PIF_EXPECT_EQ(leafo.moves[2], kNone16);
  PIF_EXPECT_EQ(leafo.pp[1], 35);
  PIF_EXPECT_EQ(leafo.ability, d.ability_by_hash(symbol_hash("OVERGROW")));
  PIF_EXPECT_EQ(leafo.gender, (leafo.personal_id & 0xFF) < 128 ? 1 : 0);
  // Stat formulas (Pokemon#calcHP, #calcStat).
  PIF_EXPECT_EQ(calc_hp(45, 50, 31, 252), (90 + 31 + 63) * 50 / 100 + 60);
  PIF_EXPECT_EQ(calc_stat(49, 50, 0, 0, 110), ((98 * 50 / 100) + 5) * 110 / 100);
  PIF_EXPECT_EQ(calc_hp(1, 50, 31, 0), 1);
  // calc_stats keeps the HP lost.
  leafo.hp = static_cast<uint16_t>(leafo.hp - 3);
  leafo.level = 9;
  Species s;
  compose(d, 1, 0, &s);
  calc_stats(d, s, &leafo);
  PIF_EXPECT_EQ(leafo.stats[kHp] - leafo.hp, 3);

  // Fusing (DNA Splicers): level (2*max + min)/3, IVs averaged, head consumed.
  Pokemon birdo;
  PIF_EXPECT_EQ(create_pokemon(d, 2, 4, 1234, rng, &birdo), true);
  compose(d, 1, 2, &s);
  FuseChoices c;
  uint16_t offer[2];
  fusion_ability_choices(s, offer);
  c.ability = offer[1];
  c.nature = birdo.nature;
  c.moves[0] = birdo.moves[0];
  c.pp[0] = birdo.pp[0];
  Pokemon fused;
  PIF_EXPECT_EQ(fuse(d, leafo, birdo, false, c, &fused), true);
  PIF_EXPECT_EQ(fused.head, 2);
  PIF_EXPECT_EQ(fused.level, (2 * 9 + 4) / 3);
  PIF_EXPECT_EQ(fused.iv[kSpeed], (leafo.iv[kSpeed] + birdo.iv[kSpeed]) / 2);
  PIF_EXPECT_EQ(fused.body_exp, leafo.exp);
  PIF_EXPECT_EQ(fused.head_exp, birdo.exp);
  PIF_EXPECT_EQ(fused.ability, d.ability_by_hash(symbol_hash("KEENEYE")));
  PIF_EXPECT_EQ(fused.exp, d.min_exp(s.growth, fused.level));
  PIF_EXPECT_EQ(fuse(d, fused, birdo, false, c, &fused), false);  // already fused
  PIF_EXPECT_EQ(fused.stats[kHp] - fused.hp, 3);  // the body's HP loss stays

  // Unfusing (pbUnfuse): each half back at its EXP plus what the fusion
  // gained since; the body keeps its IVs and HP loss.
  fused.body_exp += 100;
  fused.head_exp += 100;
  Pokemon body = fused, head;
  PIF_EXPECT_EQ(unfuse(d, &body, &head, rng), true);
  PIF_EXPECT_EQ(body.head, 0);
  PIF_EXPECT_EQ(body.body, 1);
  Species ls, bs;
  compose(d, 1, 0, &ls);
  compose(d, 2, 0, &bs);
  PIF_EXPECT_EQ(body.level, d.level_for_exp(ls.growth, leafo.exp + 100));
  PIF_EXPECT_EQ(body.exp, d.min_exp(ls.growth, body.level));
  PIF_EXPECT_EQ(head.body, 2);
  PIF_EXPECT_EQ(head.exp, birdo.exp + 100);
  PIF_EXPECT_EQ(head.level, d.level_for_exp(bs.growth, birdo.exp + 100));
  PIF_EXPECT_EQ(head.hp, head.stats[kHp]);
  PIF_EXPECT_EQ(body.iv[kSpeed], fused.iv[kSpeed]);
  PIF_EXPECT_EQ(body.stats[kHp] - body.hp, 3);
  // Each half remembers what both knew, as far as it can learn it.
  for (const Pokemon* half : {&body, &head}) {
    PIF_EXPECT_EQ(half->learned_n >= move_count(fused), true);
    uint16_t old[kMaxLearned];
    for (int i = 0, n = remembered_moves(d, *half, old, kMaxLearned); i < n; ++i)
      PIF_EXPECT_EQ(can_teach(d, *half, old[i]) != TeachCheck::Knows, true);
  }
  // A level-up move that no machine or tutor teaches counts too.
  Pokemon blank = birdo;
  blank.learned_n = 0;
  int own = 0, unlisted = 0;
  for (int i = 0; i < learnset_size(bs); ++i) {
    const uint16_t move = learnset_move(bs, i).move;
    const TeachCheck check = can_teach(d, blank, move);
    if (check == TeachCheck::Knows) continue;
    bool seen = false;
    for (int k = 0; k < blank.learned_n; ++k) seen |= blank.learned[k] == move;
    if (seen) continue;
    ++own;
    unlisted += check == TeachCheck::Incompatible;
    add_learned_move(&blank, move);
  }
  uint16_t back[kMaxLearned];
  PIF_EXPECT_EQ(remembered_moves(d, blank, back, kMaxLearned), own);
  PIF_EXPECT_EQ(unlisted > 0, true);
  for (int i = 0; i < 2 * kMaxLearned; ++i) add_learned_move(&head, static_cast<uint16_t>(1000 + i));
  PIF_EXPECT_EQ(static_cast<int>(head.learned_n), kMaxLearned);
  PIF_EXPECT_EQ(static_cast<int>(head.learned[0]), 1000 + kMaxLearned);  // the oldest go first
  PIF_EXPECT_EQ(unfuse(d, &body, &head, rng), false);  // not fused

  // Shiny halves: the fusion remembers which, and gives each its own back.
  for (int which = 0; which < 4; ++which) {
    Pokemon a = leafo, b = birdo, f;
    a.shiny = which & 1 ? kShiny : 0;
    b.shiny = which & 2 ? kShiny : 0;
    PIF_EXPECT_EQ(fuse(d, a, b, false, c, &f), true);
    PIF_EXPECT_EQ(int(f.shiny), (which ? kShiny : 0) | (which & 1 ? kShinyBody : 0) | (which & 2 ? kShinyHead : 0));
    PIF_EXPECT_EQ(int(f.shiny_swapped()), (which ? kShiny : 0) | (which & 1 ? kShinyHead : 0) | (which & 2 ? kShinyBody : 0));
    if (!which) continue;
    PIF_EXPECT_EQ(unfuse(d, &f, &head, rng), true);
    PIF_EXPECT_EQ(int(f.shiny), which & 1 ? 1 : 0);
    PIF_EXPECT_EQ(int(head.shiny), which & 2 ? 1 : 0);
  }
  // Met already fused and shiny: one half of it is, at random.
  int bodies = 0;
  for (int i = 0; i < 64; ++i) {
    Pokemon f = fused;
    f.shiny = kShiny;
    PIF_EXPECT_EQ(unfuse(d, &f, &head, rng), true);
    PIF_EXPECT_EQ(f.shiny || head.shiny, true);
    bodies += f.shiny;
  }
  PIF_EXPECT_EQ(bodies > 10 && bodies < 54, true);
}

// The angles are what the game's calculateShinyHueOffset gives.
PIF_TEST(shiny_colours_turn_as_the_game_turns_them) {
  constexpr int kNb = 501;
  PIF_EXPECT_EQ(shiny_hue(25, 0, 0, kNb), 0);
  PIF_EXPECT_EQ(shiny_hue(25, 0, kShiny, kNb), 100);
  PIF_EXPECT_EQ(shiny_hue(1, 0, kShiny, kNb), -30);
  PIF_EXPECT_EQ(shiny_hue(250, 0, kShiny, kNb), 40);  // 325 is too near a full turn
  PIF_EXPECT_EQ(shiny_hue(490, 0, kShiny, kNb), 40);  // 565 / 360
  PIF_EXPECT_EQ(shiny_hue(6, 9, kShiny | kShinyBody | kShinyHead, kNb), 180);
  PIF_EXPECT_EQ(shiny_hue(6, 9, kShiny | kShinyBody, kNb), 130);
  PIF_EXPECT_EQ(shiny_hue(6, 9, kShiny | kShinyHead, kNb), 50);
  PIF_EXPECT_EQ(shiny_hue(25, 30, kShiny | kShinyBody, kNb), 140);
  PIF_EXPECT_EQ(shiny_hue(25, 150, kShiny | kShinyBody, kNb), 100);
  PIF_EXPECT_EQ(shiny_hue(25, 150, kShiny | kShinyHead, kNb), 225);
  PIF_EXPECT_EQ(shiny_hue(150, 25, kShiny, kNb), (150 * 501 + 25 + 75) / 360);
  static IndexedSprite s;
  s.colours = 2;
  s.palette[1] = 0xFF0000FFu;
  s.palette[2] = 0x808080FFu;
  turn_hue(&s, 120);
  PIF_EXPECT_EQ(s.palette[1], 0x00FF00FFu);
  PIF_EXPECT_EQ(s.palette[2], 0x808080FFu);  // grey stays
}

PIF_TEST(mon_gift_scripts_fill_the_party) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  using namespace pif::world;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  fixture::DirSource src(std::getenv("PIF_FIXTURE_DIR"));
  TerrainTable terrain;
  static GameState gs;
  static uint8_t mem[World::kMaxSlots * 128 * 1024] alignas(16);
  static World w;
  PIF_EXPECT_EQ(w.init(mem, sizeof mem, &src, &terrain, &gs, &sd, &d), true);
  PIF_EXPECT_EQ(w.start(1, 1, 1, kUp), true);
  PlayerInput a;
  a.action = true;
  PlayerInput idle;
  w.update(a);  // talk to the gift event at (1,0)
  PIF_EXPECT_EQ(std::strcmp(w.message().text, "Red obtained Leafo!"), 0);
  PIF_EXPECT_EQ(gs.party.count, 1);
  // Like every Pokémon the player gets, it is in the Pokédex at once.
  PIF_EXPECT_EQ(gs.dex_seen(1), true);
  PIF_EXPECT_EQ(gs.dex_owned(1), true);
  w.close_message(-1);
  // pbNickname: asked for the gift, typed on the app's keyboard.
  PIF_EXPECT_EQ(std::strcmp(w.message().text, "Would you like to give a nickname to Leafo?"), 0);
  PIF_EXPECT_EQ(w.message().choice_count, 2);
  w.update(idle);
  PIF_EXPECT_EQ(gs.party.count, 1);  // the event waits
  w.close_message(0);
  TextRequest ask;
  PIF_EXPECT_EQ(w.take_text_request(&ask), true);
  PIF_EXPECT_EQ(std::strcmp(ask.prompt, "Leafo's nickname?"), 0);
  PIF_EXPECT_EQ(std::strcmp(ask.fallback, "Leafo"), 0);
  w.finish_text("Fern");
  PIF_EXPECT_EQ(std::strcmp(gs.party.mons[0].nickname, "Fern"), 0);
  w.update(idle);
  // pbAddPokemonSilent(:B2H1, 6): the fusion symbol arrives as id 2*10+1.
  PIF_EXPECT_EQ(gs.party.count, 2);
  PIF_EXPECT_EQ(gs.party.mons[1].body, 2);
  PIF_EXPECT_EQ(gs.party.mons[1].head, 1);
  PIF_EXPECT_EQ(gs.party.mons[1].level, 6);
  PIF_EXPECT_EQ(gs.dex_owned(21), true);
  PIF_EXPECT_EQ(gs.dex_owned_count(), 2);
  PIF_EXPECT_EQ(gs.party.mons[0].body, 1);
  PIF_EXPECT_EQ(gs.party.mons[0].level, 5);
  PIF_EXPECT_EQ(w.event_running(), false);
}

// Saves from before gifts went in the Pokédex get them entered when loaded.
PIF_TEST(pokedex_registers_the_pokemon_a_save_holds) {
  static pif::world::GameState gs;
  constexpr int kNb = 576;
  auto make = [](int body, int head) {
    Pokemon p;
    p.body = static_cast<uint16_t>(body);
    p.head = static_cast<uint16_t>(head);
    return p;
  };
  gs.party.add(make(4, 0));
  gs.party.add(make(4, 7));
  Pokemon egg = make(25, 0);
  egg.egg_steps = 100;
  gs.party.add(egg);
  gs.pc[700] = make(16, 0);
  gs.daycare[1].mon = make(19, 0);
  gs.register_kept_pokemon(kNb);
  for (uint32_t id : {4u, 4u * kNb + 7u, 16u, 19u}) {
    PIF_EXPECT_EQ(gs.dex_seen(id), true);
    PIF_EXPECT_EQ(gs.dex_owned(id), true);
  }
  PIF_EXPECT_EQ(gs.dex_owned(25), false);  // still an egg
  PIF_EXPECT_EQ(gs.dex_owned_count(), 4);
  // Battle Factory: the party is rented, the player's own waits.
  gs.frontier.in_progress = true;
  gs.frontier.own = gs.party;
  gs.party = Party{};
  gs.party.add(make(150, 0));
  gs.register_kept_pokemon(kNb);
  PIF_EXPECT_EQ(gs.dex_owned(150), false);
  PIF_EXPECT_EQ(gs.dex_owned_count(), 4);
}

PIF_TEST(mon_sprite_pack_reads_fixture_sprites) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return;
  char path[512];
  std::snprintf(path, sizeof path, "%s/mons.pak", dir);
  static uint8_t mem[64 * 1024];
  Arena arena(mem, sizeof mem);
  static SpritePack pack;
  PIF_EXPECT_EQ(int(pack.open(path, arena)), int(SpritePack::Error::None));
  PIF_EXPECT_EQ(pack.count(), 12);
  static IndexedSprite s;
  PIF_EXPECT_EQ(pack.load(1, 0, &s), true);  // Leafo, unfused
  PIF_EXPECT_EQ(int(s.source), int(SpriteSource::Base));
  PIF_EXPECT_EQ(s.colours, 1);
  PIF_EXPECT_EQ(s.palette[1], 0x00C800FFu);
  PIF_EXPECT_EQ(pack.load(1, 2, &s), true);  // body Leafo, head Birdo: custom "a"
  PIF_EXPECT_EQ(int(s.source), int(SpriteSource::Custom));
  PIF_EXPECT_EQ(s.palette[1], 0x0000FFFFu);
  static uint32_t rgba[kSpritePx * 128];
  SpritePack::expand(s, rgba, 128, false);
  PIF_EXPECT_EQ(rgba[0], 0u);
  PIF_EXPECT_EQ(rgba[8 * 128 + 8], 0x0000FFFFu);
  PIF_EXPECT_EQ(rgba[8 * 128 + 87], 0x0000FFFFu);
  PIF_EXPECT_EQ(rgba[8 * 128 + 88], 0u);
  SpritePack::expand(s, rgba, 128, true);  // mirrored (back sprite)
  PIF_EXPECT_EQ(rgba[8 * 128 + 8], 0x0000FFFFu);
  PIF_EXPECT_EQ(rgba[8 * 128 + 7], 0u);
  PIF_EXPECT_EQ(pack.load(2, 1, &s), true);  // body Birdo, head Leafo: autogen
  PIF_EXPECT_EQ(int(s.source), int(SpriteSource::Autogen));
  PIF_EXPECT_EQ(pack.load(9, 0, &s), false);
  PIF_EXPECT_EQ(pack.has(3, 1), true);
  // Sprite credits: the artist without the Discord tag; none for autogen.
  PIF_EXPECT_EQ(pack.author(1, 0) != nullptr && std::strcmp(pack.author(1, 0), "leaf artist") == 0, true);
  PIF_EXPECT_EQ(pack.author(1, 2) != nullptr && std::strcmp(pack.author(1, 2), "someone") == 0, true);
  PIF_EXPECT_EQ(pack.author(2, 1) == nullptr, true);
  PIF_EXPECT_EQ(pack.author(9, 0) == nullptr, true);
}

PIF_TEST(world_trainer_battles_wait_for_the_app) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  using namespace pif::world;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  fixture::DirSource src(std::getenv("PIF_FIXTURE_DIR"));
  TerrainTable terrain;
  static GameState gs;
  static uint8_t mem[World::kMaxSlots * 128 * 1024] alignas(16);
  static World w;
  PIF_EXPECT_EQ(w.init(mem, sizeof mem, &src, &terrain, &gs, &sd, &d), true);
  w.set_home(1, 2, 2, kDown);
  PlayerInput a, idle;
  a.action = true;
  // Without an able Pokémon the trainer battle is skipped (undecided).
  PIF_EXPECT_EQ(w.start(2, 0, 1, kUp), true);
  w.update(a);
  BattleRequest r;
  PIF_EXPECT_EQ(w.take_battle_request(&r), false);
  PIF_EXPECT_EQ(gs.variable(1), 0);
  for (int i = 0; i < 4; ++i) w.update(idle);
  Rng rng;
  Pokemon p;
  PIF_EXPECT_EQ(create_pokemon(d, 2, 10, 1, rng, &p), true);
  p.hp = 3;
  gs.party.add(p);
  PIF_EXPECT_EQ(w.start(2, 0, 1, kUp), true);
  w.update(a);
  PIF_EXPECT_EQ(w.take_battle_request(&r), true);
  PIF_EXPECT_EQ(w.take_battle_request(&r), false);  // handed out once
  PIF_EXPECT_EQ(int(r.kind), int(BattleRequest::Kind::Trainer));
  PIF_EXPECT_EQ(r.trainer_type, symbol_hash("YOUNGSTER"));
  PIF_EXPECT_EQ(std::strcmp(r.trainer_name, "Joey"), 0);
  PIF_EXPECT_EQ(std::strcmp(r.end_speech, "Lost!"), 0);
  PIF_EXPECT_EQ(r.version, 0);
  PIF_EXPECT_EQ(r.can_lose, false);
  w.update(idle);  // the event waits
  PIF_EXPECT_EQ(w.battle_pending(), true);
  w.finish_battle(r, 1);  // won
  PIF_EXPECT_EQ(gs.variable(1), 1);
  w.update(idle);
  PIF_EXPECT_EQ(w.take_battle_request(&r), true);  // the second battle
  PIF_EXPECT_EQ(std::strcmp(r.trainer_name, "Rocky"), 0);
  PIF_EXPECT_EQ(r.version, 1);
  gs.party.mons[0].hp = 0;
  w.finish_battle(r, 2);  // lost: start over
  PIF_EXPECT_EQ(gs.variable(1), 2);
  PIF_EXPECT_EQ(gs.party.mons[0].hp, gs.party.mons[0].stats[kHp]);  // healed
  PIF_EXPECT_EQ(w.message().active, true);
  PIF_EXPECT_EQ(std::strncmp(w.message().text, "You scurry back home", 20), 0);
  PIF_EXPECT_EQ(w.event_running(), true);  // the event gets its result after the message
  w.close_message(-1);
  PIF_EXPECT_EQ(gs.switch_on(1), true);  // STARTING_OVER_SWITCH
  for (int i = 0; i < 120; ++i) w.update(idle);
  PIF_EXPECT_EQ(w.current()->map_id, 1);
  PIF_EXPECT_EQ(w.player().x, 2);
  PIF_EXPECT_EQ(w.event_running(), false);
}

// Two trainers who spot the player at once fight together; a partner is
// registered for the wild pair of the third event (fixture map 3).
PIF_TEST(world_trainer_pairs_and_partners) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  using namespace pif::world;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  fixture::DirSource src(std::getenv("PIF_FIXTURE_DIR"));
  TerrainTable terrain;
  static GameState gs;
  static uint8_t mem[World::kMaxSlots * 128 * 1024] alignas(16);
  static World w;
  PIF_EXPECT_EQ(w.init(mem, sizeof mem, &src, &terrain, &gs, &sd, &d), true);
  Rng rng;
  Pokemon p;
  PIF_EXPECT_EQ(create_pokemon(d, 2, 10, 1, rng, &p), true);
  gs.party.add(p);
  gs.party.add(p);
  PlayerInput left, a, idle;
  left.dir = kLeft;
  a.action = true;
  PIF_EXPECT_EQ(w.start(3, 2, 2, kLeft), true);
  BattleRequest r;
  bool asked = false;
  for (int i = 0; i < 60 && !asked; ++i) {
    w.update(i < 30 && w.player().x == 2 ? left : idle);
    asked = w.take_battle_request(&r);
  }
  PIF_EXPECT_EQ(asked, true);
  PIF_EXPECT_EQ(std::strcmp(r.trainer_name, "Joey"), 0);
  PIF_EXPECT_EQ(std::strcmp(r.end_speech, "Joey lost!"), 0);
  PIF_EXPECT_EQ(std::strcmp(r.second_name, "Rocky"), 0);
  PIF_EXPECT_EQ(std::strcmp(r.second_speech, "Rocky lost!"), 0);
  PIF_EXPECT_EQ(r.second_type, symbol_hash("LEADER_Rocky"));
  PIF_EXPECT_EQ(r.second_version, 1);
  PIF_EXPECT_EQ(r.waited, 1);
  r.settle(false, 4);
  PIF_EXPECT_EQ(int(r.rules.mine), 2);
  PIF_EXPECT_EQ(int(r.rules.foes), 2);
  w.finish_battle(r, 1);
  PIF_EXPECT_EQ(gs.self_switch(3, 1, 0), true);  // Joey's event didn't fight, but he is beaten

  // Alone, one Pokémon left: each trainer battles on their own.
  gs.party.mons[1].hp = 0;
  gs.set_self_switch(3, 1, 0, false);
  PIF_EXPECT_EQ(w.start(3, 2, 2, kLeft), true);
  asked = false;
  for (int i = 0; i < 60 && !asked; ++i) {
    w.update(i < 30 && w.player().x == 2 ? left : idle);
    asked = w.take_battle_request(&r);
  }
  PIF_EXPECT_EQ(asked, true);
  PIF_EXPECT_EQ(r.second_type, 0u);
  PIF_EXPECT_EQ(r.waited, 0);
  w.finish_battle(r, 1);

  PIF_EXPECT_EQ(w.start(3, 2, 1, kUp), true);
  w.update(a);
  PIF_EXPECT_EQ(w.take_battle_request(&r), true);
  PIF_EXPECT_EQ(gs.partner.type, symbol_hash("LEADER_Rocky"));
  PIF_EXPECT_EQ(std::strcmp(gs.partner.name, "Rocky"), 0);
  PIF_EXPECT_EQ(gs.partner.version, 1);
  PIF_EXPECT_EQ(r.species, 2u);
  PIF_EXPECT_EQ(r.more[0], 3u);
  PIF_EXPECT_EQ(r.more_level[0], 6);
  PIF_EXPECT_EQ(r.more[1], 0u);
  PIF_EXPECT_EQ(r.can_run, false);
  PIF_EXPECT_EQ(r.rules.no_money, true);
  r.settle(true, 2);
  PIF_EXPECT_EQ(r.with_partner, true);
  gs.partner.party.add(p);
  gs.partner.party.mons[0].hp = 1;
  w.finish_battle(r, 1);
  PIF_EXPECT_EQ(gs.party.mons[1].hp, p.stats[kHp]);  // everyone rests after a battle with a partner
  PIF_EXPECT_EQ(gs.partner.party.mons[0].hp, p.stats[kHp]);
  w.update(idle);
  PIF_EXPECT_EQ(gs.partner.type, 0u);
}

// pbWildBattleCore and pbTrainerBattleCore: who fights beside whom.
PIF_TEST(world_battle_sizes) {
  using pif::world::BattleRequest;
  auto sizes = [](const char* rule, bool partner, int foes, bool trio = false) {
    BattleRequest r;
    if (rule) r.rules.set_size(rule);
    r.rules.trio = trio;
    r.settle(partner, foes);
    return r.rules.mine * 100 + r.rules.foes * 10 + r.with_partner;
  };
  PIF_EXPECT_EQ(sizes(nullptr, false, 6), 110);
  PIF_EXPECT_EQ(sizes(nullptr, true, 1), 110);  // one foe is left to the player
  PIF_EXPECT_EQ(sizes(nullptr, true, 2), 221);
  PIF_EXPECT_EQ(sizes("double", true, 1), 221);
  PIF_EXPECT_EQ(sizes("triple", false, 3), 330);
  PIF_EXPECT_EQ(sizes("2v3", true, 3), 231);
  PIF_EXPECT_EQ(sizes("double", false, 3, true), 130);  // Giovanni's birds
  PIF_EXPECT_EQ(sizes("single", true, 3), 110);
}

// pbEnterNPCName: the event waits for the app's keyboard; the typed text
// becomes the call's result (here stored in variable 12, the rival's name).
PIF_TEST(world_text_entry_waits_for_the_app) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  using namespace pif::world;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  fixture::DirSource src(std::getenv("PIF_FIXTURE_DIR"));
  TerrainTable terrain;
  static GameState gs;
  static uint8_t mem[World::kMaxSlots * 128 * 1024] alignas(16);
  static World w;
  PIF_EXPECT_EQ(w.init(mem, sizeof mem, &src, &terrain, &gs, &sd, &d), true);
  PlayerInput a, idle;
  a.action = true;
  PIF_EXPECT_EQ(w.start(2, 3, 1, kUp), true);
  w.update(a);
  TextRequest r;
  PIF_EXPECT_EQ(w.take_text_request(&r), true);
  PIF_EXPECT_EQ(w.take_text_request(&r), false);  // handed out once
  PIF_EXPECT_EQ(std::strcmp(r.prompt, "Rival name?"), 0);
  PIF_EXPECT_EQ(std::strcmp(r.initial, "Gary"), 0);
  PIF_EXPECT_EQ(r.min_len, 1);
  PIF_EXPECT_EQ(r.max_len, 7);
  w.update(idle);
  PIF_EXPECT_EQ(w.event_running(), true);
  w.finish_text("Blue");
  for (int i = 0; i < 4; ++i) w.update(idle);
  PIF_EXPECT_EQ(gs.variable_str(12) != nullptr, true);
  if (gs.variable_str(12)) PIF_EXPECT_EQ(std::strcmp(gs.variable_str(12), "Blue"), 0);
  PIF_EXPECT_EQ(w.event_running(), false);
}

// Three-way fusions are species of their own, never a head and a body.
PIF_TEST(mon_triple_fusion_ids) {
  uint16_t body = 0, head = 0;
  PIF_EXPECT_EQ(split_fusion_id(1000019, 576, &body, &head), false);
  PIF_EXPECT_EQ(split_fusion_id(25 * 576 + 6, 576, &body, &head), true);
  PIF_EXPECT_EQ(base_number(1000019), 60020);
  PIF_EXPECT_EQ(base_id(60020), 1000019u);
  PIF_EXPECT_EQ(base_number(25), 25);
  PIF_EXPECT_EQ(base_id(25), 25u);
  Pokemon p;
  p.body = base_number(1000019);
  PIF_EXPECT_EQ(p.species_id(576), 1000019u);
}

PIF_TEST(eggs_come_from_the_parents_and_hatch) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!fixture_data(bytes, pack)) return;
  MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  EggInfo e;
  PIF_EXPECT_EQ(d.egg(3, &e), true);
  PIF_EXPECT_EQ(e.hatch_steps, 3000);
  PIF_EXPECT_EQ(e.baby, 1);  // Rocko evolves from Leafo
  Rng rng;
  Pokemon leafo, birdo, rocko;
  PIF_EXPECT_EQ(create_pokemon(d, 1, 5, 7, rng, &leafo), true);
  PIF_EXPECT_EQ(create_pokemon(d, 2, 5, 9, rng, &birdo), true);
  PIF_EXPECT_EQ(create_pokemon(d, 3, 5, 7, rng, &rocko), true);
  leafo.gender = birdo.gender = 1;
  PIF_EXPECT_EQ(breeding_compat(d, leafo, birdo), 0);
  birdo.gender = 0;
  PIF_EXPECT_EQ(breeding_compat(d, leafo, birdo), 2);  // another trainer's
  PIF_EXPECT_EQ(breeding_compat(d, leafo, rocko), 0);  // no egg group in common
  birdo.moves[1] = d.move_by_hash(symbol_hash("GUST"));
  int fused = 0;
  for (int i = 0; i < 200; ++i) {
    Pokemon egg;
    PIF_EXPECT_EQ(breed(d, leafo, birdo, 7, false, rng, &egg), true);
    PIF_EXPECT_EQ(egg.egg() && !egg.able() && egg.level == 1, true);
    PIF_EXPECT_EQ(std::strcmp(egg.nickname, "Egg"), 0);
    int inherited = 0;
    for (int k = 0; k < kStatCount; ++k) inherited += egg.iv[k] == leafo.iv[k] || egg.iv[k] == birdo.iv[k];
    PIF_EXPECT_EQ(inherited >= 3, true);
    if (egg.fused()) {
      ++fused;
      PIF_EXPECT_EQ(egg.egg_steps, 1500);
      continue;
    }
    PIF_EXPECT_EQ(egg.body, 1);  // the mother's
    PIF_EXPECT_EQ(egg.egg_steps, 1000);
    PIF_EXPECT_EQ(egg.moves[1], birdo.moves[1]);  // Leafo's egg move, from its father
  }
  PIF_EXPECT_EQ(fused > 30 && fused < 100, true);
  Party party;
  Pokemon egg;
  PIF_EXPECT_EQ(create_egg(d, 3, 7, rng, &egg), true);
  party.add(egg);
  PIF_EXPECT_EQ(party.first(), -1);
  party.add(leafo);
  PIF_EXPECT_EQ(party.first(), 1);
  PIF_EXPECT_EQ(party.able_count(), 1);
  PIF_EXPECT_EQ(can_teach(d, party.mons[0], birdo.moves[1]) == TeachCheck::Incompatible, true);
  hatch(d, &party.mons[0], 7, 78, false, rng);
  PIF_EXPECT_EQ(party.able_count(), 2);
  PIF_EXPECT_EQ(party.mons[0].nickname[0], 0);
  PIF_EXPECT_EQ(party.mons[0].memo.hatched_map, 78);
  PIF_EXPECT_EQ(party.mons[0].memo.method == Memo::Egg, true);
}
