#include "screens/ball_throw.h"

#include <algorithm>

#include "core/symbol.h"
#include "ui/pixel.h"

namespace pif::screens {

namespace {
constexpr float kFromX = -8, kFromY = 150, kMidY = 34;  // from off the screen, over the foe's HP box
constexpr int kHit = 48, kTurnFrames = 3, kTurns = 8;
constexpr int kOpen = kHit + 18, kAbsorb = kOpen + 6, kSwallow = 15, kClose = kAbsorb + kSwallow;
constexpr int kDrop = kClose + 24, kFall = 12, kLand = kDrop + kFall;
constexpr int kBounces = 3, kBounce[kBounces] = {24, 18, 12};  // half, a quarter, an eighth as high
constexpr int kRest = kLand + 24 + 18 + 12;
constexpr int kShake = kRest + 36, kShakeFrames = 24, kShakeEvery = 48;
constexpr int kPicture = 96;
}  // namespace

void BallThrow::start(uint32_t ball, int shakes, bool critical, battle::FxPoint to, float ground) {
  ball_ = ball;
  caught_ = shakes >= 4;
  shakes_ = caught_ && critical ? 1 : std::clamp(shakes, 0, 3);
  to_ = to;
  ground_ = ground;
}

int BallThrow::done() const { return kShake + kShakeEvery * shakes_; }

BallThrow::Pose BallThrow::at(int f) const {
  Pose p;
  p.x = to_.x;
  p.y = to_.y;
  if (f < kHit) {
    // createBallTrajectory: through kMidY half-way.
    const float t = static_cast<float>(f) / kHit;
    p.x = kFromX + (to_.x - kFromX) * t;
    p.y = (2 * kFromY - 4 * kMidY + 2 * to_.y) * t * t + (4 * kMidY - 3 * kFromY - to_.y) * t + kFromY;
    p.turn = f / kTurnFrames % kTurns;
    return p;
  }
  if (f < kClose) {
    p.open = f >= kOpen;
    if (f >= kAbsorb) p.window = kPicture * (kClose - f) / kSwallow;
    return p;
  }
  p.window = 0;
  if (f < kDrop) return p;
  const float high = ground_ - to_.y;
  if (f < kLand) {
    const float t = static_cast<float>(f - kDrop) / kFall;
    p.y = to_.y + high * t * t;
    return p;
  }
  p.y = ground_;
  int from = kLand;
  for (int i = 0; i < kBounces; from += kBounce[i++])
    if (f < from + kBounce[i]) {
      const float t = static_cast<float>(f - from) / static_cast<float>(kBounce[i]);
      p.y = ground_ - high / static_cast<float>(2 << i) * 4 * t * (1 - t);
      return p;
    }
  if (f < kShake) return p;
  if (f < done()) {
    const int i = (f - kShake) / kShakeEvery, k = (f - kShake) % kShakeEvery, far = 4 - i;
    if (k < kShakeFrames) p.x += static_cast<float>(k < 6 ? -far * k / 6 : k < 18 ? far * (k - 12) / 6 : far * (24 - k) / 6);
    return p;
  }
  if (caught_) return p;
  p.open = true;
  p.ball = f < done() + 12;
  p.window = std::min(kPicture, kPicture * (f - done()) / kSwallow);
  return p;
}

BallThrow::Sound BallThrow::sound(int f) const {
  if (f == 0) return {"se/battle throw", 100};
  if (f == kHit) return {"se/battle ball hit", 100};
  if (f == kAbsorb) return {"se/battle jump to ball", 100};
  int land = kLand;
  for (int i = 0; i <= kBounces; land += i < kBounces ? kBounce[i] : 0, ++i)
    if (f == land) return {"se/battle ball drop", 100 - 7 * i};
  if (f >= kShake && f < done() && (f - kShake) % kShakeEvery == 0) return {"se/battle ball shake", 100};
  if (f == done()) return {caught_ ? "se/battle catch click" : "se/battle recall", 100};
  return {};
}

void draw_poke_ball(ui::Painter& p, uint32_t ball, float mx, float my, int turn, bool open, float depth) {
  const float x = mx - 8, y = my - 16;
  if (open && p.still_part(symbol_hash(ball, "/open"), x, y, 0, 0, 16, 32, depth)) return;
  if (p.still_part(symbol_hash(ball, "/thrown"), x, y, 16 * turn, 0, 16, 32, depth)) return;
  constexpr uint64_t kPlain = 0xBA110001ull;
  if (!p.has_pixmap(kPlain)) p.put_pixmap(kPlain, ui::px::plain_ball());
  p.pixmap(kPlain, static_cast<float>(static_cast<int>(mx) - 7), static_cast<float>(static_cast<int>(my) - 7), depth);
}

void draw_in_circle(ui::Painter& p, int handle, float x, float y, int window, bool mirror, float depth) {
  if (window >= kPicture) {
    p.battler(handle, x, y, 1.0f, mirror, depth);
    return;
  }
  const int r = window * 68 / kPicture, mid = kPicture / 2;  // 68 reaches the corners
  for (int row = 0; r > 0 && row < kPicture; row += 2) {
    const int dy = row + 1 - mid;
    int half = 0;
    while (half < mid && (half + 1) * (half + 1) + dy * dy <= r * r) ++half;
    if (half > 0)
      p.battler_part(handle, x + static_cast<float>(mid - half), y + static_cast<float>(row), mid - half, row, 2 * half, 2, mirror, depth);
  }
}

}  // namespace pif::screens
