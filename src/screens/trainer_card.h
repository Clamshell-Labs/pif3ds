#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/cards.h"
#include "world/game_state.h"

namespace pif::screens {

// The Trainer Card (016_UI/012_UI_TrainerCard.rb) in the middle of the top
// screen, on the given background. False when the packs lack its pictures.
bool draw_trainer_card(ui::Painter& p, const world::GameState& gs, uint32_t background, const char* saved);

// Its backgrounds: the ones the player owns, to change it, or the ones a
// printer sells (purchaseCardBackground). The top screen shows the focused one.
class CardScreen : public ui::Screen {
 public:
  static constexpr int kRows = 5;
  enum : ui::Id { kBackId = 1, kYesId, kNoId_, kRow0 = 20 };

  // sold: the printer's stock at `price` each; nullptr = the player's own.
  void open(world::GameState* gs, const world::CardData* cards, const uint32_t* sold, int count, int price);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  bool bought() const { return bought_; }
  static ui::Rect row_rect(int k) { return rect_of(8, 36 + k * 33, 284, 31); }

 private:
  enum class Ask : uint8_t { None, Buy, Use };
  void set_cursor(int c, ui::Ui& ui);
  uint32_t selected() const { return cursor_ < n_ ? list_[cursor_] : 0; }

  world::GameState* gs_ = nullptr;
  const world::CardData* cards_ = nullptr;
  bool shop_ = false, bought_ = false;
  int price_ = 0;
  uint32_t list_[world::GameState::kCards] = {};
  int n_ = 0, cursor_ = 0, scroll_ = 0;
  Ask ask_ = Ask::None;
  MessageOverlay msg_;
};

}  // namespace pif::screens
