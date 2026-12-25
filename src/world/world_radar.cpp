#include <algorithm>
#include <cstdio>

#include "core/symbol.h"
#include "world/world.h"

// The Poké Radar (013_Items/005_Item_PokeRadar.rb), as it works in Kanto: no
// battery, and it names the Pokémon of the route in a message where the PC
// game has a banner.
namespace pif::world {

namespace {
constexpr uint32_t h(const char* s) { return symbol_hash(s); }
constexpr int kLightRed = 17, kLightGreen = 18;       // POKERADAR_LIGHT_ANIMATION_*_ID
constexpr int kRustle[] = {kAnimGrass, 5, 6};         // RUSTLE_*_ANIMATION_ID: normal, vigorous, shiny
constexpr int kShinyChance = 16, kMaxChain = 40;

// Settings::POKE_RADAR_ENCOUNTERS: found half of the time in vigorously
// shaking grass once everything else on the route has been seen.
struct Rare {
  uint16_t map;
  uint32_t species;
  uint8_t lo, hi;
};
constexpr Rare kRare[] = {
    {78, h("FLETCHLING"), 2, 5}, {86, h("FLETCHLING"), 2, 5}, {90, h("FLETCHLING"), 2, 5},
    {491, h("SHROOMISH"), 2, 5}, {490, h("BUDEW"), 4, 9}, {106, h("NINCADA"), 8, 10}, {12, h("TOGEPI"), 10, 10},
    {16, h("SLAKOTH"), 12, 15}, {413, h("DRIFLOON"), 17, 20}, {409, h("SHINX"), 17, 18}, {495, h("ARON"), 12, 15},
    {351, h("ARON"), 12, 15}, {154, h("KLINK"), 14, 17}, {155, h("NINCADA"), 12, 15}, {159, h("COTTONEE"), 22, 25},
    {437, h("COTTONEE"), 22, 25}, {437, h("JOLTIK"), 22, 25}, {440, h("JOLTIK"), 22, 25},
    {444, h("SOLOSIS"), 22, 25}, {438, h("NATU"), 22, 25}, {146, h("KLEFKI"), 22, 25}, {517, h("FERROSEED"), 22, 25},
    {445, h("BAGON"), 20, 20}, {484, h("AXEW"), 20, 20}, {485, h("DEINO"), 20, 20}, {486, h("LARVITAR"), 20, 20},
    {487, h("JANGMOO"), 20, 20}, {59, h("DUNSPARCE"), 25, 30}, {171, h("BIDOOF"), 2, 5}, {143, h("RIOLU"), 25, 25},
    {8, h("BUNEARY"), 12, 13}, {145, h("ABSOL"), 30, 35}, {147, h("ABSOL"), 30, 35}, {311, h("BIDOOF"), 5, 5},
    {284, h("LUXIO"), 40, 45}, {288, h("VIGOROTH"), 40, 45}, {342, h("GOLETT"), 40, 45},
    {261, h("BELLOSSOM"), 45, 50}, {262, h("BIBAREL"), 45, 50}, {265, h("KIRLIA"), 25, 30},
    {254, h("SMEARGLE"), 25, 30}, {267, h("SUDOWOODO"), 25, 30}, {500, h("FOMANTIS"), 30, 30},
    {266, h("BRELOOM"), 30, 30}, {670, h("WEAVILE"), 50, 50}, {528, h("PYUKUMUKU"), 20, 20},
    {690, h("OCTILLERY"), 32, 45}, {561, h("FLETCHINDER"), 32, 45}, {562, h("NINJASK"), 45, 50},
    {603, h("KECLEON"), 45, 50}, {654, h("WHIMSICOTT"), 32, 45}, {559, h("SCRAGGY"), 32, 45},
};
constexpr int kRarePercent = 50;

bool grass(uint32_t flags) { return (flags & kLandWildEncounters) && (flags & kShowsGrassRustle); }
}  // namespace

void World::cancel_radar() {
  if (radar_.repel) gs_->repel = 0;
  radar_ = Radar{};
}

// listPokemonInCurrentRoute: how many of the kinds here were never seen.
int World::radar_unseen(int type) const {
  int n = 0;
  encounters_.each_species(type, [&](uint32_t species) { n += !gs_->dex_seen(species); });
  return n;
}

// pbUsePokeRadar
void World::use_radar() {
  const EncounterContext c = encounter_context();
  const int type = encounters_.encounter_type(c);
  if (type < 0) return say("Can't use that here.");
  const int unseen = radar_unseen(type);
  const bool all_seen = unseen == 0 && encounters_.has_land() && grass(c.terrain_flags);
  char text[MessageState::kTextLen];
  int n = 0;
  auto add = [&](const char* s) {
    if (n < static_cast<int>(sizeof text)) n += std::snprintf(text + n, sizeof text - static_cast<size_t>(n), "%s", s);
  };
  int seen = 0;
  add("Pok\xC3\xA9mon here: ");
  encounters_.each_species(type, [&](uint32_t species) {
    mon::Species s;
    if (!gs_->dex_seen(species) || !mons_ || !mon::compose_id(*mons_, species, &s)) return;
    if (seen++) add(", ");
    add(s.name);
  });
  if (unseen) {
    char more[48];
    std::snprintf(more, sizeof more, "%s%d you haven't seen yet", seen ? " and " : "", unseen);
    add(more);
  }
  add(".");
  bool rare = false;
  for (const Rare& r : kRare) rare |= r.map == current_map();
  if (all_seen && rare) add(" Something rare could be hiding in the grass!");
  animate_tile(all_seen ? kLightGreen : kLightRed, current_, player_.x, player_.y, 3);
  radar_.on = true;
  say(text, Field::Radar);
}

// pbPokeRadarHighlightGrass: one tile of each ring around the player may shake.
void World::shake_grass(bool tell) {
  radar_.grass_n = 0;
  const MapData& m = slots_[current_].map;
  for (int i = 0; i < Radar::kRings; ++i) {
    const int r = random((i + 1) * 8);
    int x = player_.x, y = player_.y;
    if (r <= (i + 1) * 2) {
      x += r - i - 1;
      y -= i + 1;
    } else if (r <= (i + 1) * 6 - 2) {
      x += r % 2 ? -i - 1 : i + 1;
      y += (r - 1 - (i + 1) * 2) / 2 - i;
    } else {
      x += r - i - (i + 1) * 6;
      y += i + 1;
    }
    if (x < 0 || y < 0 || x >= m.width() || y >= m.height() || !grass(terrain_at(x, y))) continue;
    int rarity = random(100) < 25 ? 1 : 0;
    if (radar_.chain > 0) {
      const int v = 0xFFFF / std::max(65536 / kShinyChance - std::min(radar_.chain, kMaxChain) * 200, 200);
      if (random(65536) / v == 0) rarity = 2;
    }
    radar_.grass[radar_.grass_n++] = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<uint8_t>(i),
                                      static_cast<uint8_t>(rarity)};
    animate_tile(kRustle[rarity], current_, x, y, 1);
  }
  if (radar_.grass_n) return;
  cancel_radar();
  if (tell) say("Nothing happened...");
}

const World::Radar::Grass* World::shaking_grass() const {
  for (int i = 0; radar_.on && i < radar_.grass_n; ++i)
    if (radar_.grass[i].x == player_.x && radar_.grass[i].y == player_.y) return &radar_.grass[i];
  return nullptr;
}

// Events.onStepTaken: leaving the grass switches it off.
void World::step_radar() {
  if (radar_.on && !grass(terrain_at(player_.x, player_.y))) cancel_radar();
}

// The radar's EncounterModifier. True when it chose the Pokémon.
bool World::radar_encounter(int type, WildEncounter* e) {
  if (!radar_.on) return false;
  const Radar::Grass* g = shaking_grass();
  if (type < kEncLand || type >= kEncCave || gs_->partner.type) {
    cancel_radar();
    return false;
  }
  if (!g) {
    if (gs_->repel <= 0) cancel_radar();
    return false;
  }
  const EncounterContext c = encounter_context();
  if (radar_.chain > 0) {
    if (g->rarity == 2 || random(100) < 86 + g->ring * 4 + radar_.chain / 4) {
      e->species = radar_.species;
      e->level = radar_.level;
      e->shiny = g->rarity == 2;
    } else {
      for (int i = 0; i < 100 && e->species == radar_.species; ++i) encounters_.choose(type, c, e);
      cancel_radar();
    }
    return true;
  }
  // pbPokeRadarGetEncounter
  if (g->rarity > 0 && radar_unseen(type) == 0) {
    int roll = random(100);
    for (const Rare& r : kRare) {
      const uint32_t species = r.map == current_map() && mons_ ? mons_->species_by_hash(r.species) : 0;
      if (!species || (roll -= kRarePercent) >= 0) continue;
      e->species = species;
      e->level = r.lo + random(r.hi - r.lo + 1);
      return true;
    }
  }
  encounters_.choose(type, c, e, g->rarity + 1);
  return true;
}

// Events.onWildBattleEnd: the same kind again keeps the chain going.
void World::radar_battle_over(uint32_t species, int level, int decision) {
  if (!radar_.on) return;
  if ((decision != 1 && decision != 4) || (radar_.chain > 0 && species != radar_.species)) return cancel_radar();
  radar_.species = species;
  radar_.level = level;
  radar_.chain = std::min(radar_.chain + 1, kMaxChain);
  shake_grass(false);
}

}  // namespace pif::world
