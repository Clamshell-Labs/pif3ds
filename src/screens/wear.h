#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/world.h"

namespace pif::screens {

// Clothes, hats and hair (050_Outfits/UI): a shop's stock, the wardrobe, or
// dyeing what the player wears. The top screen shows the player trying on the
// focused one; the game's state only changes when something is bought or worn.
class WearScreen : public ui::Screen {
 public:
  using Kind = world::WearKind;
  using Mode = world::GameRequest::WearMode;
  static constexpr int kRows = 5;
  enum : ui::Id { kBackId = 1, kLeftId, kRightId, kAsk0, kRow0 = 20 };

  // stock (a shop's): ids in the shop's order.
  void open(world::GameState* gs, const world::WearData* wear, Mode mode, Kind kind, const uint32_t* stock, int count, bool free);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  bool dyed() const { return dyed_; }
  const world::Look& preview() const { return look_; }
  static ui::Rect row_rect(int k) { return rect_of(8, 38 + k * 32, 284, 30); }
  static ui::Rect ask_rect(int i, int n) { return n <= 2 ? rect_of(8, 124 + 54 * i, 304, 44) : rect_of(8 + i % 2 * 156, 92 + i / 2 * 48, 148, 42); }

 private:
  enum class Ask : uint8_t { None, Buy, Wear, Worn, Place, Dye };
  static constexpr int kMaxRows = world::GameState::kOutfits + 2;
  void list(Kind k);
  void set_cursor(int c, ui::Ui& ui);
  void show_selected();
  bool selected(world::WearData::Item* out) const { return cursor_ < n_ && wear_->get(kind_, rows_[cursor_], out); }
  uint32_t key(uint32_t id) const { return kind_ == Kind::Hat ? id ^ world::GameState::kHatBit : id; }
  int price(const world::WearData::Item& it) const { return free_ ? 0 : it.price; }
  void next_version(int looks);
  void ask(Ask a, ui::Ui& ui);
  ui::Result answer(Ask a, int choice, ui::Ui& ui);
  void wear(uint32_t id, bool second);
  void start_dye(bool second, ui::Ui& ui);
  ui::Result update_dye(ui::Ui& ui);
  ui::Result leave();

  world::GameState* gs_ = nullptr;
  const world::WearData* wear_ = nullptr;
  Mode mode_ = Mode::Shop;
  Kind kind_ = Kind::Hat;
  bool free_ = false, dyed_ = false, hats_shown_ = false;
  bool second_ = false;       // dyeing the second hat
  uint8_t version_ = 3;       // hair: the colour on show
  uint16_t rows_[kMaxRows] = {};
  int n_ = 0, cursor_ = 0, scroll_ = 0;
  Ask ask_ = Ask::None;
  const char* options_[6] = {};
  int option_n_ = 0;
  world::Look look_, before_;
  MessageOverlay msg_;
  int frame_ = 0;
  int wrapped_ = -2, wrapped_n_ = 0;  // which item text_ holds
  char text_[6][64] = {};
};

}  // namespace pif::screens
