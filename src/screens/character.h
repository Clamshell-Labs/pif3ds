#pragma once
#include <cstdint>

#include "screens/common.h"
#include "screens/keyboard.h"
#include "screens/randomizer.h"
#include "ui/screen.h"
#include "world/look.h"
#include "world/randomizer.h"

// Who the player is, on New Game: IF's character menu (050_Outfits/UI/
// CharacterSelectMenuPresenter.rb) without the age: name, gender, skin and hair
// colour. As there, an empty name becomes the gender's default and
// Confirm asks "Is this information correct?". Then come the intro's questions:
// the game mode (GameModeMenu.rb), the randomizer's settings, the region of the
// starters once there is a save, and the difficulty (common event 61). The app
// draws the two overworld sprites on preview_rect().
namespace pif::screens {

class CharacterScreen : public ui::Screen {
 public:
  enum : ui::Id { kNameId = 1, kMaleId, kFemaleId, kBackId, kConfirmId, kYesId, kNoId, kSkinId, kHairId, kEasyId, kNormalId, kHardId,
                  kModeId, kStarterId = kModeId + world::kGameModes };
  static constexpr int kMaxName = 7;

  // gs: the new game, whose mode and starters are set here. saves: the player
  // has another game already. legendary: Legendary Mode is unlocked.
  void open(world::GameState* gs, bool saves, bool legendary);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_; }

  const char* name() const { return name_[0] ? name_ : default_name(); }
  bool female() const { return female_; }
  int skin() const { return skin_; }  // Type A.. = 1..
  int hair() const { return hair_; }  // the hairstyle's colour, 1..
  int difficulty() const { return difficulty_; }  // GameState::Difficulty
  bool on_question() const { return page_ != Page::Who; }  // no sprites
  bool on_difficulty() const { return page_ == Page::Difficulty; }
  world::GameMode mode() const { return mode_; }
  world::Look look(bool female) const;
  bool cancelled() const { return cancelled_; }  // B: back to the launch screen

  static ui::Rect name_rect() { return rect_of(8, 30, 304, 44); }
  static ui::Rect difficulty_rect(int d) { return rect_of(8, 36 + d * 52, 304, 44); }
  static ui::Rect mode_rect(int m) { return rect_of(8, 32 + m * 32, 304, 30); }
  static ui::Rect starter_rect(int i) { return rect_of(i % 2 ? 164 : 8, 36 + i / 2 * 52, 148, 44); }
  static ui::Rect gender_rect(bool female) { return rect_of(female ? 164 : 8, 96, 148, 36); }
  // On the top screen: where the app draws each gender's overworld sprite.
  static ui::Rect preview_rect(bool female) { return rect_of(female ? 212 : 68, 60, 120, 72); }

 private:
  const char* default_name() const { return female_ ? "Green" : "Red"; }  // getPlayerDefaultName

  char name_[KeyboardScreen::kMaxText + 1] = {};  // empty = the default
  bool female_ = false;
  int skin_ = 5, hair_ = 3;  // the defaults of IF's menu
  bool asking_ = false;  // "Is this information correct?"
  enum class Page : uint8_t { Who, Mode, Randomizer, Starters, Difficulty };
  void turn_to(ui::Ui& ui, Page to);
  void after_mode(ui::Ui& ui, bool back);  // the next page that has a question
  bool starter_question() const;
  ui::Result ask_mode(ui::Ui& ui);
  ui::Result ask_starters(ui::Ui& ui);
  ui::Result ask_difficulty(ui::Ui& ui);
  bool back_button(ui::Ui& ui);
  Page page_ = Page::Who;
  world::GameState* gs_ = nullptr;
  bool saves_ = false, legendary_ = false;
  world::GameMode mode_ = world::GameMode::Classic, applied_ = world::GameMode::Classic;
  int starters_ = 0;
  ui::Screen* next_ = nullptr;
  int difficulty_ = 1;
  bool typing_ = false;  // the keyboard is up
  bool cancelled_ = false;
  KeyboardScreen keyboard_;
  RandomizerScreen randomizer_;
};

}  // namespace pif::screens
