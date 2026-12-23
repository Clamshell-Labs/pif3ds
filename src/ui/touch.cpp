#include "ui/touch.h"

namespace pif::ui {

namespace {
int median3(const int* v, int n) {
  if (n < 3) return v[n - 1];
  const int a = v[0], b = v[1], c = v[2];
  if ((a <= b && b <= c) || (c <= b && b <= a)) return b;
  if ((b <= a && a <= c) || (c <= a && a <= b)) return a;
  return c;
}
int iabs(int v) { return v < 0 ? -v : v; }
}  // namespace

const Touch& TouchTracker::feed(bool down, int raw_x, int raw_y) {
  const bool was_down = frames_ > 0;
  t_.landed = t_.released = t_.tap = false;
  t_.swipe = Swipe::None;
  if (down) {
    if (!was_down) {
      // Landing sample: often off by a few pixels. Highlight only.
      frames_ = 1;
      hn_ = 0;
      t_.landed = true;
      t_.held = false;
      t_.dragging = false;
      t_.x = t_.land_x = raw_x;
      t_.y = t_.land_y = raw_y;
      return t_;
    }
    ++frames_;
    if (hn_ < 3) {
      hx_[hn_] = raw_x;
      hy_[hn_] = raw_y;
      ++hn_;
    } else {
      hx_[0] = hx_[1]; hx_[1] = hx_[2]; hx_[2] = raw_x;
      hy_[0] = hy_[1]; hy_[1] = hy_[2]; hy_[2] = raw_y;
    }
    t_.x = median3(hx_, hn_);
    t_.y = median3(hy_, hn_);
    if (frames_ == 2) {  // the hit-test point
      t_.land_x = raw_x;
      t_.land_y = raw_y;
      t_.held = true;
    }
    if (!t_.dragging && (iabs(t_.x - t_.land_x) > kDragStart || iabs(t_.y - t_.land_y) > kDragStart))
      t_.dragging = true;
    lift_x_ = t_.x;
    lift_y_ = t_.y;
    raw_x_ = raw_x;
    raw_y_ = raw_y;
    return t_;
  }
  if (!was_down) return t_;
  // Release: the release frame reads (0,0); use the last smoothed point.
  const int frames = frames_;
  frames_ = 0;
  t_.held = false;
  t_.released = true;
  if (frames < 2) {  // a single-sample blip: treat the landing point as both ends
    lift_x_ = raw_x_ = t_.land_x;
    lift_y_ = raw_y_ = t_.land_y;
  }
  t_.x = lift_x_;
  t_.y = lift_y_;
  const int dx = lift_x_ - t_.land_x, dy = lift_y_ - t_.land_y;
  t_.tap = iabs(dx) <= kTapSlop && iabs(dy) <= kTapSlop;
  // Swipes measure the stroke to the last raw sample: the median lags a fast stroke.
  const int sx = raw_x_ - t_.land_x, sy = raw_y_ - t_.land_y;
  if (frames <= kSwipeFrames + 1) {
    if (iabs(sx) >= kSwipeMin && iabs(sx) >= 2 * iabs(sy)) t_.swipe = sx < 0 ? Swipe::Left : Swipe::Right;
    else if (iabs(sy) >= kSwipeMin && iabs(sy) >= 2 * iabs(sx)) t_.swipe = sy < 0 ? Swipe::Up : Swipe::Down;
  }
  t_.dragging = false;
  return t_;
}

}  // namespace pif::ui
