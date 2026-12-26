#include "screens/hat.h"

#include <algorithm>

namespace pif::screens {

using mon::Hat;
using ui::Act;
using ui::Align;

namespace {
constexpr int kUnlocked = 770;  // SWITCH_UNLOCKED_POKEMON_HATS
constexpr int kTurnShift = 60;  // flipHatVertically: (hat height - 40), halved
}  // namespace

bool HatScreen::allowed(const mon::Pokemon& m) const {
  if (!gs_ || !wear_ || m.egg() || m.body >= mon::kTripleBase || !gs_->switch_on(kUnlocked)) return false;
  for (int i = 0; i < wear_->count(world::WearKind::Hat); ++i) {
    world::WearData::Item it;
    if (wear_->get(world::WearKind::Hat, i, &it) && gs_->has_outfit(it.id ^ world::GameState::kHatBit)) return true;
  }
  return false;
}

void HatScreen::open(const mon::MonData* data, ui::SpriteSource* sprites, mon::Pokemon* m) {
  data_ = data;
  sprites_ = sprites;
  mon_ = m;
  mon::compose(*data, m->body, m->head, &species_);
  hat_ = m->hat;
  n_ = at_ = 0;
  for (int i = 0; i < wear_->count(world::WearKind::Hat) && n_ < world::GameState::kOutfits; ++i) {
    world::WearData::Item it;
    if (!wear_->get(world::WearKind::Hat, i, &it) || !gs_->has_outfit(it.id ^ world::GameState::kHatBit)) continue;
    if (it.id == hat_.id) at_ = n_;
    owned_[n_++] = static_cast<uint16_t>(i);
  }
  msg_.clear();
  step_ = Step::Menu;
  dragging_ = false;
}

void HatScreen::enter(ui::Ui& ui) { go(Step::Menu, ui); }

void HatScreen::go(Step s, ui::Ui& ui) {
  step_ = s;
  held_ = 0;
  dragging_ = false;
  if (s == Step::Pick) show(at_);
  ui.focus(s == Step::Pick || s == Step::Place ? kDoneId : kChoice0);
}

void HatScreen::show(int i) {
  if (n_ == 0) return;
  at_ = (i + n_) % n_;
  world::WearData::Item it;
  if (wear_->get(world::WearKind::Hat, owned_[at_], &it)) hat_.id = it.id;
}

void HatScreen::move(int dx, int dy) {
  hat_.x = static_cast<int8_t>(std::clamp(hat_.x + dx * Hat::kStep, Hat::kMinX, Hat::kMaxX));
  hat_.y = static_cast<int8_t>(std::clamp(hat_.y + dy * Hat::kStep, Hat::kMinY, Hat::kMaxY));
}

void HatScreen::turn_over() {
  hat_.flip_y = !hat_.flip_y;
  hat_.y = static_cast<int8_t>(std::clamp(hat_.y + (hat_.flip_y ? -kTurnShift : kTurnShift), Hat::kMinY, Hat::kMaxY));
}

// Returns the option picked, the last one for B, or -1.
int HatScreen::ask(ui::Ui& ui, const char* question, const char* const* options, int n) {
  ui::ground_text(ui.painter(), 8, 12, question, 0.5f, ui::theme().accent);
  for (int i = 0; i < n; ++i) {
    ui::Style st;
    st.primary = i == 0;
    st.disabled = step_ == Step::Menu && i == 1 && !mon_->hat.id;
    if (ui.button(static_cast<ui::Id>(kChoice0 + i), ChoicePanel::choice_rect(i, n), options[i], st)) return i;
  }
  if (!ui.act(Act::Cancel)) return -1;
  ui.consume();
  return n - 1;
}

ui::Result HatScreen::update(ui::Ui& ui) {
  static const char* const kMenu[] = {"Put on hat", "Remove hat", "Back"};
  static const char* const kYesNo[] = {"Yes", "No"};
  if (!mon_) return ui::Result::Pop;
  ui::draw_ground(ui.painter(), {0, 0, 320, 240});
  if (msg_.active()) {
    msg_.update(ui);
    return ui::Result::Stay;
  }
  char text[96];
  const char* name = mon::display_name(*mon_, species_);
  switch (step_) {
    case Step::Over: return ui::Result::Pop;
    case Step::Menu: {
      const int c = ask(ui, "What should you do?", kMenu, 3);
      if (c == 0) go(Step::Pick, ui);
      else if (c == 1) go(Step::Remove, ui);
      else if (c == 2) return ui::Result::Pop;
      break;
    }
    case Step::Remove: {
      std::snprintf(text, sizeof text, "Remove %s's hat?", name);
      const int c = ask(ui, text, kYesNo, 2);
      if (c == 0) {
        mon_->hat = hat_ = Hat{};
        std::snprintf(text, sizeof text, "%s's hat was removed.", name);
        msg_.show(text);
        step_ = Step::Over;
      } else if (c == 1) {
        go(Step::Menu, ui);
      }
      break;
    }
    case Step::Reset: {
      const int c = ask(ui, "Reset hat position?", kYesNo, 2);
      if (c == 0) {
        const uint32_t id = hat_.id;
        hat_ = Hat{};
        hat_.id = id;
      }
      if (c >= 0) go(from_, ui);
      break;
    }
    case Step::Pick: update_pick(ui); break;
    case Step::Place: update_place(ui); break;
  }
  return ui::Result::Stay;
}

void HatScreen::update_pick(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (ui.act(Act::Left) || ui.act(Act::Right)) {
    show(at_ + (ui.act(Act::Left) ? -1 : 1));
    ui.consume();
  }
  char text[48];
  ui::ground_text(p, 8, 10, "Choose a hat", 0.5f, th.accent);
  ui::draw_card(p, kPad, false, ui::theme().panel, 0.4f);
  if (ui.button(kPrevId, rect_of(18, 76, 44, 40), "<")) show(at_ - 1);
  if (ui.button(kNextId, rect_of(258, 76, 44, 40), ">")) show(at_ + 1);
  world::WearData::Item it;
  if (n_ && wear_->get(world::WearKind::Hat, owned_[at_], &it)) p.text(160, 82, it.name, 0.55f, th.text, Align::Center, 0.55f);
  std::snprintf(text, sizeof text, "%d of %d", at_ + 1, n_);
  p.text(160, 104, text, 0.45f, th.dim, Align::Center, 0.55f);
  update_place(ui);
}

// The buttons of both steps, and in the second one moving the hat.
void HatScreen::update_place(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const bool placing = step_ == Step::Place;
  if (placing) {
    const ui::InputFrame& in = ui.input();
    const uint32_t dirs = ui::keys::Up | ui::keys::Down | ui::keys::Left | ui::keys::Right;
    if (in.held & dirs) {
      // As Input.repeat?: at once, then again and again after a moment.
      if (held_ == 0 || (held_ >= 24 && held_ % 4 == 0))
        move((in.held & ui::keys::Right ? 1 : 0) - (in.held & ui::keys::Left ? 1 : 0),
             (in.held & ui::keys::Down ? 1 : 0) - (in.held & ui::keys::Up ? 1 : 0));
      ++held_;
    } else {
      held_ = 0;
    }
    if (ui.act(Act::Up) || ui.act(Act::Down) || ui.act(Act::Left) || ui.act(Act::Right)) ui.consume();
    // The pen drags it; the picture above is twice as large, so every step counts.
    if (in.touch.held && kPad.contains(in.touch.land_x, in.touch.land_y)) {
      if (!dragging_) drag_x_ = in.touch.x, drag_y_ = in.touch.y;
      dragging_ = true;
      const int dx = (in.touch.x - drag_x_) / (2 * Hat::kStep), dy = (in.touch.y - drag_y_) / (2 * Hat::kStep);
      move(dx, dy);
      drag_x_ += dx * 2 * Hat::kStep;
      drag_y_ += dy * 2 * Hat::kStep;
    } else {
      dragging_ = false;
    }
    ui::ground_text(p, 8, 10, "Move the hat", 0.5f, th.accent);
    ui::draw_card(p, kPad, false, ui::theme().panel, 0.4f);
    p.text(160, 78, "Use the D-pad,", 0.5f, th.text, Align::Center, 0.55f);
    p.text(160, 98, "or drag the pen here.", 0.5f, th.text, Align::Center, 0.55f);
  }
  ui::Style l, r, x, back, done;
  l.glyph = "L";
  r.glyph = "R";
  x.glyph = "X";
  back.glyph = "B";
  done.primary = true;
  done.glyph = "A";
  if (ui.button(kFlipXId, rect_of(8, 166, 98, 28), "Mirror", l) || ui.act(Act::PrevPage)) hat_.flip_x = !hat_.flip_x;
  if (ui.button(kFlipYId, rect_of(111, 166, 98, 28), "Turn over", r) || ui.act(Act::NextPage)) turn_over();
  if (ui.button(kResetId, rect_of(214, 166, 98, 28), "Reset", x) || ui.act(Act::Alt)) {
    ui.consume();
    from_ = step_;
    go(Step::Reset, ui);
    return;
  }
  ui::draw_footer(p, {0, 204, 320, 36});
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (!placing) hat_ = mon_->hat;
    go(placing ? Step::Pick : Step::Menu, ui);
  } else if (ui.button(kDoneId, rect_of(216, 208, 96, 28), placing ? "Put on" : "Next", done)) {
    if (!placing) {
      go(Step::Place, ui);
      return;
    }
    mon_->hat = hat_;
    char text[96];
    std::snprintf(text, sizeof text, "%s put on a hat!", mon::display_name(*mon_, species_));
    msg_.show(text);
    step_ = Step::Over;
  }
}

void HatScreen::draw_top(ui::Painter& p) {
  if (!mon_) return;
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) ui::draw_picture_frame(p, {4, 12, 200, 200});
  ui::draw_info_frame(p, {206, 12, 190, 200});
  mon::Pokemon shown = *mon_;
  shown.hat = hat_;
  if (const int h = mon_picture(sprites_, shown); h >= 0) p.battler(h, 8, 16, 2.0f, false, 0.75f);
  draw_sprite_credit(p, sprites_, shown.body, shown.head, shown.sprite, 104, th.pixel ? 218 : 212);
  p.text(ui::info_text_x(), 20, mon::display_name(shown, species_), 0.75f, th.text, Align::Left, 0.8f);
  world::WearData::Item it;
  if (hat_.id && wear_->find(world::WearKind::Hat, hat_.id, &it)) {
    p.text(ui::info_text_x(), 56, "Hat", 0.42f, th.dim, Align::Left, 0.8f);
    p.text(ui::info_text_x(), 72, it.name, 0.5f, th.text, Align::Left, 0.8f);
  }
}

}  // namespace pif::screens
