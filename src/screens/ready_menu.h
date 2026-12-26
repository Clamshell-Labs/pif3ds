#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "screens/common.h"
#include "screens/list_panel.h"
#include "screens/party.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"

// The ready menu (016_UI_ReadyMenu.rb): SELECT on the map lists the party's
// field moves and the items registered in the Bag, each by name. The app then
// uses the one picked: moves through the party screen, items through the Bag.
namespace pif::screens {

class ReadyMenuScreen : public ui::Screen {
 public:
  enum : ui::Id { kBackId = 1, kUseId, kRow0 = 20 };
  static constexpr int kMax = mon::kPartySize * mon::kMaxMoves + world::GameState::kRegistered;

  // The party screen knows which moves work here. False if there is nothing to list.
  bool open(world::GameState* gs, const world::ScriptData* items, const mon::MonData* data, PartyScreen* party);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  // Once closed: the pick, an item (slot -1) or the move of a party Pokémon; 0 = none.
  uint32_t picked() const { return picked_; }
  int slot() const { return slot_; }
  int count() const { return n_; }

 private:
  struct Entry {
    uint32_t what = 0;
    int slot = -1;
    const char* name = "";
  };
  const char* user(int slot) const;

  world::GameState* gs_ = nullptr;
  const world::ScriptData* items_ = nullptr;
  const mon::MonData* data_ = nullptr;
  Entry list_[kMax];
  int n_ = 0;
  ListPanel panel_;
  uint32_t picked_ = 0;
  int slot_ = -1;
  int wrapped_ = -1, wrap_n_ = 0;
  char wrap_[5][112] = {};
};

}  // namespace pif::screens
