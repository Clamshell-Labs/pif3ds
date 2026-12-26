#include "screens/trainer_card.h"

#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "mon/balls.h"
#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
constexpr float kX = 72, kY = 24;  // the game's 512x384 at half size, in the middle

void money_text(int v, char* out, size_t cap) {
  if (v >= 1000000) std::snprintf(out, cap, "$%d,%03d,%03d", v / 1000000, v / 1000 % 1000, v % 1000);
  else if (v >= 1000) std::snprintf(out, cap, "$%d,%03d", v / 1000, v % 1000);
  else std::snprintf(out, cap, "$%d", v < 0 ? 0 : v);
}

// generate_front_trainer_sprite_bitmap: the player, holding the first Pokémon's ball.
void draw_player(ui::Painter& p, const world::GameState& gs, float x, float y, float depth) {
  if (!p.player_front(gs.look(), x, y, 1, depth)) return;
  if (gs.party.count > 0) p.still(mon::ball_at(gs.party.mons[0].ball), x + 22, y + 21, depth + 0.004f);
}
}  // namespace

bool draw_trainer_card(ui::Painter& p, const world::GameState& gs, uint32_t background, const char* saved) {
  constexpr float kD = 0.72f;
  if (!p.still(background, kX, kY, kD) && !p.still(symbol_hash("Trainer Card/backgrounds/BLUE"), kX, kY, kD)) return false;
  const bool champion = gs.switch_on(12);
  p.still(champion ? symbol_hash("Trainer Card/overlay_postgame") : symbol_hash("Trainer Card/overlay"), kX, kY, kD + 0.01f);
  draw_player(p, gs, kX + 160, kY + 40, kD + 0.02f);

  constexpr uint32_t kInk = 0xFFFFFFFFu, kShade = 0x283038FFu;  // readable on the dark backgrounds too
  char v[5][40];
  std::snprintf(v[0], sizeof v[0], "%s", gs.player_name);
  money_text(gs.money, v[1], sizeof v[1]);
  std::snprintf(v[2], sizeof v[2], "%d/%d", gs.dex_owned_count(), gs.dex_seen_count());
  const unsigned min = static_cast<unsigned>(gs.play_seconds / 60);
  if (min >= 60) std::snprintf(v[3], sizeof v[3], "%uh %um", min / 60, min % 60);
  else std::snprintf(v[3], sizeof v[3], "%um", min);
  std::snprintf(v[4], sizeof v[4], "%s", saved ? saved : "");
  static const char* const kLabels[5] = {"Name", "Money", "Pok\xC3\xA9" "dex", "Time", "Saved"};
  for (int i = 0; i < (saved ? 5 : 4); ++i) {
    const float y = kY + 33 + 24.0f * static_cast<float>(i);
    p.text_ds(kX + 17, y, kLabels[i], 0.45f, kInk, kShade, Align::Left, kD + 0.03f);
    p.text_ds(kX + 151, y, v[i], 0.45f, kInk, kShade, Align::Right, kD + 0.03f);
  }
  char id[16];
  std::snprintf(id, sizeof id, "%05u", static_cast<unsigned>(gs.trainer_id & 0xFFFF));
  if (!champion) p.text_ds(kX + 200, kY + 20, "Trainer ID", 0.45f, kInk, kShade, Align::Center, kD + 0.03f);
  p.text_ds(kX + 200, kY + 33, id, 0.45f, kInk, kShade, Align::Center, kD + 0.03f);
  for (int i = 0; i < (champion ? 16 : 8); ++i)
    if (gs.badges >> i & 1)
      p.still_part(symbol_hash("Trainer Card/icon_badges"), kX + 36 + 24.0f * static_cast<float>(i % 8),
                   kY + (champion ? i < 8 ? 155 : 172 : 156), i % 8 * 16, i / 8 * 16, 16, 16, kD + 0.03f);
  return true;
}

void CardScreen::open(world::GameState* gs, const world::CardData* cards, const uint32_t* sold, int count, int price) {
  gs_ = gs;
  cards_ = cards;
  shop_ = sold != nullptr;
  bought_ = false;
  price_ = price;
  n_ = cursor_ = scroll_ = 0;
  ask_ = Ask::None;
  msg_.clear();
  const uint32_t* from = shop_ ? sold : gs->cards;
  for (int i = 0; i < (shop_ ? count : gs->card_count) && n_ < world::GameState::kCards; ++i) {
    if (!shop_ && from[i] == gs->card) cursor_ = n_;
    list_[n_++] = from[i];
  }
  if (cursor_ >= kRows) scroll_ = cursor_ - kRows + 1;
}

void CardScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(n_ ? kRow0 + cursor_ - scroll_ : kBackId)); }

void CardScreen::set_cursor(int c, ui::Ui& ui) {
  if (n_ == 0) return;
  cursor_ = (c % n_ + n_) % n_;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
}

ui::Result CardScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    msg_.update(ui);
    return ui::Result::Stay;
  }
  char line[128], money[24];
  if (ask_ != Ask::None) {
    const char* name = cards_->name(selected());
    if (ask_ == Ask::Buy) {
      money_text(price_, money, sizeof money);
      std::snprintf(line, sizeof line, "Purchase the %s background for %s?", name, money);
    } else {
      std::snprintf(line, sizeof line, "You purchased the %s background! Use it for your Trainer Card now?", name);
    }
    ui::draw_card(p, {8, 24, 304, 84}, false, ui::theme().panel, 0.2f);
    char wrapped[3][72];
    const int lines = ui::wrap_text(p, line, 0.5f, 280, &wrapped[0][0], 72, 3);
    for (int i = 0; i < lines; ++i) p.text(160, 38 + 20.0f * static_cast<float>(i), wrapped[i], 0.5f, th.text, Align::Center, 0.5f);
    ui::Style yes, no;
    yes.primary = true;
    no.glyph = "B";
    if (ui.button(kYesId, rect_of(8, 124, 304, 44), ask_ == Ask::Buy ? "Purchase" : "Use it", yes)) {
      if (ask_ == Ask::Use) {
        gs_->card = selected();
        gs_->touch();
        ui::play_named_sound("GUI trainer card open");
        return ui::Result::Pop;
      }
      if (gs_->money < price_) {
        ask_ = Ask::None;
        msg_.show("You don't have enough money.");
        set_cursor(cursor_, ui);
        return ui::Result::Stay;
      }
      gs_->money -= price_;
      gs_->add_card(selected());
      bought_ = true;
      ui::play_named_sound("Item get", true);
      ask_ = Ask::Use;
      ui.focus(kYesId);
      return ui::Result::Stay;
    }
    if (ui.button(kNoId_, rect_of(8, 178, 304, 44), ask_ == Ask::Buy ? "Cancel" : "Not now", no) || ui.act(Act::Cancel)) {
      ui.consume();
      if (ask_ == Ask::Use) return ui::Result::Pop;
      ask_ = Ask::None;
      set_cursor(cursor_, ui);
    }
    return ui::Result::Stay;
  }

  ui::ground_text(p, 160, 10, shop_ ? "Which background?" : "Trainer Card backgrounds", 0.55f, th.accent, Align::Center);
  switch (ui.swipe(rect_of(0, 32, 320, 168))) {
    case ui::Swipe::Up: set_cursor(cursor_ + kRows < n_ ? cursor_ + kRows : n_ - 1, ui); break;
    case ui::Swipe::Down: set_cursor(cursor_ > kRows ? cursor_ - kRows : 0, ui); break;
    default: break;
  }
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + kRows && (ui.act(Act::Up) || ui.act(Act::Down))) {
    const int step = ui.act(Act::Up) ? -1 : 1;
    if (step < 0 || cursor_ + 1 < n_) {  // Down on the last one goes on to Back
      ui.consume();
      set_cursor(cursor_ + step, ui);
    }
  }
  ui::draw_card(p, {4, 34, 312, 168}, false, ui::theme().panel, 0.4f);
  money_text(price_, money, sizeof money);
  for (int k = 0; k < kRows && scroll_ + k < n_; ++k) {
    const int c = scroll_ + k;
    const ui::Id id = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    const char* right = shop_ ? money : list_[c] == gs_->card ? "In use" : "";
    const bool divider = k + 1 < kRows && c + 1 < n_ && c + 1 != cursor_;
    const bool hit = pixel_list_row(ui, id, row_rect(k), was, cards_->name(list_[c]), right, divider, 0x4888D8FFu);
    if (ui.focused() == id) cursor_ = c;
    if (!hit || (!was && ui.input().act != Act::Confirm)) continue;
    if (shop_) {
      ask_ = Ask::Buy;
      ui.focus(kYesId);
      return ui::Result::Stay;
    }
    gs_->card = list_[c];
    gs_->touch();
    ui::play_named_sound("GUI trainer card open");
  }
  pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n_);
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  money_text(gs_->money, money, sizeof money);
  if (shop_) ui::ground_text(p, 304, 214, money, 0.5f, th.accent, Align::Right, 0.3f);
  return ui::Result::Stay;
}

void CardScreen::draw_top(ui::Painter& p) {
  p.rect(0, 0, 400, 240, 0x100818FFu, 0.7f);
  if (gs_) draw_trainer_card(p, *gs_, selected(), nullptr);
}

}  // namespace pif::screens
