#pragma once
#include "mon/pokemon.h"
#include "world/game_state.h"

// Bill's PC, Pokémon side (016_UI/017_UI_PokemonStorage.rb:
// PokemonStorageScreen#pbHold / #pbPlace / #pbSwap). Box -1 is the party.
// A held Pokémon is out of storage until it is placed, as upstream.
// Several can be held at once (052_InfiniteFusion/Menus/PC/Multiselect).
namespace pif::world {

struct BoxLoc {
  int box = -1;  // -1 = party, 0.. = PC box
  int slot = 0;
};

// "Sort selected Pokémon how?" (sortable_criteria). The port keeps no catch
// date, so upstream's "By date caught" is missing.
enum class SortBy : uint8_t { Number, Head, Body, Species, Name, BaseStats, Level, Type, Date, Reverse, Shuffle, kCount };

class PokemonStorage {
 public:
  enum class Result : uint8_t { Done, LastPokemon, CantPlace, Nothing, BoxFull, PartyFull, Egg };
  static constexpr int kCols = 6, kRows = 5;  // of a box; the party is one column

  void attach(GameState* gs) {
    gs_ = gs;
    holding_ = false;
    group_n_ = 0;
  }
  // The Pokémon at loc, or nullptr (empty or out of range).
  const mon::Pokemon* at(BoxLoc loc) const;
  int box_count(int box) const;

  // pbHold: pick up; refuses the party's last able Pokémon.
  Result hold(BoxLoc loc);
  // pbPlace into an empty spot (the party closes up), pbSwap with a full one.
  Result put(BoxLoc loc);
  // Puts the held Pokémon back where it came from (or the first free spot).
  void cancel();

  bool holding() const { return holding_; }
  const mon::Pokemon& held() const { return held_; }
  mon::Pokemon& held() { return held_; }
  BoxLoc held_from() const { return from_; }

  // pbRelease, for the Pokémon at loc or, with one in hand, for that one.
  // check_release only says whether it can go.
  Result check_release(BoxLoc loc) const;
  Result release(BoxLoc loc);
  // pbStore into the first free place of a box, pbWithdraw into the party.
  Result store(BoxLoc loc, int box);
  Result withdraw(BoxLoc loc);
  // The stored Pokémon itself, to change it in place.
  mon::Pokemon* edit(BoxLoc loc) { return at(loc) ? slot(loc) : nullptr; }

  // Multi-select. `cells` has a bit per place of box (-1 = the party).
  static uint32_t rectangle(int box, int from, int to);
  int count(int box, uint32_t cells) const;
  Result release_many(int box, uint32_t cells);  // eggs refuse, as do all of the party's able ones
  Result hold_many(int box, uint32_t cells);     // pbHoldMulti
  Result put_many(BoxLoc loc);                   // pbPlaceMulti: around loc in the old shape if it is free
  void cancel_many();
  void sort(const mon::MonData& data, int box, uint32_t cells, SortBy by, bool descending);
  int group_count() const { return group_n_; }
  const mon::Pokemon& group(int i) const { return group_[i].mon; }

 private:
  struct Carried {
    mon::Pokemon mon;
    BoxLoc from;
    int8_t dx = 0, dy = 0;
  };
  mon::Pokemon* slot(BoxLoc loc);
  bool leaves_none_able(int box, uint32_t cells) const;
  Carried group_[GameState::kBoxSize];
  int group_n_ = 0;
  GameState* gs_ = nullptr;
  bool holding_ = false;
  mon::Pokemon held_;
  BoxLoc from_;
};

}  // namespace pif::world
