#pragma once
#include <cstdint>

#include "ui/input.h"
#include "ui/painter.h"
#include "ui/theme.h"

// Immediate-mode widgets for the bottom screen (docs/TOUCH_UI.md 7.1): each
// call draws itself and returns what happened this frame. Persistent state
// is only the focus, the captured press and the per-frame widget table.
namespace pif::ui {

struct Rect {
  int16_t x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  int cx() const { return x + w / 2; }
  int cy() const { return y + h / 2; }
};

using Id = uint16_t;
constexpr Id kNoId = 0;

struct Style {
  bool primary = false;
  bool disabled = false;
  const char* glyph = nullptr;  // physical button hint, e.g. "B"
  uint32_t colour = 0;          // pixel styles: capsule colour (0 = from the flags above)
  bool ghost = false;           // pixel styles: hit area only, nothing drawn
};

// Fusion Lab pieces (D-062), built once by ui::px and kept by the painter.
// With a code-drawn style they fall back to flat rectangles.
void draw_ground(Painter& p, Rect r);
void draw_capsule(Painter& p, Rect r, uint32_t base, bool selected, bool round_ends = true, float depth = 0.3f);
void draw_card(Painter& p, Rect r, bool selected, uint32_t fill = 0xF8F8F8FFu, float depth = 0.3f);
// Theme-aware panel (card in pixel styles, flat rect otherwise) and footer bar.
void draw_panel(Painter& p, Rect r, bool hi = false, float depth = 0.3f);
void draw_footer(Painter& p, Rect r, float depth = 0.2f);
// Text straight on the bottom-screen ground: white with a dark teal shadow in
// pixel styles, else plain text in the given colour.
void ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t classic, Align a = Align::Left,
                 float depth = 0.5f);
// Top-screen menu backdrop: pale sheet in pixel styles, else a translucent shade.
void draw_top_sheet(Painter& p, uint32_t classic_shade);
// Pixel styles: the slate title bar along the top of a top-screen sheet.
void draw_top_title(Painter& p, const char* title);
// Colour a capsule button gets from its style.
uint32_t button_colour(const Style& s);

class Ui {
 public:
  static constexpr int kMaxWidgets = 64;

  void begin(const InputFrame& in, Painter& p);
  // Resolves D-pad focus moves among this frame's widgets (applied next frame).
  void end();

  // True when activated: a tap that landed and lifted inside, or A while focused.
  bool button(Id id, Rect r, const char* label, const Style& s = {});
  // Tab bar; returns the (possibly new) current tab. Left/Right switch tabs
  // while it is focused; tapping a tab selects it.
  int tabs(Id id, Rect r, const char* const* labels, int n, int current);
  // Swipe that landed inside r, reported on release.
  Swipe swipe(Rect r) const;
  // True when the frame's semantic action is `a` and no widget consumed it.
  bool act(Act a) const { return in_.act == a && !consumed_; }
  void consume() { consumed_ = true; }

  Id focused() const { return focus_; }
  // An explicit focus sticks even if no widget with that id drew this frame
  // (a screen that pops hands focus back to the one under it).
  void focus(Id id) {
    focus_ = id;
    focus_set_ = true;
  }
  Painter& painter() { return *p_; }
  const InputFrame& input() const { return in_; }

  // For tests: the widgets registered this frame.
  int widget_count() const { return count_; }
  Rect widget_rect(int i) const { return rects_[i]; }
  Id widget_id(int i) const { return ids_[i]; }
  // The focus a D-pad move from `from` in direction `a` would reach (kNoId if none).
  Id neighbour(Id from, Act a) const;

 private:
  void add(Id id, Rect r);
  bool pressed_inside(Rect r) const;

  InputFrame in_;
  Painter* p_ = nullptr;
  Id focus_ = kNoId;
  Id capture_ = kNoId;  // widget the current touch landed on
  bool consumed_ = false;
  bool focus_set_ = false;
  // The last D-pad move and the direction that undoes it.
  Id move_from_ = kNoId, move_to_ = kNoId;
  Act move_back_ = Act::None;
  int count_ = 0;
  Id ids_[kMaxWidgets] = {};
  Rect rects_[kMaxWidgets] = {};
  Id prev_ids_[kMaxWidgets] = {};
  int prev_count_ = 0;
};

}  // namespace pif::ui
