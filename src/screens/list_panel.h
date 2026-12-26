#pragma once
#include "screens/common.h"

// A list of rows with a cursor that scrolls: five rows from y = 36 on one card,
// as in the Bag. The D-pad moves the cursor, tapping the row under it (or A)
// picks it. The rows take the ids kRow0 up to kRow0 + kRows - 1.
namespace pif::screens {

class ListPanel {
 public:
  static constexpr int kRows = 5;
  static ui::Rect row_rect(int k) { return rect_of(8, 36 + k * 33, 284, 31); }

  void reset() { cursor_ = scroll_ = 0; }
  int cursor() const { return cursor_; }
  // Starts on row c of n, with it in the middle.
  void set(int c, int n) {
    cursor_ = c;
    scroll_ = c > kRows / 2 ? c - kRows / 2 : 0;
    clamp(n);
  }
  // Keeps the cursor on a row after the list has changed.
  void clamp(int n) {
    if (cursor_ >= n) cursor_ = n > 0 ? n - 1 : 0;
    if (scroll_ > cursor_) scroll_ = cursor_;
    if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
    if (scroll_ + kRows > n) scroll_ = n > kRows ? n - kRows : 0;
  }
  void focus(ui::Ui& ui, ui::Id row0) const { ui.focus(static_cast<ui::Id>(row0 + cursor_ - scroll_)); }

  // row(i, &left, &right): the texts of row i, which must last until the next call.
  // Returns the row that was picked, or -1. `above` is what Up on the first row
  // goes to (0: around to the last one).
  template <typename Row>
  int update(ui::Ui& ui, ui::Id row0, int n, ui::Id above, Row row) {
    ui::Painter& p = ui.painter();
    const ui::Theme& th = ui::theme();
    clamp(n);
    const auto go = [&](int c) {
      cursor_ = c < 0 ? 0 : c >= n ? n - 1 : c;
      clamp(n);
      focus(ui, row0);
    };
    if (n > 0) {
      const ui::Swipe s = ui.swipe(rect_of(0, 32, 320, 168));
      if (s == ui::Swipe::Up) go(cursor_ + kRows);
      else if (s == ui::Swipe::Down) go(cursor_ - kRows);
    }
    const ui::Id f = ui.focused();
    if (n > 0 && f >= row0 && f < row0 + kRows) {
      if (ui.act(ui::Act::Up)) {
        ui.consume();
        if (cursor_ > 0) go(cursor_ - 1);
        else if (above) ui.focus(above);
        else go(n - 1);
      } else if (ui.act(ui::Act::Down) && cursor_ + 1 < n) {  // Down on the last one goes on to the buttons
        ui.consume();
        go(cursor_ + 1);
      }
    }
    if (th.pixel && n > 0) ui::draw_card(p, {4, 34, 312, 168}, false, ui::theme().panel, 0.4f);
    int picked = -1;
    for (int k = 0; k < kRows && scroll_ + k < n; ++k) {
      const int c = scroll_ + k;
      const ui::Rect r = row_rect(k);
      const ui::Id id = static_cast<ui::Id>(row0 + k);
      const bool was = c == cursor_;
      const char *left = "", *right = nullptr;
      row(c, &left, &right);
      bool hit;
      if (th.pixel) {
        hit = pixel_list_row(ui, id, r, was, left, right, k + 1 < kRows && c + 1 < n && c + 1 != cursor_);
      } else {
        hit = ui.button(id, r, "");
        p.text(r.x + 8, r.y + 7, left, 0.5f, th.text, ui::Align::Left, 0.55f);
        if (right) p.text(r.x + r.w - 8, r.y + 7, right, 0.5f, th.dim, ui::Align::Right, 0.55f);
        if (was) p.rect(r.x, r.y, 3, r.h, th.accent, 0.56f);
      }
      if (ui.focused() == id) cursor_ = c;
      if (hit && (was || ui.input().act == ui::Act::Confirm)) picked = c;
    }
    if (th.pixel) {
      pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n);
    } else if (n > kRows) {
      p.rect(300, 36, 10, 164, th.panel, 0.5f);
      p.rect(300, 36 + 164.0f * scroll_ / n, 10, 164.0f * kRows / n, th.dim, 0.51f);
    }
    return picked;
  }

 private:
  int cursor_ = 0, scroll_ = 0;
};

}  // namespace pif::screens
