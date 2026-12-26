#include "screens/character.h"

#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "screens/options.h"
#include "ui/wrap.h"
#include "world/game_state.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
// select_game_mode's descriptions.
const char* mode_help(world::GameMode m) {
  using M = world::GameMode;
  switch (m) {
    case M::Remix:
      return "A special mode made by some members of the community that changes all of the trainer teams and wild "
             "encounters to showcase more Pok\xC3\xA9mon from the newer generations.";
    case M::Expert:
      return "Similar to Classic mode, but it changes all of the trainer teams to make them as challenging as possible. "
             "This is for veteran Pok\xC3\xA9mon trainers only!";
    case M::Randomized:
      return "All of the trainers, wild encounters and items can be randomized. You'll get to customize exactly how "
             "you want everything to be randomized.";
    case M::Legendary:
      return "Every trainer Pok\xC3\xA9mon gets fused with a legendary Pok\xC3\xA9mon. You also start with an egg of "
             "every legendary Pok\xC3\xA9mon in your PC and get a legendary starter.";
    default:
      return "The default game mode. All of the player teams and encounters are based on the original games. Every "
             "Pok\xC3\xA9mon is still available.";
  }
}
}  // namespace

void CharacterScreen::open(world::GameState* gs, bool saves, bool legendary) {
  gs_ = gs;
  saves_ = saves;
  legendary_ = legendary;
  page_ = Page::Who;
  mode_ = applied_ = world::GameMode::Classic;
  if (gs_) world::apply_game_mode(*gs_, mode_, gs_->modes.seed[0]);
  starters_ = 0;
  next_ = nullptr;
  name_[0] = 0;
  female_ = asking_ = typing_ = cancelled_ = false;
  difficulty_ = world::GameState::kNormal;
  skin_ = 5;
  hair_ = 3;
}

world::Look CharacterScreen::look(bool female) const {
  world::Look l;
  l.clothes = l.hair = female ? symbol_hash("leaf") : symbol_hash("red");
  l.skin = static_cast<uint8_t>(skin_);
  l.hair_version = static_cast<uint8_t>(hair_);
  return l;
}

void CharacterScreen::enter(ui::Ui& ui) { ui.focus(kNameId); }

ui::Result CharacterScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (typing_) {  // back from the keyboard
    typing_ = false;
    const bool is_default = std::strcmp(keyboard_.text(), default_name()) == 0;
    std::snprintf(name_, sizeof name_, "%s", is_default ? "" : keyboard_.text());
    ui.focus(female_ ? kFemaleId : kMaleId);
  }
  switch (page_) {
    case Page::Who: break;
    case Page::Mode: return ask_mode(ui);
    case Page::Randomizer:  // back from its settings
      after_mode(ui, randomizer_.cancelled());
      return ui::Result::Stay;
    case Page::Starters: return ask_starters(ui);
    case Page::Difficulty: return ask_difficulty(ui);
  }
  if (asking_) {
    ui::ground_text(p, 160, 40, "Is this information correct?", 0.5f, th.accent, Align::Center);
    ui::Style yes;
    yes.primary = true;
    if (ui.button(kYesId, rect_of(8, 72, 148, 96), "Yes", yes)) {
      asking_ = false;
      turn_to(ui, Page::Mode);
      return ui::Result::Stay;
    }
    if (ui.button(kNoId, rect_of(164, 72, 148, 96), "No") || ui.act(Act::Cancel)) {
      ui.consume();
      asking_ = false;
      ui.focus(kConfirmId);
    }
    return ui::Result::Stay;
  }

  ui::ground_text(p, 8, 8, "Name", 0.5f, th.accent);
  if (ui.button(kNameId, name_rect(), name())) {
    keyboard_.open("Your name?", name_, 1, kMaxName, default_name());
    typing_ = true;
    next_ = &keyboard_;
    return ui::Result::Push;
  }
  ui::ground_text(p, 8, 78, "Gender", 0.5f, th.accent);
  for (int g = 0; g < 2; ++g) {
    ui::Style st;
    st.primary = female_ == (g == 1);
    if (ui.button(g ? kFemaleId : kMaleId, gender_rect(g == 1), g ? "Female" : "Male", st)) female_ = g == 1;
  }
  static const char* const kSkins[] = {"Type A", "Type B", "Type C", "Type D", "Type E", "Type F"};
  static const char* const kHairs[] = {"Blonde", "Light Brown", "Dark Brown", "Black"};
  ui::ground_text(p, 8, 136, "Skin", 0.5f, th.accent);
  ui::ground_text(p, 164, 136, "Hair", 0.5f, th.accent);
  if (ui.button(kSkinId, rect_of(8, 154, 148, 34), kSkins[skin_ - 1])) skin_ = skin_ % 6 + 1;
  if (ui.button(kHairId, rect_of(164, 154, 148, 34), kHairs[hair_ - 1])) hair_ = hair_ % 4 + 1;
  ui::Style back, ok;
  back.glyph = "B";
  ok.primary = true;
  if (ui.button(kBackId, rect_of(8, 196, 100, 38), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    cancelled_ = true;
    return ui::Result::Pop;
  }
  if (ui.button(kConfirmId, rect_of(116, 196, 196, 38), "Confirm", ok) || ui.act(Act::Start)) {
    ui.consume();
    asking_ = true;
    ui.focus(kYesId);
  }
  return ui::Result::Stay;
}

void CharacterScreen::turn_to(ui::Ui& ui, Page to) {
  page_ = to;
  switch (to) {
    case Page::Mode: ui.focus(static_cast<ui::Id>(kModeId + static_cast<int>(mode_))); break;
    case Page::Starters: ui.focus(static_cast<ui::Id>(kStarterId + starters_)); break;
    case Page::Difficulty: ui.focus(static_cast<ui::Id>(kEasyId + difficulty_)); break;
    default: ui.focus(kConfirmId);
  }
}

// Fixed or random starters leave nothing to choose.
bool CharacterScreen::starter_question() const {
  return saves_ && gs_ && mode_ != world::GameMode::Legendary && !gs_->switch_on(world::kSwStarters);
}

void CharacterScreen::after_mode(ui::Ui& ui, bool back) {
  if (!starter_question() && gs_) world::set_starter_set(*gs_, 0);
  turn_to(ui, back ? Page::Mode : starter_question() ? Page::Starters : Page::Difficulty);
}

bool CharacterScreen::back_button(ui::Ui& ui) {
  ui::Style back;
  back.glyph = "B";
  if (!ui.button(kBackId, rect_of(8, 196, 100, 38), "Back", back) && !ui.act(Act::Cancel)) return false;
  ui.consume();
  return true;
}

ui::Result CharacterScreen::ask_mode(ui::Ui& ui) {
  ui::ground_text(ui.painter(), 160, 10, "Which mode would you like to play?", 0.5f, ui::theme().accent, Align::Center);
  for (int m = 0; m < world::kGameModes; ++m) {
    const auto mode = static_cast<world::GameMode>(m);
    if (mode == world::GameMode::Legendary && !legendary_) continue;
    const ui::Id id = static_cast<ui::Id>(kModeId + m);
    if (ui.focused() == id) mode_ = mode;
    ui::Style st;
    st.primary = mode_ == mode;
    if (!ui.button(id, mode_rect(m), world::game_mode_name(mode), st)) continue;
    mode_ = mode;
    // Going back and forth keeps the randomizer's settings.
    if (gs_ && applied_ != mode_) world::apply_game_mode(*gs_, mode_, gs_->modes.seed[0]);
    applied_ = mode_;
    if (mode_ == world::GameMode::Randomized && gs_) {
      page_ = Page::Randomizer;
      randomizer_.open(gs_, true);
      next_ = &randomizer_;
      return ui::Result::Push;
    }
    after_mode(ui, false);
    return ui::Result::Stay;
  }
  if (back_button(ui)) turn_to(ui, Page::Who);
  return ui::Result::Stay;
}

ui::Result CharacterScreen::ask_starters(ui::Ui& ui) {
  ui::ground_text(ui.painter(), 160, 12, "Which starters would you like?", 0.5f, ui::theme().accent, Align::Center);
  for (int i = 0; i < world::kStarterSets; ++i) {
    const ui::Id id = static_cast<ui::Id>(kStarterId + i);
    if (ui.focused() == id) starters_ = i;
    ui::Style st;
    st.primary = starters_ == i;
    if (!ui.button(id, starter_rect(i), world::kStarterSetNames[i], st)) continue;
    starters_ = i;
    world::set_starter_set(*gs_, i);
    turn_to(ui, Page::Difficulty);
    return ui::Result::Stay;
  }
  if (back_button(ui)) turn_to(ui, Page::Mode);
  return ui::Result::Stay;
}

ui::Result CharacterScreen::ask_difficulty(ui::Ui& ui) {
  ui::ground_text(ui.painter(), 160, 12, "Game's difficulty?", 0.55f, ui::theme().accent, Align::Center);
  for (int d = 0; d < 3; ++d) {
    const ui::Id id = static_cast<ui::Id>(kEasyId + d);
    if (ui.focused() == id) difficulty_ = d;
    ui::Style st;
    st.primary = difficulty_ == d;
    if (ui.button(id, difficulty_rect(d), world::GameState::difficulty_name(d), st)) {
      difficulty_ = d;
      return ui::Result::Pop;
    }
  }
  if (back_button(ui)) turn_to(ui, starter_question() ? Page::Starters : Page::Mode);
  return ui::Result::Stay;
}

void CharacterScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  if (on_question()) {
    const bool mode = page_ == Page::Mode, starters = page_ == Page::Starters;
    char text[96];
    std::snprintf(text, sizeof text, "The three Pok\xC3\xA9mon Professor Oak lets you choose from%s.",
                  starters_ == world::kStarterSets - 1 ? ", each from any region" : "");
    p.rect(0, 0, 400, 240, 0xC8DCE0FFu, 0.1f);
    ui::draw_top_title(p, mode       ? world::game_mode_name(mode_)
                          : starters ? world::kStarterSetNames[starters_]
                                     : world::GameState::difficulty_name(difficulty_));
    ui::draw_card(p, {40, 56, 320, 116}, false, 0xF8F8F8FFu, 0.2f);
    char lines[5][80];
    const int n = ui::wrap_text(p, mode ? mode_help(mode_) : starters ? text : difficulty_help(difficulty_), 0.5f, 288,
                                &lines[0][0], 80, 5);
    for (int i = 0; i < n; ++i) p.text(56, 68 + i * 18.0f, lines[i], 0.5f, th.text, Align::Left, 0.4f);
    p.text(200, 184,
           mode       ? "The mode stays the same for the whole game."
           : starters ? "Your rival's Pok\xC3\xA9mon come from the same region."
                      : "You can change it later in Options, under Challenge.", 0.45f, th.dim, Align::Center, 0.4f);
    return;
  }
  // Kept below depth 0.5, where the app draws the sprites.
  p.rect(0, 0, 400, 240, 0xC8DCE0FFu, 0.1f);
  ui::draw_top_title(p, "Your character");
  for (int g = 0; g < 2; ++g) {
    const ui::Rect r = preview_rect(g == 1);
    ui::draw_card(p, r, female_ == (g == 1), 0xF8F8F8FFu, 0.2f);
  }
  char line[64];
  std::snprintf(line, sizeof line, "%s, %s", name(), female_ ? "Female" : "Male");
  ui::draw_card(p, {68, 160, 264, 40}, false, 0xF8F8F8FFu, 0.2f);
  p.text_ds(200, 174, line, 0.5f, th.text, 0xD0D0C8FFu, Align::Center, 0.4f);
}

}  // namespace pif::screens
