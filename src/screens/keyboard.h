#pragma once
#include <cstdint>

#include "ui/screen.h"

// Text entry (docs/TOUCH_UI.md 5.8, keyboard.png): a QWERTY keyboard with
// a digit row, shift, space, delete and OK; keys 28x30 on a 30 px pitch.
// Buttons: D-pad + A type, B deletes, START is OK. For pbEnterNPCName (the
// rival's name), the player's name on New Game and nicknames.
namespace pif::screens {

class KeyboardScreen : public ui::Screen {
 public:
  static constexpr int kMaxText = 32;
  enum : ui::Id { kKey0 = 1, kShiftId = 50, kSpaceId, kDelId, kOkId };

  // max_len in characters (ASCII); initial may be empty. fallback is what
  // an empty entry turns into (upstream's default name), may be empty.
  void open(const char* title, const char* initial, int min_len, int max_len, const char* fallback = "");

  // pbEnterPokemonName: "Pidgey's nickname?"; left empty, the species' name.
  void open_nickname(const char* species, const char* current = "");

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  const char* text() const { return text_; }
  bool finished() const { return done_; }

  // For tests and the doc: key i of the 40 character keys.
  static ui::Rect key_rect(int i);
  static char key_char(int i, bool shift);

 private:
  void type(char c);
  bool accept();

  char title_[64] = {};
  char text_[kMaxText + 1] = {};
  char fallback_[kMaxText + 1] = {};
  int len_ = 0, min_ = 0, max_ = 10;
  bool shift_ = true;  // capital first letter, as upstream's entry starts
  bool done_ = false;
};

}  // namespace pif::screens
