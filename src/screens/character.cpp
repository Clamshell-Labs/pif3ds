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

void CharacterScreen::open() {
  name_[0] = 0;
  female_ = asking_ = choosing_ = typing_ = cancelled_ = false;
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
  if (choosing_) {
    ui::ground_text(p, 160, 12, "Game's difficulty?", 0.55f, th.accent, Align::Center);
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
    ui::Style back;
    back.glyph = "B";
    if (ui.button(kBackId, rect_of(8, 196, 100, 38), "Back", back) || ui.act(Act::Cancel)) {
      ui.consume();
      choosing_ = false;
      ui.focus(kConfirmId);
    }
    return ui::Result::Stay;
  }
  if (asking_) {
    ui::ground_text(p, 160, 40, "Is this information correct?", 0.5f, th.accent, Align::Center);
    ui::Style yes;
    yes.primary = true;
    if (ui.button(kYesId, rect_of(8, 72, 148, 96), "Yes", yes)) {
      asking_ = false;
      choosing_ = true;
      ui.focus(static_cast<ui::Id>(kEasyId + difficulty_));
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

void CharacterScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  if (choosing_) {
    p.rect(0, 0, 400, 240, 0xC8DCE0FFu, 0.1f);
    ui::draw_top_title(p, world::GameState::difficulty_name(difficulty_));
    ui::draw_card(p, {40, 64, 320, 104}, false, 0xF8F8F8FFu, 0.2f);
    char lines[4][80];
    const int n = ui::wrap_text(p, difficulty_help(difficulty_), 0.5f, 288, &lines[0][0], 80, 4);
    for (int i = 0; i < n; ++i) p.text(56, 78 + i * 18.0f, lines[i], 0.5f, th.text, Align::Left, 0.4f);
    p.text(200, 184, "You can change it later in Options, under Challenge.", 0.45f, th.dim, Align::Center, 0.4f);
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
