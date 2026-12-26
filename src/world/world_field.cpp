// What the player does on the map outside of events: Surf, Strength, the
// bike, fishing, Repel, Escape Rope and Honey (D-072). From
// 012_Overworld/004_Overworld_FieldMoves.rb, 005_Overworld_Fishing.rb and
// 013_Items/002_Item_Effects.rb. Each step that waits for a message leaves a
// Field value saying what comes after it.
#include <cstdio>
#include <string>

#include "audio/pack.h"
#include "core/symbol.h"
#include "world/world.h"

namespace pif::world {

namespace {
constexpr uint32_t h(const char* s) { return symbol_hash(s); }
constexpr int kBadgeSurf = 6, kBadgeStrength = 5;  // Settings::BADGE_FOR_*
constexpr int kBadgeDive = 9;  // Settings::BADGE_FOR_DIVE
constexpr int kSwitchForceFusions = 828, kSwitchIncense = 798;
constexpr uint32_t kRepels[4] = {h("REPEL"), h("SUPERREPEL"), h("MAXREPEL"), h("FUSIONREPEL")};
constexpr const char* kCantUse = "Can't use that here.";
constexpr const char* kNotAlone = "It can't be used when you have someone with you.";

int repel_steps(uint32_t item) {
  switch (item) {
    case h("REPEL"): return 100;
    case h("SUPERREPEL"): return 200;
    case h("MAXREPEL"): return 250;
    case h("FUSIONREPEL"): return 50;
    default: return 0;
  }
}
int rod_type(uint32_t item) {
  return item == h("OLDROD") ? 1 : item == h("GOODROD") ? 2 : item == h("SUPERROD") ? 3 : 0;
}
bool is_bike(uint32_t item) { return item == h("BICYCLE") || item == h("RACEBIKE"); }
constexpr int kVarSpirits = 252, kSpirits = 108;  // VAR_ODDKEYSTONE_NB, TOTAL_SPIRITS_NEEDED
// pbUseItemMessage
void used_text(char* out, size_t cap, const char* name) {
  const char c = name[0] | 0x20;
  const bool vowel = c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
  std::snprintf(out, cap, "You used %s %s.", vowel ? "an" : "a", name);
}
}  // namespace

bool World::is_field_item(uint32_t item) {
  return item == h("FAVORITEOUTFIT") || item == h("EMERGENCYWHISTLE") || item == h("ESCAPEROPE") || item == h("HONEY") || item == h("REVEALGLASS") || item == h("DREAMMIRROR") || is_bike(item) || rod_type(item) > 0 ||
         item == h("POKERADAR") || item == h("SLEEPINGBAG") || item == h("ODDKEYSTONE") || item == h("DEBUGGER");
}

bool World::use_repel_or_flute(GameState& gs, uint32_t item, const char* name, char* msg, size_t cap) {
  if (const int steps = repel_steps(item)) {
    if (gs.repel > 0) {
      std::snprintf(msg, cap, "But %s effect still lingers from earlier.",
                    gs.switch_on(kSwitchIncense) ? "an incense's" : "a repellent's");
      return true;
    }
    if (item == h("FUSIONREPEL")) {
      gs.set_switch(kSwitchForceFusions, true);
      gs.set_switch(kSwitchIncense, true);
    }
    gs.repel = steps;
    gs.add_item(item, -1);
    used_text(msg, cap, name);
    return true;
  }
  const bool black = item == h("BLACKFLUTE");
  if (!black && item != h("WHITEFLUTE")) return false;
  bool& mine = black ? gs.black_flute : gs.white_flute;
  mine = !mine;
  (black ? gs.white_flute : gs.black_flute) = false;
  used_text(msg, cap, name);
  const size_t n = std::char_traits<char>::length(msg);
  std::snprintf(msg + n, cap - n, " Wild Pok\xC3\xA9mon will %sbe %s.", mine ? "" : "no longer ", black ? "repelled" : "lured");
  gs.touch();
  return true;
}

void World::say(const char* text, Field then) {
  Interpreter* const in = running_in_;
  running_in_ = nullptr;  // no event waits for this message
  show_message(text, false);
  running_in_ = in;
  field_ = then;
}

void World::ask(const char* text, Field then) {
  Interpreter* const in = running_in_;
  running_in_ = nullptr;
  static const char* const kYesNo[] = {"Yes", "No"};
  show_message(text, true);
  show_choices(kYesNo, 2, 1);
  running_in_ = in;
  field_ = then;
}

int World::badge_count() const {
  return gs_->badge_count();
}

int World::mon_with_move(uint32_t move) const {
  const uint16_t m = mons_ ? mons_->move_by_hash(move) : mon::kNone16;
  if (m == mon::kNone16) return -1;
  for (int i = 0; i < gs_->party.count; ++i)
    for (uint16_t k : gs_->party.mons[i].moves)
      if (k == m && !gs_->party.mons[i].egg()) return i;
  return -1;
}

void World::field_closed(int choice) {
  const Field f = field_;
  field_ = Field::None;
  msg_owner_ = nullptr;
  char text[160];
  switch (f) {
    case Field::None: case Field::Nothing: break;
    case Field::EscapeRope: {
      const int map = gs_->escape_map;
      gs_->escape_map = 0;
      transfer(map, gs_->escape_x, gs_->escape_y, gs_->escape_dir);
      break;
    }
    case Field::FlyGo: fly_away(); break;
    case Field::DigAsk: {
      if (choice != 0) break;
      const int i = field_move_.slot;
      std::snprintf(text, sizeof text, "%s used Dig!", i >= 0 && i < gs_->party.count ? mon_name(gs_->party.mons[i]) : gs_->player_name);
      say(text, Field::EscapeRope);
      break;
    }
    case Field::SweetScent: {
      const EncounterContext c = encounter_context();
      const int type = encounters_.encounter_type(c);
      if (!wild_battle(type)) say("There appears to be nothing here...");
      break;
    }
    case Field::Favorite:  // useFavoriteOutfit
      if (choice == 1) {
        push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, "shiny"), 80, 100, 0});
        gs_->favorite = gs_->outfit();
        say("Your favorite outfit was updated!");
      } else if (choice == 0 && !gs_->favorite.clothes) {
        say("You can mark clothes and hats as your favorites and use this to quickly switch to them!");
      } else if (choice == 0) {
        gs_->change_into(gs_->favorite);
      }
      break;
    case Field::RepelAsk: {
      if (choice != 0) break;
      const char* names[5];
      int n = 0;
      for (uint32_t item : kRepels) {
        if (gs_->item_quantity(item) <= 0) continue;
        field_items_[n] = item;
        const char* name = scripts_ ? scripts_->item_name(item) : nullptr;
        names[n++] = name ? name : "???";
      }
      if (n == 0) break;
      names[n] = "Cancel";
      show_message("Which one would you like to use?", true);
      show_choices(names, n + 1, n);
      for (int i = n; i < 4; ++i) field_items_[i] = 0;
      field_ = Field::RepelPick;
      break;
    }
    case Field::RepelPick: {
      if (choice < 0 || choice >= 4 || !field_items_[choice]) break;
      const char* name = scripts_ ? scripts_->item_name(field_items_[choice]) : nullptr;
      if (use_repel_or_flute(*gs_, field_items_[choice], name ? name : "???", text, sizeof text)) say(text);
      break;
    }
    case Field::SurfAsk: {
      if (choice != 0) break;
      const int i = mon_with_move(h("SURF"));
      std::snprintf(text, sizeof text, "%s used Surf!", i >= 0 ? mon_name(gs_->party.mons[i]) : gs_->player_name);
      say(text, Field::SurfGo);
      break;
    }
    case Field::DiveAsk: case Field::SurfaceAsk: {
      if (choice != 0) break;
      const int i = mon_with_move(h("DIVE"));
      std::snprintf(text, sizeof text, "%s used Dive!", i >= 0 ? mon_name(gs_->party.mons[i]) : gs_->player_name);
      say(text, f == Field::DiveAsk ? Field::DiveGo : Field::SurfaceGo);
      break;
    }
    case Field::WaterfallAsk: {
      if (choice != 0) break;
      const int i = mon_with_move(h("WATERFALL"));
      std::snprintf(text, sizeof text, "%s used Waterfall!", i >= 0 ? mon_name(gs_->party.mons[i]) : gs_->player_name);
      say(text, Field::WaterfallGo);
      break;
    }
    case Field::WaterfallGo: climb_waterfall(); break;
    case Field::DiveGo: case Field::SurfaceGo: go_under(f == Field::DiveGo); break;
    case Field::SafariBell: say("PA:  Your safari game is over!", Field::SafariOver); break;
    case Field::SafariOver: leave_safari(); break;
    case Field::SurfGo: start_surfing(); break;
    case Field::StrengthTell: ask("Would you like to use Strength?", Field::StrengthAsk); break;
    case Field::StrengthAsk: {
      if (choice != 0) break;
      const int i = mon_with_move(h("STRENGTH"));
      std::snprintf(text, sizeof text, "%s used Strength!", i >= 0 ? mon_name(gs_->party.mons[i]) : gs_->player_name);
      say(text, Field::StrengthUsed);
      break;
    }
    case Field::StrengthUsed: {
      const int i = mon_with_move(h("STRENGTH"));
      std::snprintf(text, sizeof text, "%s's Strength made it possible to move boulders around!",
                    i >= 0 ? mon_name(gs_->party.mons[i]) : gs_->player_name);
      gs_->strength_used = true;
      gs_->touch();
      say(text);
      break;
    }
    case Field::FishBattle:
      wild_battle(kEncOldRod + fish_rod_ - 1);
      break;
    case Field::Radar:
      shake_grass(true);
      if (radar_.on && gs_->repel <= 0) {
        gs_->repel = 10;
        radar_.repel = true;
      }
      break;
    case Field::SleepAsk: {
      static const int kHours[] = {1, 6, 12, 24};
      if (choice >= 0 && choice < 4) sleep_for(kHours[choice]);
      break;
    }
    case Field::Slept: {
      static const char* const kDays[] = {"Thursday", "Friday", "Saturday", "Sunday", "Monday", "Tuesday", "Wednesday"};
      const int minute = static_cast<int>(gs_->unix_time / 60 % 1440), hour = minute / 60;
      std::snprintf(text, sizeof text, "The current time is now %02d:%02d %s on %s.", hour % 12 ? hour % 12 : 12, minute % 60,
                    hour < 12 ? "AM" : "PM", kDays[gs_->unix_time / 86400 % 7]);
      say(text);
      break;
    }
    case Field::KeystoneMoves: say("Voices can be heard whispering from it...", Field::KeystoneAlmost); break;
    case Field::KeystoneAlmost: say("Just... one... more..."); break;
    case Field::KeystoneWhisper:
      std::snprintf(text, sizeof text, "Bring... us... %d... spirits", kSpirits - static_cast<int>(gs_->variable(kVarSpirits)));
      say(text);
      break;
    case Field::KeystoneFull: {
      const char* options[] = {"No", "Yes"};
      show_message("It seems as if some powerful energy is trying to escape from it. Let it out?", true);
      show_choices(options, 2, 0);
      field_ = Field::KeystoneAsk;
      break;
    }
    case Field::KeystoneAsk:
      if (choice != 1 || gs_->party.able_count() == 0 || !mons_) break;
      wild_ = WildEncounter{};
      wild_.species = mons_->species_by_hash(h("SPIRITOMB"));
      wild_.level = 27;
      if (!wild_.species) break;
      wild_pending_ = true;
      gs_->set_variable(kVarSpirits, 0);
      break;
    case Field::DebuggerWarn: ask("Do you want to go back to the last place you rested at?", Field::DebuggerAsk); break;
    case Field::DebuggerAsk:
      if (choice == 0) start_over();
      break;
  }
}

bool World::wild_battle(int type) {
  const EncounterContext c = encounter_context();
  WildEncounter e;
  if (type < 0 || c.able_count == 0 || !encounters_.choose(type, c, &e)) return false;
  meet_roamer(type, &e);
  add_second_wild(type, c, &e);
  encounters_.reset_step_count();
  wild_ = e;
  wild_pending_ = true;
  return true;
}

// ---------------------------------------------------------------------------
// Items

void World::use_field_item(uint32_t item) {
  if (current_ < 0 || main_.running() || msg_.active || transferring()) return;
  const char* name = scripts_ ? scripts_->item_name(item) : nullptr;
  char text[96];
  used_text(text, sizeof text, name ? name : "???");
  if (item == h("EMERGENCYWHISTLE")) {  // COMMON_EVENT_PINKAN_WHISTLE: back to the dock
    static const int kIsland[] = {51, 46, 428, 531};
    bool there = false;
    for (int m : kIsland) there |= m == current_map();
    if (!there || !scripts_) return say(kCantUse);
    if (main_.start(scripts_->common_event(106), current_map(), 0)) run(main_);
  } else if (item == h("FAVORITEOUTFIT")) {
    const char* options[] = {gs_->favorite == gs_->outfit() ? "Take off favorite outfit" : "Switch to favorite outfit",
                             "Mark current outfit as favorite", "Cancel"};
    show_message("What would you like to do?", true);
    show_choices(options, 3, 2);
    field_ = Field::Favorite;
  } else if (item == h("ESCAPEROPE")) {
    if (gs_->escape_map <= 0) return say(kCantUse);
    if (gs_->follower_count > 0) return say(kNotAlone);
    gs_->add_item(item, -1);
    say(text, Field::EscapeRope);
  } else if (item == h("HONEY")) {
    gs_->add_item(item, -1);
    say(text, Field::SweetScent);
  } else if (item == h("REVEALGLASS")) {
    track_roamers();
  } else if (item == h("DREAMMIRROR")) {
    dream_mirror();
  } else if (item == h("POKERADAR")) {
    use_radar();
  } else if (item == h("SLEEPINGBAG")) {
    if (!slots_[current_].map.outdoor()) return say(kCantUse);
    const char* options[] = {"1 hour", "6 hours", "12 hours", "24 hours", "Cancel"};
    show_message("Sleep for how long?", true);
    show_choices(options, 5, 4);
    field_ = Field::SleepAsk;
  } else if (item == h("ODDKEYSTONE")) {
    const int n = static_cast<int>(gs_->variable(kVarSpirits));
    if (n < kSpirits - 1) say("Voices can be heard whispering from the Odd Keystone...", Field::KeystoneWhisper);
    else say("The Odd Keystone appears to be moving on its own.", n < kSpirits ? Field::KeystoneMoves : Field::KeystoneFull);
  } else if (item == h("DEBUGGER")) {
    say("The debugger should ONLY be used if you are stuck somewhere because of a glitch.", Field::DebuggerWarn);
  } else if (is_bike(item)) {
    toggle_bike();
  } else if (const int rod = rod_type(item)) {
    start_fishing(rod);
  }
}

void World::sleep_for(int hours) {
  constexpr int kVarExtraSeconds = 79;  // UnrealTime::EXTRA_SECONDS, which hotels add to as well
  gs_->set_variable(kVarExtraSeconds, gs_->variable(kVarExtraSeconds) + hours * 3600);
  gs_->unix_time += hours * 3600;  // until the app reads the clock again
  push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, "Sleep"), 100, 100, 0});
  char text[96];
  std::snprintf(text, sizeof text, "%s slept for a while...", gs_->player_name);
  say(text, Field::Slept);
}

// Events.onStepTaken: the Repel counts down.
void World::update_repel() {
  if (gs_->repel <= 0 || (terrain_at(player_.x, player_.y) & kIce)) return;
  if (--gs_->repel > 0) return;
  if (radar_.repel) {  // only the Poké Radar's own: no word about it
    radar_.repel = false;
    return;
  }
  const bool incense = gs_->switch_on(kSwitchIncense);
  gs_->set_switch(kSwitchForceFusions, false);
  gs_->set_switch(kSwitchIncense, false);
  if (main_.running() || msg_.active) return;
  bool more = false;
  for (uint32_t item : kRepels) more |= gs_->item_quantity(item) > 0;
  char text[96];
  std::snprintf(text, sizeof text, "The %s's effect wore off!%s", incense ? "incense" : "repellent",
                more ? " Would you like to use another one?" : "");
  if (more) ask(text, Field::RepelAsk);
  else say(text);
}

// ---------------------------------------------------------------------------
// Safari Zone (SafariState)

// pbInSafari?: the reception, the maps with the safari_map flag and IF's own
// list (is_hardcoded_safari_map).
bool World::in_safari() const {
  if (!gs_->safari_map || !current()) return false;
  static const int kMaps[] = {74, 75, 82, 107, 445, 484, 485, 486, 487, 488, 489, 715, 717, 718};
  const int id = current()->map_id;
  if (id == gs_->safari_map) return true;
  for (int m : kMaps)
    if (m == id) return true;
  return false;
}

void World::end_safari() {
  gs_->safari_map = gs_->safari_balls = gs_->safari_steps = 0;
  gs_->touch();
}

bool World::step_safari() {
  if (!in_safari() || gs_->safari_steps <= 0 || --gs_->safari_steps > 0) return false;
  if (main_.running() || msg_.active) leave_safari();
  else say("PA:  Ding-dong!", Field::SafariBell);
  return true;
}

// pbGoToStart: outside the gate in Fuchsia City.
void World::leave_safari() {
  end_safari();
  transfer(472, 28, 11, kDown);
}

// ---------------------------------------------------------------------------
// Surf

bool World::field_action() {
  if (gs_->diving) return try_surface();
  if (!gs_->surfing) return try_surf();
  const Player& p = player_;
  if (terrain_at(p.x + dir_dx(p.dir), p.y + dir_dy(p.dir)) & kWaterfall) return try_waterfall();
  return try_dive();
}

bool World::try_dive() {
  const Player& p = player_;
  if (!slots_[current_].map.dive_below() || !(terrain_at(p.x, p.y) & kCanDive)) return false;
  if ((badge_count() < kBadgeDive || mon_with_move(h("DIVE")) < 0) && gs_->item_quantity(h("SCUBAGEAR")) <= 0) {
    say("The sea is deep here. A Pok\xC3\xA9mon may be able to go underwater.");
    return true;
  }
  ask("The sea is deep here. Would you like to use Dive?", Field::DiveAsk);
  return true;
}

bool World::try_surface() {
  if (!slots_[current_].map.can_surface(player_.x, player_.y)) return false;
  ask("Light is filtering down from above. Would you like to use Dive?", Field::SurfaceAsk);
  return true;
}

void World::go_under(bool down) {
  const MapData& m = slots_[current_].map;
  if (down) {  // $Trainer.surfing_pokemon
    mon::BaseSpecies b;
    const int i = mon_with_move(h("DIVE"));
    gs_->surf_shape = i >= 0 && mons_->species(gs_->party.mons[i].body, &b) ? b.shape : 0;
  }
  transfer(down ? m.dive_below() : m.dive_above(), player_.x, player_.y, player_.dir);
  (down ? pending_dive_ : pending_surf_) = true;
}

bool World::try_surf() {
  Player& p = player_;
  if (slots_[current_].map.always_bike() || gs_->follower_count > 0) return false;
  const int fx = p.x + dir_dx(p.dir), fy = p.y + dir_dy(p.dir);
  const uint32_t t = terrain_at(fx, fy);
  if (!(t & kCanSurf) || (t & (kWaterfall | kWaterfallCrest))) return false;
  const MapSlot& s = slots_[current_];
  for (int i = 0; i < s.events.count(); ++i)  // pbFacingEvent
    if (s.ev[i].page >= 0 && s.ev[i].x == fx && s.ev[i].y == fy) return false;
  // Upstream asks even where a rail or rock covers the water, and the jump
  // then fails; here such a tile isn't water to surf on.
  PassState on_water = pass_;
  on_water.surfing = true;
  int si, lx, ly;
  if (!locate(fx, fy, &si, &lx, &ly) || !tile_passable(slots_[si], lx, ly, 0, on_water)) return false;
  if ((badge_count() < kBadgeSurf || mon_with_move(h("SURF")) < 0) && gs_->item_quantity(h("SURFBOARD")) <= 0) return false;
  ask("The water is a deep blue...\nWould you like to surf on it?", Field::SurfAsk);
  return true;
}

void World::jump_one(int dir) {
  Player& p = player_;
  surf_jump_ = true;
  p.x += dir_dx(dir);
  p.y += dir_dy(dir);
  p.jumping = true;
  p.jump_peak_px = kTilePx * 3 / 8;
  p.jump_distance = kSub;
  p.jump_left = 1;
  after_rebase_if_needed();
  follow();
}

void World::start_surfing() {
  Player& p = player_;
  gs_->bicycle = false;
  gs_->surfing = pass_.surfing = true;
  gs_->surf_shape = 0;
  mon::BaseSpecies b;
  const int i = mon_with_move(h("SURF"));
  if (i >= 0 && mons_->species(gs_->party.mons[i].body, &b)) gs_->surf_shape = b.shape;  // a fusion has its body's shape
  gs_->touch();
  encounters_.reset_step_count();
  push_audio(AudioCmd{AudioCmd::Kind::SurfBgm});
  surf_ending_ = false;
  jump_one(p.dir);
  surf_x_ = p.x;
  surf_y_ = p.y;
}

// pbEndSurf: stepping from water onto land is a jump.
bool World::try_end_surf(int dir) {
  Player& p = player_;
  if (!gs_->surfing) return false;
  if ((terrain_at(p.x, p.y) & kCanSurf) && (terrain_at(p.x + dir_dx(dir), p.y + dir_dy(dir)) & kCanSurf)) return false;
  const int map = current_map();
  const int x = p.x, y = p.y;
  surf_ending_ = true;
  jump_one(dir);
  // The base stays on the water tile; coordinates move with the map.
  const bool same = map == current_map();
  surf_x_ = same ? x : p.x - dir_dx(dir);
  surf_y_ = same ? y : p.y - dir_dy(dir);
  encounters_.reset_step_count();
  return true;
}

bool World::surf_base(int* px, int* py) const {
  if (!gs_->surfing && !gs_->diving) return false;
  *px = surf_jump_ ? surf_x_ * kTilePx : player_.px();
  *py = surf_jump_ ? surf_y_ * kTilePx : player_.py();
  return true;
}

// ---------------------------------------------------------------------------
// Strength (the boulders' script calls pbPushThisBoulder)

void World::push_boulder(int map_id, int event_id) {
  push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, "strength"), 80, 100, 0});
  int slot, ev;
  if (!gs_->strength_used) {
    ask_strength();
  } else if (find_event(map_id, event_id, &slot, &ev) && event_can_move(slots_[slot], ev, player_.dir)) {
    event_move(slot, ev, player_.dir, false);
    player_.route.wait = kSub / kWalkSpeed;  // $game_player.lock while it slides
  }
}

void World::ask_strength() {
  const bool can = (badge_count() >= kBadgeStrength && mon_with_move(h("STRENGTH")) >= 0) || gs_->item_quantity(h("LEVER")) > 0;
  say("It looks heavy, but a Pok\xC3\xA9mon may be able to push it aside.", can ? Field::StrengthTell : Field::Nothing);
}

// ---------------------------------------------------------------------------
// Bicycle (pbBikeCheck, pbMountBike, pbDismountBike)

void World::toggle_bike() {
  const MapData& m = slots_[current_].map;
  if (gs_->follower_count > 0) return say(kNotAlone);
  if (gs_->bicycle && m.always_bike()) return say("You can't dismount your Bike here.");
  if (gs_->surfing || gs_->diving || (!gs_->bicycle && (!m.can_bike() || (terrain_at(player_.x, player_.y) & kMustWalk)))) return say(kCantUse);
  set_bicycle(!gs_->bicycle);
}

void World::set_bicycle(bool on) {
  if (gs_->bicycle == on) return;
  gs_->bicycle = pass_.bicycle = on;
  gs_->touch();
  if (on) push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, "bike"), 80, 100, 0});
  push_audio(AudioCmd{on ? AudioCmd::Kind::BikeBgm : AudioCmd::Kind::MapBgm});
}

// ---------------------------------------------------------------------------
// Fishing

void World::start_fishing(int rod) {
  Player& p = player_;
  const uint32_t t = terrain_at(p.x + dir_dx(p.dir), p.y + dir_dy(p.dir));
  // notCliff: nothing between the player and the water.
  if (!(t & kCanFish) || gs_->surfing || gs_->diving || !tile_passable(slots_[current_], p.x, p.y, p.dir)) return say(kCantUse);
  gs_->bicycle = pass_.bicycle = false;
  fish_rod_ = rod;
  fish_ = Fish::Wait;
  fish_t_ = 0;
  int time = 5 + random(6);
  const EncounterContext c = encounter_context();
  if (c.lead_ability == h("STICKYHOLD") || c.lead_ability == h("SUCTIONCUPS")) {
    const int other = 5 + random(6);
    if (other < time) time = other;
  }
  fish_len_ = (time + 1) * 24;  // 0.4 s per dot
}

void World::update_fishing(bool press) {
  ++fish_t_;
  if (fish_ == Fish::Wait) {
    if (press) {
      fish_ = Fish::None;
      return say("Not even a nibble...");
    }
    if (fish_t_ < fish_len_) return;
    const EncounterContext c = encounter_context();
    int bite = 30 + 25 * fish_rod_;
    if (c.lead_ability == h("STICKYHOLD") || c.lead_ability == h("SUCTIONCUPS")) bite = bite * 3 / 2;
    if (!encounters_.has_type(kEncOldRod + fish_rod_ - 1) || random(100) >= bite) {
      fish_ = Fish::None;
      return say("Not even a nibble...");
    }
    fish_ = Fish::Bite;
    animate_tile(kAnimExclaim, current_, player_.x, player_.y, 3);
    fish_t_ = 0;
    fish_len_ = 60 - random(30);
    push_audio(AudioCmd{AudioCmd::Kind::DefaultSe, static_cast<uint32_t>(audio::Default::DecisionSe)});
    return;
  }
  if (!press) {
    if (fish_t_ <= fish_len_) return;
    fish_ = Fish::None;
    return say("The Pok\xC3\xA9mon got away...");
  }
  fish_ = Fish::None;
  if (random(fish_rod_ * 5) == 0) {  // getFishingItems (Kanto)
    const uint32_t item = random(6) < 4 ? h("OLDBOOT") : h("WATERGEM");
    const char* name = scripts_ ? scripts_->item_name(item) : nullptr;
    if (name && gs_->add_item(item, 1)) {
      char text[96];
      std::snprintf(text, sizeof text, "You found %s \\c[1]%s\\c[0]!", item == h("OLDBOOT") ? "an" : "a", name);
      push_audio(AudioCmd{AudioCmd::Kind::Me, audio::sound_key(audio::Cat::Me, "Item get"), 100, 100, 0});
      return say(text);
    }
  }
  say("Landed a Pok\xC3\xA9mon!", Field::FishBattle);
}

}  // namespace pif::world
