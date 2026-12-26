#pragma once
#include <cstdint>

#include "screens/common.h"
#include "screens/keyboard.h"
#include "ui/screen.h"
#include "world/look.h"

// Who the player is, on New Game: IF's character menu (050_Outfits/UI/
// CharacterSelectMenuPresenter.rb) without the age: name, gender, skin and hair
// colour. As there, an empty name becomes the gender's default and
// Confirm asks "Is this information correct?". Then comes the intro's question
// about the difficulty (common event 61). The app draws the two overworld
// sprites on preview_rect().
namespace pif::screens {

class CharacterScreen : public ui::Screen {
 public:
  enum : ui::Id { kNameId = 1, kMaleId, kFemaleId, kBackId, kConfirmId, kYesId, kNoId, kSkinId, kHairId, kEasyId, kNormalId, kHardId };
  static constexpr int kMaxName = 7;

  void open();

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return &keyboard_; }

  const char* name() const { return name_[0] ? name_ : default_name(); }
  bool female() const { return female_; }
  int skin() const { return skin_; }  // Type A.. = 1..
  int hair() const { return hair_; }  // the hairstyle's colour, 1..
  int difficulty() const { return difficulty_; }  // GameState::Difficulty
  bool on_difficulty() const { return choosing_; }  // that question is up: no sprites
  world::Look look(bool female) const;
  bool cancelled() const { return cancelled_; }  // B: back to the launch screen

  static ui::Rect name_rect() { return rect_of(8, 30, 304, 44); }
  static ui::Rect difficulty_rect(int d) { return rect_of(8, 36 + d * 52, 304, 44); }
  static ui::Rect gender_rect(bool female) { return rect_of(female ? 164 : 8, 96, 148, 36); }
  // On the top screen: where the app draws each gender's overworld sprite.
  static ui::Rect preview_rect(bool female) { return rect_of(female ? 212 : 68, 60, 120, 72); }

 private:
  const char* default_name() const { return female_ ? "Green" : "Red"; }  // getPlayerDefaultName

  char name_[KeyboardScreen::kMaxText + 1] = {};  // empty = the default
  bool female_ = false;
  int skin_ = 5, hair_ = 3;  // the defaults of IF's menu
  bool asking_ = false;  // "Is this information correct?"
  bool choosing_ = false;  // "Game's difficulty?"
  int difficulty_ = 1;
  bool typing_ = false;  // the keyboard is up
  bool cancelled_ = false;
  KeyboardScreen keyboard_;
};

}  // namespace pif::screens
