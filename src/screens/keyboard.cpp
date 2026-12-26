#include "screens/keyboard.h"

#include <cstdio>
#include <cstring>

#include "screens/common.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
const char* const kRows[4] = {"1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-"};
}

ui::Rect KeyboardScreen::key_rect(int i) { return rect_of(10 + (i % 10) * 30, 62 + (i / 10) * 34, 28, 30); }

char KeyboardScreen::key_char(int i, bool shift) {
  if (i < 0 || i >= 40) return 0;
  const char c = kRows[i / 10][i % 10];
  return shift && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

void KeyboardScreen::open(const char* title, const char* initial, int min_len, int max_len, const char* fallback) {
  std::snprintf(title_, sizeof title_, "%s", title ? title : "");
  std::snprintf(fallback_, sizeof fallback_, "%s", fallback ? fallback : "");
  max_ = max_len > 0 && max_len <= kMaxText ? max_len : kMaxText;
  min_ = min_len < 0 ? 0 : (min_len > max_ ? max_ : min_len);
  std::snprintf(text_, sizeof text_, "%s", initial ? initial : "");
  len_ = static_cast<int>(std::strlen(text_));
  if (len_ > max_) text_[len_ = max_] = 0;
  shift_ = len_ == 0;
  done_ = false;
}

void KeyboardScreen::open_nickname(const char* species, const char* current) {
  char title[64];
  std::snprintf(title, sizeof title, "%s's nickname?", species);
  open(title, current, 0, mon::kMaxNameSize, species);
}

void KeyboardScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(kKey0 + 10)); }

void KeyboardScreen::type(char c) {
  if (len_ >= max_) return;
  text_[len_++] = c;
  text_[len_] = 0;
  shift_ = false;
}

bool KeyboardScreen::accept() {
  if (len_ == 0 && fallback_[0]) {
    std::snprintf(text_, sizeof text_, "%s", fallback_);
    len_ = static_cast<int>(std::strlen(text_));
  }
  if (len_ < min_) return false;
  done_ = true;
  return true;
}

ui::Result KeyboardScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, 320, 240});
  ui::ground_text(p, 8, 4, title_, 0.5f, th.accent);
  char count[16];
  std::snprintf(count, sizeof count, "%d/%d", len_, max_);
  ui::ground_text(p, 312, 4, count, 0.42f, th.dim, Align::Right);
  // The field, with a cursor block after the text.
  if (th.pixel) ui::draw_card(p, {8, 26, 304, 30}, false, ui::theme().panel_hi, 0.5f);
  else p.rect(8, 26, 304, 30, th.panel_hi);
  p.text(16, 32, text_, 0.6f, th.text);
  const float cx = 16 + p.text_width(text_, 0.6f) + 2;
  p.rect(cx, 50, 12, 2, th.accent, 0.55f);

  for (int i = 0; i < 40; ++i) {
    char label[2] = {key_char(i, shift_), 0};
    if (ui.button(static_cast<ui::Id>(kKey0 + i), key_rect(i), label)) type(label[0]);
  }
  ui::Style sh;
  sh.primary = shift_;
  if (ui.button(kShiftId, rect_of(10, 198, 58, 34), "Shift", sh)) shift_ = !shift_;
  if (ui.button(kSpaceId, rect_of(72, 198, 118, 34), "Space") && len_ > 0) type(' ');
  ui::Style del;
  del.glyph = "B";
  if (ui.button(kDelId, rect_of(194, 198, 58, 34), "Del", del) || ui.act(Act::Cancel)) {
    ui.consume();
    if (len_ > 0) text_[--len_] = 0;
  }
  ui::Style ok;
  ok.primary = true;
  ok.disabled = len_ < min_ && !fallback_[0];
  if ((ui.button(kOkId, rect_of(256, 198, 54, 34), "OK", ok) || ui.act(Act::Start)) && accept()) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void KeyboardScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) {
    // Mock a12: title bar, then the name on a card.
    ui::draw_top_title(p, title_);
    ui::draw_card(p, {60, 72, 280, 96}, false, ui::theme().panel, 0.75f);
    char count[16];
    std::snprintf(count, sizeof count, "%d / %d", len_, max_);
    p.text_ds(200, 140, count, 0.42f, th.dim, ui::theme().shadow, Align::Center, 0.8f);
    p.text_ds(200, 104, len_ ? text_ : (fallback_[0] ? fallback_ : ""), 0.6f, len_ ? th.text : th.dim, ui::theme().shadow,
              Align::Center, 0.8f);
    return;
  }
  p.text(200, 80, title_, 0.6f, th.accent, Align::Center, 0.8f);
  p.text(200, 116, len_ ? text_ : (fallback_[0] ? fallback_ : ""), 0.9f, len_ ? th.text : th.dim, Align::Center, 0.8f);
}

}  // namespace pif::screens
