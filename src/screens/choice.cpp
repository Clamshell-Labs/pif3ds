#include "screens/choice.h"

#include "screens/common.h"
#include "ui/theme.h"

namespace pif::screens {

namespace {
using ui::Act;
using ui::Rect;
constexpr int kW = 320, kH = 240;
using screens::kHintColour;

Rect R(int x, int y, int w, int h) {
  return Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
}
}  // namespace

Rect ChoicePanel::choice_rect(int i, int n) {
  if (n <= 2) return R(8 + i * 156, 72, 148, 96);         // Yes / No side by side
  if (n <= 4) return R(8, 40 + i * 42, 304, 36);          // stacked rows
  if (n > 8) return R(6 + (i / 4) * 104, 40 + (i % 4) * 42, 100, 36);  // three columns
  const int rows = (n + 1) / 2;                            // two columns, column-major
  return R(8 + (i / rows) * 156, 40 + (i % rows) * 42, 148, 36);
}

PromptResult ChoicePanel::update(ui::Ui& ui, const Prompt& p) {
  PromptResult out;
  ui::Painter& pt = ui.painter();
  ui::draw_ground(pt, {0, 0, kW, kH});
  if (p.mode == Prompt::Mode::None) return out;

  if (p.mode != Prompt::Mode::Choices) {
    // The whole screen continues the message, like A. While text is still
    // revealing, the first tap shows it all (as A does).
    const char* label = "\xE2\x96\xBC  Tap to continue";
    if (ui::theme().pixel) {
      // Fusion Lab: the ground stays visible, with a small hint capsule.
      ui::Style g;
      g.ghost = true;
      if (ui.button(kContinueId, R(0, 0, kW, kH), "", g)) out.kind = PromptResult::Kind::Advance;
      ui::draw_capsule(pt, {80, 100, 160, 36}, kHintColour, false);
      ui::button_text(pt, 160, 110, label, 0.5f, kHintColour, 0x083C40FFu);
      return out;
    }
    if (ui.button(kContinueId, R(0, 0, kW, kH), label)) out.kind = PromptResult::Kind::Advance;
    return out;
  }

  const int n = p.count < 1 ? 1 : (p.count > Prompt::kMaxChoices ? Prompt::kMaxChoices : p.count);
  if (p.serial != serial_) {
    serial_ = p.serial;
    cursor_ = 0;
  }
  // D-pad first, wrapping like upstream's command window; consumed so the
  // focus graph does not move it again.
  const int rows = n <= 2 ? 1 : (n <= 4 ? n : (n > 8 ? 4 : (n + 1) / 2));
  const Act a = ui.input().act;
  int move = 0;
  if (n <= 2) {
    if (a == Act::Up || a == Act::Left) move = -1;
    if (a == Act::Down || a == Act::Right) move = 1;
  } else {
    if (a == Act::Up) move = -1;
    if (a == Act::Down) move = 1;
    if (n > 4 && (a == Act::Left || a == Act::Right)) move = a == Act::Left ? -rows : rows;
  }
  if (move) {
    int c = cursor_ + move;
    if (n > 4 && (a == Act::Left || a == Act::Right)) {
      if (c < 0 || c >= n) c = cursor_;  // no column there
    } else {
      c = (c % n + n) % n;
    }
    cursor_ = c;
    ui.consume();
  }
  ui.focus(static_cast<ui::Id>(kChoice0 + cursor_));

  for (int i = 0; i < n; ++i) {
    ui::Style s;
    s.glyph = (i == p.cancel_value) ? "B" : nullptr;
    s.primary = i == 0 && n <= 2;
    if (ui::theme().pixel && n == 2 && i == 1) s.colour = 0xE04848FFu;  // mock a9: green Yes, red No
    if (ui.button(static_cast<ui::Id>(kChoice0 + i), choice_rect(i, n), p.choices[i] ? p.choices[i] : "", s)) {
      out.kind = PromptResult::Kind::Choose;
      out.value = i;
    }
  }
  // A touch landing on a button focuses it; keep the cursor with it.
  const int f = static_cast<int>(ui.focused()) - kChoice0;
  if (f >= 0 && f < n) cursor_ = f;
  if (out.kind == PromptResult::Kind::None && p.cancel_value >= 0 && ui.act(Act::Cancel)) {
    ui.consume();
    out.kind = PromptResult::Kind::Choose;
    out.value = p.cancel_value;
  }
  return out;
}

}  // namespace pif::screens
