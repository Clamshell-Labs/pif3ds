#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "ui/screen.h"

// PokemonSelection.choose's entry screen (gym battles: "you are only
// allowed to use as many Pokémon as the Gym Leader"). Party cards toggle
// on a tap or A and show their order; fainted Pokémon can't be picked, except
// for pbChoosePokemon (one Pokémon, for a trade or a favour).
// Confirm is enabled between min and max picks; B cancels when allowed.
namespace pif::screens {

class SelectionScreen : public ui::Screen {
 public:
  enum : ui::Id { kCard0 = 240, kConfirmId = 250, kCancelId };

  void open(const mon::MonData* data, const mon::Party* party, ui::SpriteSource* sprites, int min, int max,
            bool can_cancel, uint8_t allowed = 0xFF, bool fainted_ok = false);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  // The chosen party slots, in the order picked; 0 after a cancel.
  int count() const { return confirmed_ ? n_ : 0; }
  const int* slots() const { return order_; }
  static ui::Rect card_rect(int i);

 private:
  void toggle(int i);
  bool allowed(int i) const { return (allowed_ >> i & 1) && !party_->mons[i].egg() && (fainted_ok_ || party_->mons[i].hp > 0); }
  const mon::MonData* data_ = nullptr;
  const mon::Party* party_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  int min_ = 1, max_ = 6;
  uint8_t allowed_ = 0xFF;  // bit per slot the event accepts (a type, a species...)
  bool fainted_ok_ = false;
  bool can_cancel_ = false, confirmed_ = false;
  int order_[mon::kPartySize] = {};
  int n_ = 0;
  int focus_ = 0;
};

}  // namespace pif::screens
