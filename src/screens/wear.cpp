#include "screens/wear.h"

#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;
using world::GameState;
using world::WearData;

namespace {
constexpr uint32_t kHatsKit = symbol_hash("HATSDYEKIT"), kClothesKit = symbol_hash("CLOTHESDYEKIT");
constexpr const char *kTakeOff = "Take it off", *kDye = "Dye kit", *kSwap = "Swap hats", *kCancel = "Cancel";
constexpr int kDyeStep = 10;  // degrees, as in the game
}  // namespace

void WearScreen::open(GameState* gs, const WearData* wear, Mode mode, Kind kind, const uint32_t* stock, int count, bool free) {
  gs_ = gs;
  wear_ = wear;
  mode_ = mode;
  kind_ = kind;
  free_ = free;
  dyed_ = hats_shown_ = second_ = false;
  version_ = gs->hair_version;
  ask_ = Ask::None;
  msg_.clear();
  frame_ = 0;
  look_ = before_ = gs->look();
  n_ = cursor_ = scroll_ = 0;
  if (mode == Mode::Wardrobe) {
    list(kind);
    return;
  }
  if (mode == Mode::Dye) {
    second_ = kind == Kind::Hat && !gs->hat;
    return;
  }
  // The current hairstyle comes first, for its other colours.
  const int own = kind == Kind::Hair ? wear->index_of(kind, gs->worn_hair()) : -1;
  if (own >= 0) rows_[n_++] = static_cast<uint16_t>(own);
  for (int i = 0; i < count && n_ < kMaxRows; ++i) {
    const int at = wear->index_of(kind, stock[i]);
    if (at >= 0 && at != own) rows_[n_++] = static_cast<uint16_t>(at);
  }
  show_selected();
}

// The wardrobe's list of one kind, in the game's order, on what is worn.
void WearScreen::list(Kind k) {
  kind_ = k;
  n_ = cursor_ = scroll_ = 0;
  const uint32_t worn = k == Kind::Hat ? gs_->hat ? gs_->hat : gs_->hat2 : gs_->worn_clothes();
  WearData::Item it;
  for (int i = 0; wear_->get(k, i, &it) && n_ < kMaxRows; ++i) {
    const bool on = k == Kind::Hat ? it.id == gs_->hat || it.id == gs_->hat2 : it.id == worn;
    if (!on && !gs_->has_outfit(key(it.id))) continue;
    if (it.id == worn) cursor_ = n_;
    rows_[n_++] = static_cast<uint16_t>(i);
  }
  if (cursor_ >= kRows) scroll_ = cursor_ - kRows + 1;
  show_selected();
}

void WearScreen::enter(ui::Ui& ui) {
  if (mode_ == Mode::Dye) start_dye(second_, ui);
  else ui.focus(static_cast<ui::Id>(n_ ? kRow0 + cursor_ - scroll_ : kBackId));
}

void WearScreen::set_cursor(int c, ui::Ui& ui) {
  if (n_ == 0) {
    ui.focus(kBackId);
    return;
  }
  cursor_ = (c % n_ + n_) % n_;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
  show_selected();
}

// Tries the focused one on.
void WearScreen::show_selected() {
  look_ = gs_->look();
  WearData::Item it;
  if (!selected(&it)) return;
  const int dye = mode_ == Mode::Shop ? 0 : gs_->dye_of(key(it.id));
  if (kind_ == Kind::Clothes) {
    look_.clothes = it.id;
    look_.clothes_dye = static_cast<int16_t>(dye);
  } else if (kind_ == Kind::Hair) {
    look_.hair = it.id;
    look_.hair_version = version_;
    if (!hats_shown_) look_.hat = look_.hat2 = 0;
  } else if (it.id != gs_->hat2) {
    look_.hat = it.id;
    look_.hat_dye = static_cast<int16_t>(dye);
  }
}

void WearScreen::next_version(int looks) {
  version_ = static_cast<uint8_t>(version_ >= looks ? 1 : version_ + 1);
  ui::play_named_sound("GUI party switch");
}

void WearScreen::wear(uint32_t id, bool second) {
  if (kind_ == Kind::Clothes) {
    gs_->clothes = id;
  } else if (kind_ == Kind::Hair) {
    gs_->hair = id;
    gs_->hair_version = version_;
  } else {
    uint32_t& other = second ? gs_->hat : gs_->hat2;
    if (other == id) other = 0;
    (second ? gs_->hat2 : gs_->hat) = id;
  }
  gs_->touch();
  ui::play_named_sound("GUI naming tab swap start");
  show_selected();
}

void WearScreen::ask(Ask a, ui::Ui& ui) {
  ask_ = a;
  option_n_ = 0;
  auto add = [&](const char* s) { options_[option_n_++] = s; };
  if (a == Ask::Buy) {
    add("Yes");
    add("No");
  } else if (a == Ask::Wear) {
    add("Put it on");
    add("Not now");
  } else if (a == Ask::Place) {
    add("On top");
    add("Under the other");
    add(kCancel);
  } else {
    if (kind_ == Kind::Hat) {
      add(kTakeOff);
      if (gs_->hat && gs_->hat2) add(kSwap);
    }
    if (gs_->item_quantity(kind_ == Kind::Hat ? kHatsKit : kClothesKit) > 0) add(kDye);
    add(kCancel);
  }
  ui.focus(kAsk0);
}

ui::Result WearScreen::answer(Ask a, int choice, ui::Ui& ui) {
  ask_ = Ask::None;
  set_cursor(cursor_, ui);
  WearData::Item it;
  if (!selected(&it)) return ui::Result::Stay;
  char line[160];
  if (a == Ask::Buy && choice == 0) {
    if (gs_->money < price(it)) {
      msg_.show("You don't have enough money.");
      return ui::Result::Stay;
    }
    gs_->money -= price(it);
    gs_->touch();
    if (!free_) ui::play_named_sound("Mart buy item");
    if (kind_ == Kind::Hair) {
      wear(it.id, false);
      std::snprintf(line, sizeof line, "Your hairstyle was changed to %s!", it.name);
      msg_.show(line);
      return ui::Result::Stay;
    }
    gs_->add_outfit(key(it.id));
    ask(Ask::Wear, ui);
  } else if (a == Ask::Wear && choice == 0) {
    wear(it.id, false);
  } else if (a == Ask::Place && choice < 2) {
    wear(it.id, choice == 1);
  } else if (a == Ask::Worn) {
    const char* what = options_[choice];
    if (what == kTakeOff) {
      (it.id == gs_->hat ? gs_->hat : gs_->hat2) = 0;
      gs_->touch();
      ui::play_named_sound("GUI storage put down");
      look_ = gs_->look();
    } else if (what == kSwap) {
      const uint32_t hat = gs_->hat;
      gs_->hat = gs_->hat2;
      gs_->hat2 = hat;
      gs_->touch();
      ui::play_named_sound("GUI naming tab swap start");
      look_ = gs_->look();
    } else if (what == kDye) {
      start_dye(kind_ == Kind::Hat && it.id != gs_->hat, ui);
    }
  }
  return ui::Result::Stay;
}

void WearScreen::start_dye(bool second, ui::Ui& ui) {
  ask_ = Ask::Dye;
  second_ = second;
  look_ = before_ = gs_->look();
  ui.focus(kAsk0);
}

ui::Result WearScreen::update_dye(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  int16_t& dye = kind_ == Kind::Clothes ? look_.clothes_dye : kind_ == Kind::Hair ? look_.hair_dye : second_ ? look_.hat2_dye : look_.hat_dye;
  const int16_t was = kind_ == Kind::Clothes ? before_.clothes_dye : kind_ == Kind::Hair ? before_.hair_dye : second_ ? before_.hat2_dye : before_.hat_dye;
  char line[48];
  std::snprintf(line, sizeof line, "%s color: %d", kind_ == Kind::Clothes ? "Clothes" : kind_ == Kind::Hair ? "Hair" : "Hat", dye / kDyeStep);
  ui::ground_text(p, 160, 10, line, 0.55f, ui::theme().accent, Align::Center);
  auto shift = [&](int by) {
    dye = static_cast<int16_t>((dye + by + 360) % 360);
    ui::play_named_sound("GUI storage pick up");
  };
  if (ui.button(kAsk0, rect_of(8, 40, 148, 40), "Shift down")) shift(-kDyeStep);
  if (ui.button(kAsk0 + 1, rect_of(164, 40, 148, 40), "Shift up")) shift(kDyeStep);
  if (ui.button(kAsk0 + 2, rect_of(8, 88, kind_ == Kind::Hair ? 96 : 304, 40), kind_ == Kind::Hair ? "Reset" : "Remove dye")) {
    dye = 0;
    ui::play_named_sound("GUI storage put down");
  }
  if (kind_ == Kind::Hair) {
    if (ui.button(kAsk0 + 3, rect_of(112, 88, 96, 40), "Base color")) {
      WearData::Item it;
      version_ = look_.hair_version;
      next_version(wear_->find(kind_, look_.hair, &it) ? it.looks : 1);
      look_.hair_version = version_;
    }
    if (ui.button(kAsk0 + 4, rect_of(216, 88, 96, 40), "Hat")) {
      const bool off = look_.hat || look_.hat2;
      look_.hat = off ? 0 : before_.hat;
      look_.hat2 = off ? 0 : before_.hat2;
    }
  }
  ui::Style ok, back;
  ok.primary = true;
  back.glyph = "B";
  const bool done = ui.button(kAsk0 + 5, rect_of(8, 144, 304, 40), "Confirm", ok);
  if (!done && !ui.button(kBackId, rect_of(8, 192, 304, 40), "Never mind", back) && !ui.act(Act::Cancel)) return ui::Result::Stay;
  ui.consume();
  if (done) {
    dyed_ = dye != 0 && dye != was;
    if (kind_ == Kind::Clothes) {
      gs_->set_dye(look_.clothes, dye);
    } else if (kind_ == Kind::Hat) {
      gs_->set_dye((second_ ? look_.hat2 : look_.hat) ^ GameState::kHatBit, dye);
    } else {
      gs_->hair_dye = dye;
      gs_->hair_version = look_.hair_version;
    }
    gs_->touch();
  }
  ask_ = Ask::None;
  if (mode_ == Mode::Dye) return ui::Result::Pop;
  set_cursor(cursor_, ui);
  return ui::Result::Stay;
}

// Another colour of the hairstyle the player already has is free.
ui::Result WearScreen::leave() {
  WearData::Item it;
  if (kind_ == Kind::Hair && mode_ == Mode::Shop && selected(&it) && it.id == gs_->worn_hair() && version_ != gs_->hair_version) {
    gs_->hair_version = version_;
    gs_->touch();
  }
  return ui::Result::Pop;
}

ui::Result WearScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ++frame_;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    msg_.update(ui);
    return ui::Result::Stay;
  }
  if (ask_ == Ask::Dye) return update_dye(ui);
  WearData::Item it;
  char line[192], money[24];
  if (ask_ != Ask::None && selected(&it)) {
    if (ask_ == Ask::Buy && price(it)) std::snprintf(line, sizeof line, "Certainly. You want %s. That will be $%d. OK?", it.name, price(it));
    else if (ask_ == Ask::Buy) std::snprintf(line, sizeof line, "You want %s. OK?", it.name);
    else if (ask_ == Ask::Wear) std::snprintf(line, sizeof line, "%s is yours. Would you like to put it on right now?", it.name);
    else std::snprintf(line, sizeof line, "%s", it.name);
    const int h = option_n_ <= 2 ? 84 : 56;
    ui::draw_card(p, {8, 24, 304, static_cast<int16_t>(h)}, false, 0xF8F8F8FFu, 0.2f);
    char lines[3][72];
    const int n = ui::wrap_text(p, line, 0.5f, 280, &lines[0][0], 72, h > 60 ? 3 : 2);
    for (int i = 0; i < n; ++i) p.text(160, 34 + 20.0f * static_cast<float>(i), lines[i], 0.5f, th.text, Align::Center, 0.5f);
    for (int i = 0; i < option_n_; ++i) {
      ui::Style st;
      st.primary = i == 0;
      if (i == option_n_ - 1) st.glyph = "B";
      if (ui.button(static_cast<ui::Id>(kAsk0 + i), ask_rect(i, option_n_), options_[i], st) || (i == option_n_ - 1 && ui.act(Act::Cancel))) {
        ui.consume();
        return answer(ask_, i, ui);
      }
    }
    return ui::Result::Stay;
  }

  if (mode_ == Mode::Wardrobe) {
    static const char* const kTabs[] = {"Clothes", "Hats"};
    const int now = kind_ == Kind::Hat ? 1 : 0;
    for (int t = 0; t < 2; ++t) {
      ui::Style st;
      st.primary = t == now;
      if (ui.button(t ? kRightId : kLeftId, rect_of(8 + t * 156, 2, 148, 30), kTabs[t], st) && t != now) {
        list(t ? Kind::Hat : Kind::Clothes);
        set_cursor(cursor_, ui);
        return ui::Result::Stay;
      }
    }
  } else {
    ui::ground_text(p, 160, 10, kind_ == Kind::Hair ? "Which hairstyle?" : kind_ == Kind::Hat ? "Which hat?" : "Which clothes?", 0.55f,
                    th.accent, Align::Center);
  }
  switch (ui.swipe(rect_of(0, 32, 320, 168))) {
    case ui::Swipe::Up: set_cursor(cursor_ + kRows < n_ ? cursor_ + kRows : n_ - 1, ui); break;
    case ui::Swipe::Down: set_cursor(cursor_ > kRows ? cursor_ - kRows : 0, ui); break;
    default: break;
  }
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + kRows) {
    const bool up = ui.act(Act::Up), down = ui.act(Act::Down);
    if ((up && (cursor_ > 0 || mode_ == Mode::Shop)) || (down && (cursor_ < n_ - 1 || mode_ == Mode::Shop))) {
      ui.consume();
      set_cursor(cursor_ + (up ? -1 : 1), ui);
    } else if (ui.act(Act::Left) || ui.act(Act::Right)) {  // a page
      const int to = cursor_ + (ui.act(Act::Left) ? -kRows : kRows);
      ui.consume();
      set_cursor(to < 0 ? 0 : to >= n_ ? n_ - 1 : to, ui);
    }
  }
  ui::draw_card(p, {4, 34, 312, 168}, false, 0xF8F8F8FFu, 0.4f);
  if (n_ == 0) p.text(160, 100, "There is nothing here.", 0.5f, th.dim, Align::Center, 0.5f);
  for (int k = 0; k < kRows && scroll_ + k < n_; ++k) {
    const int c = scroll_ + k;
    const ui::Id id = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    if (!wear_->get(kind_, rows_[c], &it)) continue;
    const char* right = "";
    const bool worn = kind_ == Kind::Clothes ? it.id == gs_->worn_clothes()
                      : kind_ == Kind::Hair  ? it.id == gs_->worn_hair()
                                             : it.id == gs_->hat || it.id == gs_->hat2;
    if (mode_ == Mode::Wardrobe) {
      right = !worn ? "" : kind_ == Kind::Hat && gs_->hat && gs_->hat2 ? it.id == gs_->hat ? "On top" : "Under" : "On";
    } else if (kind_ == Kind::Hair ? worn : gs_->has_outfit(key(it.id))) {
      right = kind_ == Kind::Hair ? "Yours" : worn ? "On" : "Owned";
    } else if (price(it) == 0) {
      right = "Free";
    } else {
      std::snprintf(money, sizeof money, "$%d", price(it));
      right = money;
    }
    const bool divider = k + 1 < kRows && c + 1 < n_ && c + 1 != cursor_;
    const bool hit = pixel_list_row(ui, id, row_rect(k), was, it.name, right, divider, 0x4888D8FFu);
    if (ui.focused() == id && cursor_ != c) {
      cursor_ = c;
      show_selected();
    }
    if (!hit || (!was && ui.input().act != Act::Confirm)) continue;
    if (mode_ == Mode::Wardrobe) {
      if (worn) {
        if (kind_ == Kind::Hat || gs_->item_quantity(kClothesKit) > 0) ask(Ask::Worn, ui);
      } else if (kind_ == Kind::Hat && (gs_->hat || gs_->hat2)) {
        ask(Ask::Place, ui);
      } else {
        wear(it.id, false);
      }
    } else if (kind_ == Kind::Hair && worn) {
      if (version_ == gs_->hair_version) {
        msg_.show("This is your current hairstyle!");
      } else {
        wear(it.id, false);
        msg_.show("Your hair has a new color!");
      }
    } else {
      ask(kind_ != Kind::Hair && gs_->has_outfit(key(it.id)) ? Ask::Wear : Ask::Buy, ui);
    }
    return ui::Result::Stay;
  }
  pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n_);
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 88, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return leave();
  }
  if (mode_ == Mode::Shop && kind_ == Kind::Hair && selected(&it)) {
    if (ui.button(kLeftId, rect_of(100, 208, 66, 28), "Color")) {
      next_version(it.looks);
      show_selected();
    }
    if (ui.button(kRightId, rect_of(170, 208, 52, 28), "Hat")) {
      hats_shown_ = !hats_shown_;
      show_selected();
    }
  }
  if (mode_ == Mode::Shop) {
    std::snprintf(money, sizeof money, "$%d", static_cast<int>(gs_->money));
    ui::ground_text(p, 312, 214, money, 0.5f, th.accent, Align::Right, 0.3f);
  }
  return ui::Result::Stay;
}

void WearScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  p.rect(0, 0, 400, 240, 0xC8DCE0FFu, 0.7f);
  ui::draw_card(p, {12, 32, 184, 192}, false, 0xF8F8F8FFu, 0.71f);
  p.player_front(look_, 24, 48, 2, 0.74f);
  ui::draw_card(p, {204, 32, 184, 128}, false, 0xF8F8F8FFu, 0.71f);
  ui::draw_card(p, {204, 168, 184, 56}, false, 0xF8F8F8FFu, 0.71f);
  // Walking on the spot, turning now and then.
  static constexpr int kDirs[4] = {2, 4, 8, 6};
  p.player_walk(look_, frame_ / 10 % 4, kDirs[frame_ / 120 % 4], 296, 216, 0.74f);
  WearData::Item it;
  const uint32_t worn = kind_ == Kind::Clothes ? look_.clothes : kind_ == Kind::Hair ? look_.hair : second_ ? look_.hat2 : look_.hat;
  if (!(mode_ == Mode::Dye ? wear_->find(kind_, worn, &it) : selected(&it))) return;
  const int at = mode_ == Mode::Dye ? -1 : rows_[cursor_] * 3 + static_cast<int>(kind_);
  if (wrapped_ != at) {
    wrapped_ = at;
    wrapped_n_ = ui::wrap_text(p, it.description, 0.42f, 168, &text_[0][0], sizeof text_[0], 6);
  }
  p.text_ds(212, 40, it.name, 0.5f, th.text, 0xD0D0C8FFu, Align::Left, 0.75f);
  for (int i = 0; i < wrapped_n_; ++i) p.text(212, 60 + 16.0f * static_cast<float>(i), text_[i], 0.42f, th.text, Align::Left, 0.75f);
}

}  // namespace pif::screens
