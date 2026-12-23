#pragma once
#include <cstdint>

// Touch gestures for the resistive single-point bottom screen
// (docs/TOUCH_UI.md section 7.2). Pure C++: host tests feed recorded traces.
namespace pif::ui {

enum class Swipe : uint8_t { None, Left, Right, Up, Down };

struct Touch {
  bool held = false;      // stylus down (after the landing sample)
  bool landed = false;    // first frame of a press (highlight only)
  bool released = false;  // lifted this frame
  bool tap = false;       // released within kTapSlop of the landing point
  bool dragging = false;  // moved more than kDragStart since landing
  int x = 0, y = 0;       // smoothed point (the lift point on release)
  int land_x = 0, land_y = 0;  // hit-test point: the second sample of the press
  Swipe swipe = Swipe::None;   // set on the release frame
};

class TouchTracker {
 public:
  static constexpr int kTapSlop = 8;
  static constexpr int kDragStart = 6;
  static constexpr int kSwipeMin = 40;
  static constexpr int kSwipeFrames = 15;

  // One call per frame. raw_x/raw_y are ignored when !down.
  const Touch& feed(bool down, int raw_x, int raw_y);
  const Touch& touch() const { return t_; }

 private:
  Touch t_;
  int frames_ = 0;  // frames since landing
  int hx_[3] = {}, hy_[3] = {}, hn_ = 0;
  int lift_x_ = 0, lift_y_ = 0;
  int raw_x_ = 0, raw_y_ = 0;  // last raw sample while held
};

}  // namespace pif::ui
