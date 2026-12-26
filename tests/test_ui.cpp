// Touch gestures, the immediate-mode widget core and the summary screen,
// drawn through a recording painter (no GPU).
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "fixture_files.h"
#include "mon/pokemon.h"
#include "screens/choice.h"
#include "screens/summary.h"
#include "test.h"
#include "ui/screen.h"
#include "ui/touch.h"
#include "ui/ui.h"

using namespace pif;
using namespace pif::ui;

namespace {
class RecordingPainter : public Painter {
 public:
  void rect(float, float, float, float, uint32_t, float d) override {
    ++rects;
    depths.push_back(d);
  }
  void text(float, float, const char* s, float, uint32_t, Align, float d) override {
    if (texts.size() < 256) texts.emplace_back(s);
    depths.push_back(d);
  }
  float text_width(const char* s, float scale) override { return std::strlen(s) * 12.0f * scale; }
  void pixmap(uint64_t, float, float, float d) override { depths.push_back(d); }
  void battler(int handle, float, float, float scale, bool, float) override {
    last_battler = handle;
    battler_scale = scale;
  }
  bool has(const char* s) const {
    for (const auto& t : texts)
      if (t == s) return true;
    return false;
  }
  void clear() {
    texts.clear();
    depths.clear();
    rects = 0;
  }
  std::vector<std::string> texts;
  std::vector<float> depths;
  int rects = 0;
  int last_battler = -2;
  float battler_scale = 0;
};

// Feeds a stylus trace: (x, y) per frame, then a release frame.
void trace(TouchTracker& t, std::initializer_list<std::pair<int, int>> pts) {
  for (auto p : pts) t.feed(true, p.first, p.second);
  t.feed(false, 0, 0);
}

InputFrame frame(Act a = Act::None, const Touch& t = Touch{}) {
  InputFrame f;
  f.act = a;
  f.touch = t;
  return f;
}
}  // namespace

PIF_TEST(touch_tap_drag_swipe_and_noisy_landing) {
  TouchTracker t;
  // Noisy landing: the first sample is off; the second one is the hit point.
  const Touch& a = t.feed(true, 30, 30);
  PIF_EXPECT_EQ(a.landed, true);
  PIF_EXPECT_EQ(a.held, false);
  t.feed(true, 100, 100);
  PIF_EXPECT_EQ(t.touch().land_x, 100);
  t.feed(true, 102, 99);
  t.feed(true, 101, 101);
  const Touch& r = t.feed(false, 0, 0);
  PIF_EXPECT_EQ(r.released, true);
  PIF_EXPECT_EQ(r.tap, true);
  PIF_EXPECT_EQ(r.x, 101);  // last smoothed point, not the (0,0) release frame
  // Slide off: no tap.
  trace(t, {{10, 10}, {10, 10}, {20, 10}, {30, 10}});
  PIF_EXPECT_EQ(t.touch().tap, false);
  // Fast horizontal stroke: swipe left.
  trace(t, {{200, 100}, {200, 100}, {180, 101}, {160, 100}, {140, 102}});
  PIF_EXPECT_EQ(int(t.touch().swipe), int(Swipe::Left));
  // Slow drag over many frames is not a swipe.
  t.feed(true, 100, 50);
  for (int i = 0; i < 30; ++i) t.feed(true, 100, 50 + i * 3);
  PIF_EXPECT_EQ(t.touch().dragging, true);
  t.feed(false, 0, 0);
  PIF_EXPECT_EQ(int(t.touch().swipe), int(Swipe::None));
  // Vertical swipe down.
  trace(t, {{100, 40}, {100, 40}, {101, 70}, {100, 100}});
  PIF_EXPECT_EQ(int(t.touch().swipe), int(Swipe::Down));
}

PIF_TEST(ui_buttons_by_touch_and_by_dpad) {
  RecordingPainter p;
  Ui ui;
  TouchTracker tt;
  const Rect a{10, 10, 80, 40}, b{110, 10, 80, 40}, c{10, 80, 80, 40};
  auto run = [&](const InputFrame& in, bool* hits) {
    ui.begin(in, p);
    hits[0] = ui.button(1, a, "A");
    hits[1] = ui.button(2, b, "B");
    hits[2] = ui.button(3, c, "C");
    ui.end();
  };
  bool hits[3];
  run(frame(), hits);
  PIF_EXPECT_EQ(ui.focused(), 1);  // focus falls on the first widget
  // Tap on B: activates on release and moves focus there.
  tt.feed(true, 150, 30);
  run(frame(Act::None, tt.touch()), hits);
  tt.feed(true, 150, 30);
  run(frame(Act::None, tt.touch()), hits);
  PIF_EXPECT_EQ(hits[1], false);  // press shows, release activates
  PIF_EXPECT_EQ(ui.focused(), 2);
  tt.feed(false, 0, 0);
  run(frame(Act::None, tt.touch()), hits);
  PIF_EXPECT_EQ(hits[1], true);
  // D-pad: Left from B reaches A, Down from A reaches C; A activates C.
  run(frame(Act::Left), hits);
  PIF_EXPECT_EQ(ui.focused(), 1);
  run(frame(Act::Down), hits);
  PIF_EXPECT_EQ(ui.focused(), 3);
  run(frame(Act::Confirm), hits);
  PIF_EXPECT_EQ(hits[2], true);
  PIF_EXPECT_EQ(hits[0], false);
  // Press on A, slide onto B, release: nothing activates.
  tt.feed(true, 20, 20);
  run(frame(Act::None, tt.touch()), hits);
  tt.feed(true, 20, 20);
  run(frame(Act::None, tt.touch()), hits);
  tt.feed(true, 150, 20);
  run(frame(Act::None, tt.touch()), hits);
  tt.feed(false, 0, 0);
  run(frame(Act::None, tt.touch()), hits);
  PIF_EXPECT_EQ(hits[0] || hits[1] || hits[2], false);
}

// The D-pad never jumps over a button: the character screen's Down went from
// the wide Name past Gender, whose halves lie off its centre, to Confirm.
PIF_TEST(ui_dpad_takes_the_next_row_and_goes_back_the_same_way) {
  RecordingPainter p;
  Ui ui;
  enum : Id { kWide = 1, kLeft, kRight, kLow, kFoot };
  auto step = [&](Act a) {
    ui.begin(frame(a), p);
    ui.button(kWide, {8, 30, 304, 44}, "Name");
    ui.button(kLeft, {8, 96, 148, 36}, "Male");
    ui.button(kRight, {164, 96, 148, 36}, "Female");
    ui.button(kLow, {164, 154, 148, 34}, "Hair");
    ui.button(kFoot, {8, 208, 96, 28}, "Back");
    ui.end();
    return ui.focused();
  };
  ui.focus(kWide);
  PIF_EXPECT_EQ(step(Act::Left), kWide);  // nothing beside it
  PIF_EXPECT_EQ(step(Act::Down), kLeft);
  PIF_EXPECT_EQ(step(Act::Right), kRight);
  PIF_EXPECT_EQ(step(Act::Up), kWide);
  PIF_EXPECT_EQ(step(Act::Down), kRight);  // back where it came from
  PIF_EXPECT_EQ(step(Act::Down), kLow);
  PIF_EXPECT_EQ(step(Act::Down), kFoot);  // the footer's only button is under the other column
  PIF_EXPECT_EQ(step(Act::Down), kFoot);
  PIF_EXPECT_EQ(step(Act::Right), kFoot);  // sideways never changes the row
}

namespace {
struct StubSprites : SpriteSource {
  int battler(uint16_t body, uint16_t head, uint8_t pick = 0, uint8_t shiny = 0) override {
    return shiny * 100000000 + pick * 1000000 + body * 1000 + head;
  }
  int more = 0;  // alternates of every fusion: picks 1, 2, ...
  int alternates(uint16_t, uint16_t head, uint8_t* picks, int max) override {
    for (int i = 0; head && i < more && i < max; ++i) picks[i] = static_cast<uint8_t>(i + 1);
    return head ? more : 0;
  }
};

bool load_fixture(std::vector<uint8_t>& bytes, PackView& pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return false;
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  return fixture::read_all(path, bytes) && pack.open(bytes.data(), bytes.size(), PackKind::Data) == PackError::None;
}
}  // namespace

PIF_TEST(summary_screen_tabs_switching_and_focus_graph) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static mon::Party party;
  mon::Rng rng;
  mon::Pokemon pk;
  mon::create_pokemon(d, 1, 5, 1, rng, &pk);
  party.add(pk);
  mon::create_pokemon(d, 21, 7, 1, rng, &pk);  // body Birdo, head Leafo
  party.add(pk);
  StubSprites sprites;
  static screens::SummaryScreen s;
  s.open(&d, &party, &sprites, 0, "Red", 1);
  RecordingPainter p;
  Ui ui;
  BottomStack stack;
  ui.begin(frame(), p);
  PIF_EXPECT_EQ(stack.push(&s, ui), true);
  ui.end();
  auto step = [&](Act a, const Touch& t = Touch{}) {
    p.clear();
    ui.begin(frame(a, t), p);
    stack.update(ui);
    ui.end();
  };
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Leafo"), true);
  PIF_EXPECT_EQ(p.has("Fusion"), false);  // unfused: four tabs
  PIF_EXPECT_EQ(p.has("Overgrow"), true);
  // Top screen: sprite at 2x from the sprite source.
  p.clear();
  s.draw_top(p);
  PIF_EXPECT_EQ(p.last_battler, 1000);
  // The first call is the dim overlay over the map; everything after it
  // must sit above it or the GPU depth test hides it (seen on Azahar).
  bool above = p.depths.size() > 1;
  for (size_t i = 1; i < p.depths.size(); ++i) above = above && p.depths[i] > p.depths[0];
  PIF_EXPECT_EQ(above, true);
  PIF_EXPECT_EQ(p.battler_scale, 2.0f);
  // Every widget is reachable from the tab bar by D-pad (no dead ends).
  auto reachable_all = [&]() {
    Id seen[Ui::kMaxWidgets];
    int n = 0, head = 0;
    seen[n++] = screens::SummaryScreen::kTabsId;
    while (head < n) {
      const Id cur = seen[head++];
      for (Act a : {Act::Up, Act::Down, Act::Left, Act::Right}) {
        const Id nb = ui.neighbour(cur, a);
        bool dup = nb == kNoId;
        for (int i = 0; i < n && !dup; ++i) dup = seen[i] == nb;
        if (!dup) seen[n++] = nb;
      }
    }
    return n == ui.widget_count();
  };
  PIF_EXPECT_EQ(reachable_all(), true);
  // R: next Pokémon, the fusion, which has the Fusion tab.
  step(Act::NextPage);
  PIF_EXPECT_EQ(s.index(), 1);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Fusion"), true);
  PIF_EXPECT_EQ(p.has("Leafdo"), true);  // "Leaf" + "do"
  // D-pad right on the focused tab bar walks the tabs: Memo, Stats, Moves.
  step(Act::Right);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Faraway place"), true);
  step(Act::Right);
  step(Act::Right);
  PIF_EXPECT_EQ(s.tab(), screens::SummaryScreen::kMoves);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Gust"), true);
  PIF_EXPECT_EQ(reachable_all(), true);
  // Down into the first move, A shows it on top.
  step(Act::Down);
  PIF_EXPECT_EQ(ui.focused(), screens::SummaryScreen::kMoveId0);
  step(Act::Confirm);
  PIF_EXPECT_EQ(s.selected_move(), 0);
  p.clear();
  s.draw_top(p);
  PIF_EXPECT_EQ(p.has("Move GUST."), true);  // Gust, Vinewhip, Tackle (latest copy kept)
  PIF_EXPECT_EQ(p.last_battler, 2001);
  // Swipe left on the content: next tab (Fusion), with both parts named.
  TouchTracker tt;
  for (auto pt : std::initializer_list<std::pair<int, int>>{{200, 120}, {200, 120}, {170, 121}, {140, 120}}) {
    tt.feed(true, pt.first, pt.second);
    step(Act::None, tt.touch());
  }
  tt.feed(false, 0, 0);
  step(Act::None, tt.touch());
  PIF_EXPECT_EQ(s.tab(), screens::SummaryScreen::kFusion);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("HEAD"), true);
  PIF_EXPECT_EQ(p.has("Leafo"), true);
  PIF_EXPECT_EQ(p.has("Birdo"), true);
  // B closes the screen.
  step(Act::Cancel);
  PIF_EXPECT_EQ(stack.empty(), true);

  // With alternates the fusion gets a Sprite button, the unfused one doesn't.
  sprites.more = 7;
  s.open(&d, &party, &sprites, 0, "Red", 1);
  stack.push(&s, ui);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Sprite"), false);
  step(Act::NextPage);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Sprite"), true);
  PIF_EXPECT_EQ(reachable_all(), true);
  ui.focus(screens::SummaryScreen::kSpriteId);
  step(Act::Confirm);
  PIF_EXPECT_EQ(stack.size(), 2);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Page 1/2"), true);
  PIF_EXPECT_EQ(ui.focused(), screens::SpritePicker::kCell0);  // the one in use
  // The second page's second sprite, by R, right and A.
  step(Act::NextPage);
  step(Act::Right);
  step(Act::None);
  p.clear();
  stack.top()->draw_top(p);
  PIF_EXPECT_EQ(p.has("Sprite 8 of 8"), true);
  PIF_EXPECT_EQ(p.has("In use"), false);
  step(Act::Confirm);
  p.clear();
  stack.top()->draw_top(p);
  PIF_EXPECT_EQ(p.has("In use"), true);
  step(Act::Cancel);
  PIF_EXPECT_EQ(stack.size(), 1);
  step(Act::None);
  PIF_EXPECT_EQ(int(party.mons[1].sprite), 7);
  PIF_EXPECT_EQ(int(party.mons[0].sprite), 0);
  p.clear();
  s.draw_top(p);
  PIF_EXPECT_EQ(p.last_battler, 7002001);
  // Opened again, it starts at the pick; B leaves it as it is.
  ui.focus(screens::SummaryScreen::kSpriteId);
  step(Act::Confirm);
  step(Act::None);
  PIF_EXPECT_EQ(p.has("Page 2/2"), true);
  step(Act::Cancel);
  step(Act::None);
  PIF_EXPECT_EQ(int(party.mons[1].sprite), 7);
}

PIF_TEST(choice_panel_layouts_dpad_touch_and_cancel) {
  using screens::ChoicePanel;
  using screens::Prompt;
  using screens::PromptResult;
  RecordingPainter p;
  Ui ui;
  TouchTracker tt;
  ChoicePanel panel;
  // Layouts from TOUCH_UI 5.2.
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(1, 2).x, 164);
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(1, 2).h, 96);
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(3, 4).y, 40 + 3 * 42);
  // Silph Co.'s lift: 11 floors and Cancel, in three columns on the screen.
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(11, 12).x + ChoicePanel::choice_rect(11, 12).w, 314);
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(11, 12).y, 40 + 3 * 42);
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(3, 6).x, 164);  // 6 choices: second column starts at index 3
  PIF_EXPECT_EQ(ChoicePanel::choice_rect(3, 6).y, 40);
  for (int n = 1; n <= 8; ++n)
    for (int i = 0; i < n; ++i) {
      const Rect r = ChoicePanel::choice_rect(i, n);
      PIF_EXPECT_EQ(r.x >= 0 && r.y >= 0 && r.x + r.w <= 320 && r.y + r.h <= 240, true);
    }

  Prompt yn;
  yn.mode = Prompt::Mode::Choices;
  yn.serial = 7;
  yn.count = 2;
  yn.choices[0] = "Yes";
  yn.choices[1] = "No";
  yn.cancel_value = 1;
  auto run = [&](const Prompt& pr, const InputFrame& in) {
    ui.begin(in, p);
    const PromptResult r = panel.update(ui, pr);
    ui.end();
    return r;
  };
  PromptResult r = run(yn, frame());
  PIF_EXPECT_EQ(int(r.kind), int(PromptResult::Kind::None));
  PIF_EXPECT_EQ(p.has("Yes") && p.has("No") && p.has("B"), true);
  // D-pad wraps like upstream, then A picks.
  run(yn, frame(Act::Down));
  PIF_EXPECT_EQ(panel.cursor(), 1);
  run(yn, frame(Act::Down));
  PIF_EXPECT_EQ(panel.cursor(), 0);
  run(yn, frame(Act::Up));
  PIF_EXPECT_EQ(panel.cursor(), 1);
  r = run(yn, frame(Act::Confirm));
  PIF_EXPECT_EQ(int(r.kind), int(PromptResult::Kind::Choose));
  PIF_EXPECT_EQ(r.value, 1);
  // B returns the cancel value.
  r = run(yn, frame(Act::Cancel));
  PIF_EXPECT_EQ(r.value, 1);
  // A new question resets the cursor; tapping "Yes" picks it on release.
  yn.serial = 8;
  run(yn, frame());
  PIF_EXPECT_EQ(panel.cursor(), 0);
  run(yn, frame(Act::Right));
  tt.feed(true, 60, 120);
  run(yn, frame(Act::None, tt.touch()));
  tt.feed(true, 60, 120);
  r = run(yn, frame(Act::None, tt.touch()));
  PIF_EXPECT_EQ(int(r.kind), int(PromptResult::Kind::None));
  PIF_EXPECT_EQ(panel.cursor(), 0);  // the touch moved the cursor with the focus
  tt.feed(false, 0, 0);
  r = run(yn, frame(Act::None, tt.touch()));
  PIF_EXPECT_EQ(int(r.kind), int(PromptResult::Kind::Choose));
  PIF_EXPECT_EQ(r.value, 0);

  // Six choices in two columns: Right jumps a column, Left back; no cancel.
  Prompt six;
  six.mode = Prompt::Mode::Choices;
  six.serial = 9;
  six.count = 6;
  const char* names[6] = {"a", "b", "c", "d", "e", "f"};
  for (int i = 0; i < 6; ++i) six.choices[i] = names[i];
  run(six, frame());
  run(six, frame(Act::Down));
  run(six, frame(Act::Right));
  PIF_EXPECT_EQ(panel.cursor(), 4);
  run(six, frame(Act::Right));
  PIF_EXPECT_EQ(panel.cursor(), 4);  // no third column
  r = run(six, frame(Act::Cancel));
  PIF_EXPECT_EQ(int(r.kind), int(PromptResult::Kind::None));

  // Messages: a tap anywhere continues.
  Prompt msg;
  msg.mode = Prompt::Mode::Continue;
  run(msg, frame());
  PIF_EXPECT_EQ(p.has("\xE2\x96\xBC  Tap to continue"), true);
  tt.feed(true, 300, 220);
  run(msg, frame(Act::None, tt.touch()));
  tt.feed(true, 300, 220);
  run(msg, frame(Act::None, tt.touch()));
  tt.feed(false, 0, 0);
  r = run(msg, frame(Act::None, tt.touch()));
  PIF_EXPECT_EQ(int(r.kind), int(PromptResult::Kind::Advance));
}
