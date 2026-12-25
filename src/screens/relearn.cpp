#include "screens/relearn.h"

#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

bool RelearnScreen::open(const mon::MonData* data, mon::Pokemon* p, ui::SpriteSource* sprites) {
  data_ = data;
  mon_ = p;
  sprites_ = sprites;
  cursor_ = scroll_ = n_ = 0;
  asking_ = done_ = false;
  wrapped_ = mon::kNone16;
  msg_.clear();
  if (!data_ || !mon_ || mon_->egg() || !mon::compose(*data_, mon_->body, mon_->head, &species_)) return false;
  n_ = mon::remembered_moves(*data_, *mon_, moves_, mon::kMaxLearned);
  return n_ > 0;
}

const char* RelearnScreen::name() const { return mon::display_name(*mon_, species_); }

void RelearnScreen::enter(ui::Ui& ui) { ui.focus(kRow0); }

void RelearnScreen::set_cursor(int c, ui::Ui& ui) {
  if (n_ == 0) return;
  cursor_ = (c % n_ + n_) % n_;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
}

void RelearnScreen::teach(int slot) {
  mon::MoveInfo mi, old;
  if (!data_->move(selected(), &mi)) return;
  char text[128];
  if (slot < mon::move_count(*mon_) && data_->move(mon_->moves[slot], &old))
    std::snprintf(text, sizeof text, "%s forgot %s and learned %s!", name(), old.name, mi.name);
  else
    std::snprintf(text, sizeof text, "%s learned %s!", name(), mi.name);
  done_ = mon::teach_move(*data_, mon_, selected(), slot);
  if (done_) msg_.show(text);
}

ui::Result RelearnScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!data_ || !mon_ || n_ == 0) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) return msg_.update(ui) && done_ ? ui::Result::Pop : ui::Result::Stay;
  if (asking_) {
    // With four moves the question is which to forget, otherwise yes or no.
    Prompt ask;
    ask.mode = Prompt::Mode::Choices;
    ask.serial = serial_;
    mon::MoveInfo mi[mon::kMaxMoves];
    const int known = mon::move_count(*mon_);
    const bool full = known == mon::kMaxMoves;
    if (full) {
      for (int i = 0; i < known; ++i) ask.choices[i] = data_->move(mon_->moves[i], &mi[i]) ? mi[i].name : "-";
      ask.choices[known] = "Don't teach it";
      ask.count = known + 1;
    } else {
      ask.choices[0] = "Yes";
      ask.choices[1] = "No";
      ask.count = 2;
    }
    ask.cancel_value = ask.count - 1;
    const PromptResult r = choices_.update(ui, ask);
    if (r.kind == PromptResult::Kind::Choose) {
      asking_ = false;
      ui.consume();
      if (r.value != ask.cancel_value) teach(full ? r.value : known);
      ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
    }
    return ui::Result::Stay;
  }

  ui::ground_text(p, 8, 7, "Remember which move?", 0.5f, th.accent);
  switch (ui.swipe(rect_of(0, 28, 320, 172))) {
    case ui::Swipe::Up: set_cursor(cursor_ + kRows < n_ ? cursor_ + kRows : n_ - 1, ui); break;
    case ui::Swipe::Down: set_cursor(cursor_ - kRows > 0 ? cursor_ - kRows : 0, ui); break;
    default: break;
  }
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + kRows) {
    if (ui.act(Act::Up)) {
      ui.consume();
      set_cursor(cursor_ - 1, ui);
    } else if (ui.act(Act::Down) && cursor_ + 1 < n_) {  // Down on the last one goes on to the buttons
      ui.consume();
      set_cursor(cursor_ + 1, ui);
    }
  }
  bool pick = false;
  if (th.pixel) ui::draw_card(p, {4, 28, 312, 174}, false, 0xF8F8F8FFu, 0.4f);
  for (int k = 0; k < kRows && scroll_ + k < n_; ++k) {
    const int c = scroll_ + k;
    const ui::Rect r = row_rect(k);
    const ui::Id id = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    mon::MoveInfo mi;
    if (!data_->move(moves_[c], &mi)) continue;
    bool hit;
    if (th.pixel) {
      hit = pixel_list_row(ui, id, r, was, mi.name, data_->type_name(mi.type), k + 1 < kRows && c + 1 < n_ && c + 1 != cursor_);
    } else {
      hit = ui.button(id, r, "");
      p.text(r.x + 8, r.y + 8, mi.name, 0.5f, th.text, Align::Left, 0.55f);
      p.text(r.x + r.w - 8, r.y + 8, data_->type_name(mi.type), 0.45f, th.dim, Align::Right, 0.55f);
      if (was) p.rect(r.x, r.y, 3, r.h, th.accent, 0.56f);
    }
    if (ui.focused() == id) cursor_ = c;
    if (hit && (was || ui.input().act == Act::Confirm)) pick = true;
  }
  if (th.pixel) {
    pixel_scrollbar(p, 302, 34, 162, scroll_, kRows, n_);
  } else if (n_ > kRows) {
    p.rect(300, 30, 10, 168, th.panel, 0.5f);
    p.rect(300, 30 + 168.0f * scroll_ / n_, 10, 168.0f * kRows / n_, th.dim, 0.51f);
  }

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  ui::Style primary;
  primary.primary = true;
  pick |= ui.button(kTeachId, rect_of(216, 208, 96, 28), "Teach", primary);
  if (pick) {
    ui.consume();
    asking_ = true;
    ++serial_;
  }
  return ui::Result::Stay;
}

void RelearnScreen::draw_top(ui::Painter& p) {
  mon::MoveInfo mi;
  if (!data_ || !mon_ || !data_->move(selected(), &mi)) return;
  const ui::Theme& th = ui::theme();
  static const char* const kCategory[] = {"Physical", "Special", "Status"};
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) ui::draw_card(p, {4, 12, 200, 200}, false, 0xFFFFFFFFu, 0.72f);
  const int handle = sprites_ ? sprites_->battler(mon::art_body(*mon_), mon::art_head(*mon_), mon::art_pick(*mon_), mon::art_shiny(*mon_)) : -1;
  if (handle >= 0) p.battler(handle, 8, 16, 2.0f, false, 0.75f);
  draw_sprite_credit(p, sprites_, mon::art_body(*mon_), mon::art_head(*mon_), mon::art_pick(*mon_), 104, th.pixel ? 218 : 212,
                     Align::Center, 0.8f);
  constexpr float x = 212;
  char buf[96];
  if (asking_) {
    const bool full = mon::move_count(*mon_) == mon::kMaxMoves;
    std::snprintf(buf, sizeof buf, full ? "Forget a move for" : "Teach %s?", mi.name);
    p.text(x, 20, buf, 0.5f, th.text, Align::Left, 0.8f);
    if (full) std::snprintf(buf, sizeof buf, "%s?", mi.name), p.text(x, 38, buf, 0.5f, th.text, Align::Left, 0.8f);
  } else {
    p.text(x, 20, name(), 0.7f, th.text, Align::Left, 0.8f);
  }
  p.text(x, 64, mi.name, 0.55f, th.accent, Align::Left, 0.8f);
  p.text(x, 84, data_->type_name(mi.type), 0.45f, ui::type_colour(data_->type_hash(mi.type)), Align::Left, 0.8f);
  p.text(x + 90, 84, kCategory[mi.category < 3 ? mi.category : 2], 0.45f, th.dim, Align::Left, 0.8f);
  char power[8] = "-", accuracy[8] = "-";
  if (mi.power > 1) std::snprintf(power, sizeof power, "%u", mi.power);
  if (mi.accuracy) std::snprintf(accuracy, sizeof accuracy, "%u", mi.accuracy);
  std::snprintf(buf, sizeof buf, "Pow. %s  Acc. %s  PP %u", power, accuracy, mi.pp);
  p.text(x, 104, buf, 0.42f, th.text, Align::Left, 0.8f);
  if (wrapped_ != selected()) {
    wrapped_ = selected();
    wrap_n_ = ui::wrap_text(p, mi.description, 0.42f, 180, &wrap_[0][0], kWrapChars, kWrapLines);
  }
  for (int i = 0; i < wrap_n_; ++i) p.text(x, 128 + 15.0f * i, wrap_[i], 0.42f, th.text, Align::Left, 0.8f);
}

}  // namespace pif::screens
