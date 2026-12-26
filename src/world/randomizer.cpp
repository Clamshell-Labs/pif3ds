#include "world/randomizer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/symbol.h"
#include "mon/fusion.h"
#include "world/game_state.h"
#include "world/script.h"
#include "world/world.h"

namespace pif::world {
namespace {
constexpr uint32_t h(const char* s) { return symbol_hash(s); }

// LEGENDARIES_LIST (randomizer - encounters.rb).
constexpr uint32_t kLegendaries[] = {
    h("ARTICUNO"), h("ZAPDOS"), h("MOLTRES"), h("MEWTWO"), h("MEW"), h("ENTEI"), h("RAIKOU"), h("SUICUNE"), h("HOOH"),
    h("LUGIA"), h("CELEBI"), h("GROUDON"), h("KYOGRE"), h("RAYQUAZA"), h("DEOXYS"), h("JIRACHI"), h("LATIAS"),
    h("LATIOS"), h("REGIROCK"), h("REGICE"), h("REGISTEEL"), h("REGIGIGAS"), h("DIALGA"), h("PALKIA"), h("GIRATINA"),
    h("DARKRAI"), h("CRESSELIA"), h("ARCEUS"), h("GENESECT"), h("RESHIRAM"), h("ZEKROM"), h("KYUREM"),
    h("MELOETTA_A"), h("MELOETTA_P"), h("NECROZMA"), h("U_NECROZMA"), h("DIANCIE")};
constexpr int kLegendaryTotal = static_cast<int>(sizeof kLegendaries / sizeof *kLegendaries);

// Settings::*_STARTERS: Kanto, Johto, Hoenn, Sinnoh, Kalos; grass, fire, water.
constexpr uint32_t kStarters[5][3] = {{h("BULBASAUR"), h("CHARMANDER"), h("SQUIRTLE")},
                                      {h("CHIKORITA"), h("CYNDAQUIL"), h("TOTODILE")},
                                      {h("TREECKO"), h("TORCHIC"), h("MUDKIP")},
                                      {h("TURTWIG"), h("CHIMCHAR"), h("PIPLUP")},
                                      {h("CHESPIN"), h("FENNEKIN"), h("FROAKIE")}};

// GYM_TYPES_CLASSIC and GYM_TYPES_MODERN. The game means the second one for
// Remix Mode, whose leaders have these types, but asks before the switch can
// be on; here Remix Mode has it.
constexpr uint32_t kGymTypes[2][26] = {
    {h("NORMAL"), h("ROCK"), h("WATER"), h("ELECTRIC"), h("GRASS"), h("POISON"), h("PSYCHIC"), h("FIRE"), h("GROUND"),
     h("FIGHTING"), h("NORMAL"), h("BUG"), h("FLYING"), h("DRAGON"), h("GHOST"), h("ICE"), h("FIGHTING"), h("STEEL"),
     h("ICE"), h("FIGHTING"), h("GHOST"), h("DRAGON"), h("FAIRY"), h("DARK"), h("GHOST"), h("ROCK")},
    {h("NORMAL"), h("STEEL"), h("ICE"), h("FIGHTING"), h("BUG"), h("DARK"), h("FAIRY"), h("PSYCHIC"), h("NORMAL"),
     h("FIGHTING"), h("FAIRY"), h("GRASS"), h("BUG"), h("DRAGON"), h("FIRE"), h("GHOST"), h("GROUND"), h("ELECTRIC"),
     h("WATER"), h("ROCK"), h("POISON"), h("FLYING"), h("FAIRY"), h("DARK"), h("GHOST"), h("DRAGON")}};
constexpr int kGyms = 26, kChampionGym = 999;

// RandomizerUtils.rb: HELD_ITEMS, and what the shuffle leaves alone.
constexpr uint32_t kHeld[] = {
    h("AIRBALLOON"), h("BRIGHTPOWDER"), h("EVIOLITE"), h("FLOATSTONE"), h("DESTINYKNOT"), h("ROCKYHELMET"),
    h("EJECTBUTTON"), h("REDCARD"), h("SHEDSHELL"), h("SMOKEBALL"), h("CHOICEBAND"), h("CHOICESPECS"),
    h("CHOICESCARF"), h("HEATROCK"), h("DAMPROCK"), h("SMOOTHROCK"), h("ICYROCK"), h("LIGHTCLAY"), h("GRIPCLAW"),
    h("BINDINGBAND"), h("BIGROOT"), h("BLACKSLUDGE"), h("LEFTOVERS"), h("SHELLBELL"), h("MENTALHERB"),
    h("WHITEHERB"), h("POWERHERB"), h("ABSORBBULB"), h("CELLBATTERY"), h("LIFEORB"), h("EXPERTBELT"),
    h("METRONOME"), h("MUSCLEBAND"), h("WISEGLASSES"), h("RAZORCLAW"), h("SCOPELENS"), h("WIDELENS"), h("ZOOMLENS"),
    h("KINGSROCK"), h("RAZORFANG"), h("LAGGINGTAIL"), h("QUICKCLAW"), h("FOCUSBAND"), h("FOCUSSASH"), h("FLAMEORB"),
    h("TOXICORB"), h("STICKYBARB"), h("IRONBALL"), h("RINGTARGET"), h("MACHOBRACE"), h("POWERWEIGHT"),
    h("POWERBRACER"), h("POWERBELT"), h("POWERLENS"), h("POWERBAND"), h("POWERANKLET"), h("LAXINCENSE"),
    h("FULLINCENSE"), h("LUCKINCENSE"), h("PUREINCENSE"), h("SEAINCENSE"), h("WAVEINCENSE"), h("ROSEINCENSE"),
    h("ODDINCENSE"), h("ROCKINCENSE"), h("CHARCOAL"), h("MYSTICWATER"), h("MAGNET"), h("HARDSTONE"),
    h("SILVERPOWDER"), h("TWISTEDSPOON"), h("SHARPBEAK"), h("POISONBARB"), h("BLACKBELT"), h("NEVERMELTICE"),
    h("MIRACLESEED"), h("SILKSCARF"), h("METALCOAT"), h("BLACKGLASSES"), h("DRAGONFANG"), h("SPELLTAG"),
    h("FIREGEM"), h("WATERGEM"), h("ELECTRICGEM"), h("GRASSGEM"), h("ICEGEM"), h("FIGHTINGGEM"), h("POISONGEM"),
    h("GROUNDGEM"), h("FLYINGGEM"), h("PSYCHICGEM"), h("BUGGEM"), h("ROCKGEM"), h("GHOSTGEM"), h("DRAGONGEM"),
    h("DARKGEM"), h("STEELGEM"), h("NORMALGEM"), h("CHERIBERRY"), h("CHESTOBERRY"), h("PECHABERRY"),
    h("RAWSTBERRY"), h("ASPEARBERRY"), h("LEPPABERRY"), h("ORANBERRY"), h("PERSIMBERRY"), h("LUMBERRY"),
    h("SITRUSBERRY"), h("FIGYBERRY"), h("WIKIBERRY"), h("MAGOBERRY"), h("AGUAVBERRY"), h("IAPAPABERRY"),
    h("OCCABERRY"), h("PASSHOBERRY"), h("WACANBERRY"), h("RINDOBERRY"), h("YACHEBERRY"), h("CHOPLEBERRY"),
    h("KEBIABERRY"), h("SHUCABERRY"), h("COBABERRY"), h("PAYAPABERRY"), h("TANGABERRY"), h("CHARTIBERRY"),
    h("KASIBBERRY"), h("HABANBERRY"), h("COLBURBERRY"), h("BABIRIBERRY"), h("CHILANBERRY"), h("LIECHIBERRY"),
    h("GANLONBERRY"), h("SALACBERRY"), h("PETAYABERRY"), h("APICOTBERRY"), h("LANSATBERRY"), h("STARFBERRY"),
    h("ENIGMABERRY"), h("MICLEBERRY"), h("CUSTAPBERRY"), h("JABOCABERRY"), h("ROWAPBERRY"), h("FAIRYGEM"),
    h("ROSELIBERRY")};
constexpr uint32_t kNeverShuffled[] = {h("COVERFOSSIL"), h("PLUMEFOSSIL"), h("ACCURACYUP"), h("DAMAGEUP"),
                                       h("ANCIENTSTONE"), h("ODDKEYSTONE_FULL"), h("DEVOLUTIONSPRAY"),
                                       h("INVISIBALL"), h("DEBUGCANDY"), h("DNASPLICERS"), h("POKEBALL"),
                                       h("DYNAMITE"), h("PINKANBERRY"), h("TM94")};
constexpr uint32_t kMachineCut = h("TM94");  // NON_RANDOMIZE_ITEMS that is a TM

constexpr int kFieldTm = 3, kFieldHm = 4, kKeyItem = 6;  // GameData::Item field_use and type
constexpr int kTries = 4000;

uint32_t mix(uint32_t a, uint32_t b) {
  uint32_t x = a ^ (b + 0x9E3779B9u + (a << 6) + (a >> 2));
  x ^= x >> 16, x *= 0x85EBCA6Bu;
  x ^= x >> 13, x *= 0xC2B2AE35u;
  return x ^ x >> 16;
}
mon::Rng rng_of(uint32_t seed, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) {
  mon::Rng r;
  r.state = mix(mix(mix(seed, a), b), c) | 1u;
  return r;
}
}  // namespace

const char* game_mode_name(GameMode m) {
  static const char* const kNames[kGameModes] = {"Classic", "Remix", "Expert", "Randomized", "Legendary"};
  return kNames[static_cast<int>(m)];
}

const char* const kStarterSetNames[kStarterSets] = {"Kanto", "Johto", "Hoenn", "Sinnoh", "Kalos", "Mixed"};

void set_starter_set(GameState& gs, int set) {
  static constexpr int kSwitch[kStarterSets] = {kSwKantoStarters,  kSwJohtoStarters, kSwHoennStarters,
                                                kSwSinnohStarters, kSwKalosStarters, kSwMixedStarters};
  for (int i = 0; i < kStarterSets; ++i) gs.set_switch(kSwitch[i], i == set);
}

GameMode game_mode(const GameState& gs) {
  if (gs.switch_on(kSwLegendary)) return GameMode::Legendary;
  if (gs.switch_on(kSwRandomizedMode) || gs.switch_on(kSwEverRandomized)) return GameMode::Randomized;
  if (gs.switch_on(kSwRemix)) return GameMode::Remix;
  if (gs.switch_on(kSwExpert)) return GameMode::Expert;
  return GameMode::Classic;
}

void apply_game_mode(GameState& gs, GameMode m, uint32_t seed) {
  gs.modes.reseed(seed);
  auto set = [&](std::initializer_list<int> list) {
    for (int s : list) gs.set_switch(s, true);
  };
  for (int s : {kSwRemix, kSwExpert, kSwRandomizedMode, kSwEverRandomized, kSwLegendary, kSwWild, kSwWildGlobal,
                kSwWildArea, kSwWildCustoms, kSwFuseEverything, kSwLegendaries, kSwTrainers, kSwTrainersCustoms,
                kSwGymsSeparately, kSwGymCustoms, kSwGymPersist, kSwGymEachBattle, kSwGymTypes, kSwStarters,
                kSwStartersFirstStage, kSwStatics, kSwGifts, kSwItemsGeneral, kSwGoods, kSwItemsMapped, kSwFoundItems,
                kSwGivenItems, kSwShopItems, kSwTms, kSwFoundTms, kSwGivenTms, kSwHeldItems})
    gs.set_switch(s, false);
  gs.set_variable(kVarGym, 0);
  if (m != GameMode::Classic && m != GameMode::Expert) gs.set_variable(kVarGym, -1);
  gs.set_variable(kVarWildRange, 25);
  gs.set_variable(kVarTrainerRange, 25);
  switch (m) {
    case GameMode::Classic: break;
    case GameMode::Remix: set({kSwRemix}); break;
    case GameMode::Expert: set({kSwExpert}); break;
    case GameMode::Randomized:
      set({kSwRandomizedMode, kSwEverRandomized, kSwWild, kSwWildGlobal, kSwTrainers, kSwGymsSeparately,
           kSwGymEachBattle, kSwStarters, kSwStartersFirstStage, kSwStatics, kSwGifts, kSwItemsGeneral, kSwGoods,
           kSwItemsMapped, kSwFoundItems});
      break;
    case GameMode::Legendary:  // initializeLegendaryMode; the eggs come with the world
      set({kSwLegendary, kSwEverRandomized, kSwTrainers, kSwGymsSeparately, kSwGymPersist});
      break;
  }
}

bool Randomizer::on(int sw) const { return gs_ && gs_->switch_on(sw); }

int Randomizer::total(uint32_t species) const {
  mon::Species s;
  if (!mons_ || !mon::compose_id(*mons_, species, &s)) return -1;
  int n = 0;
  for (uint8_t b : s.base) n += b;
  return n;
}

bool Randomizer::has_type(uint32_t species, uint32_t type) const {
  mon::Species s;
  return mons_ && mon::compose_id(*mons_, species, &s) &&
         (mons_->type_hash(s.type1) == type || mons_->type_hash(s.type2) == type);
}

int Randomizer::groups(uint32_t species) const {
  uint16_t part[2] = {static_cast<uint16_t>(species), 0};
  mon::split_fusion_id(species, mons_->nb_pokemon(), &part[0], &part[1]);
  int all = 0;
  mon::EggInfo e;
  for (uint16_t p : part)
    if (p && mons_->egg(p, &e)) all |= e.groups;
  return all;
}

bool Randomizer::drawn(uint32_t species) const {
  uint16_t body, head;
  return sprites_ && mon::split_fusion_id(species, mons_->nb_pokemon(), &body, &head) && sprites_->drawn(body, head);
}

void Randomizer::summary(char* out, size_t cap) const {
  const bool wild = on(kSwWild), items = on(kSwItemsGeneral);
  const struct {
    bool on;
    const char* name;
  } kAll[] = {{wild, on(kSwWildArea) ? "Pok\xC3\xA9mon by area" : "Pok\xC3\xA9mon"},
              {wild && on(kSwFuseEverything), "all fused"},
              {on(kSwStarters), "starters"},
              {on(kSwTrainers), "trainers"},
              {on(kSwTrainers) && on(kSwGymTypes), "gym types"},
              {items && (on(kSwFoundItems) || on(kSwGivenItems)), "items"},
              {items && (on(kSwFoundTms) || on(kSwGivenTms)), "TMs"},
              {items && on(kSwShopItems), "shops"},
              {on(kSwHeldItems), "held items"}};
  size_t n = 0;
  if (cap) out[0] = 0;
  for (const auto& a : kAll) {
    if (!a.on || n >= cap) continue;
    n += static_cast<size_t>(std::snprintf(out + n, cap - n, "%s%s", n ? ", " : "Randomized: ", a.name));
  }
  if (cap && !n) std::snprintf(out, cap, "Nothing is randomized.");
}

int Randomizer::legendary_count() { return kLegendaryTotal; }
uint16_t Randomizer::legendary_at(int i) const {
  return mons_ && i >= 0 && i < kLegendaryTotal ? mons_->species_by_hash(kLegendaries[i]) : 0;
}

bool Randomizer::legendary(const mon::MonData& mons, uint32_t species) {
  uint16_t part[2] = {static_cast<uint16_t>(species), 0};
  mon::split_fusion_id(species, mons.nb_pokemon(), &part[0], &part[1]);
  for (uint16_t p : part) {
    mon::BaseSpecies s;
    if (!p || !mons.species(p, &s)) continue;
    if (std::find(std::begin(kLegendaries), std::end(kLegendaries), s.hash) != std::end(kLegendaries)) return true;
  }
  return false;
}

// getNewSpecies and get_randomized_bst_hash: anything goes until one has about
// the same stat total. The range widens as tries fail, so there is always one.
uint32_t Randomizer::pick(mon::Rng rng, uint32_t species, const Rules& r) const {
  if (!mons_ || !species || species >= mon::kTripleId) return species;
  const int nb = mons_->nb_pokemon();
  const int want = total(species);
  if (want < 0) return species;
  const bool special = legendary(*mons_, species);
  const int own_groups = r.egg_groups ? groups(species) : 0;
  const int most = r.fusions ? nb * nb + nb : nb;
  int range = r.range;
  uint32_t near = species;  // the closest try, in case none fits
  int off = 100000;
  for (int i = 1; i <= kTries; ++i) {
    const uint32_t s = static_cast<uint32_t>(rng.below(most)) + 1;
    if (r.customs && s <= static_cast<uint32_t>(nb)) continue;
    const int t = total(s);
    if (t < 0) continue;
    if (r.type && !has_type(s, r.type)) continue;
    if (i % 10 == 0) range += 5;
    const int d = std::abs(t - want);
    if (d > range && d >= off) continue;
    const bool leg = legendary(*mons_, s);
    if (special ? !leg : leg && !r.legendaries) continue;
    if (own_groups && !(own_groups & groups(s))) continue;
    if (r.customs && !drawn(s)) continue;
    if (d <= range) return s;
    near = s;
    off = d;
  }
  return near;
}

uint32_t Randomizer::mapped(uint32_t species) const {
  if (!mons_ || !gs_ || species > static_cast<uint32_t>(mons_->nb_pokemon())) return species;
  Rules r;
  r.range = std::max<int>(gs_->variable(kVarWildRange), 1);
  r.fusions = on(kSwFuseEverything);
  r.customs = r.fusions && on(kSwWildCustoms);
  r.legendaries = on(kSwLegendaries);
  return pick(rng_of(gs_->modes.seed[Modes::kWild], species), species, r);
}

bool Randomizer::wild_area() const { return on(kSwWild) && on(kSwWildArea); }
bool Randomizer::wild_global() const { return on(kSwWild) && !on(kSwWildArea); }

uint32_t Randomizer::area(int map, int type, int index, uint32_t species) const {
  Rules r;
  r.range = gs_->variable(kVarWildRange);
  r.fusions = on(kSwFuseEverything);
  r.customs = r.fusions && on(kSwWildCustoms);
  r.legendaries = on(kSwLegendaries);
  return pick(rng_of(gs_->modes.seed[Modes::kWild], static_cast<uint32_t>(map) << 8 | static_cast<uint32_t>(type),
                     static_cast<uint32_t>(index) + 1),
              species, r);
}

uint32_t Randomizer::gift(uint32_t species) const {
  return on(kSwGifts) && on(kSwWild) && !on(kSwDontRandomize) ? mapped(species) : species;
}

uint32_t Randomizer::static_encounter(uint32_t species) const {
  return on(kSwStatics) && on(kSwWild) ? mapped(species) : species;
}

uint32_t Randomizer::reversed(uint32_t species) const {
  uint16_t body, head;
  if (!on(kSwReversed) || !mons_ || species >= mon::kTripleId ||
      !mon::split_fusion_id(species, mons_->nb_pokemon(), &body, &head))
    return species;
  return static_cast<uint32_t>(head) * static_cast<uint32_t>(mons_->nb_pokemon()) + body;
}

uint32_t Randomizer::gym_type(int gym) const {
  if (gym < 0 || gym >= kGyms) return 0;
  const uint32_t* types = kGymTypes[on(kSwRemix) ? 1 : 0];
  if (!on(kSwTrainers) || !on(kSwGymTypes)) return types[gym];
  int order[kGyms];
  for (int i = 0; i < kGyms; ++i) order[i] = i;
  mon::Rng rng = rng_of(gs_->modes.seed[Modes::kGymTypes]);
  for (int i = kGyms - 1; i > 0; --i) std::swap(order[i], order[rng.below(i + 1)]);
  return types[order[gym]];
}

uint32_t Randomizer::trainer(uint32_t type, const char* name, int version, int index, uint32_t species,
                             uint32_t salt) const {
  if (!mons_ || !on(kSwTrainers) || on(kSwFirstRivalBattle) || on(kSwDontRandomize) || species >= mon::kTripleId)
    return species;
  const uint32_t who = mix(mix(type, symbol_hash(name)), static_cast<uint32_t>(version) << 8 | static_cast<uint32_t>(index));
  const uint32_t* seeds = gs_->modes.seed;
  const int gym = gs_->variable(kVarGym);
  const bool in_gym = gym != -1 && on(kSwGymsSeparately);
  if (on(kSwLegendary)) return legendary_fusion(rng_of(seeds[Modes::kTrainers], who), species, in_gym);
  Rules r;
  r.range = gs_->variable(kVarTrainerRange);
  if (!in_gym) {
    r.customs = on(kSwTrainersCustoms);
    r.egg_groups = true;  // pbShuffleTrainers always asks for it
    return pick(rng_of(seeds[Modes::kTrainers], who), species, r);
  }
  // replace_species_to_randomized_gym: of the gym's type, or for the Champion
  // of any type but fully evolved.
  const mon::Rng rng = rng_of(seeds[Modes::kTrainers], who, 0x47594Du, on(kSwGymEachBattle) ? salt : 0);
  r.customs = on(kSwGymCustoms);
  if (gym == kChampionGym) {
    r.legendaries = on(kSwLegendaries);
    return evolved(rng, pick(rng, species, r));
  }
  r.type = gym_type(gym);
  return r.type ? pick(rng, species, r) : species;
}

// convert_species_to_legendary: a legendary Pokémon takes one half's place,
// in a fusion someone drew. In a gym the half with the gym's type stays.
uint32_t Randomizer::legendary_fusion(mon::Rng rng, uint32_t species, bool gym) const {
  const uint32_t nb = static_cast<uint32_t>(mons_->nb_pokemon());
  uint16_t body = static_cast<uint16_t>(species), head = 0;
  const bool fused = mon::split_fusion_id(species, static_cast<int>(nb), &body, &head);
  int keep = -1;  // 0 the body, 1 the head
  if (const uint32_t type = gym && fused ? gym_type(gs_->variable(kVarGym)) : 0) {
    const bool b = has_type(body, type), hd = has_type(head, type);
    if (b != hd) keep = b ? 0 : 1;
  }
  uint32_t last = species;
  for (int i = 0; i < 200; ++i) {
    const uint16_t leg = legendary_at(rng.below(kLegendaryTotal));
    const int stays = keep >= 0 && i < 40 ? keep : rng.below(2);
    if (!leg) continue;
    const uint32_t s = fused ? (stays == 0 ? body * nb + leg : leg * nb + head)
                             : (stays == 0 ? body * nb + leg : leg * nb + body);
    if (drawn(s) || !sprites_) return s;
    last = s;
  }
  return last;
}

uint32_t Randomizer::baby(uint32_t species) const {
  uint16_t body = static_cast<uint16_t>(species), head = 0;
  const bool fused = mon::split_fusion_id(species, mons_->nb_pokemon(), &body, &head);
  auto first = [&](uint16_t p) -> uint16_t {
    mon::EggInfo e;
    return mons_->egg(p, &e) && e.plain_baby ? e.plain_baby : p;
  };
  return fused ? static_cast<uint32_t>(first(body)) * mons_->nb_pokemon() + first(head) : first(body);
}

uint32_t Randomizer::evolved(mon::Rng rng, uint32_t species) const {
  for (int i = 0; i < 4; ++i) {
    mon::Species s;
    if (!mon::compose_id(*mons_, species, &s)) break;
    const int n = mon::evolution_total(s);
    if (n == 0) break;
    species = mon::evolution_at(*mons_, s, rng.below(n)).target;
  }
  return species;
}

uint32_t Randomizer::starter(int index) const {
  if (!mons_ || index < 0 || index > 2) return 0;
  const uint32_t nb = static_cast<uint32_t>(mons_->nb_pokemon());
  mon::Rng rng = rng_of(gs_ ? gs_->modes.seed[Modes::kWild] : 1, 0x53544152u, static_cast<uint32_t>(index));
  if (on(kSwLegendary)) {
    const uint32_t body = mons_->species_by_hash(kStarters[rng.below(5)][index]);
    return body * nb + legendary_at(rng.below(kLegendaryTotal));
  }
  if (on(kSwStarters)) {
    const uint32_t s = mapped(mons_->species_by_hash(kStarters[0][index]));
    return on(kSwStartersFirstStage) ? baby(s) : s;
  }
  int set = 0;
  if (on(kSwJohtoStarters)) set = 1;
  else if (on(kSwKantoStarters)) set = 0;
  else if (on(kSwHoennStarters)) set = 2;
  else if (on(kSwSinnohStarters)) set = 3;
  else if (on(kSwKalosStarters)) set = 4;
  else if (on(kSwMixedStarters)) set = rng.below(5);
  return mons_->species_by_hash(kStarters[set][index]);
}

uint32_t Randomizer::rival_starter(int body, int head) const {
  const uint32_t b = starter(body), hd = starter(head);
  if (!mons_ || !b || !hd) return 0;
  const uint32_t nb = static_cast<uint32_t>(mons_->nb_pokemon());
  // Starters that are fusions already can't be fused: the rival has the first.
  const uint32_t s = b > nb || hd > nb ? b : b * nb + hd;
  return on(kSwStartersFirstStage) ? baby(s) : s;
}

uint16_t Randomizer::held_item(mon::Rng& rng) const {
  return mons_ ? mons_->item_number(kHeld[rng.below(static_cast<int>(sizeof kHeld / sizeof *kHeld))]) : 0;
}

const Randomizer::Permutation& Randomizer::permutation(bool tms) const {
  Permutation& p = perm_[tms];
  const uint32_t seed = gs_->modes.seed[tms ? Modes::kTms : Modes::kItems];
  if (p.ready && p.seed == seed) return p;
  p.ready = true;
  p.seed = seed;
  p.count = 0;
  for (int i = 0; items_ && i < items_->item_total() && p.count < Permutation::kMax; ++i) {
    const uint32_t item = items_->item_at(i);
    ScriptData::ItemInfo info;
    if (!items_->item_info(item, &info)) continue;
    if (tms ? info.field_use != kFieldTm : info.field_use == kFieldTm || info.field_use == kFieldHm || info.type == kKeyItem)
      continue;
    if (!tms && std::find(std::begin(kNeverShuffled), std::end(kNeverShuffled), item) != std::end(kNeverShuffled)) continue;
    p.from[p.count] = p.to[p.count] = static_cast<uint16_t>(i);
    ++p.count;
  }
  mon::Rng rng = rng_of(seed);
  for (int i = p.count - 1; i > 0; --i) std::swap(p.to[i], p.to[rng.below(i + 1)]);
  return p;
}

uint32_t Randomizer::item(uint32_t hash, Source from) const {
  if (!items_ || !on(kSwItemsGeneral)) return hash;
  ScriptData::ItemInfo info;
  if (!items_->item_info(hash, &info)) return hash;
  const bool tm = info.field_use == kFieldTm;
  // pbItemBall, pbReceiveItem and replaceShopStockWithRandomized.
  switch (from) {
    case Source::Found:
      if (!on(tm ? kSwFoundTms : kSwFoundItems)) return hash;
      break;
    case Source::Given:
      if (!on(tm ? kSwGivenTms : kSwGivenItems)) return hash;
      break;
    case Source::Shop:
      if (!on(kSwShopItems) || tm) return hash;
      break;
  }
  if (tm && hash == kMachineCut) return hash;
  const Permutation& p = permutation(tm);
  for (int i = 0; i < p.count; ++i) {
    if (items_->item_at(p.from[i]) != hash) continue;
    const uint32_t to = items_->item_at(p.to[i]);
    if (from == Source::Shop && (!items_->item_info(to, &info) || info.price == 0 || to == h("RARECANDY"))) return hash;
    return to;
  }
  return hash;
}

}  // namespace pif::world
