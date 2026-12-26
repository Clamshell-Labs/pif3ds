#include "screens/sprite_picker.h"

#include <cstdio>

#include "screens/common.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

ui::Rect SpritePicker::cell_rect(int i) { return rect_of(7 + (i % 3) * 103, 3 + (i / 3) * 102, 100, 100); }

void SpritePicker::open(ui::SpriteSource* sprites, uint16_t body, uint16_t head, uint8_t pick, const char* name,
                        uint8_t shiny) {
  sprites_ = sprites;
  body_ = body;
  head_ = head;
  shiny_ = shiny;
  std::snprintf(name_, sizeof name_, "%s", name ? name : "");
  picks_[0] = 0;
  constexpr int kMax = static_cast<int>(sizeof picks_) - 1;
  const int more = sprites ? sprites->alternates(body, head, picks_ + 1, kMax) : 0;
  n_ = 1 + (more < kMax ? more : kMax);
  picked_ = 0;
  for (int i = 1; i < n_; ++i)
    if (picks_[i] == pick) picked_ = i;
  shown_ = picked_;
  page_ = picked_ / kPerPage;
}

void SpritePicker::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(kCell0 + shown_ % kPerPage)); }

void SpritePicker::turn(ui::Ui& ui, int by) {
  ui.consume();
  page_ = (page_ + by + pages()) % pages();
  shown_ = page_ * kPerPage;
  ui.focus(kCell0);
}

ui::Result SpritePicker::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, 320, 240});
  for (int c = 0; c < kPerPage; ++c) {
    const int i = page_ * kPerPage + c;
    if (i >= n_) break;
    const ui::Rect r = cell_rect(c);
    const ui::Id id = static_cast<ui::Id>(kCell0 + c);
    if (ui.button(id, r, "")) picked_ = shown_ = i;
    else if (ui.focused() == id) shown_ = i;
    if (const int h = sprites_->battler(body_, head_, picks_[i], shiny_); h >= 0)
      p.battler(h, static_cast<float>(r.x + 2), static_cast<float>(r.y + 2), 1.0f, false, 0.55f);
    if (i == picked_) p.outline(r.x, r.y, r.w, r.h, 3, th.primary, 0.6f);
  }

  ui::draw_footer(p, {0, 208, 320, 32});
  ui::Style back;
  back.glyph = "B";
  const bool close = ui.button(kBackId, rect_of(4, 212, 72, 24), "Back", back);
  char text[32];
  if (pages() > 1) {
    ui::Style l, r;
    l.glyph = "L";
    r.glyph = "R";
    const bool prev = ui.button(kPrevId, rect_of(196, 212, 58, 24), "<", l);
    const bool next = ui.button(kNextId, rect_of(258, 212, 58, 24), ">", r);
    std::snprintf(text, sizeof text, "Page %d/%d", page_ + 1, pages());
    p.text(136, 217, text, 0.45f, th.dim, Align::Center);
    const ui::Swipe sw = ui.swipe(rect_of(0, 0, 320, 208));
    if (prev || ui.act(Act::PrevPage) || sw == ui::Swipe::Right) turn(ui, -1);
    else if (next || ui.act(Act::NextPage) || sw == ui::Swipe::Left) turn(ui, 1);
  }
  if (close || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void SpritePicker::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) ui::draw_picture_frame(p, {4, 12, 200, 200});
  ui::draw_info_frame(p, {206, 12, 190, 200});
  const int h = sprites_ ? sprites_->battler(body_, head_, picks_[shown_], shiny_) : -1;
  if (h >= 0) p.battler(h, 8, 16, 2.0f, false, 0.75f);
  char text[48];
  const float kX = ui::info_text_x();
  p.text(kX, 24, name_, 0.7f, th.text, Align::Left, 0.8f);
  std::snprintf(text, sizeof text, "Sprite %d of %d", shown_ + 1, n_);
  p.text(kX, 56, text, 0.5f, th.text, Align::Left, 0.8f);
  const char* who = sprites_ ? sprites_->author(body_, head_, picks_[shown_]) : nullptr;
  if (who && who[0]) {
    p.text(kX, 84, "Drawn by", 0.42f, th.dim, Align::Left, 0.8f);
    p.text(kX, 100, who, 0.5f, th.text, Align::Left, 0.8f);
  }
  if (shown_ == picked_) p.text(kX, 140, "In use", 0.5f, th.accent, Align::Left, 0.8f);
}

}  // namespace pif::screens
