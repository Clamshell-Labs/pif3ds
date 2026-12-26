#include "screens/pc.h"

#include "core/symbol.h"
#include "screens/bag.h"
#include "screens/quest_log.h"
#include "screens/storage.h"
#include "screens/wallpapers.h"
#include "world/mart.h"

namespace pif::screens {

using ui::Act;
using ui::Align;
using world::GameState;

void PcScreen::open(GameState* gs, const world::ScriptData* items, const mon::MonData* data, ui::SpriteSource* sprites, bool own) {
  gs_ = gs;
  items_ = items;
  data_ = data;
  sprites_ = sprites;
  own_ = own;
  depositing_ = sure_ = false;
  item_ = wrap_item_ = 0;
  second_[0] = 0;
  msg_.clear();
  list_.reset();
  std::snprintf(owner_, sizeof owner_, "%s's PC", gs->player_name);
  go(own ? Step::Own : Step::Pcs);
  if (!own) glitch();
}

// checkPorygonEncounter: once every 200 steps' worth of visits something is in
// the PC. The game looks at its step counter, which comes to the same odds.
void PcScreen::glitch() {
  mon::Pokemon p;
  if (!data_ || gs_->mon_rng.below(200) != 0) return;
  const uint16_t species = data_->species_by_hash(symbol_hash("PORYGON"));
  if (!species || species == mon::kNone16 || !mon::create_pokemon(*data_, species, 1, gs_->trainer_id, gs_->mon_rng, &p)) return;
  gs_->stamp_obtained(&p, gs_->map_id);
  if (gs_->store_pokemon(p) == -2) return;
  gs_->register_owned(p, data_->nb_pokemon());
  gs_->touch();
  ui::play_named_sound("Paralyze3");
  msg_.show("Huh? The PC glitched for a second while it booted.");
  std::snprintf(second_, sizeof second_, "Did something make its way into the PC?");
}

void PcScreen::choice(const char* label) { labels_[n_choices_++] = label; }

void PcScreen::go(Step s) {
  step_ = s;
  n_choices_ = 0;
  ++serial_;
  switch (s) {
    case Step::Pcs:
      choice("Pok\xC3\xA9mon Storage");
      choice(owner_);
      if (QuestLogScreen::has_journal(*gs_)) choice("Wallpaper Lottery");
      choice("Log Off");
      break;
    case Step::Own:
      choice("Item Storage");
      choice("Mailbox");
      choice("Turn Off");
      break;
    case Step::Items:
      choice("Withdraw Item");
      choice("Deposit Item");
      choice("Toss Item");
      choice("Exit");
      break;
    case Step::Lottery:
      choice("Play!");
      choice("Info");
      choice("Cancel");
      break;
    default: break;
  }
}

void PcScreen::enter(ui::Ui& ui) { ui.focus(kRow0); }

int PcScreen::choose(ui::Ui& ui, const char* question) {
  Prompt ask;
  ask.mode = Prompt::Mode::Choices;
  ask.serial = serial_;
  ask.count = n_choices_;
  for (int i = 0; i < n_choices_; ++i) ask.choices[i] = labels_[i];
  ask.cancel_value = n_choices_ - 1;
  const PromptResult r = panel_.update(ui, ask);
  ui::ground_text(ui.painter(), 8, 12, question, 0.5f, ui::theme().accent);
  if (r.kind != PromptResult::Kind::Choose) return -1;
  ui.consume();
  return r.value;
}

ui::Result PcScreen::update(ui::Ui& ui) {
  if (!gs_ || !items_) return ui::Result::Pop;
  if (depositing_ && next_) {  // back from the Bag
    next_ = nullptr;
    const uint32_t item = bag_->chosen_item();
    if (item) {
      picked(item);
    } else {
      depositing_ = false;
      go(Step::Items);
    }
  }
  next_ = nullptr;
  if (msg_.active()) {
    ui::draw_ground(ui.painter(), {0, 0, 320, 240});
    if (msg_.update(ui) && second_[0]) {
      msg_.show(second_);
      second_[0] = 0;
    }
    if (!msg_.active()) enter(ui);
    return ui::Result::Stay;
  }
  if (item_) {
    update_quantity(ui);
    return ui::Result::Stay;
  }
  if (depositing_) {  // the next one, until the Bag is closed
    bag_->open(gs_, items_, data_, party_, sprites_);
    bag_->choose_to_deposit();
    next_ = bag_;
    return ui::Result::Push;
  }
  if (step_ == Step::Withdraw || step_ == Step::Toss) {
    update_list(ui);
    return ui::Result::Stay;
  }
  return update_menu(ui);
}

ui::Result PcScreen::update_menu(ui::Ui& ui) {
  switch (step_) {
    case Step::Pcs: {
      const int c = choose(ui, "Which PC should be accessed?");
      if (c < 0) break;
      if (c == n_choices_ - 1) {
        ui::play_named_sound("PC close");
        return ui::Result::Pop;
      }
      ui::play_named_sound("PC access");
      if (c == 0) {
        ++serial_;
        boxes_->open(gs_, data_, sprites_);
        next_ = boxes_;
        return ui::Result::Push;
      }
      go(c == 1 ? Step::Own : Step::Lottery);
      break;
    }
    case Step::Own: {
      const int c = choose(ui, "What do you want to do?");
      if (c == 0) go(Step::Items);
      else if (c == 1) msg_.show("There's no Mail here.");
      else if (c == 2 && !own_) go(Step::Pcs);
      else if (c == 2) {
        ui::play_named_sound("PC close");
        return ui::Result::Pop;
      }
      break;
    }
    case Step::Items: {
      const int c = choose(ui, "Item Storage");
      if (c < 0) break;
      if (c == 1) {
        depositing_ = true;
      } else if (c == 3) {
        go(Step::Own);
      } else if (gs_->stored_count == 0) {
        msg_.show("There are no items.");
      } else {
        step_ = c == 0 ? Step::Withdraw : Step::Toss;
        list_.reset();
        list_.focus(ui, kRow0);
      }
      break;
    }
    case Step::Lottery: {
      const int c = choose(ui, "Play the Wallpaper Lottery? (1 Quest Point)");
      if (c >= 0) lottery(c);
      break;
    }
    case Step::Prize:
      ui::draw_ground(ui.painter(), {0, 0, 320, 240});
      if (frame_ == 8) ui::play_named_sound("BW_exp");
      if (++frame_ < kLotteryFrames) break;
      if (frame_ == kLotteryFrames) {
        ui::play_named_sound("Key item get", true);
        std::snprintf(question_, sizeof question_, "Obtained a new wallpaper: %s!", kWallpaperNames[prize_]);
        msg_.show(question_);
      } else {
        prize_ = -1;
        go(Step::Pcs);
      }
      break;
    default: return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void PcScreen::lottery(int option) {
  if (option == 1) {
    msg_.show("The Wallpaper Lottery allows you to unlock new wallpapers for your PC boxes background.");
    std::snprintf(second_, sizeof second_,
                  "Participating in the lottery costs 1 Quest Point. You obtain one Quest Point per quest that you complete.");
  } else if (option == 0 && gs_->quest_points() <= 0) {
    msg_.show("You don't have any Quest Points. Complete quests to obtain more!");
  } else if (option == 0) {
    int locked[GameState::kWallpapers], n = 0;
    for (int i = GameState::kBasicWallpapers; i < GameState::kWallpapers; ++i)
      if (!gs_->has_wallpaper(i)) locked[n++] = i;
    if (n) {
      prize_ = locked[gs_->mon_rng.below(n)];
      gs_->win_wallpaper(prize_);
      gs_->touch();
      frame_ = 0;
      step_ = Step::Prize;
      return;
    }
    msg_.show("You don't have any wallpapers left to unlock!");
  }
  go(Step::Pcs);
}

void PcScreen::update_list(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const bool toss = step_ == Step::Toss;
  ui::draw_ground(p, {0, 0, 320, 240});
  ui::ground_text(p, 8, 9, toss ? "Toss Item" : "Withdraw Item", 0.5f, ui::theme().accent);
  const int n = gs_->stored_count;
  char q[16];
  int pick = list_.update(ui, kRow0, n, 0, [&](int i, const char** left, const char** right) {
    const char* name = items_->item_name(gs_->stored[i].item);
    *left = name ? name : "???";
    std::snprintf(q, sizeof q, "x%d", gs_->stored[i].quantity);
    *right = q;
  });
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back, use;
  back.glyph = "B";
  use.primary = true;
  use.disabled = n == 0;
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    go(Step::Items);
    return;
  }
  if (ui.button(kUseId, rect_of(216, 208, 96, 28), toss ? "Toss" : "Withdraw", use)) pick = list_.cursor();
  if (pick >= 0 && pick < n) picked(gs_->stored[pick].item);
}

void PcScreen::picked(uint32_t item) {
  const bool important = world::item_important(*items_, item);
  const int have = depositing_ ? gs_->item_quantity(item) : gs_->stored_quantity(item);
  item_ = item;
  sure_ = false;
  max_ = number_ = have;
  if (step_ == Step::Toss && !depositing_) {
    if (important) {
      item_ = 0;
      msg_.show("That's too important to toss out!");
    } else {
      number_ = 1;
      if (have == 1) finish(1);
    }
  } else if (have <= 1 || important) {
    finish(have);
  } else {
    number_ = 1;
  }
}

void PcScreen::finish(int n) {
  const uint32_t item = item_;
  const bool toss = step_ == Step::Toss && !depositing_, important = world::item_important(*items_, item);
  const int shown = important ? 1 : n;
  const char* name = items_->item_name(item, shown > 1);
  if (!name) name = "???";
  if (toss && !sure_) {
    sure_ = true;
    number_ = n;
    std::snprintf(question_, sizeof question_, "Is it OK to throw away %d %s?", n, name);
    n_choices_ = 0;
    ++serial_;
    choice("Yes");
    choice("No");
    return;
  }
  item_ = 0;
  sure_ = false;
  char text[128];
  if (depositing_) {
    if (gs_->store_item(item, n)) {
      gs_->add_item(item, -n);
      std::snprintf(text, sizeof text, "Deposited %d %s.", shown, name);
    } else {
      std::snprintf(text, sizeof text, "There's no room to store items.");
    }
  } else if (toss) {
    gs_->store_item(item, -n);
    std::snprintf(text, sizeof text, "Threw away %d %s.", n, name);
  } else if (gs_->add_item(item, n)) {
    gs_->store_item(item, -n);
    std::snprintf(text, sizeof text, "Withdrew %d %s.", shown, name);
  } else {
    std::snprintf(text, sizeof text, "There's no more room in the Bag.");
  }
  list_.clamp(gs_->stored_count);
  msg_.show(text);
}

// How many (pbChooseNumber), then for tossing whether the player is sure.
void PcScreen::update_quantity(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (sure_) {
    const int c = choose(ui, question_);
    if (c == 0) finish(number_);
    else if (c == 1) item_ = 0, sure_ = false, list_.focus(ui, kRow0);
    return;
  }
  ui::draw_ground(p, {0, 0, 320, 240});
  if (th.pixel) ui::draw_card(p, {8, 40, 304, 124}, false, ui::theme().panel, 0.2f);
  const char* names = items_->item_name(item_, true);
  char text[96];
  if (depositing_) std::snprintf(text, sizeof text, "How many do you want to deposit?");
  else if (step_ == Step::Toss) std::snprintf(text, sizeof text, "Toss out how many %s?", names ? names : "???");
  else std::snprintf(text, sizeof text, "How many do you want to withdraw?");
  p.text(160, 54, text, 0.5f, th.text, Align::Center, 0.5f);
  choose_quantity(ui, kMinusId, kPlusId, max_, &number_);
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style cancel, ok;
  cancel.glyph = "B";
  ok.primary = true;
  ok.glyph = "A";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Cancel", cancel) || ui.act(Act::Cancel)) {
    ui.consume();
    item_ = 0;
    list_.focus(ui, kRow0);
    return;
  }
  const bool pressed = ui.button(kUseId, rect_of(216, 208, 96, 28), "OK", ok);
  const ui::Id f = ui.focused();
  if (f != kUseId && f != kBackId && f != kMinusId && f != kPlusId) ui.focus(kUseId);
  if (pressed) {
    ui.consume();
    finish(number_);
  }
}

void PcScreen::draw_top(ui::Painter& p) {
  // The menus leave the player at the PC in view, as in the game.
  if (!item_ && (step_ == Step::Pcs || step_ == Step::Own || step_ == Step::Items || step_ == Step::Over)) return;
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  char title[64];
  const bool prize = step_ == Step::Prize || step_ == Step::Lottery;
  std::snprintf(title, sizeof title, "%s", prize ? "Wallpaper Lottery" : step_ == Step::Pcs ? "PC" : owner_);
  if (th.pixel) ui::draw_top_title(p, title);
  else p.text(12, 8, title, 0.5f, th.accent, Align::Left, 0.8f);
  if (prize) {
    char points[32];
    std::snprintf(points, sizeof points, "Quest Points: %d", gs_->quest_points());
    if (step_ == Step::Prize && frame_ >= kLotteryFrames && prize_ >= 0) {
      if (th.pixel) ui::draw_card(p, {110, 34, 180, 166}, false, ui::theme().panel, 0.72f);
      p.wallpaper(prize_, true, 119, 43, 0.8f);
      if (th.pixel) ui::draw_card(p, {110, 206, 180, 26}, false, ui::theme().panel, 0.72f);
      p.text(200, 212, kWallpaperNames[prize_], 0.5f, th.text, Align::Center, 0.8f);
    } else {
      if (th.pixel) ui::draw_card(p, {100, 100, 200, 40}, false, ui::theme().panel, 0.72f);
      p.text(200, 112, points, 0.5f, th.text, Align::Center, 0.8f);
    }
    return;
  }
  uint32_t item = item_;
  if (!item && (step_ == Step::Withdraw || step_ == Step::Toss) && list_.cursor() < gs_->stored_count)
    item = gs_->stored[list_.cursor()].item;
  if (item) draw_item(p, item);
}

void PcScreen::draw_item(ui::Painter& p, uint32_t item) {
  const ui::Theme& th = ui::theme();
  if (th.pixel) ui::draw_card(p, {8, 30, 384, 140}, false, ui::theme().panel, 0.75f);
  world::ScriptData::ItemInfo info;
  if (wrap_item_ != item) {
    wrap_item_ = item;
    wrap_n_ = items_->item_info(item, &info) ? ui::wrap_text(p, info.description, 0.5f, 356, &wrap_[0][0], 112, 6) : 0;
  }
  const char* name = items_->item_name(item);
  p.text(20, 40, name ? name : "???", 0.6f, th.text, Align::Left, 0.8f);
  char text[48];
  std::snprintf(text, sizeof text, "In the PC: %d   In the Bag: %d", gs_->stored_quantity(item), gs_->item_quantity(item));
  p.text(20, 62, text, 0.45f, th.dim, Align::Left, 0.8f);
  for (int i = 0; i < wrap_n_; ++i) p.text(20, 82 + 14.0f * i, wrap_[i], 0.5f, th.text, Align::Left, 0.8f);
}

}  // namespace pif::screens
