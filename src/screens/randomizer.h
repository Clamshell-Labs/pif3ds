#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"

// The randomizer's settings (RandomizerOptionsScene, 025-Randomizer/
// RandomizerSettings.rb), as rows like Options has them. They are the game's
// own switches and count at once; a reshuffle is something else, asked of the
// Help Man. On New Game B goes back to the choice of mode.
namespace pif::screens {

class RandomizerScreen : public ui::Screen {
 public:
  enum : ui::Id { kRow0 = 1, kDoneId = 20, kBackId, kTabsId };
  static constexpr int kPages = 4;

  void open(world::GameState* gs, bool new_game);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  bool cancelled() const { return cancelled_; }
  static ui::Rect row_rect(int i) { return rect_of(8, 30 + i * 24, 304, 23); }

 private:
  int rows() const;
  void step(int setting, int delta);
  const char* value(int setting) const;
  bool idle(int setting) const;  // has no effect as things are
  world::GameState* gs_ = nullptr;
  bool new_game_ = false, cancelled_ = false;
  int page_ = 0, focus_ = 0;
};

}  // namespace pif::screens
