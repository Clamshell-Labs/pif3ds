#pragma once
#include <cstdint>
#include <cstring>

#include "core/symbol.h"
#include "mon/pokemon.h"
#include "world/look.h"
#include "world/pictures.h"
#include "world/weather.h"

namespace pif::world {

// What the game modes keep beside their switches (world/randomizer.h).
struct Modes {
  enum Seed : uint8_t { kWild, kTrainers, kGymTypes, kItems, kTms, kSeeds };
  uint32_t seed[kSeeds] = {1, 2, 3, 4, 5};
  void reseed(uint32_t from) {
    for (int i = 0; i < kSeeds; ++i) seed[i] = (from + static_cast<uint32_t>(i)) * 2654435761u ^ from >> 7;
  }
};

// Global game state that events read and write: switches, variables (numbers
// or short strings), self switches, and the player facts scripts ask about
// (name, money, bag, party size, badges). Fixed-size tables, no allocation.
// The save system (M7) will serialize this.
class GameState {
 public:
  static constexpr int kSwitches = 4096;
  static constexpr int kVariables = 4096;
  static constexpr int kTextLen = 128;  // a text variable, with its NUL
  static constexpr int kSelfSwitchSlots = 8192;  // open addressing, power of two

  bool switch_on(int id) const {
    return id > 0 && id < kSwitches && (switches_[id >> 5] >> (id & 31) & 1u) != 0;
  }
  void set_switch(int id, bool on) {
    if (id <= 0 || id >= kSwitches) return;
    if (on) switches_[id >> 5] |= 1u << (id & 31);
    else switches_[id >> 5] &= ~(1u << (id & 31));
    ++revision_;
  }
  int32_t variable(int id) const { return id > 0 && id < kVariables ? vars_[id] : 0; }
  void set_variable(int id, int32_t v) {
    if (id <= 0 || id >= kVariables) return;
    vars_[id] = v;
    release_str(id);
    ++revision_;
  }
  // Variables can also hold text (RPG Maker variables are Ruby objects; the
  // game stores names in them). nullptr when the variable holds a number.
  const char* variable_str(int id) const {
    if (id <= 0 || id >= kVariables || var_str_[id] == 0) return nullptr;
    return str_text_[var_str_[id] - 1];
  }
  // Returns false when every text slot is taken (the variable is set to 0).
  bool set_variable_str(int id, const char* text) {
    if (id <= 0 || id >= kVariables) return false;
    int slot = var_str_[id];
    for (int i = 0; slot == 0 && i < kStrSlots; ++i)
      if (str_owner_[i] == 0) slot = i + 1;
    vars_[id] = 0;
    ++revision_;
    if (slot == 0) return false;
    str_owner_[slot - 1] = static_cast<uint16_t>(id);
    var_str_[id] = static_cast<uint8_t>(slot);
    size_t n = 0;  // copy at most kStrLen - 1 bytes and terminate
    for (const char* t = text ? text : ""; n + 1 < kStrLen && t[n]; ++n) str_text_[slot - 1][n] = t[n];
    str_text_[slot - 1][n] = 0;
    return true;
  }

  // ch: 0..3 for A..D.
  bool self_switch(int map_id, int event_id, int ch) const {
    const uint32_t k = key(map_id, event_id, ch);
    for (uint32_t i = hash(k), n = 0; n < kSelfSwitchSlots; i = (i + 1) & (kSelfSwitchSlots - 1), ++n) {
      if (self_keys_[i] == k) return self_on_[i] != 0;
      if (self_keys_[i] == 0) return false;
    }
    return false;
  }
  // Returns false if the table is full.
  bool set_self_switch(int map_id, int event_id, int ch, bool on) {
    const uint32_t k = key(map_id, event_id, ch);
    for (uint32_t i = hash(k), n = 0; n < kSelfSwitchSlots; i = (i + 1) & (kSelfSwitchSlots - 1), ++n) {
      if (self_keys_[i] == k || self_keys_[i] == 0) {
        self_keys_[i] = k;
        self_on_[i] = on ? 1 : 0;
        ++revision_;
        return true;
      }
    }
    return false;
  }

  // Bumped on every change, so the world knows when to refresh event pages.
  uint32_t revision() const { return revision_; }
  void touch() { ++revision_; }

  // Player facts used by event scripts.
  static constexpr int kNameLen = 32;
  static constexpr int kBagSlots = 256;
  char player_name[kNameLen] = "Red";
  int player_character = 0;  // pbChangePlayer id: 0 boy, 1 girl
  int32_t money = 3000;
  // SafariState: the reception's map (0 = no game running), balls and steps.
  int32_t safari_map = 0;
  int32_t safari_balls = 0;
  int32_t safari_steps = 0;
  // Difficulty (SWITCH_GAME_DIFFICULTY_EASY / _HARD) and the challenge options
  // of $PokemonSystem. Kept with the game, not with the console (D-121).
  enum Difficulty : uint8_t { kEasy, kNormal, kHard };
  static constexpr int kSwitchEasy = 665, kSwitchHard = 666;
  Difficulty difficulty() const { return switch_on(kSwitchHard) ? kHard : switch_on(kSwitchEasy) ? kEasy : kNormal; }
  void set_difficulty(int d) {
    set_switch(kSwitchEasy, d == kEasy);
    set_switch(kSwitchHard, d == kHard);
  }
  int badge_count() const {
    int n = 0;
    for (uint32_t b = badges; b; b &= b - 1) ++n;
    return n;
  }
  static const char* difficulty_name(int d) { return d == kEasy ? "Easy" : d == kHard ? "Hard" : "Normal"; }
  // Player#lowest_difficulty: the lowest this game was ever played on.
  uint8_t lowest_difficulty = kNormal;
  // getDisplayDifficulty: what the save card and the Hall of Fame say.
  const char* shown_difficulty() const {
    return difficulty_name(difficulty() < lowest_difficulty ? static_cast<int>(difficulty()) : lowest_difficulty);
  }
  struct Challenge {
    bool level_caps = false;  // no EXP at or over the level cap
    bool set_style = false;   // no "Will you switch your Pokémon?"
    bool no_reviving = false;
    bool no_heals_battle = false, no_heals_field = false;  // healing items
  };
  Challenge challenge;
  Modes modes;
  // Player#new_game_plus_unlocked: the League was won in this game, or in the
  // one it was started from.
  bool new_game_plus = false;
  // Autosave.rb: AUTOSAVE_ENABLED_SWITCH and what sets it off.
  static constexpr int kSwitchAutosave = 48, kVarAutosaveHealing = 24, kSwitchAutosaveWin = 783,
                       kSwitchAutosaveSteps = 784, kVarAutosaveSteps = 236;
  bool autosave_on() const { return switch_on(kSwitchAutosave); }
  bool autosave_due = false;  // for the app: save once the player is free to; not saved
  int steps_since_save = 0;   // not saved
  int32_t coins = 0;  // Game Corner coins (Player#coins), at most kMaxCoins
  uint32_t trainer_id = 0x00C0FFEE;  // Trainer#id (shininess, ownership)
  mon::Party party;
  // PokemonSelection.choose (gym battles): the whole party while only the
  // chosen members are in `party`; selection_slot[i] is where party.mons[i]
  // came from. Not saved: the dock is closed while an event runs (D-056).
  mon::Party selection_saved;
  int8_t selection_slot[mon::kPartySize] = {};
  bool selection_active = false;
  mon::Rng mon_rng;
  uint16_t badges = 0;
  bool has_pokedex = false, running_shoes = false, menu_disabled = false;
  // Dark caves: the current map is dark; Flash or the Lantern was used and
  // lasts until the player is somewhere light.
  bool dark_map = false, flash_used = false;
  bool kanto_dark = false;      // dark because of the quest (world_darkness.cpp)
  bool darkness_falls = false;  // this frame, around the player
  // On the map (D-072): Repel steps left, the flutes and Strength (until the
  // map changes), what the player rides, and where an Escape Rope leads.
  int repel = 0;
  bool black_flute = false, white_flute = false, strength_used = false;
  bool surfing = false, bicycle = false, diving = false;
  uint8_t bridge = 0;  // $PokemonGlobal.bridge: on top of a bridge, not under it
  uint8_t surf_shape = 0;  // BaseSpecies::shape of the Pokémon surfed on, 0 = the board
  int escape_map = 0, escape_x = 0, escape_y = 0, escape_dir = 2;
  uint32_t field_item = 0;  // picked in the Bag, for World::use_field_item; not saved
  // Picked in the party or the Bag, for World::use_field_move; not saved.
  struct FieldMove {
    uint32_t move = 0;  // FLY, TELEPORT, DIG or the item TELEPORTER
    int slot = -1;      // who uses it
    int map = 0, x = 0, y = 0;
  };
  FieldMove field_move;
  int map_id = 0;           // the current map, kept by World; not saved here
  bool outdoor = false;     // it is under the open sky; as above
  // The town map's square the player was last on, -1 = none yet
  // (Player#last_visited_town_map_location).
  int town_x = -1, town_y = -1;
  // $game_temp.mart_prices: setPrice before a pbPokemonMart, gone after it.
  struct MartPrice {
    uint32_t item;
    int price;
  };
  static constexpr int kMartPrices = 12;
  MartPrice mart_prices[kMartPrices] = {};
  int mart_price_count = 0;
  // $Trainer.quests, by the symbol hash of the quest id.
  struct Quest {
    uint32_t id = 0;
    bool done = false;
  };
  static constexpr int kQuests = 128;
  Quest quests[kQuests];
  int quest_count = 0;
  uint16_t quest_rewards = 0;  // bit per QUEST_REWARDS entry handed out
  Quest* find_quest(uint32_t id) {
    for (int i = 0; i < quest_count; ++i)
      if (quests[i].id == id) return &quests[i];
    return nullptr;
  }
  // The Pokémon Cerulean's police officer keeps for the player.
  mon::Pokemon kept;
  // Outfits (050_Outfits), by the symbol hash of their OutfitIds.rb string.
  uint32_t clothes = 0;     // 0 = the outfit of the player's gender
  uint32_t hat = 0, hat2 = 0;  // 0 = none; the second one is worn under the first
  uint32_t hair = 0;        // 0 = the hairstyle of the player's gender
  uint8_t hair_version = 3;  // its colour, 1.. as the style's pictures are numbered
  uint8_t skin = 0;         // Type A.. = 1..; 0 = the game's default picture
  int16_t hair_dye = 0;     // degrees around the colour wheel
  static constexpr int kOutfits = 640;
  static constexpr uint32_t kHatBit = 0x48415400u;  // hats and clothes share the list
  uint32_t outfits[kOutfits] = {};  // owned: clothes ids, and hat ids ^ kHatBit
  int16_t dyes[kOutfits] = {};  // the colour of each, as hair_dye
  int outfit_count = 0;
  bool has_outfit(uint32_t key) const {
    for (int i = 0; i < outfit_count; ++i)
      if (outfits[i] == key) return true;
    return false;
  }
  void add_outfit(uint32_t key) {
    if (outfit_count < kOutfits && !has_outfit(key)) outfits[outfit_count++] = key;
    ++revision_;
  }
  // Clothes, hat and second hat: the favorite outfit (clothes 0 = none chosen
  // yet), and what the player wore before a quick change.
  struct Outfit {
    uint32_t clothes = 0, hat = 0, hat2 = 0;
    bool operator==(const Outfit& o) const { return clothes == o.clothes && hat == o.hat && hat2 == o.hat2; }
  };
  Outfit favorite, before_change;
  Outfit outfit() const { return {worn_clothes(), hat, hat2}; }
  void wear_outfit(const Outfit& o) {
    clothes = o.clothes;
    hat = o.hat;
    hat2 = o.hat2;
    ++revision_;
  }
  // Puts `o` on, or takes it off again: back into what was worn before.
  void change_into(const Outfit& o) {
    const Outfit now = outfit(), usual = {gender_clothes(), gender_clothes(), 0};
    if (now == o) {
      wear_outfit(before_change.clothes && !(before_change == o) ? before_change : usual);
      return;
    }
    before_change = now;
    wear_outfit(o);
  }
  int dye_of(uint32_t key) const {
    for (int i = 0; i < outfit_count; ++i)
      if (outfits[i] == key) return dyes[i];
    return 0;
  }
  void set_dye(uint32_t key, int degrees) {
    add_outfit(key);
    for (int i = 0; i < outfit_count; ++i)
      if (outfits[i] == key) dyes[i] = static_cast<int16_t>((degrees % 360 + 360) % 360);
  }
  // Trainer Card backgrounds, by the symbol hash of their picture. Everyone
  // starts with the blue one.
  static constexpr int kCards = 256;
  uint32_t card = symbol_hash("Trainer Card/backgrounds/BLUE");
  uint32_t cards[kCards] = {symbol_hash("Trainer Card/backgrounds/BLUE")};
  int card_count = 1;
  bool has_card(uint32_t key) const {
    for (int i = 0; i < card_count; ++i)
      if (cards[i] == key) return true;
    return false;
  }
  void add_card(uint32_t key) {
    if (card_count < kCards && !has_card(key)) cards[card_count++] = key;
    ++revision_;
  }
  uint32_t gender_clothes() const { return variable(52) == 0 ? symbol_hash("leaf") : symbol_hash("red"); }
  uint32_t worn_clothes() const { return clothes ? clothes : gender_clothes(); }
  // The default hat and hairstyle have the ids of the default clothes.
  uint32_t worn_hair() const { return hair ? hair : gender_clothes(); }
  Look look() const {
    Look l;
    l.clothes = worn_clothes(), l.hat = hat, l.hat2 = hat2, l.hair = worn_hair();
    l.hair_version = hair_version, l.skin = skin;
    l.clothes_dye = static_cast<int16_t>(dye_of(l.clothes)), l.hair_dye = hair_dye;
    l.hat_dye = static_cast<int16_t>(hat ? dye_of(hat ^ kHatBit) : 0);
    l.hat2_dye = static_cast<int16_t>(hat2 ? dye_of(hat2 ^ kHatBit) : 0);
    return l;
  }
  // setupStartingOutfit: in pajamas, owning the gender's clothes and hat.
  void start_outfit() {
    clothes = symbol_hash("pikajamas");
    hat = hat2 = hair = 0;
    add_outfit(clothes);
    add_outfit(gender_clothes());
    add_outfit(gender_clothes() ^ kHatBit);
  }
  Outfit rocket_outfit() const {
    return {variable(52) == 1 ? symbol_hash("rocketm") : symbol_hash("rocketf"), symbol_hash("rocketcap"), 0};
  }
  // isWearingTeamRocketOutfit: a Rocket outfit and the cap, once a member.
  bool in_rocket_outfit() const {
    const uint32_t c = worn_clothes();
    return switch_on(1037) && hat == symbol_hash("rocketcap") &&
           (c == symbol_hash("rocketm") || c == symbol_hash("rocketf") || c == symbol_hash("RocketJames") ||
            c == symbol_hash("RocketJessie"));
  }
  void wear_rocket_outfit(bool on) {
    if (in_rocket_outfit() == on) return;
    if (on) {
      before_change = outfit();
      wear_outfit(rocket_outfit());
    } else {
      wear_outfit(before_change.clothes && !(before_change == rocket_outfit()) ? before_change : Outfit{gender_clothes(), gender_clothes(), 0});
    }
  }

  // Bag: item symbol hash -> quantity.
  int item_quantity(uint32_t item) const {
    for (int i = 0; i < bag_n_; ++i)
      if (bag_item_[i] == item) return bag_qty_[i];
    return 0;
  }
  // Adds (or with a negative count removes) items; false if it cannot.
  bool add_item(uint32_t item, int count) {
    for (int i = 0; i < bag_n_; ++i) {
      if (bag_item_[i] != item) continue;
      const int q = bag_qty_[i] + count;
      if (q < 0 || q > 999) return false;
      bag_qty_[i] = static_cast<uint16_t>(q);
      if (q == 0) {  // keep the order items were obtained in, as the Bag shows them
        for (int j = i + 1; j < bag_n_; ++j) {
          bag_item_[j - 1] = bag_item_[j];
          bag_qty_[j - 1] = bag_qty_[j];
        }
        --bag_n_;
      }
      ++revision_;
      return true;
    }
    if (count <= 0 || count > 999 || bag_n_ >= kBagSlots) return count == 0;
    bag_item_[bag_n_] = item;
    bag_qty_[bag_n_++] = static_cast<uint16_t>(count);
    ++revision_;
    return true;
  }

  // $PokemonGlobal.pcItemStorage: the items kept in the player's own PC. It
  // starts with a Potion.
  struct StoredItem {
    uint32_t item = 0;
    uint16_t quantity = 0;
  };
  static constexpr int kStoredItems = 256;
  StoredItem stored[kStoredItems] = {{symbol_hash("POTION"), 1}};
  int stored_count = 1;
  int stored_quantity(uint32_t item) const {
    for (int i = 0; i < stored_count; ++i)
      if (stored[i].item == item) return stored[i].quantity;
    return 0;
  }
  // Adds or (n < 0) takes items there; false if that can't be.
  bool store_item(uint32_t item, int n) {
    int i = 0;
    while (i < stored_count && stored[i].item != item) ++i;
    const int q = (i < stored_count ? stored[i].quantity : 0) + n;
    if (q < 0 || q > 999 || i >= kStoredItems) return false;
    if (i == stored_count && q > 0) stored[stored_count++].item = item;
    if (i < stored_count) stored[i].quantity = static_cast<uint16_t>(q);
    if (q == 0 && i < stored_count) {
      for (--stored_count; i < stored_count; ++i) stored[i] = stored[i + 1];
    }
    return true;
  }

  // $PokemonBag.registeredItems: what the ready menu (SELECT) offers. The two
  // states of the Exp. All count as one.
  static constexpr int kRegistered = 32;
  uint32_t registered[kRegistered] = {};
  int registered_count = 0;
  static uint32_t registered_as(uint32_t item) { return item == symbol_hash("EXPALLOFF") ? symbol_hash("EXPALL") : item; }
  bool is_registered(uint32_t item) const {
    for (int i = 0; i < registered_count; ++i)
      if (registered[i] == registered_as(item)) return true;
    return false;
  }
  void set_registered(uint32_t item, bool on) {
    if (is_registered(item) == on || (on && registered_count >= kRegistered)) return;
    item = registered_as(item);
    if (on) registered[registered_count++] = item;
    int n = 0;
    for (int i = 0; i < registered_count; ++i)
      if (on || registered[i] != item) registered[n++] = registered[i];
    registered_count = n;
    ++revision_;
  }

  // pbChangeItem: every `from` becomes a `to`, in the same place.
  void change_item(uint32_t from, uint32_t to) {
    for (int i = 0; i < bag_n_; ++i)
      if (bag_item_[i] == from) bag_item_[i] = to;
    ++revision_;
  }

  // Puts the n items of the slots (in rising order) in the order given: the
  // k-th of these slots gets what order[k] held. The rest of the Bag stays.
  void reorder_bag(const int* slots, const int* order, int n) {
    static uint32_t item[kBagSlots];
    static uint16_t qty[kBagSlots];
    if (n > kBagSlots) return;
    for (int k = 0; k < n; ++k) item[k] = bag_item_[order[k]], qty[k] = bag_qty_[order[k]];
    for (int k = 0; k < n; ++k) bag_item_[slots[k]] = item[k], bag_qty_[slots[k]] = qty[k];
    ++revision_;
  }

  // The bag in the order items were obtained, or last sorted.
  int bag_count() const { return bag_n_; }
  uint32_t bag_item(int i) const { return i >= 0 && i < bag_n_ ? bag_item_[i] : 0; }
  int bag_quantity(int i) const { return i >= 0 && i < bag_n_ ? bag_qty_[i] : 0; }

  // Wall clock, set by the platform each frame: hour 0..23, day of month, and
  // days since 1970 for "cooled down" checks.
  int hour = 12, minute = 0, day_of_month = 1, year = 2026;
  int32_t days = 0;
  int64_t unix_time = 0;
  // Time.now: without the hours that a rest has added (UnrealTime, variable 79).
  uint32_t real_time() const {
    const int64_t t = unix_time - variable(79);
    return t > 0 ? static_cast<uint32_t>(t) : 0;
  }
  // Pokemon#initialize: where and when the player got it.
  void stamp_obtained(mon::Pokemon* p, int map) const {
    p->obtain_map = static_cast<uint16_t>(map > 0 ? map : 0);
    p->memo = mon::Memo{};
    p->memo.received = real_time();
    if (switch_on(32)) p->memo.method = mon::Memo::Fateful;  // FATEFUL_ENCOUNTER_SWITCH
  }

  // $PokemonGlobal.eventvars: when an event last ran pbSetEventTime.
  static constexpr int kEventTimes = 256;
  bool event_time(int map_id, int event_id, int64_t* t) const {
    const uint32_t k = key(map_id, event_id, 0);
    for (int i = 0; i < kEventTimes; ++i)
      if (time_keys_[i] == k) { *t = time_vals_[i]; return true; }
    return false;
  }
  void set_event_time(int map_id, int event_id, int64_t t) {
    const uint32_t k = key(map_id, event_id, 0);
    int free = -1;
    for (int i = 0; i < kEventTimes; ++i) {
      if (time_keys_[i] == k) { time_vals_[i] = t; return; }
      if (time_keys_[i] == 0 && free < 0) free = i;
    }
    if (free < 0) free = static_cast<int>(static_cast<uint32_t>(t) % kEventTimes);  // evict
    time_keys_[free] = k;
    time_vals_[free] = t;
  }

  // Pokédex: seen and owned species, by species id (fusion ids included:
  // body * NB_POKEMON + head, so the sets cover NB_POKEMON^2 + NB_POKEMON ids).
  // Fusion ids are body * NB_POKEMON + head; IF 6.9 has NB_POKEMON = 576 (6.4: 501).
  static constexpr uint32_t kDexIds = 576u * 576u + 576u + 1u;
  bool dex_seen(uint32_t id) const { return id < kDexIds && (dex_seen_[id >> 5] >> (id & 31) & 1u); }
  bool dex_owned(uint32_t id) const { return id < kDexIds && (dex_owned_[id >> 5] >> (id & 31) & 1u); }
  void set_dex_seen(uint32_t id) {
    if (id < kDexIds) dex_seen_[id >> 5] |= 1u << (id & 31);
  }
  void set_dex_owned(uint32_t id) {
    if (id < kDexIds && !dex_owned(id)) {
      dex_owned_[id >> 5] |= 1u << (id & 31);
      ++owned_count_;
    }
  }
  // What the player has goes in the Pokédex as seen and owned; an egg doesn't yet.
  void register_owned(const mon::Pokemon& p, int nb_pokemon) {
    if (!p.exists() || p.egg()) return;
    set_dex_seen(p.species_id(nb_pokemon));
    set_dex_owned(p.species_id(nb_pokemon));
  }
  // Saves from before gifts were registered (the starter too): enters every
  // Pokémon in the party, the PC and the Day Care. Rentals don't count.
  void register_kept_pokemon(int nb_pokemon) {
    each_kept_pokemon([&](mon::Pokemon& p) { register_owned(p, nb_pokemon); });
  }
  template <class F>
  void each_kept_pokemon(F f) {
    for (mon::Party* team : {frontier.in_progress ? &frontier.own : &party, &trip_party})
      for (int i = 0; i < team->count; ++i) f(team->mons[i]);
    for (mon::Pokemon& p : pc) f(p);
    for (DayCareSlot& d : daycare) f(d.mon);
  }
  // Every Pokémon of the player's with a number for its place, for data that is
  // saved apart from them (MEMO). Never renumber these.
  template <class F>
  void each_place(F f) {
    for (int i = 0; i < party.count; ++i) f(i, party.mons[i]);
    for (int i = 0; i < trip_party.count; ++i) f(8 + i, trip_party.mons[i]);
    for (int i = 0; frontier.in_progress && i < frontier.own.count; ++i) f(16 + i, frontier.own.mons[i]);
    for (int i = 0; i < 2; ++i) f(24 + i, daycare[i].mon);
    f(28, kept);
    for (int i = 0; i < kDoors; ++i) f(32 + i, door_mons[i]);
    for (int i = 0; i < kBoxSize * kBoxes; ++i) f(100 + i, pc[i]);
  }
  // False for saves from before Pokémon kept the moves they forgot: call
  // seed_learned_moves then.
  bool moves_kept = false;
  void seed_learned_moves(const mon::MonData& data) {
    if (!moves_kept) each_kept_pokemon([&](mon::Pokemon& p) { mon::seed_learned_moves(data, &p); });
    moves_kept = true;
  }
  int dex_owned_count() const { return owned_count_; }
  int dex_seen_count() const {
    int n = 0;
    for (uint32_t w : dex_seen_)
      for (; w; w &= w - 1) ++n;
    return n;
  }

  // PC storage (PokemonStorage): 40 boxes of 30. What goes to the PC lands in
  // the box last looked at, or else in the first box with room.
  static constexpr int kBoxSize = 30, kBoxes = 40;
  static constexpr int kBoxNameBytes = 24, kMaxBoxName = 20;
  mon::Pokemon pc[kBoxSize * kBoxes];
  // Each box's wallpaper + 1 (0: as in a new game, one of the first sixteen in
  // turn), and the special ones won in the Wallpaper Lottery, a bit each.
  static constexpr int kWallpapers = 84, kBasicWallpapers = 16;
  uint8_t box_papers[kBoxes] = {};
  uint8_t papers_won[(kWallpapers + 7) / 8] = {};
  int wallpaper(int box) const { return box_papers[box] ? box_papers[box] - 1 : box % kBasicWallpapers; }
  bool has_wallpaper(int n) const { return n < kBasicWallpapers || papers_won[n / 8] >> (n % 8) & 1; }
  void win_wallpaper(int n) { papers_won[n / 8] = static_cast<uint8_t>(papers_won[n / 8] | 1u << (n % 8)); }
  // $Trainer.quest_points: one for every quest done (variable 98), and the
  // lottery, which costs one each time, is all there is to spend them on.
  int quest_points() const {
    int n = variable(98);
    for (int i = kBasicWallpapers; i < kWallpapers; ++i) n -= has_wallpaper(i);
    return n > 0 ? n : 0;
  }
  char box_names[kBoxes][kBoxNameBytes] = {};  // empty = "Box 1"...
  uint8_t current_box = 0;
  int pc_count() const {
    int n = 0;
    for (const mon::Pokemon& p : pc) n += p.exists() ? 1 : 0;
    return n;
  }
  // The first free slot of a box, or -1.
  int free_box_slot(int box) const {
    for (int i = box * kBoxSize; i < (box + 1) * kBoxSize; ++i)
      if (!pc[i].exists()) return i;
    return -1;
  }
  // pbStoreCaught: straight to the PC, even with room in the party; the box it
  // lands in becomes the current one. Returns the box, or -2 when all are full.
  int store_in_pc(const mon::Pokemon& p) {
    int i = free_box_slot(current_box);
    for (int box = 0; i < 0 && box < kBoxes; ++box) i = free_box_slot(box);
    if (i < 0) return -2;
    pc[i] = p;
    current_box = static_cast<uint8_t>(i / kBoxSize);
    ++revision_;
    return current_box;
  }
  // Party first, then the PC. Returns -1 (party), the box, or -2 when
  // everything is full.
  int store_pokemon(const mon::Pokemon& p) {
    if (!party.add(p)) return store_in_pc(p);
    ++revision_;
    return -1;
  }

  // swapCaughtPokemon: party member `index` goes to the PC and p takes its
  // place. False if the PC is full or index is bad.
  bool swap_party_to_pc(int index, const mon::Pokemon& p) {
    if (index < 0 || index >= party.count || store_in_pc(party.mons[index]) == -2) return false;
    party.mons[index] = p;
    ++revision_;
    return true;
  }

  // pbSetPokemonCenter: where pbStartOver sends the player (map 0 = home).
  int center_map = 0, center_x = 0, center_y = 0, center_dir = 2;

  // The pbStartOver home and the playing time live with the save.
  // Day Care ($PokemonGlobal.daycare): the Pokémon and its level when it was
  // left there.
  struct DayCareSlot {
    mon::Pokemon mon;
    uint8_t start_level = 0;
  };
  DayCareSlot daycare[2];
  bool daycare_egg = false;  // an egg waits with the Day-Care Man
  int daycare_steps = 0;     // steps with both there, up to 256
  // The map where hidden abilities turn up (variable 226) moves on every 1,500
  // steps. The Dream Mirror names it once the player has been there.
  int hidden_map_steps = 0;
  uint8_t visited[128] = {};  // $PokemonGlobal.visitedMaps, a bit per map
  bool been_to(int map) const { return map > 0 && map < 1024 && (visited[map >> 3] >> (map & 7) & 1); }
  Pictures pictures;
  // PBDayNight.isDay?
  bool day() const { return hour >= 5 && hour < 20 && !kanto_dark; }
  // The weather outside and the Pokémon that roam (world_weather.cpp).
  Weather weather = Weather::None;
  uint8_t weather_power = 0;
  enum class RoamerState : uint8_t { Unmet, Met, Gone };  // Gone: caught or defeated
  struct Roamer {
    uint16_t map = 0;  // 0 = not placed yet
    RoamerState state = RoamerState::Unmet;
    mon::Pokemon mon;  // when Met: as it was left
  };
  static constexpr int kRoamers = 5;
  Roamer roamers[kRoamers];
  bool roamed_already = false;  // one was met since the player came to this map
  // Pokémon events keep in a variable: the Sealed Chamber's doors
  // ($game_variables 178 to 180) and the one Eusine traded for (154).
  static constexpr int kDoors = 4, kEusineDoor = 3;
  mon::Pokemon door_mons[kDoors];
  uint32_t play_seconds = 0;

  // Goldenrod's art gallery: today's six artworks (body, head) and four flags.
  struct Gallery {
    static constexpr int kFrames = 6, kFlags = 4;
    uint16_t art[kFrames][2] = {};
    uint8_t flags[kFlags] = {};
  };
  Gallery gallery;

  // $PokemonGlobal.challenge: the Battle Tower's and Battle Factory's run of
  // seven battles, and the win streaks. Saved with the game.
  struct Frontier {
    static constexpr int kKinds = 8, kRounds = 7, kTeam = 3;
    struct Record {
      uint16_t current = 0, previous = 0, best = 0;
    };
    Record records[kKinds];
    int8_t kind = -1;   // the challenge chosen last (frontier_kinds)
    bool in_progress = false, resting = false;
    uint8_t decision = 0, battle = 0;  // 1 won, 2 lost; the battle's number from 1
    uint16_t wins = 0, swaps = 0;
    uint16_t trainers[kRounds] = {};
    int16_t map = 0, x = 0, y = 0;     // where the challenge started
    mon::Party own;                    // the player's party, put away
    mon::Party foe, last_foe;          // the opponent's team, and the one before
    int8_t entry[kTeam] = {-1, -1, -1};  // the party slots chosen to enter
    bool factory() const { return kind >= 4; }
    bool open_level() const { return kind & 1; }
    void reset() {
      in_progress = resting = false;
      decision = battle = 0;
      wins = swaps = 0;
      own = foe = last_foe = mon::Party{};
      for (int8_t& e : entry) e = -1;
    }
  };
  Frontier frontier;

  // $PokemonGlobal.partner: a trainer who fights beside the player for a while.
  // Their party is made for the first battle and kept with the save.
  struct Partner {
    uint32_t type = 0;  // trainer type symbol hash; 0 = nobody
    char name[32] = {};
    int version = 0;
    mon::Party party;
  };
  Partner partner;

  // $PokemonGlobal.dependentEvents: who walks behind the player, the first one
  // first. `map` and `event` say which event they are at home; it is gone from
  // there while they follow.
  struct Follower {
    int map = 0, event = 0;
    uint32_t name = 0;         // symbol hash, e.g. "Erika"
    int common_event = 0;      // what they say
    uint32_t picture = 0;      // their walking sheet in PICT, 4 x 4 frames
    uint8_t frame_w = 0, frame_h = 0;
    uint8_t dir = 2;
    int at_map = 0, x = 0, y = 0;  // where they were when the game was saved
  };
  static constexpr int kFollowers = 4;
  Follower followers[kFollowers];
  int follower_count = 0;

  // The Pinkan Island trip: PokemonSelection.saveParty and saveBagAndClear put
  // everything away until the player leaves the island. Saved with the game.
  bool trip_party_kept = false, trip_bag_kept = false;
  mon::Party trip_party;
  bool on_trip() const { return trip_party_kept; }
  void keep_party() {
    if (trip_party_kept) return;  // never over the real party
    trip_party = party;
    party = mon::Party{};
    trip_party_kept = true;
    ++revision_;
  }
  bool return_party() {
    if (!trip_party_kept) return false;
    party = trip_party;
    trip_party = mon::Party{};
    trip_party_kept = false;
    ++revision_;
    return true;
  }
  void keep_bag() {
    if (trip_bag_kept) return;
    for (int i = 0; i < bag_n_; ++i) {
      trip_item_[i] = bag_item_[i];
      trip_qty_[i] = bag_qty_[i];
    }
    trip_n_ = bag_n_;
    bag_n_ = 0;
    trip_bag_kept = true;
    ++revision_;
  }
  void return_bag() {
    if (!trip_bag_kept) return;
    for (int i = 0; i < trip_n_; ++i) {
      bag_item_[i] = trip_item_[i];
      bag_qty_[i] = trip_qty_[i];
    }
    bag_n_ = trip_n_;
    trip_n_ = 0;
    trip_bag_kept = false;
    ++revision_;
  }
  bool send_to_pc(const mon::Pokemon& p) { return store_in_pc(p) != -2; }
  void clear_self_switches(int map_id) {
    for (int i = 0; i < kSelfSwitchSlots; ++i)
      if (self_keys_[i] && (self_keys_[i] - 1) >> 20 == static_cast<uint32_t>(map_id & 0xFFF)) self_on_[i] = 0;
    ++revision_;
  }

 private:
  friend struct SaveCodec;  // world/save.cpp
  static constexpr int kStrSlots = 64;
  static constexpr int kStrLen = kTextLen;
  void release_str(int id) {
    if (var_str_[id] != 0) str_owner_[var_str_[id] - 1] = 0;
    var_str_[id] = 0;
  }

  static uint32_t key(int map_id, int event_id, int ch) {
    return (static_cast<uint32_t>(map_id & 0xFFF) << 20 | static_cast<uint32_t>(event_id & 0x3FFFF) << 2 |
            static_cast<uint32_t>(ch & 3)) + 1u;  // never 0 (0 marks an empty slot)
  }
  static uint32_t hash(uint32_t k) { return (k * 2654435761u) >> 19 & (kSelfSwitchSlots - 1); }

  uint32_t switches_[kSwitches / 32] = {};
  int32_t vars_[kVariables] = {};
  uint32_t self_keys_[kSelfSwitchSlots] = {};
  uint8_t self_on_[kSelfSwitchSlots] = {};
  uint32_t revision_ = 0;
  uint8_t var_str_[kVariables] = {};  // 1-based text slot, 0 = number
  uint16_t str_owner_[kStrSlots] = {};
  char str_text_[kStrSlots][kStrLen] = {};
  uint32_t bag_item_[kBagSlots] = {};
  uint16_t bag_qty_[kBagSlots] = {};
  int bag_n_ = 0;
  uint32_t trip_item_[kBagSlots] = {};  // the Bag during a trip
  uint16_t trip_qty_[kBagSlots] = {};
  int trip_n_ = 0;
  uint32_t time_keys_[kEventTimes] = {};
  int64_t time_vals_[kEventTimes] = {};
  uint32_t dex_seen_[(kDexIds + 31) / 32] = {};
  uint32_t dex_owned_[(kDexIds + 31) / 32] = {};
  int owned_count_ = 0;
};

}  // namespace pif::world
