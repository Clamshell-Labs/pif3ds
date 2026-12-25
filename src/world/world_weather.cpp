// Weather on the map (001_Overworld.rb) and the Pokémon that roam with it
// (005_Overworld_RoamingPokemon.rb, Settings::ROAMING_SPECIES).
#include <cstdio>
#include <cstring>
#include <iterator>

#include "audio/pack.h"
#include "core/symbol.h"
#include "world/world.h"

namespace pif::world {

namespace {
struct Area {
  int16_t map;
  const char* name;
  int16_t next[4];  // 0 = none
};
constexpr Area kJohto[] = {
    {262, "Route 30", {261, 311}},      {311, "Route 29", {262, 312}},   {312, "Route 46", {311}},
    {261, "Route 31", {262, 288, 267}}, {288, "Route 32", {261, 267, 285}},
    {267, "Route 36", {261, 288, 300, 254}}, {284, "Route 33", {288, 266, 285}}, {300, "National Park", {267, 254}},
    {254, "Route 35", {300, 265}},      {266, "Ilex Forest", {284, 265}}, {265, "Route 34", {266, 254}},
    {285, "Union Cave", {284, 288}}};
constexpr Area kSevii[] = {
    {528, "Treasure Beach", {526}},          {526, "Knot Island", {528, 559}},
    {559, "Kindle Road", {526, 561, 564}},   {561, "Mt. Ember", {559}},
    {564, "Brine Road", {559, 562, 563, 594}}, {562, "Boon Island", {564}},
    {563, "Kin Island", {564, 600}},         {594, "Water Labyrinth", {564, 566, 603}},
    {600, "Bond Bridge", {563, 619}},        {619, "Berry Forest", {600}},
    {566, "Resort Gorgeous", {594, 603}},    {603, "Chrono Island", {566, 594}}};

enum class Method : uint8_t { Any, Walking, Fishing };
struct Roamer {
  uint16_t body, head;  // head 0 = not a fusion
  uint8_t level;
  int16_t game_switch;
  Method method;
  const char* bgm;
  const Area* areas;
  uint8_t area_count;
  Weather weather;
};
constexpr const char* kBirds = "Legendary Birds";
constexpr Roamer kRoamers[GameState::kRoamers] = {
    {244, 0, 50, 350, Method::Walking, kBirds, kJohto, std::size(kJohto), Weather::Sunny},  // Entei
    {245, 243, 50, 341, Method::Walking, kBirds, kJohto, std::size(kJohto), Weather::Storm},  // Suicune/Raikou
    {379, 378, 50, 602, Method::Any, kBirds, kSevii, std::size(kSevii), Weather::StrongWinds},  // Latios/Latias
    {378, 379, 50, 602, Method::Any, kBirds, kSevii, std::size(kSevii), Weather::StrongWinds},
    {394, 0, 15, 4, Method::Fishing, "Pokemon HeartGold and SoulSilver - Wild Pokemon Battle (Kanto)", kSevii,
     std::size(kSevii), Weather::Rain}};  // Feebas

const Area* area_of(const Roamer& r, int map) {
  for (int i = 0; i < r.area_count; ++i)
    if (r.areas[i].map == map) return &r.areas[i];
  return nullptr;
}
// The roamer's map, or one with its name in the same region that has wild Pokémon.
bool same_place(int roamer_map, int map) { return roamer_map == map || (roamer_map == 561 && map >= 752 && map <= 754); }
}  // namespace

void World::set_weather(int type, int power) {
  gs_->weather = type > 0 && type < kWeatherCount ? static_cast<Weather>(type) : Weather::None;
  gs_->weather_power = static_cast<uint8_t>(power < 0 ? 0 : power > 10 ? 10 : power);
  gs_->touch();
}

// Events.onMapChanging and onMapChange, once the player is on another map.
void World::check_map_change() {
  const MapSlot* s = current();
  if (!s || s->map_id == weather_map_) return;
  const int old = weather_map_;
  const bool had = weather_defined_, same_name = std::strcmp(weather_name_, s->map.name()) == 0;
  weather_map_ = s->map_id;
  weather_defined_ = s->map.weather() > 0;
  std::snprintf(weather_name_, sizeof weather_name_, "%s", s->map.name());
  if (old == 0) return;  // a game just started or loaded
  if (!weather_defined_) set_weather(0, 0);
  else if (!same_name || !had) {
    if (had) set_weather(0, 0);
    if (random(100) < s->map.weather_chance()) set_weather(s->map.weather(), 3);
  }
  if (same_name) return;
  roam();
  gs_->roamed_already = false;
}

bool World::is_roaming(int i) const {
  return gs_->switch_on(kRoamers[i].game_switch) && gs_->roamers[i].state != GameState::RoamerState::Gone;
}

// pbRoamPokemon: each moves on half of the time, then brings its weather.
void World::roam() {
  for (int i = 0; i < GameState::kRoamers; ++i) {
    const Roamer& r = kRoamers[i];
    GameState::Roamer& at = gs_->roamers[i];
    const Area* a = area_of(r, at.map);
    if (!a) at.map = static_cast<uint16_t>((a = &r.areas[random(r.area_count)])->map);
    if (!gs_->switch_on(r.game_switch)) continue;
    int choices[5], n = 0;
    for (int16_t m : a->next)
      if (m) choices[n++] = m;
    if (random(32) == 0) choices[n++] = r.areas[random(r.area_count)].map;
    if (random(2) == 0) at.map = static_cast<uint16_t>(choices[random(n)]);
  }
  if (gs_->weather != Weather::None) return;
  for (int i = 0; i < GameState::kRoamers; ++i) {
    if (!is_roaming(i) || gs_->roamers[i].map != weather_map_) continue;
    set_weather(static_cast<int>(kRoamers[i].weather), 4);
    return;
  }
}

const char* World::roamer_map_name(int i) {
  if (i < 0 || i >= GameState::kRoamers) return "";
  const Area* a = area_of(kRoamers[i], gs_->roamers[i].map);
  if (!a) {
    a = &kRoamers[i].areas[random(kRoamers[i].area_count)];
    gs_->roamers[i].map = static_cast<uint16_t>(a->map);
  }
  return a->name;
}

// The EncounterModifier: a roaming Pokémon on this map takes the place of the
// wild one that was about to appear.
bool World::meet_roamer(int type, WildEncounter* e) {
  if (gs_->roamed_already || gs_->partner.type || !mons_) return false;
  const bool walking = type >= kEncLand && type < kEncWater, water = type >= kEncWater && type < kEncOldRod;
  const bool fishing = type >= kEncOldRod && type <= kEncSuperRod;
  int here[GameState::kRoamers], n = 0;
  for (int i = 0; i < GameState::kRoamers; ++i) {
    const Roamer& r = kRoamers[i];
    mon::BaseSpecies b;
    if (!is_roaming(i) || !same_place(gs_->roamers[i].map, current_map())) continue;
    if (!mons_->species(r.body, &b) || (r.head && !mons_->species(r.head, &b))) continue;
    if (r.method == Method::Fishing ? fishing : walking || (water && r.method == Method::Any)) here[n++] = i;
  }
  if (n == 0) return false;
  const int i = here[random(n)];
  const Roamer& r = kRoamers[i];
  e->species = r.head ? static_cast<uint32_t>(r.body) * static_cast<uint32_t>(mons_->nb_pokemon()) + r.head : r.body;
  e->level = r.level;
  e->roamer = i;
  return true;
}

// pbRoamingPokemonBattle: the same Pokémon each time, as hurt as it was left.
void World::start_roamer_battle(int i, const mon::Pokemon& fresh, mon::Pokemon* out) {
  GameState::Roamer& r = gs_->roamers[i];
  if (r.state != GameState::RoamerState::Met) {
    r.state = GameState::RoamerState::Met;
    r.mon = fresh;
  }
  if (r.mon.hp <= 0) r.mon.hp = 1;
  *out = r.mon;
  next_battle_bgm_ = audio::sound_key(audio::Cat::Bgm, kRoamers[i].bgm);
}

void World::end_roamer_battle(int i, int decision, const mon::Pokemon& left) {
  GameState::Roamer& r = gs_->roamers[i];
  if (decision == 1 || decision == 4) {
    r.state = GameState::RoamerState::Gone;
    r.mon = mon::Pokemon{};
  } else {
    r.mon = left;
  }
  gs_->roamed_already = true;
  gs_->touch();
}

// track_pokemon: the Weather Tracker.
void World::track_roamers() {
  static char text[640];
  size_t n = 0;
  text[0] = '\0';
  for (int i = 0; i < GameState::kRoamers; ++i) {
    if (!is_roaming(i)) continue;
    const char* where = roamer_map_name(i);
    char line[160];
    switch (kRoamers[i].weather) {
      case Weather::Storm:
        std::snprintf(line, sizeof line, "An unusual \\c[6]thunderstorm\\c[0] has been detected around \\c[6]%s\\c[0].", where);
        break;
      case Weather::StrongWinds:
        std::snprintf(line, sizeof line, "Unusually \\c[9]strong winds\\c[0] have been detected around \\c[9]%s\\c[0].", where);
        break;
      case Weather::Sunny:
        std::snprintf(line, sizeof line, "Unusually \\c[10]harsh sunlight\\c[0] has been detected around \\c[10]%s\\c[0].", where);
        break;
      default: continue;
    }
    if (std::strstr(text, line)) continue;
    const int w = std::snprintf(text + n, sizeof text - n, "%s%s", n ? "\n" : "", line);
    if (w > 0) n += static_cast<size_t>(w);
    if (n >= sizeof text) n = sizeof text - 1;
  }
  say(n ? text : "No unusual weather patterns have been detected.");
}

}  // namespace pif::world
