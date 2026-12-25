#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"

// The quest log (QuestsLogUI.rb): the quests under way and the finished ones on
// the bottom, the focused one with who gave it and where on the top. Opened
// with the Notebook or the Devon Scope, or from the START menu with one of
// them in the Bag.
namespace pif::screens {

class QuestLogScreen : public ui::Screen {
 public:
  static constexpr int kRows = 5;
  enum : ui::Id { kTabsId = 1, kBackId, kRow0 = 20 };

  // player_has_quest_journal?
  static bool is_journal(uint32_t item) { return item == symbol_hash("NOTEBOOK") || item == symbol_hash("DEVONSCOPE"); }
  static bool has_journal(const world::GameState& gs) {
    return gs.item_quantity(symbol_hash("NOTEBOOK")) > 0 || gs.item_quantity(symbol_hash("DEVONSCOPE")) > 0;
  }

  void open(const world::GameState* gs, const world::ScriptData* scripts);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  int shown() const { return n_; }
  bool completed() const { return done_; }
  static ui::Rect row_rect(int k) { return rect_of(8, 36 + k * 33, 284, 31); }

 private:
  void refresh();
  void show(bool completed);
  void set_cursor(int c, ui::Ui& ui);
  bool quest(int row, world::ScriptData::QuestInfo* out) const;

  const world::GameState* gs_ = nullptr;
  const world::ScriptData* scripts_ = nullptr;
  bool done_ = false;  // the finished ones
  int index_[world::GameState::kQuests] = {};
  int n_ = 0, count_[2] = {};
  int cursor_ = 0, scroll_ = 0;
  int frame_ = 0;
  uint32_t wrapped_ = 0;  // the quest whose description is wrapped
  static constexpr int kWrapLines = 7, kWrapChars = 96;
  int wrap_n_ = 0;
  char wrap_[kWrapLines][kWrapChars] = {};
};

}  // namespace pif::screens
