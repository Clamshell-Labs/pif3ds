#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"

// Poké Mart (pbPokemonMart, D-053): Buy and Sell tabs and a five-row list on
// the bottom screen, the money, the focused item and its description on the
// top. Picking an item opens a quantity panel (upstream's pbChooseNumber:
// Up/Down +-1, Left/Right +-10, or the - / + buttons) whose Buy or Sell
// button is the confirmation. The rules are world/mart.
namespace pif::screens {

class MartScreen : public ui::Screen {
 public:
  static constexpr int kRows = 5, kMaxStock = 48, kMaxSell = 256;
  enum : ui::Id { kTabsId = 1, kBackId, kMinusId, kPlusId, kCancelId, kOkId, kRow0 = 20 };
  enum class Tab : uint8_t { Buy, Sell };

  void open(world::GameState* gs, const world::ScriptData* items, const uint32_t* stock, int count, bool cant_sell,
            const char* speech, bool points = false);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  void draw_top_pixel(ui::Painter& p);

  Tab tab() const { return tab_; }
  int shown() const { return n_; }
  uint32_t selected_item() const;
  bool choosing_quantity() const { return qty_open_; }
  int quantity() const { return qty_; }
  const MessageOverlay& message() const { return msg_; }
  static ui::Rect row_rect(int k) { return rect_of(8, 36 + k * 33, 284, 31); }

 private:
  void refresh();
  void set_cursor(int c, ui::Ui& ui);
  void pick();  // the selected row was chosen
  void confirm();
  int unit_price(uint32_t item) const;
  void say(const char* a, const char* b = nullptr);

  world::GameState* gs_ = nullptr;
  const world::ScriptData* items_ = nullptr;
  uint32_t stock_[kMaxStock] = {};
  int stock_n_ = 0;
  bool cant_sell_ = false;
  bool points_ = false;  // prices in points (the Radio Tower), not money
  char speech_[96] = {};
  Tab tab_ = Tab::Buy;
  uint32_t list_[kMaxSell] = {};  // items shown on the current tab
  int n_ = 0, cursor_ = 0, scroll_ = 0;
  uint32_t bag_rev_ = 0;
  bool qty_open_ = false;
  int qty_ = 1, qty_max_ = 1;
  bool prompt_ready_ = false;  // prompt_ wrapped for the open panel
  char prompt_[3][72] = {};
  int prompt_n_ = 0;
  MessageOverlay msg_;
  char next_msg_[160] = {};  // shown when the current message closes
  static constexpr int kWrapLines = 6, kWrapChars = 112;
  uint32_t wrap_item_ = 0xFFFFFFFF;
  int wrap_n_ = 0;
  char wrap_[kWrapLines][kWrapChars] = {};
  char speech_wrapped_[96] = {};  // speech_ as last wrapped (Fusion Lab top screen)
  int speech_n_ = 0;
  char speech_wrap_[3][kWrapChars] = {};
};

}  // namespace pif::screens
