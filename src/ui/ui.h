#pragma once
#include <cstdint>

#include "ui/input.h"
#include "ui/painter.h"
#include "ui/pixel.h"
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
  bool plate = false;           // pixel styles: draw_plate() instead of a card
};

constexpr uint32_t kDisabled = 0x98A8ACFFu;  // the colour of a button that can't be used

// The pieces of the current style (D-062, D-132), built once by ui::px and kept by
// the painter. Screens call these and never ask which style it is, unless the
// style's mockup lays the whole screen out in another way (Theme::look).
void draw_ground(Painter& p, Rect r);
void draw_capsule(Painter& p, Rect r, uint32_t base, bool selected, bool round_ends = true, float depth = 0.3f);
void draw_card(Painter& p, Rect r, bool selected, uint32_t fill = 0, float depth = 0.3f);  // fill 0: Theme::panel
void draw_panel(Painter& p, Rect r, bool hi = false, float depth = 0.3f);
void draw_footer(Painter& p, Rect r, float depth = 0.2f);
// Under a Pokémon in a list; its text is in Theme::plate_ink.
void draw_plate(Painter& p, Rect r, bool selected, float depth = 0.3f);
// The ground of the party's screens (Kanto Classic's is dark there), a line of
// text on it, and a place without a Pokémon.
void draw_party_ground(Painter& p);
void party_ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t classic, Align a = Align::Left);
void draw_empty_plate(Painter& p, Rect r);
float info_text_x();  // where the text beside a large picture starts
// Behind a Pokémon's large picture, and behind the text beside it (only where a style has that).
void draw_picture_frame(Painter& p, Rect r, float depth = 0.72f);
void draw_info_frame(Painter& p, Rect r, float depth = 0.72f);
// Text straight on the bottom-screen ground, in the style's ink; `classic` is
// for the code-drawn look. plain_ground_text: with Fusion Lab, `fusion_ink` and no shadow.
void ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t classic, Align a = Align::Left,
                 float depth = 0.5f);
void plain_ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t fusion_ink, Align a = Align::Left,
                       float depth = 0.5f);
// Text on a draw_capsule() of colour `base`. Fusion Lab takes the shadow and the
// ink as given, the others choose what can be read on theirs.
void button_text(Painter& p, float x, float y, const char* s, float scale, uint32_t base, uint32_t fusion_shadow,
                 Align a = Align::Center, float depth = 0.5f, uint32_t ink = 0xFFFFFFFFu);
int button_text_y(Rect r);  // where one line of the 13 px font sits in a button
// Top-screen menu backdrop, and the title bar along its top.
void draw_top_sheet(Painter& p, uint32_t classic_shade, float depth = 0.7f);
void draw_top_plain(Painter& p, float depth);  // without a pattern in Fusion Lab
void draw_top_title(Painter& p, const char* title);

// Along the top of the bottom screen: Kanto Classic's blue bar (21 px high), and
// Unova Sleek's white corner, w wide.
void draw_bar_title(Painter& p, const char* title);
void draw_corner_title(Painter& p, const char* title, int w);

// Battles. The HP box's plate; `alone` on its side it may have a pointer.
void draw_hp_plate(Painter& p, Rect r, bool mine, bool alone, bool pointed, float depth);
// The message box along the bottom of the top screen, and the ink for its text.
struct Ink {
  uint32_t text, shadow;
  bool on_dark;
};
Ink draw_message(Painter& p, Rect r, bool battle, float depth);
// "HP" and a bar w wide from x (the tag is 15 px to its left); Unova Sleek has a thin line.
void draw_hp_bar(Painter& p, float x, float y, float w, int hp, int total, float depth);
uint32_t hp_tone(int hp, int total);  // green, yellow or red
void draw_type_tag(Painter& p, int x, int y, int w, const char* name, uint32_t colour, float depth);  // 13 high

// Pieces of one mockup.
void draw_cursor(Painter& p, int x, int y, float depth);  // Kanto Classic's, 6 x 10
void draw_icon(Painter& p, px::Icon i, int x, int y, float depth = 0.45f);
void draw_orb(Painter& p, int cx, int cy, uint32_t base, bool selected, float depth = 0.3f);
void draw_slot(Painter& p, Rect r, int radius, uint32_t fill, uint32_t edge, float depth);
// The player's card in the Start menu: white, with a red end 63 px wide.
void draw_red_end_card(Painter& p, Rect r, bool selected, float depth = 0.3f);
void draw_party_ball(Painter& p, int x, int y, int state);  // px::party_ball
void draw_fight_oval(Painter& p, Rect r, bool selected, float depth = 0.3f);
// The hand-made capitals on a button of colour `base`, centred.
void draw_label(Painter& p, float cx, float cy, const char* s, uint32_t base, bool big = false, float depth = 0.4f);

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
