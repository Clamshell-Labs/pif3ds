#include "screens/mart.h"

#include <cstdio>
#include <cstring>

#include "screens/common.h"
#include "ui/wrap.h"
#include "world/mart.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
// Integer#to_s_formatted: thousands separated by commas.
// With "$", or as points.
void money_text(int v, bool points, char* out, size_t cap) {
  char digits[16];
  std::snprintf(digits, sizeof digits, "%d", v < 0 ? 0 : v);
  const int n = static_cast<int>(std::strlen(digits));
  size_t o = 0;
  if (!points) out[o++] = '$';
  for (int i = 0; i < n && o + 6 < cap; ++i) {
    if (i > 0 && (n - i) % 3 == 0) out[o++] = ',';
    out[o++] = digits[i];
  }
  std::snprintf(out + o, cap - o, "%s", points ? " pts" : "");
}
}  // namespace

void MartScreen::open(world::GameState* gs, const world::ScriptData* items, const uint32_t* stock, int count,
                      bool cant_sell, const char* speech, bool points) {
  gs_ = gs;
  items_ = items;
  stock_n_ = 0;
  for (int i = 0; i < count && stock_n_ < kMaxStock; ++i) stock_[stock_n_++] = stock[i];
  if (gs_ && items_) stock_n_ = world::mart_filter_stock(*gs_, *items_, stock_, stock_n_);
  cant_sell_ = cant_sell;
  points_ = points;
  std::snprintf(speech_, sizeof speech_, "%s", speech && *speech ? speech : "Welcome! How may I serve you?");
  tab_ = Tab::Buy;
  cursor_ = scroll_ = 0;
  qty_open_ = false;
  msg_.clear();
  next_msg_[0] = 0;
  refresh();
}

void MartScreen::refresh() {
  n_ = 0;
  if (tab_ == Tab::Buy) {
    for (int i = 0; i < stock_n_; ++i) list_[n_++] = stock_[i];
  } else {
    for (int i = 0; i < gs_->bag_count() && n_ < kMaxSell; ++i) list_[n_++] = gs_->bag_item(i);
  }
  if (cursor_ >= n_) cursor_ = n_ > 0 ? n_ - 1 : 0;
  if (scroll_ > cursor_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  bag_rev_ = gs_->revision();
}

uint32_t MartScreen::selected_item() const { return cursor_ < n_ ? list_[cursor_] : 0; }

int MartScreen::unit_price(uint32_t item) const {
  const int p = items_ && gs_ ? world::mart_price(*gs_, *items_, item) : 0;
  return tab_ == Tab::Buy ? p : p / 2;
}

void MartScreen::set_cursor(int c, ui::Ui& ui) {
  if (n_ == 0) return;
  cursor_ = (c % n_ + n_) % n_;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
}

void MartScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(n_ ? kRow0 : kBackId)); }

void MartScreen::say(const char* a, const char* b) {
  msg_.show(a);
  std::snprintf(next_msg_, sizeof next_msg_, "%s", b ? b : "");
}

void MartScreen::pick() {
  const uint32_t item = selected_item();
  if (!item || !items_) return;
  const char* name = items_->item_name(item);
  char text[160];
  if (tab_ == Tab::Buy) {
    qty_max_ = world::mart_max_buy(*gs_, *items_, item);
    if (qty_max_ <= 0) {
      say(points_ ? "You don't have enough points." : "You don't have enough money.");
      return;
    }
  } else {
    if (!world::item_can_sell(*items_, item)) {
      std::snprintf(text, sizeof text, "%s? Oh, no. I can't buy that.", name ? name : "That");
      say(text);
      return;
    }
    qty_max_ = gs_->item_quantity(item);
    if (qty_max_ <= 0) return;
  }
  qty_ = 1;
  qty_open_ = true;
  prompt_ready_ = false;
}

void MartScreen::confirm() {
  const uint32_t item = selected_item();
  qty_open_ = false;
  if (!item || !items_) return;
  const char* name = items_->item_name(item);
  char text[160], money[24];
  if (tab_ == Tab::Buy) {
    bool bonus = false;
    switch (world::mart_buy(*gs_, *items_, item, qty_, &bonus)) {
      case world::MartResult::Done:
        say("Here you are! Thank you!", bonus ? "I'll throw in a Premier Ball, too." : nullptr);
        // Important items leave the stock once bought.
        stock_n_ = world::mart_filter_stock(*gs_, *items_, stock_, stock_n_);
        break;
      case world::MartResult::NoMoney: say(points_ ? "You don't have enough points." : "You don't have enough money."); break;
      case world::MartResult::NoRoom: say("You have no more room in the Bag."); break;
      default: break;
    }
  } else {
    int paid = 0;
    if (world::mart_sell(*gs_, *items_, item, qty_, &paid) == world::MartResult::Done) {
      money_text(paid, points_, money, sizeof money);
      std::snprintf(text, sizeof text, "Turned over the %s and received %s.", name ? name : "item", money);
      say(text);
    }
  }
  refresh();
}

ui::Result MartScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!gs_ || !items_) return ui::Result::Pop;
  if (gs_->revision() != bag_rev_) refresh();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    if (msg_.update(ui) && next_msg_[0]) {
      msg_.show(next_msg_);
      next_msg_[0] = 0;
    }
    return ui::Result::Stay;
  }

  if (qty_open_) {
    const uint32_t item = selected_item();
    const char* name = items_->item_name(item);
    const bool important = tab_ == Tab::Buy && world::item_important(*items_, item);
    char line[160], money[24];
    const int total = unit_price(item) * qty_;
    money_text(total, points_, money, sizeof money);
    if (important)
      std::snprintf(line, sizeof line, "Certainly. You want %s. That will be %s. OK?", name ? name : "it", money);
    else if (tab_ == Tab::Buy)
      std::snprintf(line, sizeof line, "%s? Certainly. How many would you like?", name ? name : "That");
    else
      std::snprintf(line, sizeof line, "%s? How many would you like to sell?", name ? name : "That");
    if (th.pixel) {  // mock a10: the prompt and the quantity on cards
      ui::draw_card(p, {8, 8, 304, 76}, false, ui::theme().panel, 0.2f);
      ui::draw_card(p, {8, 90, 304, 108}, false, ui::theme().panel, 0.2f);
    }
    if (!prompt_ready_) {  // measuring text is slow on the console: once per panel
      prompt_n_ = ui::wrap_text(p, line, 0.5f, 296, &prompt_[0][0], 72, 3);
      prompt_ready_ = true;
    }
    for (int i = 0; i < prompt_n_; ++i) p.text(160, 24 + i * 20, prompt_[i], 0.5f, th.text, Align::Center, 0.5f);
    if (!important) {
      // pbChooseNumber: Up/Down change by one, Left/Right by ten, wrapping.
      int d = 0;
      if (ui.act(Act::Up)) d = 1;
      else if (ui.act(Act::Down)) d = -1;
      else if (ui.act(Act::Right)) d = 10;
      else if (ui.act(Act::Left)) d = -10;
      if (d) {
        ui.consume();
        int q = qty_ + d;
        if (d == 1 || d == -1) q = q > qty_max_ ? 1 : (q < 1 ? qty_max_ : q);
        else q = q > qty_max_ ? qty_max_ : (q < 1 ? 1 : q);
        qty_ = q;
      }
      ui::Style step;
      if (th.pixel) step.colour = 0x687880FFu;
      if (ui.button(kMinusId, rect_of(40, 100, 56, 40), "-", step)) qty_ = qty_ > 1 ? qty_ - 1 : qty_max_;
      if (ui.button(kPlusId, rect_of(224, 100, 56, 40), "+", step)) qty_ = qty_ < qty_max_ ? qty_ + 1 : 1;
      char q[16];
      std::snprintf(q, sizeof q, "x%d", qty_);
      p.text(160, 110, q, 0.8f, th.text, Align::Center, 0.5f);
    }
    char price[32];
    std::snprintf(price, sizeof price, "%s", money);
    p.text(160, 150, tab_ == Tab::Buy ? "Total" : "I can pay", 0.45f, th.dim, Align::Center, 0.5f);
    p.text(160, 168, price, 0.65f, th.accent, Align::Center, 0.5f);
    ui::draw_footer(p, {0, 204, 320, 36});
    ui::Style cancel;
    cancel.glyph = "B";
    if (ui.button(kCancelId, rect_of(8, 208, 96, 28), "Cancel", cancel) || ui.act(Act::Cancel)) {
      ui.consume();
      qty_open_ = false;
      set_cursor(cursor_, ui);
      return ui::Result::Stay;
    }
    ui::Style ok;
    ok.primary = true;
    ok.glyph = "A";
    const bool pressed = ui.button(kOkId, rect_of(216, 208, 96, 28), tab_ == Tab::Buy ? "Buy" : "Sell", ok);
    if (ui.focused() != kOkId && ui.focused() != kCancelId && ui.focused() != kMinusId && ui.focused() != kPlusId)
      ui.focus(kOkId);
    if (pressed || ui.act(Act::Confirm)) {
      ui.consume();
      confirm();
      set_cursor(cursor_, ui);
    }
    return ui::Result::Stay;
  }

  static const char* const kTabs[2] = {"Buy", "Sell"};
  const int tabs = cant_sell_ ? 1 : 2;
  const int t = ui.tabs(kTabsId, rect_of(0, 0, 320, 30), kTabs, tabs, static_cast<int>(tab_));
  if (t != static_cast<int>(tab_)) {
    tab_ = static_cast<Tab>(t);
    cursor_ = scroll_ = 0;
    refresh();
  }
  if (!cant_sell_ && (ui.act(Act::PrevPage) || ui.act(Act::NextPage))) {
    ui.consume();
    tab_ = tab_ == Tab::Buy ? Tab::Sell : Tab::Buy;
    cursor_ = scroll_ = 0;
    refresh();
  }
  switch (ui.swipe(rect_of(0, 32, 320, 168))) {
    case ui::Swipe::Up: set_cursor(cursor_ + kRows < n_ ? cursor_ + kRows : n_ - 1, ui); break;
    case ui::Swipe::Down: set_cursor(cursor_ - kRows > 0 ? cursor_ - kRows : 0, ui); break;
    default: break;
  }
  if (n_ == 0)
    ui::ground_text(p, 160, 100, tab_ == Tab::Buy ? "Nothing for sale." : "Your Bag is empty.", 0.5f, th.dim, Align::Center);
  const ui::Id f = ui.focused();
  const bool in_list = f >= kRow0 && f < kRow0 + kRows;
  if (in_list && n_ > 0 && (ui.act(Act::Up) || ui.act(Act::Down))) {
    const bool up = ui.act(Act::Up);
    if (up && cursor_ == 0) {
      ui.consume();
      ui.focus(kTabsId);
    } else if (up || cursor_ + 1 < n_) {  // Down on the last one goes on to the buttons
      ui.consume();
      set_cursor(cursor_ + (up ? -1 : 1), ui);
    }
  }
  if (th.pixel && n_ > 0) ui::draw_card(p, {4, 34, 312, 168}, false, ui::theme().panel, 0.4f);
  for (int k = 0; k < kRows && scroll_ + k < n_; ++k) {
    const int c = scroll_ + k;
    const ui::Rect r = row_rect(k);
    const ui::Id id = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    const uint32_t item = list_[c];
    const char* name = items_->item_name(item);
    char right[40], money[24];
    if (tab_ == Tab::Sell && !world::item_can_sell(*items_, item)) {
      std::snprintf(right, sizeof right, "x%d", gs_->item_quantity(item));
    } else {
      money_text(unit_price(item), points_, money, sizeof money);
      if (tab_ == Tab::Sell) std::snprintf(right, sizeof right, "x%d  %s", gs_->item_quantity(item), money);
      else std::snprintf(right, sizeof right, "%s", money);
    }
    bool hit;
    if (th.pixel) {
      // Mock a10: rows on one card, the selected one a blue capsule.
      const bool divider = k + 1 < kRows && c + 1 < n_ && c + 1 != cursor_;
      hit = pixel_list_row(ui, id, r, was, name ? name : "???", right, divider, 0x4888D8FFu);
      if (ui.focused() == id) cursor_ = c;
    } else {
      hit = ui.button(id, r, "");
      if (ui.focused() == id) cursor_ = c;
      p.text(r.x + 8, r.y + 7, name ? name : "???", 0.5f, th.text, Align::Left, 0.55f);
      p.text(r.x + r.w - 8, r.y + 7, right, 0.5f, th.dim, Align::Right, 0.55f);
      if (c == cursor_) p.rect(r.x, r.y, 3, r.h, th.accent, 0.56f);
    }
    if (hit && (was || ui.input().act == Act::Confirm)) {
      pick();
      if (qty_open_) ui.focus(kOkId);
      return ui::Result::Stay;
    }
  }
  if (th.pixel) pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n_);
  else if (n_ > kRows) {
    const float h = 164.0f * kRows / n_;
    p.rect(300, 36, 10, 164, th.panel, 0.5f);
    p.rect(300, 36 + 164.0f * scroll_ / n_, 10, h, th.dim, 0.51f);
  }

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Quit", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  char money[24], line[40];
  money_text(gs_->money, points_, money, sizeof money);
  std::snprintf(line, sizeof line, "%s", money);
  ui::ground_text(p, 304, 214, line, 0.5f, th.accent, Align::Right, 0.3f);
  return ui::Result::Stay;
}

// Mock a10: title bar, the selected item on a card, the clerk's line below.
void MartScreen::draw_top_pixel(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  const uint32_t kSh = ui::theme().shadow;
  char money[24], line[48];
  money_text(gs_ ? gs_->money : 0, points_, money, sizeof money);
  std::snprintf(line, sizeof line, "%s", money);
  ui::draw_top_title(p, "Pok\xC3\xA9 Mart");
  p.text_ds(394, 4, line, 0.5f, ui::theme().title_ink, ui::theme().title_shadow, Align::Right, 0.8f);
  ui::draw_card(p, {8, 28, 384, 112}, false, ui::theme().panel, 0.75f);
  ui::draw_card(p, {8, 148, 384, 84}, false, ui::theme().panel, 0.75f);
  p.text_ds(20, 158, "Clerk", 0.5f, ui::theme().mark, kSh, Align::Left, 0.8f);
  if (std::strcmp(speech_, speech_wrapped_) != 0) {
    std::snprintf(speech_wrapped_, sizeof speech_wrapped_, "%s", speech_);
    speech_n_ = ui::wrap_text(p, speech_, 0.5f, 356, &speech_wrap_[0][0], kWrapChars, 3);
  }
  for (int i = 0; i < speech_n_; ++i) p.text_ds(20, 178 + i * 16, speech_wrap_[i], 0.5f, th.text, kSh, Align::Left, 0.8f);
  const uint32_t item = selected_item();
  if (!item || !items_) return;
  world::ScriptData::ItemInfo info;
  items_->item_info(item, &info);
  const char* name = items_->item_name(item);
  p.text_ds(20, 38, name ? name : "???", 0.6f, th.text, kSh, Align::Left, 0.8f);
  money_text(unit_price(item), points_, money, sizeof money);
  std::snprintf(line, sizeof line, "%s", money);
  p.text_ds(380, 38, line, 0.5f, th.text, kSh, Align::Right, 0.8f);
  if (item != wrap_item_) {
    wrap_item_ = item;
    wrap_n_ = ui::wrap_text(p, info.description, 0.5f, 356, &wrap_[0][0], kWrapChars, kWrapLines);
  }
  for (int i = 0; i < wrap_n_ && i < 4; ++i) p.text_ds(20, 58 + i * 16, wrap_[i], 0.5f, th.text, kSh, Align::Left, 0.8f);
  std::snprintf(line, sizeof line, "In bag: %d", gs_->item_quantity(item));
  p.text_ds(20, 122, line, 0.45f, ui::theme().mark, kSh, Align::Left, 0.8f);
}

void MartScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) return draw_top_pixel(p);
  p.text(12, 8, speech_, 0.5f, th.accent, Align::Left, 0.8f);
  char money[24], line[48];
  money_text(gs_ ? gs_->money : 0, points_, money, sizeof money);
  std::snprintf(line, sizeof line, points_ ? "%s" : "Money  %s", money);
  ui::draw_panel(p, {260, 28, 132, 24}, false, 0.75f);
  p.text(386, 31, line, 0.5f, th.text, Align::Right, 0.8f);
  const uint32_t item = selected_item();
  if (!item || !items_) return;
  world::ScriptData::ItemInfo info;
  items_->item_info(item, &info);
  const char* name = items_->item_name(item);
  p.text(12, 34, name ? name : "???", 0.8f, th.text, Align::Left, 0.8f);
  std::snprintf(line, sizeof line, "In Bag: %d", gs_->item_quantity(item));
  p.text(12, 62, line, 0.5f, th.dim, Align::Left, 0.8f);
  if (item != wrap_item_) {
    wrap_item_ = item;
    wrap_n_ = ui::wrap_text(p, info.description, 0.55f, 376, &wrap_[0][0], kWrapChars, kWrapLines);
  }
  for (int i = 0; i < wrap_n_; ++i) p.text(12, 90 + i * 20, wrap_[i], 0.55f, th.text, Align::Left, 0.8f);
}

}  // namespace pif::screens
