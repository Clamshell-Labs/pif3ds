#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "mon/mon_data.h"
#include "world/game_state.h"
#include "world/options.h"

// Options (D-057): one row per preference, as IF's options screen. A tap on
// a row's arrows (or Left/Right on the focused row) changes it; a tap on
// the row's middle steps forward. UI style changes apply at once so the
// screen previews them. B or Done closes; the caller stores the result.
// While a game runs there are three pages (tabs, or L/R): the console's
// preferences, and this game's challenge and autosave options (D-121).
namespace pif::screens {

// The app's self-updater (C5), seen from Options. Null in host tests.
class UpdateHost {
 public:
  virtual ~UpdateHost() = default;
  // Starts a check unless one is running.
  virtual void check_updates() = 0;
  // One line for the top screen: "Checking...", "Up to date", ...
  virtual const char* update_status() = 0;
};

// What a difficulty changes, in a sentence or two.
const char* difficulty_help(int difficulty);

class OptionsScreen : public ui::Screen {
 public:
  enum : ui::Id { kRow0 = 1, kDoneId = 20, kUpdatesId, kTabsId };
  static constexpr int kRows = 7;  // on the first page
  static constexpr int kPages = 3;

  // gs: the game being played, null on the launch screen (one page only).
  void open(world::Options* options, world::GameState* gs = nullptr, const mon::MonData* data = nullptr);
  // Shows "Check for updates" beside Done; call before open().
  void set_update_host(UpdateHost* h) { updates_ = h; }
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  static ui::Rect row_rect(int i) { return rect_of(8, 24 + i * 24, 304, 23); }
  bool changed() const { return changed_; }

 private:
  int rows() const;
  int setting(int row) const;  // which setting a row of this page shows
  void step(int setting, int delta);
  const char* value(int setting) const;
  const char* help(int setting) const;
  bool idle(int setting) const;  // has no effect as things are
  world::Options* o_ = nullptr;
  UpdateHost* updates_ = nullptr;
  world::GameState* gs_ = nullptr;
  const mon::MonData* data_ = nullptr;
  int page_ = 0;
  int focus_ = 0;
  bool changed_ = false;
};

}  // namespace pif::screens
