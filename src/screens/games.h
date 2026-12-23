#pragma once
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/minigames.h"

// The Game Corner's two games (D-075), drawn with the game's own art.
namespace pif::screens {

// pbSlotMachine: the machine on the top screen, its buttons on the bottom.
// Down (or Coin) puts a coin in, A (or Spin / Stop) spins and stops a reel.
class SlotMachineScreen : public ui::Screen {
 public:
  enum : ui::Id { kCoinId = 1, kSpinId, kQuitId };
  enum class State : uint8_t { Coins, Spinning, Won, Paying, Lost };

  void open(world::GameState* gs, int difficulty);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  State state() const { return state_; }
  int wager() const { return wager_; }
  int credit() const { return credit_; }
  const world::SlotPayout& payout() const { return won_; }

 private:
  void insert();
  void spin();
  void stop_next();
  void tick(bool hurry);

  world::GameState* gs_ = nullptr;
  world::SlotReel reel_[3];
  State state_ = State::Coins;
  int wager_ = 0, credit_ = 0, owed_ = 0, frame_ = 0;
  bool replay_ = false, leaving_ = false;
  world::SlotPayout won_;
  MessageOverlay msg_;
};

// pbVoltorbFlip: the board on the bottom screen, the coins, the level and the
// rules on the top. X or the board's Memo button marks tiles instead.
class VoltorbFlipScreen : public ui::Screen {
 public:
  static constexpr int kBoardX = 32, kBoardY = 24;  // the 256x192 board, centred
  enum : ui::Id { kTile0 = 1, kMemoId = 30, kYesId, kNoId_ };
  enum class State : uint8_t { Play, Turning, Boom, Shown, Quitting };

  void open(world::GameState* gs);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  State state() const { return state_; }
  bool memo() const { return memo_; }
  const world::VoltorbBoard& board() const { return board_; }
  static ui::Rect tile_rect(int i) {
    return rect_of(kBoardX + 64 + i % 5 * 32, kBoardY + i / 5 * 32, 32, 32);
  }

 private:
  void next_board(int level);
  void choose(int i);
  void turned();
  void draw_board(ui::Painter& p) const;
  void draw_number(ui::Painter& p, int x, int y, int value) const;

  world::GameState* gs_ = nullptr;
  world::VoltorbBoard board_;
  State state_ = State::Play;
  uint32_t marks_ = 0;
  int cursor_ = 0, turning_ = -1, frame_ = 0, next_level_ = 1;
  bool memo_ = false, leaving_ = false;
  MessageOverlay msg_;
  char then_[96] = {};  // the message after the current one
};

}  // namespace pif::screens
