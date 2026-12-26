#pragma once
#include "test.h"
#include "ui/theme.h"
#include "ui/ui.h"

namespace pif::test {
// The buttons of the frame just drawn are on the screen, apart from each other,
// and the D-pad reaches every one of them from the focused one.
inline void expect_good_layout(const ui::Ui& ui, const char* what) {
  bool reached[ui::Ui::kMaxWidgets] = {};
  const int n = ui.widget_count();
  int bad = 0;
  for (int i = 0; i < n; ++i) {
    const ui::Rect a = ui.widget_rect(i);
    bad += a.x < 0 || a.y < 0 || a.x + a.w > 320 || a.y + a.h > 240;
    for (int k = i + 1; k < n; ++k) {
      const ui::Rect b = ui.widget_rect(k);
      bad += a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    }
    reached[i] = ui.widget_id(i) == ui.focused();
  }
  for (int round = 0; round < n; ++round)
    for (int i = 0; i < n; ++i)
      for (const ui::Act a : {ui::Act::Up, ui::Act::Down, ui::Act::Left, ui::Act::Right})
        for (int k = 0; reached[i] && k < n; ++k) reached[k] |= ui.neighbour(ui.widget_id(i), a) == ui.widget_id(k);
  for (int i = 0; i < n; ++i) bad += !reached[i];
  if (bad) std::printf("  %s, style %s: %d buttons, %d faults\n", what, ui::theme_style_name(ui::theme_style()), n, bad);
  PIF_EXPECT_EQ(bad, 0);
}
}  // namespace pif::test
