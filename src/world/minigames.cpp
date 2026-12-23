#include "world/minigames.h"

#include <utility>

namespace pif::world {

void SlotReel::init(int difficulty, mon::Rng& rng) {
  // SlotMachineReel::ICONSPOOL: easy, normal, hard.
  static constexpr uint8_t kPool[3][kMaxIcons] = {{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7},
                                                  {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 4, 4, 5, 6, 7},
                                                  {0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 4, 4, 5, 6, 7}};
  static constexpr int kCount[3] = {19, 17, 15};
  const int d = difficulty < 0 ? 0 : difficulty > 2 ? 2 : difficulty;
  n_ = kCount[d];
  for (int i = 0; i < n_; ++i) reel_[i] = kPool[d][i];
  for (int i = n_ - 1; i > 0; --i) std::swap(reel_[i], reel_[rng.below(i + 1)]);
  index_ = rng.below(n_);
  top_ = slipping_ = 0;
  spinning_ = stopping_ = false;
}

void SlotReel::stop(mon::Rng& rng, bool no_slipping) {
  static constexpr uint8_t kSlipping[12] = {0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 3};
  stopping_ = true;
  slipping_ = no_slipping ? 0 : kSlipping[rng.below(12)];
}

void SlotReel::update() {
  if (top_ == 0 && stopping_ && slipping_ == 0) spinning_ = stopping_ = false;
  if (!spinning_) return;
  top_ += kScroll;
  if (top_ > 0) {
    top_ -= kIcon;
    index_ = (index_ + 1) % n_;
    if (slipping_ > 0) --slipping_;
  }
}

SlotPayout slot_payout(const SlotReel reels[3], int wager) {
  static constexpr int kRows[5][3] = {{1, 1, 1}, {0, 0, 0}, {2, 2, 2}, {0, 1, 2}, {2, 1, 0}};
  SlotPayout p;
  for (int i = 0; i < 5; ++i) {
    if ((i >= 1 && wager <= 1) || (i >= 3 && wager <= 2)) break;
    const int a = reels[0].icon(kRows[i][0]), b = reels[1].icon(kRows[i][1]), c = reels[2].icon(kRows[i][2]);
    const auto seven = [](int k) { return k == SlotReel::Red7 || k == SlotReel::Blue7; };
    p.row[i] = true;
    if (a == b && b == c && (a == SlotReel::Magnemite || a == SlotReel::Shellder)) {
      p.coins += 8;
    } else if (a == b && b == c && (a == SlotReel::Pikachu || a == SlotReel::Psyduck)) {
      p.coins += 15;
    } else if (seven(a) && seven(b) && seven(c)) {
      const bool same = a == b && b == c;
      p.coins += same ? 300 : 90;
      if (p.bonus < (same ? 2 : 1)) p.bonus = same ? 2 : 1;
    } else if (a == b && b == c && a == SlotReel::Replay) {
      p.replay = true;
    } else if (a == SlotReel::Cherry) {
      p.coins += b == SlotReel::Cherry ? 4 : 2;
    } else {
      p.row[i] = false;
    }
  }
  return p;
}

// VoltorbFlip#pbNewGame.
void VoltorbBoard::start(int level, mon::Rng& rng) {
  static constexpr int kRange[kMaxLevel][2] = {{20, 50},   {50, 100},   {100, 200},   {200, 350},
                                               {350, 600}, {600, 1000}, {1000, 2000}, {2000, 3500}};
  level_ = level < 1 ? 1 : level > kMaxLevel ? kMaxLevel : level;
  points_ = 0;
  const int lo = kRange[level_ - 1][0], hi = kRange[level_ - 1][1];
  int value[kTiles], total = 1, voltorbs = 0;
  for (int& v : value) {
    v = 1;
    if (voltorbs < 5 + level_) {
      v = 0;
      ++voltorbs;
    } else if (total < hi) {
      v = 2 + rng.below(2);
      total *= v;
    }
    if (total > hi) {
      total /= v;
      v = 1;
    }
  }
  for (int& v : value) {  // a little less regular
    const int was = v;
    if (v > 1 && rng.below(10) > 8) {
      total = total / v * (v - 1);
      --v;
    }
    if (total < lo && v > 0) {
      total = total / v * was;
      v = was;
    }
  }
  for (int i = kTiles - 1; i > 0; --i) std::swap(value[i], value[rng.below(i + 1)]);
  for (int i = 0; i < kTiles; ++i) {
    tile_[i] = static_cast<uint8_t>(value[i]);
    open_[i] = false;
  }
}

bool VoltorbBoard::flip(int i) {
  if (i < 0 || i >= kTiles || open_[i]) return true;
  open_[i] = true;
  if (tile_[i] == 0) return false;
  points_ = points_ == 0 ? tile_[i] : points_ * tile_[i];
  return true;
}

bool VoltorbBoard::cleared() const {
  for (int i = 0; i < kTiles; ++i)
    if (!open_[i] && tile_[i] > 1) return false;
  return true;
}

int VoltorbBoard::level_after(bool won) const {
  if (won) return level_ < kMaxLevel ? level_ + 1 : level_;
  int found = 0;  // drops to the number of 2s and 3s found
  for (int i = 0; i < kTiles; ++i) found += open_[i] && tile_[i] > 1;
  return found >= level_ ? level_ : found < 1 ? 1 : found;
}

void VoltorbBoard::line(bool row, int i, int* sum, int* voltorbs) const {
  *sum = *voltorbs = 0;
  for (int k = 0; k < kSide; ++k) {
    const int v = tile_[row ? i * kSide + k : k * kSide + i];
    *sum += v;
    *voltorbs += v == 0;
  }
}

}  // namespace pif::world
