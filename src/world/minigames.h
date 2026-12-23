#pragma once
#include <cstdint>

#include "mon/pokemon.h"

// The Game Corner's games (upstream 017_Minigames, D-075) without their
// screens: the slot machine's reels and pay-out, and a Voltorb Flip board.
// Frames are the console's 60 fps. No 3DS APIs; host-tested.
namespace pif::world {

constexpr int kMaxCoins = 99999;  // Settings::MAX_COINS

class SlotReel {
 public:
  static constexpr int kIcon = 24;    // an icon's height at 1x
  static constexpr int kScroll = 6;   // pixels a frame; divides kIcon (upstream: 8 at 40 fps)
  static constexpr int kMaxIcons = 19;
  enum Icon : uint8_t { Cherry, Magnemite, Shellder, Pikachu, Psyduck, Red7, Blue7, Replay };

  void init(int difficulty, mon::Rng& rng);
  void start() { spinning_ = true; }
  void stop(mon::Rng& rng, bool no_slipping);
  void update();
  bool spinning() const { return spinning_; }
  bool stopping() const { return stopping_; }
  int offset() const { return top_; }  // -kIcon < offset <= 0
  // row 0 = top, 1 = middle, 2 = bottom, 3 = the one coming in below.
  int icon(int row) const { return reel_[((index_ - row) % n_ + n_) % n_]; }

 private:
  uint8_t reel_[kMaxIcons] = {};
  int n_ = 1, top_ = 0, index_ = 0, slipping_ = 0;
  bool spinning_ = false, stopping_ = false;
};

struct SlotPayout {
  int coins = 0;
  int bonus = 0;  // 1 = 777 of both colours, 2 = 777 of one colour
  bool replay = false;
  bool row[5] = {};  // centre, top, bottom, diagonal down, diagonal up
};
// wager: 1 = centre row, 2 = the three rows, 3 = the diagonals as well.
SlotPayout slot_payout(const SlotReel reels[3], int wager);

class VoltorbBoard {
 public:
  static constexpr int kSide = 5, kTiles = kSide * kSide, kMaxLevel = 8;

  void start(int level, mon::Rng& rng);
  int level() const { return level_; }
  int tile(int i) const { return tile_[i]; }  // 0 = Voltorb, 1..3
  bool open(int i) const { return open_[i]; }
  int points() const { return points_; }
  void clear_points() { points_ = 0; }
  // Turns tile i over: false for a Voltorb.
  bool flip(int i);
  bool cleared() const;  // no 2 or 3 left face down
  // The level the next board has after a win, or after hitting a Voltorb.
  int level_after(bool won) const;
  void line(bool row, int i, int* sum, int* voltorbs) const;

 private:
  int level_ = 1, points_ = 0;
  uint8_t tile_[kTiles] = {};
  bool open_[kTiles] = {};
};

}  // namespace pif::world
