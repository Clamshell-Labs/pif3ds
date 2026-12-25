#include "screens/selection.h"

#include <cstdio>

#include "screens/common.h"
#include "ui/theme.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

ui::Rect SelectionScreen::card_rect(int i) { return rect_of(8 + (i & 1) * 156, 28 + (i >> 1) * 56, 148, 52); }

void SelectionScreen::open(const mon::MonData* data, const mon::Party* party, ui::SpriteSource* sprites, int min,
                           int max, bool can_cancel, uint8_t allowed, bool fainted_ok) {
  allowed_ = allowed;
  fainted_ok_ = fainted_ok;
  data_ = data;
  party_ = party;
  sprites_ = sprites;
  min_ = min;
  max_ = max;
  can_cancel_ = can_cancel;
  confirmed_ = false;
  n_ = 0;
  focus_ = 0;
}

void SelectionScreen::enter(ui::Ui& ui) { ui.focus(kCard0); }

void SelectionScreen::toggle(int i) {
  for (int k = 0; k < n_; ++k)
    if (order_[k] == i) {
      for (int j = k; j + 1 < n_; ++j) order_[j] = order_[j + 1];
      --n_;
      return;
    }
  if (!allowed(i)) return;
  if (max_ == 1) n_ = 0;  // picking another one replaces the pick
  if (n_ < max_) order_[n_++] = i;
}

ui::Result SelectionScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!party_) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  char head[64];
  if (max_ == 1) std::snprintf(head, sizeof head, "Choose a Pok\xC3\xA9mon.");
  else if (min_ == max_) std::snprintf(head, sizeof head, "Choose %d Pok\xC3\xA9mon.", max_);
  else std::snprintf(head, sizeof head, "Choose %d to %d Pok\xC3\xA9mon.", min_, max_);
  ui::ground_text(p, 160, 6, head, 0.5f, th.text, Align::Center);
  for (int i = 0; i < party_->count; ++i) {
    const ui::Rect r = card_rect(i);
    const ui::Id id = static_cast<ui::Id>(kCard0 + i);
    const bool hit = ui.button(id, r, "");
    if (ui.focused() == id) focus_ = i;
    const mon::Pokemon& m = party_->mons[i];
    int pos = -1;
    for (int k = 0; k < n_; ++k)
      if (order_[k] == i) pos = k;
    draw_mon_card(p, *data_, m, r, sprites_, !allowed(i));
    if (pos >= 0) {
      p.outline(r.x, r.y, r.w, r.h, 2, th.accent, 0.58f);
      char tag[12];
      std::snprintf(tag, sizeof tag, "%d", pos + 1);
      p.rect(r.x + 3, r.y + 3, 14, 14, th.accent, 0.58f);
      p.text(r.x + 10, r.y + 3, tag, 0.38f, 0x000000FF, Align::Center, 0.59f);
    }
    if (hit) toggle(i);
  }
  ui::draw_footer(p, {0, 200, 320, 40});
  ui::Style ok;
  ok.primary = true;
  ok.disabled = n_ < min_ || n_ > max_;
  if (ui.button(kConfirmId, rect_of(216, 204, 96, 30), "Confirm", ok) && !ok.disabled) {
    confirmed_ = true;
    return ui::Result::Pop;
  }
  if (can_cancel_) {
    ui::Style back;
    back.glyph = "B";
    if (ui.button(kCancelId, rect_of(8, 204, 96, 30), "Cancel", back) || ui.act(Act::Cancel)) {
      ui.consume();
      n_ = 0;
      return ui::Result::Pop;
    }
  } else if (ui.act(Act::Cancel)) {
    ui.consume();
    n_ = 0;  // B clears the picks when there's no way out
  }
  return ui::Result::Stay;
}

void SelectionScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (!party_ || focus_ >= party_->count) return;
  const mon::Pokemon& m = party_->mons[focus_];
  const int h = sprites_ ? sprites_->battler(mon::art_body(m), mon::art_head(m), mon::art_pick(m), mon::art_shiny(m)) : -1;
  if (h >= 0) p.battler(h, 200 - 96, 8, 2.0f, false, 0.8f);
  draw_sprite_credit(p, sprites_, mon::art_body(m), mon::art_head(m), mon::art_pick(m), 200, 196, Align::Center, 0.8f);
  char line[48];
  std::snprintf(line, sizeof line, "%d of %d chosen", n_, max_);
  p.text(200, 210, line, 0.55f, th.text, Align::Center, 0.8f);
}

}  // namespace pif::screens
